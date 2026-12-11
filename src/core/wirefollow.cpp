// Wires following the objects moved, turned or mirrored on a sheet, with
// the labels and marks on them (withWiresFollowing()).

#include "wiringdetail.h"

#include <QHash>

#include <algorithm>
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

// Where a point of 'before' goes when the objects 'moved' become what they
// are in 'after': nothing when it lies on none of them.
class PointFollower
{
public:
    // A pin of a moved component: where its end was and where it went, and
    // the other end of its line then and now (pinJoinsWire()).
    struct MovedPin
    {
        Point from;
        Point to;
        Point fromBodyEnd;
        Point toBodyEnd;
    };

    PointFollower(const Sheet &before, const Sheet &after, const QSet<ObjectId> &moved,
                  const Library &library)
    {
        // Where the pins of each moved owner are now, in the order of sheetPins().
        QHash<ObjectId, QList<SheetPin>> pinsNow;
        for (const SheetPin &pin : sheetPins(after, library)) {
            if (moved.contains(pin.owner))
                pinsNow[pin.owner].append(pin);
        }
        QHash<ObjectId, int> taken;
        for (const SheetPin &pin : sheetPins(before, library)) {
            const QList<SheetPin> now = pinsNow.value(pin.owner);
            const int index = taken[pin.owner]++;
            if (index < now.size()) {
                m_pins.append({pin.at, now.at(index).at, pin.bodyEnd, now.at(index).bodyEnd});
            } else {
                m_stillPins.append(pin.at);
                m_stillSheetPins.append(pin);
            }
        }
        QHash<ObjectId, const Wire *> movedWires;
        for (const Wire &wire : after.wires) {
            if (moved.contains(wire.id))
                movedWires.insert(wire.id, &wire);
        }
        for (const Wire &wire : before.wires) {
            const Wire *now = movedWires.value(wire.id);
            if (now != nullptr && now->points.size() == wire.points.size())
                m_wires.append(qMakePair(&wire, now));
        }
        // A wire left alone whose two ends go the same way goes whole, and
        // so does what lies on it: found one through another. A pin left in
        // place on its middle holds it, and so does what it would come onto
        // (shiftsClear()).
        m_moving = moved;
        for (bool found = true; found;) {
            found = false;
            for (const Wire &wire : before.wires) {
                if (moved.contains(wire.id) || wire.points.size() < 2 || isShifted(wire)
                    || passesThroughAny(wire, stillPinsJoined(wire.points)))
                    continue;
                const std::optional<Point> first = follow(wire.points.first());
                const std::optional<Point> last = follow(wire.points.last());
                if (first && last && *first - wire.points.first() == *last - wire.points.last()
                    && shiftsClear(before, wire, *first - wire.points.first(), m_stillSheetPins,
                                   m_moving)) {
                    m_shifted.append(qMakePair(&wire, *first - wire.points.first()));
                    m_moving.insert(wire.id);
                    found = true;
                }
            }
        }
    }

    // True when the end of a pin of a component left in place is at 'point'.
    bool isStillPin(const Point &point) const { return m_stillPins.contains(point); }

    // The ends of the pins of the components left in place that the wire
    // line 'points' joins (pinJoinsWire()).
    QList<Point> stillPinsJoined(const QList<Point> &points) const
    {
        QList<Point> joined;
        for (const SheetPin &pin : m_stillSheetPins) {
            if (pinJoinsWire(pin, points))
                joined.append(pin.at);
        }
        return joined;
    }

    // Where 'point' goes; nothing when it lies on nothing moved, or when
    // what it lies on leaves it where it is: an end that does not move is
    // not led again.
    std::optional<Point> follow(const Point &point) const
    {
        const std::optional<Point> to = goesTo(point);
        if (to && *to == point)
            return std::nullopt;
        return to;
    }

    // True when the end of a pin of a moved component was at 'point'.
    bool isMovedPin(const Point &point) const
    {
        return std::any_of(m_pins.cbegin(), m_pins.cend(),
                           [&point](const MovedPin &pin) { return pin.from == point; });
    }

    // Where 'point' goes with a wire left alone that goes whole; nothing
    // when it lies on none.
    std::optional<Point> shiftedWith(const Point &point) const
    {
        for (const auto &[wire, shift] : m_shifted) {
            if (isOnWire(*wire, point))
                return point + shift;
        }
        return std::nullopt;
    }

    const QList<MovedPin> &movedPins() const { return m_pins; }

    // True when 'wire', left alone, goes whole.
    bool isShifted(const Wire &wire) const
    {
        return std::any_of(m_shifted.cbegin(), m_shifted.cend(),
                           [&wire](const auto &other) { return other.first->id == wire.id; });
    }

private:
    QList<MovedPin> m_pins;
    // The pins of the components that stay: an end on one of them stays too.
    QList<Point> m_stillPins;
    QList<SheetPin> m_stillSheetPins;
    QList<QPair<const Wire *, const Wire *>> m_wires;
    // The wires left alone that go whole, with the way they go.
    QList<QPair<const Wire *, Point>> m_shifted;
    // The moved wires and those that go whole.
    QSet<ObjectId> m_moving;

    // Where 'point' goes with what it lies on, even when that is where it is.
    std::optional<Point> goesTo(const Point &point) const
    {
        if (isStillPin(point))
            return std::nullopt;
        for (const MovedPin &pin : m_pins) {
            if (pin.from == point)
                return pin.to;
        }
        for (const auto &[was, now] : m_wires) {
            const QList<Point> &a = was->points;
            const QList<Point> &b = now->points;
            if (a.size() == 1 && a.first() == point)
                return b.first();
            for (int i = 1; i < a.size(); ++i) {
                if (isOnSegment(a.at(i - 1), a.at(i), point))
                    return carriedAlong(a.at(i - 1), a.at(i), b.at(i - 1), b.at(i), point);
            }
        }
        return shiftedWith(point);
    }
};

// A wire left in place that passes through a pin that goes, and that the
// pin joins (pinJoinsWire()), is cut there first, in both sheets alike, so
// that its two parts end on the pin and follow it: a pin on a wire is
// joined to it, as its dot shows. 'before' and 'after' so cut.
std::pair<Sheet, Sheet> cutAtMovedPins(const Sheet &sheetBefore, const Sheet &sheetAfter,
                                       const QSet<ObjectId> &moved, const Library &library)
{
    Sheet before = sheetBefore;
    Sheet after = sheetAfter;
    const PointFollower uncut(sheetBefore, sheetAfter, moved, library);
    for (const PointFollower::MovedPin &pin : uncut.movedPins()) {
        if (pin.to == pin.from)
            continue;
        for (int i = 0; i < before.wires.size(); ++i) {
            const ObjectId id = before.wires.at(i).id;
            if (moved.contains(id) || !passesThrough(before.wires.at(i), pin.from)
                || !pinJoinsWire(pin.from, pin.fromBodyEnd, before.wires.at(i).points))
                continue;
            const ObjectId restId = newObjectId();
            splitAt(before.wires, i, pin.from, restId);
            for (int j = 0; j < after.wires.size(); ++j) {
                if (after.wires.at(j).id == id) {
                    splitAt(after.wires, j, pin.from, restId);
                    break;
                }
            }
        }
    }
    return {before, after};
}

// The wires of 'before' laid again where the objects 'moved' have gone in
// 'after' (see withWiresFollowing()), stage by stage: the line kept through
// a pin, the ends held by what stays, each wire led after its ends, new
// wires to the pins that left others, and the cuts that join what came to
// lie on a wire.
class WiresFollowing
{
public:
    WiresFollowing(const Sheet &sheetBefore, const Sheet &sheetAfter,
                   const QSet<ObjectId> &moved, const Library &library, WireRouting routing,
                   const QSet<ObjectId> &busLines)
        : m_cut(cutAtMovedPins(sheetBefore, sheetAfter, moved, library)),
          m_before(m_cut.first),
          m_after(m_cut.second),
          m_moved(moved),
          m_library(library),
          m_routing(routing),
          m_follower(m_before, m_after, moved, library),
          m_busLines(busLines),
          m_obstacles(obstaclesOf(m_after, library, routing, busLines))
    {
        // The wires that have an end to follow are no obstacles where they
        // were: each becomes one again where it is laid.
        for (const Wire &wire : m_before.wires) {
            if (!moved.contains(wire.id) && wire.points.size() >= 2
                && (m_follower.follow(wire.points.first())
                    || m_follower.follow(wire.points.last()))) {
                m_following.insert(wire.id);
                m_obstacles = m_obstacles.without(wire.id);
            }
        }
        for (const Wire &wire : m_before.wires)
            m_wiresBefore.insert(wire.id, &wire);
        for (const Wire &wire : m_after.wires)
            m_wiresAfter.insert(wire.id, &wire);
        m_changing = QSet<ObjectId>(moved).unite(m_following);
    }

    Sheet result()
    {
        findLinesKept();
        findEndsThatStay();
        layMovedWires();
        QList<Wire> wires = laidAgain();
        addWiresToPinsLeft(wires);
        cutWhereJoined(wires);
        Sheet result = m_after;
        result.wires = wires;
        return result;
    }

private:
    // 'before' and 'after' cut at the moved pins (cutAtMovedPins()).
    const std::pair<Sheet, Sheet> m_cut;
    const Sheet &m_before;
    const Sheet &m_after;
    const QSet<ObjectId> &m_moved;
    const Library &m_library;
    const WireRouting m_routing;
    const PointFollower m_follower;
    // The buses laid as wires (Obstacles::busLines).
    const QSet<ObjectId> m_busLines;
    // What the wires laid again keep off: those laid so far where they are.
    Obstacles m_obstacles;
    // The wires left alone with an end to follow.
    QSet<ObjectId> m_following;
    // The wires that do not stay as they are: an end of a moved wire slides
    // only along the others.
    QSet<ObjectId> m_changing;
    QHash<ObjectId, const Wire *> m_wiresBefore;
    QHash<ObjectId, const Wire *> m_wiresAfter;
    // The points of the two wires of a line kept through a pin, by their
    // ids, and the pins gone off their line (findLinesKept()).
    QHash<ObjectId, QList<Point>> m_lineKept;
    QList<PointFollower::MovedPin> m_offLine;
    // The ends that stay, with the wire they belong to (findEndsThatStay()).
    QList<QPair<Point, ObjectId>> m_ends;
    // The wires already led on from a point to where it went, with that
    // point. Another end at the same point stays there when one of them
    // still passes through it, joined to it, instead of going the same way
    // beside it.
    QList<QPair<Point, Wire>> m_led;
    // Where a branch of no length was taken: the net already crosses the
    // wire there, and is joined to it at the end.
    QList<Point> m_crossingsToJoin;
    // The moved wires with their held ends led back (movedLedBack()), by id
    // (layMovedWires()).
    QHash<ObjectId, Wire> m_movedLaid;

    // A pin with two wires ending on it in one line, one going on the way
    // the other comes: the line they make stays as it is, so that what else
    // lies on it stays on it. Moved along the line onto one of them, short
    // of its next point, the pin slides along it, one wire growing as the
    // other shrinks; moved anywhere else, the two stay as they are and a
    // new wire joins the pin to the line (addWiresToPinsLeft()). Nothing
    // else may be on the pin, and the far ends of the two wires must stay.
    void findLinesKept()
    {
        for (const PointFollower::MovedPin &pin : m_follower.movedPins()) {
            if (pin.to == pin.from || m_follower.isStillPin(pin.from)
                || isOnBus(m_before, pin.from))
                continue;
            const auto samePin = [&pin](const PointFollower::MovedPin &other) {
                return other.from == pin.from;
            };
            if (std::count_if(m_follower.movedPins().cbegin(), m_follower.movedPins().cend(),
                              samePin)
                != 1)
                continue;
            QList<const Wire *> ending;
            bool more = false;
            for (const Wire &wire : m_before.wires) {
                if (wire.points.size() < 2
                    || !pinJoinsWire(pin.from, pin.fromBodyEnd, wire.points))
                    continue;
                const bool atFirst = wire.points.first() == pin.from;
                const bool atLast = wire.points.last() == pin.from;
                if (m_moved.contains(wire.id) || atFirst == atLast)
                    more = true;
                else
                    ending.append(&wire);
            }
            if (more || ending.size() != 2)
                continue;
            const auto next = [&pin](const Wire &wire) {
                const QList<Point> &p = wire.points;
                return p.first() == pin.from ? p.at(1) : p.at(p.size() - 2);
            };
            const auto farEnd = [&pin](const Wire &wire) {
                return wire.points.first() == pin.from ? wire.points.last() : wire.points.first();
            };
            const Wire &a = *ending.at(0);
            const Wire &b = *ending.at(1);
            if (m_follower.follow(farEnd(a)) || m_follower.follow(farEnd(b)))
                continue;
            const Point way = pin.to - pin.from;
            const Point toA = next(a) - pin.from;
            const Point toB = next(b) - pin.from;
            if (cross(toA, toB) != 0 || dot(toA, toB) >= 0)
                continue;
            const Point onto = dot(way, toA) > 0 ? next(a) : next(b);
            const bool along =
                cross(way, toA) == 0 && isOnSegment(pin.from, onto, pin.to) && pin.to != onto;
            for (const Wire *wire : {&a, &b}) {
                QList<Point> points = wire->points;
                if (along && points.first() == pin.from)
                    points.first() = pin.to;
                else if (along)
                    points.last() = pin.to;
                m_lineKept.insert(wire->id, points);
            }
            if (!along)
                m_offLine.append(pin);
        }
    }

    // True when 'end' lies on a wire of 'before' not among 'skip'.
    bool onWireOf(const Point &end, const QSet<ObjectId> &skip) const
    {
        return std::any_of(m_before.wires.cbegin(), m_before.wires.cend(),
                           [&](const Wire &other) {
                               return !skip.contains(other.id) && other.points.size() >= 2
                                      && isOnWire(other, end);
                           });
    }

    // Where the end 'end' of a moved wire, gone to 'goneTo' with it, is held
    // by what is not moved with it: on a pin or a bus left in place, there;
    // on a wire that stays as it is, even on such a pin, slid along the
    // wires that stay towards 'goneTo', as the end of a moved segment
    // slides; on a wire laid again, slid along the wires not moved, where
    // they were, towards 'goneTo', and that wire keeps passing through the
    // point it gets to; where a wire that goes whole takes it. Nothing when
    // it is free, or on a pin that goes as well.
    // 'still', when given, tells whether it is held by what stays.
    std::optional<Point> heldAt(const Point &end, const Point &goneTo,
                                bool *still = nullptr) const
    {
        if (still != nullptr)
            *still = true;
        const bool onStillWire = onWireOf(end, m_changing);
        if (m_follower.isStillPin(end))
            return onStillWire ? slidAlongWires(m_before.wires, m_changing, end, goneTo) : end;
        // A bus left in place keeps the end of a wire that enters it.
        const bool onStillBus =
            std::any_of(m_before.buses.cbegin(), m_before.buses.cend(), [&](const Bus &bus) {
                return !m_moved.contains(bus.id) && isOnWire(bus.points, end);
            });
        if (onStillBus)
            return end;
        if (m_follower.isMovedPin(end))
            return std::nullopt;
        if (const std::optional<Point> to = m_follower.shiftedWith(end)) {
            if (still != nullptr)
                *still = false;
            return to;
        }
        if (onStillWire)
            return slidAlongWires(m_before.wires, m_changing, end, goneTo);
        if (!onWireOf(end, m_moved))
            return std::nullopt;
        return slidAlongWires(m_before.wires, m_moved, end, goneTo);
    }

    // Where the moved wire 'was' has taken its last end, or its first: its
    // end itself when it is not laid the same.
    Point goneTo(const Wire &was, bool last) const
    {
        const Wire *now = m_wiresAfter.value(was.id);
        if (now == nullptr || now->points.size() != was.points.size())
            return last ? was.points.last() : was.points.first();
        return last ? now->points.last() : now->points.first();
    }

    // The ends that stay, with the wire they belong to: those of the wires
    // that stay, and those of the moved ones held by what stays, where they
    // are held. A wire is joined to another where one of them lies on it.
    void findEndsThatStay()
    {
        for (const Wire &wire : m_before.wires) {
            if (wire.points.size() < 2)
                continue;
            for (const bool last : {false, true}) {
                const Point end = last ? wire.points.last() : wire.points.first();
                if (!m_moved.contains(wire.id)) {
                    m_ends.append(qMakePair(end, wire.id));
                    continue;
                }
                bool still = false;
                const std::optional<Point> held = heldAt(end, goneTo(wire, last), &still);
                if (held && still)
                    m_ends.append(qMakePair(*held, wire.id));
            }
        }
    }

    // True when an end at 'point' stays there, on a wire already led on
    // from it that still passes through it; 'next' is the point of the wire
    // after that end: a wire that would run along the led one from there
    // does not stay, but goes too.
    bool onLed(const Point &point, const Point &next) const
    {
        return std::any_of(m_led.cbegin(), m_led.cend(), [&](const auto &other) {
            if (other.first != point || !isOnWire(other.second, point))
                return false;
            const QList<Point> &p = other.second.points;
            for (int i = 1; i < p.size(); ++i) {
                if (overlap(point, next, p.at(i - 1), p.at(i)))
                    return false;
            }
            return true;
        });
    }

    // The moved wire 'wire' with its ends held by what is not moved with it
    // led back there.
    Wire movedLedBack(Wire wire) const
    {
        const Wire *was = m_wiresBefore.value(wire.id);
        if (was == nullptr || was->points.size() != wire.points.size())
            return wire;
        QList<Point> points = wire.points;
        const Obstacles own = m_obstacles.laying(m_before, wire.id);
        const std::optional<Point> last = heldAt(was->points.last(), points.last());
        const std::optional<Point> first = heldAt(was->points.first(), points.first());
        if (last && points.last() != *last)
            points = ledBack(points, *last, own);
        if (first && points.first() != *first) {
            std::reverse(points.begin(), points.end());
            points = ledBack(points, *first, own);
            std::reverse(points.begin(), points.end());
        }
        wire.points = points;
        return wire;
    }

    // The moved wires led back where their ends are held, before any other
    // is laid: those keep off them, and branch off them, as they end up,
    // not as they were moved, so that nothing joins a part one leaves.
    void layMovedWires()
    {
        for (const Wire &wire : m_after.wires) {
            if (wire.points.size() < 2 || !m_moved.contains(wire.id))
                continue;
            const Wire ledBack = movedLedBack(wire);
            m_movedLaid.insert(wire.id, ledBack);
            m_obstacles = m_obstacles.without(wire.id);
            if (ledBack.points.size() >= 2)
                m_obstacles.add(ledBack);
        }
    }

    // The wires of 'after' laid again in their order, each after its ends,
    // with the new wires branching off to where an end went.
    QList<Wire> laidAgain()
    {
        QList<Wire> wires;
        for (Wire wire : m_after.wires) {
            if (wire.points.size() < 2) {
                wires.append(wire);
                continue;
            }
            if (m_moved.contains(wire.id)) {
                // Led back onto itself, as when its ends came to one point,
                // it is no wire.
                const Wire ledBack = m_movedLaid.value(wire.id);
                if (ledBack.points.size() >= 2)
                    wires.append(ledBack);
                continue;
            }
            if (m_lineKept.contains(wire.id)) {
                wire.points = m_lineKept.value(wire.id);
                if (m_following.contains(wire.id))
                    m_obstacles.add(wire);
                wires.append(wire);
                continue;
            }
            Wire branchWire;
            if (!ledAfterItsEnds(wire, branchWire))
                continue;
            if (m_following.contains(wire.id))
                m_obstacles.add(wire);
            wires.append(wire);
            if (branchWire.points.size() >= 2) {
                m_obstacles.add(branchWire);
                wires.append(branchWire);
            }
        }
        return wires;
    }

    // 'wire', left in place, led after its ends where they go: left as it is
    // when they only change places, shifted whole when both go the same way
    // and nothing that stays lies on it, else led
    // on from each end that goes, keeping on it what stays joined to it.
    // 'branchWire' gets a new wire to where an end went when the wire stays
    // short instead. False when the wire is left with no length.
    bool ledAfterItsEnds(Wire &wire, Wire &branchWire)
    {
        const Point first = wire.points.first();
        const Point last = wire.points.last();
        std::optional<Point> newFirst = m_follower.follow(first);
        std::optional<Point> newLast = m_follower.follow(last);
        // Its ends only change places, as on two pins of a part mirrored: it
        // stays as it is, joining the same two points.
        if (newFirst && newLast && *newFirst == last && *newLast == first)
            return true;
        // A wire that goes whole has other ends following it: it is not held.
        // A pin left in place on its middle, or what it would come onto,
        // holds it: it is laid again.
        const bool whole = m_follower.isShifted(wire);
        if (!whole && newFirst && onLed(first, wire.points.at(1)))
            newFirst.reset();
        if (!whole && newLast && onLed(last, wire.points.at(wire.points.size() - 2)))
            newLast.reset();
        if (whole) {
            const Point shift = *newFirst - first;
            for (Point &point : wire.points)
                point = point + shift;
            return true;
        }
        if (!newFirst && !newLast)
            return true;
        // The ends of other wires joined to this one, apart from those at the
        // ends that go, and the pins left in place on its middle, joined to it
        // there: they must stay on it.
        QList<Point> kept;
        for (const auto &[end, owner] : m_ends) {
            if (owner == wire.id || (newFirst && end == first) || (newLast && end == last))
                continue;
            if (isOnWire(wire, end) && !kept.contains(end))
                kept.append(end);
        }
        for (const Point &pin : m_follower.stillPinsJoined(wire.points)) {
            if (pin != first && pin != last && !kept.contains(pin))
                kept.append(pin);
        }
        QList<Point> points = wire.points;
        // With one end going, a wire with joints to keep may end at the last
        // of them and the pin be reached by a new wire branching off the net
        // (see gridLedTo()).
        QList<Point> branch;
        QList<Point> *branchOut = newFirst && newLast ? nullptr : &branch;
        const Obstacles laying = m_obstacles.laying(m_before, wire.id);
        if (newFirst && newLast && points.size() <= 3 && kept.isEmpty()) {
            // Both ends went different ways, there is no middle segment to
            // take it up and no wire joined to it to keep: the wire is laid
            // again between them.
            const bool upright = points.at(0).x == points.at(1).x;
            points = laidBetween(*newFirst, *newLast, upright, laying);
        } else {
            // An end that stays may leave its point for another of the wires
            // joined to it there.
            if (newLast)
                points = ledTo(points, *newLast, kept, !newFirst, laying, branchOut);
            if (newFirst && points.size() >= 2) {
                std::reverse(points.begin(), points.end());
                if (newLast)
                    kept.append(*newLast);
                points = ledTo(points, *newFirst, kept, !newLast, laying, branchOut);
                std::reverse(points.begin(), points.end());
            }
        }
        wire.points = points;
        if (branch.size() >= 2) {
            // The new wire goes where the end went, the wire stays short.
            branchWire.id = newObjectId();
            branchWire.points = branch;
            m_led.append(qMakePair(newFirst ? first : last, branchWire));
        } else if (branch.size() == 1) {
            m_crossingsToJoin.append(branch.first());
        }
        if (wire.points.size() < 2)
            return false;
        if (newFirst && branch.isEmpty())
            m_led.append(qMakePair(first, wire));
        if (newLast && branch.isEmpty())
            m_led.append(qMakePair(last, wire));
        return true;
    }

    // 'wires' with a new wire for each pin gone off the line of its two
    // wires, and for each pin that touched a pin left in place, one for
    // each pair of points: unless it lands on a wire joined to the place it
    // left, one wire through another, which is cut there (cutWhereJoined())
    // and so joins them.
    void addWiresToPinsLeft(QList<Wire> &wires) const
    {
        Sheet laid = m_after;
        laid.wires = wires;
        const Obstacles now = obstaclesOf(laid, m_library, m_routing, m_busLines);
        const auto netReaches = [&wires](const Point &from, const Point &to) {
            Sheet joinedBy;
            joinedBy.wires = wires;
            QSet<ObjectId> reached;
            for (const Wire &other : wires) {
                if (isOnWire(other, from))
                    reached.unite(joinedWires(joinedBy, other.id));
            }
            return std::any_of(wires.cbegin(), wires.cend(), [&](const Wire &other) {
                return reached.contains(other.id) && isOnWire(other, to);
            });
        };
        // From the line, from where the pin was or straight across from
        // where it is.
        for (const PointFollower::MovedPin &pin : m_offLine) {
            if (netReaches(pin.from, pin.to))
                continue;
            Wire wire;
            wire.id = newObjectId();
            wire.points = laidToJoint(pin.from, pin.to, wires, now);
            if (wire.points.size() >= 2)
                wires.append(wire);
        }
        QSet<QPair<quint64, quint64>> joined;
        for (const PointFollower::MovedPin &pin : m_follower.movedPins()) {
            if (!m_follower.isStillPin(pin.from) || pin.to == pin.from)
                continue;
            const QPair<quint64, quint64> pair = qMakePair(key(pin.from), key(pin.to));
            if (joined.contains(pair))
                continue;
            joined.insert(pair);
            if (netReaches(pin.from, pin.to))
                continue;
            Wire wire;
            wire.id = newObjectId();
            wire.points = laidToJoint(pin.from, pin.to, wires, now);
            if (wire.points.size() >= 2)
                wires.append(wire);
        }
    }

    // 'wires' cut where what should join them only crosses or lies on a
    // wire: a branch of no length, and a pin that was joined to something
    // and has come to lie on the middle of a wire with no wire ending there,
    // which it joins (pinJoinsWire()): one running along its line is left.
    void cutWhereJoined(QList<Wire> &wires) const
    {
        // True when a wire ends at 'point'.
        const auto endsAt = [&wires](const Point &point) {
            return std::any_of(wires.cbegin(), wires.cend(), [&point](const Wire &w) {
                return w.points.size() >= 2
                       && (w.points.first() == point || w.points.last() == point);
            });
        };
        // A branch of no length ends where the wire it starts on crosses a
        // wire already reaching the pin: they are joined there, one cut on
        // the other.
        for (const Point &point : m_crossingsToJoin) {
            if (!endsAt(point) && wiresThrough(wires, point) >= 2)
                cutAt(wires, point);
        }
        for (const PointFollower::MovedPin &pin : m_follower.movedPins()) {
            const bool wasJoined =
                m_follower.isStillPin(pin.from)
                || std::any_of(m_before.wires.cbegin(), m_before.wires.cend(),
                               [&pin](const Wire &w) {
                                   return w.points.size() >= 2
                                          && (w.points.first() == pin.from
                                              || w.points.last() == pin.from);
                               });
            if (wasJoined && !endsAt(pin.to))
                cutAt(wires, pin.to, pin.toBodyEnd);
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
// where it is; 'wireGone' is set when its wire is gone.
std::optional<Point> carriedMark(const Sheet &before, const Sheet &after,
                                 const QList<SheetPin> &pinsBefore,
                                 const QList<SheetPin> &pinsAfter, const Point &at,
                                 bool &wireGone)
{
    wireGone = false;
    if (std::any_of(pinsBefore.cbegin(), pinsBefore.cend(),
                    [&at](const SheetPin &p) { return p.at == at; }))
        return pinMovedFrom(pinsBefore, pinsAfter, at);
    for (const Wire &wire : before.wires) {
        if (wire.points.size() < 2 || !isOnWire(wire, at))
            continue;
        const Wire *now = findById(after.wires, wire.id);
        if (now == nullptr || now->points.size() < 2) {
            wireGone = true;
            return std::nullopt;
        }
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
            return a + Point{sign(b.x - a.x) * reach, sign(b.y - a.y) * reach};
        }
        if (!isOnWire(*now, at))
            return nearestOnWire(*now, at);
        return std::nullopt;
    }
    return std::nullopt;
}

} // namespace

namespace wiring {

// 'after', where the labels and the no-connect marks that lay on a pin of
// 'before', and the labels that lay on a wire, and are not among 'moved',
// have gone with it: see withWiresFollowing(). A label whose wire is gone,
// lying on nothing left, is gone too. The leader of a text that pointed to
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
    // The labels whose wire is gone and whose point lies on nothing left:
    // they go with the wire.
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
        bool wireGone = false;
        if (const std::optional<Point> now =
                carriedMark(before, after, pinsBefore, pinsAfter, label.at, wireGone))
            label.at = *now;
        else if (wireGone && !liesOnSomething(label.at))
            gone.insert(label.id);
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
        bool wireGone = false;
        item.leader = carriedMark(before, after, pinsBefore, pinsAfter, at, wireGone).value_or(at);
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

} // namespace wiring

namespace {

// withWiresFollowing() without the check.
Sheet wiresFollowing(const Sheet &before, const Sheet &after, const QSet<ObjectId> &moved,
                     const Library &library, WireRouting routing)
{
    // A moved bus takes the wires that enter it and its branches along, as
    // a moved wire does the wires on it; it goes itself just as it was
    // moved.
    QSet<ObjectId> movedBuses;
    for (const Bus &bus : before.buses) {
        if (moved.contains(bus.id))
            movedBuses.insert(bus.id);
    }
    const QList<ObjectId> buses = busGroups(before, movedBuses);
    const Sheet from = busesAsWires(before, buses);
    const Sheet to = busesAsWires(after, buses);
    const QSet<ObjectId> busLines(buses.cbegin(), buses.cend());
    Sheet followed = WiresFollowing(from, to, moved, library, routing, busLines).result();
    followed = wiresAsBuses(followed, after, buses, movedBuses);
    followed = withBusEntriesKept(before, followed);
    followed = withPinsKept(before, followed, library, routing, moved);
    return withMarksCarried(before, followed, moved, library);
}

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

Sheet withWiresFollowing(const Sheet &before, const Sheet &after, const QSet<ObjectId> &moved,
                         const Library &library, WireRouting routing, bool *refused)
{
    // What the user did: the moved objects where he put them, every other
    // wire where it was, each point that went joined to where it was.
    // The labels on the moved wires go with them.
    const MeantNets meant{withMarksCarried(before, after, moved, library), moved,
                          movedPoints(before, after, moved, library)};
    // The plain way: a new wire from each point that went, where something
    // not moved is left there, to where it went.
    const auto plain = [&]() {
        Sheet staying = after;
        staying.components.removeIf([&](const Component &c) { return moved.contains(c.id); });
        staying.powerSymbols.removeIf([&](const PowerSymbol &p) { return moved.contains(p.id); });
        staying.wires.removeIf([&](const Wire &w) { return moved.contains(w.id); });
        staying.labels.removeIf([&](const Label &l) { return moved.contains(l.id); });
        Sheet result = after;
        Obstacles obstacles = obstaclesOf(result, library, routing);
        // Two pins on one point that go together, or a pin and a wire's
        // end, are one link: one wire, not two laid round each other.
        QSet<QPair<quint64, quint64>> laid;
        for (const Link &link : meant.links) {
            if (!joinsSomethingAt(staying, library, link.left))
                continue;
            const QPair<quint64, quint64> pair = qMakePair(key(link.left), key(link.went));
            if (laid.contains(pair))
                continue;
            laid.insert(pair);
            const Wire wire = newWire(
                laidBetween(link.left, link.went, link.left.x == link.went.x, obstacles));
            if (wire.points.size() >= 2) {
                obstacles.add(wire);
                result.wires.append(wire);
            }
        }
        return withMarksCarried(before, result, moved, library);
    };
    return checkedEdit(before, wiresFollowing(before, after, moved, library, routing), meant,
                       plain, library, refused);
}

} // namespace ppcb
