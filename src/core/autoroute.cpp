#include "autoroute.h"

#include "boardcopper.h"
#include "coppershape.h"
#include "gridroute.h"
#include "paint.h"
#include "ratsnest.h"
#include "routecosts.h"
#include "trackedit.h"

#include <QHash>
#include <QLineF>
#include <QPainterPath>
#include <QPolygonF>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <vector>

namespace ppcb {

namespace {

// What a way costs besides its steps and bends (routecosts.h): a straight
// piece across the grain of its side (upright on the top, level on the
// bottom), and a via, dear enough that a way on one side is taken while it
// is not much longer. Counted on the coarsest grid too, what is not a step
// (a via, a link, a change of width, a wire under a part) as bends are
// (Router::scaled()).
const int ACROSS_GRAIN_COST = 4;
// What a step on the top costs besides, when the bottom is preferred
// (Project::routePreferBottom): a step there costs three on the bottom.
const int PREFER_BOTTOM_TOP_COST = 2 * STRAIGHT_COST;
const int VIA_COST = 60 * STRAIGHT_COST;
// A wire link, on a board with copper on one side: looked for only when a
// track finds no way, or goes round further than a link costs (detoured()),
// then as dear as this many steps; of a bare link's shape (bareLinkShape()).
const int LINK_COST = 40 * STRAIGHT_COST;
// What a bare link adds when its wire passes under a part, which it may do
// under a raised one: as dear as a way round of this many steps.
const int UNDER_PART_COST = 20 * STRAIGHT_COST;
// An insulated link, any way and length up to this, when neither a track nor
// a bare link finds a way, dearer than a bare one; it lands within this many
// millimetres of what it goes to.
const int SOFT_COST = 80 * STRAIGHT_COST;
const Coord SOFT_LONGEST = 150 * NM_PER_MM;
const double SOFT_LANDING_MM = 8.0;

// True when the track 'path' goes round: longer than the shortest way
// between its ends, in eight directions, by more than a wire link costs,
// 'linkCost'.
// The search then looks again with links, and takes the track still when
// it is the cheaper.
bool detoured(const QList<GridNode> &path, int linkCost)
{
    if (path.size() < 2)
        return false;
    int length = 0;
    for (int i = 1; i < path.size(); ++i) {
        const bool slanted = path.at(i).column != path.at(i - 1).column
                             && path.at(i).row != path.at(i - 1).row;
        length += slanted ? DIAGONAL_COST : STRAIGHT_COST;
    }
    const int dx = std::abs(path.last().column - path.first().column);
    const int dy = std::abs(path.last().row - path.first().row);
    const int shortest =
        std::min(dx, dy) * DIAGONAL_COST + (std::max(dx, dy) - std::min(dx, dy)) * STRAIGHT_COST;
    return length - shortest > linkCost;
}
// A track narrowed where it does not pass (neckWidths()): what each change
// of width costs, and what each step of it adds for each width narrower it
// is, so that it narrows only for a short piece, sooner than going round.
const int NECK_CHANGE_COST = 5 * STRAIGHT_COST;
const int NECK_STEP_COST = STRAIGHT_COST;
// The room around what is on a board without an outline.
const Coord NO_OUTLINE_MARGIN = 5 * NM_PER_MM;

// What lies at a node of the grid: no copper's room, the room of the copper
// of one net (its index), or of more than one, or of what no net may touch.
constexpr int FREE = -1;
constexpr int BLOCKED = -2;

// The steps forward from a node: to the right, down and to the right, down,
// down and to the left; a step the other way is the one forward from where
// it ends.
constexpr int FORWARD = 4;
constexpr int FORWARD_COLUMN[FORWARD] = {1, 1, 0, -1};
constexpr int FORWARD_ROW[FORWARD] = {0, 1, 1, 1};

Coord floorTo(Coord value, Coord step)
{
    const Coord whole = value / step;
    return (value % step != 0 && value < 0 ? whole - 1 : whole) * step;
}

// The nodes the tracks may go through, on every layer, and what lies there
// for a track of each width the board's tracks are laid in: a level of the
// grid for each half width in 'halfWidths', in millimetres, so that a thin
// track passes where a wide one does not.
class RouteGrid
{
public:
    RouteGrid(const Point &origin, Coord step, int columns, int rows, int layers,
              const QList<double> &halfWidths)
        : m_origin(origin)
        , m_step(step)
        , m_columns(columns)
        , m_rows(rows)
        , m_layers(layers)
        , m_halfWidths(halfWidths)
        , m_occupants(std::size_t(columns) * rows * layers * halfWidths.size(), FREE)
        , m_near(std::size_t(columns) * rows * layers * halfWidths.size(), FREE)
        , m_steps(std::size_t(columns) * rows * layers * halfWidths.size() * FORWARD, FREE)
    {
    }

    int columns() const { return m_columns; }
    int rows() const { return m_rows; }
    int layers() const { return m_layers; }
    int levels() const { return int(m_halfWidths.size()); }
    // The half width of the tracks of 'level', in millimetres.
    double halfWidth(int level) const { return m_halfWidths.at(level); }

    bool contains(const GridNode &node) const
    {
        return node.column >= 0 && node.column < m_columns && node.row >= 0 && node.row < m_rows
               && node.layer >= 0 && node.layer < m_layers;
    }
    qint64 key(const GridNode &node) const
    {
        return (qint64(node.layer) * m_rows + node.row) * m_columns + node.column;
    }
    Point point(const GridNode &node) const
    {
        return m_origin + Point{node.column * m_step, node.row * m_step};
    }
    // The node nearest to 'at' on 'layer', on the grid or not.
    GridNode nearest(const Point &at, int layer) const
    {
        const auto along = [this](Coord from, Coord to) {
            return int(std::llround(double(to - from) / double(m_step)));
        };
        return GridNode{along(m_origin.x, at.x), along(m_origin.y, at.y), layer};
    }

    // A track of the net 'net' (or BLOCKED), of the width of 'level', may go
    // through 'node'.
    bool usable(const GridNode &node, int net, int level) const
    {
        if (!contains(node))
            return false;
        const int occupant = m_occupants[index(node, level)];
        return occupant == FREE || occupant == net;
    }

    // A track of the net 'net', of the width of 'level', may go along the
    // step from 'a' to the node 'b' beside it on its layer: between them, not
    // only at them, it keeps the room of what is near.
    bool passable(const GridNode &a, const GridNode &b, int net, int level) const
    {
        const bool back = b.row < a.row || (b.row == a.row && b.column < a.column);
        const GridNode &from = back ? b : a;
        const GridNode &to = back ? a : b;
        const int column = to.column - from.column;
        const int direction = to.row == from.row ? 0 : column == 1 ? 1 : column == 0 ? 2 : 3;
        const int occupant = m_steps[stepIndex(from, direction, level)];
        return occupant == FREE || occupant == net;
    }

    // The steps on the nodes of the columns 'columnFrom' to 'columnTo' and
    // the rows 'rowFrom' to 'rowTo', and those leaving them, whose two ends
    // keep a track of a level as far from something as it asks, 'room'
    // (level), their nodes 'apart' (column, row) from it (a node out of the
    // rectangle as far as can be), but whose line comes nearer, 'exact'
    // (from, to), as a step passes by a corner between two nodes: 'take'
    // (node, direction, level) for each. The line is measured only where
    // its ends are near enough for it to be.
    template <typename Apart, typename Room, typename Exact, typename Take>
    void forStepsTooNear(int columnFrom, int columnTo, int rowFrom, int rowTo, const Apart &apart,
                         const Room &room, const Exact &exact, const Take &take) const
    {
        const double step = nmToMm(m_step);
        for (int row = std::max(rowFrom - 1, 0); row <= std::min(rowTo, m_rows - 1); ++row) {
            for (int column = std::max(columnFrom - 1, 0);
                 column <= std::min(columnTo + 1, m_columns - 1); ++column) {
                for (int direction = 0; direction < FORWARD; ++direction) {
                    const int toColumn = column + FORWARD_COLUMN[direction];
                    const int toRow = row + FORWARD_ROW[direction];
                    if (toColumn < 0 || toColumn >= m_columns || toRow >= m_rows)
                        continue;
                    const double nearer =
                        std::min(apart(column, row), apart(toColumn, toRow));
                    const double half = (direction % 2 == 1 ? std::sqrt(2.0) : 1.0) * step / 2;
                    double line = -1;
                    for (int level = 0; level < levels(); ++level) {
                        const double wanted = room(level);
                        // An end in the room keeps the track off already;
                        // both far enough keep the whole line off.
                        if (nearer < wanted
                            || nearer * nearer >= wanted * wanted + half * half)
                            continue;
                        if (line < 0)
                            line = exact(QPointF(column * step, row * step),
                                         QPointF(toColumn * step, toRow * step));
                        if (line < wanted)
                            take(column, row, direction, level);
                    }
                }
            }
        }
    }

    // A track of the net 'net', of the width of 'level', through 'node'
    // comes nearer to copper of another net than it need, though it may.
    bool crowded(const GridNode &node, int net, int level) const
    {
        const int near = m_near[index(node, level)];
        return near != FREE && near != net;
    }

    // The room of copper of 'net' (or of what no net may touch, BLOCKED) on
    // 'layer', for a track of each level: the nodes nearer than 'reach'
    // millimetres and the track's half width to the copper 'shape', and
    // those nearer than that and SOFT_ROOM_MM, which are crowded.
    void mark(int layer, const CopperShape &shape, double reach, int net)
    {
        reach += shape.radius;
        const double soft = reach + m_halfWidths.last() + SOFT_ROOM_MM;
        const double step = nmToMm(m_step);
        const QPointF origin = toMm(m_origin);
        // The nodes of the rectangle round the core, on the grid.
        const QRectF core = shape.core.boundingRect();
        const auto low = [step](double from, double start, double around) {
            return std::max(0, int(std::floor((from - around - start) / step)));
        };
        const auto high = [step](double to, double start, int count, double around) {
            return std::min(count - 1, int(std::ceil((to + around - start) / step)));
        };
        const int columnFrom = low(core.left(), origin.x(), soft);
        const int columnTo = high(core.right(), origin.x(), m_columns, soft);
        const int rowFrom = low(core.top(), origin.y(), soft);
        const int rowTo = high(core.bottom(), origin.y(), m_rows, soft);
        const auto take = [net](int &occupant) {
            occupant = net == BLOCKED || (occupant != FREE && occupant != net) ? BLOCKED : net;
        };
        const int width = std::max(columnTo - columnFrom + 1, 0);
        std::vector<double> aparts(std::size_t(width) * std::max(rowTo - rowFrom + 1, 0));
        for (int row = rowFrom; row <= rowTo; ++row) {
            for (int column = columnFrom; column <= columnTo; ++column) {
                const QPointF at = origin + QPointF(column * step, row * step);
                const double apart = coreDistance(shape, at);
                aparts[std::size_t(row - rowFrom) * width + (column - columnFrom)] = apart;
                for (int level = 0; level < levels(); ++level) {
                    const double room = reach + m_halfWidths.at(level);
                    const std::size_t at = index(GridNode{column, row, layer}, level);
                    if (apart < room + SOFT_ROOM_MM)
                        take(m_near[at]);
                    if (apart < room)
                        take(m_occupants[at]);
                }
            }
        }
        // The steps between nodes that keep the room, past a corner of it.
        forStepsTooNear(
            columnFrom, columnTo, rowFrom, rowTo,
            [&](int column, int row) {
                if (column < columnFrom || column > columnTo || row < rowFrom || row > rowTo)
                    return std::numeric_limits<double>::max();
                return aparts[std::size_t(row - rowFrom) * width + (column - columnFrom)];
            },
            [this, reach](int level) { return reach + m_halfWidths.at(level); },
            [&](const QPointF &from, const QPointF &to) {
                return copperNearest(CopperShape::line(origin + from, origin + to, 0), shape)
                    .length();
            },
            [&](int column, int row, int direction, int level) {
                take(m_steps[stepIndex(GridNode{column, row, layer}, direction, level)]);
            });
    }
    // No track of 'level' may go through 'node'.
    void block(const GridNode &node, int level) { m_occupants[index(node, level)] = BLOCKED; }
    // Nor along the step 'direction' (FORWARD) from it.
    void blockStep(const GridNode &node, int direction, int level)
    {
        m_steps[stepIndex(node, direction, level)] = BLOCKED;
    }
    // The same on every layer.
    void markAll(const GridNode &node, int level)
    {
        for (int layer = 0; layer < m_layers; ++layer)
            block(GridNode{node.column, node.row, layer}, level);
    }

private:
    std::size_t index(const GridNode &node, int level) const
    {
        return std::size_t(key(node)) * m_halfWidths.size() + std::size_t(level);
    }
    std::size_t stepIndex(const GridNode &node, int direction, int level) const
    {
        return index(node, level) * FORWARD + std::size_t(direction);
    }

    Point m_origin;
    Coord m_step;
    int m_columns;
    int m_rows;
    int m_layers;
    // Of the tracks of each level, from the thinnest.
    QList<double> m_halfWidths;
    std::vector<int> m_occupants;
    // The same for the soft room round copper.
    std::vector<int> m_near;
    // The same for each step forward from a node (FORWARD), where the line
    // of the step comes nearer than its two ends.
    std::vector<int> m_steps;
};

// The narrower widths a track of 'netClass' (null for none), 'width' wide,
// may take for a short piece where it does not pass, from the nearest: the
// widths of the rules narrower than it; none for the power class when the
// default class is another.
QList<Coord> neckWidths(const Project &project, const NetClass *netClass, Coord width)
{
    if (netClass != nullptr && netClass->name == project.powerClass
        && project.powerClass != project.defaultClass)
        return {};
    QList<Coord> widths;
    for (const Coord narrower : project.rules.trackWidths) {
        if (narrower < width)
            widths.append(narrower);
    }
    std::sort(widths.begin(), widths.end(), std::greater<Coord>());
    return widths;
}

QString lineKey(const RatsnestLine &line)
{
    return QStringLiteral("%1 %2 %3 %4 %5")
        .arg(line.net)
        .arg(line.from.x)
        .arg(line.from.y)
        .arg(line.to.x)
        .arg(line.to.y);
}

class Router
{
public:
    // Wire links go where a track cannot, on the boards 'links' allows.
    // 'keepGoing', when set, is asked as a search goes on
    // (GridRouteRules::keepGoing): false stops it, the line finding no way.
    // 'fills', when given, stand for those of the board of 'design'.
    Router(const Design &design, WireLinks links, const std::function<bool()> &keepGoing = {},
           const std::optional<QList<ZoneFill>> &fills = {})
        : m_design(design)
        , m_classes(design)
        , m_board(design.board)
        , m_links(links == WireLinks::Any
                  || (links == WireLinks::OneSide && design.board.copper != CopperSides::Both))
        , m_keepGoing(keepGoing)
    {
        const Rules &rules = design.project.rules;
        QList<Coord> widths{rules.defaultTrackWidth};
        widths.append(neckWidths(design.project, nullptr, rules.defaultTrackWidth));
        Coord clearance = rules.clearance;
        widths.append(rules.viaSize);
        for (const NetClass &netClass : design.project.netClasses) {
            widths.append(netClass.trackWidth);
            widths.append(neckWidths(design.project, &netClass, netClass.trackWidth));
            widths.append(netClass.viaSize);
            clearance = std::max(clearance, netClass.clearance);
        }
        // A level of the grid for each width a track is laid in and each
        // size of a via, from the thinnest; the widest clearance kept from
        // everything.
        std::sort(widths.begin(), widths.end());
        widths.erase(std::unique(widths.begin(), widths.end()), widths.end());
        m_widths = widths;
        m_room = nmToMm(clearance);
        m_edgeRoom = nmToMm(rules.edgeClearance);
        m_outline = boardEdgePath(m_board);
        m_edgeLines = boardEdgeLines(m_board);
        m_fills = fills ? *fills : zoneFills(design);
        buildGrid();
    }

    Board board() const { return m_board; }
    // The fills of the copper areas of the board as laid so far: what they
    // join needs no track, and a line to one of them (RatsnestLine::area)
    // ends anywhere in its piece.
    const QList<ZoneFill> &fills() const { return m_fills; }
    // The step of the grid tracks are laid on.
    Coord step() const { return m_step; }
    // What is not a step, 'cost' on the grid of ROUTE_STEP_MAX, on this
    // grid: as dear in millimetres.
    int scaled(int cost) const { return scaledRouteCost(cost, m_step); }

    // The board's outline holds the point, or there is no outline.
    bool onBoard(const Point &at) const
    {
        return m_board.outline.isEmpty() || m_outline.contains(toMm(at));
    }

    // The level of the grid for tracks 'width' wide, or for vias of that
    // size: the widest for a width there is no level for.
    int levelOf(Coord width) const
    {
        const int level = int(m_widths.indexOf(width));
        return level >= 0 ? level : int(m_widths.size()) - 1;
    }

    // Lays a track for 'line'; false when none is found, and when it was
    // laid before: copper is never taken away from a router, so a line that
    // comes back was not joined by what was laid, and laying it again would
    // not join it either.
    bool route(const RatsnestLine &line);

private:
    // The piece of the fills an end of a line to an area lies on: of the net
    // 'net', holding the corner 'corner' or having it for a corner. Its
    // number among all the pieces of the fills, in their order; -1 for none.
    int areaPiece(const Point &corner, const QString &net) const
    {
        constexpr double SAME_CORNER = 0.001;
        const QPointF at = toMm(corner);
        int number = -1;
        for (const ZoneFill &fill : m_fills) {
            for (const FillPiece &piece : fill.pieces) {
                ++number;
                if (fill.net != net)
                    continue;
                const bool corner =
                    std::any_of(piece.outer.cbegin(), piece.outer.cend(), [&at](const QPointF &p) {
                        return QLineF(p, at).length() < SAME_CORNER;
                    });
                if (corner || piece.contains(at))
                    return number;
            }
        }
        return -1;
    }

    // The layer of 'side', -1 when the board has no copper there.
    int layerOf(BoardSide side) const
    {
        if (m_grid->layers() == 2)
            return side == BoardSide::Top ? 0 : 1;
        return side == m_singleSide ? 0 : -1;
    }
    BoardSide sideOf(int layer) const
    {
        if (m_grid->layers() == 2)
            return layer == 0 ? BoardSide::Top : BoardSide::Bottom;
        return m_singleSide;
    }
    int netIndex(const QString &net)
    {
        if (net.isEmpty())
            return BLOCKED;
        const auto found = m_nets.constFind(net);
        if (found != m_nets.constEnd())
            return *found;
        const int index = int(m_nets.size());
        m_nets.insert(net, index);
        return index;
    }
    void markTrack(const Track &track)
    {
        const int layer = layerOf(track.side);
        if (layer >= 0)
            m_grid->mark(layer,
                         CopperShape::line(toMm(track.from), toMm(track.to),
                                           nmToMm(track.width) / 2),
                         m_room, netIndex(track.net));
    }
    void markVia(const Via &via)
    {
        for (int layer = 0; layer < m_grid->layers(); ++layer)
            m_grid->mark(layer, CopperShape::round(via.at, via.size),
                         m_room, netIndex(via.net));
    }
    void markLink(const WireLink &link)
    {
        for (const Point &end : {link.from, link.to}) {
            for (int layer = 0; layer < m_grid->layers(); ++layer)
                m_grid->mark(layer, CopperShape::round(end, link.size),
                             m_room, netIndex(link.net));
        }
    }
    void buildGrid();
    // The copper 'piece' of 'net' on 'side' keeps the room the rules ask from
    // the copper of other nets, the holes, the edge of the board and the
    // keep-out areas, or comes no nearer to them than 'own', the copper of
    // its net it joins, does already. 'pads' are those of the board, the
    // pads of its wire links among them (padPoints()).
    bool keepsRoom(const CopperShape &piece, BoardSide side, const QString &net,
                   const CopperShape &own, const QList<PadPoint> &pads) const;

    const Design &m_design;
    // The classes of the nets, for the clearance between two of them.
    TrackClasses m_classes;
    Board m_board;
    Coord m_step = 1;
    // Wire links may be laid on this board.
    bool m_links = true;
    std::function<bool()> m_keepGoing;
    // The widths of the levels of the grid (RouteGrid), from the thinnest:
    // of tracks, and the sizes of vias.
    QList<Coord> m_widths;
    // The clearance kept from copper and holes beyond a track's half width,
    // and from the edge of the board, in millimetres.
    double m_room = 0;
    double m_edgeRoom = 0;
    // The edge of the board, its slots in it (boardEdgePath()), and its lines.
    QPainterPath m_outline;
    QList<QPolygonF> m_edgeLines;
    QList<ZoneFill> m_fills;
    BoardSide m_singleSide = BoardSide::Top;
    std::optional<RouteGrid> m_grid;
    QHash<QString, int> m_nets;
    // The lines laid, by lineKey().
    QSet<QString> m_laid;
};

void Router::buildGrid()
{
    const Library &library = m_design.library;
    QRectF bounds = m_board.outline.isEmpty() ? boardBounds(m_board, library)
                                              : m_outline.boundingRect();
    if (m_board.outline.isEmpty()) {
        const double margin = nmToMm(NO_OUTLINE_MARGIN);
        bounds.adjust(-margin, -margin, margin, margin);
    }
    const int layers = m_board.copper == CopperSides::Both ? 2 : 1;
    const Coord step = routeStep(m_design.project, bounds, layers * int(m_widths.size()));
    m_step = step;
    const Point origin{floorTo(mmToNm(bounds.left()), step), floorTo(mmToNm(bounds.top()), step)};
    const int columns = int((mmToNm(bounds.right()) - origin.x) / step) + 2;
    const int rows = int((mmToNm(bounds.bottom()) - origin.y) / step) + 2;
    m_singleSide = m_board.copper == CopperSides::Bottom ? BoardSide::Bottom : BoardSide::Top;
    QList<double> halfWidths;
    for (const Coord width : std::as_const(m_widths))
        halfWidths.append(nmToMm(width) / 2);
    m_grid.emplace(origin, step, columns, rows, layers, halfWidths);

    // Off the board, or too near its edge or a slot's for a track of a level,
    // at a node or between two.
    const QPointF gridOrigin = toMm(origin);
    if (!m_board.outline.isEmpty()) {
        std::vector<double> aparts(std::size_t(columns) * rows);
        for (int row = 0; row < rows; ++row) {
            for (int column = 0; column < columns; ++column) {
                const GridNode node{column, row, 0};
                const QPointF at = toMm(m_grid->point(node));
                double apart = m_outline.contains(at) ? std::numeric_limits<double>::max() : -1;
                for (const QPolygonF &edge : std::as_const(m_edgeLines)) {
                    for (int i = 0; apart >= 0 && i + 1 < edge.size(); ++i)
                        apart = std::min(
                            apart,
                            QLineF(nearestOnPiece(edge.at(i), edge.at(i + 1), at), at).length());
                }
                aparts[std::size_t(row) * columns + column] = apart;
                for (int level = 0; level < m_grid->levels(); ++level) {
                    if (apart < m_grid->halfWidth(level) + m_edgeRoom)
                        m_grid->markAll(node, level);
                }
            }
        }
        m_grid->forStepsTooNear(
            0, columns - 1, 0, rows - 1,
            [&](int column, int row) { return aparts[std::size_t(row) * columns + column]; },
            [this](int level) { return m_grid->halfWidth(level) + m_edgeRoom; },
            [&](const QPointF &from, const QPointF &to) {
                double nearest = std::numeric_limits<double>::max();
                for (const QPolygonF &edge : std::as_const(m_edgeLines)) {
                    for (int i = 0; i + 1 < edge.size(); ++i)
                        nearest = std::min(nearest, piecesNearest(gridOrigin + from,
                                                                  gridOrigin + to, edge.at(i),
                                                                  edge.at(i + 1))
                                                        .length());
                }
                return nearest;
            },
            [this](int column, int row, int direction, int level) {
                for (int layer = 0; layer < m_grid->layers(); ++layer)
                    m_grid->blockStep(GridNode{column, row, layer}, direction, level);
            });
    }
    // The copper there is, and the holes.
    for (const PadPoint &pad : padPoints(m_board, library)) {
        for (const BoardSide side : {BoardSide::Top, BoardSide::Bottom}) {
            const int layer = layerOf(side);
            if (layer >= 0 && pad.on(side))
                m_grid->mark(layer, pad.copper, m_room, netIndex(pad.net));
        }
    }
    for (const MountingHole &hole : m_board.holes) {
        for (const BoardSide side : {BoardSide::Top, BoardSide::Bottom}) {
            const int layer = layerOf(side);
            if (layer >= 0 && !(hole.ring > 0 && holePadOn(m_board, hole, side)))
                m_grid->mark(layer,
                             CopperShape::round(hole.at,
                                                drilledDiameter(hole.drill, m_design.project.rules)),
                             m_room, BLOCKED);
        }
    }
    for (const Track &track : m_board.tracks)
        markTrack(track);
    for (const Via &via : m_board.vias)
        markVia(via);
    // The keep-out areas, on their sides, and as near them as the half width
    // of a track of a level; a via needs both sides clear (layerCost).
    const double widest = m_grid->halfWidth(m_grid->levels() - 1);
    for (const Zone &zone : m_board.zones) {
        if (zone.kind != ZoneKind::KeepOut)
            continue;
        const QPolygonF area = toPolygon(zone.points);
        const QRectF around = area.boundingRect().adjusted(-widest, -widest, widest, widest);
        const GridNode low = m_grid->nearest(Point{mmToNm(around.left()), mmToNm(around.top())}, 0);
        const GridNode high =
            m_grid->nearest(Point{mmToNm(around.right()), mmToNm(around.bottom())}, 0);
        const int rowFrom = std::max(low.row, 0);
        const int rowTo = std::min(high.row, rows - 1);
        const int columnFrom = std::max(low.column, 0);
        const int columnTo = std::min(high.column, columns - 1);
        const int width = std::max(columnTo - columnFrom + 1, 0);
        std::vector<double> aparts(std::size_t(width) * std::max(rowTo - rowFrom + 1, 0));
        for (int row = rowFrom; row <= rowTo; ++row) {
            for (int column = columnFrom; column <= columnTo; ++column) {
                const QPointF at = toMm(m_grid->point(GridNode{column, row, 0}));
                double apart = area.containsPoint(at, Qt::OddEvenFill)
                                   ? -1
                                   : std::numeric_limits<double>::max();
                for (int i = 0; apart >= 0 && i < area.size(); ++i) {
                    const QPointF &a = area.at(i);
                    const QPointF &b = area.at((i + 1) % area.size());
                    apart = std::min(apart, QLineF(nearestOnPiece(a, b, at), at).length());
                }
                aparts[std::size_t(row - rowFrom) * width + (column - columnFrom)] = apart;
                for (int level = 0; level < m_grid->levels(); ++level) {
                    if (apart >= m_grid->halfWidth(level))
                        continue;
                    for (const BoardSide side : {BoardSide::Top, BoardSide::Bottom}) {
                        const int layer = layerOf(side);
                        if (layer >= 0 && copperOn(zone.sides, side))
                            m_grid->block(GridNode{column, row, layer}, level);
                    }
                }
            }
        }
        m_grid->forStepsTooNear(
            columnFrom, columnTo, rowFrom, rowTo,
            [&](int column, int row) {
                if (column < columnFrom || column > columnTo || row < rowFrom || row > rowTo)
                    return std::numeric_limits<double>::max();
                return aparts[std::size_t(row - rowFrom) * width + (column - columnFrom)];
            },
            [this](int level) { return m_grid->halfWidth(level); },
            [&](const QPointF &from, const QPointF &to) {
                double nearest = std::numeric_limits<double>::max();
                for (int i = 0; i < area.size(); ++i)
                    nearest = std::min(nearest, piecesNearest(gridOrigin + from, gridOrigin + to,
                                                              area.at(i),
                                                              area.at((i + 1) % area.size()))
                                                    .length());
                return nearest;
            },
            [&](int column, int row, int direction, int level) {
                for (const BoardSide side : {BoardSide::Top, BoardSide::Bottom}) {
                    const int layer = layerOf(side);
                    if (layer >= 0 && copperOn(zone.sides, side))
                        m_grid->blockStep(GridNode{column, row, layer}, direction, level);
                }
            });
    }
}

bool Router::keepsRoom(const CopperShape &piece, BoardSide side, const QString &net,
                       const CopperShape &own, const QList<PadPoint> &pads) const
{
    // Two gaps this much apart, in millimetres, are the same.
    constexpr double SAME_GAP = 1e-6;
    const auto clear = [&piece, &own](const CopperShape &other, double room) {
        const double apart = copperApart(piece, other) + SAME_GAP;
        return apart >= room || apart >= copperApart(own, other);
    };
    const auto clearOfNet = [&](const CopperShape &other, const QString &otherNet) {
        return clear(other, nmToMm(m_classes.clearanceBetween(net, otherNet)));
    };
    for (const PadPoint &pad : pads) {
        if (pad.on(side) && pad.net != net && !clearOfNet(pad.copper, pad.net))
            return false;
    }
    for (const Track &track : m_board.tracks) {
        if (track.side == side && track.net != net
            && !clearOfNet(CopperShape::line(toMm(track.from), toMm(track.to),
                                             nmToMm(track.width) / 2),
                           track.net))
            return false;
    }
    for (const Via &via : m_board.vias) {
        if (via.net != net && !clearOfNet(CopperShape::round(via.at, via.size), via.net))
            return false;
    }
    const Rules &rules = m_design.project.rules;
    for (const MountingHole &hole : m_board.holes) {
        if (!(hole.ring > 0 && holePadOn(m_board, hole, side))
            && !clear(CopperShape::round(hole.at, drilledDiameter(hole.drill, rules)),
                      nmToMm(rules.clearance)))
            return false;
    }
    for (const QPolygonF &edge : m_edgeLines) {
        for (int i = 0; i + 1 < edge.size(); ++i) {
            if (!clear(CopperShape::line(edge.at(i), edge.at(i + 1), 0), m_edgeRoom))
                return false;
        }
    }
    for (const Zone &zone : m_board.zones) {
        if (zone.kind == ZoneKind::KeepOut && copperOn(zone.sides, side)
            && copperInArea(toPolygon(zone.points), piece)
            && !copperInArea(toPolygon(zone.points), own))
            return false;
    }
    return true;
}

bool Router::route(const RatsnestLine &line)
{
    if (m_laid.contains(lineKey(line)))
        return false;
    const Library &library = m_design.library;
    // The tracks of the class of the net and the narrower ones they may
    // take (neckWidths()), and the levels of the grid for them.
    // A connection of a group of pins is laid in the group's class.
    const NetClass *netClass = trackClass(m_design, line.net, line.netClass);
    const Rules &boardRules = m_design.project.rules;
    QList<Coord> widths{netClass != nullptr ? netClass->trackWidth
                                            : boardRules.defaultTrackWidth};
    widths.append(neckWidths(m_design.project, netClass, widths.first()));
    QList<int> levels;
    for (const Coord width : std::as_const(widths))
        levels.append(levelOf(width));
    const Coord viaSize = netClass != nullptr ? netClass->viaSize : boardRules.viaSize;
    const int viaLevel = levelOf(viaSize);
    // The copper the way may start from and end on. A connection of a group
    // of pins counts only the tracks and the vias as big as its own, so that
    // it goes on neither from a thinner track of the net nor from a pad only
    // a thinner track joins: what it carries does not pass through one.
    const bool ofGroup = !line.netClass.isEmpty();
    const Board wide =
        ofGroup ? copperAsWide(m_board, library, widths.first(), viaSize) : Board();
    const Board &joining = ofGroup ? wide : m_board;
    const QList<NetPad> pads = netPads(joining, library);
    // Joined by the fills too, as the ratsnest has it. A group of pins has its
    // own rule there, for pads alone: a way that ends in a fill beside them
    // does not count for it.
    const QList<ZoneFill> joiningFills = ofGroup ? QList<ZoneFill>() : m_fills;
    const QList<int> groups = copperRoots(joining, pads, joiningFills);
    const int firstPiece =
        int(pads.size()) + int(joining.tracks.size()) + int(joining.vias.size());
    const auto padAt = [&pads, &line](const Point &at) {
        for (int i = 0; i < pads.size(); ++i) {
            if (pads.at(i).at == at && pads.at(i).net == line.net)
                return i;
        }
        return -1;
    };
    // The group of an end of the line: of a pad, or of a piece of an area,
    // which 'to' of a line to one is, and 'from' of one between two pieces.
    const auto groupAt = [&](const Point &at, bool onArea) {
        const int pad = onArea ? -1 : padAt(at);
        if (pad >= 0)
            return groups.at(pad);
        const int piece = line.area && !ofGroup ? areaPiece(at, line.net) : -1;
        return piece >= 0 ? groups.at(firstPiece + piece) : -1;
    };
    const int fromGroup = groupAt(line.from, false);
    const int toGroup = groupAt(line.to, line.area);
    // Joined already, there is nothing to lay.
    if (fromGroup < 0 || toGroup < 0 || fromGroup == toGroup)
        return false;
    const int net = netIndex(line.net);

    // The copper of the two groups the line joins: the way may start from
    // and end on any of it, the pads, the vias and the tracks laid, where a
    // track there comes no nearer to anything than it may or than that copper
    // is (ownOpen()), so a connection goes on from a track there instead of
    // running beside it. Each node is tied to the point of copper it stands
    // for, the middle of a pad, or itself on a track, and to that copper.
    struct OwnCopper
    {
        Point at;
        CopperShape shape;
    };
    const QList<PadPoint> padsThere = padPoints(m_board, library);
    QList<GridNode> starts;
    QList<GridNode> goals;
    QHash<qint64, OwnCopper> own;
    const auto take = [&](int group, const Point &at, int layer, const Point &copper,
                          const CopperShape &shape) {
        if (layer < 0 || (group != fromGroup && group != toGroup))
            return;
        const GridNode node = m_grid->nearest(at, layer);
        if (!m_grid->contains(node) || own.contains(m_grid->key(node)))
            return;
        (group == fromGroup ? starts : goals).append(node);
        own.insert(m_grid->key(node), OwnCopper{copper, shape});
    };
    // The copper of a pad, of its net and at its point.
    const auto shapeOfPad = [&padsThere](const NetPad &pad) {
        for (const PadPoint &there : padsThere) {
            if (there.at == pad.at && there.net == pad.net)
                return there.copper;
        }
        return CopperShape::round(pad.at, std::min(pad.sizeX, pad.sizeY));
    };
    for (int i = 0; i < pads.size(); ++i) {
        const NetPad &pad = pads.at(i);
        for (const BoardSide side : {BoardSide::Top, BoardSide::Bottom}) {
            if (side == BoardSide::Top ? pad.top : pad.bottom)
                take(groups.at(i), pad.at, layerOf(side), pad.at, shapeOfPad(pad));
        }
    }
    const int trackCount = int(joining.tracks.size());
    for (int t = 0; t < trackCount; ++t) {
        const Track &track = joining.tracks.at(t);
        const int group = groups.at(pads.size() + t);
        const int layer = layerOf(track.side);
        // Every node along a track on the grid, else its ends.
        const Point way = track.to - track.from;
        const Coord length = std::max(std::llabs(way.x), std::llabs(way.y));
        const bool onGrid = (way.x == 0 || way.y == 0 || std::llabs(way.x) == std::llabs(way.y))
                            && length % m_step == 0
                            && m_grid->point(m_grid->nearest(track.from, 0)) == track.from;
        const Coord count = onGrid && length > 0 ? length / m_step : 1;
        for (Coord k = 0; k <= count; ++k) {
            const Point at{track.from.x + way.x / count * k, track.from.y + way.y / count * k};
            take(group, at, layer, onGrid ? m_grid->point(m_grid->nearest(at, layer)) : at,
                 CopperShape::line(toMm(track.from), toMm(track.to), nmToMm(track.width) / 2));
        }
    }
    for (int v = 0; v < joining.vias.size(); ++v) {
        const int group = groups.at(pads.size() + trackCount + v);
        const Via &via = joining.vias.at(v);
        for (int layer = 0; layer < m_grid->layers(); ++layer)
            take(group, via.at, layer, via.at, CopperShape::round(via.at, via.size));
    }
    // The fills joined to the two groups are such copper too, at every node
    // in them: a way on their side comes in at an edge, one by a via or a
    // link anywhere. The nodes of their edges go with the copper above; those
    // inside, thousands in a large area, are kept apart.
    struct AreaNodes
    {
        QList<GridNode> edge;
        QList<GridNode> inside;
    };
    AreaNodes startArea;
    AreaNodes goalArea;
    const auto addArea = [&](const FillPiece &piece, int layer, AreaNodes &nodes) {
        const QRectF bounds = piece.outer.boundingRect();
        GridNode low =
            m_grid->nearest(Point{mmToNm(bounds.left()), mmToNm(bounds.top())}, layer);
        GridNode high =
            m_grid->nearest(Point{mmToNm(bounds.right()), mmToNm(bounds.bottom())}, layer);
        low.column = std::max(low.column, 0);
        low.row = std::max(low.row, 0);
        high.column = std::min(high.column, m_grid->columns() - 1);
        high.row = std::min(high.row, m_grid->rows() - 1);
        if (low.column > high.column || low.row > high.row)
            return;
        std::vector<double> xs;
        for (int column = low.column; column <= high.column; ++column)
            xs.push_back(nmToMm(m_grid->point(GridNode{column, low.row, layer}).x));
        std::vector<std::vector<char>> inside;
        for (int row = low.row; row <= high.row; ++row)
            inside.push_back(
                piece.containsRow(nmToMm(m_grid->point(GridNode{low.column, row, layer}).y), xs));
        const auto isInside = [&](int column, int row) {
            return column >= low.column && column <= high.column && row >= low.row
                   && row <= high.row
                   && inside[std::size_t(row - low.row)][std::size_t(column - low.column)] != 0;
        };
        for (int row = low.row; row <= high.row; ++row) {
            for (int column = low.column; column <= high.column; ++column) {
                if (!isInside(column, row))
                    continue;
                bool edge = false;
                for (int dr = -1; dr <= 1 && !edge; ++dr) {
                    for (int dc = -1; dc <= 1 && !edge; ++dc)
                        edge = !isInside(column + dc, row + dr);
                }
                (edge ? nodes.edge : nodes.inside).append(GridNode{column, row, layer});
            }
        }
    };
    int pieceGroup = firstPiece;
    for (const ZoneFill &fill : joiningFills) {
        for (const FillPiece &piece : fill.pieces) {
            const int group = groups.at(pieceGroup++);
            const int layer = layerOf(fill.side);
            if (fill.net == line.net && layer >= 0 && (group == fromGroup || group == toGroup))
                addArea(piece, layer, group == fromGroup ? startArea : goalArea);
        }
    }
    // Each node for one of the two, where areas of both overlap: the edges
    // first, so that neither is left without.
    QSet<qint64> ofArea;
    const auto onlyOnce = [&](QList<GridNode> &nodes) {
        nodes.removeIf([&](const GridNode &node) {
            const qint64 key = m_grid->key(node);
            if (own.contains(key) || ofArea.contains(key))
                return true;
            ofArea.insert(key);
            return false;
        });
    };
    onlyOnce(startArea.edge);
    onlyOnce(goalArea.edge);
    onlyOnce(startArea.inside);
    onlyOnce(goalArea.inside);
    starts.append(startArea.edge);
    goals.append(goalArea.edge);
    if (starts.isEmpty() || goals.isEmpty())
        return false;

    // The search goes on a layer for each side and width: the layer of a
    // node of the search is its side, and how many widths narrower than the
    // class's it is laid, 'thinner', times the sides.
    const RouteGrid &grid = *m_grid;
    const int sides = grid.layers();
    const auto onGrid = [sides](const GridNode &node) {
        return GridNode{node.column, node.row, node.layer % sides};
    };
    const auto thinner = [sides](const GridNode &node) { return node.layer / sides; };
    // The track from the node 'from' of the copper of the line's own to 'to',
    // a point beside it, as wide as 'from' is laid, keeps its room
    // (keepsRoom()). Kept once asked: nothing is laid while the way is sought.
    QHash<std::pair<qint64, std::pair<Coord, Coord>>, bool> ownAsked;
    const auto ownClear = [&](const GridNode &from, const Point &to) {
        const std::pair<qint64, std::pair<Coord, Coord>> asked{
            (grid.key(onGrid(from)) * widths.size()) + thinner(from), {to.x, to.y}};
        const auto found = ownAsked.constFind(asked);
        if (found != ownAsked.constEnd())
            return *found;
        const double half = nmToMm(widths.at(thinner(from))) / 2;
        const bool clear =
            keepsRoom(CopperShape::line(toMm(grid.point(onGrid(from))), toMm(to), half),
                      sideOf(onGrid(from).layer), line.net,
                      own.constFind(grid.key(onGrid(from)))->shape, padsThere);
        ownAsked.insert(asked, clear);
        return clear;
    };
    const auto usable = [&grid, &levels, net, onGrid, thinner](const GridNode &node) {
        return grid.usable(onGrid(node), net, levels.at(thinner(node)));
    };
    // A node of its own copper: the piece from there to the point of copper
    // it stands for.
    const auto ownOpen = [&](const GridNode &node) {
        const Point at = own.constFind(grid.key(onGrid(node)))->at;
        return (at == grid.point(onGrid(node)) && usable(node)) || ownClear(node, at);
    };
    const auto open = [&](const GridNode &node) {
        return own.contains(grid.key(onGrid(node))) ? ownOpen(node) : usable(node);
    };
    // A step from 'a' to 'b' beside it, both open. The grid knows how near it
    // comes only when a track may go through both ends (RouteGrid::passable()).
    const auto stepOpen = [&](const GridNode &a, const GridNode &b) {
        if (!grid.passable(onGrid(a), onGrid(b), net, levels.at(thinner(b))))
            return false;
        return (usable(a) || ownClear(a, grid.point(onGrid(b))))
               && (usable(b) || ownClear(b, grid.point(onGrid(a))));
    };
    // The way may start and end at any width.
    const auto everyWidth = [&widths, sides](const QList<GridNode> &nodes) {
        QList<GridNode> result;
        for (int k = 0; k < widths.size(); ++k) {
            for (const GridNode &node : nodes)
                result.append(GridNode{node.column, node.row, node.layer + k * sides});
        }
        return result;
    };
    starts = everyWidth(starts);
    // From inside an area a way goes by a via or a link alone, which the
    // class's width takes.
    starts.append(startArea.inside);
    starts.removeIf([&open](const GridNode &node) { return !open(node); });
    goals = everyWidth(goals);
    GridRouteRules rules;
    rules.keepGoing = m_keepGoing;
    rules.columns = grid.columns();
    rules.rows = grid.rows();
    rules.layers = sides * int(widths.size());
    // A large board or a fine grid has more places than the usual limit.
    rules.maxExpanded = std::max(rules.maxExpanded, gridPlaces(rules));
    rules.diagonal = true;
    rules.straightCost = STRAIGHT_COST;
    rules.diagonalCost = DIAGONAL_COST;
    rules.bend45Cost = scaled(BEND45_COST);
    rules.bend90Cost = scaled(BEND90_COST);
    const std::vector<int> away = gridDistances(rules, goals + goalArea.inside);
    rules.goalEstimate = [&away, &rules](const GridNode &node) {
        return qint64(away[std::size_t(node.row) * rules.columns + node.column]);
    };
    QSet<qint64> goalInside;
    for (const GridNode &node : std::as_const(goalArea.inside))
        goalInside.insert(grid.key(node));
    if (!goalInside.isEmpty()) {
        rules.isGoal = [&goalInside, &grid, onGrid](const GridNode &node) {
            return goalInside.contains(grid.key(onGrid(node)));
        };
    }
    const int neckChangeCost = scaled(NECK_CHANGE_COST);
    const int viaCost = scaled(VIA_COST);
    // The bottom preferred: the top dear, the bottom any way along.
    const bool preferBottom = m_design.project.routePreferBottom && sides == 2;
    const int bottom = layerOf(BoardSide::Bottom);
    rules.stepCost = [&open, &stepOpen, &grid, &levels, net, preferBottom, bottom, sides, onGrid,
                      thinner](const GridNode &a, const GridNode &b) {
        if (!open(b) || !stepOpen(a, b))
            return -1;
        const bool near = grid.crowded(onGrid(b), net, levels.at(thinner(b)));
        const int crowded = (near ? CROWDED_COST : 0) + thinner(b) * NECK_STEP_COST;
        // A slanted step only across a cell clear on all its corners.
        if (a.column != b.column && a.row != b.row
            && (!open(GridNode{b.column, a.row, a.layer})
                || !open(GridNode{a.column, b.row, a.layer})))
            return -1;
        const int side = onGrid(b).layer;
        if (preferBottom)
            return side == bottom ? crowded : crowded + PREFER_BOTTOM_TOP_COST;
        if (sides == 2
            && ((side == 0 && a.column == b.column) || (side == 1 && a.row == b.row)))
            return crowded + ACROSS_GRAIN_COST;
        return crowded;
    };
    // The nodes where a via would touch a pad of its own net on one side only,
    // an SMD one: the solder of the pad would run off into its hole. The pads
    // of other nets keep it off by their clearance.
    QSet<qint64> onSmdPad;
    for (const PadPoint &pad : padsThere) {
        if (sides != 2 || pad.net != line.net || pad.top == pad.bottom)
            continue;
        const QRectF core = pad.copper.core.boundingRect();
        const double reach = pad.copper.radius + nmToMm(viaSize) / 2;
        const GridNode low = grid.nearest(
            Point{mmToNm(core.left() - reach), mmToNm(core.top() - reach)}, 0);
        const GridNode high = grid.nearest(
            Point{mmToNm(core.right() + reach), mmToNm(core.bottom() + reach)}, 0);
        for (int row = low.row; row <= high.row; ++row) {
            for (int column = low.column; column <= high.column; ++column) {
                const GridNode node{column, row, 0};
                if (grid.contains(node)
                    && copperApart(CopperShape::round(grid.point(node), viaSize), pad.copper) <= 0)
                    onSmdPad.insert(grid.key(node));
            }
        }
    }
    // The nodes where the hole of a via would run into one there is, of its
    // own net's too: copper of that does not keep it off.
    const Coord viaDrill = netClass != nullptr ? netClass->viaDrill : boardRules.viaDrill;
    const QList<DrillHole> holes = drillHoles(m_board, library, boardRules);
    QSet<qint64> onHole;
    for (const DrillHole &hole : holes) {
        if (sides != 2)
            break;
        const DrillHole ofVia{Point(), drilledDiameter(viaDrill, boardRules), true};
        const Coord around = (hole.diameter + ofVia.diameter) / 2;
        const Point reach{qAbs(hole.reach.x) + around, qAbs(hole.reach.y) + around};
        const GridNode low = grid.nearest(hole.at - reach, 0);
        const GridNode high = grid.nearest(hole.at + reach, 0);
        for (int row = low.row; row <= high.row; ++row) {
            for (int column = low.column; column <= high.column; ++column) {
                const GridNode node{column, row, 0};
                DrillHole there = ofVia;
                there.at = grid.point(node);
                if (grid.contains(node) && holesMeet(there, hole))
                    onHole.insert(grid.key(node));
            }
        }
    }
    // The nodes at the very middle of what joins both sides already: a pad
    // through the board, of a part, a hole or a wire link, and a via, of its
    // net and, for a group of pins, as big as its own. There a way goes to
    // the other side for nothing, and no via is laid.
    QSet<qint64> joinsSides;
    const auto joinsAt = [&grid, &joinsSides](const Point &at) {
        const GridNode node = grid.nearest(at, 0);
        if (grid.contains(node) && grid.point(node) == at)
            joinsSides.insert(grid.key(node));
    };
    for (const NetPad &pad : pads) {
        if (pad.net == line.net && pad.top && pad.bottom)
            joinsAt(pad.at);
    }
    for (const Via &via : joining.vias) {
        if (via.net == line.net)
            joinsAt(via.at);
    }
    // At the pad of a link of this way, just landed, as well.
    rules.landedLayerCost = [&open, neckChangeCost, onGrid, thinner](const GridNode &at,
                                                                     int layer) {
        const GridNode to{at.column, at.row, layer};
        if (!open(to))
            return -1;
        if (onGrid(to).layer == onGrid(at).layer)
            return neckChangeCost;
        return thinner(to) == thinner(at) ? 0 : -1;
    };
    rules.layerCost = [&open, &grid, &onSmdPad, &onHole, &joinsSides,
                       joined = rules.landedLayerCost, net, sides, viaLevel, neckChangeCost,
                       viaCost, onGrid, thinner](const GridNode &at, int layer) {
        const GridNode to{at.column, at.row, layer};
        if (joinsSides.contains(grid.key(GridNode{at.column, at.row, 0})))
            return joined(at, layer);
        // Another width on the same side, where the track of it passes.
        if (onGrid(to).layer == onGrid(at).layer)
            return open(to) ? neckChangeCost : -1;
        // A via, between tracks of the class's width, needs room for its
        // own copper at the node on both sides (the level of its size), and
        // the track going on from it, which may be wider, its own.
        if (thinner(at) != 0 || thinner(to) != 0 || !open(to)
            || onSmdPad.contains(grid.key(GridNode{at.column, at.row, 0}))
            || onHole.contains(grid.key(GridNode{at.column, at.row, 0})))
            return -1;
        for (int side = 0; side < sides; ++side) {
            if (!grid.usable(GridNode{at.column, at.row, side}, net, viaLevel))
                return -1;
        }
        return viaCost;
    };
    // Where links may be laid, a way may leap what is in it by a wire link,
    // level or upright, between two pads with room round them, outside the
    // parts. Its wire lies on the side of the parts, clear of every pad and
    // hole but its own two, and of the other links.
    const Rules &linkRules = m_design.project.rules;
    const double linkPad = nmToMm(linkRules.linkSize) / 2;
    const double wireHalf = nmToMm(WIRE_LINK_WIRE) / 2;
    // The clearance a link keeps from copper of 'other', as DRC asks it, and
    // from a hole without a pad.
    const auto gap = [this, &line](const QString &other) {
        return nmToMm(m_classes.clearanceBetween(line.net, other));
    };
    const double holeGap = nmToMm(linkRules.clearance);
    QList<QRectF> bodies;
    for (const Placement &placement : m_board.placements)
        bodies.append(placementBodyRect(placement, library));
    // Where a pad of a link may go: on the board, its edge clearance off, not
    // under a part, clear of every pad, hole and link pad there is, and out
    // of the keep-out areas on a side with copper.
    const double edgeClearance = nmToMm(linkRules.edgeClearance);
    const auto endClear = [&](const QPointF &end) {
        if (!m_board.outline.isEmpty() && !m_outline.contains(end))
            return false;
        for (const QPolygonF &edge : std::as_const(m_edgeLines)) {
            for (int i = 0; i + 1 < edge.size(); ++i) {
                if (QLineF(nearestOnPiece(edge.at(i), edge.at(i + 1), end), end).length()
                    < linkPad + edgeClearance)
                    return false;
            }
        }
        for (const QRectF &body : std::as_const(bodies)) {
            if (body.contains(end))
                return false;
        }
        const CopperShape copper = CopperShape::line(end, end, linkPad);
        for (const PadPoint &pad : padsThere) {
            if (copperApart(copper, pad.copper) < gap(pad.net))
                return false;
        }
        for (const MountingHole &hole : m_board.holes) {
            if (QLineF(end, toMm(hole.at)).length()
                < nmToMm(holeExtent(hole, linkRules)) / 2 + linkPad + holeGap)
                return false;
        }
        for (const WireLink &link : m_board.links) {
            for (const Point &other : {link.from, link.to}) {
                if (QLineF(end, toMm(other)).length() < 2 * linkPad + gap(link.net))
                    return false;
            }
        }
        for (const Zone &zone : m_board.zones) {
            const bool onCopper = (copperOn(zone.sides, BoardSide::Top)
                                   && copperOn(m_board.copper, BoardSide::Top))
                                  || (copperOn(zone.sides, BoardSide::Bottom)
                                      && copperOn(m_board.copper, BoardSide::Bottom));
            if (zone.kind == ZoneKind::KeepOut && onCopper
                && copperInArea(toPolygon(zone.points), copper))
                return false;
        }
        return true;
    };
    // A bare link: its pads, and its wire, which may pass under a part
    // raised over the board, but not over a pad, a hole or another link.
    const auto linkClear = [&](const Point &a, const Point &b) {
        const QPointF from = toMm(a);
        const QPointF to = toMm(b);
        if (!endClear(from) || !endClear(to))
            return false;
        const auto apart = [&from, &to](const QPointF &p, const QPointF &q) {
            return piecesApart(from, to, p, q);
        };
        for (const PadPoint &pad : padsThere) {
            if (copperApart(CopperShape::line(from, to, wireHalf), pad.copper) < gap(pad.net))
                return false;
        }
        for (const MountingHole &hole : m_board.holes) {
            const QPointF at = toMm(hole.at);
            if (apart(at, at) < nmToMm(holeExtent(hole, linkRules)) / 2 + wireHalf + holeGap)
                return false;
        }
        for (const WireLink &link : m_board.links) {
            if (apart(toMm(link.from), toMm(link.to)) < 2 * wireHalf + gap(link.net))
                return false;
        }
        return true;
    };
    // A link's pad at 'at': the node open to the net, and the copper of
    // tracks and vias of other nets as far off as the pad and the clearance
    // ask (endClear() looks at the pads, holes and links); and its hole clear
    // of those there are, of vias of its own net too.
    const auto padFits = [&](const GridNode &at) {
        // Through the board: open on the other side too, at the same width.
        if (!open(at) || (sides == 2 && !open(GridNode{at.column, at.row, at.layer ^ 1})))
            return false;
        const QPointF p = toMm(grid.point(at));
        for (const Track &track : m_board.tracks) {
            if (track.net != line.net
                && piecesApart(p, p, toMm(track.from), toMm(track.to))
                       < nmToMm(track.width) / 2 + linkPad + gap(track.net))
                return false;
        }
        for (const Via &via : m_board.vias) {
            if (via.net != line.net
                && QLineF(p, toMm(via.at)).length()
                       < nmToMm(via.size) / 2 + linkPad + gap(via.net))
                return false;
        }
        const DrillHole ofLink{grid.point(at), drilledDiameter(boardRules.linkDrill, boardRules),
                               true};
        return std::none_of(holes.cbegin(), holes.cend(),
                            [&ofLink](const DrillHole &hole) { return holesMeet(ofLink, hole); });
    };
    QList<GridNode> path = gridRoute(rules, starts, goals);
    if ((path.size() < 2 || detoured(path, scaled(LINK_COST))) && m_links) {
        // Two links of one way a track apart: their pads and the room
        // between them, in steps.
        rules.jumpSpacing = int(std::ceil((2 * linkPad + gap(line.net)) / nmToMm(m_step)));
        // A wire passing under a part: under the body of a placement.
        const auto underPart = [&bodies, wireHalf](const Point &a, const Point &b) {
            const QRectF wire =
                QRectF(toMm(a), toMm(b)).normalized().adjusted(-wireHalf, -wireHalf, wireHalf,
                                                               wireHalf);
            return std::any_of(bodies.cbegin(), bodies.cend(),
                               [&wire](const QRectF &body) { return body.intersects(wire); });
        };
        // A link leaps from and lands at the class's width.
        rules.jumps = [this, &grid, &padFits, &linkClear, underPart,
                       thinner](const GridNode &at) {
            QList<GridJump> jumps;
            if (thinner(at) != 0 || !padFits(at))
                return jumps;
            const Point from = grid.point(at);
            for (Coord length = WIRE_LINK_SHORTEST; length <= WIRE_LINK_LONGEST;
                 length += WIRE_LINK_PITCH) {
                if (length % m_step != 0)
                    continue;
                const int cells = int(length / m_step);
                for (const auto &[columns, rows] :
                     {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
                    const GridNode to{at.column + columns * cells, at.row + rows * cells, at.layer};
                    if (!grid.contains(to) || !padFits(to) || !linkClear(from, grid.point(to)))
                        continue;
                    const int under =
                        underPart(from, grid.point(to)) ? scaled(UNDER_PART_COST) : 0;
                    jumps.append(
                        GridJump{to, scaled(LINK_COST) + cells * STRAIGHT_COST + under});
                }
            }
            return jumps;
        };
        // The track found stays when the search with links finds nothing.
        const QList<GridNode> linked = gridRoute(rules, starts, goals);
        if (linked.size() >= 2)
            path = linked;
    }
    if (path.size() < 2 && m_links) {
        // Still no way: an insulated link too, from where its pad fits to
        // one of the places round the goal where one does, any way, up to
        // its longest.
        QList<GridNode> landings;
        QSet<qint64> looked;
        const int round = int(std::ceil(SOFT_LANDING_MM / nmToMm(m_step)));
        for (const GridNode &goal : std::as_const(goals)) {
            for (int row = goal.row - round; row <= goal.row + round; ++row) {
                for (int column = goal.column - round; column <= goal.column + round; ++column) {
                    const GridNode node{column, row, goal.layer};
                    if (!grid.contains(node) || looked.contains(grid.key(node)))
                        continue;
                    looked.insert(grid.key(node));
                    if (padFits(node) && endClear(toMm(grid.point(node))))
                        landings.append(node);
                }
            }
        }
        const auto rigid = rules.jumps;
        rules.jumps = [this, &grid, &padFits, &endClear, &landings, rigid,
                       thinner](const GridNode &at) {
            QList<GridJump> jumps = rigid(at);
            const QPointF from = toMm(grid.point(at));
            if (thinner(at) != 0 || !padFits(at) || !endClear(from))
                return jumps;
            for (const GridNode &to : landings) {
                const double length = QLineF(from, toMm(grid.point(to))).length();
                if (length < nmToMm(WIRE_LINK_SHORTEST) || length > nmToMm(SOFT_LONGEST))
                    continue;
                const int steps = int(std::ceil(length / nmToMm(m_step)));
                jumps.append(GridJump{to, scaled(SOFT_COST) + steps * DIAGONAL_COST});
            }
            return jumps;
        };
        path = gridRoute(rules, starts, goals);
    }
    if (path.size() < 2)
        return false;
    // Where the way leaps: from a node to the next one not beside it.
    QHash<qint64, GridNode> leaps;
    for (int i = 1; i < path.size(); ++i) {
        const GridNode &a = path.at(i - 1);
        const GridNode &b = path.at(i);
        if (a.layer == b.layer
            && std::max(std::abs(a.column - b.column), std::abs(a.row - b.row)) > 1) {
            leaps.insert(grid.key(a), b);
            // Its pads join the sides where they stand.
            joinsSides.insert(grid.key(GridNode{a.column, a.row, 0}));
            joinsSides.insert(grid.key(GridNode{b.column, b.row, 0}));
        }
    }

    // The way as tracks and vias of the class of the net, from the middle of
    // the pad to the middle of the pad; a track of the node 'at' as wide as
    // the search laid it there.
    const auto layTrack = [&](const Point &a, const Point &b, const GridNode &at) {
        if (a == b)
            return;
        Track track;
        track.id = newObjectId();
        track.side = sideOf(onGrid(at).layer);
        track.net = line.net;
        track.width = widths.at(thinner(at));
        track.necked = thinner(at) != 0;
        track.from = a;
        track.to = b;
        track.autorouted = true;
        m_board.tracks.append(track);
        markTrack(track);
    };
    // The point of copper an end of the way stands for: itself in an area.
    const auto ownPoint = [&own, &grid, onGrid](const GridNode &node) {
        const auto found = own.constFind(grid.key(onGrid(node)));
        return found != own.constEnd() ? found->at : grid.point(onGrid(node));
    };
    const QList<GridNode> corners = gridCorners(path);
    layTrack(ownPoint(corners.first()), grid.point(corners.first()), corners.first());
    for (int i = 1; i < corners.size(); ++i) {
        const GridNode &a = corners.at(i - 1);
        const GridNode &b = corners.at(i);
        if (leaps.contains(grid.key(a)) && leaps.value(grid.key(a)) == b) {
            WireLink link;
            link.id = newObjectId();
            link.from = grid.point(a);
            link.to = grid.point(b);
            link.net = line.net;
            link.drill = boardRules.linkDrill;
            link.size = boardRules.linkSize;
            // Bare when it could be: of a bare one's shape, clear.
            link.insulated =
                !bareLinkShape(link.from, link.to) || !linkClear(link.from, link.to);
            link.autorouted = true;
            m_board.links.append(link);
            markLink(link);
            continue;
        }
        if (a.layer == b.layer) {
            layTrack(grid.point(a), grid.point(b), b);
            continue;
        }
        // Another width on the same side: nothing to lay between.
        if (onGrid(a).layer == onGrid(b).layer)
            continue;
        // Joined there already: no via.
        if (joinsSides.contains(grid.key(GridNode{b.column, b.row, 0})))
            continue;
        Via via;
        via.id = newObjectId();
        via.at = grid.point(b);
        via.net = line.net;
        via.drill = viaDrill;
        via.size = viaSize;
        via.autorouted = true;
        m_board.vias.append(via);
        markVia(via);
    }
    layTrack(grid.point(corners.last()), ownPoint(corners.last()), corners.last());
    // What was laid cuts the fills of the areas of other nets: made again,
    // so that what they no longer join is laid too.
    if (std::any_of(m_board.zones.cbegin(), m_board.zones.cend(), [&line](const Zone &zone) {
            return zone.kind == ZoneKind::Copper && zone.net != line.net;
        })) {
        Design laid = m_design;
        laid.board = m_board;
        m_fills = zoneFills(laid);
    }
    m_laid.insert(lineKey(line));
    return true;
}

} // namespace

namespace {

// How often one connection may be laid by taking others up, and how many
// times that may be done in a run for each connection there was at first.
const int RIP_UPS_PER_LINE = 2;
const int RIP_UPS_PER_CONNECTION = 3;
// How many times the wire links laid are gone over, each laid again
// without one where that leaves the board better (withFewerLinks()).
const int LINK_RETRY_ROUNDS = 3;

// The tracks, the vias and the wire links of 'board' the autorouter laid and
// no hand has touched since, of the nets 'nets' (of every net when it is
// empty): those it may take up again, as it lays those nets again.
QSet<ObjectId> autoroutedOf(const Board &board, const QSet<QString> &nets)
{
    const auto ours = [&nets](bool autorouted, const QString &net) {
        return autorouted && (nets.isEmpty() || nets.contains(net));
    };
    QSet<ObjectId> laid;
    for (const Track &track : board.tracks) {
        if (ours(track.autorouted, track.net))
            laid.insert(track.id);
    }
    for (const Via &via : board.vias) {
        if (ours(via.autorouted, via.net))
            laid.insert(via.id);
    }
    for (const WireLink &link : board.links) {
        if (ours(link.autorouted, link.net))
            laid.insert(link.id);
    }
    return laid;
}

// The tracks, the vias and the wire links of other nets on 'board' that the
// wire link 'link' comes nearer to than the clearance between their nets
// ('classes'), as the router keeps a link: its pads from copper, and its
// wire, when bare, from the pads and the wires of other links; and the bare
// links of other nets whose wire passes over its pads.
QSet<ObjectId> linkMeets(const Board &board, const WireLink &link, const TrackClasses &classes)
{
    const double pad = nmToMm(link.size) / 2;
    const double wireHalf = nmToMm(WIRE_LINK_WIRE) / 2;
    const QPointF from = toMm(link.from);
    const QPointF to = toMm(link.to);
    const auto nearPads = [&](const QPointF &a, const QPointF &b, double reach,
                              const QString &net) {
        const double clearance = nmToMm(classes.clearanceBetween(link.net, net));
        return piecesApart(from, from, a, b) < pad + reach + clearance
               || piecesApart(to, to, a, b) < pad + reach + clearance;
    };
    QSet<ObjectId> met;
    for (const Track &track : board.tracks) {
        if (track.net != link.net
            && nearPads(toMm(track.from), toMm(track.to), nmToMm(track.width) / 2, track.net))
            met.insert(track.id);
    }
    for (const Via &via : board.vias) {
        if (via.net != link.net
            && nearPads(toMm(via.at), toMm(via.at), nmToMm(via.size) / 2, via.net))
            met.insert(via.id);
    }
    for (const WireLink &other : board.links) {
        if (other.id == link.id || other.net == link.net)
            continue;
        const QPointF otherFrom = toMm(other.from);
        const QPointF otherTo = toMm(other.to);
        const double otherPad = nmToMm(other.size) / 2;
        const double clearance = nmToMm(classes.clearanceBetween(link.net, other.net));
        const bool meets =
            nearPads(otherFrom, otherFrom, otherPad, other.net)
            || nearPads(otherTo, otherTo, otherPad, other.net)
            || (!link.insulated
                && (piecesApart(from, to, otherFrom, otherFrom) < otherPad + wireHalf + clearance
                    || piecesApart(from, to, otherTo, otherTo) < otherPad + wireHalf + clearance
                    || piecesApart(from, to, otherFrom, otherTo) < 2 * wireHalf + clearance))
            || (!other.insulated && nearPads(otherFrom, otherTo, wireHalf, other.net));
        if (meets)
            met.insert(other.id);
    }
    return met;
}

// 'line' laid on 'working', its board as 'current' has it, by taking up the
// connections the autorouter laid of the nets 'nets' (autoroutedOf()) that
// are in its way: it is laid on the board without them, and those its way
// comes too near are taken up whole, from pad to pad or fork, to be laid
// again. A way in nobody's way is laid as it is: the grid, which keeps the
// widest clearance of all classes from everything, refused it there. Tracks
// laid by hand, and those of nets not asked for, are never taken up. The
// board, or nothing when the line has no way even so, or the way joins
// nothing: the line was joined since it failed, or ends in an area cut off.
std::optional<Board> ripUp(const Design &working, const Board &current, const RatsnestLine &line,
                           const QSet<QString> &nets, WireLinks links,
                           const std::function<bool()> &keepGoing)
{
    const QSet<ObjectId> laid = autoroutedOf(current, nets);
    Design bare = working;
    bare.board = withoutTracks(current, laid);
    // The areas as the tracks put back leave them: in the fills of the bare
    // board the way could end where those cut it off.
    Design there = working;
    there.board = current;
    const QList<ZoneFill> fillsThere = zoneFills(there);
    Router probe(bare, links, keepGoing, fillsThere);
    if (!probe.route(line))
        return std::nullopt;
    // The way found, put on the board as it is.
    Board with = current;
    QSet<ObjectId> way;
    for (const Track &track : probe.board().tracks) {
        if (findById(bare.board.tracks, track.id) == nullptr) {
            with.tracks.append(track);
            way.insert(track.id);
        }
    }
    QList<Via> wayVias;
    for (const Via &via : probe.board().vias) {
        if (findById(bare.board.vias, via.id) == nullptr) {
            // One of its net the autorouter laid there before does for it.
            if (std::any_of(current.vias.cbegin(), current.vias.cend(), [&via](const Via &other) {
                    return other.at == via.at && other.net == via.net && other.size >= via.size;
                }))
                continue;
            with.vias.append(via);
            wayVias.append(via);
        }
    }
    QList<WireLink> wayLinks;
    for (const WireLink &link : probe.board().links) {
        if (findById(bare.board.links, link.id) == nullptr) {
            with.links.append(link);
            wayLinks.append(link);
        }
    }
    // What of other nets the autorouter laid comes too near it: tracks, and
    // vias near its tracks or its vias near their tracks. What is too near
    // something else is none of its business.
    QSet<ObjectId> others;
    for (const Track &track : current.tracks) {
        if (laid.contains(track.id) && track.net != line.net)
            others.insert(track.id);
    }
    QSet<ObjectId> inTheWay;
    // The clearance between the way, of the line's net, and copper of 'net'.
    const TrackClasses classes(working);
    const auto clearance = [&classes, &line](const QString &net) {
        return nmToMm(classes.clearanceBetween(line.net, net));
    };
    for (const Track &other : current.tracks) {
        if (!others.contains(other.id))
            continue;
        for (const Track &track : with.tracks) {
            if (way.contains(track.id) && track.side == other.side
                && piecesApart(toMm(track.from), toMm(track.to), toMm(other.from), toMm(other.to))
                       < nmToMm(track.width) / 2 + nmToMm(other.width) / 2 + clearance(other.net))
                inTheWay.insert(other.id);
        }
    }
    for (const Via &via : current.vias) {
        if (!laid.contains(via.id) || via.net == line.net)
            continue;
        for (const Track &track : with.tracks) {
            if (!way.contains(track.id))
                continue;
            const QPointF at = toMm(via.at);
            if (QLineF(nearestOnPiece(toMm(track.from), toMm(track.to), at), at).length()
                < nmToMm(track.width) / 2 + nmToMm(via.size) / 2 + clearance(via.net))
                inTheWay.insert(via.id);
        }
    }
    // A via of the way and a via of another net nearer than their sizes and
    // the clearance between them.
    const auto viasMeet = [&clearance](const Via &way, const Via &other) {
        return other.net != way.net
               && QLineF(toMm(way.at), toMm(other.at)).length()
                      < nmToMm(way.size) / 2 + nmToMm(other.size) / 2 + clearance(other.net);
    };
    for (const Via &via : wayVias) {
        for (const Track &track : current.tracks) {
            const QPointF at = toMm(via.at);
            if (others.contains(track.id)
                && QLineF(nearestOnPiece(toMm(track.from), toMm(track.to), at), at).length()
                       < nmToMm(track.width) / 2 + nmToMm(via.size) / 2 + clearance(track.net))
                inTheWay.insert(track.id);
        }
        for (const Via &other : current.vias) {
            if (laid.contains(other.id) && viasMeet(via, other))
                inTheWay.insert(other.id);
        }
    }
    // The wire links of the way, kept from copper of other nets as the
    // router keeps them (linkMeets()): the autorouter's that they come too
    // near are in the way, and those of the way's tracks come too near.
    for (const WireLink &link : wayLinks) {
        for (const ObjectId &id : linkMeets(with, link, classes)) {
            if (laid.contains(id))
                inTheWay.insert(id);
        }
    }
    for (const WireLink &other : current.links) {
        if (!laid.contains(other.id) || other.net == line.net)
            continue;
        const QSet<ObjectId> met = linkMeets(with, other, classes);
        const bool wayMet =
            met.intersects(way)
            || std::any_of(wayVias.cbegin(), wayVias.cend(),
                           [&met](const Via &via) { return met.contains(via.id); });
        if (wayMet)
            inTheWay.insert(other.id);
    }
    // Taken up whole: each track with its run, each via or wire link with the
    // runs of the tracks on it, of what the autorouter laid.
    QSet<ObjectId> gone;
    for (const ObjectId &id : std::as_const(inTheWay)) {
        if (const WireLink *link = findById(with.links, id)) {
            gone.insert(id);
            for (const Track &track : with.tracks) {
                if (others.contains(track.id)
                    && (track.from == link->from || track.to == link->from
                        || track.from == link->to || track.to == link->to))
                    gone.unite(trackRun(with, working.library, track.id));
            }
        } else if (const Via *via = findById(with.vias, id)) {
            gone.insert(id);
            for (const Track &track : with.tracks) {
                if (others.contains(track.id) && (track.from == via->at || track.to == via->at))
                    gone.unite(trackRun(with, working.library, track.id));
            }
        } else {
            gone.unite(trackRun(with, working.library, id));
        }
    }
    gone.intersect(laid);
    // A wire link of the autorouter's goes with a track taken up from it.
    for (const WireLink &link : with.links) {
        if (!laid.contains(link.id))
            continue;
        for (const Track &track : with.tracks) {
            if (gone.contains(track.id)
                && (track.from == link.from || track.to == link.from || track.from == link.to
                    || track.to == link.to))
                gone.insert(link.id);
        }
    }
    // What a run taken up leaves at a fork, tidied.
    Design taken = working;
    taken.board = withoutTracks(with, gone);
    const Board after =
        gone.isEmpty() ? taken.board
                       : withLooseEndsTrimmed(taken.board, working.library,
                                              autoroutedOf(taken.board, nets), zoneFills(taken));
    // The tracks of the way keep their room: from all that was on the bare
    // board as the router has it, which lets one leave a pad that itself
    // stands nearer to the next than the clearance, and what came too near
    // them of the rest is gone.
    for (const Via &via : wayVias) {
        for (const Via &other : after.vias) {
            if (viasMeet(via, other))
                return std::nullopt;
        }
    }
    for (const WireLink &link : wayLinks) {
        if (!linkMeets(after, link, classes).isEmpty())
            return std::nullopt;
    }
    // No hole of the way runs into another, of its own net either: what the
    // autorouter laid of it was not on the bare board.
    Board wayAlone;
    wayAlone.vias = wayVias;
    wayAlone.links = wayLinks;
    Board rest = after;
    rest.vias.removeIf(
        [&](const Via &via) { return findById(wayAlone.vias, via.id) != nullptr; });
    rest.links.removeIf(
        [&](const WireLink &link) { return findById(wayAlone.links, link.id) != nullptr; });
    const Rules &rules = working.project.rules;
    const QList<DrillHole> restHoles = drillHoles(rest, working.library, rules);
    for (const DrillHole &hole : drillHoles(wayAlone, working.library, rules)) {
        if (std::any_of(restHoles.cbegin(), restHoles.cend(),
                        [&hole](const DrillHole &other) { return holesMeet(hole, other); }))
            return std::nullopt;
    }
    // One connection of the net fewer to lay, or the way is for nothing.
    const auto waitingOfNet = [&](const Board &board, const QList<ZoneFill> &fills) {
        const QList<RatsnestLine> lines =
            ratsnest(board, working.library, fills, working.project);
        return std::count_if(lines.cbegin(), lines.cend(), [&line](const RatsnestLine &other) {
            return other.net == line.net;
        });
    };
    Design done = working;
    done.board = after;
    if (waitingOfNet(after, zoneFills(done)) >= waitingOfNet(current, fillsThere))
        return std::nullopt;
    return after;
}

// Which of 'lines', not empty, to lay next: those of a group of pins first,
// so that the wider tracks find their way before the thinner ones of their
// net close it; then the shortest.
RatsnestLine nextLine(const QList<RatsnestLine> &lines)
{
    const auto rank = [](const RatsnestLine &line) {
        return std::make_pair(line.netClass.isEmpty(),
                              QLineF(toMm(line.from), toMm(line.to)).length());
    };
    return *std::min_element(lines.cbegin(), lines.cend(),
                             [&rank](const RatsnestLine &a, const RatsnestLine &b) {
                                 return rank(a) < rank(b);
                             });
}

// The connections of 'board' still to lay, of the nets 'nets' (of every
// net when it is empty), with both ends on the board of 'router'; what the
// fills of its copper areas, 'fills', join is not. The library and the
// groups of pins are those of 'design'.
QList<RatsnestLine> waitingOn(const Router &router, const Board &board, const Design &design,
                              const QSet<QString> &nets, const QList<ZoneFill> &fills)
{
    QList<RatsnestLine> lines;
    for (const RatsnestLine &line :
         ratsnest(board, design.library, fills, design.project)) {
        if ((nets.isEmpty() || nets.contains(line.net)) && router.onBoard(line.from)
            && router.onBoard(line.to))
            lines.append(line);
    }
    return lines;
}

// Each connection still to lay on 'working' laid once, in the order of nextLine(),
// without taking any up: the board, and how many it leaves to lay.
std::pair<Board, int> laidOnce(const Design &working, const QSet<QString> &nets, WireLinks links,
                               const std::function<bool()> &keepGoing)
{
    Router router(working, links, keepGoing);
    QList<RatsnestLine> failed;
    for (;;) {
        QList<RatsnestLine> lines =
            waitingOn(router, router.board(), working, nets, router.fills());
        const int unrouted = int(lines.size());
        lines.removeIf([&failed](const RatsnestLine &line) { return failed.contains(line); });
        if (lines.isEmpty() || !keepGoing())
            return {router.board(), unrouted};
        const RatsnestLine line = nextLine(lines);
        if (!router.route(line))
            failed.append(line);
    }
}

// What the copper of 'board' not on 'before' costs, as the router counts
// it, in millimetres of track: the length of the tracks and of the wire
// links, and each link and via as the steps of ROUTE_STEP_MAX it is as dear
// as besides.
double costAdded(const Board &before, const Board &board)
{
    const double step = nmToMm(ROUTE_STEP_MAX);
    double cost = 0;
    for (const Track &track : board.tracks) {
        if (findById(before.tracks, track.id) == nullptr)
            cost += QLineF(toMm(track.from), toMm(track.to)).length();
    }
    for (const WireLink &link : board.links) {
        if (findById(before.links, link.id) == nullptr)
            cost += QLineF(toMm(link.from), toMm(link.to)).length()
                    + step * LINK_COST / STRAIGHT_COST;
    }
    for (const Via &via : board.vias) {
        if (findById(before.vias, via.id) == nullptr)
            cost += step * VIA_COST / STRAIGHT_COST;
    }
    return cost;
}

// 'current', laid by the autorouter on 'working' with 'unrouted'
// connections left, with each wire link it laid tried again: its connection
// (the link and the runs of the tracks on its pads) taken up and laid with
// no link, taking up the autorouter's tracks in its way (ripUp()), and what
// was taken up laid again after. A try is kept when it leaves fewer
// connections unrouted, or as many for less (costAdded()): a short connection laid first round the way of a
// longer one gives that way back, but no link goes for a far way round.
std::pair<Board, int> withFewerLinks(const Design &working, const Board &current, int unrouted,
                                     const QSet<QString> &nets, WireLinks links,
                                     const std::function<bool()> &keepGoing)
{
    Board best = current;
    int bestUnrouted = unrouted;
    for (int round = 0; round < LINK_RETRY_ROUNDS; ++round) {
        bool better = false;
        const QSet<ObjectId> laid = autoroutedOf(best, nets);
        for (const WireLink &link : best.links) {
            if (!laid.contains(link.id) || !keepGoing())
                continue;
            QSet<ObjectId> gone{link.id};
            for (const Track &track : best.tracks) {
                if (laid.contains(track.id)
                    && (track.from == link.from || track.to == link.from || track.from == link.to
                        || track.to == link.to))
                    gone.unite(trackRun(best, working.library, track.id));
            }
            gone.intersect(laid);
            Design trial = working;
            trial.board = withoutTracks(best, gone);
            trial.board = withLooseEndsTrimmed(trial.board, working.library,
                                               autoroutedOf(trial.board, nets),
                                               zoneFills(trial));
            // The connections of its net that came back, laid with no link.
            const PinGroups groups(working.project);
            Design kept = working;
            kept.board = best;
            const QList<RatsnestLine> before =
                ratsnest(best, working.library, zoneFills(kept), groups);
            bool laidAll = true;
            for (const RatsnestLine &line :
                 ratsnest(trial.board, working.library, zoneFills(trial), groups)) {
                if (line.net != link.net || before.contains(line))
                    continue;
                if (const std::optional<Board> taken =
                        ripUp(trial, trial.board, line, nets, WireLinks::None, keepGoing)) {
                    trial.board = *taken;
                    continue;
                }
                Router plain(trial, WireLinks::None, keepGoing);
                if (!plain.route(line)) {
                    laidAll = false;
                    break;
                }
                trial.board = plain.board();
            }
            if (!laidAll)
                continue;
            const auto [after, afterUnrouted] = laidOnce(trial, nets, links, keepGoing);
            if (afterUnrouted < bestUnrouted
                || (afterUnrouted == bestUnrouted
                    && costAdded(working.board, after)
                           < costAdded(working.board, best))) {
                best = after;
                bestUnrouted = afterUnrouted;
                better = true;
                break;
            }
        }
        if (!better)
            break;
    }
    return {best, bestUnrouted};
}

} // namespace

void countLaid(AutorouteResult &result, const Board &before)
{
    const auto countNew = [](const auto &items, const auto &there) {
        return int(std::count_if(items.cbegin(), items.cend(), [&there](const auto &item) {
            return findById(there, item.id) == nullptr;
        }));
    };
    result.vias = countNew(result.board.vias, before.vias);
    result.links = countNew(result.board.links, before.links);
    QList<Track> laid;
    for (const Track &track : result.board.tracks) {
        if (findById(before.tracks, track.id) == nullptr)
            laid.append(track);
    }
    result.narrowPlaces = int(narrowPlaces(laid).size());
}

AutorouteResult autorouted(const Design &design, const QSet<QString> &nets,
                           const std::function<bool(int done, int total)> &progress,
                           WireLinks links)
{
    // The board as laid so far is the router's; 'working' has it after each
    // connection taken up, to lay the rest on.
    Design working = design;
    // Asked while a search goes on too, so that a long one stops as soon:
    // once told to stop, the routing does.
    int done = 0;
    int total = 0;
    bool stop = false;
    // The wire links tried again at the end (withFewerLinks()) count as one
    // more, so that the whole is not reached before that is done too.
    const int finishing = links != WireLinks::None ? 1 : 0;
    const std::function<bool()> keepGoing = [&]() {
        stop = stop || (progress && !progress(done, total + finishing));
        return !stop;
    };
    std::optional<Router> router;
    router.emplace(working, links, keepGoing);
    AutorouteResult result;
    // The lines that found no way since the last one taken up for, not to be
    // searched for again: how many are unrouted they do not say, as one to an
    // area is gone once a track cuts the corner off it goes to, or the area
    // is joined from elsewhere.
    QList<RatsnestLine> failed;
    // The connections still to be laid.
    const auto waiting = [&]() {
        return waitingOn(*router, router->board(), design, nets, router->fills());
    };
    total = int(waiting().size());
    result.total = total;
    QHash<QString, int> rippedFor;
    int ripUps = 0;
    // The board with the fewest connections unrouted when all were tried:
    // taking others up may first leave more, then fewer.
    std::optional<Board> best;
    int bestUnrouted = 0;
    for (;;) {
        const QList<RatsnestLine> unrouted = waiting();
        QList<RatsnestLine> lines = unrouted;
        lines.removeIf([&failed](const RatsnestLine &line) { return failed.contains(line); });
        done = std::max(0, total - int(unrouted.size()));
        if (!keepGoing()) {
            result.stopped = true;
            break;
        }
        if (lines.isEmpty()) {
            // All tried: the best so far is kept, and one that found no way
            // is laid by taking up others.
            if (!best || int(unrouted.size()) < bestUnrouted) {
                best = router->board();
                bestUnrouted = int(unrouted.size());
            }
            bool laid = false;
            for (const RatsnestLine &line : std::as_const(failed)) {
                if (!unrouted.contains(line)
                    || rippedFor.value(lineKey(line)) >= RIP_UPS_PER_LINE
                    || ripUps >= RIP_UPS_PER_CONNECTION * total)
                    continue;
                ++rippedFor[lineKey(line)];
                ++ripUps;
                const std::optional<Board> board =
                    ripUp(working, router->board(), line, nets, links, keepGoing);
                if (stop)
                    break;
                if (!board)
                    continue;
                working.board = *board;
                router.emplace(working, links, keepGoing);
                // What failed may find a way now.
                failed.clear();
                laid = true;
                break;
            }
            if (stop) {
                result.stopped = true;
                break;
            }
            if (!laid)
                break;
            continue;
        }
        const RatsnestLine line = nextLine(lines);
        if (!router->route(line) && !stop)
            failed.append(line);
    }
    // The best board, should taking others up have left more at the end, or
    // a stop more, some not tried yet: what is left unrouted now counts.
    if (best && int(waiting().size()) > bestUnrouted) {
        working.board = *best;
        router.emplace(working, links, keepGoing);
    }
    // The wire links laid tried again without.
    if (links != WireLinks::None && !result.stopped) {
        const int unrouted = int(waiting().size());
        const Board fewer =
            withFewerLinks(design, router->board(), unrouted, nets, links, keepGoing)
                .first;
        if (stop) {
            result.stopped = true;
        } else if (fewer != router->board()) {
            working.board = fewer;
            router.emplace(working, links, keepGoing);
        }
    }
    // The tracks laid put in the middle of the room they run in, those there
    // before left as they are.
    QSet<ObjectId> there;
    for (const Track &track : design.board.tracks)
        there.insert(track.id);
    QSet<ObjectId> laid;
    for (const Track &track : router->board().tracks) {
        if (!there.contains(track.id))
            laid.insert(track.id);
    }
    // None laid, none spread: an empty set would spread every track there is.
    // Stopped, the tracks are left as laid: stopping does not wait for it,
    // and a stop while they are spread keeps what is spread so far.
    result.board = laid.isEmpty() || result.stopped
                       ? router->board()
                       : withTracksSpread(router->board(), design, router->step(), laid,
                                          keepGoing, there);
    if (stop)
        result.stopped = true;
    // A piece moved may have closed a neck of an area of another net: spread
    // only when that leaves no more to lay.
    if (std::any_of(design.board.zones.cbegin(), design.board.zones.cend(),
                    [](const Zone &zone) { return zone.kind == ZoneKind::Copper; })) {
        const auto leftOn = [&](const Board &board) {
            Design there = design;
            there.board = board;
            return waitingOn(*router, board, design, nets, zoneFills(there)).size();
        };
        if (result.board != router->board() && leftOn(result.board) > leftOn(router->board()))
            result.board = router->board();
    }
    // The links laid named, and those laid before links had names.
    result.board = withLinkDesignators(result.board, design.schematic);
    // What is left to lay, however it is drawn now, the areas filled round
    // the tracks as they lie, and what was laid of what there was.
    Design finished = design;
    finished.board = result.board;
    const QList<RatsnestLine> unrouted =
        waitingOn(*router, result.board, design, nets, zoneFills(finished));
    result.unrouted = int(unrouted.size());
    for (const RatsnestLine &line : unrouted)
        result.unroutedNets.insert(line.net);
    result.routed = std::max(0, total - result.unrouted);
    // Those it took up of an earlier one do not count against them.
    countLaid(result, design.board);
    return result;
}

std::optional<Board> withLinksAsTracks(const Design &design, const QSet<ObjectId> &links)
{
    QSet<QString> nets;
    for (const WireLink &link : design.board.links) {
        if (links.contains(link.id))
            nets.insert(link.net);
    }
    nets.remove(QString());
    // The connections of those nets still to be made, before and after.
    const auto unrouted = [&design, &nets](const Board &board) {
        Design there = design;
        there.board = board;
        const QList<RatsnestLine> lines =
            ratsnest(board, design.library, zoneFills(there), design.project);
        return std::count_if(lines.cbegin(), lines.cend(), [&nets](const RatsnestLine &line) {
            return nets.contains(line.net);
        });
    };
    Design without = design;
    without.board = withoutTracks(design.board, links);
    // With no net to lay, not every net there is.
    const Board board = nets.isEmpty()
                            ? without.board
                            : autorouted(without, nets, {}, WireLinks::None).board;
    if (unrouted(board) > unrouted(design.board))
        return std::nullopt;
    return board;
}

} // namespace ppcb
