#include "channels.h"

#include "paint.h"
#include "project.h"

#include <QHash>
#include <QMap>
#include <QStringList>

#include <algorithm>
#include <utility>
#include <vector>

namespace ppcb {

namespace {

// Parts alike, one of each channel, by index in Board::placements.
using Alike = std::vector<int>;

class Finder
{
public:
    explicit Finder(const Design &design)
        : m_board(design.board), m_library(design.library), m_used(design.board.placements.size())
    {
        QHash<ObjectId, QString> parts;
        for (const Sheet &sheet : design.schematic.sheets) {
            for (const Component &component : sheet.components)
                parts.insert(component.id, component.part);
        }
        for (int i = 0; i < int(m_board.placements.size()); ++i) {
            const Placement &placement = m_board.placements.at(i);
            m_kinds.append(parts.value(placement.component) + QLatin1Char('\n')
                           + placement.footprint);
            for (auto pad = placement.padNets.cbegin(); pad != placement.padNets.cend(); ++pad)
                m_nets[pad.value()].append(std::make_pair(i, pad.key()));
        }
    }

    QList<Channels> find()
    {
        // The parts a search begins from, by kind: those of one pad are
        // reached from others.
        QMap<QString, std::vector<int>> seeds;
        for (int i = 0; i < int(m_board.placements.size()); ++i) {
            if (m_board.placements.at(i).padNets.size() > 1)
                seeds[m_kinds.at(i)].push_back(i);
        }
        QList<Channels> result;
        for (;;) {
            std::vector<Alike> best;
            for (const std::vector<int> &alike : std::as_const(seeds)) {
                for (std::size_t i = 0; i < alike.size(); ++i) {
                    for (std::size_t j = i + 1; j < alike.size(); ++j) {
                        std::vector<Alike> found = grown({alike[i], alike[j]});
                        // More channels, while that repeats more parts.
                        for (bool more = !found.empty(); more;) {
                            more = false;
                            const Alike base = found.front();
                            for (const int seed : alike) {
                                Alike wider = base;
                                wider.push_back(seed);
                                std::vector<Alike> next = grown(wider);
                                if (worth(next) > worth(found)) {
                                    found = std::move(next);
                                    more = true;
                                }
                            }
                        }
                        if (worth(found) > worth(best))
                            best = std::move(found);
                    }
                }
            }
            if (best.empty())
                return result;
            for (const Alike &alike : best) {
                for (const int part : alike)
                    m_used[part] = true;
            }
            result.append(channelsOf(best));
        }
    }

private:
    // How many parts repeat others; none for a circuit too small.
    static int worth(const std::vector<Alike> &found)
    {
        if (int(found.size()) < CHANNEL_PARTS)
            return 0;
        return int((found.front().size() - 1) * found.size());
    }

    // The parts alike reached from 'seeds', they first; none when one is
    // taken or comes twice.
    std::vector<Alike> grown(const Alike &seeds) const
    {
        std::vector<bool> taken = m_used;
        const auto take = [&taken](const Alike &alike) {
            for (std::size_t c = 0; c < alike.size(); ++c) {
                if (taken[alike[c]]
                    || std::count(alike.begin(), alike.end(), alike[c]) > 1)
                    return false;
            }
            for (const int part : alike)
                taken[part] = true;
            return true;
        };
        if (!take(seeds))
            return {};
        std::vector<Alike> found{seeds};
        // Whether a net they were reached over has more pads in one channel
        // than in another.
        bool uneven = false;
        for (std::size_t k = 0; k < found.size(); ++k) {
            const Alike from = found[k];
            for (const QString &pad : m_board.placements.at(from.front()).padNets.keys()) {
                // By kind and pad: the parts there, one of each channel.
                QMap<QString, Alike> there;
                QStringList nets;
                bool even = true;
                for (std::size_t c = 0; c < from.size(); ++c) {
                    const QString net = m_board.placements.at(from[c]).padNets.value(pad);
                    if (net.isEmpty() || nets.contains(net)) {
                        there.clear();
                        break;
                    }
                    nets.append(net);
                    even = even && m_nets.value(net).size() == m_nets.value(nets.front()).size();
                    QMap<QString, std::vector<int>> here;
                    bool alone = true;
                    for (const auto &[part, number] : m_nets.value(net)) {
                        if (!taken[part])
                            here[m_kinds.at(part) + QLatin1Char('\n') + number].push_back(part);
                        alone = alone
                                && (part == from[c] || number != pad
                                    || m_kinds.at(part) != m_kinds.at(from[c]));
                    }
                    // One of several such on the net: which of them the rest
                    // goes with is not told.
                    if (!alone) {
                        there.clear();
                        break;
                    }
                    for (auto it = here.cbegin(); it != here.cend(); ++it) {
                        Alike &alike = there[it.key()];
                        if (it.value().size() == 1 && alike.size() == c)
                            alike.push_back(it.value().front());
                    }
                }
                for (const Alike &alike : std::as_const(there)) {
                    if (alike.size() == from.size() && take(alike)) {
                        found.push_back(alike);
                        uneven = uneven || !even;
                    }
                }
            }
        }
        // A few resistors and diodes on nets that differ are alike by chance.
        const bool known =
            std::any_of(found.begin(), found.end(), [this](const Alike &alike) {
                return m_board.placements.at(alike.front()).padNets.size() > 2;
            });
        return uneven && !known ? std::vector<Alike>() : found;
    }

    Channels channelsOf(std::vector<Alike> found) const
    {
        const auto area = [this](const Alike &alike) {
            const QRectF body =
                placementBodyRect(m_board.placements.at(alike.front()), m_library);
            return body.width() * body.height();
        };
        std::iter_swap(found.begin(),
                       std::max_element(found.begin(), found.end(),
                                        [&area](const Alike &a, const Alike &b) {
                                            return area(a) < area(b);
                                        }));
        Channels result;
        for (std::size_t c = 0; c < found.front().size(); ++c) {
            QList<ObjectId> channel;
            for (const Alike &alike : found)
                channel.append(m_board.placements.at(alike[c]).id);
            result.channels.append(channel);
        }
        return result;
    }

    const Board &m_board;
    const Library &m_library;
    // Those in a circuit found already.
    std::vector<bool> m_used;
    // Part and footprint, by placement.
    QStringList m_kinds;
    // The placements and their pads on each net.
    QHash<QString, QList<std::pair<int, QString>>> m_nets;
};

} // namespace

QList<Channels> repeatedChannels(const Design &design)
{
    return Finder(design).find();
}

} // namespace ppcb
