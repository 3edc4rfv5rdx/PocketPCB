#pragma once

#include "coppershape.h"
#include "project.h"
#include "zonefill.h"

#include <QHash>
#include <QPointF>
#include <QPolygonF>
#include <QRectF>
#include <QSet>

#include <functional>

#include <optional>

namespace ppcb {

// Laying tracks on the board and finding the copper they join.

// The points of a track from 'from' to 'to' at the angles of the board: a
// straight piece, level or upright, and a piece at 45 degrees, the
// straight one first or, with 'diagonalFirst', the slanted one. Both ends
// are in it, and no point twice: two points when one piece will do.
QList<Point> trackCorners(const Point &from, const Point &to, bool diagonalFirst);

// The point of the straight piece 'from'-'to' nearest to 'at'.
QPointF nearestOnPiece(const QPointF &from, const QPointF &to, const QPointF &at);
// 'at' lies on the piece of 'track' between its ends, not on an end.
bool insidePiece(const Track &track, const Point &at);
// How far apart the pieces 'a'-'b' and 'c'-'d' are (millimetres): 0 when
// they cross.
double piecesApart(const QPointF &a, const QPointF &b, const QPointF &c, const QPointF &d);
// 'track' of 'board' has copper in a keep-out area on its side.
bool trackInKeepOut(const Board &board, const Track &track);

// Copper a track may start from or end on: a pad of a part, the pad of a
// mounting hole, a via, or a point of a track.
struct CopperPoint
{
    // Where a track joins it: the middle of a pad or of a via, the end of
    // a track, or the point of a track nearest to the cursor.
    Point at;
    QString net;
    // The sides of the board it is on, as the board's copper allows.
    bool top = false;
    bool bottom = false;

    bool on(BoardSide side) const { return side == BoardSide::Top ? top : bottom; }
};

// The copper of a pad of a part or of a mounting hole, where track ends
// lie and what tracks of other nets keep off.
struct PadPoint
{
    Point at;
    bool top = false;
    bool bottom = false;
    // The placement or the hole it is of.
    ObjectId owner;
    // Its net, empty for none.
    QString net;
    // Its copper (placedPadCopper()).
    CopperShape copper;

    bool on(BoardSide side) const { return side == BoardSide::Top ? top : bottom; }
};

// The pads of the placements and of the holes with a pad of 'board'.
QList<PadPoint> padPoints(const Board &board, const Library &library);
// Whether 'at' joins a pad of sizes 'sizeX' by 'sizeY' with its middle at
// 'middle': within the square of the larger size, whichever way the pad is
// turned.
bool onPadSquare(const Point &middle, Coord sizeX, Coord sizeY, const Point &at);

// The point of 'board' a measurement takes near 'at' (millimetres), within
// 'reach' of it: the nearest middle of a pad (padPoints()), a hole or a
// via, end of a track, or corner of the outline; nothing when none is.
std::optional<Point> measurePointNear(const Board &board, const Library &library,
                                      const QPointF &at, double reach);

// The pad of a part under 'at' (millimetres), or within 'reach' of it, the
// last placed first; nothing when there is none.
std::optional<CopperPoint> padAt(const Board &board, const Library &library, const QPointF &at,
                                 double reach);
// The copper under 'at' (millimetres), or within 'reach' millimetres of it:
// a pad first, then a via, then the end of a track, then a track; on either
// side, the one laid last of several. Nothing when there is none.
std::optional<CopperPoint> copperAt(const Board &board, const Library &library, const QPointF &at,
                                    double reach);

// The track under 'at' (millimetres), within 'reach' millimetres of its
// edge: one on 'first' before one on the other side, the one laid last of
// several; null when there is none.
ObjectId trackAt(const Board &board, const QPointF &at, double reach, BoardSide first);
// All the tracks under 'at' so, in that order: those on 'first', then those
// on the other side, each the one laid last first.
QList<ObjectId> tracksAt(const Board &board, const QPointF &at, double reach, BoardSide first);
// The via under 'at', within 'reach' of its edge; null when there is none.
ObjectId viaAt(const Board &board, const QPointF &at, double reach);
// The wire link with a pad under 'at', within 'reach' of its edge; null when
// there is none.
ObjectId linkAt(const Board &board, const QPointF &at, double reach);
// The wire link whose wire runs under 'at', within 'reach' of its edge,
// pads aside; null when there is none.
ObjectId linkWireAt(const Board &board, const QPointF &at, double reach);
// The pieces of track left over that join nothing: one with an end on no
// copper of its side (a pad, a via, a wire link pad, another track, or the
// copper of its net in 'fills', zoneFills() of the board: joinedByFill()),
// the pieces left so when those go, and one lying wholly on the copper of
// one pad with nothing else on its ends.
QSet<ObjectId> trackStubs(const Board &board, const Library &library,
                          const QList<ZoneFill> &fills = {});
// 'board' with the loose ends of its copper 'ids' taken away, one at a
// time while there are any: a via with copper on one side only and on no
// pad goes; a piece of track with an end on no copper of its side (a pad, a
// via, another track) is cut back to the last point inside it where such
// copper joins it, a fork, or goes when there is none. The copper of its net
// in 'fills', zoneFills() of 'board', is such copper for both
// (joinedByFill()). They are not made again as ends go: a piece a fill alone
// holds stays, also when nothing else of its net reaches that fill. What
// taking up the run of a connection (trackRun()) leaves at a fork is tidied
// so.
Board withLooseEndsTrimmed(const Board &board, const Library &library,
                           const QSet<ObjectId> &ids, const QList<ZoneFill> &fills = {});
// Of the stubs (trackStubs()), those lying wholly on the copper of one pad
// or within 'reach' millimetres of it.
QSet<ObjectId> stubsOnPads(const Board &board, const Library &library, double reach);
// The tracks, the vias and the wire links lying wholly inside 'rect'
// (millimetres).
QSet<ObjectId> tracksInside(const Board &board, const QRectF &rect);
// The track 'id' and the tracks going on from it end to end, on its side or
// through a via, up to a pad of a part or a hole and up to a fork: a point
// where three or more ends meet, or a piece with another track ending on
// its middle, which stays out unless it is 'id' itself. The vias whose
// tracks are all in it go with it: the whole of a track from pad to pad,
// as it was laid.
QSet<ObjectId> trackRun(const Board &board, const Library &library, const ObjectId &id);
// The runs (trackRun()) of the tracks ending on the middle of a pad, on a
// side it has copper on, of the placements or the holes 'ids': the tracks
// that go with them when they are taken off the board.
QSet<ObjectId> tracksOfPads(const Board &board, const Library &library,
                            const QSet<ObjectId> &ids);
// The tracks on a side 'board' has no copper on and, on a board with copper
// on one side only, every via: copper that joins nothing there.
QSet<ObjectId> offSideCopper(const Board &board);
// The board without the tracks, the vias and the wire links 'ids'.
Board withoutTracks(const Board &board, const QSet<ObjectId> &ids);
// The board without any track, via or wire link, as it is shown while they
// are hidden.
Board withoutAnyTracks(const Board &board);
// 'after', a change of 'before' that moved or turned parts or holes, with
// the ends of its tracks that lay on the middle of a pad of their net and
// side in 'before' moved to where that pad is now. A piece one end of which
// goes is laid again from its other end at the board's angles
// (trackCorners()), when it was at one: the way that goes on as it went,
// else the one leaving the pad straight; its new corner starts a new piece
// like it. When its far end is a bend held by nothing else, and the way
// from where the piece before it begins goes on as that piece went, both
// are laid again from there instead: that piece only grows or shrinks.
// A way whose first piece would go back over the piece before shortens
// that piece instead of lying doubled on it. A piece at an angle of its own, or both of whose ends go,
// stretches; one moved whole stays whole. A pad left where it was holds the
// ends on it; a piece shrunk to nothing goes. The tracks 'carried', moved
// whole with the parts, stay as they are in 'after'.
Board withTracksFollowingPads(const Board &before, const Board &after, const Library &library,
                              const QSet<ObjectId> &carried = {});
// 'after', a change of 'before' that gave the placements 'ids' other
// footprints, with their tracks going along: an end on the middle of a pad
// goes to the pad of the same number in the new footprint, the last piece
// stretching (one shrunk to nothing goes), and the runs (trackRun()) from a
// pad the new footprint lacks are deleted.
Board withTracksOnNewFootprints(const Board &before, const Board &after, const Library &library,
                                const QSet<ObjectId> &ids);
// The parts 'ids' put on the other side (withPlacementsFlipped()), the
// tracks on their pads through the board following the pads, and the runs
// (trackRun()) from a pad that left the side of its track deleted.
Board withPartsFlipped(const Board &board, const Library &library, const QSet<ObjectId> &ids,
                       const Point &center);
// 'after', a change of 'before' that stretched tracks after pads moved
// (withTracksFollowingPads(), withTracksOnNewFootprints()), without the runs
// (trackRun()) of the tracks whose shape the change altered where they now
// cross copper of another net on their side, or come nearer to it than the
// clearance of their net's class: those connections go back to the
// ratsnest instead of shorting. The tracks laid new by the change are
// checked too; those moved whole are left alone. A shorting piece in a
// bend of two changed pieces, one straight and one at 45 degrees, first
// has the bend turned the other way round (trackCorners()), kept when that
// shorts nothing. The classes and the
// footprints come from 'design'.
Board withoutShortingStretches(const Board &before, const Board &after, const Design &design);
// Of the tracks 'ids' of 'board', those that cross copper of another net on
// their side, or come nearer to it than the clearance of their net's class;
// the pads a track ends on are its own.
QSet<ObjectId> shortingTracks(const Board &board, const Design &design, const QSet<ObjectId> &ids);

// Whether the end 'at' of 'track', where no other track ends, lies on copper
// of its net though not on the middle of it: a pad, a via or a track of its
// side. The tracks that share an end with 'track' do not count.
bool joinedBeside(const Board &board, const Library &library, const Track &track,
                  const Point &at);

// 'board' with 'track' laid on it, a new piece. A piece it goes straight on
// from or to, as one track, the two alone at that point with nothing to hold
// them there (cornerNeighbour()), is made one with it, under the id of
// 'track'; not those of 'apart', nor one the autorouter narrowed.
Board withTrackLaid(const Board &board, const Library &library, const Track &track,
                    const QSet<ObjectId> &apart = {});

// Dragging tracks. The other piece of track ending where the end 'atTo'
// (else the start) of the track 'id' is, on its side, when the two alone
// meet there with no pad, no via and no track of their net going on through
// the point: a corner of one track. Null otherwise.
ObjectId cornerNeighbour(const Board &board, const Library &library, const ObjectId &id,
                         bool atTo);
// The corner at that end of the track 'id' (cornerNeighbour()) moved to
// 'to', the two pieces laid again to it from their far ends: straight and at
// 45 degrees (trackCorners()), or straight with 'anyAngle'. A piece ending on
// the middle of either is made longer or shorter along its way to meet them
// again. The board as it is when there is no such corner, or when such a
// piece, a via on either, or a pad it alone joins would be left hanging.
Board withTrackCornerMoved(const Board &board, const Library &library, const ObjectId &id,
                           bool atTo, const Point &to, bool anyAngle);
// The straight track 'id', at the board's angles, cut in two where it is
// nearest to 'at' (millimetres), on the grid 'gridStep' along it: a bend to
// drag (cornerNeighbour()), though straight yet, the track's first part
// keeping its id. It lasts until a drag makes pieces in one line one again.
// Nothing when that point is an end of the track, or something is joined to
// the track there.
std::optional<Board> withTrackBend(const Board &board, const Library &library, const ObjectId &id,
                                   const QPointF &at, Coord gridStep);
// The bends of 'board' that are straight yet (withTrackBend()): where two
// pieces of one track meet alone in one line, off the pads and the vias, so
// that they can be marked.
QList<Point> straightBends(const Board &board, const Library &library);
// The piece 'id' moved across itself by 'delta': a level piece up or down, an
// upright one sideways, one at 45 degrees by whole cells of 'gridStep'
// across it, another by 'delta' as it is. A piece going on from an end is
// made longer or shorter along its way to meet it; when it cannot, it is
// laid again to it at the board's angles, with the piece before it as
// withTracksFollowingPads() does, or alone when it is in one line with the
// piece moved; an end on a pad, a via or a fork gets a
// new piece to it, and so does one on copper of its net beside the middle of
// that; an end on the middle of another track slides along it, and past its
// end a new piece goes on from there; a free end just moves. Moved past where the pieces on
// either side meet, so that it would shrink to nothing or turn round, the
// board stays as it is. A
// piece ending on it between its ends is made longer or shorter along its
// way to meet it again; when one cannot, or a via on it or a piece joined to
// one made shorter would be left hanging, or a pad unjoined, the board stays
// as it is.
Board withTrackPieceMoved(const Board &board, const Library &library, const ObjectId &id,
                          const Point &delta, Coord gridStep);
// Why a drag of track or of a via stopped short of where the mouse is: copper
// of another net, a hole, the edge of the board or of a slot, a keep-out area,
// for a via an SMD pad, whose solder would run off into its hole, or no way to
// lay it further.
enum class TrackHold { None, Short, Hole, Edge, Area, SmdPad, Blocked };
// The tracks of 'after' that are new or whose ends differ from 'before'.
QSet<ObjectId> changedTracks(const Board &before, const Board &after);
// What holds back the change of tracks from 'before' to 'after': the first
// of the changed ones found to come nearer than the rules allow to copper of
// another net, to a hole without copper round it or to the edge of the board
// or of a slot, or into a keep-out area of its side. What it was too near to
// there already, and is no nearer to now, does not count, so that a track can
// be dragged out of there. Unlike for shortingTracks(), a pad of another net
// is not its own for ending on it. A via moved is held back so too, on either
// side, and by a hole its own would run into, and by an SMD pad of its net.
TrackHold moveHold(const Board &before, const Board &after, const Design &design);
// withTrackPieceMoved() of the board of 'design' a grid step across at a
// time, up to 'delta': the last move that changes the board and that nothing
// holds back (moveHold()), stopping at
// the first that does not; the board as it is when even the first does not.
// 'held' says why it stopped short of 'delta', if it did.
Board withTrackPieceMovedClear(const Design &design, const ObjectId &id, const Point &delta,
                               Coord gridStep, TrackHold *held);
// The piece 'id' of the board of 'design' moved across by 'delta' past what
// withTrackPieceMovedClear() stops at, and joined to the rest of its track
// round it (withPieceJoinedRound()), 'at' being where the mouse is; nothing
// when it cannot be, or would short.
std::optional<Board> withTrackPieceMovedRound(const Design &design, const ObjectId &id,
                                              const Point &delta, const QPointF &at,
                                              Coord gridStep);
// withTrackCornerMoved() of the board of 'design' to the grid points on the
// way from the corner to 'to', a grid step along the longer axis at a time,
// by the same rule.
Board withTrackCornerMovedClear(const Design &design, const ObjectId &id, bool atTo,
                                const Point &to, bool anyAngle, Coord gridStep,
                                TrackHold *held);
// The via 'id' moved to 'to', the tracks of its net ending on it or going
// through its middle following it as withTracksFollowingPads() has them follow
// a pad. A piece ending on the middle of one of those is made longer or
// shorter along its way to meet it again. The board as it is when the via is
// there already, or when something it joins would be left unjoined.
Board withViaMoved(const Board &board, const Library &library, const ObjectId &id,
                   const Point &to);
// withViaMoved() of the board of 'design' to 'to' when nothing holds it back
// there (moveHold()), whatever is in between; else to the grid points on the
// way there, as withTrackCornerMovedClear() goes.
Board withViaMovedClear(const Design &design, const ObjectId &id, const Point &to,
                        Coord gridStep, TrackHold *held);
// 'board' with its pieces of track 'ids' (every one when empty) moved across
// themselves (withTrackPieceMoved()), a cell of 'gridStep' at a time and a
// few cells at most, wherever that leaves them more room to the copper of
// other nets on their side and to the edge of the board, where nothing holds
// them back (moveHold()): tracks put in the middle of the room they run in. Only a
// piece between two corners (cornerNeighbour()) moves, so none is added.
// The pieces beside it are made longer or shorter for it, and pieces that go
// on straight from each other are made one where it changes them, not
// elsewhere. A move that would change one of 'kept' is not made.
// 'keepGoing', when set, is asked before each piece: false stops it with
// what is moved so far.
Board withTracksSpread(const Board &board, const Design &design, Coord gridStep,
                       const QSet<ObjectId> &ids = {},
                       const std::function<bool()> &keepGoing = {},
                       const QSet<ObjectId> &kept = {});
// The tracks, the vias and the wire links 'ids' moved by 'delta'.
Board withTracksMoved(const Board &board, const QSet<ObjectId> &ids, const Point &delta);
// The tracks and the vias 'ids' as laid by hand: no longer the
// autorouter's (Track::autorouted).
Board withTracksByHand(const Board &board, const QSet<ObjectId> &ids);
// The designators the wire links of 'board' have, the empty ones left out.
QStringList linkDesignators(const Board &board);
// 'board' with each wire link lacking a designator given the first free
// one of linkPrefix(), free of the components of 'schematic' and of the
// other links, in the order the links are on the board.
Board withLinkDesignators(const Board &board, const Schematic &schematic);
// The places a track was narrowed (Track::necked) among 'tracks': each run
// of narrowed tracks joined end to end on one side, as the rectangle round
// its copper, in millimetres.
QList<QRectF> narrowPlaces(const QList<Track> &tracks);
// The tracks 'ids' 'width' wide, no longer necked (Track::necked).
Board withTracksWidth(const Board &board, const QSet<ObjectId> &ids, Coord width);
// The tracks 'ids' moved to 'side'.
Board withTracksSide(const Board &board, const QSet<ObjectId> &ids, BoardSide side);

// The net class of the net 'net' of 'design' (netClassOf()); the default
// class for a net the schematic does not have, or for no net. Null only for
// a project without classes.
const NetClass *trackClass(const Design &design, const QString &net);
// The class named 'groupClass', of a group of pins (PinGroup), when
// 'design' has one of that name; else the class of the net 'net', as above.
const NetClass *trackClass(const Design &design, const QString &net, const QString &groupClass);
// The same for many nets, the nets of the schematic found once: for a
// check that asks for every piece of copper.
class TrackClasses
{
public:
    explicit TrackClasses(const Design &design);
    const NetClass *of(const QString &net) const;
    // The clearance copper of 'net' keeps: its class's, the rules' for a
    // project without classes.
    Coord clearance(const QString &net) const;
    // The clearance between copper of 'a' and of 'b': the larger of theirs.
    // Every check that keeps copper of two nets apart asks this.
    Coord clearanceBetween(const QString &a, const QString &b) const;

private:
    const Design &m_design;
    // The class name of each net of the schematic.
    QHash<QString, QString> m_names;
};

} // namespace ppcb
