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
// The text moved by 'delta' away from where it stands; its placement or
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
// by withHolesPad()).
Board withHolesPlated(const Board &board, const QSet<ObjectId> &ids, bool plated);
// The copper ring of 'hole' that makes a pad of 'diameter' around it; 0 for
// a diameter of 0 or one not larger than the hole.
Coord padRing(const MountingHole &hole, Coord diameter);
// A pad of 'diameter' fits 'hole': larger than the hole, or 0 (no pad)
// for a hole without plating, as a plated one needs its ring.
bool takesPad(const MountingHole &hole, Coord diameter);
// The holes 'ids' with copper pads of 'diameter' (the ring's width going by
// each hole's own); 0 takes the pad and its net off. A hole the pad does
// not fit (takesPad()) keeps its own.
Board withHolesPad(const Board &board, const QSet<ObjectId> &ids, Coord diameter);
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
constexpr Coord DEFAULT_BOARD_TEXT_HEIGHT = 2540000;
// The letter heights offered in the menu of a text, on the grid.
constexpr Coord BOARD_TEXT_HEIGHTS[] = {1270000, 1905000, 2540000, 3810000, 5080000};
// What a new text offers to be typed over: the title, the revision and the
// date of 'block' (Document::titleBlockShown()), those it has, a space
// between them.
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
