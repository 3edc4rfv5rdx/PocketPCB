#pragma once

#include "board.h"
#include "library.h"
#include "paint.h"

#include <QPointF>
#include <QRectF>
#include <QSet>
#include <QStringList>

namespace ppcb {

// Choosing and changing the placements of the board. A locked placement
// (Placement::locked) is not moved or turned by any of these; its texts may
// still be moved, as they are the silkscreen's, not the part's place.

// The placement under 'at' (millimetres), the one drawn last of several;
// null when there is none.
ObjectId placementAt(const Board &board, const Library &library, const QPointF &at);
// The placements lying wholly inside 'rect' (millimetres).
QSet<ObjectId> placementsInside(const Board &board, const Library &library, const QRectF &rect);
// The rectangle holding the placements 'ids'; empty when there are none.
QRectF placementsBounds(const Board &board, const Library &library, const QSet<ObjectId> &ids);
// The point of 'placement' that lands on the grid when it is dragged: its
// pad 1 where it stands on the board, so that pads a whole number of grid
// steps from it land on the grid too, while the part turns about its own
// point in its middle; its first pad when none is numbered 1, its own
// point when it has no pads or the library lacks its footprint.
Point placementGridPoint(const Placement &placement, const Library &library);
// The designators of the placements 'ids' on the wrong side of a board
// with copper on one side, in the order of the board: a part with leads
// through holes on the side of the copper, which it is soldered to from
// the other, or one of surface pads only away from it. None on a board with
// copper on both sides.
QStringList partsOnWrongSide(const Board &board, const Library &library, const QSet<ObjectId> &ids);

// A text a placement shows on the silkscreen: its designator or its value;
// or the designator of a wire link, its owner then the link.
struct PlacementText
{
    ObjectId owner;
    ComponentText text = ComponentText::Designator;
    // The other text of a placement is taken with it: they move together.
    bool both = false;

    bool isNull() const { return owner.isNull(); }
};
bool operator==(const PlacementText &a, const PlacementText &b);

// The text shown under 'at' (millimetres), the one drawn last of several
// (those of wire links over those of placements); null when there is none.
PlacementText placementTextAt(const Board &board, const QPointF &at);
// Where that text stands; the origin when the board has no such placement
// or link.
Point placementTextPoint(const Board &board, const PlacementText &text);

// The placements 'ids' moved by 'delta', their texts with them.
Board withPlacementsMoved(const Board &board, const QSet<ObjectId> &ids, const Point &delta);
// The placements 'ids' turned by 90 degrees clockwise, as seen from the top,
// about 'center', their texts going round them. Turning four times gives
// the board back.
Board withPlacementsRotated(const Board &board, const QSet<ObjectId> &ids, const Point &center);
// The placements 'ids' put on the other side of the board, their points
// mirrored left to right about the upright line through 'center', as seen
// from the top. Each is mirrored about its own point left to right or top
// to bottom, whichever moves its pads in 'library' less (left to right when
// alike), so that a resistor keeps its pads where they were; its texts are
// mirrored with it. Locked ones stay. Flipping twice gives the board back.
Board withPlacementsFlipped(const Board &board, const Library &library, const QSet<ObjectId> &ids,
                            const Point &center);
// True when the body of a part on 'footprint' may lie on either side of its
// pads: its numbered pads, all with holes, stand in one row, and the
// silkscreen drawing of its body lies beside the row, as of a capacitor or
// a TO-220 lying on the board, so that its leads may be bent the other way.
// A part standing over its pads would have its pins in the wrong order.
bool canBodyBeMirrored(const Footprint &footprint);
// The same for one of the placements 'ids' at least.
bool canBodiesBeMirrored(const Board &board, const Library &library, const QSet<ObjectId> &ids);
// The bodies of the placements 'ids' that may be (canBodyBeMirrored()) put
// on the other side of their rows of pads, their texts with them, the
// numbered pads staying where they are. Locked ones stay. Mirroring twice
// gives the board back.
Board withBodiesMirrored(const Board &board, const Library &library, const QSet<ObjectId> &ids);
// The text, or both, moved by 'delta' away from where it stands; its placement or
// link stays.
Board withPlacementTextMoved(const Board &board, const PlacementText &text, const Point &delta);
// The gap between placements packed, and between them and the board, in
// nanometres.
constexpr Coord NEW_PLACEMENT_GAP = 1270000;
// The placements 'ids' packed in columns to the right of the outline and of
// everything else on the board, from the top of the outline down, in the
// order of their designators, the columns about as tall as the block of
// them is wide, each placement's point on the grid of 'gridStep'. A board
// with neither an outline nor other placements has the block at the origin.
Board withPlacementsPacked(const Board &board, const Library &library, const QSet<ObjectId> &ids,
                           Coord gridStep);

// The placements 'ids' locked or unlocked.
Board withPlacementsLocked(const Board &board, const QSet<ObjectId> &ids, bool locked);
// True when there is a placement among 'ids' and every one of them is locked.
bool arePlacementsLocked(const Board &board, const QSet<ObjectId> &ids);

// Mounting holes (MountingHole).

// The diameter a new hole has until another is chosen: for an M3 screw.
constexpr Coord DEFAULT_HOLE_DRILL = 3200000;
// The width of the copper ring a hole without one gets when it is made
// plated.
constexpr Coord DEFAULT_HOLE_RING = 1000000;

// The hole under 'at' (millimetres), or within 'reach' millimetres of its
// middle when it is smaller than that; the one placed last of several;
// null when there is none.
ObjectId holeAt(const Board &board, const QPointF &at, double reach);
// The holes lying wholly inside 'rect' (millimetres).
QSet<ObjectId> holesInside(const Board &board, const QRectF &rect);
// A new hole of diameter 'drill' at 'at', without plating.
MountingHole newHole(const Point &at, Coord drill);
// A locked hole (MountingHole::locked) is not moved, changed or taken off
// by any of these.
// The holes 'ids' moved by 'delta'.
Board withHolesMoved(const Board &board, const QSet<ObjectId> &ids, const Point &delta);
// The holes 'ids' of diameter 'drill'.
Board withHolesDrill(const Board &board, const QSet<ObjectId> &ids, Coord drill);
// The holes 'ids' made plated, a hole without a ring getting
// DEFAULT_HOLE_RING and every one its pad on both sides, or not plated,
// their rings and nets taken off with it (a ring without plating is given
// by withHolesRing()).
Board withHolesPlated(const Board &board, const QSet<ObjectId> &ids, bool plated);
// A copper ring 'ring' wide fits 'hole': any ring, or none (0) on a hole
// without plating, as a plated one needs its ring.
bool takesRing(const MountingHole &hole, Coord ring);
// The holes 'ids' with copper rings 'ring' wide; 0 takes the ring and its
// net off. A hole the ring does not fit (takesRing()) keeps its own.
Board withHolesRing(const Board &board, const QSet<ObjectId> &ids, Coord ring);
// The board without the holes 'ids'.
Board withoutHoles(const Board &board, const QSet<ObjectId> &ids);
// True when there is a hole among 'ids' and every one of them is plated.
bool areHolesPlated(const Board &board, const QSet<ObjectId> &ids);
// The holes 'ids' with their pads on 'sides'; a plated hole keeps its pad
// on both.
Board withHolesPadSides(const Board &board, const QSet<ObjectId> &ids, CopperSides sides);
// The holes 'ids' that have a pad joined to 'net'; empty for none.
Board withHolesNet(const Board &board, const QSet<ObjectId> &ids, const QString &net);
// The holes 'ids' locked or unlocked.
Board withHolesLocked(const Board &board, const QSet<ObjectId> &ids, bool locked);
// True when there is a hole among 'ids' and every one of them is locked.
bool areHolesLocked(const Board &board, const QSet<ObjectId> &ids);

// Texts of the author's own on the silkscreen (BoardGraphic of
// GraphicKind::Text); the other kinds of Board::graphics are left alone by
// these.

// The letter height of the first text put on the board.
constexpr Coord DEFAULT_BOARD_TEXT_HEIGHT = 1905000;
// The letter heights offered in the menu of a text, on the grid.
constexpr Coord BOARD_TEXT_HEIGHTS[] = {1270000, 1905000, 2540000, 3810000, 5080000};
// What a new text offers to be typed over: the title, the revision after
// "rev." and the date without its dashes of 'block'
// (Document::titleBlockShown()), those it has, a dash between them, as in
// "Ampl-rev.B-20261129".
QString offeredBoardText(const TitleBlock &block);
// A new text 'text' of letter height 'height', centred on 'at', on the
// silkscreen of 'side'.
BoardGraphic newBoardText(const Point &at, const QString &text, Coord height, BoardSide side);
// The text under 'at' (millimetres), within 'reach' of its rectangle as it
// is turned, the one drawn last of several; only on the silkscreen layers
// 'shown' holds; null when there is none.
ObjectId boardTextAt(const Board &board, const QPointF &at, double reach,
                     const BoardLayerSet &shown);
// The texts lying wholly inside 'rect' (millimetres), on those layers.
QSet<ObjectId> boardTextsInside(const Board &board, const QRectF &rect,
                                const BoardLayerSet &shown);
// The texts of the board among 'ids'.
QSet<ObjectId> boardTextsOf(const Board &board, const QSet<ObjectId> &ids);
// The texts 'ids' moved by 'delta'.
Board withBoardTextsMoved(const Board &board, const QSet<ObjectId> &ids, const Point &delta);
// The texts 'ids' turned by 90 degrees clockwise, as seen from the top,
// their anchors going round 'center'. Turning four times gives the board
// back.
Board withBoardTextsRotated(const Board &board, const QSet<ObjectId> &ids, const Point &center);
// The texts 'ids' put on the silkscreen of the other side, their anchors
// mirrored left to right about the upright line through 'center', each
// read the right way from its new side. Flipping twice gives the board
// back.
Board withBoardTextsFlipped(const Board &board, const QSet<ObjectId> &ids, const Point &center);
// The texts 'ids' on the silkscreen of 'side'; mirrored about their own
// anchors where that is the other one.
Board withBoardTextsSide(const Board &board, const QSet<ObjectId> &ids, BoardSide side);
// The texts 'ids' of letter height 'height'.
Board withBoardTextsHeight(const Board &board, const QSet<ObjectId> &ids, Coord height);
// The text 'id' saying 'text', which must not be empty.
Board withBoardText(const Board &board, const ObjectId &id, const QString &text);
// The board without the texts 'ids'.
Board withoutBoardTexts(const Board &board, const QSet<ObjectId> &ids);

// Copper and keep-out areas and slots (Zone): drawn and changed corner by corner as
// the outline is (outline.h, sharpOutline()); the helpers below take both.

// A new copper area with its corners at 'points', on 'side', joined to
// 'net', kept 'clearance' from copper of other nets.
Zone newZone(const QList<Point> &points, BoardSide side, const QString &net, Coord clearance);
// A new keep-out area with its corners at 'points', on both sides.
Zone newKeepOut(const QList<Point> &points);
// A new slot with its corners at 'points'.
Zone newSlot(const QList<Point> &points);
// The corner, or else the side, of a copper area within 'reach'
// millimetres of 'at', on the sides 'sides': of those among 'first' before
// the others, of the one drawn last before those under it.
struct ZoneEdge
{
    ObjectId zone;
    int corner = -1;
    int side = -1;
    bool isNull() const { return zone.isNull(); }
};
ZoneEdge zoneCornerAt(const Board &board, const QPointF &at, double reach,
                      const QSet<ObjectId> &first, CopperSides sides);
ZoneEdge zoneSideAt(const Board &board, const QPointF &at, double reach,
                    const QSet<ObjectId> &first, CopperSides sides);
// The copper area whose outline holds 'at' (millimetres), on the sides
// 'sides', the one drawn last of several; null when there is none.
ObjectId zoneAt(const Board &board, const QPointF &at, CopperSides sides);
// The copper areas among 'ids'.
QSet<ObjectId> zonesOf(const Board &board, const QSet<ObjectId> &ids);
// The copper areas lying wholly inside 'rect' (millimetres).
QSet<ObjectId> zonesInside(const Board &board, const QRectF &rect);
// A locked area (Zone::locked) is not moved, reshaped or taken off by these.
// The copper areas 'ids' moved by 'delta'.
Board withZonesMoved(const Board &board, const QSet<ObjectId> &ids, const Point &delta);
// The copper area 'id' with its corners at 'corners' (their radii left out).
Board withZoneCorners(const Board &board, const ObjectId &id,
                      const QList<OutlineCorner> &corners);
// The copper areas 'ids' joined to 'net'.
Board withZonesNet(const Board &board, const QSet<ObjectId> &ids, const QString &net);
// The areas 'ids' on 'sides'; a copper area never on both.
Board withZonesSides(const Board &board, const QSet<ObjectId> &ids, CopperSides sides);
// The board without the copper areas 'ids'.
Board withoutZones(const Board &board, const QSet<ObjectId> &ids);
// The areas 'ids' locked or unlocked.
Board withZonesLocked(const Board &board, const QSet<ObjectId> &ids, bool locked);
// True when there is an area among 'ids' and every one of them is locked.
bool areZonesLocked(const Board &board, const QSet<ObjectId> &ids);

// Copying: a piece of the board holds the holes and the texts of the
// board's own copied, which is all of it that is copied (the placements
// come from the schematic, the copper goes with them).

// The holes and the texts of 'board' among 'ids', moved so that 'center'
// comes to the origin; the holes unlocked and their pads on no net.
Board boardPiece(const Board &board, const QSet<ObjectId> &ids, const Point &center);
// The rectangle holding what 'piece' has, in millimetres; null when it is
// empty.
QRectF boardPieceBounds(const Board &piece);
// 'piece' moved by 'at', every hole and text with a new id.
Board placedPiece(const Board &piece, const Point &at);
// 'board' with what 'piece' holds added.
Board withPiece(const Board &board, const Board &piece);
// The ids of what 'piece' holds.
QSet<ObjectId> pieceIds(const Board &piece);

} // namespace ppcb
