#pragma once

#include "library.h"
#include "schematic.h"

#include <QPointF>
#include <QSet>

namespace ppcb {

// Wires on a sheet: where they connect and how a new one is laid. A pin
// whose point lies anywhere on a wire, at an end or on its middle, is
// connected to it, unless the wire runs along the pin's own line, through
// the part (pinJoinsWire()); a wire connects to another only where one of
// its ends lies on the other, so wires that only cross are not connected.

// Where 'point', given in a symbol's own coordinates, lies on the sheet for
// a symbol placed at 'at': mirrored first, then turned 'rotation' degrees
// clockwise, then moved there.
Point placedPoint(const Point &at, int rotation, bool mirrored, const Point &point);
// The same for the symbol of 'component'.
Point componentPoint(const Component &component, const Point &point);

// A point of 'sheet' that wires connect to: the end of a pin of a component
// whose symbol the library has, or the point of a power symbol, whether
// the library has its symbol or not.
struct SheetPin
{
    // The component or the power symbol it belongs to.
    ObjectId owner;
    Point at;
    // The other end of its line, which wires laid by the program keep off.
    Point bodyEnd;
    // The number of a component's pin; empty for a power symbol.
    QString number;
};

// The pins of 'sheet': of every component in the order of its symbol's
// pins, then of every power symbol.
QList<SheetPin> sheetPins(const Sheet &sheet, const Library &library);

// True when a pin is joined to the line 'points' of a wire: its end 'at'
// lies on the line, and the line shares no length with the pin's own line,
// from 'at' to 'bodyEnd', along which it would only run through the part.
// A pin with no line is joined wherever its end lies on the wire.
bool pinJoinsWire(const Point &at, const Point &bodyEnd, const QList<Point> &points);
bool pinJoinsWire(const SheetPin &pin, const QList<Point> &points);

// The points of sheetPins().
QList<Point> pinPoints(const Sheet &sheet, const Library &library);
// The points of the pins of components alone: where a no-connect mark goes.
QList<Point> partPinPoints(const Sheet &sheet, const Library &library);

// True when 'point' lies on 'wire': on one of its segments, ends included.
// The same for a line of 'points', a wire's or a bus's.
bool isOnWire(const Wire &wire, const Point &point);
bool isOnWire(const QList<Point> &points, const Point &point);

// A segment of a wire as a click chooses it: the segment 'index' of the
// wire 'line', cut short at the pins and the ends of other wires lying
// inside it nearest to 'at' (millimetres) on either side, as a joint cuts
// it. 'sheet' has the wire with points of its own at those cuts, which
// change nothing drawn, and 'index' is the segment between them. The sheet
// and the index as they are for a bus, for a wire with nothing inside the
// segment, or for no such segment.
struct WirePiece
{
    Sheet sheet;
    int index = -1;
};
WirePiece wirePieceAt(const Sheet &sheet, const Library &library, const ObjectId &line,
                      int index, const QPointF &at);

// True when the wires 'a' and 'b' are joined: an end of one lies on the
// other. How nets() and the editing of wires join them.
bool wiresJoined(const QList<Point> &a, const QList<Point> &b);

// True when 'point' lies on a bus of 'sheet': a wire drawn to it ends there,
// as an entry into the bus, though it connects only by its label.
bool isOnBus(const Sheet &sheet, const Point &point);

// The wire 'points' that ends on a bus of 'sheet', entering it at 45
// degrees: when its last segment meets a level or upright segment of the
// bus square on and is 'step' long at least, its last 'step' is turned into
// a slant to the point 'step' along the bus, to the right of an upright wire
// and down from a level one, or the other way where the bus does not reach.
// A last segment that goes on the line of the bus into an end of it steps
// 'step' aside instead, down from a level bus and right of an upright one,
// and its last 'step' is a slant back into that end. 'points' as they are
// otherwise.
QList<Point> withBusEntry(const QList<Point> &points, const Sheet &sheet, Coord step);
// The same at both ends of the wire 'points', drawn on 'sheet' and not on it
// yet: each end that lies on a bus and does not join a pin or a wire there
// enters the bus at 45 degrees.
QList<Point> withBusEntries(const QList<Point> &points, const Sheet &sheet,
                            const Library &library, Coord step);

// True when a wire ending at 'point' would connect there: to a pin, or to
// a wire of 'sheet'.
bool isConnectionPoint(const Sheet &sheet, const Library &library, const Point &point);

// The ids of the wires joined to the wire 'wire' of 'sheet', one through
// another, the wire itself among them: where an end of one lies on another.
// Empty when the sheet has no such wire.
QSet<ObjectId> joinedWires(const Sheet &sheet, const ObjectId &wire);
// The same for the drawn line 'line' of 'sheet' (SheetGraphic, a Line):
// the lines of its style joined to it. Empty when the sheet has no such
// line.
QSet<ObjectId> joinedLines(const Sheet &sheet, const ObjectId &line);
// 'after', 'before' with the objects 'moved' moved, with the drawn lines
// not among them following as wires do: an end of one that lay on a moved
// line of its style goes as far as that line went, so that the lines stay
// joined.
Sheet withLinesFollowing(const Sheet &before, const Sheet &after, const QSet<ObjectId> &moved);

// 'sheet' with its wires as runs: each wire goes from one node to another,
// a node being a pin that joins it (pinJoinsWire()), a point where another
// wire ends, a bus, or a free end, with only corners between. So a wire
// is cut at every point inside it where another wire ends or a pin joins
// it, the part after the cut with a new id; and every two wires that end
// where the other begins are made one where just their two ends meet: no
// other wire on the point, no pin joining either, no bus, and the second
// does not go straight back along the first. The wire first in the list
// keeps its id and place; corners going on straight are dropped
// (simplifiedWire()). So the same lines are the same wires however they
// were drawn, and wires that only cross stay whole. First an end piece of
// a wire running along another wire it ends on is cut off up to where it
// leaves it, and a wire lying wholly on others is dropped: the piece only
// doubled the other wire. The document keeps its sheets so after every
// step.
Sheet withWiresAsRuns(const Sheet &sheet, const Library &library);

// Buses joined to each other as wires are: where an end of one lies on
// another. A bus drawn on to another is a branch of it, with its name.
// The ids of the buses joined to the bus 'bus' of 'sheet', one through
// another, the bus itself among them; empty when it has no such bus.
QSet<ObjectId> joinedBuses(const Sheet &sheet, const ObjectId &bus);
// The points where three or more ends of buses and buses meet, as
// junctions() counts them for wires: where a dot of the bus colour is drawn.
QList<Point> busJunctions(const Sheet &sheet);

// The points where three or more ends, pins and wires meet: where a dot is
// drawn. A wire passing through a point counts twice, so a wire ending on
// the middle of another makes a dot, and so do three wire ends on one point.
// A pin with no line (a wire pad's) is a mark on the wire, not a branch, and
// is not counted.
QList<Point> junctions(const Sheet &sheet, const Library &library);

// What a net is drawn with on a sheet: a component's pin ('id' the
// component, 'number' its pin), a power symbol, a label or a wire ('number'
// empty).
struct NetMember
{
    ObjectId id;
    QString number;
};

// A point where an edit of a sheet joins two nets the sheet held apart
// before it: 'a' of one touches 'b' of the other there.
struct NetsJoined
{
    Point at;
    NetMember a;
    NetMember b;
};

// Where 'after', the sheet 'before' edited, joins nets 'before' held apart:
// a pin, a power symbol or a label on another one or on a wire, or a wire's
// end on a wire, joined as nets() joins them, each of a different net of
// 'before'. What 'before' did not have is left out. Once for each point and
// pair of nets.
QList<NetsJoined> netsJoined(const Sheet &before, const Sheet &after, const Library &library);

// Two or more wires crossing at 'point' without a dot: passing through it,
// none ending there, no pin on it. Joining them there cuts one of them in
// two at it, so it gets a dot; 'sheet' as it is when they cannot be joined.
bool canJoinWiresAt(const Sheet &sheet, const Library &library, const Point &point);
Sheet withWiresJoinedAt(const Sheet &sheet, const Library &library, const Point &point);

// A dot at 'point' that can be taken away leaving wires crossing there:
// the wires ending at it go on straight across it two by two, and there is
// no pin and no bus on it. Separating them makes each such two one wire, so
// at least two wires pass through the point and none ends there; 'sheet' as
// it is when they cannot be separated.
bool canSeparateWiresAt(const Sheet &sheet, const Library &library, const Point &point);
Sheet withWiresSeparatedAt(const Sheet &sheet, const Library &library, const Point &point);

// The points after 'from' that lead to 'to': a corner, then 'to', each
// segment horizontal, vertical or at 45 degrees. 'diagonal' makes one of
// the two segments slant; 'swapped' turns the corner the other way: the
// vertical (or the slanted) segment first. Points that would repeat the
// one before are left out, so 'from' == 'to' gives none.
QList<Point> wireRoute(const Point &from, const Point &to, bool swapped, bool diagonal);

// 'points' without a point equal to the one before it and without corners
// that go on straight ahead.
QList<Point> simplifiedWire(const QList<Point> &points);

// The wire 'points' as wires that do not turn back over themselves, each
// stretch covered once: where it turns straight back, it is cut. When the
// way back stops short of where the segment before began, the wire ends at
// the corner and the rest goes on as a wire of its own from where the way
// back stops, on that segment; else the wire ends where that segment began,
// on the way back, and the rest goes on from the corner. Parts of one point
// are left out.
QList<QList<Point>> wiresNotTurningBack(const QList<Point> &points);

// How the program lays a wire again when what it is joined to goes: Hand
// tries a few ways with one or two bends and takes the least bad; Grid
// searches the nodes of half the pin grid for the cheapest way round the
// bodies of parts, the pins and the other wires, and lays it by hand where
// the wire is off that grid or no way is found.
enum class WireRouting { Hand, Grid };

// The drags below (withWiresFollowing() to withJointMoved()) are checked
// before their result is given: it must make of the pins, power symbols and
// labels the nets the user's own edit makes of them (see each), nothing
// joined or parted by how the program laid the wires. A result that fails
// is replaced by a plain one, where the program can make one: the wires
// left as they were and a new wire from each point that went to where it
// went. When that fails too, or there is none, the sheet is given back as
// it was and 'refused', when given, is set: the edit is not done.

// 'after', where the objects 'moved' of 'before' have been moved, turned or
// mirrored, with the other wires kept on them. A wire end that lay on a pin
// of a moved component or on a moved wire goes where that point went: a
// wire whose two ends only changed places, as on two pins of a part
// mirrored, stays as it is; the
// whole wire is shifted when both its ends went the same way and it comes
// onto no pin and no wire it was not on, and the ends of other wires on it
// go with it, else its last
// segment slides along with the end, or one or two bends lead on to where
// it goes. Of the ways to do it that keep the other wires joined to it, the
// one through the ends of the fewest pins it does not end on, then through
// the fewest bodies of parts, then along the fewest pins and
// other wires, then with the fewest corners, then the shortest is taken; a wire going back over itself is cut
// short. An end that also lay on a pin of a component left in place stays
// there. A wire left with no length is removed. A moved pin that touched a
// pin left in place gets a new wire to it, laid the same way, from that pin
// or from a wire there, joining it straight across from the moved pin,
// unless it lands on a wire that already reaches the pin it left. A
// moved pin that was joined to something and lands on the middle of a wire
// cuts the wire there, so that it is joined to it. Where several
// wire ends went together, an end at a point a wire already led still
// passes through stays there, joined to it, unless it would run along
// that wire from there: then it goes too. A moved wire
// whose end lay on a pin of a component left in place or on a bus left in
// place keeps that end there; an end that lay on a wire left as it is, even
// at such a pin, slides along the wires left as they are towards where it
// goes, as the end of a moved segment does (withSegmentMoved()); an end that
// lay on a wire laid again slides the same way along where that wire was,
// and the wire keeps passing through the point it gets to. A bend
// leads back to where the end is held, the least bad way of those that
// keep the pins on the wire, or the wire ends after the last of them when
// it passes there already; one left as a point is removed. A wire led
// after a pin keeps passing through it. An end on a pin
// that is moved as well just goes, whatever else lay there.
// A wire left in place that passes through a pin that goes counts as joined
// to it: it is cut at the pin first, and its two parts follow.
// A pin with nothing on it but the ends of two wires in one line, one going
// on the way the other comes, leaves the line they make as it is, and what
// else lies on the line stays on it: going along the line onto one of them,
// short of its next point, it slides along the line, one wire growing as
// the other shrinks; going anywhere else, it gets a new wire from the line,
// laid the way a pin that touched a pin left in place gets one, unless it
// lands on a wire joined to the line. The far ends of the two wires must
// stay for this.
// A wire that entered a bus at 45 degrees and still ends on one enters it
// at 45 degrees again where it comes to it (see withBusEntry()).
// What a wire laid again, or a part of one cut at a pin and gone, held on to
// is kept joined as in withSegmentMoved().
// A label or a no-connect mark not among 'moved' that lay on a pin goes with
// the pin; a label that lay on a wire stays as far along the same segment as
// it was while the wire keeps its number of corners, else where it was while
// still on the wire, else at the nearest point of the wire; a label whose
// wire is removed, and that lies on no wire, pin or bus after, is removed
// with it.
// The nets the user's edit makes: those of 'after' with each pin, power
// symbol and wire end of 'moved' joined to where it was; a moved wire
// leaves what lay on its middle, a moved label what it lay on.
// The ways above are those of WireRouting::Hand. On the grid a wire end
// that goes is led on from the point of the wire, after the last one that
// another wire is joined to, where that costs least, and a wire laid anew
// or led back takes the cheapest way there. A wire with one end going and
// another wire joined to it may instead end at the last such joint, the
// end being reached by a new wire from the nearest point of the net, when
// that is cheaper than going on round. An end going where other wires
// already lead may end on the nearest point of them instead.
Sheet withWiresFollowing(const Sheet &before, const Sheet &after, const QSet<ObjectId> &moved,
                         const Library &library, WireRouting routing = WireRouting::Hand,
                         bool *refused = nullptr);

// 'sheet' with one end of the wire 'wire' taken to 'to': the last end when
// 'last', else the first. The wire is led there the way withWiresFollowing()
// leads a wire end, keeping the other wires joined to it; it is removed when
// left with no length; labels on it go with it as in withWiresFollowing().
// A pin it passed through and no longer reaches is kept joined as in
// withSegmentMoved(). 'sheet' as it is when it has no such wire. The nets
// the user's edit makes: those of 'sheet' with the end taken off what it
// lay on and joined to what lies at 'to'; what it lay on may also stay
// joined, when the wire still passes it.
Sheet withWireEndAt(const Sheet &sheet, const Library &library, const ObjectId &wire, bool last,
                    const Point &to, WireRouting routing = WireRouting::Hand,
                    bool *refused = nullptr);

// 'sheet' with the segment 'index' (from point 'index' to the next) of the
// wire 'wire' moved by 'delta', across itself only when it is level or
// upright. The segments next to it grow or shrink, or bend to reach it; an
// end of the wire that lies on another wire slides along it as far as the
// move goes its way, even from a pin there, as far as the wires there reach,
// and a bend leads on from where it gets to; else an end joined to a pin,
// a wire or a bus stays, and a bend leads to it. The ends of other wires on the segment
// go along with it; those on a segment next to it that shrinks away from
// them go to the corner it leaves them for; labels on the wire go with it as
// in withWiresFollowing(). What the wire, or a wire going with it, held on
// to and that nothing joins to what is left of its net any more gets a wire
// of its own to the nearest point of that: a pin it passed through, at a
// corner or along a segment, the end of another wire on it, another wire
// its end lay on. Of a wire laid onto its net and gone, what is left of its
// net is the wires it was joined to; when nothing is, it stays as it was.
// 'sheet' as it is
// when it has no such segment or the move is nothing. The nets the user's
// edit makes: those of 'sheet' with the segment also where it went,
// joined there to what it lies on and at its ends to where they were.
Sheet withSegmentMoved(const Sheet &sheet, const Library &library, const ObjectId &wire,
                       int index, const Point &delta, WireRouting routing = WireRouting::Hand,
                       bool *refused = nullptr);

// withWireEndAt() and withSegmentMoved() for the bus 'bus': it is laid the
// way a wire is, and the wires that enter it go with it as the wires on a
// wire do, entering it at 45 degrees again. Its branches, and the bus it
// branches off (joinedBuses()), are laid as wires joined to it are. A whole
// bus moved in withWiresFollowing() takes the wires that enter it and its
// branches along the same way. A bus joins nothing: the nets the user's
// edit makes are those of 'sheet', and there is no plain result.
Sheet withBusEndAt(const Sheet &sheet, const Library &library, const ObjectId &bus, bool last,
                   const Point &to, WireRouting routing = WireRouting::Hand,
                   bool *refused = nullptr);
Sheet withBusSegmentMoved(const Sheet &sheet, const Library &library, const ObjectId &bus,
                          int index, const Point &delta, WireRouting routing = WireRouting::Hand,
                          bool *refused = nullptr);

// A joint of 'sheet' at 'point': the one wire passing through it, with the
// end of one other wire or more there; or, where wires are runs
// (withWiresAsRuns()) and none passes through, three wire ends or more
// there, two of them going on straight across it, which make the line
// through it, the first of those two in the list counting. The id of that
// wire, or of the first of the two; null when there is no such wire or
// more than one passes through, or a pin or a bus is there.
ObjectId jointWire(const Sheet &sheet, const Library &library, const Point &point);

// 'sheet' with the joint at 'from' (jointWire()) slid along the wire passing
// through it, the two wires making the line through it made that one wire
// first, the first keeping its id, to the point of that wire nearest 'to', on whatever segment:
// that wire stays as it is, and each wire ending at the joint has that end
// led there as withWireEndAt() leads it, keeping the pins it passed through. 'sheet' as it is when 'from' is no
// joint or the point is 'from'. The joint stays on its net: the nets the
// user's edit makes are those of 'sheet', and there is no plain result.
Sheet withJointMoved(const Sheet &sheet, const Library &library, const Point &from,
                     const Point &to, WireRouting routing = WireRouting::Hand,
                     bool *refused = nullptr);

} // namespace ppcb
