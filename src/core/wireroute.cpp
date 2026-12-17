// How the program lays a wire: what it keeps off (Obstacles), the ways by
// hand (a few with one or two bends, the least bad taken) and on the grid
// (the cheapest over the nodes of half the pin grid, gridRoute()).

#include "wiringdetail.h"

#include "gridroute.h"
#include "paint.h"

#include <QHash>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <tuple>

namespace ppcb {

using namespace wiring;

namespace wiring {

// The obstacles of the components of 'sheet' whose symbol 'library' has.
Obstacles obstaclesOf(const Sheet &sheet, const Library &library, const QSet<ObjectId> &busLines)
{
    Obstacles obstacles;
    obstacles.busLines = busLines;
    for (const SheetPin &pin : sheetPins(sheet, library))
        obstacles.pins.append(qMakePair(pin.at, pin.bodyEnd));
    for (const Component &component : sheet.components) {
        const Symbol *symbol = library.findSymbolOfPart(component.part, component.unit);
        if (symbol == nullptr)
            continue;
        const QRectF body = symbolBodyBounds(*symbol);
        if (body.isNull())
            continue;
        // A body with a pin inside it, as a wire pad's ring round its pin,
        // is only reached through it (Obstacles::pads).
        const bool pad =
            std::any_of(symbol->pins.cbegin(), symbol->pins.cend(), [&body](const Pin &pin) {
                const double x = nmToMm(pin.at.x);
                const double y = nmToMm(pin.at.y);
                return x > body.left() && x < body.right() && y > body.top() && y < body.bottom();
            });
        // The corners of the body turned and mirrored with the component.
        Coord left = 0, top = 0, right = 0, bottom = 0;
        bool first = true;
        for (const QPointF &corner : {body.topLeft(), body.topRight(), body.bottomLeft(),
                                      body.bottomRight()}) {
            const Point p = componentPoint(component, Point{mmToNm(corner.x()), mmToNm(corner.y())});
            left = first ? p.x : qMin(left, p.x);
            right = first ? p.x : qMax(right, p.x);
            top = first ? p.y : qMin(top, p.y);
            bottom = first ? p.y : qMax(bottom, p.y);
            first = false;
        }
        (pad ? obstacles.pads : obstacles.bodies)
            .append(QRectF(QPointF(left, top), QPointF(right, bottom)));
    }
    for (const Wire &wire : sheet.wires)
        obstacles.add(wire);
    for (const Bus &bus : sheet.buses) {
        for (int i = 1; i < bus.points.size(); ++i)
            obstacles.buses.append(qMakePair(bus.points.at(i - 1), bus.points.at(i)));
    }
    return obstacles;
}

Obstacles Obstacles::laying(const Sheet &sheet, const ObjectId &id) const
{
    Obstacles result = without(id);
    // The wires joined to it, one through another, but going on from no bus
    // laid as a wire other than itself.
    QSet<ObjectId> ends = busLines;
    ends.remove(id);
    result.own = joinedWires(sheet, id, ends);
    result.own.insert(id);
    return result;
}

} // namespace wiring

namespace {

// True when the segment a-b passes through the inside of 'rect': running
// along its edge or touching it does not count.
bool crossesInside(const Point &a, const Point &b, const QRectF &rect)
{
    // Liang-Barsky: the share of the segment, t0..t1, that is inside.
    double t0 = 0;
    double t1 = 1;
    const double dx = double(b.x - a.x);
    const double dy = double(b.y - a.y);
    // Keeps the part of the segment where p * t < q.
    const auto clip = [&](double p, double q) {
        if (p == 0)
            return q > 0;
        const double t = q / p;
        if (p < 0)
            t0 = qMax(t0, t);
        else
            t1 = qMin(t1, t);
        return t0 < t1;
    };
    return clip(-dx, double(a.x) - rect.left()) && clip(dx, rect.right() - double(a.x))
           && clip(-dy, double(a.y) - rect.top()) && clip(dy, rect.bottom() - double(a.y));
}

} // namespace

namespace wiring {

// How bad a wire is: the times it passes through the end of a pin it does
// not end on, or the end of a wire not its own (Obstacles::own), which would
// join it to that pin or wire, then the times it goes
// through a component's body, then the times it runs along a pin or another
// wire, then its number of points, then its length. Less is better, in that
// order.
// True when a wire as bad as 'badness' joins nothing it should not, goes
// through no body and runs along no pin or wire.
bool isClear(const Badness &badness)
{
    return std::get<0>(badness) == 0 && std::get<1>(badness) == 0 && std::get<2>(badness) == 0;
}

Badness badness(const QList<Point> &points, const Obstacles &obstacles)
{
    int joins = 0;
    int bodies = 0;
    int pins = 0;
    qint64 length = 0;
    for (int i = 1; i < points.size(); ++i) {
        const Point &a = points.at(i - 1);
        const Point &b = points.at(i);
        for (const auto &[tip, end] : obstacles.pins) {
            // Once for a corner on it: with the segment that comes into it.
            if (tip != a && tip != points.last() && isOnSegment(a, b, tip))
                ++joins;
        }
        for (const auto &[owner, end] : obstacles.ends) {
            if (end != a && end != points.last() && !obstacles.own.contains(owner)
                && isOnSegment(a, b, end))
                ++joins;
        }
        for (const QRectF &body : obstacles.bodies) {
            if (crossesInside(a, b, body))
                ++bodies;
        }
        for (const auto &[tip, end] : obstacles.pins) {
            if (overlap(a, b, tip, end))
                ++pins;
        }
        for (const auto &[owner, segment] : obstacles.wires) {
            if (overlap(a, b, segment.first, segment.second))
                ++pins;
        }
        length += std::llabs(b.x - a.x) + std::llabs(b.y - a.y);
    }
    return std::make_tuple(joins, bodies, pins, int(points.size()), length);
}

} // namespace wiring

namespace {

// The least bad of 'candidates' (one or more); the earliest of equals.
QList<Point> bestWire(const QList<QList<Point>> &candidates, const Obstacles &obstacles)
{
    int best = 0;
    auto bestBadness = badness(candidates.first(), obstacles);
    for (int i = 1; i < candidates.size(); ++i) {
        const auto b = badness(candidates.at(i), obstacles);
        if (b < bestBadness) {
            best = i;
            bestBadness = b;
        }
    }
    return candidates.at(best);
}

// Half the pin grid, where wires may bend.
constexpr Coord BEND_GRID = PIN_GRID / 2;

// 'value' brought to the nearest point of BEND_GRID.
Coord onHalfGrid(Coord value)
{
    return Coord(std::llround(double(value) / BEND_GRID)) * BEND_GRID;
}

// How far aside a way between two points on one line steps to go round
// what lies on that line, in steps of BEND_GRID.
const int ASIDE_STEPS = 2;

// The ways from 'from' to 'to', each starting with 'from' and straightened:
// with one bend, upright first when 'upright', then the other way; then with
// two bends halfway, upright, level, upright, and level, upright, level.
// With 'aside', for two points on one level or upright line, which all
// those lay straight along it, also the ways that step aside from it, one
// and two steps of BEND_GRID either way, and come back: round a pin lying
// on the line.
QList<QList<Point>> routesBetween(const Point &from, const Point &to, bool upright,
                                  bool aside = false)
{
    QList<QList<Point>> result;
    for (const bool swapped : {upright, !upright})
        result.append(straightened(QList<Point>{from} + wireRoute(from, to, swapped, false)));
    const Coord midY = onHalfGrid((from.y + to.y) / 2);
    result.append(straightened({from, Point{from.x, midY}, Point{to.x, midY}, to}));
    const Coord midX = onHalfGrid((from.x + to.x) / 2);
    result.append(straightened({from, Point{midX, from.y}, Point{midX, to.y}, to}));
    if (aside && from != to && (from.x == to.x || from.y == to.y)) {
        const Point across = from.y == to.y ? Point{0, BEND_GRID} : Point{BEND_GRID, 0};
        for (int steps = 1; steps <= ASIDE_STEPS; ++steps) {
            for (const int side : {1, -1}) {
                const Point off{across.x * steps * side, across.y * steps * side};
                result.append(straightened({from, from + off, to + off, to}));
            }
        }
    }
    return result;
}

// Laying a wire on the grid: the cheapest way over the
// nodes of BEND_GRID, found by gridRoute().

// What a way costs: a step of the grid, a bend, and a wire crossed.
constexpr int GRID_STEP_COST = 100;

constexpr int GRID_BEND_COST = 400;

constexpr int GRID_CROSSING_COST = 50;

// A step along a line between those of the pin grid through the point a
// way goes to costs this much more: a wire bends on half the pin grid only
// where the pin grid has no way, or where it would be much longer.
constexpr int GRID_HALF_LINE_COST = GRID_STEP_COST;

// A node outside a body but nearer to it than BEND_GRID costs this much
// more: a wire keeps a clear gap from the parts where it can, and bends
// farther off them.
constexpr int GRID_NEAR_BODY_COST = GRID_STEP_COST;

// How far the grid reaches beyond everything on the sheet, in steps.
constexpr int GRID_MARGIN = 8;

// A larger grid, or a longer search, is given up for the ways by hand.
constexpr qint64 GRID_MAX_NODES = 4000000;

constexpr int GRID_MAX_EXPANDED = 300000;

// 'a' / 'b' rounded down and up, 'b' > 0.
Coord floorDiv(Coord a, Coord b)
{
    return a / b - (a % b < 0 ? 1 : 0);
}

Coord ceilDiv(Coord a, Coord b)
{
    return -floorDiv(-a, b);
}

// True when 'point' is a node of the grid of BEND_GRID through 'origin'.
bool isGridNode(const Point &point, const Point &origin)
{
    return (point.x - origin.x) % BEND_GRID == 0 && (point.y - origin.y) % BEND_GRID == 0;
}

// The way from 'a' to 'b' in steps of one: (1, 0), (-1, 1) and so on.
Point headingOf(const Point &a, const Point &b)
{
    return Point{sign(b.x - a.x), sign(b.y - a.y)};
}

// The nodes of the grid through 'origin' on the segment a-b, from 'a' to
// 'b', ends included; none for a segment not level, upright or at 45
// degrees.
QList<Point> gridNodesOn(const Point &a, const Point &b, const Point &origin)
{
    if (a == b)
        return isGridNode(a, origin) ? QList<Point>{a} : QList<Point>{};
    if (!isStraightOrDiagonal(b - a))
        return {};
    const Point heading = headingOf(a, b);
    const Coord length = qMax(std::llabs(b.x - a.x), std::llabs(b.y - a.y));
    // The first distance along the segment that is on the grid across it.
    const Coord along = heading.x != 0 ? origin.x - a.x : origin.y - a.y;
    const Coord first =
        ((heading.x != 0 ? heading.x : heading.y) * along % BEND_GRID + BEND_GRID) % BEND_GRID;
    QList<Point> nodes;
    for (Coord t = first; t <= length; t += BEND_GRID) {
        const Point node{a.x + heading.x * t, a.y + heading.y * t};
        if (isGridNode(node, origin))
            nodes.append(node);
    }
    return nodes;
}

// True when no way on the grid comes into 'to' by one of its four sides:
// each step into it goes through a body or along a pin's line, or comes
// from a node inside a body that is not one of 'starts'. The search would
// find that out only by going over the whole sheet.
bool isShutIn(const Point &to, const QList<Point> &starts, const Obstacles &obstacles)
{
    const auto insideBody = [&obstacles](double x, double y) {
        return std::any_of(obstacles.bodies.cbegin(), obstacles.bodies.cend(),
                           [&](const QRectF &body) {
                               return x > body.left() && x < body.right() && y > body.top()
                                      && y < body.bottom();
                           });
    };
    for (const Point &side : {Point{BEND_GRID, 0}, Point{-BEND_GRID, 0}, Point{0, BEND_GRID},
                              Point{0, -BEND_GRID}}) {
        const Point from = to + side;
        if (insideBody((from.x + to.x) / 2.0, (from.y + to.y) / 2.0)
            || (insideBody(from.x, from.y) && !starts.contains(from)))
            continue;
        if (std::none_of(obstacles.pins.cbegin(), obstacles.pins.cend(), [&](const auto &pin) {
                return overlap(from, to, pin.first, pin.second);
            }))
            return false;
    }
    return true;
}

// Where a wire laid on the grid may start: a point, the points of the wire
// it goes on from that come before it, and the way that wire goes into it
// (zero for none): a first step another way is a bend, and none goes back.
struct GridStart
{
    Point at;
    QList<Point> before;
    Point heading;
};

// The cheapest way from one of 'starts' to 'to' over the nodes of BEND_GRID
// through 'to', as the points of the whole wire: the 'before' of the start
// it takes, that start and the corners after it. It goes through no body of
// a part, no pin's line, no point of another wire or a bus and no point of
// 'own' (what it keeps of the wire it goes on from), and along no other wire
// or bus; to cross
// one costs a little. Empty when there is no such way, when no start is on that grid or
// when the grid would be too large: then it is laid by hand.
QList<Point> gridLaid(const Obstacles &obstacles, const QList<Point> &own,
                      const QList<GridStart> &starts, const Point &to)
{
    QList<Point> startPoints;
    for (const GridStart &start : starts)
        startPoints.append(start.at);
    if (!startPoints.contains(to) && isShutIn(to, startPoints, obstacles))
        return {};
    const Coord step = BEND_GRID;
    // The nodes of the grid cover everything with a margin round it.
    Coord lowX = to.x, highX = to.x, lowY = to.y, highY = to.y;
    const auto cover = [&](double x, double y) {
        lowX = qMin(lowX, Coord(std::floor(x)));
        highX = qMax(highX, Coord(std::ceil(x)));
        lowY = qMin(lowY, Coord(std::floor(y)));
        highY = qMax(highY, Coord(std::ceil(y)));
    };
    for (const GridStart &start : starts)
        cover(start.at.x, start.at.y);
    for (const Point &point : own)
        cover(point.x, point.y);
    for (const auto &[tip, end] : obstacles.pins) {
        cover(tip.x, tip.y);
        cover(end.x, end.y);
    }
    for (const QRectF &body : obstacles.bodies) {
        cover(body.left(), body.top());
        cover(body.right(), body.bottom());
    }
    for (const auto &[owner, segment] : obstacles.wires) {
        cover(segment.first.x, segment.first.y);
        cover(segment.second.x, segment.second.y);
    }
    for (const auto &[a, b] : obstacles.buses) {
        cover(a.x, a.y);
        cover(b.x, b.y);
    }
    const Coord left = to.x - (ceilDiv(to.x - lowX, step) + GRID_MARGIN) * step;
    const Coord top = to.y - (ceilDiv(to.y - lowY, step) + GRID_MARGIN) * step;
    const qint64 columns = (to.x - left) / step + ceilDiv(highX - to.x, step) + GRID_MARGIN + 1;
    const qint64 rows = (to.y - top) / step + ceilDiv(highY - to.y, step) + GRID_MARGIN + 1;
    if (columns * rows > GRID_MAX_NODES)
        return {};

    // 'point', a node of the grid, as a node of gridRoute().
    const auto nodeOf = [&](const Point &point) {
        return GridNode{int((point.x - left) / step), int((point.y - top) / step), 0};
    };
    const auto pointOf = [&](const GridNode &node) {
        return Point{left + node.column * step, top + node.row * step};
    };
    const auto indexOf = [&](int column, int row) { return qint64(row) * columns + column; };
    // A step, by the node it starts from on the left or above it, times
    // two, plus one for an upright step.
    const auto stepIndex = [&](const GridNode &a, const GridNode &b) {
        return a.row == b.row ? indexOf(qMin(a.column, b.column), a.row) * 2
                              : indexOf(a.column, qMin(a.row, b.row)) * 2 + 1;
    };

    QSet<qint64> blocked;
    QSet<qint64> blockedSteps;
    QSet<qint64> crossed;
    const auto blockNodesOn = [&](const Point &a, const Point &b, QSet<qint64> &set) {
        for (const Point &node : gridNodesOn(a, b, to)) {
            const GridNode n = nodeOf(node);
            set.insert(indexOf(n.column, n.row));
        }
    };
    // The steps that share some length with the level or upright segment
    // a-b on a line of the grid.
    const auto blockStepsAlong = [&](const Point &a, const Point &b) {
        if (a.y == b.y && a.x != b.x && (a.y - to.y) % step == 0) {
            const int row = int((a.y - top) / step);
            const Coord first = floorDiv(qMin(a.x, b.x) - left, step);
            const Coord last = ceilDiv(qMax(a.x, b.x) - left, step);
            for (Coord column = first; column < last; ++column)
                blockedSteps.insert(indexOf(int(column), row) * 2);
        } else if (a.x == b.x && a.y != b.y && (a.x - to.x) % step == 0) {
            const int column = int((a.x - left) / step);
            const Coord first = floorDiv(qMin(a.y, b.y) - top, step);
            const Coord last = ceilDiv(qMax(a.y, b.y) - top, step);
            for (Coord row = first; row < last; ++row)
                blockedSteps.insert(indexOf(column, int(row)) * 2 + 1);
        }
    };
    for (const auto &[tip, end] : obstacles.pins) {
        blockNodesOn(tip, end, blocked);
        blockStepsAlong(tip, end);
    }
    for (const QRectF &body : obstacles.bodies) {
        const auto inside = [&body](double x, double y) {
            return x > body.left() && x < body.right() && y > body.top() && y < body.bottom();
        };
        const int firstColumn =
            int(qMax<Coord>(0, floorDiv(Coord(std::floor(body.left())) - left, step)));
        const int lastColumn =
            int(qMin<Coord>(columns - 1, ceilDiv(Coord(std::ceil(body.right())) - left, step)));
        const int firstRow =
            int(qMax<Coord>(0, floorDiv(Coord(std::floor(body.top())) - top, step)));
        const int lastRow =
            int(qMin<Coord>(rows - 1, ceilDiv(Coord(std::ceil(body.bottom())) - top, step)));
        for (int row = firstRow; row <= lastRow; ++row) {
            for (int column = firstColumn; column <= lastColumn; ++column) {
                const Point p = pointOf(GridNode{column, row, 0});
                if (inside(p.x, p.y))
                    blocked.insert(indexOf(column, row));
                if (inside(p.x + step / 2.0, p.y))
                    blockedSteps.insert(indexOf(column, row) * 2);
                if (inside(p.x, p.y + step / 2.0))
                    blockedSteps.insert(indexOf(column, row) * 2 + 1);
            }
        }
    }
    // The nodes outside a body, or a pad, but nearer to it than BEND_GRID.
    QSet<qint64> nearBody;
    for (const QRectF &body : obstacles.bodies + obstacles.pads) {
        const QRectF around = body.adjusted(-step, -step, step, step);
        const int firstColumn =
            int(qMax<Coord>(0, floorDiv(Coord(std::floor(around.left())) - left, step)));
        const int lastColumn =
            int(qMin<Coord>(columns - 1, ceilDiv(Coord(std::ceil(around.right())) - left, step)));
        const int firstRow =
            int(qMax<Coord>(0, floorDiv(Coord(std::floor(around.top())) - top, step)));
        const int lastRow =
            int(qMin<Coord>(rows - 1, ceilDiv(Coord(std::ceil(around.bottom())) - top, step)));
        for (int row = firstRow; row <= lastRow; ++row) {
            for (int column = firstColumn; column <= lastColumn; ++column) {
                const Point p = pointOf(GridNode{column, row, 0});
                const double dx = qMax(0.0, qMax(body.left() - p.x, p.x - body.right()));
                const double dy = qMax(0.0, qMax(body.top() - p.y, p.y - body.bottom()));
                if (std::hypot(dx, dy) < step && !blocked.contains(indexOf(column, row)))
                    nearBody.insert(indexOf(column, row));
            }
        }
    }
    for (const auto &[owner, segment] : obstacles.wires) {
        blockNodesOn(segment.first, segment.first, blocked);
        blockNodesOn(segment.second, segment.second, blocked);
        blockNodesOn(segment.first, segment.second, crossed);
        blockStepsAlong(segment.first, segment.second);
    }
    // A bus is crossed like a wire and never run along; a wire may end on it.
    for (const auto &[a, b] : obstacles.buses) {
        blockNodesOn(a, a, blocked);
        blockNodesOn(b, b, blocked);
        blockNodesOn(a, b, crossed);
        blockStepsAlong(a, b);
    }
    QSet<qint64> ownNodes;
    for (int i = 0; i < own.size(); ++i)
        blockNodesOn(own.at(i), own.at(i + 1 < own.size() ? i + 1 : i), ownNodes);

    const GridNode goal = nodeOf(to);
    QList<GridNode> goals = {goal};
    QSet<qint64> goalIndexes = {indexOf(goal.column, goal.row)};
    QHash<qint64, GridStart> startAt;
    QList<GridNode> startNodes;
    for (const GridStart &start : starts) {
        if (!isGridNode(start.at, to))
            continue;
        const GridNode node = nodeOf(start.at);
        const qint64 index = indexOf(node.column, node.row);
        if (!startAt.contains(index)) {
            startAt.insert(index, start);
            startNodes.append(node);
        }
    }
    // The wire would come back onto itself.
    const qint64 goalIndex = indexOf(goal.column, goal.row);
    if (ownNodes.contains(goalIndex) && !startAt.contains(goalIndex))
        return {};

    GridRouteRules rules;
    rules.columns = int(columns);
    rules.rows = int(rows);
    rules.straightCost = GRID_STEP_COST;
    rules.bend90Cost = GRID_BEND_COST;
    rules.maxExpanded = GRID_MAX_EXPANDED;
    rules.stepCost = [&](const GridNode &from, const GridNode &next) {
        if (blockedSteps.contains(stepIndex(from, next)))
            return -1;
        const qint64 index = indexOf(next.column, next.row);
        if (!goalIndexes.contains(index) && (blocked.contains(index) || ownNodes.contains(index)))
            return -1;
        int cost = crossed.contains(index) ? GRID_CROSSING_COST : 0;
        if (nearBody.contains(index) && !goalIndexes.contains(index))
            cost += GRID_NEAR_BODY_COST;
        const Point fromPoint = pointOf(from);
        if (from.row == next.row ? (fromPoint.y - to.y) % PIN_GRID != 0
                                 : (fromPoint.x - to.x) % PIN_GRID != 0)
            cost += GRID_HALF_LINE_COST;
        const auto start = startAt.constFind(indexOf(from.column, from.row));
        if (start != startAt.constEnd() && start->heading != Point()) {
            const Point heading{next.column - from.column, next.row - from.row};
            if (heading == Point() - start->heading)
                return -1;
            if (heading != start->heading)
                cost += GRID_BEND_COST;
        }
        return cost;
    };
    const QList<GridNode> path = gridRoute(rules, startNodes, goals);
    if (path.isEmpty())
        return {};
    const GridStart &start = startAt[indexOf(path.first().column, path.first().row)];
    QList<Point> points = start.before;
    points.append(start.at);
    const QList<GridNode> corners = gridCorners(path);
    for (int i = 1; i < corners.size(); ++i)
        points.append(pointOf(corners.at(i)));
    return straightened(points);
}

} // namespace

namespace wiring {

QList<Point> gridLaidOn(const QList<Point> &kept, const Point &to, const Obstacles &obstacles)
{
    if (kept.isEmpty())
        return {};
    const Point heading =
        kept.size() >= 2 ? headingOf(kept.at(kept.size() - 2), kept.last()) : Point();
    return gridLaid(obstacles, kept,
                    {GridStart{kept.last(), kept.mid(0, kept.size() - 1), heading}}, to);
}

QList<QList<Point>> waysOn(const QList<Point> &kept, const Point &to)
{
    QList<QList<Point>> ways;
    if (kept.isEmpty())
        return ways;
    for (const QList<Point> &way : routesBetween(kept.last(), to, false, true))
        ways.append(straightened(kept.mid(0, kept.size() - 1) + way));
    return ways;
}

// A wire from 'from' to 'to': gridLaid() when it finds a way, else the
// least bad of routesBetween() with the ways aside.
QList<Point> laidBetween(const Point &from, const Point &to, bool upright,
                         const Obstacles &obstacles)
{
    const QList<Point> laid = gridLaid(obstacles, {}, {GridStart{from, {}, Point()}}, to);
    if (!laid.isEmpty())
        return laid;
    return bestWire(routesBetween(from, to, upright, true), obstacles);
}

} // namespace wiring

} // namespace ppcb
