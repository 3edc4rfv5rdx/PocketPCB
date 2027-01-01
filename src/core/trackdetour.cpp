#include "trackdetour.h"

#include "boardcopper.h"
#include "coppershape.h"
#include "gridroute.h"
#include "paint.h"
#include "routecosts.h"
#include "trackedit.h"

#include <QHash>
#include <QLineF>
#include <QPainterPath>
#include <QPair>
#include <QRectF>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <vector>

namespace ppcb {

namespace {

// How far round the track and the piece moved a way is looked for, in
// millimetres, and how many nodes a search looks on from: it is made again
// as the mouse moves.
const double REGION_MARGIN_MM = 15.0;
const int MAX_EXPANDED = 60000;
// More than the clearance by this, in millimetres, so that the rounding of
// another measurement of the same gap does not find it too small.
const double CLEAR_MARGIN_MM = 1e-6;

// The way 'way' as whole steps at the board's angles: the direction, each
// coordinate -1, 0 or 1, and the length along the longer coordinate.
// Nothing for a way at another angle or of no length.
struct BoardWay
{
    Point direction;
    Coord length = 0;
};
std::optional<BoardWay> boardWay(const Point &way)
{
    const Coord x = std::llabs(way.x);
    const Coord y = std::llabs(way.y);
    if ((x == 0 && y == 0) || (x != 0 && y != 0 && x != y))
        return std::nullopt;
    const auto sign = [](Coord value) { return Coord(value > 0 ? 1 : value < 0 ? -1 : 0); };
    return BoardWay{Point{sign(way.x), sign(way.y)}, std::max(x, y)};
}

Point along(const Point &from, const Point &direction, Coord length)
{
    return Point{from.x + direction.x * length, from.y + direction.y * length};
}

// The copper, the holes and the edges a track of one net, width and side
// keeps off, measured where they are asked about.
class Surroundings
{
public:
    // For a track like 'track' of the board of 'design'. The copper of its
    // own net but for the tracks 'run' and what lies at one of 'ends' is
    // kept off too, not touched: a way over it would join it a second time.
    Surroundings(const Design &design, const Track &track, const QSet<ObjectId> &run,
                 const QList<Point> &ends)
        : m_board(design.board)
        , m_track(track)
        , m_half(nmToMm(track.width) / 2)
        , m_outline(boardEdgePath(design.board))
    {
        const Rules &rules = design.project.rules;
        const TrackClasses classes(design);
        const auto keep = [&classes, &track](const QString &net) {
            return net == track.net ? 0.0 : nmToMm(classes.clearanceBetween(track.net, net));
        };
        const auto atEnd = [&ends](const Point &at) { return ends.contains(at); };
        // Copper of its own net one of the ends is on, its middle or not.
        const auto joins = [&ends, &track](const CopperShape &shape, const QString &net) {
            return net == track.net
                   && std::any_of(ends.cbegin(), ends.cend(), [&shape](const Point &end) {
                          return coreDistance(shape, toMm(end)) <= shape.radius;
                      });
        };
        for (const Track &other : design.board.tracks) {
            if (other.side != track.side || run.contains(other.id))
                continue;
            const CopperShape shape =
                CopperShape::line(toMm(other.from), toMm(other.to), nmToMm(other.width) / 2);
            if (!joins(shape, other.net))
                add(shape, keep(other.net));
        }
        for (const Via &via : design.board.vias) {
            const CopperShape shape = CopperShape::round(via.at, via.size);
            if (!joins(shape, via.net))
                add(shape, keep(via.net));
        }
        for (const WireLink &link : design.board.links) {
            for (const Point &end : {link.from, link.to}) {
                const CopperShape shape = CopperShape::round(end, link.size);
                if (!joins(shape, link.net))
                    add(shape, keep(link.net));
            }
        }
        // The pads the track ends on are its own, whatever their nets.
        for (const PadPoint &pad : padPoints(design.board, design.library)) {
            if (pad.on(track.side) && !atEnd(pad.at) && !joins(pad.copper, pad.net))
                add(pad.copper, keep(pad.net));
        }
        for (const MountingHole &hole : design.board.holes) {
            if (!(hole.ring > 0 && holePadOn(design.board, hole, track.side)))
                add(CopperShape::round(hole.at, drilledDiameter(hole.drill, rules)),
                    nmToMm(rules.clearance));
        }
        for (const QPolygonF &edge : boardEdgeLines(design.board)) {
            for (int i = 0; i + 1 < edge.size(); ++i)
                add(CopperShape::line(edge.at(i), edge.at(i + 1), 0),
                    nmToMm(rules.edgeClearance));
        }
    }

    // The least room over what is asked of a track from 'a' to 'b', below 0
    // when it comes too near something; as much as 'most' when it is more.
    double room(const QPointF &a, const QPointF &b, double most) const
    {
        const CopperShape way = CopperShape::line(a, b, m_half);
        const double reach = m_half + most;
        const QRectF around(QPointF(std::min(a.x(), b.x()) - reach, std::min(a.y(), b.y()) - reach),
                            QPointF(std::max(a.x(), b.x()) + reach, std::max(a.y(), b.y()) + reach));
        double least = most;
        for (const Obstacle &obstacle : m_obstacles) {
            if (obstacle.right < around.left() || obstacle.left > around.right()
                || obstacle.bottom < around.top() || obstacle.top > around.bottom())
                continue;
            least = std::min(least, copperApart(way, obstacle.shape) - obstacle.keep);
        }
        return least - CLEAR_MARGIN_MM;
    }
    // A track may go from 'a' to 'b', as far as the keep-out areas go.
    bool outOfAreas(const Point &a, const Point &b) const
    {
        Track piece = m_track;
        piece.from = a;
        piece.to = b;
        return !trackInKeepOut(m_board, piece);
    }
    bool onBoard(const Point &at) const
    {
        return m_board.outline.isEmpty() || m_outline.contains(toMm(at));
    }

private:
    struct Obstacle
    {
        CopperShape shape;
        // The room it asks, and the bounds of it with that room.
        double keep = 0;
        double left = 0;
        double top = 0;
        double right = 0;
        double bottom = 0;
    };

    void add(const CopperShape &shape, double keep)
    {
        const QRectF core = shape.core.boundingRect();
        const double round = shape.radius + keep;
        m_obstacles.push_back(Obstacle{shape, keep, core.left() - round, core.top() - round,
                                       core.right() + round, core.bottom() + round});
    }

    const Board &m_board;
    Track m_track;
    double m_half;
    QPainterPath m_outline;
    std::vector<Obstacle> m_obstacles;
};

// The grid the ways are looked for on, with a node at 'origin', over
// 'region' (millimetres).
class DetourGrid
{
public:
    DetourGrid(const Surroundings &surroundings, const Point &origin, Coord step,
               const QRectF &region)
        : m_surroundings(surroundings)
        , m_step(step)
    {
        const auto cells = [step](double from, Coord to) {
            return Coord(std::max(0.0, std::ceil((nmToMm(to) - from) / nmToMm(step))));
        };
        m_origin = Point{origin.x - cells(region.left(), origin.x) * step,
                         origin.y - cells(region.top(), origin.y) * step};
        const auto count = [step](Coord from, double to) {
            return int(std::max(0.0, std::ceil((to - nmToMm(from)) / nmToMm(step)))) + 1;
        };
        m_columns = count(m_origin.x, region.right());
        m_rows = count(m_origin.y, region.bottom());
        m_rooms.assign(std::size_t(m_columns) * m_rows, UNKNOWN);
    }

    int columns() const { return m_columns; }
    int rows() const { return m_rows; }
    Coord step() const { return m_step; }

    bool contains(const GridNode &node) const
    {
        return node.column >= 0 && node.column < m_columns && node.row >= 0 && node.row < m_rows;
    }
    qint64 key(const GridNode &node) const
    {
        return qint64(node.row) * m_columns + node.column;
    }
    Point point(const GridNode &node) const
    {
        return Point{m_origin.x + node.column * m_step, m_origin.y + node.row * m_step};
    }
    GridNode nearest(const Point &at) const
    {
        const auto cell = [this](Coord from, Coord to) {
            return int(std::llround(double(to - from) / double(m_step)));
        };
        return GridNode{cell(m_origin.x, at.x), cell(m_origin.y, at.y), 0};
    }
    bool isNode(const Point &at) const
    {
        const GridNode node = nearest(at);
        return contains(node) && point(node) == at;
    }

    // The room a track has at 'node' (Surroundings::room()), up to
    // SOFT_ROOM_MM.
    double room(const GridNode &node)
    {
        double &known = m_rooms[std::size_t(key(node))];
        if (known == UNKNOWN) {
            const QPointF at = toMm(point(node));
            known = m_surroundings.room(at, at, SOFT_ROOM_MM);
        }
        return known;
    }
    // A track may go along the step from 'a' to the node 'b' beside it.
    bool clear(const GridNode &a, const GridNode &b)
    {
        const double nearer = std::min(room(a), room(b));
        if (nearer < 0)
            return false;
        const Point from = point(a);
        const Point to = point(b);
        if (!m_surroundings.outOfAreas(from, to))
            return false;
        // No point of the step is further from its nearer end than half of
        // it: measured only where that much could be missing.
        const double half = QLineF(toMm(from), toMm(to)).length() / 2;
        return nearer >= half || m_surroundings.room(toMm(from), toMm(to), half) >= 0;
    }
    // The same from any point to any other.
    bool clear(const Point &from, const Point &to) const
    {
        return m_surroundings.outOfAreas(from, to)
               && m_surroundings.room(toMm(from), toMm(to), SOFT_ROOM_MM) >= 0;
    }

private:
    static constexpr double UNKNOWN = std::numeric_limits<double>::max();

    const Surroundings &m_surroundings;
    Point m_origin;
    Coord m_step;
    int m_columns = 0;
    int m_rows = 0;
    std::vector<double> m_rooms;
};

// What goes on from an end of the piece dragged.
struct Rest
{
    // From the piece outwards, each turned so that it starts at the end
    // nearer to the piece.
    QList<Track> pieces;
    // Where it ends: a pad, a via, a wire link, a fork or a free end; the
    // end of the piece itself when it has no pieces.
    Point end;
    // The end of the piece is free: there is nothing to join it to.
    bool free = false;
};

// The points of copper on 'side' a track is held by: the pads on it,
// the vias and the pads of wire links of 'design'.
QSet<QPair<Coord, Coord>> holdingPoints(const Design &design, BoardSide side)
{
    QSet<QPair<Coord, Coord>> points;
    for (const PadPoint &pad : padPoints(design.board, design.library)) {
        if (pad.on(side))
            points.insert({pad.at.x, pad.at.y});
    }
    for (const Via &via : design.board.vias)
        points.insert({via.at.x, via.at.y});
    for (const WireLink &link : design.board.links) {
        points.insert({link.from.x, link.from.y});
        points.insert({link.to.x, link.to.y});
    }
    return points;
}

// The point inside 'piece' nearest to its start where something holds it:
// another track ending there, or one of 'holding'.
std::optional<Point> heldInside(const Board &board, const Track &piece,
                                const QSet<QPair<Coord, Coord>> &holding)
{
    std::optional<Point> nearest;
    const auto take = [&](const Point &at) {
        const auto away = [&piece](const Point &p) {
            return std::max(std::llabs(p.x - piece.from.x), std::llabs(p.y - piece.from.y));
        };
        if (insidePiece(piece, at) && (!nearest || away(at) < away(*nearest)))
            nearest = at;
    };
    for (const Track &other : board.tracks) {
        if (other.id != piece.id && other.side == piece.side) {
            take(other.from);
            take(other.to);
        }
    }
    for (const auto &[x, y] : holding)
        take(Point{x, y});
    return nearest;
}

// 'board' without its tracks, its vias and wire links kept.
Board withoutPieces(const Board &board)
{
    Board result = board;
    result.tracks.clear();
    return result;
}

// What goes on from the end 'atTo' (else the start) of 'track' of the board
// of 'design'; nothing when the track closes on itself.
std::optional<Rest> restFrom(const Design &design, const Track &track, bool atTo,
                             const QSet<QPair<Coord, Coord>> &holding)
{
    const Board &board = design.board;
    Rest rest;
    rest.end = atTo ? track.to : track.from;
    QSet<ObjectId> seen = {track.id};
    ObjectId last = track.id;
    for (;;) {
        if (holding.contains({rest.end.x, rest.end.y}))
            return rest;
        QList<const Track *> others;
        for (const Track &other : board.tracks) {
            if (other.id != last && other.side == track.side
                && (other.from == rest.end || other.to == rest.end
                    || insidePiece(other, rest.end)))
                others.append(&other);
        }
        if (others.isEmpty()) {
            // On a pad, a via or a track beside its middle it is joined all
            // the same.
            rest.free = rest.pieces.isEmpty()
                        && !copperAt(withoutPieces(board), design.library,
                                     toMm(rest.end), 0)
                        && !joinedBeside(board, design.library, track, rest.end);
            return rest;
        }
        // A fork, or the end on the middle of another track.
        if (others.size() > 1 || insidePiece(*others.first(), rest.end))
            return rest;
        Track next = *others.first();
        if (seen.contains(next.id))
            return std::nullopt;
        seen.insert(next.id);
        if (next.from != rest.end)
            std::swap(next.from, next.to);
        if (const std::optional<Point> held = heldInside(board, next, holding)) {
            // Only up to there: the part beyond stays, as it is held.
            next.to = *held;
            rest.pieces.append(next);
            rest.end = *held;
            return rest;
        }
        rest.pieces.append(next);
        rest.end = next.to;
        last = next.id;
    }
}

// A way found from the rest of the track to the piece.
struct Joined
{
    // How many pieces of the rest, from the piece dragged, go, and the point
    // the next one is kept up to; all of them when it is their number.
    int gone = 0;
    Point keptTo;
    // The way from there to the end of the piece.
    QList<Point> way;
};

// The cheapest way from 'rest' to the node 'goal', an end of the piece
// moved, which goes on from it by 'inward' (column, row), off the nodes
// 'taken'; those of the way and of what it keeps of the rest are added to
// them. Nothing when there is none.
std::optional<Joined> joinedTo(DetourGrid &grid, const Rest &rest, const GridNode &goal,
                               const GridNode &inward, QSet<qint64> &taken)
{
    struct Start
    {
        GridNode node;
        Point at;
        // The piece it is on, as Joined::gone counts them.
        int piece = 0;
        int cost = 0;
    };
    // The nodes along the rest, from where it ends towards the piece, up to
    // the first one taken: what is kept of it costs its length.
    QList<Start> starts;
    QHash<qint64, int> startOf;
    const auto add = [&](const Point &at, int piece, double cost) {
        const GridNode node = grid.nearest(at);
        if (!grid.contains(node) || startOf.contains(grid.key(node)))
            return;
        startOf.insert(grid.key(node), int(starts.size()));
        starts.append(Start{node, at, piece, int(std::llround(cost))});
    };
    const double stepMm = nmToMm(grid.step());
    const auto isTaken = [&](const Point &at) {
        return taken.contains(grid.key(grid.nearest(at)));
    };
    if (isTaken(rest.end))
        return std::nullopt;
    add(rest.end, int(rest.pieces.size()), 0);
    double cost = 0;
    bool open = true;
    for (int i = int(rest.pieces.size()) - 1; i >= 0 && open; --i) {
        const Track &piece = rest.pieces.at(i);
        const double length = QLineF(toMm(piece.to), toMm(piece.from)).length();
        const std::optional<BoardWay> way = boardWay(piece.from - piece.to);
        if (way && grid.isNode(piece.to)) {
            const double each = way->direction.x != 0 && way->direction.y != 0 ? DIAGONAL_COST
                                                                               : STRAIGHT_COST;
            const Coord count = way->length / grid.step();
            for (Coord k = 1; k <= count && open; ++k) {
                const Point at = along(piece.to, way->direction, k * grid.step());
                open = !isTaken(at);
                if (open)
                    add(at, i, cost + each * double(k));
            }
        } else if (grid.isNode(piece.from)) {
            open = !isTaken(piece.from);
            if (open)
                add(piece.from, i, cost + length / stepMm * STRAIGHT_COST);
        }
        cost += length / stepMm * STRAIGHT_COST;
    }

    GridRouteRules rules;
    rules.columns = grid.columns();
    rules.rows = grid.rows();
    rules.diagonal = true;
    rules.straightCost = STRAIGHT_COST;
    rules.diagonalCost = DIAGONAL_COST;
    rules.bend45Cost = scaledRouteCost(BEND45_COST, grid.step());
    rules.bend90Cost = scaledRouteCost(BEND90_COST, grid.step());
    rules.maxExpanded = MAX_EXPANDED;
    rules.startCost = [&](const GridNode &node) {
        return starts.at(startOf.value(grid.key(node))).cost;
    };
    rules.stepCost = [&](const GridNode &a, const GridNode &b) {
        const int column = b.column - a.column;
        const int row = b.row - a.row;
        // Into the piece no sharper than square.
        if (b == goal && column * inward.column + row * inward.row < 0)
            return -1;
        if (b != goal && taken.contains(grid.key(b)))
            return -1;
        // Nor slantwise between two nodes taken, across what joins them.
        if (column != 0 && row != 0 && taken.contains(grid.key(GridNode{a.column, b.row, 0}))
            && taken.contains(grid.key(GridNode{b.column, a.row, 0})))
            return -1;
        if (!grid.clear(a, b))
            return -1;
        return grid.room(b) < SOFT_ROOM_MM - 2 * CLEAR_MARGIN_MM ? CROWDED_COST : 0;
    };
    QList<GridNode> from;
    for (const Start &start : std::as_const(starts))
        from.append(start.node);
    const QList<GridNode> path = gridRoute(rules, from, {goal});
    if (path.isEmpty())
        return std::nullopt;

    const int startIndex = startOf.value(grid.key(path.first()));
    const Start &start = starts.at(startIndex);
    Joined joined;
    joined.gone = start.piece;
    joined.keptTo = start.at;
    joined.way = {start.at};
    QList<GridNode> onGrid = path;
    if (!grid.isNode(start.at)) {
        // Off the grid: on to it at the board's angles, to the second node
        // of the way so as not to go back over the first, else to the first.
        joined.way.clear();
        for (const int to : {1, 0}) {
            // The last step, into the piece, is taken as it was found.
            if (to > 0 && path.size() < 3)
                continue;
            for (const bool diagonalFirst : {true, false}) {
                const QList<Point> on =
                    trackCorners(start.at, grid.point(path.at(to)), diagonalFirst);
                bool clear = joined.way.isEmpty();
                for (int i = 1; i < on.size() && clear; ++i)
                    clear = grid.clear(on.at(i - 1), on.at(i));
                if (clear) {
                    joined.way = on;
                    onGrid = path.mid(to);
                }
            }
        }
        if (joined.way.isEmpty())
            return std::nullopt;
    }
    for (const GridNode &corner : gridCorners(onGrid)) {
        if (grid.point(corner) != joined.way.last())
            joined.way.append(grid.point(corner));
    }
    for (const GridNode &node : path)
        taken.insert(grid.key(node));
    for (int i = 0; i < startIndex; ++i)
        taken.insert(grid.key(starts.at(i).node));
    return joined;
}

} // namespace

std::optional<Board> withPieceJoinedRound(const Design &design, const Track &moved,
                                          const QPointF &at)
{
    const Board &board = design.board;
    const Track *was = findById(board.tracks, moved.id);
    const std::optional<BoardWay> way = boardWay(moved.to - moved.from);
    if (was == nullptr || !way)
        return std::nullopt;
    const QSet<QPair<Coord, Coord>> holding = holdingPoints(design, was->side);
    if (heldInside(board, *was, holding))
        return std::nullopt;
    const std::optional<Rest> before = restFrom(design, *was, false, holding);
    const std::optional<Rest> after = restFrom(design, *was, true, holding);
    if (!before || !after)
        return std::nullopt;

    QSet<ObjectId> run = {moved.id};
    QRectF region = QRectF(toMm(moved.from), toMm(moved.to)).normalized();
    const auto reach = [&region](const Point &point) {
        const QPointF p = toMm(point);
        region = QRectF(QPointF(std::min(region.left(), p.x()), std::min(region.top(), p.y())),
                        QPointF(std::max(region.right(), p.x()),
                                std::max(region.bottom(), p.y())));
    };
    for (const Rest *rest : {&*before, &*after}) {
        reach(rest->end);
        for (const Track &piece : rest->pieces) {
            run.insert(piece.id);
            reach(piece.from);
        }
    }
    region.adjust(-REGION_MARGIN_MM, -REGION_MARGIN_MM, REGION_MARGIN_MM, REGION_MARGIN_MM);
    const Surroundings surroundings(design, moved, run, {before->end, after->end});
    DetourGrid grid(surroundings, moved.from, routeStep(design.project, region, 1),
                    region);

    // The clear stretch of the piece round its node nearest to 'at'.
    const int last = int(way->length / grid.step());
    const auto nodeAt = [&](int k) {
        return grid.nearest(along(moved.from, way->direction, k * grid.step()));
    };
    const QPointF start = toMm(moved.from);
    const QPointF unit(double(way->direction.x), double(way->direction.y));
    const double part = QPointF::dotProduct(at - start, unit) / QPointF::dotProduct(unit, unit);
    const int middle = std::clamp(int(std::llround(part / nmToMm(grid.step()))), 0, last);
    if (!surroundings.onBoard(grid.point(nodeAt(middle))) || grid.room(nodeAt(middle)) < 0)
        return std::nullopt;
    int low = middle;
    int high = middle;
    while (low > 0 && grid.clear(nodeAt(low), nodeAt(low - 1)))
        --low;
    while (high < last && grid.clear(nodeAt(high), nodeAt(high + 1)))
        ++high;
    if (low == high)
        return std::nullopt;

    // A way to each end from the rest on its side, the second off the first:
    // either may have to go first for both to find one.
    const GridNode inward{int(way->direction.x), int(way->direction.y), 0};
    const GridNode outward{-inward.column, -inward.row, 0};
    std::optional<Joined> toStart;
    std::optional<Joined> toEnd;
    for (const bool startFirst : {true, false}) {
        QSet<qint64> taken;
        for (int k = low; k <= high; ++k)
            taken.insert(grid.key(nodeAt(k)));
        toStart.reset();
        toEnd.reset();
        bool found = true;
        for (const bool atStart : {startFirst, !startFirst}) {
            const Rest &rest = atStart ? *before : *after;
            if (!found || rest.free)
                continue;
            std::optional<Joined> &joined = atStart ? toStart : toEnd;
            joined = joinedTo(grid, rest, nodeAt(atStart ? low : high),
                              atStart ? inward : outward, taken);
            found = joined.has_value();
        }
        if (found)
            break;
        if (!startFirst)
            return std::nullopt;
    }

    // The piece in the place of the first of its track, so that it keeps its
    // id when a piece kept goes on straight from it and the two are made one.
    Track piece = *was;
    piece.from = grid.point(nodeAt(low));
    piece.to = grid.point(nodeAt(high));
    QHash<ObjectId, Track> kept;
    QSet<ObjectId> gone;
    QList<Track> added;
    for (const bool atStart : {true, false}) {
        const std::optional<Joined> &joined = atStart ? toStart : toEnd;
        if (!joined)
            continue;
        const QList<Track> &pieces = (atStart ? *before : *after).pieces;
        for (int i = 0; i < pieces.size() && i <= joined->gone; ++i) {
            // The part beyond the point that holds a piece stays with it.
            const Track &whole = *findById(board.tracks, pieces.at(i).id);
            const bool fromFirst = whole.from == pieces.at(i).from;
            const Point keptFrom = i == joined->gone ? joined->keptTo : pieces.at(i).to;
            if (keptFrom == (fromFirst ? whole.to : whole.from)) {
                gone.insert(whole.id);
                continue;
            }
            Track shorter = whole;
            (fromFirst ? shorter.from : shorter.to) = keptFrom;
            kept.insert(whole.id, shorter);
        }
        for (int i = 1; i < joined->way.size(); ++i) {
            Track laid = *was;
            laid.id = newObjectId();
            laid.from = joined->way.at(i - 1);
            laid.to = joined->way.at(i);
            added.append(laid);
        }
    }
    Board result = board;
    result.tracks.clear();
    bool placed = false;
    for (const Track &track : board.tracks) {
        if (run.contains(track.id) && !placed) {
            result.tracks.append(piece);
            placed = true;
        }
        if (track.id == moved.id || gone.contains(track.id))
            continue;
        result.tracks.append(kept.value(track.id, track));
    }
    result.tracks.append(added);
    return result;
}

} // namespace ppcb
