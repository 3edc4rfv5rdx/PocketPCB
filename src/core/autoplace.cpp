#include "autoplace.h"

#include "autoroute.h"
#include "boardedit.h"
#include "bom.h"
#include "channels.h"
#include "drc.h"
#include "grid.h"
#include "outline.h"
#include "paint.h"
#include "ratsnest.h"
#include "textplace.h"
#include "trackedit.h"

#include <QElapsedTimer>
#include <QHash>
#include <QLineF>
#include <QPainterPath>
#include <QPolygonF>
#include <QRectF>

#include <algorithm>
#include <cmath>
#include <deque>
#include <limits>
#include <random>
#include <tuple>
#include <utility>
#include <vector>

namespace ppcb {

namespace {

// What makes a placing worse, in millimetres of ratsnest: a crossing of
// two lines of different nets, a line running into a pad of another net,
// and each millimetre a connector stands from the edge.
// The first two are small: the autorouter goes round most of them, and dear
// ones hold the parts where they first fell.
const double CROSSING_COST = 5.0;
const double PAD_COST = 3.0;
const double EDGE_COST = 4.0;

// On a board where no part stays, the connectors go where the sheet has
// them (connectorLayout()): those drawn in its left or right part, this
// share of the width its connectors take, cost this much for each
// millimetre from that side of the board.
const double SIDE_SHARE = 1.0 / 3;
const double SIDE_COST = 1.0;

// Two connectors of one group (connectorLayout()) cost this much for each
// millimetre between them over MATE_GAP, and OFF_LINE_COST when they stand
// in no row or column. A shift of one takes its whole group along in
// GROUP_SHARE of the cases.
const double MATE_COST = 1.0;
const double MATE_GAP = 2.6;
const double OFF_LINE_COST = 10.0;
const double GROUP_SHARE = 0.5;

// The channels of one repeated circuit (repeatedChannels()) are laid out
// alike: a part that does not stand to the first of its channel as its like
// in the channel before costs UNLIKE_COST and UNLIKE_MM_COST for each
// millimetre it is off, up to UNLIKE_MOST; turned otherwise,
// UNLIKE_TURN_COST. Each channel off the row or column of the first costs
// CHANNELS_OFF_LINE_COST. In CHANNEL_SHARE of the cases a part of a channel
// moves along with its channel, its likes or its whole circuit.
const double UNLIKE_COST = 25.0;
const double UNLIKE_MM_COST = 2.0;
const double UNLIKE_MOST = 80.0;
const double UNLIKE_TURN_COST = 20.0;
const double CHANNELS_OFF_LINE_COST = 20.0;
const double CHANNEL_SHARE = 0.5;
// How many distances between channels in a row are tried, a step of the grid
// apart.
const int ROW_PITCHES = 6;
// What a connector of a channel costs for each millimetre from the edge,
// in place of EDGE_COST: it may stay with its channel.
const double CHANNEL_EDGE_COST = 1.0;

// Connectors no further than this from one another on the sheet, in a
// column or a row no wider than SHEET_LINE, are one group, in millimetres.
const double SHEET_NEAR = 20.4;
const double SHEET_LINE = 2.6;
// A net of more connections than this counts for less, as this share of
// them: the many pads of the ground and the supply would pull all the parts
// together, though their tracks reach every part anyway.
const double FULL_WEIGHT_CONNECTIONS = 3.0;
// Two parts with their middles in line, level or upright, make the placing
// better by this much up to LINED_NEAR millimetres apart, less and less up
// to LINED_FAR: they come to stand in rows and columns.
const double LINED_GAIN = 10.0;
const double LINED_NEAR = 6.0;
const double LINED_FAR = 16.0;
// Middles no further than this out of line are in line, in millimetres.
const double LINED_OFF = 0.02;
// What two parts of one footprint cost when one is turned across the other.
const double ACROSS_COST = 4.0;
// The gap parts always keep, in millimetres, and what each millimetre short
// of the one they want (Placer::m_easyGap) costs two parts: on a tight board
// they stand closer rather than find no room.
const double LEAST_GAP = 0.6;
const double CROWDED_COST = 8.0;
// Parts that cover at least this, in square millimetres, are put on the board
// first in every other placing: the small ones find room round them.
const double LARGE_PART = 50.0;
// How many times the parts are put on the board anew, those left without
// room first, while any is.
const int SEED_TRIES = 4;
// The tracks a pad of a part not a connector wants room for between it and
// the edge of the board, past the edge clearance, and what each millimetre
// short of that costs: a part with its pads along the edge leaves their
// tracks no way out.
const int ESCAPE_TRACKS = 3;
const double ESCAPE_COST = 4.0;
// What each millimetre from the middle of the board costs a part put on
// it, so little that it only chooses between places alike: the first part,
// tied to nothing yet, goes to the middle, not to a corner.
const double MIDDLE_COST = 0.001;
// The placings made, each annealed from its own random start, and how
// far into the whole one of them and the trial routing of it go.
const int CANDIDATES = 6;
const int PROGRESS_SHARE = 1000;
// The whole: those shares, then one step for the texts. While these are
// moved it is not full yet, or the box that shows it would close.
const int PROGRESS_WHOLE = CANDIDATES * 2 * PROGRESS_SHARE + 1;
// What a wire link or a via of the trial counts beside the cost of the placing
// (Placer::cost()).
const double LINK_OR_VIA_WEIGHT = 5.0;
// A trial routing is given up past the most work (TrialWork), or past this
// many times the work of the least one before it but no less than the
// least work: so long a routing comes of a placing that leaves it much to
// undo.
const qint64 TRIAL_SLOWER = 2;
// A safety stop only, far above the work any trial is given, so that a
// pathological board cannot hang the program; a trial that reaches it
// makes the result depend on how fast the machine is. In milliseconds.
const qint64 TRIAL_SAFETY_MS = 60000;
// The finest grid of the board a trial is routed on, in nanometres: on a
// finer one the router's own (routeStep()) would fill the memory.
const Coord TRIAL_LEAST_STEP = 200000;
// The most grid points a part is tried at when it is first put on the
// board, each at its four turns.
const int SEED_POINTS = 2500;
// Where it fits at none of them, it is tried at every point of the board's
// grid, but of a grid finer than FINE_STEP, in nanometres, at no more than
// FINE_POINTS points: their number must not hang on a number in the file.
const Coord FINE_STEP = 635000;
const int FINE_POINTS = 50000;
const int QUARTERS = 4;
// Steps of the annealing for each part placed, and the most in all.
const int STEPS_PER_PART = 4500;
const int MOST_STEPS = 180000;
// The steps between two questions to 'progress'; putting a part on the
// board counts as many steps as the points it is tried at.
const int PROGRESS_EVERY = 100;
const int SEED_WEIGHT = SEED_POINTS * QUARTERS / PROGRESS_EVERY;
// Moves tried to find how much a step of the annealing changes the cost
// at first, and the share of the temperature left at the end.
const int SAMPLE_MOVES = 50;
const double FINAL_TEMPERATURE = 0.02;
// The shares of the steps that shift a part and that turn one; the rest
// swap two.
const double SHIFT_SHARE = 0.6;
const double TURN_SHARE = 0.2;

double crossProduct(const QPointF &o, const QPointF &a, const QPointF &b)
{
    return (a.x() - o.x()) * (b.y() - o.y()) - (a.y() - o.y()) * (b.x() - o.x());
}

// True when 'a' and 'b' cross at a point inside both: lines meeting at an
// end, or lying along one another, do not.
bool linesCross(const QLineF &a, const QLineF &b)
{
    const double d1 = crossProduct(a.p1(), a.p2(), b.p1());
    const double d2 = crossProduct(a.p1(), a.p2(), b.p2());
    const double d3 = crossProduct(b.p1(), b.p2(), a.p1());
    const double d4 = crossProduct(b.p1(), b.p2(), a.p2());
    return ((d1 > 0 && d2 < 0) || (d1 < 0 && d2 > 0)) && ((d3 > 0 && d4 < 0) || (d3 < 0 && d4 > 0));
}

int crossings(const std::vector<QLineF> &a, const std::vector<QLineF> &b)
{
    int count = 0;
    for (const QLineF &line : a) {
        for (const QLineF &other : b)
            count += linesCross(line, other) ? 1 : 0;
    }
    return count;
}

double pointLineDistance(const QPointF &point, const QLineF &line)
{
    const QPointF d = line.p2() - line.p1();
    const double length2 = d.x() * d.x() + d.y() * d.y();
    double t = 0;
    if (length2 > 0) {
        const QPointF v = point - line.p1();
        t = std::clamp((v.x() * d.x() + v.y() * d.y()) / length2, 0.0, 1.0);
    }
    return QLineF(point, line.p1() + t * d).length();
}

double linesDistance(const QLineF &a, const QLineF &b)
{
    if (a.intersects(b, nullptr) == QLineF::BoundedIntersection)
        return 0;
    return std::min({pointLineDistance(a.p1(), b), pointLineDistance(a.p2(), b),
                     pointLineDistance(b.p1(), a), pointLineDistance(b.p2(), a)});
}

std::vector<QLineF> rectSides(const QRectF &rect)
{
    return {QLineF(rect.topLeft(), rect.topRight()), QLineF(rect.topRight(), rect.bottomRight()),
            QLineF(rect.bottomRight(), rect.bottomLeft()),
            QLineF(rect.bottomLeft(), rect.topLeft())};
}

// How far 'line' keeps from 'rect'; 0 when it touches or enters it.
double lineRectDistance(const QLineF &line, const QRectF &rect)
{
    if (rect.contains(line.p1()) || rect.contains(line.p2()))
        return 0;
    double distance = std::numeric_limits<double>::max();
    for (const QLineF &side : rectSides(rect))
        distance = std::min(distance, linesDistance(line, side));
    return distance;
}

// The sides of a closed polygon.
std::vector<QLineF> polygonSides(const QPolygonF &polygon)
{
    std::vector<QLineF> sides;
    const int n = int(polygon.size());
    for (int i = 0; i < n; ++i) {
        const QPointF &next = polygon.at((i + 1) % n);
        if (polygon.at(i) != next)
            sides.emplace_back(polygon.at(i), next);
    }
    return sides;
}

// True when 'rect' lies wholly inside the polygon of 'sides': its corners
// are inside, no corner of the polygon is in it and no side crosses its
// edge.
bool rectInside(const QPolygonF &polygon, const std::vector<QLineF> &sides, const QRectF &rect)
{
    for (const QPointF &corner :
         {rect.topLeft(), rect.topRight(), rect.bottomRight(), rect.bottomLeft()}) {
        if (!polygon.containsPoint(corner, Qt::OddEvenFill))
            return false;
    }
    for (const QLineF &side : sides) {
        if (rect.contains(side.p1()))
            return false;
        for (const QLineF &edge : rectSides(rect)) {
            if (side.intersects(edge, nullptr) == QLineF::BoundedIntersection)
                return false;
        }
    }
    return true;
}

// True when 'rect' and the polygon of 'sides' have some room in common: a
// corner of either lies in the other, or their sides cross.
bool rectMeets(const QPolygonF &polygon, const std::vector<QLineF> &sides, const QRectF &rect)
{
    if (!polygon.boundingRect().intersects(rect))
        return false;
    for (const QPointF &corner :
         {rect.topLeft(), rect.topRight(), rect.bottomRight(), rect.bottomLeft()}) {
        if (polygon.containsPoint(corner, Qt::OddEvenFill))
            return true;
    }
    for (const QLineF &side : sides) {
        if (rect.contains(side.p1()))
            return true;
        for (const QLineF &edge : rectSides(rect)) {
            if (side.intersects(edge, nullptr) == QLineF::BoundedIntersection)
                return true;
        }
    }
    return false;
}

// The outline of 'board' as a polygon in millimetres; empty when it is
// missing or wrong.
QPolygonF outlinePolygon(const Board &board)
{
    if (board.outline.isEmpty() || outlineProblem(board.outline) != OutlineProblem::None)
        return QPolygonF();
    return outlinePath(board.outline).toFillPolygon();
}

bool placesPart(const Placement &placement, const Library &library, const QPolygonF &polygon,
                const std::vector<QLineF> &sides, const QSet<ObjectId> &chosen)
{
    if (placement.locked || library.findFootprint(placement.footprint) == nullptr)
        return false;
    // The parts beside the board need placing anyway: a choice adds to them.
    return chosen.contains(placement.id)
           || !rectInside(polygon, sides, placementBodyRect(placement, library));
}

// What the sheets say of where the connectors go.
struct ConnectorLayout
{
    // By component: -1 for the left side of the board, 1 for the right one;
    // none for a connector that may go to any.
    QHash<ObjectId, int> sides;
    // The components that stand side by side.
    QList<std::pair<ObjectId, ObjectId>> mates;
};

// The layout of the connectors of 'board' on the sheets of 'schematic'.
// Mates are the neighbours in a column or a row of the sheet, and the two
// connectors that bring the supply: on two nets of power symbols, each the
// nearest such one to the other, however far apart.
ConnectorLayout connectorLayout(const Schematic &schematic, const Board &board,
                                const Library &library)
{
    QHash<ObjectId, const Placement *> placements;
    for (const Placement &placement : board.placements)
        placements.insert(placement.component, &placement);

    QSet<QString> powerNets;
    for (const Sheet &sheet : schematic.sheets) {
        for (const PowerSymbol &power : sheet.powerSymbols)
            powerNets.insert(power.name);
    }

    ConnectorLayout result;
    for (const Sheet &sheet : schematic.sheets) {
        struct Drawn
        {
            ObjectId id;
            QPointF at;
            // The one net of power symbols it is on; empty when on none, or
            // on several: such a one has the whole supply by itself.
            QString supply;
        };
        std::vector<Drawn> drawn;
        for (const Component &component : sheet.components) {
            const Part *part = library.findPart(component.part);
            const Placement *placement = placements.value(component.id);
            if (part == nullptr || !part->connector || placement == nullptr)
                continue;
            QSet<QString> supplies;
            for (const QString &net : placement->padNets) {
                if (powerNets.contains(net))
                    supplies.insert(net);
            }
            drawn.push_back(Drawn{component.id, toMm(component.at),
                                  supplies.size() == 1 ? *supplies.cbegin() : QString()});
        }
        if (drawn.size() < 2)
            continue;

        const auto [left, right] =
            std::minmax_element(drawn.begin(), drawn.end(), [](const Drawn &a, const Drawn &b) {
                return a.at.x() < b.at.x();
            });
        const double from = left->at.x();
        const double width = right->at.x() - from;
        // All in one column tell no side.
        if (width > SHEET_NEAR) {
            for (const Drawn &one : drawn) {
                const double share = (one.at.x() - from) / width;
                if (share <= SIDE_SHARE)
                    result.sides.insert(one.id, -1);
                else if (share >= 1 - SIDE_SHARE)
                    result.sides.insert(one.id, 1);
            }
        }

        const auto join = [&result](const Drawn &a, const Drawn &b) {
            if (!result.mates.contains(std::make_pair(a.id, b.id))
                && !result.mates.contains(std::make_pair(b.id, a.id)))
                result.mates.append(std::make_pair(a.id, b.id));
        };
        // The next one down the column, or along the row.
        const auto next = [&drawn](const Drawn &one, bool column) {
            const Drawn *found = nullptr;
            double nearest = SHEET_NEAR;
            for (const Drawn &other : drawn) {
                const QPointF off = other.at - one.at;
                const double along = column ? off.y() : off.x();
                const double across = column ? off.x() : off.y();
                if (along > SHEET_LINE && along <= nearest && std::abs(across) <= SHEET_LINE) {
                    nearest = along;
                    found = &other;
                }
            }
            return found;
        };
        const auto otherSupply = [&drawn](const Drawn &one) {
            const Drawn *found = nullptr;
            double nearest = std::numeric_limits<double>::max();
            for (const Drawn &other : drawn) {
                const double apart = QLineF(one.at, other.at).length();
                if (!one.supply.isEmpty() && !other.supply.isEmpty()
                    && one.supply != other.supply && apart < nearest) {
                    nearest = apart;
                    found = &other;
                }
            }
            return found;
        };
        for (const Drawn &one : drawn) {
            for (const bool column : {true, false}) {
                if (const Drawn *other = next(one, column))
                    join(one, *other);
            }
            const Drawn *other = otherSupply(one);
            if (other != nullptr && otherSupply(*other) == &one)
                join(one, *other);
        }
    }
    return result;
}

// Where a part stands: the grid point its pad 1 lands on and its turn,
// in quarters clockwise.
struct PartPlace
{
    Point grid;
    int quarter = 0;
};

// Half the width and the height of 'pad' on a board where its part is turned
// by 'quarter', in millimetres.
QPointF padHalf(const Pad &pad, int quarter)
{
    const QPointF half(nmToMm(pad.sizeX) / 2, nmToMm(pad.sizeY) / 2);
    return quarter % 2 != 0 ? half.transposed() : half;
}

// A part to place, seen at each of its four turns.
struct Item
{
    int index = 0;
    int quarter0 = 0;
    bool connector = false;
    // From connectorLayout(): its side of the board, 0 for any, as for all
    // when some part stays on the board; the items it stands beside, and
    // the bodies of those of them that stay.
    int side = 0;
    std::vector<int> mates;
    std::vector<QRectF> fixedMates;
    // Its repeated circuit in Placer::m_circuits, -1 for none, the channel
    // it is in and which part of it.
    int circuit = -1;
    int channel = 0;
    int member = 0;
    QString footprint;
    // It covers LARGE_PART or more.
    bool large = false;
    // From its grid point: its own point (Placement::at), in nanometres;
    // what it covers and its pads, in millimetres.
    Point atFromGrid[QUARTERS];
    QRectF rect[QUARTERS];
    std::vector<QPointF> pads[QUARTERS];
    // padHalf() of each pad.
    std::vector<QPointF> padHalves[QUARTERS];
    // The net of each pad, -1 for none, and the nets it has, each once.
    std::vector<int> padNets;
    std::vector<int> nets;
    // In millimetres, by pad: the clearance its net's class asks
    // (copperClearance()); the pads that ask more than the rules, which are
    // kept apart by themselves (Placer::padsApart()).
    std::vector<double> padClearance;
    std::vector<int> strictPads;
    // It stood on the board, chosen to be placed again: where it stood, kept
    // when it is given no new place.
    bool stood = false;
    PartPlace original;
};

// A part moved to 'place', or put on the board there.
struct Move
{
    int item = 0;
    PartPlace place;
};

class Placer
{
public:
    // 'channels' are the repeatedChannels() of 'design'.
    Placer(const Design &design, const QSet<ObjectId> &movable, const QList<Channels> &channels,
           unsigned start)
        : m_design(design), m_library(design.library), m_start(start)
    {
        const Board &board = design.board;
        m_polygon = outlinePolygon(board);
        m_sides = polygonSides(m_polygon);
        m_bounds = m_polygon.boundingRect();
        // A part's pads go through the board: a keep-out on either side
        // keeps it out; a slot keeps it the edge clearance off too, as the
        // outline does.
        for (const Zone &zone : board.zones) {
            if (zone.kind != ZoneKind::Copper) {
                const QPolygonF area = toPolygon(zone.points);
                m_keepOuts.push_back(
                    {area, polygonSides(area), zone.kind == ZoneKind::Slot});
            }
        }
        m_step = std::max<Coord>(design.project.boardGridStep, 1);
        const Rules &rules = design.project.rules;
        m_easyGap =
            nmToMm(std::max(NEW_PLACEMENT_GAP, rules.defaultTrackWidth + 2 * rules.clearance));
        m_gap = std::max(LEAST_GAP, nmToMm(rules.clearance));
        m_margin = nmToMm(rules.edgeClearance);
        m_clearance = nmToMm(rules.clearance);
        m_trackReach = m_clearance + nmToMm(rules.defaultTrackWidth) / 2;
        m_escapeRoom =
            m_margin + ESCAPE_TRACKS * nmToMm(rules.defaultTrackWidth + rules.clearance);
        // The clearance copper of 'net' keeps, in millimetres: its class's,
        // as DRC asks between two nets (TrackClasses::clearanceBetween()
        // is the larger of the two), and never less than the rules'.
        const TrackClasses classes(design);
        const auto copperClearance = [&classes, &rules](const QString &net) {
            return nmToMm(std::max(rules.clearance, classes.clearance(net)));
        };

        QHash<ObjectId, QString> parts;
        for (const Sheet &sheet : design.schematic.sheets) {
            for (const Component &component : sheet.components)
                parts.insert(component.id, component.part);
        }
        const auto netIndex = [this](const QString &net) {
            if (net.isEmpty())
                return -1;
            const auto found = m_netIndex.constFind(net);
            if (found != m_netIndex.constEnd())
                return found.value();
            const int index = int(m_fixedPads.size());
            m_netIndex.insert(net, index);
            m_fixedPads.emplace_back();
            return index;
        };

        // What stays: the room taken by parts reaching onto the board, and
        // their pads on it, also of one over its edge, such as a socket; the
        // pads of parts beside it do not count until those are placed.
        const double half = m_gap / 2;
        for (int i = 0; i < board.placements.size(); ++i) {
            const Placement &placement = board.placements.at(i);
            if (movable.contains(placement.id))
                continue;
            const Footprint *footprint = m_library.findFootprint(placement.footprint);
            const QRectF rect = placementBodyRect(placement, m_library);
            const int quarter = (placement.rotation / 90) % QUARTERS;
            if (rect.intersects(m_bounds)) {
                m_fixedBodies.push_back(rect);
                m_rects.push_back(rect.adjusted(-half, -half, half, half));
                for (const Pad &pad : footprint != nullptr ? footprint->pads : QList<Pad>()) {
                    m_copper.push_back({toMm(placedPadPoint(placement, pad.at)),
                                        padHalf(pad, quarter),
                                        copperClearance(placement.padNets.value(pad.number))});
                }
            }
            if (footprint == nullptr)
                continue;
            if (rectInside(m_polygon, m_sides, rect))
                m_fixedMiddles.push_back(rect.center());
            for (const Pad &pad : footprint->pads) {
                const QPointF at = toMm(placedPadPoint(placement, pad.at));
                if (!m_polygon.containsPoint(at, Qt::OddEvenFill))
                    continue;
                const int net = netIndex(placement.padNets.value(pad.number));
                if (net >= 0)
                    m_fixedPads[net].push_back(at);
                m_obstaclePads.push_back({at, padHalf(pad, quarter), net});
            }
        }
        for (const MountingHole &hole : board.holes) {
            const double radius = nmToMm(holeOuterDiameter(hole)) / 2 + half;
            const QPointF at = toMm(hole.at);
            m_rects.push_back(QRectF(at - QPointF(radius, radius), at + QPointF(radius, radius)));
            m_fixedBodies.push_back(m_rects.back().adjusted(half, half, -half, -half));
            const double ring = nmToMm(holeOuterDiameter(hole)) / 2;
            m_copper.push_back({at, QPointF(ring, ring), copperClearance(hole.net)});
            const int net = netIndex(hole.net);
            if (net >= 0)
                m_fixedPads[net].push_back(at);
            m_obstaclePads.push_back({at, QPointF(ring, ring), net});
        }
        for (const Via &via : board.vias) {
            const double radius = nmToMm(via.size) / 2 + m_clearance;
            const QPointF at = toMm(via.at);
            m_rects.push_back(QRectF(at - QPointF(radius, radius), at + QPointF(radius, radius)));
            const double ring = nmToMm(via.size) / 2;
            m_copper.push_back({at, QPointF(ring, ring), copperClearance(via.net)});
        }
        for (const Track &track : board.tracks)
            m_lines.push_back({QLineF(toMm(track.from), toMm(track.to)), nmToMm(track.width) / 2,
                               copperClearance(track.net)});
        for (const WireLink &link : board.links)
            m_lines.push_back({QLineF(toMm(link.from), toMm(link.to)),
                               nmToMm(std::max(link.size, WIRE_LINK_WIRE)) / 2,
                               copperClearance(link.net)});

        // The parts to place, in the order of their designators.
        std::vector<int> order;
        for (int i = 0; i < board.placements.size(); ++i) {
            if (movable.contains(board.placements.at(i).id))
                order.push_back(i);
        }
        std::stable_sort(order.begin(), order.end(), [&board](int a, int b) {
            return designatorLess(board.placements.at(a).designator,
                                  board.placements.at(b).designator);
        });
        for (const int i : order) {
            const Placement &placement = board.placements.at(i);
            const Footprint &footprint = *m_library.findFootprint(placement.footprint);
            Item item;
            item.index = i;
            item.quarter0 = (placement.rotation / 90) % QUARTERS;
            item.stood =
                rectInside(m_polygon, m_sides, placementBodyRect(placement, m_library));
            item.original = PartPlace{placementGridPoint(placement, m_library), item.quarter0};
            const Part *part = m_library.findPart(parts.value(placement.component));
            item.connector = part != nullptr && part->connector;
            item.footprint = placement.footprint;
            for (int q = 0; q < QUARTERS; ++q) {
                Placement turned = placement;
                turned.rotation = q * 90;
                turned.at = Point();
                const Point grid = placementGridPoint(turned, m_library);
                const QPointF gridMm = toMm(grid);
                item.atFromGrid[q] = Point() - grid;
                item.rect[q] = placementBodyRect(turned, m_library).translated(-gridMm);
                for (const Pad &pad : footprint.pads) {
                    item.pads[q].push_back(toMm(placedPadPoint(turned, pad.at)) - gridMm);
                    item.padHalves[q].push_back(padHalf(pad, q));
                }
            }
            item.large = item.rect[0].width() * item.rect[0].height() >= LARGE_PART;
            for (const Pad &pad : footprint.pads) {
                const int net = netIndex(placement.padNets.value(pad.number));
                const double clearance = copperClearance(placement.padNets.value(pad.number));
                if (clearance > m_clearance)
                    item.strictPads.push_back(int(item.padNets.size()));
                item.padClearance.push_back(clearance);
                item.padNets.push_back(net);
                if (net >= 0 && std::find(item.nets.begin(), item.nets.end(), net) == item.nets.end())
                    item.nets.push_back(net);
            }
            m_items.push_back(item);
        }
        joinConnectors(design);
        joinChannels(design, channels);
        m_netItems.assign(m_fixedPads.size(), {});
        for (int i = 0; i < int(m_items.size()); ++i) {
            for (const int net : m_items[i].nets)
                m_netItems[net].push_back(i);
        }
        for (int net = 0; net < int(m_fixedPads.size()); ++net) {
            std::ptrdiff_t pads = std::ptrdiff_t(m_fixedPads[net].size());
            for (const int item : m_netItems[net]) {
                const std::vector<int> &padNets = m_items[item].padNets;
                pads += std::count(padNets.begin(), padNets.end(), net);
            }
            m_weights.push_back(
                pads > 1 ? std::min(1.0, FULL_WEIGHT_CONNECTIONS / double(pads - 1)) : 1.0);
        }
        m_first.assign(m_items.size(), 0);
        // Shuffled by hand, the same on any machine, unlike std::shuffle().
        std::mt19937 random(m_start);
        for (int i = 0; i < int(m_items.size()); ++i)
            m_rank.push_back(i);
        for (std::size_t i = m_rank.size(); i > 1; --i)
            std::swap(m_rank[i - 1], m_rank[random() % i]);
        m_edges.assign(m_fixedPads.size(), {});
        m_lengths.assign(m_fixedPads.size(), 0);
        clear();
        m_totalSteps = std::min(MOST_STEPS, STEPS_PER_PART * int(m_items.size()));
        m_progressTotal = int(m_items.size()) * SEED_WEIGHT + m_totalSteps / PROGRESS_EVERY;
    }

    // Puts the parts on the board one by one, anew while some are left
    // without room (SEED_TRIES), then anneals; false when 'progress' stopped
    // it.
    bool run(const std::function<bool(int, int)> &progress)
    {
        m_progress = progress;
        // The seed that left the fewest without room, the last of those alike.
        int fewest = -1;
        std::vector<PartPlace> places;
        std::vector<bool> active;
        std::vector<bool> kept;
        const auto takeBest = [&] {
            m_places = places;
            m_active = active;
            m_kept = kept;
            measureNets();
        };
        for (int k = 0; k < SEED_TRIES && fewest != 0; ++k) {
            clear();
            if (!seed()) {
                if (fewest >= 0)
                    takeBest();
                keepNotReached();
                giveWay();
                return false;
            }
            for (std::size_t i = 0; i < m_items.size(); ++i) {
                if (!m_active[i] || m_kept[i])
                    ++m_first[i];
            }
            const int without = withoutRoom();
            if (fewest < 0 || without <= fewest) {
                fewest = without;
                places = m_places;
                active = m_active;
                kept = m_kept;
            }
        }
        takeBest();
        // Those taken off by it look for another place, round the parts kept.
        if (giveWay() && !seed())
            return false;
        return anneal();
    }

    // How many parts found no room; one that had to stay where it stood with
    // another over it (covered()) counts as more than all the parts off the
    // board.
    int withoutRoom() const
    {
        int count = 0;
        for (int item = 0; item < int(m_items.size()); ++item) {
            if (!m_active[item])
                ++count;
            else if (m_kept[item])
                count += covered(item) ? 1 + int(m_items.size()) : 1;
        }
        return count;
    }

    // What the placing costs as it stands, in millimetres of ratsnest.
    double cost() const
    {
        double cost = 0;
        for (int net = 0; net < int(m_edges.size()); ++net) {
            cost += m_weights[net]
                    * (m_lengths[net] + PAD_COST * padHits(m_edges[net], net, {}));
            for (int other = net + 1; other < int(m_edges.size()); ++other)
                cost += crossingCost(net, other) * crossings(m_edges[net], m_edges[other]);
        }
        for (int item = 0; item < int(m_items.size()); ++item) {
            if (!m_active[item])
                continue;
            cost += ownCost(item, m_places[item]);
            for (int other = item + 1; other < int(m_items.size()); ++other) {
                if (m_active[other])
                    cost += pairCost(item, m_places[item], other, m_places[other]);
            }
        }
        for (const Circuit &circuit : m_circuits)
            cost += unlikeCost(circuit, {});
        return cost;
    }

    AutoplaceResult result() const
    {
        AutoplaceResult result;
        result.board = m_design.board;
        QSet<ObjectId> left;
        for (int i = 0; i < int(m_items.size()); ++i) {
            const Item &item = m_items[i];
            const ObjectId id = m_design.board.placements.at(item.index).id;
            // Kept where it stood, given no new place or not reached.
            if (m_kept[i])
                continue;
            if (!m_active[i]) {
                left.insert(id);
                continue;
            }
            const PartPlace &place = m_places[i];
            const int turns = (place.quarter - item.quarter0 + QUARTERS) % QUARTERS;
            for (int t = 0; t < turns; ++t)
                result.board = withPlacementsRotated(
                    result.board, {id}, result.board.placements.at(item.index).at);
            result.board.placements[item.index].at = place.grid + item.atFromGrid[place.quarter];
            ++result.placed;
        }
        result.left = int(left.size());
        if (!left.isEmpty())
            result.board = withPlacementsPacked(result.board, m_library, left, m_step);
        return result;
    }

private:
    // A track or a wire link that stays: half its width, and the clearance
    // of its net.
    struct Obstacle
    {
        QLineF line;
        double halfWidth = 0;
        double clearance = 0;
    };
    // Copper that stays round a point: a pad, a via, a hole's ring, as a
    // rectangle reaching 'half' to each side of it, and the clearance of its
    // net.
    struct Copper
    {
        QPointF at;
        QPointF half;
        double clearance = 0;
    };
    // A pad of what stays, on 'net' or on none (-1).
    struct FixedPad
    {
        QPointF at;
        QPointF half;
        int net = -1;
    };

    // Takes every part to place off the board.
    void clear()
    {
        m_places.assign(m_items.size(), PartPlace());
        m_active.assign(m_items.size(), false);
        m_kept.assign(m_items.size(), false);
        measureNets();
    }

    // The ratsnest of every net with the parts as they stand.
    void measureNets()
    {
        for (int net = 0; net < int(m_edges.size()); ++net) {
            m_edges[net] = netEdges(net, {});
            m_lengths[net] = edgesLength(m_edges[net]);
        }
    }

    // What a crossing of lines of two nets costs: by the lighter of them.
    double crossingCost(int net, int other) const
    {
        return CROSSING_COST * std::min(m_weights[net], m_weights[other]);
    }

    // How many of 'edges' a track along would run into the pad at 'at'
    // reaching 'half' to each side: they pass too near its middle, or the
    // middle line of a long one.
    int hits(const std::vector<QLineF> &edges, const QPointF &at, const QPointF &half) const
    {
        const double reach = std::min(half.x(), half.y()) + m_trackReach;
        const QPointF along(std::max(0.0, half.x() - half.y()),
                            std::max(0.0, half.y() - half.x()));
        int count = 0;
        for (const QLineF &edge : edges) {
            const double distance = along.isNull()
                                        ? pointLineDistance(at, edge)
                                        : linesDistance(QLineF(at - along, at + along), edge);
            count += distance < reach ? 1 : 0;
        }
        return count;
    }

    // How often 'edges' of 'net' run into pads of other nets or of none,
    // with the parts of 'moves' where they are moved.
    int padHits(const std::vector<QLineF> &edges, int net, const std::vector<Move> &moves) const
    {
        if (edges.empty())
            return 0;
        int count = 0;
        for (const FixedPad &pad : m_obstaclePads) {
            if (pad.net != net)
                count += hits(edges, pad.at, pad.half);
        }
        for (int item = 0; item < int(m_items.size()); ++item) {
            const PartPlace *place = placeOf(item, moves);
            if (place != nullptr)
                count += itemHits(edges, net, item, *place);
        }
        return count;
    }

    // The same for the pads of 'item' at 'place' alone.
    int itemHits(const std::vector<QLineF> &edges, int net, int item, const PartPlace &place) const
    {
        const Item &part = m_items[item];
        const QPointF at = toMm(place.grid);
        int count = 0;
        for (std::size_t p = 0; p < part.padNets.size(); ++p) {
            if (part.padNets[p] != net)
                count += hits(edges, at + part.pads[place.quarter][p],
                              part.padHalves[place.quarter][p]);
        }
        return count;
    }

    // Asks 'progress' with 'done' of the whole; false when it stops. What it
    // is told never goes back, though the parts are put on the board anew.
    bool goOn(int done)
    {
        m_progressDone = std::max(m_progressDone, std::min(done, m_progressTotal));
        return !m_progress || m_progress(m_progressDone, m_progressTotal);
    }

    QRectF covers(int item, const PartPlace &place) const
    {
        return m_items[item].rect[place.quarter].translated(toMm(place.grid));
    }

    // True when 'other', given a new place, comes too near 'item', kept
    // where it stood. Two parts kept stand as they did, however near.
    bool inTheWay(int other, int item) const
    {
        return m_kept[item] && m_active[other] && !m_kept[other]
               && !partsApart(item, m_places[item], other, m_places[other]);
    }

    // Some part is in the way of 'item'.
    bool covered(int item) const
    {
        for (int other = 0; other < int(m_items.size()); ++other) {
            if (inTheWay(other, item))
                return true;
        }
        return false;
    }

    // The parts that stood on the board and were not reached before a stop
    // are kept where they stood.
    void keepNotReached()
    {
        for (int item = 0; item < int(m_items.size()); ++item) {
            if (m_active[item] || !m_items[item].stood)
                continue;
            m_places[item] = m_items[item].original;
            m_active[item] = true;
            m_kept[item] = true;
        }
    }

    // The parts in the way of those kept where they stood give their new
    // places up: one that stood on the board goes back and is kept too, and
    // may have others in its way in turn; any other is taken off the board.
    // Each gives way once, so it ends. False when none was in the way.
    bool giveWay()
    {
        bool gave = false;
        for (bool changed = true; changed;) {
            changed = false;
            for (int item = 0; item < int(m_items.size()); ++item) {
                for (int other = 0; other < int(m_items.size()); ++other) {
                    if (!inTheWay(other, item))
                        continue;
                    m_kept[other] = m_items[other].stood;
                    m_active[other] = m_items[other].stood;
                    m_places[other] = m_items[other].original;
                    changed = true;
                }
            }
            gave = gave || changed;
        }
        if (gave)
            measureNets();
        return gave;
    }

    // The rectangle of copper of pad 'pad' of 'item' at 'place'.
    QRectF padRectAt(int item, const PartPlace &place, int pad) const
    {
        const Item &part = m_items[item];
        const QPointF at = toMm(place.grid) + part.pads[place.quarter][pad];
        const QPointF half = part.padHalves[place.quarter][pad];
        return QRectF(at - half, at + half);
    }

    // Two parts to place keep the least gap between them, and each pad
    // whose class asks more keeps that much from the pads of the other's
    // other nets, as DRC asks between two nets (the larger clearance).
    bool partsApart(int item, const PartPlace &place, int other, const PartPlace &otherPlace) const
    {
        if (covers(item, place)
                .adjusted(-m_gap, -m_gap, m_gap, m_gap)
                .intersects(covers(other, otherPlace)))
            return false;
        return padsApart(item, place, other, otherPlace)
               && padsApart(other, otherPlace, item, place);
    }

    // The pads of 'item' that ask more than the rules keep their clearance
    // from the pads of 'other'.
    bool padsApart(int item, const PartPlace &place, int other, const PartPlace &otherPlace) const
    {
        const Item &part = m_items[item];
        const Item &neighbour = m_items[other];
        for (const int pad : part.strictPads) {
            const QRectF copper = padRectAt(item, place, pad);
            for (int p = 0; p < int(neighbour.padNets.size()); ++p) {
                if (part.padNets[pad] >= 0 && part.padNets[pad] == neighbour.padNets[p])
                    continue;
                const double room = std::max(part.padClearance[pad], neighbour.padClearance[p]);
                if (copper.adjusted(-room, -room, room, room)
                        .intersects(padRectAt(other, otherPlace, p)))
                    return false;
            }
        }
        return true;
    }

    // Where 'item' stands in 'moves', else where it stands now; null when
    // it is in neither.
    const PartPlace *placeOf(int item, const std::vector<Move> &moves) const
    {
        for (const Move &move : moves) {
            if (move.item == item)
                return &move.place;
        }
        return m_active[item] ? &m_places[item] : nullptr;
    }

    // True when every part of 'moves' fits where it is moved: inside the
    // board, clear of what stays, of the other parts and of one another.
    bool fits(const std::vector<Move> &moves) const
    {
        const double half = m_gap / 2;
        for (std::size_t k = 0; k < moves.size(); ++k) {
            const QRectF rect = covers(moves[k].item, moves[k].place);
            if (!rectInside(m_polygon, m_sides,
                            rect.adjusted(-m_margin, -m_margin, m_margin, m_margin)))
                return false;
            for (const KeptOut &kept : m_keepOuts) {
                const double margin = kept.slot ? m_margin : 0;
                if (rectMeets(kept.area, kept.sides,
                              rect.adjusted(-margin, -margin, margin, margin)))
                    return false;
            }
            const QRectF room = rect.adjusted(-half, -half, half, half);
            for (const QRectF &other : m_rects) {
                if (room.intersects(other))
                    return false;
            }
            const int item = moves[k].item;
            const PartPlace &moved = moves[k].place;
            // The part as a whole keeps the clearance of what stays; each pad
            // whose class asks more keeps that.
            const auto keepsOff = [&](const QRectF &copper, double clearance) {
                for (const Obstacle &line : m_lines) {
                    if (lineRectDistance(line.line, copper)
                        < line.halfWidth + std::max(line.clearance, clearance))
                        return false;
                }
                for (const Copper &other : m_copper) {
                    const double apart = std::max(other.clearance, clearance);
                    const QPointF room = other.half + QPointF(apart, apart);
                    if (copper.intersects(QRectF(other.at - room, other.at + room)))
                        return false;
                }
                return true;
            };
            if (!keepsOff(rect, m_clearance))
                return false;
            for (const int pad : m_items[item].strictPads) {
                if (!keepsOff(padRectAt(item, moved, pad), m_items[item].padClearance[pad]))
                    return false;
            }
            for (int other = 0; other < int(m_items.size()); ++other) {
                if (other == item)
                    continue;
                const PartPlace *place = placeOf(other, moves);
                if (place != nullptr && !partsApart(item, moved, other, *place))
                    return false;
            }
        }
        return true;
    }

    // The ratsnest of 'net' with the parts of 'moves' where they are moved:
    // the shortest tree over its pads on the board.
    std::vector<QLineF> netEdges(int net, const std::vector<Move> &moves) const
    {
        std::vector<QPointF> points = m_fixedPads[net];
        for (const int item : m_netItems[net]) {
            const PartPlace *place = placeOf(item, moves);
            if (place == nullptr)
                continue;
            const Item &part = m_items[item];
            const QPointF at = toMm(place->grid);
            for (std::size_t p = 0; p < part.padNets.size(); ++p) {
                if (part.padNets[p] == net)
                    points.push_back(at + part.pads[place->quarter][p]);
            }
        }
        std::vector<QLineF> edges;
        const int n = int(points.size());
        if (n < 2)
            return edges;
        // Prim: each pad tied to the nearest one already in the tree.
        std::vector<bool> inTree(n, false);
        std::vector<double> nearest(n, std::numeric_limits<double>::max());
        std::vector<int> from(n, 0);
        int last = 0;
        inTree[0] = true;
        for (int added = 1; added < n; ++added) {
            int best = -1;
            for (int i = 0; i < n; ++i) {
                if (inTree[i])
                    continue;
                const double d = QLineF(points[last], points[i]).length();
                if (d < nearest[i]) {
                    nearest[i] = d;
                    from[i] = last;
                }
                if (best < 0 || nearest[i] < nearest[best])
                    best = i;
            }
            inTree[best] = true;
            edges.emplace_back(points[from[best]], points[best]);
            last = best;
        }
        return edges;
    }

    static double edgesLength(const std::vector<QLineF> &edges)
    {
        double length = 0;
        for (const QLineF &edge : edges)
            length += edge.length();
        return length;
    }

    // What two parts with their middles at 'a' and 'b' cost by standing in
    // line: less than nothing (LINED_GAIN), or nothing.
    static double linedCost(const QPointF &a, const QPointF &b)
    {
        const double dx = std::abs(a.x() - b.x());
        const double dy = std::abs(a.y() - b.y());
        const double apart = std::max(dx, dy);
        if (std::min(dx, dy) > LINED_OFF || apart > LINED_FAR)
            return 0;
        return -LINED_GAIN * std::min(1.0, (LINED_FAR - apart) / (LINED_FAR - LINED_NEAR));
    }

    // What 'a' and 'b' cost by standing closer than parts want to.
    double crowdedCost(const QRectF &a, const QRectF &b) const
    {
        const double gap = std::max({a.left() - b.right(), b.left() - a.right(),
                                     a.top() - b.bottom(), b.top() - a.bottom(), 0.0});
        return CROWDED_COST * std::max(0.0, m_easyGap - gap);
    }

    // What 'item' at 'place' and 'other' at 'otherPlace' cost together: out
    // of line, turned across one another, too close.
    double pairCost(int item, const PartPlace &place, int other, const PartPlace &otherPlace) const
    {
        const QRectF a = covers(item, place);
        const QRectF b = covers(other, otherPlace);
        double cost = linedCost(a.center(), b.center());
        if (m_items[item].footprint == m_items[other].footprint
            && place.quarter % 2 != otherPlace.quarter % 2)
            cost += ACROSS_COST;
        const std::vector<int> &mates = m_items[item].mates;
        if (std::find(mates.begin(), mates.end(), other) != mates.end())
            cost += mateCost(a, b);
        return cost + crowdedCost(a, b);
    }

    // What two connectors of one group cost, standing apart or out of line.
    static double mateCost(const QRectF &a, const QRectF &b)
    {
        const double dx = std::max({a.left() - b.right(), b.left() - a.right(), 0.0});
        const double dy = std::max({a.top() - b.bottom(), b.top() - a.bottom(), 0.0});
        const QPointF off = a.center() - b.center();
        const bool lined = std::min(std::abs(off.x()), std::abs(off.y())) <= LINED_OFF;
        return MATE_COST * std::max(0.0, dx + dy - MATE_GAP) + (lined ? 0 : OFF_LINE_COST);
    }

    // Takes the sides and the groups of the connectors from the sheets.
    void joinConnectors(const Design &design)
    {
        const ConnectorLayout layout =
            connectorLayout(design.schematic, design.board, m_library);
        QHash<ObjectId, int> items;
        for (int i = 0; i < int(m_items.size()); ++i) {
            const ObjectId component = design.board.placements.at(m_items[i].index).component;
            items.insert(component, i);
        }
        // Those that stay on the board.
        QHash<ObjectId, QRectF> fixed;
        for (const Placement &placement : design.board.placements) {
            const QRectF rect = placementBodyRect(placement, m_library);
            if (!items.contains(placement.component) && m_bounds.intersects(rect))
                fixed.insert(placement.component, rect);
        }
        // Parts that stay say by themselves where the rest goes.
        if (fixed.isEmpty()) {
            for (auto it = items.cbegin(); it != items.cend(); ++it)
                m_items[it.value()].side = layout.sides.value(it.key());
        }
        const auto join = [&](const ObjectId &one, const ObjectId &other) {
            const auto item = items.constFind(one);
            if (item == items.constEnd())
                return;
            if (items.contains(other))
                m_items[*item].mates.push_back(items.value(other));
            else if (fixed.contains(other))
                m_items[*item].fixedMates.push_back(fixed.value(other));
        };
        for (const auto &[one, other] : layout.mates) {
            join(one, other);
            join(other, one);
        }
    }

    // A part of a channel: an item, or one that stays (item -1), on the
    // board or 'away' beside it, where it stands for nothing.
    struct Member
    {
        int item = -1;
        bool away = false;
        QPointF middle;
        int quarter = 0;
    };
    // The channels of one repeated circuit, the parts alike at one index.
    using Circuit = std::vector<std::vector<Member>>;

    // Takes the repeated circuits that have parts to place, with those of
    // their parts that stay; without the channels that stay beside the board
    // whole, and none of a single channel then.
    void joinChannels(const Design &design, const QList<Channels> &repeated)
    {
        QHash<ObjectId, int> items;
        for (int i = 0; i < int(m_items.size()); ++i)
            items.insert(design.board.placements.at(m_items[i].index).id, i);
        QHash<ObjectId, const Placement *> placements;
        for (const Placement &placement : design.board.placements)
            placements.insert(placement.id, &placement);
        // Connectors of two channels of one circuit stand apart as those do.
        const auto unjoin = [this](int item) {
            std::vector<int> &mates = m_items[item].mates;
            mates.erase(std::remove_if(mates.begin(), mates.end(),
                                       [&](int mate) {
                                           return m_items[mate].circuit == m_items[item].circuit
                                                  && m_items[mate].channel != m_items[item].channel;
                                       }),
                        mates.end());
        };
        for (const Channels &found : repeated) {
            Circuit circuit;
            for (const QList<ObjectId> &ids : found.channels) {
                std::vector<Member> channel;
                for (const ObjectId &id : ids) {
                    Member member;
                    member.item = items.value(id, -1);
                    if (member.item < 0) {
                        const Placement &placement = *placements.value(id);
                        const QRectF rect = placementBodyRect(placement, m_library);
                        member.away = !rect.intersects(m_bounds);
                        member.middle = rect.center();
                        member.quarter = (placement.rotation / 90) % QUARTERS;
                    }
                    channel.push_back(member);
                }
                if (!std::all_of(channel.begin(), channel.end(),
                                 [](const Member &member) { return member.away; }))
                    circuit.push_back(channel);
            }
            bool moves = false;
            for (std::size_t c = 0; c < circuit.size() && circuit.size() > 1; ++c) {
                for (std::size_t m = 0; m < circuit[c].size(); ++m) {
                    if (circuit[c][m].item < 0)
                        continue;
                    Item &item = m_items[circuit[c][m].item];
                    item.circuit = int(m_circuits.size());
                    item.channel = int(c);
                    item.member = int(m);
                    moves = true;
                }
            }
            if (moves)
                m_circuits.push_back(circuit);
        }
        for (int i = 0; i < int(m_items.size()); ++i) {
            if (m_items[i].circuit >= 0)
                unjoin(i);
        }
    }

    // What the channels of 'circuit' cost by being unlike, 'moves' made;
    // the parts not on the board yet count for nothing.
    double unlikeCost(const Circuit &circuit, const std::vector<Move> &moves) const
    {
        struct Stand
        {
            bool known = false;
            QPointF middle;
            int quarter = 0;
        };
        const auto standOf = [&](const Member &member) {
            if (member.away)
                return Stand();
            if (member.item < 0)
                return Stand{true, member.middle, member.quarter};
            const PartPlace *place = placeOf(member.item, moves);
            if (place == nullptr)
                return Stand();
            return Stand{true, covers(member.item, *place).center(), place->quarter};
        };
        double cost = 0;
        // All in one row or one column: those off the column, and off the
        // row, of the first.
        const Stand first = standOf(circuit.front().front());
        int offColumn = 0;
        int offRow = 0;
        for (std::size_t c = 1; c < circuit.size() && first.known; ++c) {
            const Stand other = standOf(circuit[c].front());
            if (!other.known)
                continue;
            offColumn += int(std::abs(other.middle.x() - first.middle.x()) > LINED_OFF);
            offRow += int(std::abs(other.middle.y() - first.middle.y()) > LINED_OFF);
        }
        cost += CHANNELS_OFF_LINE_COST * std::min(offColumn, offRow);
        for (std::size_t c = 1; c < circuit.size(); ++c) {
            const Stand before = standOf(circuit[c - 1].front());
            const Stand after = standOf(circuit[c].front());
            if (!before.known || !after.known)
                continue;
            const QPointF apart = after.middle - before.middle;
            if (before.quarter != after.quarter)
                cost += UNLIKE_TURN_COST;
            for (std::size_t m = 1; m < circuit[c].size(); ++m) {
                const Stand one = standOf(circuit[c - 1][m]);
                const Stand other = standOf(circuit[c][m]);
                if (!one.known || !other.known)
                    continue;
                const QPointF off = other.middle - one.middle - apart;
                const double distance = off.manhattanLength();
                if (distance > LINED_OFF)
                    cost += std::min(UNLIKE_MOST, UNLIKE_COST + UNLIKE_MM_COST * distance);
                if (one.quarter != other.quarter)
                    cost += UNLIKE_TURN_COST;
            }
        }
        return cost;
    }

    // How much 'moves' change unlikeCost() of the circuits they touch.
    double unlikeChange(const std::vector<Move> &moves) const
    {
        double delta = 0;
        for (std::size_t k = 0; k < moves.size(); ++k) {
            const int circuit = m_items[moves[k].item].circuit;
            const bool counted =
                std::any_of(moves.begin(), moves.begin() + std::ptrdiff_t(k),
                            [&](const Move &move) { return m_items[move.item].circuit == circuit; });
            if (circuit >= 0 && !counted)
                delta += unlikeCost(m_circuits[circuit], moves)
                         - unlikeCost(m_circuits[circuit], {});
        }
        return delta;
    }

    // The items that may move of the channel of 'item', of its whole circuit,
    // or its likes in all the channels.
    std::vector<int> channelOf(int item) const
    {
        std::vector<int> result;
        for (const Member &member : m_circuits[m_items[item].circuit][m_items[item].channel]) {
            if (canMove(member.item))
                result.push_back(member.item);
        }
        return result;
    }
    std::vector<int> circuitOf(int item) const
    {
        std::vector<int> result;
        for (const std::vector<Member> &channel : m_circuits[m_items[item].circuit]) {
            for (const Member &member : channel) {
                if (canMove(member.item))
                    result.push_back(member.item);
            }
        }
        return result;
    }
    std::vector<int> likesOf(int item) const
    {
        std::vector<int> result;
        for (const std::vector<Member> &channel : m_circuits[m_items[item].circuit]) {
            const int like = channel[m_items[item].member].item;
            if (canMove(like))
                result.push_back(like);
        }
        return result;
    }
    bool canMove(int item) const { return item >= 0 && m_active[item] && !m_kept[item]; }

    // A channel that stands whole, for that of 'item', its first part, of
    // which nothing does; -1 when there is none.
    int modelFor(int item) const
    {
        const Item &own = m_items[item];
        if (own.circuit < 0 || own.member != 0)
            return -1;
        const Circuit &circuit = m_circuits[own.circuit];
        const auto stands = [this](const Member &member) {
            return !member.away && (member.item < 0 || m_active[member.item]);
        };
        if (std::any_of(circuit[own.channel].begin(), circuit[own.channel].end(), stands))
            return -1;
        for (int c = 0; c < int(circuit.size()); ++c) {
            if (std::all_of(circuit[c].begin(), circuit[c].end(), stands))
                return c;
        }
        return -1;
    }

    // True when the channel of 'item' is the one of its circuit that stands,
    // whole, and nothing of the others does.
    bool onlyWholeChannel(int item) const
    {
        const Item &own = m_items[item];
        if (own.circuit < 0)
            return false;
        const Circuit &circuit = m_circuits[own.circuit];
        for (int c = 0; c < int(circuit.size()); ++c) {
            for (const Member &member : circuit[c]) {
                if (member.item < 0 || m_kept[member.item]
                    || m_active[member.item] != (c == own.channel))
                    return false;
            }
        }
        return true;
    }

    // All channels of 'circuit', of which one stands (onlyWholeChannel()),
    // as that one in a row or a column, evenly, with the first of them at
    // the cheapest of 'points'; none when they fit at none, or when 'goOn',
    // asked at each try, stops it.
    std::vector<Move> cheapestRow(int circuit, const std::vector<Point> &points,
                                  const std::function<bool()> &goOn) const
    {
        const Circuit &channels = m_circuits[circuit];
        int model = 0;
        while (!m_active[channels[model].front().item])
            ++model;
        QRectF body;
        for (const Member &member : channels[model])
            body = body.united(covers(member.item, m_places[member.item]));
        const Point origin = m_places[channels[model].front().item].grid;
        std::vector<int> nets;
        std::vector<std::vector<QLineF>> edges;
        std::vector<Move> chosen;
        double best = std::numeric_limits<double>::max();
        for (const bool column : {true, false}) {
            const double length = column ? body.height() : body.width();
            const Coord closest =
                Coord(std::ceil((length + m_gap) / nmToMm(m_step) - LINED_OFF)) * m_step;
            for (int wider = 0; wider < ROW_PITCHES; ++wider) {
                const Coord pitch = closest + wider * m_step;
                if (nmToMm(pitch) * double(channels.size() - 1) + length
                    > (column ? m_bounds.height() : m_bounds.width()))
                    break;
                for (const Point &point : points) {
                    if (!goOn())
                        return {};
                    std::vector<Move> moves;
                    for (std::size_t c = 0; c < channels.size(); ++c) {
                        const Coord along = Coord(c) * pitch;
                        const Point shift =
                            point - origin + (column ? Point{0, along} : Point{along, 0});
                        for (std::size_t m = 0; m < channels[c].size(); ++m) {
                            const PartPlace &place = m_places[channels[model][m].item];
                            moves.push_back(Move{channels[c][m].item,
                                                 PartPlace{place.grid + shift, place.quarter}});
                        }
                    }
                    if (!fits(moves))
                        continue;
                    const double cost = change(moves, nets, edges);
                    if (cost < best) {
                        best = cost;
                        chosen = std::move(moves);
                    }
                }
            }
        }
        return chosen;
    }

    // The channel of 'item', its first part, as the channel 'model' stands,
    // 'item' at 'point'.
    std::vector<Move> channelAs(int item, int model, const Point &point) const
    {
        const Circuit &circuit = m_circuits[m_items[item].circuit];
        const auto standOf = [this](const Member &member) {
            return member.item < 0 ? std::make_pair(member.middle, member.quarter)
                                   : std::make_pair(covers(member.item, m_places[member.item]).center(),
                                                    m_places[member.item].quarter);
        };
        const auto [first, firstQuarter] = standOf(circuit[model].front());
        const QPointF shift = covers(item, PartPlace{point, firstQuarter}).center() - first;
        std::vector<Move> moves;
        for (std::size_t m = 0; m < circuit[model].size(); ++m) {
            const int own = circuit[m_items[item].channel][m].item;
            // One of its own that is away stays there.
            if (own < 0)
                continue;
            const auto [middle, quarter] = standOf(circuit[model][m]);
            moves.push_back(Move{own, PartPlace{snapped(middle + shift
                                                        - m_items[own].rect[quarter].center()),
                                                quarter}});
        }
        return moves;
    }

    // 'item' put as its like in the channel 'model' stands; nothing for the
    // first of a channel, or when some part it goes by is not on the board.
    std::vector<Move> asInChannel(int item, int model) const
    {
        const Item &own = m_items[item];
        const Circuit &circuit = m_circuits[own.circuit];
        if (own.member == 0 || model == own.channel)
            return {};
        std::vector<QPointF> middles;
        int quarter = 0;
        for (const Member *member : {&circuit[own.channel].front(), &circuit[model].front(),
                                     &circuit[model][own.member]}) {
            if (member->away || (member->item >= 0 && !m_active[member->item]))
                return {};
            middles.push_back(member->item < 0
                                  ? member->middle
                                  : covers(member->item, m_places[member->item]).center());
            quarter = member->item < 0 ? member->quarter : m_places[member->item].quarter;
        }
        const QPointF middle = middles[0] + middles[2] - middles[1];
        return {Move{item, PartPlace{snapped(middle - own.rect[quarter].center()), quarter}}};
    }

    // 'item' and the connectors of its group that may move.
    std::vector<int> groupOf(int item) const
    {
        std::vector<int> group{item};
        for (std::size_t k = 0; k < group.size(); ++k) {
            for (const int mate : m_items[group[k]].mates) {
                if (m_active[mate] && !m_kept[mate]
                    && std::find(group.begin(), group.end(), mate) == group.end())
                    group.push_back(mate);
            }
        }
        return group;
    }

    // How much 'moves' change what the parts cost two by two.
    double pairsChange(const std::vector<Move> &moves) const
    {
        double delta = 0;
        for (std::size_t k = 0; k < moves.size(); ++k) {
            const int item = moves[k].item;
            for (int other = 0; other < int(m_items.size()); ++other) {
                // Two parts moved together count once.
                const bool counted =
                    std::any_of(moves.begin(), moves.begin() + std::ptrdiff_t(k),
                                [other](const Move &move) { return move.item == other; });
                if (other == item || counted)
                    continue;
                if (const PartPlace *place = placeOf(other, moves))
                    delta += pairCost(item, moves[k].place, other, *place);
                if (m_active[item] && m_active[other])
                    delta -= pairCost(item, m_places[item], other, m_places[other]);
            }
        }
        return delta;
    }

    // What 'item' at 'place' costs by itself: out of line with the parts that
    // stay or too close to them and to the holes, a connector away from the
    // edge, from its side of the board and from those of its group that stay,
    // the pads of any other part too near the edge (ESCAPE_TRACKS).
    double ownCost(int item, const PartPlace &place) const
    {
        const QRectF rect = covers(item, place);
        double beside = 0;
        for (const QPointF &middle : m_fixedMiddles)
            beside += linedCost(rect.center(), middle);
        for (const QRectF &body : m_fixedBodies)
            beside += crowdedCost(rect, body);
        for (const QRectF &mate : m_items[item].fixedMates)
            beside += mateCost(rect, mate);
        if (m_items[item].side < 0)
            beside += SIDE_COST * (rect.left() - m_bounds.left());
        else if (m_items[item].side > 0)
            beside += SIDE_COST * (m_bounds.right() - rect.right());
        return beside + edgeCost(item, place);
    }

    // What 'item' at 'place' costs by the edge: a connector away from it,
    // the pads of any other part too near it.
    double edgeCost(int item, const PartPlace &place) const
    {
        if (!m_items[item].connector) {
            double cost = 0;
            const QPointF origin = toMm(place.grid);
            for (const QPointF &pad : m_items[item].pads[place.quarter]) {
                const QPointF at = origin + pad;
                double edge = std::numeric_limits<double>::max();
                for (const QLineF &side : m_sides)
                    edge = std::min(edge, pointLineDistance(at, side));
                cost += ESCAPE_COST * std::max(0.0, m_escapeRoom - edge);
            }
            return cost;
        }
        const QRectF rect = covers(item, place);
        double edge = std::numeric_limits<double>::max();
        for (const QLineF &side : m_sides)
            edge = std::min(edge, lineRectDistance(side, rect));
        return (m_items[item].circuit < 0 ? EDGE_COST : CHANNEL_EDGE_COST) * edge;
    }

    // How much 'moves' change the cost, and the new ratsnest of the nets
    // they touch.
    double change(const std::vector<Move> &moves, std::vector<int> &nets,
                  std::vector<std::vector<QLineF>> &edges) const
    {
        nets.clear();
        for (const Move &move : moves) {
            for (const int net : m_items[move.item].nets) {
                if (std::find(nets.begin(), nets.end(), net) == nets.end())
                    nets.push_back(net);
            }
        }
        edges.assign(nets.size(), {});
        double delta = 0;
        for (std::size_t a = 0; a < nets.size(); ++a) {
            edges[a] = netEdges(nets[a], moves);
            delta += m_weights[nets[a]] * (edgesLength(edges[a]) - m_lengths[nets[a]]);
        }
        for (std::size_t a = 0; a < nets.size(); ++a) {
            const std::vector<QLineF> &before = m_edges[nets[a]];
            for (int other = 0; other < int(m_edges.size()); ++other) {
                if (m_edges[other].empty()
                    || std::find(nets.begin(), nets.end(), other) != nets.end())
                    continue;
                delta += crossingCost(nets[a], other)
                         * (crossings(edges[a], m_edges[other])
                            - crossings(before, m_edges[other]));
            }
            for (std::size_t b = a + 1; b < nets.size(); ++b)
                delta += crossingCost(nets[a], nets[b])
                         * (crossings(edges[a], edges[b]) - crossings(before, m_edges[nets[b]]));
        }
        // Lines over pads: those of the nets moved, and those of the other
        // nets over the pads of the parts moved.
        for (std::size_t a = 0; a < nets.size(); ++a)
            delta += PAD_COST * m_weights[nets[a]]
                     * (padHits(edges[a], nets[a], moves)
                        - padHits(m_edges[nets[a]], nets[a], {}));
        for (int other = 0; other < int(m_edges.size()); ++other) {
            if (m_edges[other].empty() || std::find(nets.begin(), nets.end(), other) != nets.end())
                continue;
            int hit = 0;
            for (const Move &move : moves) {
                hit += itemHits(m_edges[other], other, move.item, move.place);
                if (m_active[move.item])
                    hit -= itemHits(m_edges[other], other, move.item, m_places[move.item]);
            }
            delta += PAD_COST * m_weights[other] * hit;
        }
        delta += pairsChange(moves) + unlikeChange(moves);
        for (const Move &move : moves) {
            delta += ownCost(move.item, move.place);
            if (m_active[move.item])
                delta -= ownCost(move.item, m_places[move.item]);
        }
        return delta;
    }

    void commit(const std::vector<Move> &moves, const std::vector<int> &nets,
                std::vector<std::vector<QLineF>> &edges)
    {
        for (const Move &move : moves) {
            m_places[move.item] = move.place;
            m_active[move.item] = true;
        }
        for (std::size_t a = 0; a < nets.size(); ++a) {
            m_lengths[nets[a]] = edgesLength(edges[a]);
            m_edges[nets[a]] = std::move(edges[a]);
        }
    }

    // How many of the nets of 'item' reach copper on the board.
    int ties(int item) const
    {
        int count = 0;
        for (const int net : m_items[item].nets) {
            bool reached = !m_fixedPads[net].empty();
            for (const int other : m_netItems[net])
                reached = reached || (other != item && m_active[other]);
            count += reached ? 1 : 0;
        }
        return count;
    }

    Point snapped(const QPointF &at) const
    {
        return Point{snapToGrid(mmToNm(at.x()), m_step), snapToGrid(mmToNm(at.y()), m_step)};
    }

    // Whether 'item' is put on the board before 'other', tied to what is
    // there by 'ties' and 'otherTies' nets: one left without room before,
    // one of a repeated circuit, then, at every other start, large ones, in an order of the start's own,
    // and the one tied more; at the others in an order of their own alone.
    // On a tight board the annealing moves the large parts little, so each
    // start has to put them down in another way.
    bool goesBefore(int item, int ties, int other, int otherTies) const
    {
        if (m_first[item] != m_first[other])
            return m_first[item] > m_first[other];
        // A repeated circuit takes the most room in one piece.
        const bool repeated = m_items[item].circuit >= 0;
        if (repeated != (m_items[other].circuit >= 0))
            return repeated;
        if (m_start % 2 == 1) {
            const bool large = m_items[item].large;
            if (large != m_items[other].large)
                return large;
            if (!large && ties != otherTies)
                return ties > otherTies;
        }
        return m_rank[item] < m_rank[other];
    }

    // Each part not on the board yet put where it costs least, in the order
    // of goesBefore(); one without room at any point tried (FINE_POINTS)
    // stays off it, or where it stood (Item::stood), though another may
    // cover it there (giveWay()).
    bool seed()
    {
        // The grid points tried, no more than SEED_POINTS of them.
        Coord step = m_step;
        const auto count = [this](Coord pitch) {
            return (m_bounds.width() / nmToMm(pitch) + 1) * (m_bounds.height() / nmToMm(pitch) + 1);
        };
        while (count(step) > SEED_POINTS)
            step += m_step;
        const Point first = snapped(m_bounds.topLeft());
        const auto gridPoints = [this, &first](Coord pitch) {
            std::vector<Point> points;
            for (Coord y = first.y; nmToMm(y) <= m_bounds.bottom(); y += pitch) {
                for (Coord x = first.x; nmToMm(x) <= m_bounds.right(); x += pitch)
                    points.push_back(Point{x, y});
            }
            return points;
        };
        const std::vector<Point> points = gridPoints(step);
        // Every point of the board's grid (FINE_POINTS), made when a part
        // finds no room on the coarser one: a pocket narrower than its step
        // may still hold it.
        Coord fineStep = m_step;
        while (fineStep < FINE_STEP && count(fineStep) > FINE_POINTS)
            fineStep += m_step;
        std::vector<Point> finePoints;

        std::vector<bool> tried = m_active;
        std::vector<int> nets;
        std::vector<std::vector<QLineF>> edges;
        // Whether 'progress' stopped the search of a place.
        bool stopped = false;
        int asked = 0;
        // Counts a try; asks 'progress' at every PROGRESS_EVERY of them, with
        // 'done' of the whole: a fine grid on a big board takes long.
        const auto goesOn = [&](int done) {
            stopped = stopped || (++asked % PROGRESS_EVERY == 0 && !goOn(done));
            return !stopped;
        };
        // The cheapest of 'candidates' where 'item' fits, at any turn, or at
        // that of 'model' with all its channel as that one stands
        // (channelAs()); none when it fits at none, or when 'progress'
        // stops it on the way (goesOn()).
        const auto cheapest = [&](int item, const std::vector<Point> &candidates, int done,
                                  int model = -1) {
            double best = std::numeric_limits<double>::max();
            std::vector<Move> chosen;
            for (const Point &point : candidates) {
                for (int q = 0; q < (model < 0 ? QUARTERS : 1); ++q) {
                    if (!goesOn(done))
                        return std::vector<Move>();
                    const std::vector<Move> moves =
                        model < 0 ? std::vector<Move>{Move{item, PartPlace{point, q}}}
                                  : channelAs(item, model, point);
                    if (!fits(moves))
                        continue;
                    const double cost =
                        change(moves, nets, edges)
                        + MIDDLE_COST
                              * QLineF(covers(item, moves.front().place).center(),
                                       m_bounds.center())
                                    .length();
                    if (cost < best) {
                        best = cost;
                        chosen = moves;
                    }
                }
            }
            return chosen;
        };
        // The rest of the repeated circuit being placed, one channel after
        // another.
        std::deque<int> rest;
        for (;;) {
            const int doneCount = int(std::count(tried.begin(), tried.end(), true));
            if (doneCount == int(m_items.size()))
                break;
            if (!goOn(doneCount * SEED_WEIGHT))
                return false;
            while (!rest.empty() && tried[rest.front()])
                rest.pop_front();
            int item = rest.empty() ? -1 : rest.front();
            if (rest.empty()) {
                int itemTies = -1;
                for (int i = 0; i < int(m_items.size()); ++i) {
                    if (tried[i])
                        continue;
                    const int t = ties(i);
                    if (item < 0 || goesBefore(i, t, item, itemTies)) {
                        item = i;
                        itemTies = t;
                    }
                }
                if (m_items[item].circuit >= 0) {
                    for (const std::vector<Member> &channel : m_circuits[m_items[item].circuit]) {
                        for (const Member &member : channel) {
                            if (member.item >= 0 && !tried[member.item])
                                rest.push_back(member.item);
                        }
                    }
                    item = rest.front();
                }
            }
            const int done = doneCount * SEED_WEIGHT;
            // A whole channel as one that stands already, where it fits.
            const int model = modelFor(item);
            if (model >= 0) {
                const std::vector<Move> channel = cheapest(item, points, done, model);
                if (stopped)
                    return false;
                if (!channel.empty()) {
                    change(channel, nets, edges);
                    commit(channel, nets, edges);
                    for (const Move &move : channel)
                        tried[move.item] = true;
                    continue;
                }
            }
            tried[item] = true;
            std::vector<Move> chosen = cheapest(item, points, done);
            if (chosen.empty() && !stopped && step > fineStep) {
                if (finePoints.empty())
                    finePoints = gridPoints(fineStep);
                chosen = cheapest(item, finePoints, done);
            }
            if (stopped)
                return false;
            // A part that stood on the board and finds no place keeps the
            // one it had, where the parts placed after it keep off it.
            if (chosen.empty() && m_items[item].stood) {
                chosen = {Move{item, m_items[item].original}};
                m_kept[item] = true;
            }
            if (!chosen.empty()) {
                change(chosen, nets, edges);
                commit(chosen, nets, edges);
            }
            // The first channel of a circuit stands: all of them in a row or
            // a column, where that fits.
            if (onlyWholeChannel(item)) {
                const std::vector<Move> row = cheapestRow(
                    m_items[item].circuit, points, [&] { return goesOn(done); });
                if (stopped)
                    return false;
                if (!row.empty()) {
                    change(row, nets, edges);
                    commit(row, nets, edges);
                    for (const Move &move : row)
                        tried[move.item] = true;
                }
            }
        }
        return true;
    }

    bool anneal()
    {
        // The parts kept where they stood are not moved.
        std::vector<int> placed;
        for (int i = 0; i < int(m_items.size()); ++i) {
            if (m_active[i] && !m_kept[i])
                placed.push_back(i);
        }
        if (placed.empty())
            return true;
        std::mt19937 random(m_start);
        const auto below = [&random](int n) {
            return std::uniform_int_distribution<int>(0, n - 1)(random);
        };
        const auto chance = [&random] {
            return std::uniform_real_distribution<double>(0, 1)(random);
        };
        const int span = int(std::max(m_bounds.width(), m_bounds.height()) / nmToMm(m_step));
        // A move of the annealing, shifting no further than 'reach' steps.
        const auto proposal = [&](int reach) {
            std::vector<Move> moves;
            const int item = placed[below(int(placed.size()))];
            const PartPlace &place = m_places[item];
            // A single part is never swapped.
            const double kind =
                placed.size() < 2 ? chance() * (SHIFT_SHARE + TURN_SHARE) : chance();
            if (kind < SHIFT_SHARE) {
                const int dx = below(2 * reach + 1) - reach;
                const int dy = below(2 * reach + 1) - reach;
                if (dx == 0 && dy == 0)
                    return moves;
                std::vector<int> along{item};
                if (m_items[item].circuit >= 0 && chance() < CHANNEL_SHARE) {
                    const int way = below(4);
                    if (way == 0)
                        return asInChannel(
                            item, below(int(m_circuits[m_items[item].circuit].size())));
                    along = way == 1 ? channelOf(item) : way == 2 ? likesOf(item) : circuitOf(item);
                } else if (!m_items[item].mates.empty() && chance() < GROUP_SHARE) {
                    along = groupOf(item);
                }
                for (const int one : along) {
                    const PartPlace &from = m_places[one];
                    moves.push_back(Move{one, PartPlace{from.grid + Point{dx * m_step, dy * m_step},
                                                        from.quarter}});
                }
                return moves;
            }
            if (kind < SHIFT_SHARE + TURN_SHARE) {
                // Turned about its middle.
                const int turns = 1 + below(QUARTERS - 1);
                const bool likes = m_items[item].circuit >= 0 && chance() < CHANNEL_SHARE;
                for (const int one : likes ? likesOf(item) : std::vector<int>{item}) {
                    const int quarter = (m_places[one].quarter + turns) % QUARTERS;
                    const QPointF middle = covers(one, m_places[one]).center();
                    moves.push_back(Move{
                        one, PartPlace{snapped(middle - m_items[one].rect[quarter].center()),
                                       quarter}});
                }
                return moves;
            }
            // Two swapped, middle for middle.
            const int other = placed[below(int(placed.size()))];
            if (other == item)
                return moves;
            const QPointF a = covers(item, place).center();
            const QPointF b = covers(other, m_places[other]).center();
            moves.push_back(Move{item, PartPlace{snapped(b - m_items[item].rect[place.quarter]
                                                                  .center()),
                                                 place.quarter}});
            const int otherQuarter = m_places[other].quarter;
            moves.push_back(Move{other, PartPlace{snapped(a - m_items[other].rect[otherQuarter]
                                                                   .center()),
                                                  otherQuarter}});
            return moves;
        };

        std::vector<int> nets;
        std::vector<std::vector<QLineF>> edges;
        // The temperature at first: about what a move changes.
        double sum = 0;
        int sampled = 0;
        for (int k = 0; k < SAMPLE_MOVES * 4 && sampled < SAMPLE_MOVES; ++k) {
            const std::vector<Move> moves = proposal(std::max(1, span / 4));
            if (moves.empty() || !fits(moves))
                continue;
            sum += std::abs(change(moves, nets, edges));
            ++sampled;
        }
        const double start = sampled > 0 && sum > 0 ? sum / sampled : 1.0;

        double cost = 0;
        double best = 0;
        std::vector<PartPlace> bestPlaces = m_places;
        const int seedDone = int(m_items.size()) * SEED_WEIGHT;
        bool stopped = false;
        for (int step = 0; step < m_totalSteps; ++step) {
            if (step % PROGRESS_EVERY == 0 && !goOn(seedDone + step / PROGRESS_EVERY)) {
                stopped = true;
                break;
            }
            const double done = double(step) / m_totalSteps;
            const double temperature = start * std::pow(FINAL_TEMPERATURE, done);
            const int reach = std::max(1, int(std::lround(span / 2.0 * (1 - done))));
            const std::vector<Move> moves = proposal(reach);
            if (moves.empty() || !fits(moves))
                continue;
            const double delta = change(moves, nets, edges);
            if (delta > 0 && chance() >= std::exp(-delta / temperature))
                continue;
            commit(moves, nets, edges);
            cost += delta;
            if (cost < best - 1e-9) {
                best = cost;
                bestPlaces = m_places;
            }
        }
        m_places = bestPlaces;
        measureNets();
        return !stopped;
    }

    const Design &m_design;
    const Library &m_library;
    // What the random moves of the annealing start from.
    unsigned m_start = 1;
    QPolygonF m_polygon;
    std::vector<QLineF> m_sides;
    // The keep-out areas and their sides.
    // The keep-out areas and the slots, with their sides.
    struct KeptOut
    {
        QPolygonF area;
        std::vector<QLineF> sides;
        bool slot = false;
    };
    std::vector<KeptOut> m_keepOuts;
    QRectF m_bounds;
    Coord m_step = 1;
    // In millimetres: the gap parts keep and the one they want, so that a
    // track fits between; from the edge; and the clearance of copper.
    double m_gap = 0;
    double m_easyGap = 0;
    double m_margin = 0;
    double m_clearance = 0;
    double m_trackReach = 0;
    // How far a pad of a part not a connector wants to be from the edge.
    double m_escapeRoom = 0;
    std::vector<FixedPad> m_obstaclePads;
    // What stays: the room it takes, its tracks and links, and its copper
    // round a point.
    std::vector<QRectF> m_rects;
    std::vector<Obstacle> m_lines;
    std::vector<Copper> m_copper;
    QHash<QString, int> m_netIndex;
    // By net: the pads of what stays, the parts to place on it.
    std::vector<std::vector<QPointF>> m_fixedPads;
    std::vector<std::vector<int>> m_netItems;
    // By net: how much it counts (FULL_WEIGHT_CONNECTIONS).
    std::vector<double> m_weights;
    // The middles of the parts that stay, which the others line up with, and
    // what those and the holes cover, which they keep off (crowdedCost()).
    std::vector<QPointF> m_fixedMiddles;
    std::vector<QRectF> m_fixedBodies;
    std::vector<Item> m_items;
    std::vector<Circuit> m_circuits;
    // How many times each part was left without room by a seed.
    std::vector<int> m_first;
    // The place of each part in the order of this start (goesBefore()).
    std::vector<int> m_rank;
    // Where each part stands, whether it is on the board yet, and whether it
    // was kept where it stood (Item::stood), given no new place or not
    // reached before a stop.
    std::vector<PartPlace> m_places;
    std::vector<bool> m_active;
    std::vector<bool> m_kept;
    // By net: its ratsnest now and how long that is.
    std::vector<std::vector<QLineF>> m_edges;
    std::vector<double> m_lengths;
    int m_totalSteps = 0;
    int m_progressTotal = 0;
    int m_progressDone = 0;
    std::function<bool(int, int)> m_progress;
};

} // namespace

bool betterPlacing(const PlacingScore &a, const PlacingScore &b)
{
    return std::tie(a.withoutRoom, a.unrouted, a.rest)
           < std::tie(b.withoutRoom, b.unrouted, b.rest);
}

QSet<ObjectId> partsToPlace(const Design &design, const QSet<ObjectId> &chosen)
{
    QSet<ObjectId> parts;
    const QPolygonF polygon = outlinePolygon(design.board);
    const std::vector<QLineF> sides = polygonSides(polygon);
    for (const Placement &placement : design.board.placements) {
        if (placesPart(placement, design.library, polygon, sides, chosen))
            parts.insert(placement.id);
    }
    return parts;
}

namespace {

// autoplaced() for the parts 'movable', their texts as they fall.
AutoplaceResult bestPlacing(const Design &design, const QSet<ObjectId> &movable,
                            const std::function<bool(int done, int total)> &progress,
                            const TrialWork &work)
{
    AutoplaceResult result;
    result.board = design.board;
    if (movable.isEmpty() || outlinePolygon(design.board).isEmpty())
        return result;
    // The tracks of all of them make room, as when they are taken off; those
    // of the parts that do not move come back (withTracksOfKept()).
    Design cleared = design;
    cleared.board = withoutTracks(design.board, tracksOfPads(design.board, design.library, movable));

    // Each placing, then its trial routing, takes a share of the whole.
    int base = 0;
    bool stopped = false;
    const auto part = [&progress, &base, &stopped](int done, int whole) {
        if (!progress)
            return true;
        if (stopped)
            return false;
        const int share = whole > 0 ? int(qint64(done) * PROGRESS_SHARE / whole) : 0;
        stopped = !progress(base + std::min(share, PROGRESS_SHARE), PROGRESS_WHOLE);
        return !stopped;
    };
    // Found once for all the placings: they hang on the connections alone.
    // Stopped there, the first placing stops at once.
    const QList<Channels> channels = repeatedChannels(cleared, [&part] { return part(0, 1); });
    // The placing the autorouter leaves least to do on wins, the first of
    // those alike; its trial tracks are not kept. With no trials the one that
    // costs least wins.
    bool trials = true;
    bool found = false;
    PlacingScore bestScore;
    const auto consider = [&](const AutoplaceResult &placed, const PlacingScore &score) {
        if (found && !betterPlacing(score, bestScore))
            return;
        found = true;
        bestScore = score;
        result = placed;
    };
    // The least work a finished trial took: the questions its routing asked
    // 'progress', which are the same on any machine.
    qint64 least = -1;
    for (int candidate = 0; candidate < CANDIDATES; ++candidate) {
        base = candidate * 2 * PROGRESS_SHARE;
        Placer placer(cleared, movable, channels, unsigned(candidate + 1));
        const bool finished = placer.run(part);
        if (!finished) {
            if (candidate == 0)
                result = placer.result();
            result.stopped = true;
            return result;
        }
        const AutoplaceResult placed = placer.result();
        PlacingScore score{placer.withoutRoom(), 0, placer.cost()};
        base += PROGRESS_SHARE;
        if (!trials) {
            consider(placed, score);
            continue;
        }
        Design trial = cleared;
        trial.board = placed.board;
        // The board's grid, or the least multiple of it that is coarse enough.
        const Coord step = std::max<Coord>(design.project.boardGridStep, 1);
        trial.project.boardGridStep =
            std::max<Coord>((TRIAL_LEAST_STEP + step - 1) / step, 1) * step;
        QElapsedTimer clock;
        clock.start();
        const qint64 limit =
            least < 0 ? work.most
                      : std::min(work.most, std::max(work.least, TRIAL_SLOWER * least));
        qint64 done = 0;
        bool tooSlow = false;
        const AutorouteResult routed = autorouted(trial, {}, [&](int step, int whole) {
            if (!part(step, whole))
                return false;
            ++done;
            tooSlow = done > limit || clock.elapsed() > TRIAL_SAFETY_MS;
            return !tooSlow;
        });
        if (routed.stopped && !tooSlow) {
            if (candidate == 0)
                result = placed;
            result.stopped = true;
            return result;
        }
        if (tooSlow) {
            // When the first does not route within its work, the board is too
            // big for trials.
            if (candidate == 0) {
                trials = false;
                consider(placed, score);
            }
            continue;
        }
        least = least < 0 ? done : std::min(least, done);
        score.unrouted = routed.unrouted;
        score.rest += (routed.links + routed.vias) * LINK_OR_VIA_WEIGHT;
        consider(placed, score);
    }
    return result;
}

// 'placed', made of the board of 'design' by moving the parts 'moved' and
// taking up the tracks of these and of others, with the tracks of the others
// back: the runs (tracksOfPads()) that end on no part moved, but for those
// too near a part moved, as DRC finds them.
Board withTracksOfKept(const Design &design, const Board &placed, const QSet<ObjectId> &moved)
{
    if (moved.isEmpty())
        return design.board;
    const QSet<ObjectId> gone = tracksOfPads(design.board, design.library, moved);
    Design whole = design;
    whole.board = placed;
    whole.board.tracks = design.board.tracks;
    whole.board.vias = design.board.vias;
    whole.board = withoutTracks(whole.board, gone);
    QSet<ObjectId> back;
    for (const Track &track : std::as_const(whole.board.tracks))
        back.insert(track.id);
    for (const Via &via : std::as_const(whole.board.vias))
        back.insert(via.id);
    for (const Track &track : placed.tracks)
        back.remove(track.id);
    for (const Via &via : placed.vias)
        back.remove(via.id);
    if (back.isEmpty())
        return whole.board;

    // Found also where the project does not check the clearance.
    whole.project.rules.clearanceLevel = CheckLevel::Error;
    QSet<ObjectId> tooNear;
    for (const DrcProblem &problem : drcProblems(whole)) {
        if ((problem.kind != DrcKind::Short && problem.kind != DrcKind::Clearance)
            || problem.items.size() != 2)
            continue;
        const ObjectId a = problem.items.first().id;
        const ObjectId b = problem.items.last().id;
        if (moved.contains(a) && back.contains(b))
            tooNear.insert(b);
        else if (moved.contains(b) && back.contains(a))
            tooNear.insert(a);
    }
    // A run goes whole, for a via of it as for a track.
    QSet<ObjectId> runs;
    for (const Track &track : std::as_const(whole.board.tracks)) {
        const bool atVia = std::any_of(
            whole.board.vias.cbegin(), whole.board.vias.cend(), [&](const Via &via) {
                return tooNear.contains(via.id) && (via.at == track.from || via.at == track.to);
            });
        if (back.contains(track.id) && !runs.contains(track.id)
            && (atVia || tooNear.contains(track.id)))
            runs.unite(trackRun(design.board, design.library, track.id));
    }
    return withoutTracks(whole.board, (runs & back) | tooNear);
}

} // namespace

AutoplaceResult autoplaced(const Design &design, const QSet<ObjectId> &chosen,
                           const std::function<bool(int done, int total)> &progress,
                           const TrialWork &work)
{
    const QSet<ObjectId> movable = partsToPlace(design, chosen);
    AutoplaceResult result = bestPlacing(design, movable, progress, work);
    QSet<ObjectId> moved = movable;
    for (int i = 0; i < int(design.board.placements.size()); ++i) {
        const Placement &before = design.board.placements.at(i);
        const Placement &after = result.board.placements.at(i);
        if (after.at == before.at && after.rotation == before.rotation)
            moved.remove(before.id);
    }
    result.board = withTracksOfKept(design, result.board, moved);
    // The texts not of those left beside the board or kept where they stood.
    Design done = design;
    done.board = result.board;
    result.board = withTextsClear(
        result.board, design.library, moved - partsToPlace(done, {}),
        ClearTexts::ToTheirParts, [&result, &progress] {
            if (!result.stopped && progress && !progress(PROGRESS_WHOLE - 1, PROGRESS_WHOLE))
                result.stopped = true;
            return !result.stopped;
        });
    return result;
}

} // namespace ppcb
