#include "channels.h"

#include "paint.h"
#include "project.h"

#include <QHash>
#include <QMap>
#include <QStringList>

#include <algorithm>
#include <iterator>
#include <utility>
#include <vector>

namespace ppcb {

namespace {

// Parts alike, one of each channel, by index in Board::placements.
using Alike = std::vector<int>;

// The growths of seeds (Finder::grown()) between two questions to 'goOn'.
const int ASK_EVERY = 100;

class Finder
{
public:
    Finder(const Design &design, const std::function<bool()> &goOn)
        : m_board(design.board), m_library(design.library), m_goOn(goOn),
          m_used(design.board.placements.size())
    {
        QHash<ObjectId, QString> parts;
        for (const Sheet &sheet : design.schematic.sheets) {
            for (const Component &component : sheet.components)
                parts.insert(component.id, component.part);
        }
        for (int i = 0; i < int(m_board.placements.size()); ++i) {
            const Placement &placement = m_board.placements.at(i);
            m_kinds.append(parts.value(placement.component) + QLatin1Char('\n')
                           + placement.footprint
                           + (placement.bodyMirrored ? QStringLiteral("\nmirrored") : QString()));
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
            for (const std::vector<int> &all : std::as_const(seeds)) {
                // A seed that reaches too few parts is in no circuit,
                // whatever it is grown with.
                std::vector<int> alike;
                std::copy_if(all.begin(), all.end(), std::back_inserter(alike),
                             [this](int seed) { return reachesEnough(seed); });
                for (std::size_t i = 0; i < alike.size(); ++i) {
                    for (std::size_t j = i + 1; j < alike.size(); ++j) {
                        if (!goesOn())
                            return result;
                        std::vector<Alike> found = grown({alike[i], alike[j]});
                        // More channels, while that repeats more parts.
                        for (bool more = !found.empty(); more;) {
                            more = false;
                            const Alike base = found.front();
                            for (const int seed : alike) {
                                if (!goesOn())
                                    return result;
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
    // Counts a growth; asks 'goOn' at every ASK_EVERY of them.
    bool goesOn() { return !m_goOn || ++m_growths % ASK_EVERY != 0 || m_goOn(); }

    // True when no other part of its kind is on the net of pad 'pad' of
    // 'part' by that pad: the net may lead from it to others.
    bool leadsOn(int part, const QString &pad) const
    {
        const QString net = m_board.placements.at(part).padNets.value(pad);
        if (net.isEmpty())
            return false;
        const QList<std::pair<int, QString>> pads = m_nets.value(net);
        return std::all_of(pads.cbegin(), pads.cend(), [&](const std::pair<int, QString> &other) {
            return other.first == part || other.second != pad
                   || m_kinds.at(other.first) != m_kinds.at(part);
        });
    }

    // True when 'seed' and the parts not taken yet that its nets lead to
    // (leadsOn()), one after another, are CHANNEL_PARTS or more. grown()
    // goes over those nets alone, and each Alike it finds holds another of
    // those parts: from fewer it makes no circuit with any other seeds.
    bool reachesEnough(int seed) const
    {
        if (m_used[seed])
            return false;
        std::vector<int> reached{seed};
        for (std::size_t k = 0; k < reached.size(); ++k) {
            const QMap<QString, QString> &padNets = m_board.placements.at(reached[k]).padNets;
            for (auto pad = padNets.cbegin(); pad != padNets.cend(); ++pad) {
                if (!leadsOn(reached[k], pad.key()))
                    continue;
                for (const auto &[part, number] : m_nets.value(pad.value())) {
                    if (!m_used[part]
                        && std::find(reached.begin(), reached.end(), part) == reached.end())
                        reached.push_back(part);
                    if (int(reached.size()) >= CHANNEL_PARTS)
                        return true;
                }
            }
        }
        return false;
    }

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
                    // A net they share leads nowhere; with one of several such
                    // on the net, which of them the rest goes with is not told.
                    if (nets.contains(net) || !leadsOn(from[c], pad)) {
                        there.clear();
                        break;
                    }
                    nets.append(net);
                    even = even && m_nets.value(net).size() == m_nets.value(nets.front()).size();
                    QMap<QString, std::vector<int>> here;
                    for (const auto &[part, number] : m_nets.value(net)) {
                        if (!taken[part])
                            here[m_kinds.at(part) + QLatin1Char('\n') + number].push_back(part);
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
    const std::function<bool()> m_goOn;
    int m_growths = 0;
    // Those in a circuit found already.
    std::vector<bool> m_used;
    // Part and footprint, by placement.
    QStringList m_kinds;
    // The placements and their pads on each net.
    QHash<QString, QList<std::pair<int, QString>>> m_nets;
};

} // namespace

QList<Channels> repeatedChannels(const Design &design, const std::function<bool()> &goOn)
{
    return Finder(design, goOn).find();
}

} // namespace ppcb
