// Wires edited directly: an end, a segment or a joint dragged.

#include "wiringdetail.h"

#include <QHash>

#include <algorithm>
#include <cstdlib>
#include <optional>

namespace ppcb {

using namespace wiring;

// withWireEndAt() without the labels; with 'exact' the end goes to 'to'
// itself, not to a wire already reaching it (gridLedTo()).
static Sheet wireEndAt(const Sheet &sheet, const Library &library, const ObjectId &wire,
                       bool last, const Point &to, WireRouting routing, bool exact = false,
                       const QSet<ObjectId> &busLines = {})
{
    Sheet result = sheet;
    for (int i = 0; i < result.wires.size(); ++i) {
        Wire &dragged = result.wires[i];
        if (dragged.id != wire || dragged.points.size() < 2)
            continue;
        QList<Point> points = dragged.points;
        if (!last)
            std::reverse(points.begin(), points.end());
        // The other wires joined to this one, apart from at the end that
        // goes, must stay joined.
        const QList<Point> kept = jointsOn(sheet, dragged, {}, {points.last()});
        // The wire dragged keeps its other end where it is; the pins it
        // passes are its own.
        points = ledTo(points, to, kept, false,
                       obstaclesOf(sheet, library, routing, busLines)
                           .laying(sheet, wire)
                           .withoutPinsOn(dragged.points),
                       nullptr, exact);
        if (!last)
            std::reverse(points.begin(), points.end());
        if (points.size() < 2)
            result.wires.removeAt(i);
        else
            dragged.points = points;
        break;
    }
    return result;
}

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

static Sheet segmentMoved(const Sheet &sheet, const Library &library, const ObjectId &wire,
                          int index, const Point &delta, WireRouting routing,
                          const QSet<ObjectId> &busLines = {})
{
    int at = -1;
    for (int i = 0; i < sheet.wires.size(); ++i) {
        if (sheet.wires.at(i).id == wire)
            at = i;
    }
    if (at < 0)
        return sheet;
    const QList<Point> &p = sheet.wires.at(at).points;
    const int n = p.size();
    if (index < 0 || index + 1 >= n)
        return sheet;
    const Point a = p.at(index);
    const Point b = p.at(index + 1);
    const Point d = acrossMove(a, b, delta);
    if (d == Point())
        return sheet;
    const Point na = a + d;
    const Point nb = b + d;
    const Obstacles obstacles = obstaclesOf(sheet, library, routing, busLines);
    // An end of the wire stays where a pin that joins it, another wire or a
    // bus holds it.
    const QList<SheetPin> pins = sheetPins(sheet, library);
    const auto held = [&](const Point &point) {
        if (isOnBus(sheet, point)
            || std::any_of(pins.cbegin(), pins.cend(), [&](const SheetPin &pin) {
                   return pin.at == point && pinJoinsWire(pin, p);
               }))
            return true;
        return std::any_of(sheet.wires.cbegin(), sheet.wires.cend(), [&](const Wire &other) {
            return other.id != wire && other.points.size() >= 2 && isOnWire(other, point);
        });
    };
    // The wire's ends held by something: they stay, or slide along the
    // wires they lie on, towards where they go, so that what else is there
    // stays joined to them through those wires; a bend leads on from where
    // they get to.
    const bool aHeld = index == 0 && held(a);
    const bool bHeld = index + 2 == n && held(b);
    const Point aAt = aHeld ? slidAlongWires(sheet.wires, {wire}, a, na) : na;
    const Point bAt = bHeld ? slidAlongWires(sheet.wires, {wire}, b, nb) : nb;

    // A segment next to the moved one, laid again from 'from' to 'to': round
    // the corner its own way when that is clear (isClear()), else the least
    // bad way there (laidBetween()), so that it does not run through a pin
    // and join it. The pins the wire lies on are its own already, and so are
    // the wires of its net: running along one of them joins nothing.
    Obstacles others = obstacles;
    for (const ObjectId &id : joinedWires(sheet, wire))
        others = others.without(id);
    others = others.withoutPinsOn(p);
    // A way is taken only when, between the points 'before' and 'after' the
    // wire has on either side of it, it still passes through 'from' when
    // 'keepFrom' and 'to' when 'keepTo': one turning straight back over the
    // wire there would be cut short (straightened()), and the wires joined at
    // that point left behind. A pin left so gets a wire of its own
    // (withPinsKept()).
    const auto wireAt = [&](const Point &point) {
        return std::any_of(sheet.wires.cbegin(), sheet.wires.cend(), [&](const Wire &other) {
            return other.id != wire && other.points.size() >= 2 && isOnWire(other, point);
        });
    };
    const auto relaid = [&others](const Point &from, const Point &to, bool upright,
                                  const std::optional<Point> &before,
                                  const std::optional<Point> &after, bool keepFrom,
                                  bool keepTo) {
        const auto keepsEnds = [&](const QList<Point> &way) {
            QList<Point> whole = way;
            if (before)
                whole.prepend(*before);
            if (after)
                whole.append(*after);
            whole = straightened(whole);
            return (!keepFrom || isOnWire(whole, from)) && (!keepTo || isOnWire(whole, to));
        };
        const QList<Point> own = QList<Point>{from} + wireRoute(from, to, upright, false);
        const Badness ownBadness = badness(own, others);
        if (own.size() < 2 || isClear(ownBadness))
            return own;
        const QList<Point> laid = laidBetween(from, to, upright, others);
        return keepsEnds(laid) && badness(laid, others) < ownBadness ? laid : own;
    };
    QList<Point> points;
    if (index > 0) {
        // The segment before goes on its own way to the moved one. The
        // wires joined at its fixed point stay there, those at 'a' go to
        // 'na'.
        points = p.mid(0, index);
        points += relaid(p.at(index - 1), na, p.at(index - 1).x == a.x,
                         index >= 2 ? std::optional<Point>(p.at(index - 2)) : std::nullopt, nb,
                         wireAt(p.at(index - 1)), wireAt(a))
                      .mid(1);
    } else if (aAt != na) {
        points = laidBetween(aAt, na, d.x == 0, obstacles.laying(sheet, wire));
    }
    if (points.isEmpty() || points.last() != na)
        points.append(na);
    points.append(nb);
    if (index + 2 < n) {
        // The segment after comes into its next point its own way.
        points += relaid(nb, p.at(index + 2), p.at(index + 2).x != b.x, na,
                         index + 3 < n ? std::optional<Point>(p.at(index + 3)) : std::nullopt,
                         wireAt(b), wireAt(p.at(index + 2)))
                      .mid(1);
        points += p.mid(index + 3);
    } else if (bAt != nb) {
        points += laidBetween(nb, bAt, d.x == 0, obstacles.laying(sheet, wire)).mid(1);
    }

    Sheet result = sheet;
    result.wires[at].points = straightened(points);

    // The ends of other wires on the segment go along with it, and those
    // on the wire next to it that it has left go to the corner it left them
    // for, so that they stay joined.
    Wire segment;
    segment.points = {a, b};
    Wire upToSegment;
    upToSegment.points = p.mid(0, index + 1);
    const Wire &was = sheet.wires.at(at);
    const QList<Point> now = result.wires.at(at).points;
    // The wires both of whose ends go by one shift, by their index: they are
    // shifted whole, and the ends of wires on them go along by that shift.
    QHash<int, Point> shifted;
    const auto goesTo = [&](const Point &end, int self) -> std::optional<Point> {
        // What holds an end of the wire does not go with it.
        if ((aHeld && end == a) || (bHeld && end == b))
            return std::nullopt;
        if (isOnWire(segment, end))
            return end + d;
        if (isOnWire(was, end) && !isOnWire(now, end))
            return isOnWire(upToSegment, end) ? na : nb;
        for (auto it = shifted.cbegin(); it != shifted.cend(); ++it) {
            if (it.key() != self && isOnWire(sheet.wires.at(it.key()), end))
                return end + it.value();
        }
        return std::nullopt;
    };
    // Shifted whole, a wire takes along the ends on it, which may shift
    // another whole: until none more does. One that would come onto
    // something it was not on is laid again instead (shiftsClear()).
    QSet<ObjectId> moving = {wire};
    for (bool more = true; more;) {
        more = false;
        for (int i = 0; i < sheet.wires.size(); ++i) {
            const Wire &other = sheet.wires.at(i);
            if (i == at || shifted.contains(i) || other.points.size() < 2)
                continue;
            const std::optional<Point> first = goesTo(other.points.first(), i);
            const std::optional<Point> last = goesTo(other.points.last(), i);
            if (first && last && *first - other.points.first() == *last - other.points.last()
                && shiftsClear(sheet, other, *first - other.points.first(), pins, moving)) {
                shifted.insert(i, *first - other.points.first());
                moving.insert(other.id);
                more = true;
            }
        }
    }
    // What they keep off: the wire where it is now, not where it was, and
    // of the wires that go with it only those laid already, where they are
    // laid: one still where it was would count as a way already there.
    Obstacles around = obstaclesOf(result, library, routing, busLines);
    for (int i = 0; i < result.wires.size(); ++i) {
        const Wire &other = result.wires.at(i);
        if (i != at && other.points.size() >= 2
            && (goesTo(other.points.first(), i) || goesTo(other.points.last(), i)))
            around = around.without(other.id);
    }
    for (int i = 0; i < result.wires.size(); ++i) {
        if (i == at)
            continue;
        Wire &other = result.wires[i];
        if (other.points.size() < 2)
            continue;
        const Point firstEnd = other.points.first();
        const Point lastEnd = other.points.last();
        const std::optional<Point> first = goesTo(firstEnd, i);
        const std::optional<Point> last = goesTo(lastEnd, i);
        if (!first && !last)
            continue;
        if (shifted.contains(i)) {
            const Point shift = shifted.value(i);
            for (Point &point : other.points)
                point = point + shift;
            around.add(other);
            continue;
        }
        // An end led to 'to' may stop short of it on a segment through it,
        // as on the step the moved segment leaves at its end; elsewhere on
        // its net, where the grid may end it (ledTo() not 'exact'), it would
        // leave what it was joined to, so there it goes exactly to 'to'.
        const auto stopsBy = [&result, i](const Point &end, const Point &to) {
            if (end == to)
                return true;
            for (int j = 0; j < result.wires.size(); ++j) {
                if (j == i)
                    continue;
                const Wire &on = result.wires.at(j);
                for (int k = 1; k < on.points.size(); ++k) {
                    const QList<Point> piece = {on.points.at(k - 1), on.points.at(k)};
                    if (isOnWire(piece, to) && isOnWire(piece, end))
                        return true;
                }
            }
            return false;
        };
        const Obstacles own = around.laying(sheet, other.id);
        const auto led = [&](const QList<Point> &points, const Point &to, const QList<Point> &kept,
                             bool rejoin) {
            const QList<Point> loose = ledTo(points, to, kept, rejoin, own);
            if (!loose.isEmpty() && stopsBy(loose.last(), to))
                return loose;
            return ledTo(points, to, kept, rejoin, own, nullptr, true);
        };
        QList<Point> moving = other.points;
        if (last)
            moving = led(moving, *last, jointsOn(sheet, other, {wire}, {lastEnd}), !first);
        if (first && moving.size() >= 2) {
            QList<Point> kept = jointsOn(sheet, other, {wire}, {firstEnd});
            if (last)
                kept.append(*last);
            std::reverse(moving.begin(), moving.end());
            moving = led(moving, *first, kept, !last);
            std::reverse(moving.begin(), moving.end());
        }
        other.points = moving;
        around.add(other);
    }
    result.wires.removeIf([](const Wire &w) { return w.points.size() < 2; });
    return result;
}

namespace wiring {

// Where a wire of its own from 'pin' joins the wire 'wire' of 'sheet',
// whose net (joinedWires()) is 'net': the point of it nearest the pin, of
// those on half the pin grid along it, that no wire of another net passes
// through or ends at, which the end of the new wire would join too, and no
// bus (the new wire would enter it); the nearest point of it
// (nearestOnWire()) when every one is.
static Point stubEnd(const Sheet &sheet, const Wire &wire, const QSet<ObjectId> &net,
                     const Point &pin)
{
    const auto foreign = [&](const Point &point) {
        return isOnBus(sheet, point)
               || std::any_of(sheet.wires.cbegin(), sheet.wires.cend(), [&](const Wire &other) {
                      return !net.contains(other.id) && other.points.size() >= 2
                             && isOnWire(other, point);
                  });
    };
    const Point nearest = nearestOnWire(wire, pin);
    if (!foreign(nearest))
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
            const qint64 distance = std::llabs(point.x - pin.x) + std::llabs(point.y - pin.y);
            if ((!best || distance < bestDistance) && !foreign(point)) {
                best = point;
                bestDistance = distance;
            }
        }
    }
    return best.value_or(nearest);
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
                   WireRouting routing, const QSet<ObjectId> &moved,
                   const QList<Point> &parted)
{
    Sheet result = after;
    Obstacles around = obstaclesOf(result, library, routing);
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

Sheet withBusEndAt(const Sheet &sheet, const Library &library, const ObjectId &bus, bool last,
                   const Point &to, WireRouting routing, bool *refused)
{
    // Its branches, and the bus it branches off, are laid as wires are.
    const QList<ObjectId> buses = busGroups(sheet, {bus});
    const Sheet laid = wireEndAt(busesAsWires(sheet, buses), library, bus, last, to, routing,
                                 false, QSet<ObjectId>(buses.cbegin(), buses.cend()));
    const Sheet result = withPinsKept(
        sheet, withBusEntriesKept(sheet, wiresAsBuses(laid, sheet, buses, {})), library, routing);
    return checkedEdit(sheet, withMarksCarried(sheet, result, QSet<ObjectId>(), library),
                       {sheet, {}, {}}, {}, library, refused);
}

Sheet withBusSegmentMoved(const Sheet &sheet, const Library &library, const ObjectId &bus,
                          int index, const Point &delta, WireRouting routing, bool *refused)
{
    const QList<ObjectId> buses = busGroups(sheet, {bus});
    const Sheet laid =
        segmentMoved(busesAsWires(sheet, buses), library, bus, index, delta, routing,
                     QSet<ObjectId>(buses.cbegin(), buses.cend()));
    const Sheet result = withPinsKept(
        sheet, withBusEntriesKept(sheet, wiresAsBuses(laid, sheet, buses, {})), library, routing);
    return checkedEdit(sheet, withMarksCarried(sheet, result, QSet<ObjectId>(), library),
                       {sheet, {}, {}}, {}, library, refused);
}

Sheet withWireEndAt(const Sheet &sheet, const Library &library, const ObjectId &wire, bool last,
                    const Point &to, WireRouting routing, bool *refused)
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
            obstaclesOf(sheet, library, routing).laying(sheet, wire).withoutPinsOn(points);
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
                                withPinsKept(sheet, laidPlain, library, routing, {}, takenOff),
                                QSet<ObjectId>(), library);
    };
    // The dragged wire is what moved: its end, now at 'off', is joined to
    // what lies at 'to'.
    return checkedEdit(sheet, result, {expected, {wire}, {{to, off}}, {end}}, plain, library,
                       refused);
}

// 'sheet' with the wires 'pieces', in that order, made the one wire 'id'
// again, in place of the first, where each still ends where the next one
// begins; one gone, left with no length, is passed over. As it is where
// they do not meet so.
static Sheet withPiecesJoined(const Sheet &sheet, const QList<ObjectId> &pieces,
                              const ObjectId &id)
{
    QList<Point> chain;
    for (const ObjectId &piece : pieces) {
        const Wire *wire = findById(sheet.wires, piece);
        if (wire == nullptr)
            continue;
        if (!chain.isEmpty() && chain.last() != wire->points.first())
            return sheet;
        chain += chain.isEmpty() ? wire->points : wire->points.mid(1);
    }
    if (chain.size() < 2)
        return sheet;
    Sheet result = sheet;
    result.wires.clear();
    bool placed = false;
    for (const Wire &wire : sheet.wires) {
        if (!pieces.contains(wire.id)) {
            result.wires.append(wire);
        } else if (!placed) {
            Wire whole = wire;
            whole.id = id;
            whole.points = straightened(chain);
            result.wires.append(whole);
            placed = true;
        }
    }
    return result;
}

Sheet withSegmentMoved(const Sheet &sheet, const Library &library, const ObjectId &wire,
                       int index, const Point &delta, WireRouting routing, bool *refused,
                       Sheet *tried)
{
    const Wire *dragged = findById(sheet.wires, wire);
    if (dragged == nullptr || index < 0 || index + 1 >= dragged->points.size())
        return checkedEdit(sheet, sheet, {sheet, {}, {}}, {}, library, refused);
    const QList<Point> &p = dragged->points;
    const Point a = p.at(index);
    const Point b = p.at(index + 1);
    const Point d = acrossMove(a, b, delta);
    if (d == Point())
        return checkedEdit(sheet, sheet, {sheet, {}, {}}, {}, library, refused);
    // The wire as three, each a copy of it, the first keeping its id: the
    // segment, which the user moves, and the wire before and after it,
    // which follow it as rubber bands.
    const auto piece = [&](const QList<Point> &points) {
        Wire result = *dragged;
        result.id = newObjectId();
        result.points = points;
        return result;
    };
    QList<Wire> pieces;
    if (index > 0)
        pieces.append(piece(p.mid(0, index + 1)));
    const qsizetype segmentAt = pieces.size();
    pieces.append(piece({a, b}));
    if (index + 2 < p.size())
        pieces.append(piece(p.mid(index + 1)));
    pieces.first().id = wire;
    const ObjectId segment = pieces.at(segmentAt).id;
    Sheet before = sheet;
    const auto at = std::find_if(before.wires.begin(), before.wires.end(),
                                 [&wire](const Wire &w) { return w.id == wire; });
    const qsizetype place = at - before.wires.begin();
    before.wires.removeAt(place);
    for (int i = 0; i < pieces.size(); ++i)
        before.wires.insert(place + i, pieces.at(i));
    Sheet after = before;
    for (Wire &each : after.wires) {
        if (each.id == segment)
            each.points = {a + d, b + d};
    }
    // The wire before and after the segment goes with its ends, whatever
    // else lies there: a pin there keeps a leg from the segment.
    QList<PulledEnd> pulls;
    if (index > 0)
        pulls.append({pieces.first().id, true, a + d});
    if (index + 2 < p.size())
        pulls.append({pieces.last().id, false, b + d});
    QList<ObjectId> ids;
    for (const Wire &each : std::as_const(pieces))
        ids.append(each.id);
    const Sheet result = withPiecesJoined(
        wiresFollowing(before, after, {segment}, library, pulls), ids, wire);
    // The plain way: the wire as it was, but for a step out from each end of
    // the segment to where the segment went and back, as wires that do not
    // turn back over themselves.
    const auto plain = [&]() {
        Sheet laidPlain = sheet;
        const Obstacles obstacles = obstaclesOf(sheet, library, routing).laying(sheet, wire);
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
    // The user moved the segment along its net: it joins nothing new where
    // it went, nor leaves anything.
    bool notDone = false;
    const Sheet checked = checkedEdit(sheet, result, {sheet, {}, {}}, plain, library, &notDone);
    if (refused != nullptr)
        *refused = notDone;
    if (notDone && tried != nullptr)
        *tried = result;
    return checked;
}

// The joint of 'sheet' at 'point' (jointWire()): the sheet with the line
// through it as one wire, two wires ending there made one when none passes
// through, and the id of that wire; null when there is no joint.
static std::pair<Sheet, ObjectId> jointLine(const Sheet &sheet, const Library &library,
                                            const Point &point)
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
    for (int a = 0; a < ending.size(); ++a) {
        for (int b = a + 1; b < ending.size(); ++b) {
            const Point legA = legOf(ending.at(a));
            const Point legB = legOf(ending.at(b));
            if (cross(legA, legB) != 0 || dot(legA, legB) >= 0)
                continue;
            Sheet result = sheet;
            QList<Point> into = sheet.wires.at(ending.at(a)).points;
            if (into.last() != point)
                std::reverse(into.begin(), into.end());
            QList<Point> on = sheet.wires.at(ending.at(b)).points;
            if (on.first() != point)
                std::reverse(on.begin(), on.end());
            result.wires[ending.at(a)].points = simplifiedWire(into + on.mid(1));
            result.wires.removeAt(ending.at(b));
            return {result, sheet.wires.at(ending.at(a)).id};
        }
    }
    return {sheet, ObjectId()};
}

ObjectId jointWire(const Sheet &sheet, const Library &library, const Point &point)
{
    return jointLine(sheet, library, point).second;
}

Sheet withJointMoved(const Sheet &original, const Library &library, const Point &from,
                     const Point &to, WireRouting routing, bool *refused)
{
    // The wires are led as runs, the same either way.
    Q_UNUSED(routing);
    if (refused != nullptr)
        *refused = false;
    // The line through the joint as one wire: it stays as it is.
    const auto [sheet, through] = jointLine(original, library, from);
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
    return checkedEdit(sheet, wiresFollowing(sheet, sheet, {}, library, pulls),
                       {sheet, {}, {}}, {}, library, refused);
}

} // namespace ppcb
