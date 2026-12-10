// The check that a drag of wires or objects joins on the sheet what the
// user meant, and nothing else: which pins, power symbols and labels are
// one net after it, against what the user's own edit makes of them.

#include "wiringdetail.h"

#include <QHash>

#include <algorithm>
#include <numeric>

namespace ppcb {

using namespace wiring;

namespace {

// A thing of a net on a sheet: a pin, a power symbol or a label, by a key
// that stays the same across an edit; 'name' joins those of one name, as
// nets() joins them; 'owner' is the object it is of; 'bodyEnd' the other
// end of a pin's line, 'at' for a label (pinJoinsWire()).
struct NetThing
{
    QString key;
    Point at;
    QString name;
    ObjectId owner;
    Point bodyEnd;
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
                       pin.owner, pin.bodyEnd});
    }
    for (const Label &label : sheet.labels)
        things.append({QStringLiteral("label.") + QString::number(label.id.value), label.at,
                       label.text, label.id, label.at});
    return things;
}

// The net of each thing of 'meant.sheet' (netThings()), by its key, as one
// number per net: joined as nets() joins them, apart from what MeantNets
// keeps apart, and with its links.
QHash<QString, int> netsByThing(const MeantNets &meant, const Library &library)
{
    const Sheet &sheet = meant.sheet;
    const QList<NetThing> things = netThings(sheet, library);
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
    // moved at a point a link left, and a moved thing and a following wire
    // anywhere.
    const auto meetAt = [&](const Point &point, int node) {
        const bool atLeft = left.contains(point);
        const bool moved = isMoved(node);
        joinAt(point, node, [&](int other) {
            const bool otherMoved = isMoved(other);
            return !(atLeft && otherMoved != moved) && !(moved && isFollowing(other))
                   && !(otherMoved && isFollowing(node));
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
    QHash<QString, int> nets;
    for (int i = 0; i < things.size(); ++i)
        nets.insert(things.at(i).key, root(i));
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

} // namespace ppcb
