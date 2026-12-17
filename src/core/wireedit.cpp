// Wires edited directly: an end, a segment or a joint dragged.

#include "wiringdetail.h"

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <optional>

namespace ppcb {

using namespace wiring;

// How far the segment a-b goes when moved by 'delta': a level one only up
// and down, an upright one only sideways, a slanted one as it is.
static Point acrossMove(const Point &a, const Point &b, const Point &delta)
{
    Point d = delta;
    if (a.y == b.y)
        d.x = 0;
    else if (a.x == b.x)
        d.y = 0;
    return d;
}

// 'delta' for a slanted segment of 'sheet' whose end 'end' enters a bus:
// only along the level or upright bus segment that end lies on, the one it
// goes further along at a corner, and no further than that segment
// reaches, so that the segment stays on the bus. 'delta' as it is when the
// end lies on no such segment.
static Point alongBus(const Sheet &sheet, const Point &end, const Point &delta)
{
    std::optional<Point> best;
    for (const Bus &bus : sheet.buses) {
        for (int k = 1; k < bus.points.size(); ++k) {
            const Point &a = bus.points.at(k - 1);
            const Point &b = bus.points.at(k);
            if (!isOnSegment(a, b, end) || (a.x != b.x && a.y != b.y))
                continue;
            Point along;
            if (a.y == b.y)
                along.x = qBound(qMin(a.x, b.x), end.x + delta.x, qMax(a.x, b.x)) - end.x;
            else
                along.y = qBound(qMin(a.y, b.y), end.y + delta.y, qMax(a.y, b.y)) - end.y;
            if (!best || std::llabs(along.x + along.y) > std::llabs(best->x + best->y))
                best = along;
        }
    }
    return best.value_or(delta);
}

namespace wiring {

bool liesOnOther(const Sheet &sheet, const QSet<ObjectId> &net, const Point &point)
{
    return isOnBus(sheet, point)
           || std::any_of(sheet.wires.cbegin(), sheet.wires.cend(), [&](const Wire &other) {
                  return !net.contains(other.id) && other.points.size() >= 2
                         && isOnWire(other, point);
              });
}

std::optional<Point> freePointOn(const Sheet &sheet, const Wire &wire, const QSet<ObjectId> &net,
                                 const Point &from)
{
    const Point nearest = nearestOnWire(wire, from);
    if (!liesOnOther(sheet, net, nearest))
        return nearest;
    const Coord step = PIN_GRID / 2;
    std::optional<Point> best;
    qint64 bestDistance = 0;
    for (int i = 1; i < wire.points.size(); ++i) {
        const Point a = wire.points.at(i - 1);
        const Point b = wire.points.at(i);
        const Point heading{sign(b.x - a.x), sign(b.y - a.y)};
        const Coord length = qMax(std::llabs(b.x - a.x), std::llabs(b.y - a.y));
        for (Coord t = 0; t <= length; t += step) {
            const Point point{a.x + heading.x * t, a.y + heading.y * t};
            const qint64 distance = std::llabs(point.x - from.x) + std::llabs(point.y - from.y);
            if ((!best || distance < bestDistance) && !liesOnOther(sheet, net, point)) {
                best = point;
                bestDistance = distance;
            }
        }
    }
    return best;
}

// Where a wire of its own from 'pin' joins the wire 'wire' of 'sheet',
// whose net (joinedWires()) is 'net': freePointOn(), or the nearest point
// of it when none is free.
static Point stubEnd(const Sheet &sheet, const Wire &wire, const QSet<ObjectId> &net,
                     const Point &pin)
{
    return freePointOn(sheet, wire, net, pin).value_or(nearestOnWire(wire, pin));
}

// 'after', where wires of 'before' have been laid again by an edit, with
// what each of them held on to, and that nothing joins to what is left of
// its net any more, joined again by a wire of its own to the nearest point
// of that: a pin it passed through and joined (pinJoinsWire()), at a
// corner or along a segment, the end of another wire lying on it, and
// another wire its own end lay on, but at a point of 'parted'. A wire that ended on a pin may leave it: that is the
// drag. What is left of the net of a wire gone is the wires it was joined
// to; when nothing of it is left, the wire is kept as it was.
Sheet withPinsKept(const Sheet &before, const Sheet &after, const Library &library,
                   const QSet<ObjectId> &moved, const QList<Point> &parted)
{
    Sheet result = after;
    Obstacles around = obstaclesOf(result, library);
    QList<SheetPin> pins;
    for (const SheetPin &pin : sheetPins(before, library)) {
        if (!moved.contains(pin.owner))
            pins.append(pin);
    }
    const auto distance = [](const Point &a, const Point &b) {
        return std::llabs(a.x - b.x) + std::llabs(a.y - b.y);
    };
    // The wires of 'result' through 'point', and those joined to them.
    const auto netAt = [&result](const Point &point) {
        QSet<ObjectId> net;
        for (const Wire &wire : result.wires) {
            if (wire.points.size() >= 2 && !net.contains(wire.id) && isOnWire(wire, point))
                net.unite(joinedWires(result, wire.id));
        }
        return net;
    };
    for (const Wire &was : before.wires) {
        const Wire *now = findById(after.wires, was.id);
        if (was.points.size() < 2 || moved.contains(was.id)
            || (now != nullptr && now->points == was.points))
            continue;
        // What it held on to, as the points to join again.
        QList<Point> anchors;
        for (const SheetPin &pin : pins) {
            if (passesThrough(was, pin.at) && pinJoinsWire(pin, was.points))
                anchors.append(pin.at);
        }
        for (const Wire &other : before.wires) {
            if (other.id == was.id || other.points.size() < 2 || moved.contains(other.id)
                || findById(result.wires, other.id) == nullptr)
                continue;
            for (const Point &end : {other.points.first(), other.points.last()}) {
                if (isOnWire(was, end))
                    anchors.append(end);
            }
            for (const Point &end : {was.points.first(), was.points.last()}) {
                if (isOnWire(other, end) && !parted.contains(end))
                    anchors.append(end);
            }
        }
        // What is left of its net.
        QSet<ObjectId> net;
        if (now != nullptr) {
            net = joinedWires(result, now->id);
        } else {
            for (const ObjectId &id : joinedWires(before, was.id)) {
                if (id != was.id && !net.contains(id) && findById(result.wires, id) != nullptr)
                    net.unite(joinedWires(result, id));
            }
        }
        if (now == nullptr && net.isEmpty()) {
            if (!anchors.isEmpty())
                result.wires.append(was);
            continue;
        }
        for (const Point &anchor : anchors) {
            const QSet<ObjectId> there = netAt(anchor);
            if (there.intersects(net))
                continue;
            // The nearest point of the net, from any of its wires.
            std::optional<Point> to;
            ObjectId onto;
            for (const Wire &wire : result.wires) {
                if (!net.contains(wire.id) || wire.points.size() < 2)
                    continue;
                const Point end = stubEnd(result, wire, net, anchor);
                if (!to || distance(end, anchor) < distance(*to, anchor)) {
                    to = end;
                    onto = wire.id;
                }
            }
            if (!to)
                continue;
            Wire stub;
            stub.id = newObjectId();
            stub.points =
                laidBetween(anchor, *to, anchor.x == to->x, around.laying(result, onto));
            if (stub.points.size() >= 2) {
                around.add(stub);
                result.wires.append(stub);
                net.unite(there);
                net.insert(stub.id);
            }
        }
    }
    return result;
}

} // namespace wiring

// An end of a wire or of a branch that lies on a bus: the line's id, whether
// it is its last end, and where it is.
struct BusEntry
{
    ObjectId line;
    bool last = false;
    Point at;
};

// The ends on the bus 'bus' of 'sheet': of the wires, and of the other
// buses but those that only meet it at its own ends, which may be parted.
static QList<BusEntry> entriesOf(const Sheet &sheet, const Bus &bus)
{
    QList<BusEntry> entries;
    const auto add = [&](const auto &lines, bool buses) {
        for (const auto &line : lines) {
            if (line.id == bus.id || line.points.size() < 2)
                continue;
            for (const bool last : {false, true}) {
                const Point at = last ? line.points.last() : line.points.first();
                const bool atEnd = at == bus.points.first() || at == bus.points.last();
                if (isOnWire(bus.points, at) && !(buses && atEnd))
                    entries.append({line.id, last, at});
            }
        }
    };
    add(sheet.wires, false);
    add(sheet.buses, true);
    return entries;
}

// True when 'after', an edit of the sheet of 'entries' (entriesOf()), leaves
// none of them hanging where it was, the bus gone from there. The wires are
// found by that point, not by id: an edit may cut one at a pin it passes,
// its id going to a piece that does not enter the bus, and one the bus has
// come all the way to is gone.
static bool holdsEntries(const Sheet &after, const Library &library,
                         const QList<BusEntry> &entries)
{
    const QList<Point> pins = pinPoints(after, library);
    return std::all_of(entries.cbegin(), entries.cend(), [&](const BusEntry &entry) {
        if (const Bus *branch = findById(after.buses, entry.line)) {
            const Point at = entry.last ? branch->points.last() : branch->points.first();
            return std::any_of(after.buses.cbegin(), after.buses.cend(), [&](const Bus &bus) {
                return bus.id != entry.line && isOnWire(bus.points, at);
            });
        }
        if (isOnBus(after, entry.at) || pins.contains(entry.at))
            return true;
        return std::none_of(after.wires.cbegin(), after.wires.cend(), [&](const Wire &wire) {
            return !wire.points.isEmpty()
                   && (wire.points.first() == entry.at || wire.points.last() == entry.at);
        });
    });
}

// The bus 'points' with its last end drawn to 'to', its last segment staying
// on its line and no shorter than to the last of 'entries' on it: the end
// stops level with that one, and a leg leads across to where it is drawn.
// Empty for a slanted segment drawn elsewhere than back past an entry.
static QList<Point> drawnToEntry(const QList<Point> &points, const QList<BusEntry> &entries,
                                 const Point &to)
{
    const Point a = points.at(points.size() - 2);
    const Point e = points.last();
    std::optional<Point> stop;
    for (const BusEntry &entry : entries) {
        if (isOnSegment(a, e, entry.at) && (!stop || dot(entry.at - *stop, e - a) > 0))
            stop = entry.at;
    }
    const bool back = stop && dot(to - *stop, e - a) < 0;
    QList<Point> drawn = points;
    if (a.y == e.y) {
        drawn.last().x = back ? stop->x : to.x;
        drawn.append(Point{drawn.last().x, to.y});
    } else if (a.x == e.x) {
        drawn.last().y = back ? stop->y : to.y;
        drawn.append(Point{to.x, drawn.last().y});
    } else if (back) {
        drawn.last() = *stop;
    } else {
        return {};
    }
    return simplifiedWire(drawn);
}

// The move 'd' of the segment 'index' of the bus 'points', stopped where a
// segment beside it, which shrinks, would leave one of 'entries' off it.
static Point stoppedAtEntry(const QList<Point> &points, const QList<BusEntry> &entries, int index,
                            const Point &d)
{
    Point stopped = d;
    const auto stop = [&](const Point &corner, const Point &far) {
        for (const BusEntry &entry : entries) {
            const Point way = entry.at - corner;
            if (isOnSegment(far, corner, entry.at) && cross(way, d) == 0 && dot(way, d) > 0
                && dot(stopped - way, d) > 0)
                stopped = way;
        }
    };
    if (index > 0)
        stop(points.at(index), points.at(index - 1));
    if (index + 2 < points.size())
        stop(points.at(index + 1), points.at(index + 2));
    return stopped;
}

// 'sheet', its edit not done: 'refused', when given, set.
static Sheet leftAsItIs(const Sheet &sheet, bool *refused)
{
    if (refused != nullptr)
        *refused = true;
    return sheet;
}

Sheet withBusEndAt(const Sheet &sheet, const Library &library, const ObjectId &bus, bool last,
                   const Point &to, bool *refused)
{
    const Bus *dragged = findById(sheet.buses, bus);
    if (dragged == nullptr || dragged->points.size() < 2)
        return checkedEdit(sheet, sheet, {sheet, {}, {}}, {}, library, refused);
    // Drawn on as a wire is; the wires that enter it stay where they are,
    // and drawn back it stops at the last of them.
    const QList<BusEntry> entries = entriesOf(sheet, *dragged);
    Sheet result = wiresFollowing(sheet, sheet, {}, library, {{bus, last, to, true}});
    if (!holdsEntries(result, library, entries)) {
        QList<Point> points = dragged->points;
        if (!last)
            std::reverse(points.begin(), points.end());
        points = drawnToEntry(points, entries, to);
        if (!last)
            std::reverse(points.begin(), points.end());
        result = sheet;
        for (Bus &each : result.buses) {
            if (each.id == bus)
                each.points = points;
        }
        if (points.size() < 2 || !holdsEntries(result, library, entries))
            return leftAsItIs(sheet, refused);
    }
    return checkedEdit(sheet, result, {sheet, {}, {}}, {}, library, refused);
}

Sheet withWireEndAt(const Sheet &sheet, const Library &library, const ObjectId &wire, bool last,
                    const Point &to, bool *refused)
{
    const Wire *dragged = findById(sheet.wires, wire);
    if (dragged == nullptr || dragged->points.size() < 2)
        return checkedEdit(sheet, sheet, {sheet, {}, {}}, {}, library, refused);
    // The end the user takes off what it lay on.
    const QList<Point> takenOff = {last ? dragged->points.last() : dragged->points.first()};
    const Sheet result = wiresFollowing(sheet, sheet, {}, library, {{wire, last, to, true}});
    // What the user did: the end taken off what it lay on, a nanometre back
    // along the wire, and joined to what lies at 'to'.
    QList<Point> points = dragged->points;
    if (!last)
        std::reverse(points.begin(), points.end());
    const Point end = points.last();
    const Point before = points.at(points.size() - 2);
    const Point off = end + Point{sign(before.x - end.x), sign(before.y - end.y)};
    QList<Point> parted = points;
    parted.last() = off;
    if (!last)
        std::reverse(parted.begin(), parted.end());
    Sheet expected = sheet;
    for (Wire &each : expected.wires) {
        if (each.id == wire)
            each.points = parted;
    }
    // The plain way: the wire led from its point before the end to 'to'.
    const auto plain = [&]() {
        Sheet laidPlain = sheet;
        const Obstacles obstacles =
            obstaclesOf(sheet, library).laying(sheet, wire).withoutPinsOn(points);
        QList<Point> led = points.mid(0, points.size() - 1);
        led += laidBetween(before, to, before.x == to.x, obstacles).mid(1);
        if (!last)
            std::reverse(led.begin(), led.end());
        led = straightened(led);
        for (Wire &each : laidPlain.wires) {
            if (each.id == wire)
                each.points = led;
        }
        laidPlain.wires.removeIf([](const Wire &w) { return w.points.size() < 2; });
        return withMarksCarried(sheet,
                                withPinsKept(sheet, laidPlain, library, {}, takenOff),
                                {wire}, library);
    };
    // The dragged wire is what moved: its end, now at 'off', is joined to
    // what lies at 'to'.
    return checkedEdit(sheet, result, {expected, {wire}, {{to, off}}, {end}}, plain, library,
                       refused);
}

// 'lines', wires or buses, with 'pieces' among them, in that order, made
// the one line 'id' again, in place of the first, where each still ends
// where the next one begins; one gone, left with no length, is passed
// over. As they are where they do not meet so.
template <typename Line>
static void joinPieces(QList<Line> &lines, const QList<ObjectId> &pieces, const ObjectId &id)
{
    QList<Point> chain;
    for (const ObjectId &piece : pieces) {
        const Line *line = findById(lines, piece);
        if (line == nullptr)
            continue;
        if (!chain.isEmpty() && chain.last() != line->points.first())
            return;
        chain += chain.isEmpty() ? line->points : line->points.mid(1);
    }
    if (chain.size() < 2)
        return;
    QList<Line> joined;
    bool placed = false;
    for (const Line &line : std::as_const(lines)) {
        if (!pieces.contains(line.id)) {
            joined.append(line);
        } else if (!placed) {
            Line whole = line;
            whole.id = id;
            whole.points = straightened(chain);
            joined.append(whole);
            placed = true;
        }
    }
    lines = joined;
}

// 'sheet' with the segment 'index' of its wire or bus 'id', one of
// 'sheet.*lines', moved by 'd', the line before and after the segment
// following it as rubber bands (wiresFollowing()), and what lies on them
// with them.
template <typename Line>
static Sheet segmentFollowed(const Sheet &sheet, const Library &library, QList<Line> Sheet::*lines,
                             const ObjectId &id, int index, const Point &d)
{
    const Line *dragged = findById(sheet.*lines, id);
    if (dragged == nullptr || index < 0 || index + 1 >= dragged->points.size())
        return sheet;
    const QList<Point> p = dragged->points;
    const Point a = p.at(index);
    const Point b = p.at(index + 1);
    // The line as three, each a copy of it, the first keeping its id: the
    // segment, which the user moves, and the line before and after it,
    // which follow it as rubber bands.
    const auto piece = [&](const QList<Point> &points) {
        Line result = *dragged;
        result.id = newObjectId();
        result.points = points;
        return result;
    };
    QList<Line> pieces;
    if (index > 0)
        pieces.append(piece(p.mid(0, index + 1)));
    const qsizetype segmentAt = pieces.size();
    pieces.append(piece({a, b}));
    if (index + 2 < p.size())
        pieces.append(piece(p.mid(index + 1)));
    pieces.first().id = id;
    const ObjectId segment = pieces.at(segmentAt).id;
    Sheet before = sheet;
    QList<Line> &beforeLines = before.*lines;
    const qsizetype place =
        std::find_if(beforeLines.cbegin(), beforeLines.cend(),
                     [&id](const Line &line) { return line.id == id; })
        - beforeLines.cbegin();
    beforeLines.removeAt(place);
    for (int i = 0; i < pieces.size(); ++i)
        beforeLines.insert(place + i, pieces.at(i));
    Sheet after = before;
    for (Line &each : after.*lines) {
        if (each.id == segment)
            each.points = {a + d, b + d};
    }
    // The line before and after the segment goes with its ends, whatever
    // else lies there: a pin there keeps a leg from the segment.
    QList<PulledEnd> pulls;
    if (index > 0)
        pulls.append({pieces.first().id, true, a + d});
    if (index + 2 < p.size())
        pulls.append({pieces.last().id, false, b + d});
    QList<ObjectId> ids;
    for (const Line &each : std::as_const(pieces))
        ids.append(each.id);
    Sheet result = wiresFollowing(before, after, {segment}, library, pulls);
    joinPieces(result.*lines, ids, id);
    return result;
}

// 'result', the segment of a line of 'sheet' moved, checked: the segment
// went along its net, so it joins nothing new where it went, nor leaves
// anything; 'plain' when it does, if given, else 'sheet' as it was, and
// 'tried' gets 'result' then.
static Sheet segmentChecked(const Sheet &sheet, const Sheet &result,
                            const std::function<Sheet()> &plain, const Library &library,
                            bool *refused, Sheet *tried)
{
    bool notDone = false;
    const Sheet checked = checkedEdit(sheet, result, {sheet, {}, {}}, plain, library, &notDone);
    if (refused != nullptr)
        *refused = notDone;
    if (notDone && tried != nullptr)
        *tried = result;
    return checked;
}

Sheet withBusSegmentMoved(const Sheet &sheet, const Library &library, const ObjectId &bus,
                          int index, const Point &delta, bool *refused, Sheet *tried)
{
    const Bus *dragged = findById(sheet.buses, bus);
    if (dragged == nullptr || index < 0 || index + 1 >= dragged->points.size())
        return checkedEdit(sheet, sheet, {sheet, {}, {}}, {}, library, refused);
    const Point d = acrossMove(dragged->points.at(index), dragged->points.at(index + 1), delta);
    if (d == Point())
        return checkedEdit(sheet, sheet, {sheet, {}, {}}, {}, library, refused);
    // What enters the bus beside the segment stays where it is: the segment
    // stops where the bus would leave it.
    const QList<BusEntry> entries = entriesOf(sheet, *dragged);
    Sheet result = segmentFollowed(sheet, library, &Sheet::buses, bus, index, d);
    if (!holdsEntries(result, library, entries)) {
        const Point stopped = stoppedAtEntry(dragged->points, entries, index, d);
        result = segmentFollowed(sheet, library, &Sheet::buses, bus, index, stopped);
        if (!holdsEntries(result, library, entries))
            return leftAsItIs(sheet, refused);
    }
    return segmentChecked(sheet, result, {}, library, refused, tried);
}

Sheet withSegmentMoved(const Sheet &sheet, const Library &library, const ObjectId &wire,
                       int index, const Point &delta, bool *refused, Sheet *tried)
{
    const Wire *dragged = findById(sheet.wires, wire);
    if (dragged == nullptr || index < 0 || index + 1 >= dragged->points.size())
        return checkedEdit(sheet, sheet, {sheet, {}, {}}, {}, library, refused);
    const QList<Point> &p = dragged->points;
    const Point a = p.at(index);
    const Point b = p.at(index + 1);
    Point d = acrossMove(a, b, delta);
    // A slanted segment entering a bus slides along it.
    if (a.x != b.x && a.y != b.y) {
        if (index == 0 && isOnBus(sheet, a))
            d = alongBus(sheet, a, d);
        else if (index + 2 == p.size() && isOnBus(sheet, b))
            d = alongBus(sheet, b, d);
    }
    if (d == Point())
        return checkedEdit(sheet, sheet, {sheet, {}, {}}, {}, library, refused);
    // The plain way: the wire as it was, but for a step out from each end of
    // the segment to where the segment went and back, as wires that do not
    // turn back over themselves.
    const auto plain = [&]() {
        Sheet laidPlain = sheet;
        const Obstacles obstacles = obstaclesOf(sheet, library).laying(sheet, wire);
        QList<Point> led = p.mid(0, index + 1);
        led += laidBetween(a, a + d, d.x == 0, obstacles).mid(1);
        led += laidBetween(b + d, b, d.x == 0, obstacles);
        led += p.mid(index + 2);
        const QList<QList<Point>> parts = wiresNotTurningBack(simplifiedWire(led));
        laidPlain.wires.removeIf([&wire](const Wire &w) { return w.id == wire; });
        for (int i = 0; i < parts.size(); ++i) {
            Wire part = newWire(parts.at(i));
            if (i == 0)
                part.id = wire;
            laidPlain.wires.append(part);
        }
        return withMarksCarried(sheet, laidPlain, QSet<ObjectId>(), library);
    };
    return segmentChecked(sheet, segmentFollowed(sheet, library, &Sheet::wires, wire, index, d),
                          plain, library, refused, tried);
}

// The joint of 'sheet' at 'point' (jointWire()): the sheet with the line
// through it as one wire, two wires ending there made one when none passes
// through, and the id of that wire; null when there is no joint. Where two
// lines of two such wires cross there, the one 'drag', where the joint is
// dragged by, goes along more than across; the first with no 'drag'.
static std::pair<Sheet, ObjectId> jointLine(const Sheet &sheet, const Library &library,
                                            const Point &point, const Point &drag = {})
{
    if (isOnBus(sheet, point) || pinPoints(sheet, library).contains(point))
        return {sheet, ObjectId()};
    ObjectId through;
    QList<int> ending;
    for (int i = 0; i < sheet.wires.size(); ++i) {
        const Wire &wire = sheet.wires.at(i);
        if (wire.points.size() < 2 || !isOnWire(wire, point))
            continue;
        const bool atFirst = wire.points.first() == point;
        const bool atLast = wire.points.last() == point;
        if (atFirst && atLast)
            return {sheet, ObjectId()};
        if (atFirst || atLast) {
            ending.append(i);
        } else {
            if (!through.isNull())
                return {sheet, ObjectId()};
            through = wire.id;
        }
    }
    if (!through.isNull())
        return {sheet, ending.isEmpty() ? ObjectId() : through};
    if (ending.size() < 3)
        return {sheet, ObjectId()};
    // The way each wire ending there leaves it.
    const auto legOf = [&](int i) {
        const QList<Point> &p = sheet.wires.at(i).points;
        return p.first() == point ? p.at(1) - point : p.at(p.size() - 2) - point;
    };
    std::optional<QPair<int, int>> line;
    for (int a = 0; a < ending.size(); ++a) {
        for (int b = a + 1; b < ending.size(); ++b) {
            const Point legA = legOf(ending.at(a));
            const Point legB = legOf(ending.at(b));
            if (cross(legA, legB) != 0 || dot(legA, legB) >= 0)
                continue;
            const bool dragged = std::llabs(dot(legA, drag)) > std::llabs(cross(legA, drag));
            if (!line || dragged)
                line = qMakePair(ending.at(a), ending.at(b));
        }
    }
    if (!line)
        return {sheet, ObjectId()};
    const auto [first, second] = *line;
    Sheet result = sheet;
    QList<Point> into = sheet.wires.at(first).points;
    if (into.last() != point)
        std::reverse(into.begin(), into.end());
    QList<Point> on = sheet.wires.at(second).points;
    if (on.first() != point)
        std::reverse(on.begin(), on.end());
    result.wires[first].points = simplifiedWire(into + on.mid(1));
    result.wires.removeAt(second);
    return {result, sheet.wires.at(first).id};
}

ObjectId jointWire(const Sheet &sheet, const Library &library, const Point &point)
{
    return jointLine(sheet, library, point).second;
}

Sheet withJointMoved(const Sheet &original, const Library &library, const Point &from,
                     const Point &to, bool *refused)
{
    if (refused != nullptr)
        *refused = false;
    // The line through the joint as one wire: it stays as it is.
    const auto [sheet, through] = jointLine(original, library, from, to - from);
    if (through.isNull())
        return original;
    const Wire *wire = findById(sheet.wires, through);
    const Point target = nearestOnWire(*wire, to);
    if (target == from)
        return original;
    // The wires ending at the joint, with which of their ends is there.
    QList<QPair<ObjectId, bool>> ending;
    for (const Wire &other : sheet.wires) {
        if (other.id == through || other.points.size() < 2)
            continue;
        if (other.points.last() == from)
            ending.append(qMakePair(other.id, true));
        else if (other.points.first() == from)
            ending.append(qMakePair(other.id, false));
    }
    QList<PulledEnd> pulls;
    for (const auto &[id, last] : ending)
        pulls.append({id, last, target});
    // Not done, the sheet as it was given, its line still of two wires.
    return checkedEdit(original, wiresFollowing(sheet, sheet, {}, library, pulls),
                       {sheet, {}, {}}, {}, library, refused);
}

} // namespace ppcb
