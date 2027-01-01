#include "boardedit.h"

#include "bom.h"
#include "grid.h"
#include "outline.h"
#include "ratsnest.h"

#include <QLineF>

#include <algorithm>
#include <cmath>
#include <optional>

namespace ppcb {

namespace {

constexpr int QUARTER_TURN = 90;
constexpr int HALF_TURN = 180;
constexpr int FULL_TURN = 360;

// A quarter turn clockwise on the board, where Y grows downwards: what was
// to the right goes below.
Point turned(const Point &offset)
{
    return Point{-offset.y, offset.x};
}

// True when 'items' hold one of 'ids' and every one of them has 'property'.
template <typename Item, typename Property>
bool allHave(const QList<Item> &items, const QSet<ObjectId> &ids, Property property)
{
    bool any = false;
    for (const Item &item : items) {
        if (!ids.contains(item.id))
            continue;
        if (!property(item))
            return false;
        any = true;
    }
    return any;
}

} // namespace

ObjectId placementAt(const Board &board, const Library &library, const QPointF &at)
{
    for (auto it = board.placements.crbegin(); it != board.placements.crend(); ++it) {
        if (placementRect(*it, library).contains(at))
            return it->id;
    }
    return ObjectId();
}

QSet<ObjectId> placementsInside(const Board &board, const Library &library, const QRectF &rect)
{
    QSet<ObjectId> inside;
    for (const Placement &placement : board.placements) {
        if (rect.contains(placementRect(placement, library)))
            inside.insert(placement.id);
    }
    return inside;
}

Point placementGridPoint(const Placement &placement, const Library &library)
{
    const Footprint *footprint = library.findFootprint(placement.footprint);
    if (footprint == nullptr || footprint->pads.isEmpty())
        return placement.at;
    const auto first = std::find_if(footprint->pads.cbegin(), footprint->pads.cend(),
                                    [](const Pad &pad) { return pad.number == QLatin1String("1"); });
    const Pad &pad = first != footprint->pads.cend() ? *first : footprint->pads.first();
    return placedPadPoint(placement, pad.at);
}

QStringList partsOnWrongSide(const Board &board, const Library &library, const QSet<ObjectId> &ids)
{
    if (board.copper == CopperSides::Both)
        return {};
    const BoardSide copperSide =
        board.copper == CopperSides::Top ? BoardSide::Top : BoardSide::Bottom;
    QStringList wrong;
    for (const Placement &placement : board.placements) {
        const Footprint *footprint = library.findFootprint(placement.footprint);
        if (!ids.contains(placement.id) || footprint == nullptr || footprint->pads.isEmpty())
            continue;
        const bool leads = std::any_of(footprint->pads.cbegin(), footprint->pads.cend(),
                                       [](const Pad &pad) { return pad.hole > 0; });
        if (leads == (placement.side == copperSide))
            wrong.append(placement.designator);
    }
    return wrong;
}

QRectF placementsBounds(const Board &board, const Library &library, const QSet<ObjectId> &ids)
{
    QRectF bounds;
    for (const Placement &placement : board.placements) {
        if (ids.contains(placement.id))
            bounds = bounds.isNull() ? placementRect(placement, library)
                                     : bounds.united(placementRect(placement, library));
    }
    return bounds;
}

bool operator==(const PlacementText &a, const PlacementText &b)
{
    return a.owner == b.owner && a.text == b.text && a.both == b.both;
}

PlacementText placementTextAt(const Board &board, const QPointF &at)
{
    for (auto it = board.links.crbegin(); it != board.links.crend(); ++it) {
        if (!it->designator.isEmpty() && linkTextRect(*it).contains(at))
            return PlacementText{it->id, ComponentText::Designator};
    }
    for (auto it = board.placements.crbegin(); it != board.placements.crend(); ++it) {
        for (const ComponentText text : {ComponentText::Value, ComponentText::Designator}) {
            // A text not shown has a rectangle of no size, which still holds
            // its own point.
            if (!placementTextShown(*it, text).isEmpty()
                && placementTextRect(*it, text).contains(at))
                return PlacementText{it->id, text};
        }
    }
    return PlacementText();
}

Point placementTextPoint(const Board &board, const PlacementText &text)
{
    if (const WireLink *link = findById(board.links, text.owner))
        return linkTextPoint(*link);
    const Placement *placement = findById(board.placements, text.owner);
    return placement == nullptr ? Point() : placementTextPoint(*placement, text.text);
}

Board withPlacementsMoved(const Board &board, const QSet<ObjectId> &ids, const Point &delta)
{
    Board result = board;
    for (Placement &placement : result.placements) {
        if (ids.contains(placement.id) && !placement.locked)
            placement.at = placement.at + delta;
    }
    return result;
}

Board withPlacementsRotated(const Board &board, const QSet<ObjectId> &ids, const Point &center)
{
    Board result = board;
    for (Placement &placement : result.placements) {
        if (!ids.contains(placement.id) || placement.locked)
            continue;
        placement.at = center + turned(placement.at - center);
        placement.rotation = (placement.rotation + QUARTER_TURN) % FULL_TURN;
        placement.refAt = turned(placement.refAt);
        placement.valueAt = turned(placement.valueAt);
    }
    return result;
}

Board withPlacementsFlipped(const Board &board, const Library &library, const QSet<ObjectId> &ids,
                            const Point &center)
{
    // How far the pads of 'placement' lie from where they lay in 'was',
    // each about its own placement's point.
    const auto padsMoved = [&library](const Placement &was, const Placement &placement) {
        const Footprint *footprint = library.findFootprint(placement.footprint);
        double moved = 0;
        if (footprint == nullptr)
            return moved;
        for (const Pad &pad : footprint->pads) {
            const Point before = placedPadPoint(was, pad.at) - was.at;
            const Point after = placedPadPoint(placement, pad.at) - placement.at;
            const double dx = double(after.x - before.x);
            const double dy = double(after.y - before.y);
            moved += dx * dx + dy * dy;
        }
        return moved;
    };
    Board result = board;
    for (Placement &placement : result.placements) {
        if (!ids.contains(placement.id) || placement.locked)
            continue;
        const Placement was = placement;
        placement.at.x = 2 * center.x - placement.at.x;
        placement.side =
            placement.side == BoardSide::Top ? BoardSide::Bottom : BoardSide::Top;
        // Left to right: a turn seen in a mirror goes the other way. Top to
        // bottom is that turned half round about the part's point.
        Placement upsideDown = placement;
        placement.rotation = (FULL_TURN - was.rotation) % FULL_TURN;
        placement.refAt.x = -was.refAt.x;
        placement.valueAt.x = -was.valueAt.x;
        upsideDown.rotation = (FULL_TURN + HALF_TURN - was.rotation) % FULL_TURN;
        upsideDown.refAt.y = -was.refAt.y;
        upsideDown.valueAt.y = -was.valueAt.y;
        if (padsMoved(was, upsideDown) < padsMoved(was, placement))
            placement = upsideDown;
    }
    return result;
}

namespace {

// The row the numbered pads of a footprint stand in, along X or along Y,
// and a pad of it.
struct PadRow
{
    bool alongX = true;
    Point at;
};

// The row of 'footprint'; none when its numbered pads are fewer than two or
// stand otherwise, or one has no hole.
std::optional<PadRow> padRow(const Footprint &footprint)
{
    QList<Point> at;
    for (const Pad &pad : footprint.pads) {
        if (pad.number.isEmpty())
            continue;
        if (pad.hole <= 0)
            return std::nullopt;
        at.append(pad.at);
    }
    const auto all = [&at](Coord Point::*same) {
        return std::all_of(at.cbegin(), at.cend(),
                           [&](const Point &p) { return p.*same == at.first().*same; });
    };
    if (at.isEmpty() || all(&Point::x) == all(&Point::y))
        return std::nullopt;
    return PadRow{all(&Point::y), at.first()};
}

} // namespace

bool canBodyBeMirrored(const Footprint &footprint)
{
    const std::optional<PadRow> row = padRow(footprint);
    if (!row)
        return false;
    // The marks, such as the "+" beside a pad, are not the body.
    Footprint drawn = footprint;
    drawn.graphics.removeIf([](const Graphic &g) { return g.kind == GraphicKind::Text; });
    const QRectF body = footprintBodyBounds(drawn);
    if (body.isNull())
        return false;
    const QPointF at = toMm(row->at);
    return row->alongX ? body.top() > at.y() || body.bottom() < at.y()
                       : body.left() > at.x() || body.right() < at.x();
}

bool canBodiesBeMirrored(const Board &board, const Library &library, const QSet<ObjectId> &ids)
{
    return std::any_of(
        board.placements.cbegin(), board.placements.cend(), [&](const Placement &placement) {
            const Footprint *footprint = library.findFootprint(placement.footprint);
            return ids.contains(placement.id) && footprint != nullptr
                   && canBodyBeMirrored(*footprint);
        });
}

Board withBodiesMirrored(const Board &board, const Library &library, const QSet<ObjectId> &ids)
{
    Board result = board;
    for (Placement &placement : result.placements) {
        const Footprint *footprint = library.findFootprint(placement.footprint);
        if (!ids.contains(placement.id) || placement.locked || footprint == nullptr
            || !canBodyBeMirrored(*footprint))
            continue;
        const PadRow row = *padRow(*footprint);
        const Placement was = placement;
        placement.bodyMirrored = !was.bodyMirrored;
        // Flipped left to right, a row along X needs half a turn too.
        if (row.alongX)
            placement.rotation = (was.rotation + HALF_TURN) % FULL_TURN;
        const Point pad = placedPadPoint(was, row.at);
        placement.at = was.at + (pad - placedPadPoint(placement, row.at));
        // The texts over the line of the row on the board.
        const bool level = row.alongX == (was.rotation % HALF_TURN == 0);
        const auto across = [&](const Point &text) {
            Point at = was.at + text;
            if (level)
                at.y = 2 * pad.y - at.y;
            else
                at.x = 2 * pad.x - at.x;
            return at - placement.at;
        };
        placement.refAt = across(was.refAt);
        placement.valueAt = across(was.valueAt);
    }
    return result;
}

Board withPlacementTextMoved(const Board &board, const PlacementText &text, const Point &delta)
{
    Board result = board;
    for (Placement &placement : result.placements) {
        if (placement.id != text.owner)
            continue;
        if (text.both || text.text == ComponentText::Designator)
            placement.refAt = placement.refAt + delta;
        if (text.both || text.text == ComponentText::Value)
            placement.valueAt = placement.valueAt + delta;
    }
    for (WireLink &link : result.links) {
        if (link.id == text.owner)
            link.textAt = link.textAt + delta;
    }
    return result;
}

Board withPlacementsPacked(const Board &board, const Library &library, const QSet<ObjectId> &ids,
                           Coord gridStep)
{
    // Where the rest of the board lies, without those to pack.
    Board rest = board;
    rest.placements.removeIf([&ids](const Placement &p) { return ids.contains(p.id); });
    QList<int> packed;
    for (int i = 0; i < board.placements.size(); ++i) {
        if (ids.contains(board.placements.at(i).id))
            packed.append(i);
    }
    std::stable_sort(packed.begin(), packed.end(), [&board](int a, int b) {
        return designatorLess(board.placements.at(a).designator,
                              board.placements.at(b).designator);
    });

    QPolygonF outlineCorners;
    for (const OutlineCorner &corner : board.outline)
        outlineCorners.append(toMm(corner.at));
    const QRectF outline = outlineCorners.boundingRect();
    const bool empty = rest.outline.isEmpty() && rest.placements.isEmpty();
    const QRectF taken = empty ? QRectF() : boardBounds(rest, library);
    const Coord gap = NEW_PLACEMENT_GAP;
    const Coord top = board.outline.isEmpty() ? (empty ? 0 : mmToNm(taken.top()))
                                              : mmToNm(outline.top());
    // What each one covers about its own point.
    Board result = board;
    const auto ownRect = [&library](const Placement &placement) {
        return placementRect(placement, library).translated(-toMm(placement.at));
    };
    // A block about as tall as it is wide: the columns as tall as the side
    // of a square holding them all, and the tallest of them at least.
    double area = 0;
    Coord tallest = 0;
    for (const int i : std::as_const(packed)) {
        const QRectF bounds = ownRect(board.placements.at(i));
        area += (bounds.width() + nmToMm(gap)) * (bounds.height() + nmToMm(gap));
        tallest = std::max(tallest, mmToNm(bounds.height()));
    }
    const Coord columnHeight = std::max(tallest, mmToNm(std::sqrt(area)));
    Coord x = empty ? 0 : mmToNm(taken.right()) + gap;
    Coord y = top;
    Coord columnWidth = 0;
    for (const int i : std::as_const(packed)) {
        Placement &placement = result.placements[i];
        const QRectF bounds = ownRect(placement);
        const Coord width = mmToNm(bounds.width());
        const Coord height = mmToNm(bounds.height());
        if (y > top && y + height > top + columnHeight) {
            x += columnWidth + gap;
            y = top;
            columnWidth = 0;
        }
        placement.at = Point{snapToGrid(x - mmToNm(bounds.left()), gridStep),
                             snapToGrid(y - mmToNm(bounds.top()), gridStep)};
        y += height + gap;
        columnWidth = std::max(columnWidth, width);
    }
    return result;
}

Board withPlacementsLocked(const Board &board, const QSet<ObjectId> &ids, bool locked)
{
    Board result = board;
    for (Placement &placement : result.placements) {
        if (ids.contains(placement.id))
            placement.locked = locked;
    }
    return result;
}

bool arePlacementsLocked(const Board &board, const QSet<ObjectId> &ids)
{
    return allHave(board.placements, ids, [](const Placement &item) { return item.locked; });
}

ObjectId holeAt(const Board &board, const QPointF &at, double reach)
{
    for (auto it = board.holes.crbegin(); it != board.holes.crend(); ++it) {
        const double radius = std::max(nmToMm(holeOuterDiameter(*it)) / 2, reach);
        if (QLineF(toMm(it->at), at).length() <= radius)
            return it->id;
    }
    return ObjectId();
}

QSet<ObjectId> holesInside(const Board &board, const QRectF &rect)
{
    QSet<ObjectId> inside;
    for (const MountingHole &hole : board.holes) {
        const double radius = nmToMm(holeOuterDiameter(hole)) / 2;
        const QPointF middle = toMm(hole.at);
        if (rect.contains(QRectF(middle - QPointF(radius, radius),
                                 middle + QPointF(radius, radius))))
            inside.insert(hole.id);
    }
    return inside;
}

MountingHole newHole(const Point &at, Coord drill)
{
    MountingHole hole;
    hole.id = newObjectId();
    hole.at = at;
    hole.drill = drill;
    return hole;
}

Board withHolesMoved(const Board &board, const QSet<ObjectId> &ids, const Point &delta)
{
    Board result = board;
    for (MountingHole &hole : result.holes) {
        if (ids.contains(hole.id) && !hole.locked)
            hole.at = hole.at + delta;
    }
    return result;
}

Board withHolesDrill(const Board &board, const QSet<ObjectId> &ids, Coord drill)
{
    Board result = board;
    for (MountingHole &hole : result.holes) {
        if (ids.contains(hole.id) && !hole.locked)
            hole.drill = drill;
    }
    return result;
}

Board withHolesPlated(const Board &board, const QSet<ObjectId> &ids, bool plated)
{
    Board result = board;
    for (MountingHole &hole : result.holes) {
        if (!ids.contains(hole.id) || hole.locked)
            continue;
        hole.plated = plated;
        if (plated && hole.ring == 0)
            hole.ring = DEFAULT_HOLE_RING;
        if (plated) {
            hole.padSides = CopperSides::Both;
        } else {
            hole.ring = 0;
            hole.net.clear();
        }
    }
    return result;
}

bool takesRing(const MountingHole &hole, Coord ring)
{
    return ring > 0 || !hole.plated;
}

Board withHolesRing(const Board &board, const QSet<ObjectId> &ids, Coord ring)
{
    Board result = board;
    for (MountingHole &hole : result.holes) {
        if (!ids.contains(hole.id) || hole.locked || !takesRing(hole, ring))
            continue;
        hole.ring = ring;
        if (hole.ring == 0)
            hole.net.clear();
    }
    return result;
}

Board withoutHoles(const Board &board, const QSet<ObjectId> &ids)
{
    Board result = board;
    result.holes.removeIf(
        [&ids](const MountingHole &hole) { return ids.contains(hole.id) && !hole.locked; });
    return result;
}

bool areHolesPlated(const Board &board, const QSet<ObjectId> &ids)
{
    return allHave(board.holes, ids, [](const MountingHole &item) { return item.plated; });
}

Board withHolesPadSides(const Board &board, const QSet<ObjectId> &ids, CopperSides sides)
{
    Board result = board;
    for (MountingHole &hole : result.holes) {
        if (ids.contains(hole.id) && !hole.locked && !hole.plated)
            hole.padSides = sides;
    }
    return result;
}

Board withHolesNet(const Board &board, const QSet<ObjectId> &ids, const QString &net)
{
    Board result = board;
    for (MountingHole &hole : result.holes) {
        if (ids.contains(hole.id) && !hole.locked && hole.ring > 0)
            hole.net = net;
    }
    return result;
}

Board withHolesLocked(const Board &board, const QSet<ObjectId> &ids, bool locked)
{
    Board result = board;
    for (MountingHole &hole : result.holes) {
        if (ids.contains(hole.id))
            hole.locked = locked;
    }
    return result;
}

bool areHolesLocked(const Board &board, const QSet<ObjectId> &ids)
{
    return allHave(board.holes, ids, [](const MountingHole &item) { return item.locked; });
}

namespace {

bool isBoardText(const BoardGraphic &item)
{
    return item.graphic.kind == GraphicKind::Text;
}

// 'board' with 'change' made to each of its texts 'ids'.
template <typename Change>
Board withBoardTextsChanged(const Board &board, const QSet<ObjectId> &ids, Change change)
{
    Board result = board;
    for (BoardGraphic &item : result.graphics) {
        if (isBoardText(item) && ids.contains(item.id))
            change(item);
    }
    return result;
}

} // namespace

QString offeredBoardText(const TitleBlock &block)
{
    QString date = block.date.trimmed();
    date.remove(QLatin1Char('-'));
    const QString revision = block.revision.trimmed();
    QStringList parts;
    if (!block.title.trimmed().isEmpty())
        parts.append(block.title.trimmed());
    if (!revision.isEmpty())
        parts.append(QLatin1String(REVISION_MARK) + QLatin1Char('.') + revision);
    if (!date.isEmpty())
        parts.append(date);
    return parts.join(QLatin1Char('-'));
}

BoardGraphic newBoardText(const Point &at, const QString &text, Coord height, BoardSide side)
{
    BoardGraphic item;
    item.id = newObjectId();
    item.side = side;
    item.graphic.kind = GraphicKind::Text;
    item.graphic.a = at;
    item.graphic.text = text;
    item.graphic.height = height;
    item.graphic.align = TextAlign::Center;
    return item;
}

ObjectId boardTextAt(const Board &board, const QPointF &at, double reach,
                     const BoardLayerSet &shown)
{
    for (auto item = board.graphics.crbegin(); item != board.graphics.crend(); ++item) {
        if (!isBoardText(*item) || !shown.contains(silkscreenLayer(item->side)))
            continue;
        // In the text's own frame, where its rectangle is not turned.
        bool invertible = false;
        const QTransform back = boardGraphicTransform(*item).inverted(&invertible);
        if (invertible
            && graphicRect(boardGraphicDrawn(*item)).adjusted(-reach, -reach, reach, reach).contains(back.map(at)))
            return item->id;
    }
    return ObjectId();
}

QSet<ObjectId> boardTextsInside(const Board &board, const QRectF &rect,
                                const BoardLayerSet &shown)
{
    QSet<ObjectId> inside;
    for (const BoardGraphic &item : board.graphics) {
        if (isBoardText(item) && shown.contains(silkscreenLayer(item.side)) && rect.contains(boardGraphicRect(item)))
            inside.insert(item.id);
    }
    return inside;
}

QSet<ObjectId> boardTextsOf(const Board &board, const QSet<ObjectId> &ids)
{
    QSet<ObjectId> texts;
    for (const BoardGraphic &item : board.graphics) {
        if (isBoardText(item) && ids.contains(item.id))
            texts.insert(item.id);
    }
    return texts;
}

Board withBoardTextsMoved(const Board &board, const QSet<ObjectId> &ids, const Point &delta)
{
    return withBoardTextsChanged(board, ids,
                                 [&delta](BoardGraphic &item) { item.graphic.a = item.graphic.a + delta; });
}

Board withBoardTextsRotated(const Board &board, const QSet<ObjectId> &ids, const Point &center)
{
    return withBoardTextsChanged(board, ids, [&center](BoardGraphic &item) {
        item.graphic.a = center + turned(item.graphic.a - center);
        item.rotation = (item.rotation + QUARTER_TURN) % FULL_TURN;
    });
}

Board withBoardTextsFlipped(const Board &board, const QSet<ObjectId> &ids, const Point &center)
{
    return withBoardTextsChanged(board, ids, [&center](BoardGraphic &item) {
        item.graphic.a.x = 2 * center.x - item.graphic.a.x;
        item.side = otherSide(item.side);
        // Mirrored whole, the turn goes the other way.
        item.rotation = (FULL_TURN - item.rotation) % FULL_TURN;
    });
}

Board withBoardTextsSide(const Board &board, const QSet<ObjectId> &ids, BoardSide side)
{
    QSet<ObjectId> others;
    for (const BoardGraphic &item : board.graphics) {
        if (isBoardText(item) && ids.contains(item.id) && item.side != side)
            others.insert(item.id);
    }
    Board result = board;
    for (const ObjectId &id : others)
        result = withBoardTextsFlipped(result, {id}, findById(board.graphics, id)->graphic.a);
    return result;
}

Board withBoardTextsHeight(const Board &board, const QSet<ObjectId> &ids, Coord height)
{
    return withBoardTextsChanged(board, ids,
                                 [height](BoardGraphic &item) { item.graphic.height = height; });
}

Board withBoardText(const Board &board, const ObjectId &id, const QString &text)
{
    return withBoardTextsChanged(board, {id}, [&text](BoardGraphic &item) { item.graphic.text = text; });
}

Board withoutBoardTexts(const Board &board, const QSet<ObjectId> &ids)
{
    Board result = board;
    result.graphics.removeIf(
        [&ids](const BoardGraphic &item) { return isBoardText(item) && ids.contains(item.id); });
    return result;
}

Board boardPiece(const Board &board, const QSet<ObjectId> &ids, const Point &center)
{
    // A locked hole is copied as well; its copy is neither locked nor on the
    // net of its pad.
    Board piece;
    for (MountingHole hole : board.holes) {
        if (!ids.contains(hole.id))
            continue;
        hole.at = hole.at - center;
        hole.locked = false;
        hole.net.clear();
        piece.holes.append(hole);
    }
    for (BoardGraphic item : board.graphics) {
        if (!isBoardText(item) || !ids.contains(item.id))
            continue;
        item.graphic.a = item.graphic.a - center;
        piece.graphics.append(item);
    }
    return piece;
}

QRectF boardPieceBounds(const Board &piece)
{
    QRectF bounds;
    const auto add = [&bounds](const QRectF &rect) {
        bounds = bounds.isNull() ? rect : bounds.united(rect);
    };
    for (const MountingHole &hole : piece.holes) {
        const double radius = nmToMm(holeOuterDiameter(hole)) / 2;
        add(QRectF(toMm(hole.at) - QPointF(radius, radius), QSizeF(2 * radius, 2 * radius)));
    }
    for (const BoardGraphic &item : piece.graphics)
        add(boardGraphicRect(item));
    return bounds;
}

Board placedPiece(const Board &piece, const Point &at)
{
    Board placed = piece;
    for (MountingHole &hole : placed.holes) {
        hole.id = newObjectId();
        hole.at = hole.at + at;
    }
    for (BoardGraphic &item : placed.graphics) {
        item.id = newObjectId();
        item.graphic.a = item.graphic.a + at;
    }
    return placed;
}

Board withPiece(const Board &board, const Board &piece)
{
    Board result = board;
    result.holes.append(piece.holes);
    result.graphics.append(piece.graphics);
    return result;
}

QSet<ObjectId> pieceIds(const Board &piece)
{
    QSet<ObjectId> ids;
    for (const MountingHole &hole : piece.holes)
        ids.insert(hole.id);
    for (const BoardGraphic &item : piece.graphics)
        ids.insert(item.id);
    return ids;
}

Zone newZone(const QList<Point> &points, BoardSide side, const QString &net, Coord clearance)
{
    Zone zone;
    zone.id = newObjectId();
    zone.sides = onlySide(side);
    zone.net = net;
    zone.clearance = clearance;
    zone.points = points;
    return zone;
}

Zone newKeepOut(const QList<Point> &points)
{
    Zone zone;
    zone.id = newObjectId();
    zone.kind = ZoneKind::KeepOut;
    zone.sides = CopperSides::Both;
    zone.points = points;
    return zone;
}

Zone newSlot(const QList<Point> &points)
{
    Zone zone = newKeepOut(points);
    zone.kind = ZoneKind::Slot;
    return zone;
}

namespace {

// The copper areas of 'board' on 'sides' in the order they are taken: those
// among 'first', then the others, each the one drawn last first.
QList<const Zone *> zonesInTakingOrder(const Board &board, const QSet<ObjectId> &first,
                                       CopperSides sides)
{
    QList<const Zone *> taken;
    QList<const Zone *> others;
    for (auto it = board.zones.crbegin(); it != board.zones.crend(); ++it) {
        if (sidesMeet(sides, it->sides))
            (first.contains(it->id) ? taken : others).append(&*it);
    }
    return taken + others;
}

} // namespace

ZoneEdge zoneCornerAt(const Board &board, const QPointF &at, double reach,
                      const QSet<ObjectId> &first, CopperSides sides)
{
    for (const Zone *zone : zonesInTakingOrder(board, first, sides)) {
        const int corner = outlineCornerAt(sharpOutline(zone->points), at, reach);
        if (corner >= 0)
            return ZoneEdge{zone->id, corner, -1};
    }
    return ZoneEdge();
}

ZoneEdge zoneSideAt(const Board &board, const QPointF &at, double reach,
                    const QSet<ObjectId> &first, CopperSides sides)
{
    for (const Zone *zone : zonesInTakingOrder(board, first, sides)) {
        const int side = outlineSideAt(sharpOutline(zone->points), at, reach);
        if (side >= 0)
            return ZoneEdge{zone->id, -1, side};
    }
    return ZoneEdge();
}

ObjectId zoneAt(const Board &board, const QPointF &at, CopperSides sides)
{
    for (auto it = board.zones.crbegin(); it != board.zones.crend(); ++it) {
        if (sidesMeet(sides, it->sides)
            && toPolygon(it->points).containsPoint(at, Qt::OddEvenFill))
            return it->id;
    }
    return ObjectId();
}

QSet<ObjectId> zonesOf(const Board &board, const QSet<ObjectId> &ids)
{
    QSet<ObjectId> zones;
    for (const Zone &zone : board.zones) {
        if (ids.contains(zone.id))
            zones.insert(zone.id);
    }
    return zones;
}

QSet<ObjectId> zonesInside(const Board &board, const QRectF &rect)
{
    QSet<ObjectId> inside;
    for (const Zone &zone : board.zones) {
        if (rect.contains(toPolygon(zone.points).boundingRect()))
            inside.insert(zone.id);
    }
    return inside;
}

Board withZonesMoved(const Board &board, const QSet<ObjectId> &ids, const Point &delta)
{
    Board result = board;
    for (Zone &zone : result.zones) {
        if (!ids.contains(zone.id) || zone.locked)
            continue;
        for (Point &point : zone.points)
            point = point + delta;
    }
    return result;
}

Board withZoneCorners(const Board &board, const ObjectId &id,
                      const QList<OutlineCorner> &corners)
{
    Board result = board;
    for (Zone &zone : result.zones) {
        if (zone.id == id && !zone.locked)
            zone.points = outlinePoints(corners);
    }
    return result;
}

Board withZonesNet(const Board &board, const QSet<ObjectId> &ids, const QString &net)
{
    Board result = board;
    for (Zone &zone : result.zones) {
        if (ids.contains(zone.id))
            zone.net = net;
    }
    return result;
}

Board withZonesSides(const Board &board, const QSet<ObjectId> &ids, CopperSides sides)
{
    Board result = board;
    for (Zone &zone : result.zones) {
        const bool fits = zone.kind == ZoneKind::KeepOut
                          || (zone.kind == ZoneKind::Copper && sides != CopperSides::Both);
        if (ids.contains(zone.id) && fits)
            zone.sides = sides;
    }
    return result;
}

Board withoutZones(const Board &board, const QSet<ObjectId> &ids)
{
    Board result = board;
    result.zones.removeIf(
        [&ids](const Zone &zone) { return ids.contains(zone.id) && !zone.locked; });
    return result;
}

Board withZonesLocked(const Board &board, const QSet<ObjectId> &ids, bool locked)
{
    Board result = board;
    for (Zone &zone : result.zones) {
        if (ids.contains(zone.id))
            zone.locked = locked;
    }
    return result;
}

bool areZonesLocked(const Board &board, const QSet<ObjectId> &ids)
{
    return allHave(board.zones, ids, [](const Zone &item) { return item.locked; });
}

} // namespace ppcb
