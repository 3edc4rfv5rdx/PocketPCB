// Wires following the objects moved, turned or mirrored on a sheet, with
// the labels and marks on them (withWiresFollowing()).

#include "wiringdetail.h"

#include <QHash>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <optional>

namespace ppcb {

using namespace wiring;

namespace {

// The point 'p' of segment a-b carried to segment 'a2'-'b2', the same share
// of the way along it. Exact for segments of the same length, which is what
// a move, a turn or a mirror leaves.
Point carriedAlong(const Point &a, const Point &b, const Point &a2, const Point &b2,
                   const Point &p)
{
    const qint64 length = qMax(std::llabs(b.x - a.x), std::llabs(b.y - a.y));
    if (length == 0)
        return a2;
    const qint64 along = qMax(std::llabs(p.x - a.x), std::llabs(p.y - a.y));
    return Point{a2.x + Coord((b2.x - a2.x) * along / length),
                 a2.y + Coord((b2.y - a2.y) * along / length)};
}

// The middle of 'u' and 'v' on the pin grid, strictly between them; on
// half of it where the pin grid has none; 'u' where neither has.
Coord middleBetween(Coord u, Coord v)
{
    const Coord low = qMin(u, v);
    const Coord high = qMax(u, v);
    for (const Coord grid : {PIN_GRID, PIN_GRID / 2}) {
        const Coord middle = Coord(std::llround(double(low + high) / 2 / double(grid))) * grid;
        if (middle > low && middle < high)
            return middle;
    }
    return u;
}

// The wire 'points' with its last point taken to 'to' as a rubber band:
// when its last segment is level or upright and the one before it square to
// it, the last segment goes across with the end and the one before grows or
// shrinks; a last segment with nothing square before it only grows or
// shrinks when the end goes along it, else steps across to it halfway (a
// Z), so that it still comes in the way it came; a slanted one, as a wire
// entering a bus, goes whole with the end, the wire before it stretched to
// it the same way; alone, it is led on from its first point with one bend.
// Where 'to' is a pin, whose line is level when 'levelInto' holds, a last
// segment square to that line goes on with one bend into it instead.
QList<Point> stretchedTo(const QList<Point> &points, const Point &to,
                         std::optional<bool> levelInto = std::nullopt)
{
    const int m = int(points.size());
    if (m < 2 || points.last() == to)
        return points;
    QList<Point> p = points;
    const Point a = p.at(m - 2);
    const Point e = p.last();
    const bool level = a.y == e.y;
    const bool upright = a.x == e.x;
    const Point d = to - e;
    if (levelInto && level != upright && (*levelInto ? upright : level)) {
        const Point corner = *levelInto ? Point{e.x, to.y} : Point{to.x, e.y};
        return straightened(p + QList<Point>{corner, to});
    }
    if (m >= 3 && (level || upright)) {
        const Point b = p.at(m - 3);
        if (level ? b.x == a.x : b.y == a.y) {
            p[m - 2] = level ? Point{a.x, a.y + d.y} : Point{a.x + d.x, a.y};
            p[m - 1] = to;
            return straightened(p);
        }
    }
    p.removeLast();
    if (level || upright) {
        if (level ? d.y == 0 : d.x == 0) {
            p.append(to);
        } else if (level) {
            const Coord middle = middleBetween(a.x, to.x);
            p += QList<Point>{Point{middle, a.y}, Point{middle, to.y}, to};
        } else {
            const Coord middle = middleBetween(a.y, to.y);
            p += QList<Point>{Point{a.x, middle}, Point{to.x, middle}, to};
        }
        return straightened(p);
    }
    if (m >= 3) {
        p = stretchedTo(p, a + d);
        p.append(to);
        return straightened(p);
    }
    return straightened(p + wireRoute(a, to, false, false));
}

// The wire 'points', moved by the user, with its last point led to 'to',
// where what it lay on holds it: the wire stays where it was put; going on
// along its last segment the end only goes further or less far, else a leg
// goes across from it and then along to 'to'.
QList<Point> extendedTo(const QList<Point> &points, const Point &to)
{
    const int m = int(points.size());
    if (m < 2 || points.last() == to)
        return points;
    QList<Point> p = points;
    const Point a = p.at(m - 2);
    const Point e = p.last();
    if ((a.y == e.y && to.y == e.y) || (a.x == e.x && to.x == e.x)) {
        p.last() = to;
    } else if (a.y == e.y) {
        p += QList<Point>{Point{e.x, to.y}, to};
    } else if (a.x == e.x) {
        p += QList<Point>{Point{to.x, e.y}, to};
    } else {
        p += wireRoute(e, to, false, false);
    }
    return straightened(p);
}

// The wire 'points' with its last point dragged to 'to' as it is drawn: a
// last segment with a square segment before it goes across with the end
// (stretchedTo()), any other only goes further or less far along itself,
// or a corner leads across to the end (extendedTo()).
QList<Point> drawnTo(const QList<Point> &points, const Point &to)
{
    const int m = int(points.size());
    if (m >= 3) {
        const Point b = points.at(m - 3);
        const Point a = points.at(m - 2);
        const Point e = points.last();
        if ((a.y == e.y && b.x == a.x && b.y != a.y) || (a.x == e.x && b.y == a.y && b.x != a.x))
            return stretchedTo(points, to);
    }
    return extendedTo(points, to);
}

// The wire 'points' with its first point taken to 'first' and its last to
// 'last' by 'way', told which end it takes (stretchedTo() or extendedTo()),
// the last first.
QList<Point> withEndsAt(
    const QList<Point> &points, const Point &first, const Point &last,
    const std::function<QList<Point>(const QList<Point> &, const Point &, bool last)> &way)
{
    QList<Point> p = way(points, last, true);
    if (p.size() < 2)
        return p;
    std::reverse(p.begin(), p.end());
    p = way(p, first, false);
    std::reverse(p.begin(), p.end());
    return p;
}

// True when two segments of 'points' that do not follow each other share a
// stretch: the wire runs back over itself.
bool overlapsItself(const QList<Point> &points)
{
    for (int i = 1; i < points.size(); ++i) {
        for (int j = i + 2; j < points.size(); ++j) {
            if (overlap(points.at(i - 1), points.at(i), points.at(j - 1), points.at(j)))
                return true;
        }
    }
    return false;
}

// A pin of a moved component: where its end was and where it went, and the
// other end of its line then and now (pinJoinsWire()).
struct MovedPin
{
    Point from;
    Point to;
    Point fromBodyEnd;
    Point toBodyEnd;
};

// The pins of the components 'moved' of 'before', each with where it is in
// 'after', by owner and order; the pins of the others into 'still'.
QList<MovedPin> movedPinsOf(const Sheet &before, const Sheet &after, const QSet<ObjectId> &moved,
                            const Library &library, QList<SheetPin> &still)
{
    QHash<ObjectId, QList<SheetPin>> pinsNow;
    for (const SheetPin &pin : sheetPins(after, library)) {
        if (moved.contains(pin.owner))
            pinsNow[pin.owner].append(pin);
    }
    QList<MovedPin> pins;
    QHash<ObjectId, int> taken;
    for (const SheetPin &pin : sheetPins(before, library)) {
        const QList<SheetPin> now = pinsNow.value(pin.owner);
        const int index = taken[pin.owner]++;
        if (index < now.size())
            pins.append({pin.at, now.at(index).at, pin.bodyEnd, now.at(index).bodyEnd});
        else
            still.append(pin);
    }
    return pins;
}

// 'before' and 'after' with their wires cut as runs are (withWiresAsRuns()),
// alike in both: at each point inside a wire of 'before' where a wire ends
// or a pin joins it, the moved wires of 'after' where that point went with
// them. The buses laid as wires, 'busLines', are not cut: the wires on one
// are not joined through it. 'pieceOf' gets the wire each new piece was cut
// from.
std::pair<Sheet, Sheet> cutAsRuns(const Sheet &sheetBefore, const Sheet &sheetAfter,
                                  const QSet<ObjectId> &moved, const Library &library,
                                  const QSet<ObjectId> &busLines,
                                  QHash<ObjectId, ObjectId> &pieceOf)
{
    Sheet before = sheetBefore;
    Sheet after = sheetAfter;
    QList<QPair<Point, Point>> nodes;
    for (const Wire &wire : std::as_const(before.wires)) {
        if (wire.points.size() < 2)
            continue;
        nodes.append(qMakePair(wire.points.first(), wire.points.first()));
        nodes.append(qMakePair(wire.points.last(), wire.points.last()));
    }
    for (const SheetPin &pin : sheetPins(before, library))
        nodes.append(qMakePair(pin.at, pin.bodyEnd));
    for (const auto &[at, bodyEnd] : std::as_const(nodes)) {
        for (int i = 0; i < before.wires.size(); ++i) {
            const Wire wire = before.wires.at(i);
            if (busLines.contains(wire.id) || !passesThrough(wire, at)
                || !pinJoinsWire(at, bodyEnd, wire.points))
                continue;
            int j = 0;
            while (j < after.wires.size() && after.wires.at(j).id != wire.id)
                ++j;
            // Where the point is on the wire in 'after'.
            Point there = at;
            if (j < after.wires.size() && moved.contains(pieceOf.value(wire.id, wire.id))
                && after.wires.at(j).points.size() == wire.points.size()) {
                const QList<Point> &now = after.wires.at(j).points;
                for (int k = 1; k < wire.points.size(); ++k) {
                    if (isOnSegment(wire.points.at(k - 1), wire.points.at(k), at)) {
                        there = carriedAlong(wire.points.at(k - 1), wire.points.at(k),
                                             now.at(k - 1), now.at(k), at);
                        break;
                    }
                }
            }
            const ObjectId restId = newObjectId();
            pieceOf.insert(restId, pieceOf.value(wire.id, wire.id));
            splitAt(before.wires, i, at, restId);
            if (j < after.wires.size() && passesThrough(after.wires.at(j), there))
                splitAt(after.wires, j, there, restId);
        }
    }
    return {before, after};
}

// The wires of 'before' laid again where the objects 'moved' have gone in
// 'after' (see withWiresFollowing()), as runs from node to node: each node
// goes where what moved there takes it, and each run between nodes follows
// its ends as a rubber band.
class RunsFollowing
{
public:
    RunsFollowing(const Sheet &sheetBefore, const Sheet &sheetAfter, const QSet<ObjectId> &moved,
                  const Library &library, const QSet<ObjectId> &busLines,
                  const QList<PulledEnd> &pulls = {})
        : m_original(sheetAfter),
          m_cut(cutAsRuns(sheetBefore, sheetAfter, moved, library, busLines, m_pieceOf)),
          m_before(m_cut.first),
          m_after(m_cut.second),
          m_moved(withPieces(moved, m_pieceOf)),
          m_library(library),
          m_busLines(busLines),
          m_movedPins(movedPinsOf(m_before, m_after, moved, library, m_stillPins))
    {
        for (const Wire &wire : m_before.wires)
            m_wiresBefore.insert(wire.id, &wire);
        for (const Wire &wire : m_after.wires)
            m_wiresAfter.insert(wire.id, &wire);
        // Each end pulled is on the piece of its wire that ends where it was.
        for (const PulledEnd &pull : pulls) {
            const Wire *was = findById(sheetBefore.wires, pull.wire);
            if (was == nullptr || was->points.size() < 2)
                continue;
            const Point at = pull.last ? was->points.last() : was->points.first();
            for (const Wire &wire : m_before.wires) {
                if (wire.points.size() >= 2 && m_pieceOf.value(wire.id, wire.id) == pull.wire
                    && (pull.last ? wire.points.last() : wire.points.first()) == at) {
                    m_pulled.insert(qMakePair(wire.id, pull.last), pull.to);
                    if (pull.asDrawn)
                        m_drawn.insert(qMakePair(wire.id, pull.last));
                }
            }
        }
    }

    Sheet result()
    {
        findNodes();
        placeNodes();
        layRuns();
        dropHooks();
        addTies();
        cutWhereJoined();
        Sheet result = m_after;
        result.wires = joinedAgain();
        result.wires.removeIf([](const Wire &wire) { return wire.points.size() < 2; });
        return result;
    }

private:
    // An end of a wire of 'before': its index there, and whether it is its
    // last point.
    using End = QPair<int, bool>;

    // A point where runs end: what lies on it, and where it goes.
    struct Node
    {
        Point at;
        // The ends of the wires not moved, which follow it.
        QList<End> free;
        // The ends of the moved wires, which go with them.
        QList<End> movedEnds;
        // The moved pins there, by index into 'm_movedPins'.
        QList<int> pins;
        // Where the ends there go with a moved bus they lie on.
        QList<Point> carried;
        // A pin left in place holds it, or a bus laid as a wire not moved.
        bool fixed = false;
        // It lies on a bus left in place, which holds it unless what moved
        // takes it along that bus.
        bool onBus = false;
        // A moved wire passed through it and a pin left in place held it:
        // it goes with the wire, and the pin gets a wire of its own to it.
        bool tiesStill = false;
        // It is at the bottom of a step of its two wires and goes back the
        // way they come from (comesFrom()): their last segments go across
        // with it, the step shrinking, whatever the line of the pin.
        bool stepShrinks = false;
        std::optional<Point> target;
    };

    const Sheet m_original;
    // The wire each piece cut off by cutAsRuns() was cut from.
    QHash<ObjectId, ObjectId> m_pieceOf;
    const std::pair<Sheet, Sheet> m_cut;
    const Sheet &m_before;
    const Sheet &m_after;
    // The objects moved, with the pieces cut off the moved wires.
    const QSet<ObjectId> m_moved;
    const Library &m_library;
    const QSet<ObjectId> m_busLines;
    QList<SheetPin> m_stillPins;
    const QList<MovedPin> m_movedPins;
    QHash<ObjectId, const Wire *> m_wiresBefore;
    QHash<ObjectId, const Wire *> m_wiresAfter;
    // The ends the user pulled off their nodes, by wire and whether it is
    // the last end, with where each goes.
    QHash<QPair<ObjectId, bool>, Point> m_pulled;
    // Those of them the wire is led to as drawn, a leg added (extendedTo()),
    // not stretched.
    QSet<QPair<ObjectId, bool>> m_drawn;
    // The ends of branches that slide along their line without their node,
    // past the next one or where other wires hold their own, by wire and
    // whether it is the last end, with where each goes (slidThrough()).
    QHash<QPair<ObjectId, bool>, Point> m_slid;
    // Where the ends of moved wires stay on a wire left as it is (heldAt()).
    QList<Point> m_heldOn;
    QList<Node> m_nodes;
    QHash<quint64, int> m_nodeAt;
    // The wires as they are laid.
    QList<Wire> m_laid;
    // The moved pins, by index into 'm_movedPins', whose run could not be
    // laid, each with where the run's other end is held (untieFromPin()).
    QList<QPair<Point, int>> m_untied;

    static QSet<ObjectId> withPieces(const QSet<ObjectId> &moved,
                                     const QHash<ObjectId, ObjectId> &pieceOf)
    {
        QSet<ObjectId> result = moved;
        for (auto it = pieceOf.cbegin(); it != pieceOf.cend(); ++it) {
            if (moved.contains(it.value()))
                result.insert(it.key());
        }
        return result;
    }

    int nodeIndex(const Point &point)
    {
        const auto found = m_nodeAt.constFind(key(point));
        if (found != m_nodeAt.constEnd())
            return *found;
        Node node;
        node.at = point;
        m_nodes.append(node);
        m_nodeAt.insert(key(point), int(m_nodes.size()) - 1);
        return int(m_nodes.size()) - 1;
    }

    Point endOf(const End &end) const
    {
        const QList<Point> &p = m_before.wires.at(end.first).points;
        return end.second ? p.last() : p.first();
    }

    // The way the wire of 'end' leaves its point.
    Point legOf(const End &end) const
    {
        const QList<Point> &p = m_before.wires.at(end.first).points;
        return end.second ? p.at(p.size() - 2) - p.last() : p.at(1) - p.first();
    }

    // Where the moved wire of 'end' has taken that end in 'after'.
    Point movedEnd(const End &end) const
    {
        const Wire &was = m_before.wires.at(end.first);
        const Wire *now = m_wiresAfter.value(was.id);
        if (now == nullptr || now->points.size() < 2)
            return endOf(end);
        return end.second ? now->points.last() : now->points.first();
    }

    // Where 'point', an end of a wire of 'before', goes.
    Point targetOf(const Point &point) const
    {
        const auto found = m_nodeAt.constFind(key(point));
        if (found == m_nodeAt.constEnd())
            return point;
        return m_nodes.at(*found).target.value_or(point);
    }

    // Where the end of the wire 'id' of 'before' at 'point', its last when
    // 'last', goes: where it was pulled to or slid to without its node,
    // else where its node goes.
    Point endTarget(const ObjectId &id, bool last, const Point &point) const
    {
        const QPair<ObjectId, bool> end = qMakePair(id, last);
        return m_pulled.value(end, m_slid.value(end, targetOf(point)));
    }

    // Where the end at 'point' of a moved wire, which took it to 'now', is
    // held: where its node goes (targetOf()), unless 'now' lies on a wire
    // not moved that ends there and stays as it is, which joins it there.
    Point heldAt(const Point &point, const Point &now) const
    {
        const Point target = targetOf(point);
        const auto found = m_nodeAt.constFind(key(point));
        if (target == now || found == m_nodeAt.constEnd())
            return target;
        for (const End &end : m_nodes.at(*found).free) {
            const QList<Point> &p = m_before.wires.at(end.first).points;
            if (isOnWire(p, now) && targetOf(p.first()) == p.first()
                && targetOf(p.last()) == p.last())
                return now;
        }
        return target;
    }

    // Where the end of the wire 'id' of 'before' at 'point', its last when
    // 'last', goes into a moved pin, or is pulled onto a pin, whether the
    // line of that pin is level; nothing for any other end.
    std::optional<bool> levelInto(const ObjectId &id, bool last, const Point &point) const
    {
        const auto pulled = m_pulled.constFind(qMakePair(id, last));
        if (pulled != m_pulled.constEnd()) {
            for (const SheetPin &pin : m_stillPins) {
                if (pin.at == *pulled && pin.bodyEnd != pin.at)
                    return pin.bodyEnd.y == pin.at.y;
            }
            return std::nullopt;
        }
        const auto found = m_nodeAt.constFind(key(point));
        if (found == m_nodeAt.constEnd() || !m_nodes.at(*found).target)
            return std::nullopt;
        const Node &node = m_nodes.at(*found);
        if (node.stepShrinks)
            return std::nullopt;
        for (const int k : node.pins) {
            const MovedPin &pin = m_movedPins.at(k);
            if (pin.to == *node.target && pin.toBodyEnd != pin.to)
                return pin.toBodyEnd.y == pin.to.y;
        }
        return std::nullopt;
    }

    // The nodes of 'before' and what lies on each.
    void findNodes()
    {
        for (int i = 0; i < m_before.wires.size(); ++i) {
            const Wire &wire = m_before.wires.at(i);
            if (wire.points.size() < 2)
                continue;
            for (const bool last : {false, true}) {
                if (m_pulled.contains(qMakePair(wire.id, last)))
                    continue;
                const int n = nodeIndex(last ? wire.points.last() : wire.points.first());
                (m_moved.contains(wire.id) ? m_nodes[n].movedEnds : m_nodes[n].free)
                    .append(End(i, last));
            }
        }
        for (int k = 0; k < m_movedPins.size(); ++k) {
            if (m_movedPins.at(k).to != m_movedPins.at(k).from)
                m_nodes[nodeIndex(m_movedPins.at(k).from)].pins.append(k);
        }
        for (Node &node : m_nodes) {
            node.onBus = isOnBus(m_before, node.at);
            node.fixed = std::any_of(m_stillPins.cbegin(), m_stillPins.cend(),
                                        [&node](const SheetPin &pin) { return pin.at == node.at; });
            for (const Wire &wire : m_before.wires) {
                if (!passesThrough(wire, node.at))
                    continue;
                // On a bus laid as a wire: a moved one carries the ends on
                // it, one left in place holds a moved end.
                const Wire *now = m_wiresAfter.value(wire.id);
                if (!m_moved.contains(wire.id)) {
                    if (!node.movedEnds.isEmpty())
                        node.fixed = true;
                    continue;
                }
                if (now == nullptr || now->points.size() != wire.points.size())
                    continue;
                for (int k = 1; k < wire.points.size(); ++k) {
                    if (isOnSegment(wire.points.at(k - 1), wire.points.at(k), node.at)) {
                        node.carried.append(carriedAlong(wire.points.at(k - 1), wire.points.at(k),
                                                         now->points.at(k - 1), now->points.at(k),
                                                         node.at));
                        break;
                    }
                }
            }
        }
    }

    // The two ends of 'ends' that make one straight line through the node,
    // level or upright, as indexes into 'ends', and square to the wire of
    // 'branch' when given; none when there are no such two.
    std::optional<QPair<int, int>> lineOf(const QList<End> &ends,
                                          const std::optional<End> &branch = std::nullopt) const
    {
        for (int a = 0; a < ends.size(); ++a) {
            for (int b = a + 1; b < ends.size(); ++b) {
                const Point legA = legOf(ends.at(a));
                const Point legB = legOf(ends.at(b));
                if (branch && dot(legOf(*branch), legA) != 0)
                    continue;
                if ((legA.x == 0 || legA.y == 0) && cross(legA, legB) == 0 && dot(legA, legB) < 0)
                    return qMakePair(a, b);
            }
        }
        return std::nullopt;
    }

    // Where the node 'node' on the line of its two wires 'line' slides when
    // pulled by 'pull': along the line as far as the pull goes its way, no
    // further than the first segment of the wire it slides into reaches.
    Point slidAlong(const Node &node, const QPair<int, int> &line, const Point &pull) const
    {
        const Point leg = legOf(node.free.at(line.first));
        Point along = leg.y == 0 ? Point{pull.x, 0} : Point{0, pull.y};
        for (const int index : {line.first, line.second}) {
            const Point way = legOf(node.free.at(index));
            const qint64 room = std::llabs(way.x) + std::llabs(way.y);
            if (dot(way, along) > 0 && std::llabs(along.x) + std::llabs(along.y) > room)
                along = way;
        }
        return node.at + along;
    }

    // 'to', where an end at the node 'node' slides along the level or
    // upright line it is on, or, where a wire of another net or a bus lies
    // there, which that end would join, the first point back towards the
    // node, on half the pin grid, where none does; the node itself when
    // there is none.
    Point slidClear(const Node &node, const Point &to) const
    {
        QSet<ObjectId> net;
        for (const End &end : node.free)
            net.unite(joinedWires(m_before, m_before.wires.at(end.first).id, m_busLines));
        const Coord step = PIN_GRID / 2;
        Point at = to;
        while (at != node.at && liesOnOther(m_after, net, at)) {
            const Point back = node.at - at;
            at = at + Point{sign(back.x) * qMin<Coord>(step, std::llabs(back.x)),
                            sign(back.y) * qMin<Coord>(step, std::llabs(back.y))};
        }
        return at;
    }

    // True when the wire of 'end' comes to its last segment from a corner,
    // square to it, and from the side 'pull' goes to.
    bool comesFrom(const End &end, const Point &pull) const
    {
        QList<Point> p = m_before.wires.at(end.first).points;
        if (!end.second)
            std::reverse(p.begin(), p.end());
        const int m = int(p.size());
        if (m < 3)
            return false;
        const Point leg = p.at(m - 3) - p.at(m - 2);
        return dot(leg, p.at(m - 1) - p.at(m - 2)) == 0 && dot(leg, pull) > 0;
    }

    // The node at the other end of the wire of 'end'; -1 for none.
    int farNode(const End &end) const
    {
        const QList<Point> &p = m_before.wires.at(end.first).points;
        return m_nodeAt.value(key(end.second ? p.first() : p.last()), -1);
    }

    // Where a branch ending on the node 'node' of the line 'line' slides
    // when pulled by 'pull': as slidAlong(), but on through the nodes on the
    // line as far as the line goes on straight and stays where it is.
    Point slidThrough(const Node &node, const QPair<int, int> &line, const Point &pull) const
    {
        const Point leg = legOf(node.free.at(line.first));
        const Point along = leg.y == 0 ? Point{pull.x, 0} : Point{0, pull.y};
        Point reached = slidAlong(node, line, pull);
        if (reached == node.at + along)
            return reached;
        End end = node.free.at(dot(leg, along) > 0 ? line.first : line.second);
        while (true) {
            // The line goes on from the far end of a straight wire only, one
            // that goes nowhere but along the line.
            const int n = farNode(end);
            if (n < 0 || m_before.wires.at(end.first).points.size() != 2
                || cross(along, farShift(end)) != 0)
                return reached;
            const Node &next = m_nodes.at(n);
            const auto on = std::find_if(next.free.cbegin(), next.free.cend(), [&](const End &e) {
                return cross(legOf(e), along) == 0 && dot(legOf(e), along) > 0;
            });
            if (on == next.free.cend())
                return reached;
            // Where the first segment of the next wire ends: its far end may
            // go along its last segment, which leaves its corners.
            const End far(on->first, !on->second);
            const Point shift = farShift(*on);
            if (cross(legOf(far), shift) != 0)
                return reached;
            Point stop = next.at + legOf(*on);
            if (m_before.wires.at(on->first).points.size() == 2)
                stop = stop + shift;
            if (dot(stop - reached, along) <= 0)
                return reached;
            if (dot(node.at + along - stop, along) <= 0)
                return node.at + along;
            reached = stop;
            end = *on;
        }
    }

    // True when the line 'line' of the node 'node', which stays, still
    // reaches 'to', where slidAlong() slides a branch on it: the wire there
    // goes nowhere but along itself, and not back past 'to'.
    bool staysUnder(const Node &node, const QPair<int, int> &line, const Point &to) const
    {
        const Point along = to - node.at;
        const bool first = dot(legOf(node.free.at(line.first)), along) > 0;
        const End end = node.free.at(first ? line.first : line.second);
        const Point shift = farShift(end);
        if (cross(legOf(End(end.first, !end.second)), shift) != 0)
            return false;
        return m_before.wires.at(end.first).points.size() != 2
               || dot(node.at + legOf(end) + shift - to, along) >= 0;
    }

    // How far the far end of the wire of 'end' goes.
    Point farShift(const End &end) const
    {
        const Point far = endOf(End(end.first, !end.second));
        return endTarget(m_before.wires.at(end.first).id, !end.second, far) - far;
    }

    // How far the far end of a straight line of wires goes, the line
    // leaving the node 'from' by the wire of 'end' and going on straight
    // through each node not placed yet: where it stops, a node placed
    // already goes where it was placed, any other stays. Nothing when the
    // line comes back round or ends on nothing.
    std::optional<Point> lineEndShift(int from, End end) const
    {
        QSet<int> seen = {from};
        while (true) {
            const int n = farNode(end);
            if (n < 0 || seen.contains(n))
                return std::nullopt;
            seen.insert(n);
            const Node &node = m_nodes.at(n);
            if (node.target)
                return *node.target - node.at;
            const End arrived(end.first, !end.second);
            const int at = int(node.free.indexOf(arrived));
            const std::optional<QPair<int, int>> line = lineOf(node.free);
            if (at < 0 || !line || (line->first != at && line->second != at))
                return Point();
            end = node.free.at(line->first == at ? line->second : line->first);
        }
    }

    // Where each node goes: a node held by a pin left in place stays, but
    // for one a moved wire only passed through, which goes with it, and so
    // does one on a bus unless what moved takes it along the bus, or it is
    // where a wire alone enters the bus, which slides along it; one
    // that what moved takes goes with it, or slides along the line of the
    // two wires through it, when that is all that lies on it (slidAlong()),
    // but with a pin going back out of a step of those two it goes whole;
    // one on a straight line of wires whose two far ends go the same way
    // goes with them; one where a straight wire square to such a line ends,
    // whose other end goes, slides along the line with it, or, past the
    // next node or with more wires ending there, that wire's end alone does
    // (slidThrough()); any other stays.
    void placeNodes()
    {
        for (Node &node : m_nodes) {
            QList<Point> drives;
            for (const int k : std::as_const(node.pins))
                drives.append(m_movedPins.at(k).to);
            for (const End &end : std::as_const(node.movedEnds))
                drives.append(movedEnd(end));
            drives += node.carried;
            const bool passedThrough = node.free.isEmpty() && node.movedEnds.size() >= 2
                                       && node.pins.isEmpty() && node.carried.isEmpty();
            if (node.fixed && !node.onBus && passedThrough) {
                node.target = drives.first();
                node.tiesStill = true;
            } else if (node.fixed
                       || (node.onBus
                           && (drives.isEmpty() || !isOnBus(m_after, drives.first())))) {
                node.target = node.at;
            } else if (!drives.isEmpty()) {
                const std::optional<QPair<int, int>> line =
                    node.free.size() == 2 ? lineOf(node.free) : std::nullopt;
                const Point to = drives.first();
                const Point slid = line ? slidAlong(node, *line, to - node.at) : to;
                // Not past the corners of the step, where its wires would
                // run over each other.
                node.stepShrinks =
                    line && !node.pins.isEmpty() && (slid.x == to.x || slid.y == to.y)
                    && comesFrom(node.free.first(), to - node.at)
                    && comesFrom(node.free.last(), to - node.at);
                // Where the pin itself goes is the user's.
                node.target = node.stepShrinks || slid == to ? to : slidClear(node, slid);
            }
        }
        // A wire entering a bus, alone on its point there, whose other end
        // goes: the point slides along the bus by as much of the move as goes
        // along it, staying on the bus.
        for (Node &node : m_nodes) {
            if (!node.onBus || node.fixed || node.free.size() != 1 || !node.movedEnds.isEmpty()
                || !node.pins.isEmpty() || !node.carried.isEmpty() || node.target != node.at)
                continue;
            const End end = node.free.first();
            const QList<Point> &p = m_before.wires.at(end.first).points;
            const Point far = end.second ? p.first() : p.last();
            const Point pull = endTarget(m_before.wires.at(end.first).id, !end.second, far) - far;
            for (const Bus &bus : m_before.buses) {
                for (int k = 1; k < bus.points.size(); ++k) {
                    const Point &a = bus.points.at(k - 1);
                    const Point &b = bus.points.at(k);
                    if (!isOnSegment(a, b, node.at) || (a.x != b.x && a.y != b.y))
                        continue;
                    const Point slid = node.at + (a.y == b.y ? Point{pull.x, 0} : Point{0, pull.y});
                    if (slid != node.at && isOnSegment(a, b, slid))
                        node.target = slid;
                }
            }
        }
        // A node on a straight line of wires whose two far ends go the same
        // way goes that way too: the line goes whole.
        QHash<int, Point> shifted;
        for (int n = 0; n < m_nodes.size(); ++n) {
            const Node &node = m_nodes.at(n);
            if (node.target)
                continue;
            const std::optional<QPair<int, int>> line = lineOf(node.free);
            if (!line)
                continue;
            const std::optional<Point> one = lineEndShift(n, node.free.at(line->first));
            const std::optional<Point> other = lineEndShift(n, node.free.at(line->second));
            if (one && other && *one == *other && *one != Point())
                shifted.insert(n, node.at + *one);
        }
        for (auto it = shifted.cbegin(); it != shifted.cend(); ++it)
            m_nodes[it.key()].target = it.value();
        // A node on a straight line of wires, one of them a straight wire
        // whose far end the user pulls along the line onto the node or past
        // it: the wire shrinks away under it, and it goes to that end.
        for (Node &node : m_nodes) {
            if (node.target)
                continue;
            const std::optional<QPair<int, int>> line = lineOf(node.free);
            if (!line)
                continue;
            for (const int side : {line->first, line->second}) {
                const End end = node.free.at(side);
                const QList<Point> &p = m_before.wires.at(end.first).points;
                const Point far = end.second ? p.first() : p.last();
                const ObjectId id = m_before.wires.at(end.first).id;
                const Point to = endTarget(id, !end.second, far);
                if (p.size() == 2 && m_pulled.contains(qMakePair(id, !end.second)) && to != far && cross(far - node.at, to - node.at) == 0
                    && dot(far - node.at, to - node.at) <= 0) {
                    node.target = to;
                    break;
                }
            }
        }
        // A branch square to a line, whose far end goes: its node slides;
        // past the next node, or where other wires end there too, the branch
        // goes alone, and they and the line stay.
        for (Node &node : m_nodes) {
            if (node.target || node.free.size() < 3)
                continue;
            for (const End &end : std::as_const(node.free)) {
                const std::optional<QPair<int, int>> line = lineOf(node.free, end);
                if (!line || m_before.wires.at(end.first).points.size() != 2)
                    continue;
                const Point far = endOf(End(end.first, !end.second));
                const Point pull = targetOf(far) - far;
                const Point within = slidAlong(node, *line, pull);
                const Point to = slidThrough(node, *line, pull);
                const Point clear = slidClear(node, to);
                if (clear == node.at)
                    continue;
                if (to == within && node.free.size() == 3) {
                    node.target = clear;
                    break;
                }
                if (to != within || staysUnder(node, *line, clear))
                    m_slid.insert(qMakePair(m_before.wires.at(end.first).id, end.second), clear);
            }
        }
    }

    // The points inside the wire 'index' of 'm_laid' that must stay on it
    // when it is laid round something: those the ends of other wires lay on
    // in 'before' (a bus laid as a wire), and, where it runs now, those the
    // branches slid to (m_slid) and the ends of the moved wires left on it
    // (m_heldOn).
    QList<Point> keptOn(int index) const
    {
        QList<Point> kept;
        const Wire &laid = m_laid.at(index);
        const auto keep = [&kept](const Wire &wire, const Point &point) {
            if (passesThrough(wire, point) && !kept.contains(point))
                kept.append(point);
        };
        if (const Wire *wire = m_wiresBefore.value(laid.id)) {
            for (const Wire &other : m_before.wires) {
                if (other.id == laid.id || other.points.size() < 2)
                    continue;
                keep(*wire, other.points.first());
                keep(*wire, other.points.last());
            }
        }
        for (auto it = m_slid.cbegin(); it != m_slid.cend(); ++it) {
            if (it.key().first != laid.id)
                keep(laid, it.value());
        }
        for (const Point &point : m_heldOn)
            keep(laid, point);
        return kept;
    }

    // What the wire 'index' of 'm_laid' keeps off where it is laid, the
    // wires 'left' out, which are still to be laid again.
    // Its own, which it may join, are the wires joined to it at its ends,
    // and for a moved wire where the user put them, one through another, as
    // Obstacles::laying() finds them: not those it only comes onto where it
    // is laid now.
    Obstacles obstaclesFor(int index, const QSet<ObjectId> &left = {}) const
    {
        const Wire &laid = m_laid.at(index);
        Sheet now = m_after;
        now.wires = m_laid;
        now.wires.removeIf([&](const Wire &wire) {
            return left.contains(wire.id) && wire.id != laid.id;
        });
        Obstacles obstacles = obstaclesOf(now, m_library, m_busLines)
                                  .laying(now, laid.id);
        obstacles.own = {laid.id};
        if (laid.points.size() < 2)
            return obstacles;
        // It passes the ends that must stay on it.
        const QList<Point> kept = keptOn(index);
        obstacles.ends.removeIf([&kept](const auto &end) { return kept.contains(end.second); });
        QList<Point> ends = {laid.points.first(), laid.points.last()};
        const Wire *put = m_wiresAfter.value(laid.id);
        if (m_moved.contains(laid.id) && put != nullptr && put->points.size() >= 2)
            ends += QList<Point>{put->points.first(), put->points.last()};
        QSet<ObjectId> notThrough = m_busLines;
        notThrough.insert(laid.id);
        for (const Wire &other : std::as_const(now.wires)) {
            if (other.id != laid.id && other.points.size() >= 2
                && std::any_of(ends.cbegin(), ends.cend(),
                               [&other](const Point &end) { return isOnWire(other, end); }))
                obstacles.own.unite(joinedWires(now, other.id, notThrough));
        }
        return obstacles;
    }

    // True when 'points', laid among 'obstacles', goes through no pin, body
    // or end of a wire it should not, runs along nothing, a bus neither,
    // nor back over itself, and keeps 'kept' on it.
    bool isFine(const QList<Point> &points, const QList<Point> &kept,
                const Obstacles &obstacles) const
    {
        if (points.size() < 2)
            return true;
        if (overlapsItself(points))
            return false;
        for (int i = 1; i < points.size(); ++i) {
            for (const auto &[a, b] : obstacles.buses) {
                if (overlap(points.at(i - 1), points.at(i), a, b))
                    return false;
            }
        }
        for (const Point &point : kept) {
            if (!isOnWire(points, point))
                return false;
        }
        return isClear(badness(points, obstacles));
    }

    // The best of 'ways' that are fine (isFine()): the one with the fewest
    // points, the first of those. Empty when none is.
    QList<Point> bestFine(const QList<QList<Point>> &ways, const QList<Point> &kept,
                          const Obstacles &obstacles) const
    {
        std::optional<QList<Point>> best;
        for (const QList<Point> &way : ways) {
            if (way.size() >= 2 && (!best || way.size() < best->size())
                && isFine(way, kept, obstacles))
                best = way;
        }
        return best.value_or(QList<Point>());
    }

    // The ways to lay 'points' on to 'to' from its first 'from' points and
    // more, on the grid and by hand, the more it keeps the earlier.
    static QList<QList<Point>> waysFrom(const QList<Point> &points, int from, const Point &to,
                                        const Obstacles &obstacles)
    {
        QList<QList<Point>> ways;
        for (int k = int(points.size()); k >= from; --k) {
            const QList<Point> kept = points.mid(0, k);
            const QList<Point> grid = gridLaidOn(kept, to, obstacles);
            if (!grid.isEmpty())
                ways.append(grid);
            ways += waysOn(kept, to);
        }
        return ways;
    }

    // The wire 'line' laid between its ends as it runs, from one of them up
    // to the last of the points 'kept' on it, and from there on round what
    // it runs into: the best fine way (bestFine()); empty when none is.
    QList<Point> laidPastKept(const QList<Point> &line, const QList<Point> &kept,
                              const Obstacles &obstacles) const
    {
        QList<QList<Point>> ways;
        for (const bool backwards : {false, true}) {
            QList<Point> points = line;
            if (backwards)
                std::reverse(points.begin(), points.end());
            for (int i = int(points.size()) - 1; i > 0; --i) {
                const Point a = points.at(i - 1);
                const Point b = points.at(i);
                std::optional<Point> farthest;
                for (const Point &point : kept) {
                    if (isOnSegment(a, b, point)
                        && (!farthest || dot(point - *farthest, b - a) > 0))
                        farthest = point;
                }
                if (!farthest || *farthest == a)
                    continue;
                QList<Point> start = points.mid(0, i);
                start.append(*farthest);
                for (QList<Point> &way :
                     waysFrom(start, int(start.size()), points.last(), obstacles)) {
                    if (backwards)
                        std::reverse(way.begin(), way.end());
                    ways.append(way);
                }
                break;
            }
        }
        return bestFine(ways, kept, obstacles);
    }

    // The wire 'base' laid to its new ends 'first' and 'last' instead, as
    // the best fine way (bestFine()) on the grid or by hand: with one end
    // going, kept from the other as far as it can be, or all of it, the
    // wire the user put there, when 'whole'; with both, anew between them,
    // or, when 'whole', led from each of its ends in turn. Empty when no
    // way is fine.
    QList<Point> laidRound(const QList<Point> &base, const Point &first, const Point &last,
                           const QList<Point> &kept, const Obstacles &obstacles, bool whole) const
    {
        const bool firstGoes = first != base.first();
        const bool lastGoes = last != base.last();
        if (firstGoes && lastGoes && !whole)
            return bestFine(waysFrom({first}, 1, last, obstacles), kept, obstacles);
        // The ways to lay 'points' on to 'to' in place of its last point,
        // or on from it when 'whole'.
        const auto ways = [&](const QList<Point> &points, const Point &to) {
            return whole ? waysFrom(points, int(points.size()), to, obstacles)
                         : waysFrom(points.mid(0, points.size() - 1), 1, to, obstacles);
        };
        QList<Point> points = base;
        if (lastGoes) {
            points = bestFine(ways(points, last), firstGoes ? QList<Point>() : kept, obstacles);
            if (points.isEmpty())
                return {};
        }
        if (firstGoes) {
            std::reverse(points.begin(), points.end());
            points = bestFine(ways(points, first), kept, obstacles);
            std::reverse(points.begin(), points.end());
        }
        return points;
    }

    // Each wire laid after its ends: a moved wire stays where it was put,
    // led back to where its ends are held; a wire not moved follows its
    // ends as a rubber band, shifted whole when both go the same way. The
    // moved ones first, as the others keep off them. Those that come onto
    // what they should not are laid round it, in turn, each keeping off
    // the others laid already and those that are fine. A wire a moved
    // component has come onto is laid round it too (layRoundMovedParts()).
    void layRuns()
    {
        m_laid = m_after.wires;
        QList<int> changed;
        QHash<int, QList<Point>> bases;
        // Where the ends of each wire changed go.
        QHash<int, QPair<Point, Point>> ends;
        for (const bool movedOnes : {true, false}) {
            for (int i = 0; i < m_laid.size(); ++i) {
                Wire &wire = m_laid[i];
                const Wire *was = m_wiresBefore.value(wire.id);
                if (was == nullptr || was->points.size() < 2 || wire.points.size() < 2
                    || m_moved.contains(wire.id) != movedOnes)
                    continue;
                const Point first = movedOnes
                                        ? heldAt(was->points.first(), wire.points.first())
                                        : endTarget(was->id, false, was->points.first());
                const Point last = movedOnes ? heldAt(was->points.last(), wire.points.last())
                                             : endTarget(was->id, true, was->points.last());
                if (movedOnes) {
                    if (first != targetOf(was->points.first()))
                        m_heldOn.append(first);
                    if (last != targetOf(was->points.last()))
                        m_heldOn.append(last);
                }
                QList<Point> base = movedOnes ? wire.points : was->points;
                if (base.first() == first && base.last() == last)
                    continue;
                // Both ends to one point: what it joined is joined there.
                if (first == last) {
                    wire.points.clear();
                    continue;
                }
                if (!movedOnes && first == was->points.last() && last == was->points.first())
                    continue;
                QList<Point> points;
                if (!movedOnes && first - base.first() == last - base.last()) {
                    for (const Point &point : base)
                        points.append(point + (first - base.first()));
                } else {
                    const Wire &old = *was;
                    points = withEndsAt(
                        base, first, last,
                        [&](const QList<Point> &p, const Point &to, bool atLast) {
                            if (movedOnes)
                                return extendedTo(p, to);
                            if (m_drawn.contains(qMakePair(old.id, atLast)))
                                return drawnTo(p, to);
                            return stretchedTo(
                                p, to,
                                levelInto(old.id, atLast,
                                          atLast ? old.points.last() : old.points.first()));
                        });
                }
                wire.points = points;
                changed.append(i);
                bases.insert(i, base);
                ends.insert(i, qMakePair(first, last));
            }
        }
        QSet<ObjectId> left;
        for (const int i : std::as_const(changed)) {
            if (!isFine(m_laid.at(i).points, keptOn(i), obstaclesFor(i)))
                left.insert(m_laid.at(i).id);
        }
        layRoundMovedParts(QSet<int>(changed.cbegin(), changed.cend()), left);
        for (const int i : std::as_const(changed)) {
            const ObjectId id = m_laid.at(i).id;
            if (!left.contains(id))
                continue;
            const QList<Point> kept = keptOn(i);
            const Obstacles obstacles = obstaclesFor(i, left);
            QList<Point> round =
                laidRound(bases.value(i), ends.value(i).first, ends.value(i).second, kept,
                          obstacles, m_moved.contains(id));
            if (round.isEmpty() && !m_moved.contains(id))
                round = laidPastKept(m_laid.at(i).points, kept, obstacles);
            if (!round.isEmpty())
                m_laid[i].points = round;
            else
                untieFromPin(i, bases.value(i), ends.value(i).first, ends.value(i).second);
            left.remove(id);
        }
    }

    // The bodies and pins of the components moved, as they are in 'sheet'.
    Obstacles movedPartsIn(const Sheet &sheet) const
    {
        Sheet parts;
        for (const Component &component : sheet.components) {
            if (m_moved.contains(component.id))
                parts.components.append(component);
        }
        return obstaclesOf(parts, m_library);
    }

    // Each wire left as it is, not 'changed', that a moved component has
    // come onto, its body over the wire or a pin along it, laid again round
    // it from as far along it as it is kept, keeping off the wires laid but
    // those 'left' to be laid again; left as it is when no way is fine.
    void layRoundMovedParts(const QSet<int> &changed, const QSet<ObjectId> &left)
    {
        const Obstacles now = movedPartsIn(m_after);
        const Obstacles then = movedPartsIn(m_before);
        if (now.bodies.isEmpty() && now.pins.isEmpty())
            return;
        for (int i = 0; i < m_laid.size(); ++i) {
            const Wire &wire = m_laid.at(i);
            if (changed.contains(i) || m_moved.contains(wire.id) || wire.points.size() < 2)
                continue;
            const Badness onNow = badness(wire.points, now);
            const Badness onThen = badness(wire.points, then);
            if (std::get<1>(onNow) <= std::get<1>(onThen) && std::get<2>(onNow) <= std::get<2>(onThen))
                continue;
            const Obstacles obstacles = obstaclesFor(i, left);
            const QList<Point> kept = keptOn(i);
            QList<Point> round =
                bestFine(waysFrom(wire.points.mid(0, wire.points.size() - 1), 1,
                                  wire.points.last(), obstacles),
                         kept, obstacles);
            if (round.isEmpty())
                round = laidPastKept(wire.points, kept, obstacles);
            if (!round.isEmpty())
                m_laid[i].points = round;
        }
    }

    // The wires laid that join what lies at 'point', one through another;
    // the buses laid as wires join nothing.
    QSet<ObjectId> netAt(const Point &point) const
    {
        Sheet laid;
        laid.wires = m_laid;
        QSet<ObjectId> net;
        for (const Wire &wire : m_laid) {
            if (wire.points.size() >= 2 && !m_busLines.contains(wire.id) && isOnWire(wire, point))
                net.unite(joinedWires(laid, wire.id, m_busLines));
        }
        return net.subtract(m_busLines);
    }

    // True when a wire, not a bus laid as one, ends on the node 'node'.
    bool hasWireEnd(const Node &node) const
    {
        const auto isWire = [this](const End &end) {
            return !m_busLines.contains(m_before.wires.at(end.first).id);
        };
        return std::any_of(node.free.cbegin(), node.free.cend(), isWire)
               || std::any_of(node.movedEnds.cbegin(), node.movedEnds.cend(), isWire);
    }

    // The points of the wires laid that pass through 'from' or end there,
    // and of the wires of their net on a level or upright line through
    // 'from', straight across from 'to': level or upright from it, on a
    // level or upright segment, other than 'from' itself and where a wire of
    // another net or a bus lies; the nearest to 'from' first.
    QList<Point> acrossFrom(const Point &from, const Point &to) const
    {
        const QSet<ObjectId> net = netAt(from);
        Sheet laid;
        laid.wires = m_laid;
        laid.buses = m_after.buses;
        QSet<ObjectId> through;
        for (const Wire &wire : m_laid) {
            if (wire.points.size() >= 2 && net.contains(wire.id) && isOnWire(wire, from))
                through.insert(wire.id);
        }
        QList<Point> points;
        for (const Wire &wire : m_laid) {
            if (wire.points.size() < 2 || !net.contains(wire.id))
                continue;
            for (int k = 1; k < wire.points.size(); ++k) {
                const Point &a = wire.points.at(k - 1);
                const Point &b = wire.points.at(k);
                // Of the net, only what lies on a line through 'from'.
                if (!through.contains(wire.id) && !(a.y == b.y && a.y == from.y)
                    && !(a.x == b.x && a.x == from.x))
                    continue;
                std::optional<Point> across;
                if (a.y == b.y && to.x >= qMin(a.x, b.x) && to.x <= qMax(a.x, b.x))
                    across = Point{to.x, a.y};
                else if (a.x == b.x && to.y >= qMin(a.y, b.y) && to.y <= qMax(a.y, b.y))
                    across = Point{a.x, to.y};
                if (across && *across != from && *across != to && !points.contains(*across)
                    && !liesOnOther(laid, net, *across))
                    points.append(*across);
            }
        }
        const auto distance = [&from](const Point &p) {
            return std::llabs(p.x - from.x) + std::llabs(p.y - from.y);
        };
        std::stable_sort(points.begin(), points.end(), [&](const Point &a, const Point &b) {
            return distance(a) < distance(b);
        });
        return points;
    }

    // A new wire from 'from' to 'to', a pin whose line is level when
    // 'level': straight from a point of the wires at 'from' straight across
    // from 'to' (acrossFrom()), or from 'from' straight, or a step into the
    // pin along its line, or one bend, the first of those that is clear;
    // else round what is in the way on the grid; else the least bad of them.
    QList<Point> tieLaid(const Point &from, const Point &to, bool level,
                         const Obstacles &obstacles) const
    {
        for (const Point &across : acrossFrom(from, to)) {
            const QList<Point> way = {across, to};
            if (isFine(way, {}, obstacles))
                return way;
        }
        const auto step = [&](bool levelEnds) {
            if (levelEnds) {
                const Coord middle = middleBetween(from.x, to.x);
                return straightened({from, Point{middle, from.y}, Point{middle, to.y}, to});
            }
            const Coord middle = middleBetween(from.y, to.y);
            return straightened({from, Point{from.x, middle}, Point{to.x, middle}, to});
        };
        const QList<QList<Point>> ways = {
            step(level), step(!level), straightened({from, Point{to.x, from.y}, to}),
            straightened({from, Point{from.x, to.y}, to})};
        for (const QList<Point> &way : ways) {
            if (isFine(way, {}, obstacles))
                return way;
        }
        const QList<Point> round = gridLaidOn({from}, to, obstacles);
        if (!round.isEmpty())
            return round;
        QList<Point> best = ways.first();
        for (const QList<Point> &way : ways) {
            if (badness(way, obstacles) < badness(best, obstacles))
                best = way;
        }
        return best;
    }

    // True when the wires laid join 'from' and 'to', one through another.
    bool netReaches(const Point &from, const Point &to) const
    {
        const QSet<ObjectId> reached = netAt(from);
        return std::any_of(m_laid.cbegin(), m_laid.cend(), [&](const Wire &wire) {
            return reached.contains(wire.id) && isOnWire(wire, to);
        });
    }

    // A new wire to each moved pin from the node it left, where the node did
    // not go with it: held by a pin left in place, or slid along its line;
    // to each pin whose run could not be laid, from where the run's other
    // end is held; and to each pin left in place that a moved wire passed
    // through, from where that point went.
    void addTies()
    {
        QSet<QPair<quint64, quint64>> tied;
        for (const auto &[from, k] : std::as_const(m_untied)) {
            const MovedPin &pin = m_movedPins.at(k);
            if (netReaches(from, pin.to))
                continue;
            tied.insert(qMakePair(key(from), key(pin.to)));
            m_laid.append(newWire({from}));
            const Obstacles obstacles = obstaclesFor(int(m_laid.size()) - 1);
            m_laid.last().points = tieLaid(from, pin.to, pin.toBodyEnd.y == pin.to.y, obstacles);
        }
        for (const Node &node : std::as_const(m_nodes)) {
            const Point from = node.target.value_or(node.at);
            for (const SheetPin &pin : m_stillPins) {
                if (!node.tiesStill || pin.at != node.at || netReaches(from, pin.at))
                    continue;
                m_laid.append(newWire({from}));
                const Obstacles obstacles = obstaclesFor(int(m_laid.size()) - 1);
                m_laid.last().points = tieLaid(from, pin.at, pin.bodyEnd.y == pin.at.y, obstacles);
            }
            for (const int k : node.pins) {
                const MovedPin &pin = m_movedPins.at(k);
                const QPair<quint64, quint64> pair = qMakePair(key(from), key(pin.to));
                if (pin.to == from || tied.contains(pair) || netReaches(from, pin.to))
                    continue;
                // Nothing to tie a pin to that had nothing on it.
                if (!hasWireEnd(node) && !node.fixed)
                    continue;
                tied.insert(pair);
                m_laid.append(newWire({from}));
                const Obstacles obstacles = obstaclesFor(int(m_laid.size()) - 1);
                m_laid.last().points =
                    tieLaid(from, pin.to, pin.toBodyEnd.y == pin.to.y, obstacles);
            }
        }
    }

    // The run 'index' of 'm_laid', not moved, from 'base' to its new ends
    // 'first' and 'last', with no fine way to lay it: where only one end
    // goes, with a moved pin, the run is taken away and the pin is given a
    // new wire from where the other end is held instead (addTies()).
    void untieFromPin(int index, const QList<Point> &base, const Point &first, const Point &last)
    {
        if (m_moved.contains(m_laid.at(index).id) || m_busLines.contains(m_laid.at(index).id)
            || (first != base.first()) == (last != base.last()))
            return;
        const bool lastGoes = last != base.last();
        const Point held = lastGoes ? first : last;
        const Point went = lastGoes ? last : first;
        const auto found = m_nodeAt.constFind(key(lastGoes ? base.last() : base.first()));
        if (found == m_nodeAt.constEnd())
            return;
        for (const int k : m_nodes.at(*found).pins) {
            const MovedPin &pin = m_movedPins.at(k);
            if (pin.to != went)
                continue;
            m_laid[index].points.clear();
            m_untied.append(qMakePair(held, k));
            return;
        }
    }

    // The run to a moved pin that has come onto the middle of another wire,
    // which it joins (pinJoinsWire()), taken away where the run's other end
    // still reaches the pin without it: the pin is joined where it lies
    // (cutWhereJoined()), and the run would only hook back to it.
    void dropHooks()
    {
        for (const Node &node : std::as_const(m_nodes)) {
            if (!node.target || node.fixed || node.free.size() != 1 || !node.movedEnds.isEmpty())
                continue;
            const auto pin = std::find_if(node.pins.cbegin(), node.pins.cend(), [&](int k) {
                return m_movedPins.at(k).to == *node.target;
            });
            if (pin == node.pins.cend())
                continue;
            const MovedPin &moved = m_movedPins.at(*pin);
            const End end = node.free.first();
            const Wire &run = m_before.wires.at(end.first);
            if (m_busLines.contains(run.id))
                continue;
            const auto laid = std::find_if(m_laid.begin(), m_laid.end(),
                                           [&run](const Wire &w) { return w.id == run.id; });
            const bool joins = std::any_of(m_laid.cbegin(), m_laid.cend(), [&](const Wire &w) {
                return w.id != run.id && !m_busLines.contains(w.id) && w.points.size() >= 2
                       && passesThrough(w, moved.to)
                       && pinJoinsWire(moved.to, moved.toBodyEnd, w.points);
            });
            if (laid == m_laid.end() || !joins)
                continue;
            const QList<Point> points = laid->points;
            laid->points.clear();
            const Point far = targetOf(end.second ? run.points.first() : run.points.last());
            if (!netReaches(far, moved.to))
                laid->points = points;
        }
    }

    // The wires laid, with each wire that cutAsRuns() cut whole again where
    // its pieces, one after another, still make it up, where it was or
    // moved as a whole, or with its ends only changed places: only the
    // points where it was cut went along it.
    QList<Wire> joinedAgain() const
    {
        const QSet<ObjectId> cut(m_pieceOf.cbegin(), m_pieceOf.cend());
        // The pieces of each wire cut, laid end to end, while they join.
        QHash<ObjectId, QList<Point>> chains;
        QSet<ObjectId> broken;
        for (const Wire &wire : m_laid) {
            const ObjectId root = m_pieceOf.value(wire.id, wire.id);
            if (!cut.contains(root) || broken.contains(root))
                continue;
            QList<Point> &chain = chains[root];
            if (wire.points.size() < 2 || (!chain.isEmpty() && chain.last() != wire.points.first()))
                broken.insert(root);
            else
                chain += chain.isEmpty() ? wire.points : wire.points.mid(1);
        }
        QHash<ObjectId, Wire> whole;
        for (auto it = chains.cbegin(); it != chains.cend(); ++it) {
            const Wire *was = findById(m_original.wires, it.key());
            if (broken.contains(it.key()) || was == nullptr || was->points.isEmpty())
                continue;
            Wire moved = *was;
            const Point shift = it.value().first() - was->points.first();
            for (Point &point : moved.points)
                point = point + shift;
            QList<Point> back = straightened(was->points);
            std::reverse(back.begin(), back.end());
            if (straightened(moved.points) == straightened(it.value()))
                whole.insert(it.key(), moved);
            else if (back == straightened(it.value()))
                whole.insert(it.key(), *was);
        }
        QList<Wire> wires;
        for (const Wire &wire : m_laid) {
            const ObjectId root = m_pieceOf.value(wire.id, wire.id);
            const auto found = whole.constFind(root);
            if (found == whole.constEnd())
                wires.append(wire);
            else if (wire.id == root)
                wires.append(*found);
        }
        return wires;
    }

    // The wires cut where a moved pin that was joined to something has come
    // to lie on the middle of one, which it joins (pinJoinsWire()), with no
    // wire ending there: so it is joined to it. A bus laid as a wire joins
    // nothing and is not cut.
    void cutWhereJoined()
    {
        for (const Node &node : std::as_const(m_nodes)) {
            if (!hasWireEnd(node) && !node.fixed)
                continue;
            for (const int k : node.pins) {
                const MovedPin &pin = m_movedPins.at(k);
                const bool endsThere =
                    std::any_of(m_laid.cbegin(), m_laid.cend(), [&](const Wire &w) {
                        return w.points.size() >= 2 && !m_busLines.contains(w.id)
                               && (w.points.first() == pin.to || w.points.last() == pin.to);
                    });
                if (!endsThere)
                    cutAt(m_laid, pin.to, pin.toBodyEnd, m_busLines);
            }
        }
    }
};

} // namespace

namespace wiring {

// 'after', where the wires that entered a bus of 'before' at 45 degrees and
// still end on a bus enter it at 45 degrees again over the same length (see
// withBusEntry()), where they come to it: a tail laid along the bus is cut
// off first.
Sheet withBusEntriesKept(const Sheet &before, const Sheet &after)
{
    Sheet result = after;
    for (Wire &wire : result.wires) {
        const Wire *was = findById(before.wires, wire.id);
        if (was == nullptr)
            continue;
        for (const bool last : {true, false}) {
            QList<Point> old = was->points;
            QList<Point> now = wire.points;
            if (old.size() < 2 || now.size() < 2)
                continue;
            if (!last) {
                std::reverse(old.begin(), old.end());
                std::reverse(now.begin(), now.end());
            }
            const Point way = old.last() - old.at(old.size() - 2);
            const bool slanted = way.x != 0 && std::llabs(way.x) == std::llabs(way.y);
            if (!slanted || !isOnBus(before, old.last()) || !isOnBus(after, now.last()))
                continue;
            // A tail laid along the bus goes: the wire enters where it
            // comes to the bus.
            while (now.size() >= 3 && isOnBus(after, now.at(now.size() - 2)))
                now.removeLast();
            QList<Point> entered = withBusEntry(now, after, std::llabs(way.x));
            if (!last)
                std::reverse(entered.begin(), entered.end());
            wire.points = entered;
        }
    }
    return result;
}

} // namespace wiring

namespace {

// Where the pin of 'before' at 'at' is in 'after': the same pin of the same
// owner. Nothing when no pin of 'before' is there, or 'after' lacks it.
std::optional<Point> pinMovedFrom(const QList<SheetPin> &pinsBefore,
                                  const QList<SheetPin> &pinsAfter, const Point &at)
{
    const auto pin = std::find_if(pinsBefore.cbegin(), pinsBefore.cend(),
                                  [&at](const SheetPin &p) { return p.at == at; });
    if (pin == pinsBefore.cend())
        return std::nullopt;
    const auto index = std::count_if(pinsBefore.cbegin(), pin,
                                     [&pin](const SheetPin &p) { return p.owner == pin->owner; });
    int seen = 0;
    for (const SheetPin &now : pinsAfter) {
        if (now.owner == pin->owner && seen++ == index)
            return now.at;
    }
    return std::nullopt;
}

// Where a mark left at 'at', a point of 'before', goes in 'after' with what
// it lies on: on a pin, the same pin of the same owner, where it is now; on
// a wire, as far along the same segment as it was, when the wire kept its
// shape, else where it was if the wire is still there, or the nearest
// point of the wire. Nothing when it lies on neither, or when it stays
// where it is; 'wireGone' gets its wire when that is gone, else null. A mark that 'joins'
// what it lies on, a label, is kept off the points of the wire where another
// net or a bus lies, on the same segment if it can (freePointOn()), unless
// one lay where it was already.
std::optional<Point> carriedMark(const Sheet &before, const Sheet &after,
                                 const QList<SheetPin> &pinsBefore,
                                 const QList<SheetPin> &pinsAfter, const Point &at,
                                 bool joins, ObjectId &wireGone)
{
    wireGone = ObjectId();
    if (std::any_of(pinsBefore.cbegin(), pinsBefore.cend(),
                    [&at](const SheetPin &p) { return p.at == at; }))
        return pinMovedFrom(pinsBefore, pinsAfter, at);
    for (const Wire &wire : before.wires) {
        if (wire.points.size() < 2 || !isOnWire(wire, at))
            continue;
        const Wire *now = findById(after.wires, wire.id);
        if (now == nullptr || now->points.size() < 2) {
            wireGone = wire.id;
            return std::nullopt;
        }
        // 'to' on the segment 'segment' of the wire, or anywhere on it when
        // 0, or the free point nearest to it.
        const auto kept = [&](const Point &to, int segment) {
            if (!joins || to == at)
                return to;
            const QSet<ObjectId> net = joinedWires(after, now->id);
            if (!liesOnOther(after, net, to)
                || liesOnOther(before, joinedWires(before, wire.id), at))
                return to;
            std::optional<Point> free;
            if (segment > 0) {
                Wire piece = *now;
                piece.points = now->points.mid(segment - 1, 2);
                free = freePointOn(after, piece, net, to);
            }
            if (!free)
                free = freePointOn(after, *now, net, to);
            return free.value_or(to);
        };
        if (now->points.size() == wire.points.size()) {
            int segment = 1;
            while (!isOnSegment(wire.points.at(segment - 1), wire.points.at(segment), at))
                ++segment;
            const Point &from = wire.points.at(segment - 1);
            const Point &a = now->points.at(segment - 1);
            const Point &b = now->points.at(segment);
            const Coord along = qMax(std::llabs(at.x - from.x), std::llabs(at.y - from.y));
            const Coord length = qMax(std::llabs(b.x - a.x), std::llabs(b.y - a.y));
            const Coord reach = qMin(along, length);
            return kept(a + Point{sign(b.x - a.x) * reach, sign(b.y - a.y) * reach}, segment);
        }
        if (!isOnWire(*now, at))
            return kept(nearestOnWire(*now, at), 0);
        return std::nullopt;
    }
    return std::nullopt;
}

} // namespace

namespace wiring {

// 'after', where the labels and the no-connect marks that lay on a pin of
// 'before', and the labels that lay on a wire, and are not among 'moved',
// have gone with it: see withWiresFollowing(). A label whose wire is gone
// goes to what is left of its net (netLivesOn()), or is gone too with no
// such net or when the wire is among 'moved', drawn to nothing by the user,
// unless it lies on something. The leader of a text that pointed to
// a pin or a wire points to that point still, wherever the text went.
Sheet withMarksCarried(const Sheet &before, const Sheet &after, const QSet<ObjectId> &moved,
                       const Library &library)
{
    Sheet result = after;
    const QList<SheetPin> pinsBefore = sheetPins(before, library);
    const QList<SheetPin> pinsAfter = sheetPins(after, library);
    for (NoConnect &mark : result.noConnects) {
        const NoConnect *was = findById(before.noConnects, mark.id);
        if (moved.contains(mark.id) || was == nullptr || was->at != mark.at)
            continue;
        if (const std::optional<Point> now = pinMovedFrom(pinsBefore, pinsAfter, mark.at))
            mark.at = *now;
    }
    // The labels whose wire is gone, each with that wire, and those of them
    // that go with it.
    QList<QPair<ObjectId, ObjectId>> wireless;
    QSet<ObjectId> gone;
    const auto liesOnSomething = [&](const Point &point) {
        return isOnBus(after, point)
               || std::any_of(pinsAfter.cbegin(), pinsAfter.cend(),
                              [&point](const SheetPin &pin) { return pin.at == point; })
               || std::any_of(after.wires.cbegin(), after.wires.cend(), [&point](const Wire &w) {
                      return w.points.size() >= 2 && isOnWire(w, point);
                  });
    };
    for (Label &label : result.labels) {
        if (moved.contains(label.id))
            continue;
        // Only where it was left in place.
        const Label *was = findById(before.labels, label.id);
        if (was == nullptr || was->at != label.at)
            continue;
        ObjectId wireGone;
        if (const std::optional<Point> now =
                carriedMark(before, after, pinsBefore, pinsAfter, label.at, true, wireGone)) {
            label.at = *now;
        } else if (!wireGone.isNull()) {
            wireless.append(qMakePair(label.id, wireGone));
            gone.insert(label.id);
        }
    }
    // One after another: the first to come to a net names it for the next.
    for (const auto &[id, wire] : std::as_const(wireless)) {
        Sheet rest = result;
        rest.labels.removeIf([&gone](const Label &label) { return gone.contains(label.id); });
        Label &label = *std::find_if(result.labels.begin(), result.labels.end(),
                                     [&id = id](const Label &each) { return each.id == id; });
        std::optional<Point> to;
        if (!moved.contains(wire) && netLivesOn(before, rest, library, wire, label, to)) {
            if (!to)
                continue;
            label.at = *to;
        } else if (!liesOnSomething(label.at)) {
            continue;
        }
        gone.remove(id);
    }
    result.labels.removeIf([&gone](const Label &label) { return gone.contains(label.id); });
    // A leader stays on the pin or the wire it pointed to.
    for (SheetGraphic &item : result.graphics) {
        const SheetGraphic *was = findById(before.graphics, item.id);
        if (!item.leader || was == nullptr || !was->leader)
            continue;
        const Point at = *was->leader;
        const bool onSomething =
            std::any_of(pinsBefore.cbegin(), pinsBefore.cend(),
                        [&at](const SheetPin &pin) { return pin.at == at; })
            || std::any_of(before.wires.cbegin(), before.wires.cend(), [&at](const Wire &w) {
                   return w.points.size() >= 2 && isOnWire(w, at);
               });
        if (!onSomething)
            continue;
        ObjectId wireGone;
        item.leader =
            carriedMark(before, after, pinsBefore, pinsAfter, at, false, wireGone).value_or(at);
    }
    return result;
}

} // namespace wiring

namespace {

// 'sheet' with its bus 'id' laid as a wire of the same id and points, last
// of the wires, so that the wire functions lay it and the wires that enter
// it as they do wires joined to one; 'sheet' as it is without such a bus.
Sheet busAsWire(const Sheet &sheet, const ObjectId &id)
{
    Sheet result = sheet;
    for (int i = 0; i < result.buses.size(); ++i) {
        if (result.buses.at(i).id != id)
            continue;
        Wire line;
        line.id = id;
        line.points = result.buses.at(i).points;
        result.buses.removeAt(i);
        result.wires.append(line);
        break;
    }
    return result;
}

// 'edited', a sheet of busAsWire(), with the wire 'id' made the bus of
// 'original' again, where it was among the buses, with the wire's points,
// or with its own when 'own'; gone when 'edited' has no such wire.
Sheet wireAsBus(const Sheet &edited, const Sheet &original, const ObjectId &id, bool own)
{
    Sheet result = edited;
    QList<Point> points;
    bool laid = false;
    for (int i = 0; i < result.wires.size(); ++i) {
        if (result.wires.at(i).id == id) {
            points = result.wires.at(i).points;
            result.wires.removeAt(i);
            laid = true;
            break;
        }
    }
    for (int i = 0; i < original.buses.size(); ++i) {
        if (original.buses.at(i).id != id || !laid)
            continue;
        Bus bus = original.buses.at(i);
        if (!own)
            bus.points = points;
        result.buses.insert(qMin(i, int(result.buses.size())), bus);
    }
    return result;
}

} // namespace

namespace wiring {

// The buses of 'sheet' joined to one of 'ids' (joinedBuses()), those among
// them too, in the order of the sheet.
QList<ObjectId> busGroups(const Sheet &sheet, const QSet<ObjectId> &ids)
{
    QSet<ObjectId> group;
    for (const ObjectId &id : ids)
        group.unite(joinedBuses(sheet, id));
    QList<ObjectId> ordered;
    for (const Bus &bus : sheet.buses) {
        if (group.contains(bus.id))
            ordered.append(bus.id);
    }
    return ordered;
}

// 'sheet' with the buses 'ids' laid as wires (busAsWire()).
Sheet busesAsWires(const Sheet &sheet, const QList<ObjectId> &ids)
{
    Sheet result = sheet;
    for (const ObjectId &id : ids)
        result = busAsWire(result, id);
    return result;
}

// 'edited', a sheet of busesAsWires(), with the wires 'ids' made the buses
// of 'original' again (wireAsBus()), keeping their own points when 'own'
// holds their id.
Sheet wiresAsBuses(const Sheet &edited, const Sheet &original, const QList<ObjectId> &ids,
                   const QSet<ObjectId> &own)
{
    Sheet result = edited;
    for (const ObjectId &id : ids)
        result = wireAsBus(result, original, id, own.contains(id));
    return result;
}

Sheet wiresFollowing(const Sheet &before, const Sheet &after, const QSet<ObjectId> &moved,
                     const Library &library, const QList<PulledEnd> &pulls)
{
    // A moved bus takes the wires that enter it and its branches along, as
    // a moved wire does the wires on it; it goes itself just as it was
    // moved. A bus whose end is pulled is laid as a wire is.
    QSet<ObjectId> movedBuses;
    QSet<ObjectId> laidBuses;
    for (const Bus &bus : before.buses) {
        if (moved.contains(bus.id))
            movedBuses.insert(bus.id);
        if (moved.contains(bus.id)
            || std::any_of(pulls.cbegin(), pulls.cend(),
                           [&bus](const PulledEnd &pull) { return pull.wire == bus.id; }))
            laidBuses.insert(bus.id);
    }
    const QList<ObjectId> buses = busGroups(before, laidBuses);
    const Sheet from = busesAsWires(before, buses);
    const Sheet to = busesAsWires(after, buses);
    const QSet<ObjectId> busLines(buses.cbegin(), buses.cend());
    Sheet followed = RunsFollowing(from, to, moved, library, busLines, pulls).result();
    followed = wiresAsBuses(followed, after, buses, movedBuses);
    followed = withBusEntriesKept(before, followed);
    // A wire whose end the user draws is his as a moved one is.
    QSet<ObjectId> users = moved;
    for (const PulledEnd &pull : pulls) {
        if (pull.asDrawn)
            users.insert(pull.wire);
    }
    return withMarksCarried(before, followed, users, library);
}

} // namespace wiring

namespace {

// Where the points of 'before' that the objects 'moved' took along went in
// 'after': the pins and power symbols of the moved ones, by owner and
// number, and the two ends of each moved wire.
Links movedPoints(const Sheet &before, const Sheet &after, const QSet<ObjectId> &moved,
                  const Library &library)
{
    Links links;
    QHash<QPair<quint64, QString>, Point> pinsNow;
    for (const SheetPin &pin : sheetPins(after, library)) {
        if (moved.contains(pin.owner))
            pinsNow.insert(qMakePair(pin.owner.value, pin.number), pin.at);
    }
    for (const SheetPin &pin : sheetPins(before, library)) {
        const auto now = pinsNow.constFind(qMakePair(pin.owner.value, pin.number));
        if (now != pinsNow.constEnd() && *now != pin.at)
            links.append({pin.at, *now});
    }
    for (const Wire &was : before.wires) {
        const Wire *now = findById(after.wires, was.id);
        if (!moved.contains(was.id) || now == nullptr || was.points.isEmpty()
            || now->points.isEmpty())
            continue;
        for (const bool last : {false, true}) {
            const Point from = last ? was.points.last() : was.points.first();
            const Point to = last ? now->points.last() : now->points.first();
            if (from != to)
                links.append({from, to});
        }
    }
    return links;
}

} // namespace

namespace wiring {

Sheet plainlyFollowing(const Sheet &before, const Sheet &after, const QSet<ObjectId> &moved,
                       const Library &library)
{
    Sheet staying = after;
    staying.components.removeIf([&](const Component &c) { return moved.contains(c.id); });
    staying.powerSymbols.removeIf([&](const PowerSymbol &p) { return moved.contains(p.id); });
    staying.wires.removeIf([&](const Wire &w) { return moved.contains(w.id); });
    staying.labels.removeIf([&](const Label &l) { return moved.contains(l.id); });
    Sheet result = after;
    // Where the point 'at' of a moved bus went; nothing when none
    // was there.
    const auto wentWithBus = [&](const Point &at) -> std::optional<Point> {
        for (const Bus &was : before.buses) {
            const Bus *now = findById(after.buses, was.id);
            if (!moved.contains(was.id) || now == nullptr
                || now->points.size() != was.points.size())
                continue;
            for (int k = 1; k < was.points.size(); ++k) {
                if (isOnSegment(was.points.at(k - 1), was.points.at(k), at))
                    return carriedAlong(was.points.at(k - 1), was.points.at(k),
                                        now->points.at(k - 1), now->points.at(k), at);
            }
        }
        return std::nullopt;
    };
    // Where the end 'at' of the branch 'bus' of a moved bus is led on to:
    // nothing when it lies on that still, or along another one left in
    // place. One that only ends there too is led on with it.
    const auto branchWent = [&](const Bus &bus, const Point &at) -> std::optional<Point> {
        for (const Bus &other : after.buses) {
            if (other.id == bus.id || !isOnWire(other.points, at))
                continue;
            if (moved.contains(other.id)
                || (other.points.first() != at && other.points.last() != at))
                return std::nullopt;
        }
        return wentWithBus(at);
    };
    for (Bus &bus : result.buses) {
        if (moved.contains(bus.id) || bus.points.size() < 2)
            continue;
        const std::optional<Point> first = branchWent(bus, bus.points.first());
        const std::optional<Point> last = branchWent(bus, bus.points.last());
        if (last)
            bus.points = extendedTo(bus.points, *last);
        if (first) {
            std::reverse(bus.points.begin(), bus.points.end());
            bus.points = extendedTo(bus.points, *first);
            std::reverse(bus.points.begin(), bus.points.end());
        }
    }
    Obstacles obstacles = obstaclesOf(result, library);
    // Two pins on one point that go together, or a pin and a wire's end,
    // are one link: one wire, not two laid round each other.
    QSet<QPair<quint64, quint64>> laid;
    const auto lay = [&](const Point &left, const Point &went) {
        const QPair<quint64, quint64> pair = qMakePair(key(left), key(went));
        if (laid.contains(pair))
            return;
        laid.insert(pair);
        const Wire wire = newWire(laidBetween(left, went, left.x == went.x, obstacles));
        if (wire.points.size() >= 2) {
            obstacles.add(wire);
            result.wires.append(wire);
        }
    };
    for (const Link &link : movedPoints(before, after, moved, library)) {
        if (joinsSomethingAt(staying, library, link.left))
            lay(link.left, link.went);
    }
    // A wire that entered a moved bus is led on to it by a new one, where
    // no bus is at its end now.
    for (const Wire &wire : std::as_const(staying.wires)) {
        if (wire.points.size() < 2)
            continue;
        for (const Point &end : {wire.points.first(), wire.points.last()}) {
            if (isOnBus(result, end))
                continue;
            if (const std::optional<Point> went = wentWithBus(end))
                lay(end, *went);
        }
    }
    return withMarksCarried(before, result, moved, library);
}

} // namespace wiring

namespace {

// True when each end of a wire or a bus of 'before' not among 'moved' that
// lay on a bus lies on one in 'after', the plain way (plainlyFollowing()),
// or has a wire leading on from it.
bool entriesHeld(const Sheet &before, const Sheet &after, const QSet<ObjectId> &moved)
{
    const auto isOnOtherBus = [](const Sheet &sheet, const ObjectId &id, const Point &at) {
        return std::any_of(sheet.buses.cbegin(), sheet.buses.cend(), [&](const Bus &bus) {
            return bus.id != id && isOnWire(bus.points, at);
        });
    };
    const auto held = [&](const auto &was, const auto &linesNow, const auto &leadsOn) {
        if (moved.contains(was.id) || was.points.size() < 2)
            return true;
        const auto *now = findById(linesNow, was.id);
        if (now == nullptr || now->points.size() < 2)
            return false;
        for (const bool last : {false, true}) {
            const Point from = last ? was.points.last() : was.points.first();
            const Point at = last ? now->points.last() : now->points.first();
            if (isOnOtherBus(before, was.id, from) && !isOnOtherBus(after, was.id, at)
                && !leadsOn(at))
                return false;
        }
        return true;
    };
    return std::all_of(before.wires.cbegin(), before.wires.cend(),
                       [&](const Wire &wire) {
                           return held(wire, after.wires, [&](const Point &at) {
                               return std::any_of(after.wires.cbegin(), after.wires.cend(),
                                                  [&](const Wire &other) {
                                                      return other.id != wire.id
                                                             && other.points.size() >= 2
                                                             && isOnWire(other, at);
                                                  });
                           });
                       })
           && std::all_of(before.buses.cbegin(), before.buses.cend(), [&](const Bus &bus) {
                  return held(bus, after.buses, [](const Point &) { return false; });
              });
}

} // namespace

Sheet withWiresFollowing(const Sheet &before, const Sheet &after, const QSet<ObjectId> &moved,
                         const Library &library, bool *refused)
{
    // What the user did: the moved objects where he put them, every other
    // wire where it was, each point that went joined to where it was.
    // The labels on the moved wires go with them.
    const MeantNets meant{withMarksCarried(before, after, moved, library), moved,
                          movedPoints(before, after, moved, library)};
    bool notDone = false;
    bool held = true;
    const Sheet result = checkedEdit(
        before, wiresFollowing(before, after, moved, library), meant,
        [&]() {
            const Sheet plain = plainlyFollowing(before, after, moved, library);
            held = entriesHeld(before, plain, moved);
            return plain;
        },
        library, &notDone);
    if (refused != nullptr)
        *refused = notDone || !held;
    return held ? result : before;
}

} // namespace ppcb
