#pragma once

// The helpers the files of the wiring code share: wiregeometry.cpp,
// wireroute.cpp, wirefollow.cpp and wireedit.cpp. Not for use outside them;
// each is described where it is defined.

#include "wiring.h"

#include <QRectF>

#include <functional>
#include <optional>
#include <tuple>

namespace ppcb::wiring {

// wiregeometry.cpp
Coord sign(Coord value);
qint64 cross(const Point &a, const Point &b);
qint64 dot(const Point &a, const Point &b);
bool isOnSegment(const Point &a, const Point &b, const Point &point);
quint64 key(const Point &point);
QList<Point> straightened(const QList<Point> &points);
bool overlap(const Point &a, const Point &b, const Point &c, const Point &d);
bool passesThrough(const Wire &wire, const Point &point);
void splitAt(QList<Wire> &wires, int index, const Point &point, const ObjectId &restId);
void cutAt(QList<Wire> &wires, const Point &point);
void cutAt(QList<Wire> &wires, const Point &point, const Point &bodyEnd,
           const QSet<ObjectId> &except);
int wiresThrough(const QList<Wire> &wires, const Point &point);
Point nearestOnWire(const Wire &wire, const Point &point);

// wireroute.cpp
// What a wire laid by the program keeps off: the bodies of the components
// (nanometres) and, if it can, the lines of their pins.
struct Obstacles
{
    QList<QPair<Point, Point>> pins;
    QList<QRectF> bodies;
    // The bodies with a pin inside, as a wire pad's ring round its pin: only
    // reached through them, so no obstacle, but a wire laid on the grid
    // keeps a step off them where it can.
    QList<QRectF> pads;
    // The segments of the wires, with the wire they belong to.
    QList<QPair<ObjectId, QPair<Point, Point>>> wires;
    // The two ends of each wire, with the wire: a wire laid through one
    // joins that wire.
    QList<QPair<ObjectId, Point>> ends;
    // The wires of the net of the wire being laid (laying()): it may pass
    // their ends, which it joins already.
    QSet<ObjectId> own;
    // The wires that are buses laid as wires for the time of an edit
    // (busesAsWires()): they join nothing, so the wires on one are not of
    // one net through it.
    QSet<ObjectId> busLines;
    // The segments of the buses, which a wire laid keeps off.
    QList<QPair<Point, Point>> buses;

    // The same without the segments of the wire 'id': what that wire keeps
    // off when it is laid again.
    Obstacles without(const ObjectId &id) const
    {
        Obstacles result = *this;
        result.wires.removeIf([&id](const auto &segment) { return segment.first == id; });
        result.ends.removeIf([&id](const auto &end) { return end.first == id; });
        return result;
    }

    // What the wire 'id' of 'sheet' keeps off when it is laid again: the
    // same without it (without()), the wires joined to it in 'sheet' its
    // own, but not through a bus laid as a wire (busLines).
    Obstacles laying(const Sheet &sheet, const ObjectId &id) const;

    // The same without the pins that lie on the wire 'points', laid again:
    // it joins them already, and a way through them joins nothing new.
    Obstacles withoutPinsOn(const QList<Point> &points) const
    {
        Obstacles result = *this;
        result.pins.removeIf([&points](const auto &pin) { return isOnWire(points, pin.first); });
        return result;
    }

    // Adds the segments of 'wire'.
    void add(const Wire &wire)
    {
        for (int i = 1; i < wire.points.size(); ++i)
            wires.append(qMakePair(wire.id, qMakePair(wire.points.at(i - 1), wire.points.at(i))));
        if (wire.points.size() >= 2) {
            ends.append(qMakePair(wire.id, wire.points.first()));
            ends.append(qMakePair(wire.id, wire.points.last()));
        }
    }
};

// The obstacles of 'sheet', with 'busLines' the wires of it that are buses
// laid as wires (Obstacles::busLines).
Obstacles obstaclesOf(const Sheet &sheet, const Library &library,
                      const QSet<ObjectId> &busLines = {});
// How bad a wire is, less is better (see badness() in wireroute.cpp), and
// whether it is clear: it joins no pin or wire it should not, goes through
// no body and runs along no pin or wire.
using Badness = std::tuple<int, int, int, int, qint64>;
Badness badness(const QList<Point> &points, const Obstacles &obstacles);
bool isClear(const Badness &badness);
QList<Point> laidBetween(const Point &from, const Point &to, bool upright,
                         const Obstacles &obstacles);
// The wire 'kept' (one point or more) laid on from its last point to 'to'
// the cheapest way over the grid of half the pin grid through 'to', going
// on the way its last segment goes or bending, never back over 'kept', and
// round what 'obstacles' holds; the whole wire, 'kept' first. Empty when
// there is no way, or when its last point is off that grid.
QList<Point> gridLaidOn(const QList<Point> &kept, const Point &to, const Obstacles &obstacles);
// The wire 'kept' (one point or more) laid on from its last point to 'to'
// by hand: the ways of routesBetween() with the ways aside, each the whole
// wire, straightened.
QList<QList<Point>> waysOn(const QList<Point> &kept, const Point &to);

// wireedit.cpp
// True when a wire of 'sheet' that is not of 'net', passing through 'point'
// or ending there, or a bus lies at 'point': a wire's end or a label put
// there would join that net too, or enter the bus.
bool liesOnOther(const Sheet &sheet, const QSet<ObjectId> &net, const Point &point);
// The point of the wire 'wire' of 'sheet', of the net 'net' (joinedWires()),
// nearest to 'from' (nearestOnWire()), or, where something else lies there
// (liesOnOther()), the nearest of those on half the pin grid along the wire
// where nothing does; nothing when there is none.
std::optional<Point> freePointOn(const Sheet &sheet, const Wire &wire, const QSet<ObjectId> &net,
                                 const Point &from);
// 'after', where wires of 'before' have been laid again by an edit, with
// what each held on to joined again to what is left of its net (see
// wireedit.cpp): the pins and wires of 'moved' left out, which the user
// moved, and the wire ends at 'parted', which the user took off.
Sheet withPinsKept(const Sheet &before, const Sheet &after, const Library &library,
                   const QSet<ObjectId> &moved = {}, const QList<Point> &parted = {});

// wireguard.cpp
// A point an edit took along: the things not moved at 'left', where it
// was, are one net with the moved ones at 'went', where it is.
struct Link
{
    Point left;
    Point went;
};
using Links = QList<Link>;
// The nets an edit should make: those of 'sheet', where the pins, power
// symbols, labels and wires of 'moved' join nothing that was not moved at
// the 'left' point of a link (what lies there now came from elsewhere), nor
// any wire not moved that lies on such a point (the edit lays it again),
// and with each of 'links' joined.
// The pins, power symbols and labels at a point of 'either' may be of
// either net: the user took the wire's end off them, and the wire may still
// pass them.
struct MeantNets
{
    Sheet sheet;
    QSet<ObjectId> moved;
    Links links;
    QList<Point> either = {};
};
// True when 'result' makes of the pins, power symbols and labels the nets
// 'meant' makes of them: those of the two that both have.
bool joinsAs(const Sheet &result, const MeantNets &meant, const Library &library);
// True when the net the wire 'wire' of 'before' was of still has in 'after'
// two or more of its wires and of the pins they join on one net, the wire
// itself being gone; 'to' then gets the point of that net nearest to where
// 'label', which lay on the wire, is, a pin or a point of a wire where
// nothing else lies, or nothing when the net has that name without the
// label. 'label' is not to be in 'after'.
bool netLivesOn(const Sheet &before, const Sheet &after, const Library &library,
                const ObjectId &wire, const Label &label, std::optional<Point> &to);
// True when a pin, a wire or a label of 'sheet' lies at 'point'.
bool joinsSomethingAt(const Sheet &sheet, const Library &library, const Point &point);
// A wire of a new id along 'points'.
Wire newWire(const QList<Point> &points);
// 'result', an edit of 'sheet', when it makes the nets 'meant' makes
// (joinsAs()); else what 'plain', when given, makes, when that does; else
// 'sheet', with 'refused', when given, set. 'refused' is cleared otherwise.
Sheet checkedEdit(const Sheet &sheet, const Sheet &result, const MeantNets &meant,
                  const std::function<Sheet()> &plain, const Library &library, bool *refused);

// wirefollow.cpp
// An end of a wire the user takes off what it lies on to 'to': the last end
// of 'wire' when 'last', else the first. The wire is led there as drawn,
// kept as it is with a leg added, when 'asDrawn', else stretched as a
// rubber band.
struct PulledEnd
{
    ObjectId wire;
    bool last = false;
    Point to;
    bool asDrawn = false;
};
// withWiresFollowing() without the check, with the ends 'pulls' taken off
// their nodes too, each run they end led to where it goes; a pulled bus is
// laid as a wire is.
Sheet wiresFollowing(const Sheet &before, const Sheet &after, const QSet<ObjectId> &moved,
                     const Library &library, const QList<PulledEnd> &pulls = {});
// The plain way to follow the objects 'moved', when wiresFollowing() joins
// what it should not: a new wire from each point that went, where something
// not moved is left there, to where it went, and from each end of a wire on
// a moved bus to where that point of the bus went; a branch of it is led on
// there itself.
Sheet plainlyFollowing(const Sheet &before, const Sheet &after, const QSet<ObjectId> &moved,
                       const Library &library);
Sheet withBusEntriesKept(const Sheet &before, const Sheet &after);
Sheet withMarksCarried(const Sheet &before, const Sheet &after, const QSet<ObjectId> &moved,
                       const Library &library);
QList<ObjectId> busGroups(const Sheet &sheet, const QSet<ObjectId> &ids);
Sheet busesAsWires(const Sheet &sheet, const QList<ObjectId> &ids);
Sheet wiresAsBuses(const Sheet &edited, const Sheet &original, const QList<ObjectId> &ids,
                   const QSet<ObjectId> &own);

} // namespace ppcb::wiring
