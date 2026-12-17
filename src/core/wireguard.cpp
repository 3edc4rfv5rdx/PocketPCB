// The check that a drag of wires or objects joins on the sheet what the
// user meant, and nothing else: which pins, power symbols and labels are
// one net after it, against what the user's own edit makes of them; and
// where an edit joins nets that were apart (netsJoined()).

#include "wiringdetail.h"

#include <QHash>
#include <QSet>

#include <algorithm>
#include <cstdlib>
#include <numeric>

namespace ppcb {

using namespace wiring;

namespace {

// A thing of a net on a sheet: a pin, a power symbol or a label, by a key
// that stays the same across an edit; 'name' joins those of one name, as
// nets() joins them; 'owner' is the object it is of, 'number' the number of
// a component's pin; 'bodyEnd' the other end of a pin's line, 'at' for a
// label (pinJoinsWire()).
struct NetThing
{
    QString key;
    Point at;
    QString name;
    ObjectId owner;
    Point bodyEnd;
    QString number;
};

QList<NetThing> netThings(const Sheet &sheet, const Library &library)
{
    QHash<ObjectId, QString> powerNames;
    for (const PowerSymbol &power : sheet.powerSymbols)
        powerNames.insert(power.id, power.name);
    QList<NetThing> things;
    for (const SheetPin &pin : sheetPins(sheet, library)) {
        things.append({QString::number(pin.owner.value) + QLatin1Char('.') + pin.number, pin.at,
                       pin.number.isEmpty() ? powerNames.value(pin.owner) : QString(),
                       pin.owner, pin.bodyEnd, pin.number});
    }
    for (const Label &label : sheet.labels)
        things.append({QStringLiteral("label.") + QString::number(label.id.value), label.at,
                       label.text, label.id, label.at, QString()});
    return things;
}

// The net of each of 'things', the netThings() of 'meant.sheet', and then
// of each wire of the sheet, as one number per net: joined as nets() joins
// them, apart from what MeantNets keeps apart, and with its links.
QList<int> nodeNets(const MeantNets &meant, const QList<NetThing> &things)
{
    const Sheet &sheet = meant.sheet;
    const int wireBase = int(things.size());
    const int linkBase = wireBase + int(sheet.wires.size());
    QList<int> parent(linkBase + meant.links.size());
    std::iota(parent.begin(), parent.end(), 0);
    const auto root = [&parent](int i) {
        while (parent.at(i) != i)
            i = parent[i] = parent.at(parent.at(i));
        return i;
    };
    const auto join = [&](int a, int b) { parent[root(a)] = root(b); };
    const auto isMoved = [&](int node) {
        return meant.moved.contains(node < wireBase ? things.at(node).owner
                                                    : sheet.wires.at(node - wireBase).id);
    };
    QList<Point> left;
    for (const Link &link : meant.links)
        left.append(link.left);
    // The wires not moved that lie on a point a link left: the edit lays
    // them again after the moved things, so where these land on them is no
    // join of the user's.
    QList<bool> following(sheet.wires.size(), false);
    for (int w = 0; w < sheet.wires.size(); ++w) {
        following[w] = !meant.moved.contains(sheet.wires.at(w).id)
                       && std::any_of(left.cbegin(), left.cend(), [&](const Point &point) {
                              return isOnWire(sheet.wires.at(w), point);
                          });
    }
    const auto isFollowing = [&](int node) {
        return node >= wireBase && following.at(node - wireBase);
    };
    // A label not moved on such a wire goes with it, so a moved pin put on
    // the label where it was joins nothing either.
    QList<bool> labelFollowing(wireBase, false);
    for (int i = 0; i < wireBase; ++i) {
        if (isMoved(i) || findById(sheet.labels, things.at(i).owner) == nullptr)
            continue;
        for (int w = 0; w < sheet.wires.size() && !labelFollowing.at(i); ++w)
            labelFollowing[i] = following.at(w) && isOnWire(sheet.wires.at(w), things.at(i).at);
    }
    const auto isPinOnLabel = [&](int pin, int label) {
        return pin < wireBase && label < wireBase && isMoved(pin) && labelFollowing.at(label);
    };
    // False when one of 'a' and 'b' is a wire and the other a thing that
    // wire does not join (pinJoinsWire()).
    const auto meet = [&](int a, int b) {
        if ((a < wireBase) == (b < wireBase) || a >= linkBase || b >= linkBase)
            return true;
        const NetThing &thing = things.at(qMin(a, b));
        return pinJoinsWire(thing.at, thing.bodyEnd, sheet.wires.at(qMax(a, b) - wireBase).points);
    };
    // Each thing and wire at 'point' joined to 'node' when 'keep' takes it.
    const auto joinAt = [&](const Point &point, int node, const auto &keep) {
        for (int i = 0; i < things.size(); ++i) {
            if (things.at(i).at == point && keep(i) && meet(node, i))
                join(node, i);
        }
        for (int w = 0; w < sheet.wires.size(); ++w) {
            if (isOnWire(sheet.wires.at(w), point) && keep(wireBase + w) && meet(node, wireBase + w))
                join(node, wireBase + w);
        }
    };
    // What meets at 'point' joined to 'node', but a moved thing and one not
    // moved at a point a link left, and a moved thing and a following wire,
    // or a label on one, anywhere.
    const auto meetAt = [&](const Point &point, int node) {
        const bool atLeft = left.contains(point);
        const bool moved = isMoved(node);
        joinAt(point, node, [&](int other) {
            const bool otherMoved = isMoved(other);
            return !(atLeft && otherMoved != moved) && !(moved && isFollowing(other))
                   && !(otherMoved && isFollowing(node)) && !isPinOnLabel(node, other)
                   && !isPinOnLabel(other, node);
        });
    };
    QHash<QString, int> named;
    for (int i = 0; i < things.size(); ++i) {
        meetAt(things.at(i).at, i);
        const QString &name = things.at(i).name;
        if (name.isEmpty())
            continue;
        const auto first = named.constFind(name);
        if (first == named.constEnd())
            named.insert(name, i);
        else
            join(i, *first);
    }
    // A wire joins the wires its ends lie on, as wiresJoined() has it.
    for (int w = 0; w < sheet.wires.size(); ++w) {
        const QList<Point> &points = sheet.wires.at(w).points;
        if (points.isEmpty())
            continue;
        meetAt(points.first(), wireBase + w);
        meetAt(points.last(), wireBase + w);
    }
    for (int l = 0; l < meant.links.size(); ++l) {
        joinAt(meant.links.at(l).left, linkBase + l, [&](int other) { return !isMoved(other); });
        joinAt(meant.links.at(l).went, linkBase + l, isMoved);
    }
    QList<int> nets;
    for (int i = 0; i < linkBase; ++i)
        nets.append(root(i));
    return nets;
}

// The net of each thing of 'meant.sheet' (netThings()), by its key: see
// nodeNets().
QHash<QString, int> netsByThing(const MeantNets &meant, const Library &library)
{
    const QList<NetThing> things = netThings(meant.sheet, library);
    const QList<int> roots = nodeNets(meant, things);
    QHash<QString, int> nets;
    for (int i = 0; i < things.size(); ++i)
        nets.insert(things.at(i).key, roots.at(i));
    return nets;
}

} // namespace

namespace wiring {

bool joinsAs(const Sheet &result, const MeantNets &meant, const Library &library)
{
    const QHash<QString, int> got = netsByThing({result, {}, {}}, library);
    const QHash<QString, int> want = netsByThing(meant, library);
    // The two must split the things they share into the same nets: each net
    // of one is one net of the other, both ways.
    QSet<QString> free;
    for (const NetThing &thing : netThings(meant.sheet, library)) {
        if (meant.either.contains(thing.at))
            free.insert(thing.key);
    }
    QHash<int, int> gotToWant;
    QHash<int, int> wantToGot;
    for (auto it = got.cbegin(); it != got.cend(); ++it) {
        const auto other = want.constFind(it.key());
        if (other == want.constEnd() || free.contains(it.key()))
            continue;
        if (gotToWant.value(it.value(), *other) != *other
            || wantToGot.value(*other, it.value()) != it.value())
            return false;
        gotToWant.insert(it.value(), *other);
        wantToGot.insert(*other, it.value());
    }
    return true;
}

bool netLivesOn(const Sheet &before, const Sheet &after, const Library &library,
                const ObjectId &wire, const Label &label, std::optional<Point> &to)
{
    to.reset();
    // What was of the net of the wire: wires, and the pins they join.
    const QSet<ObjectId> wires = joinedWires(before, wire);
    QSet<QString> pins;
    for (const NetThing &thing : netThings(before, library)) {
        if (findById(before.labels, thing.owner) == nullptr
            && std::any_of(before.wires.cbegin(), before.wires.cend(), [&](const Wire &each) {
                   return wires.contains(each.id)
                          && pinJoinsWire(thing.at, thing.bodyEnd, each.points);
               }))
            pins.insert(thing.key);
    }
    // The net of 'after' that has the most of it, the first of such.
    const QList<NetThing> things = netThings(after, library);
    const QList<int> nets = nodeNets({after, {}, {}}, things);
    const auto wasOfNet = [&](int node) {
        return node < things.size() ? pins.contains(things.at(node).key)
                                    : wires.contains(after.wires.at(node - things.size()).id);
    };
    QHash<int, int> counts;
    int net = -1;
    for (int i = 0; i < nets.size(); ++i) {
        if (wasOfNet(i))
            ++counts[nets.at(i)];
    }
    for (const int each : nets) {
        if (counts.value(each) >= 2 && (net < 0 || counts.value(each) > counts.value(net)))
            net = each;
    }
    if (net < 0)
        return false;
    QSet<ObjectId> netWires;
    for (int w = 0; w < after.wires.size(); ++w) {
        if (nets.at(things.size() + w) == net)
            netWires.insert(after.wires.at(w).id);
    }
    for (int i = 0; i < things.size(); ++i) {
        if (nets.at(i) == net && things.at(i).name == label.text)
            return true;
    }
    qint64 best = 0;
    const auto consider = [&](const Point &point) {
        const qint64 distance =
            std::llabs(point.x - label.at.x) + std::llabs(point.y - label.at.y);
        if ((to && distance >= best) || liesOnOther(after, netWires, point))
            return;
        for (int i = 0; i < things.size(); ++i) {
            if (things.at(i).at == point && nets.at(i) != net)
                return;
        }
        to = point;
        best = distance;
    };
    for (const Wire &each : after.wires) {
        if (!netWires.contains(each.id) || each.points.size() < 2)
            continue;
        if (const std::optional<Point> free = freePointOn(after, each, netWires, label.at))
            consider(*free);
    }
    for (int i = 0; i < things.size(); ++i) {
        if (nets.at(i) == net)
            consider(things.at(i).at);
    }
    return true;
}

bool joinsSomethingAt(const Sheet &sheet, const Library &library, const Point &point)
{
    if (pinPoints(sheet, library).contains(point))
        return true;
    return std::any_of(sheet.wires.cbegin(), sheet.wires.cend(),
                       [&point](const Wire &wire) { return isOnWire(wire, point); })
           || std::any_of(sheet.labels.cbegin(), sheet.labels.cend(),
                          [&point](const Label &label) { return label.at == point; });
}

Wire newWire(const QList<Point> &points)
{
    Wire wire;
    wire.id = newObjectId();
    wire.points = points;
    return wire;
}

Sheet checkedEdit(const Sheet &sheet, const Sheet &result, const MeantNets &meant,
                  const std::function<Sheet()> &plain, const Library &library, bool *refused)
{
    if (refused != nullptr)
        *refused = false;
    if (joinsAs(result, meant, library))
        return result;
    if (plain) {
        const Sheet plainResult = plain();
        if (joinsAs(plainResult, meant, library))
            return plainResult;
    }
    if (refused != nullptr)
        *refused = true;
    return sheet;
}

} // namespace wiring

QList<NetsJoined> netsJoined(const Sheet &before, const Sheet &after, const Library &library)
{
    // The net of 'before' of each thing, by its key, and of each wire.
    const QList<NetThing> thingsBefore = netThings(before, library);
    const QList<int> rootsBefore = nodeNets({before, {}, {}}, thingsBefore);
    QHash<QString, int> thingNet;
    for (int i = 0; i < thingsBefore.size(); ++i)
        thingNet.insert(thingsBefore.at(i).key, rootsBefore.at(i));
    QHash<ObjectId, int> wireNet;
    for (int w = 0; w < before.wires.size(); ++w)
        wireNet.insert(before.wires.at(w).id, rootsBefore.at(thingsBefore.size() + w));

    const QList<NetThing> things = netThings(after, library);
    QList<NetsJoined> found;
    // Each point by its key(), with the pair of nets as one number.
    QSet<std::pair<quint64, qint64>> seen;
    // 'a' and 'b' at 'point', each with its net of 'before', or -1.
    const auto touch = [&](const Point &point, const NetMember &a, int netA, const NetMember &b,
                           int netB) {
        if (netA < 0 || netB < 0 || netA == netB)
            return;
        const std::pair<quint64, qint64> pair{
            key(point), (qint64(qMin(netA, netB)) << 32) | qint64(qMax(netA, netB))};
        if (seen.contains(pair))
            return;
        seen.insert(pair);
        found.append({point, a, b});
    };
    const auto memberOf = [](const NetThing &thing) {
        return NetMember{thing.owner, thing.number};
    };
    const auto netOfWire = [&wireNet](const Wire &wire) { return wireNet.value(wire.id, -1); };
    for (int i = 0; i < things.size(); ++i) {
        const NetThing &thing = things.at(i);
        const int net = thingNet.value(thing.key, -1);
        for (int j = i + 1; j < things.size(); ++j) {
            if (things.at(j).at == thing.at)
                touch(thing.at, memberOf(thing), net, memberOf(things.at(j)),
                      thingNet.value(things.at(j).key, -1));
        }
        for (const Wire &wire : after.wires) {
            if (pinJoinsWire(thing.at, thing.bodyEnd, wire.points))
                touch(thing.at, memberOf(thing), net, NetMember{wire.id, QString()},
                      netOfWire(wire));
        }
    }
    for (const Wire &wire : after.wires) {
        if (wire.points.isEmpty())
            continue;
        for (const Point &end : {wire.points.first(), wire.points.last()}) {
            for (const Wire &other : after.wires) {
                if (other.id != wire.id && isOnWire(other, end))
                    touch(end, NetMember{wire.id, QString()}, netOfWire(wire),
                          NetMember{other.id, QString()}, netOfWire(other));
            }
        }
    }
    return found;
}

} // namespace ppcb
