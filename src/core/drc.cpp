#include "drc.h"

#include "boardcopper.h"
#include "coppershape.h"
#include "footprintedit.h"
#include "joins.h"
#include "paint.h"
#include "ratsnest.h"
#include "trackedit.h"

#include <QHash>
#include <QLineF>
#include <QMap>
#include <QPainterPath>
#include <QPolygonF>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace ppcb {

namespace {

// Copper of the board, or a hole without a pad, as the checks measure it
// (CopperShape): a pad as it is, a track, or round about its middle a via
// or a hole.
struct Shape
{
    DrcItem item;
    // The placement a pad is of; null for others.
    ObjectId placement;
    bool top = false;
    bool bottom = false;
    CopperShape copper;
    // A hole without copper: kept clear of copper, never shorting it.
    bool hole = false;
};

// How many points along each side of a slot its width is measured from.
const int SLOT_WIDTH_SAMPLES = 16;

Point toNm(const QPointF &mm)
{
    return Point{mmToNm(mm.x()), mmToNm(mm.y())};
}

// The pad's name: the placement's designator and the pad's number.
QString padName(const Placement &placement, const Pad &pad)
{
    return placement.designator + QLatin1Char('.') + pad.number;
}


class Checker
{
public:
    explicit Checker(const Design &design)
        : m_design(design)
        , m_board(design.board)
        , m_rules(design.project.rules)
        , m_classes(design)
    {
        m_edge = boardEdgePath(m_board);
        m_edgeLines = boardEdgeLines(m_board);
        m_off = placementsOffBoard(m_board, design.library);
    }

    QList<DrcProblem> problems()
    {
        collectShapes();
        checkPairs();
        checkEdge();
        checkRings();
        checkWidths();
        checkDrills();
        checkUnrouted();
        checkKeepOuts();
        checkSlots();
        checkAreas();
        std::stable_sort(m_problems.begin(), m_problems.end(),
                         [](const DrcProblem &a, const DrcProblem &b) {
                             if (a.error != b.error)
                                 return a.error;
                             if (a.kind != b.kind)
                                 return int(a.kind) < int(b.kind);
                             if (a.at.y != b.at.y)
                                 return a.at.y < b.at.y;
                             return a.at.x < b.at.x;
                         });
        return m_problems;
    }

private:
    // A problem added at 'level': none when the check is off.
    DrcProblem *add(DrcKind kind, CheckLevel level, const Point &at)
    {
        if (level == CheckLevel::Off)
            return nullptr;
        DrcProblem problem;
        problem.kind = kind;
        problem.error = level == CheckLevel::Error;
        problem.at = at;
        m_problems.append(problem);
        return &m_problems.last();
    }

    bool onBoard(const QPointF &at) const
    {
        return m_edge.isEmpty() || m_edge.contains(at);
    }

    void collectShapes()
    {
        const bool top = copperOn(m_board.copper, BoardSide::Top);
        const bool bottom = copperOn(m_board.copper, BoardSide::Bottom);
        for (const Placement &placement : m_board.placements) {
            const Footprint *footprint = m_design.library.findFootprint(placement.footprint);
            if (footprint == nullptr || footprint->pads.isEmpty())
                continue;
            if (m_off.contains(placement.id)) {
                if (DrcProblem *problem =
                        add(DrcKind::OffBoard, CheckLevel::Warning, placement.at))
                    problem->name = placement.designator;
                continue;
            }
            for (const Pad &pad : footprint->pads) {
                const CopperSides sides = padCopperSides(pad.layers, placement.side);
                Shape shape;
                shape.item = DrcItem{DrcItem::Kind::Pad, placement.id, padName(placement, pad),
                                     placement.padNets.value(pad.number)};
                shape.placement = placement.id;
                shape.top = top && copperOn(sides, BoardSide::Top);
                shape.bottom = bottom && copperOn(sides, BoardSide::Bottom);
                shape.copper = placedPadCopper(placement, pad);
                m_shapes.append(shape);
                if (pad.hole > 0)
                    m_padHoles.append({placement, pad});
            }
        }
        for (const Track &track : m_board.tracks) {
            Shape shape;
            shape.item = DrcItem{DrcItem::Kind::Track, track.id, QString(), track.net};
            shape.top = track.side == BoardSide::Top;
            shape.bottom = track.side == BoardSide::Bottom;
            shape.copper =
                CopperShape::line(toMm(track.from), toMm(track.to), nmToMm(track.width) / 2);
            m_shapes.append(shape);
        }
        for (const Via &via : m_board.vias) {
            Shape shape;
            shape.item = DrcItem{DrcItem::Kind::Via, via.id, QString(), via.net};
            shape.top = top;
            shape.bottom = bottom;
            shape.copper = CopperShape::round(via.at, via.size);
            m_shapes.append(shape);
        }
        for (const WireLink &link : m_board.links) {
            for (const Point &end : {link.from, link.to}) {
                Shape shape;
                shape.item = DrcItem{DrcItem::Kind::LinkPad, link.id, link.designator, link.net};
                shape.top = top;
                shape.bottom = bottom;
                shape.copper = CopperShape::round(end, link.size);
                m_shapes.append(shape);
            }
        }
        for (const MountingHole &hole : m_board.holes) {
            Shape shape;
            // A hole without a ring as large as it is drilled.
            shape.copper = CopperShape::round(
                hole.at, hole.ring > 0 ? holeOuterDiameter(hole) : drilled(hole.drill));
            if (hole.ring > 0) {
                shape.item = DrcItem{DrcItem::Kind::HolePad, hole.id, QString(), hole.net};
                shape.top = holePadOn(m_board, hole, BoardSide::Top);
                shape.bottom = holePadOn(m_board, hole, BoardSide::Bottom);
            } else {
                shape.item = DrcItem{DrcItem::Kind::Hole, hole.id, QString(), QString()};
                shape.top = shape.bottom = true;
                shape.hole = true;
            }
            m_shapes.append(shape);
        }
    }

    // Copper of two nets, and copper and holes, on a side both are on.
    void checkPairs()
    {
        for (int i = 0; i < m_shapes.size(); ++i) {
            const Shape &a = m_shapes.at(i);
            for (int j = i + 1; j < m_shapes.size(); ++j) {
                const Shape &b = m_shapes.at(j);
                if (!((a.top && b.top) || (a.bottom && b.bottom)) || (a.hole && b.hole))
                    continue;
                // The pads of one part keep apart as its footprint has them.
                if (!a.placement.isNull() && a.placement == b.placement)
                    continue;
                const bool hole = a.hole || b.hole;
                // Copper of one net; copper of no net is a net of its own.
                if (!hole && a.item.net == b.item.net && !a.item.net.isEmpty())
                    continue;
                // The two pads of one wire link.
                if (a.item.id == b.item.id)
                    continue;
                const QLineF nearest = copperNearest(a.copper, b.copper);
                const double gap = nearest.length() - a.copper.radius - b.copper.radius;
                const Coord clearance =
                    hole ? m_rules.clearance
                         : m_classes.clearanceBetween(a.item.net, b.item.net);
                const Point at = toNm((nearest.p1() + nearest.p2()) / 2);
                DrcProblem *problem = nullptr;
                if (!hole && gap <= 0)
                    problem = add(DrcKind::Short, CheckLevel::Error, at);
                else if (gap < nmToMm(clearance))
                    problem = add(DrcKind::Clearance, m_rules.clearanceLevel, at);
                if (problem == nullptr)
                    continue;
                problem->items = {a.item, b.item};
                problem->actual = std::max<Coord>(0, mmToNm(gap));
                problem->required = clearance;
            }
        }
    }

    // Copper too near the edge of the board or of a slot, or off the board.
    void checkEdge()
    {
        if (m_edge.isEmpty())
            return;
        const double wanted = nmToMm(m_rules.edgeClearance);
        for (const Shape &shape : std::as_const(m_shapes)) {
            if (shape.hole)
                continue;
            QLineF nearest;
            double apart = std::numeric_limits<double>::max();
            for (const QPolygonF &edge : std::as_const(m_edgeLines)) {
                for (int i = 0; i + 1 < edge.size(); ++i) {
                    const QLineF line = copperNearest(
                        shape.copper, CopperShape::line(edge.at(i), edge.at(i + 1), 0));
                    if (line.length() < apart) {
                        apart = line.length();
                        nearest = line;
                    }
                }
            }
            const bool inside =
                std::all_of(shape.copper.core.cbegin(), shape.copper.core.cend(),
                            [this](const QPointF &corner) { return onBoard(corner); });
            const double gap = inside ? apart - shape.copper.radius : 0;
            if (gap >= wanted)
                continue;
            if (DrcProblem *problem =
                    add(DrcKind::EdgeClearance, m_rules.edgeClearanceLevel, toNm(nearest.p1()))) {
                problem->items = {shape.item};
                problem->actual = std::max<Coord>(0, mmToNm(gap));
                problem->required = m_rules.edgeClearance;
            }
        }
    }

    // The diameter 'diameter' is drilled with (drilledDiameter()).
    Coord drilled(Coord diameter) const { return drilledDiameter(diameter, m_rules); }

    // The copper round each hole, as large as it is drilled.
    void checkRings()
    {
        const auto check = [this](const DrcItem &item, const Point &at, Coord ring) {
            // A hole drilled larger than its copper leaves none.
            ring = std::max<Coord>(0, ring);
            if (ring >= m_rules.annularRing)
                return;
            if (DrcProblem *problem = add(DrcKind::AnnularRing, m_rules.annularRingLevel, at)) {
                problem->items = {item};
                problem->actual = ring;
                problem->required = m_rules.annularRing;
            }
        };
        for (const auto &[placement, pad] : std::as_const(m_padHoles)) {
            // Beside the hole, and at the ends of an oval one.
            const Point reach = holeReach(pad);
            const Coord across = std::min(pad.sizeX, pad.sizeY);
            const Coord along = std::max(pad.sizeX, pad.sizeY) - 2 * (reach.x + reach.y);
            check(DrcItem{DrcItem::Kind::Pad, placement.id, padName(placement, pad),
                          placement.padNets.value(pad.number)},
                  placedPadPoint(placement, pad.at),
                  (std::min(across, along) - drilled(pad.hole)) / 2);
        }
        for (const Via &via : m_board.vias)
            check(DrcItem{DrcItem::Kind::Via, via.id, QString(), via.net}, via.at,
                  (via.size - drilled(via.drill)) / 2);
        for (const WireLink &link : m_board.links) {
            check(DrcItem{DrcItem::Kind::LinkPad, link.id, link.designator, link.net}, link.from,
                  (link.size - drilled(link.drill)) / 2);
        }
        for (const MountingHole &hole : m_board.holes) {
            if (hole.ring > 0)
                check(DrcItem{DrcItem::Kind::HolePad, hole.id, QString(), hole.net}, hole.at,
                      (holeOuterDiameter(hole) - drilled(hole.drill)) / 2);
        }
    }

    // The tracks narrower than the class of their net that are laid for a
    // group of pins of a class as narrow as they are: each piece of narrow
    // copper between pads, tracks narrower than their net's class joined to
    // each other and by vias, reaches pads and only pads of that group.
    QSet<ObjectId> narrowGroupTracks() const
    {
        QSet<ObjectId> tracks;
        const QList<PinGroup> &groups = m_design.project.pinGroups;
        if (groups.isEmpty())
            return tracks;
        Board narrow = m_board;
        narrow.tracks.removeIf([this](const Track &track) {
            const NetClass *netClass = m_classes.of(track.net);
            return netClass == nullptr || track.width >= netClass->trackWidth || track.necked;
        });
        const QList<NetPad> pads = netPads(narrow, m_design.library);
        const auto onPadOf = [&pads](const Track &track, const Point &at) {
            for (int p = 0; p < pads.size(); ++p) {
                const NetPad &pad = pads.at(p);
                if (track.net == pad.net && (track.side == BoardSide::Top ? pad.top : pad.bottom)
                    && onPadSquare(pad.at, pad.sizeX, pad.sizeY, at))
                    return p;
            }
            return -1;
        };
        // The pieces: tracks joined where one ends on another or on a via,
        // but not on a pad, which parts them.
        Joins joins;
        for (int t = 0; t < narrow.tracks.size(); ++t)
            joins.add();
        for (int t = 0; t < narrow.tracks.size(); ++t) {
            const Track &track = narrow.tracks.at(t);
            for (const Point &end : {track.from, track.to}) {
                if (onPadOf(track, end) >= 0)
                    continue;
                for (int o = 0; o < narrow.tracks.size(); ++o) {
                    const Track &other = narrow.tracks.at(o);
                    if (o == t || other.net != track.net)
                        continue;
                    const bool onVia = std::any_of(
                        narrow.vias.cbegin(), narrow.vias.cend(), [&](const Via &via) {
                            return via.net == track.net && via.at == end
                                   && (other.from == end || other.to == end);
                        });
                    const bool onIt =
                        other.side == track.side
                        && QLineF(nearestOnPiece(toMm(other.from), toMm(other.to), toMm(end)),
                                  toMm(end))
                                   .length()
                               <= nmToMm(other.width) / 2;
                    if (onVia || onIt)
                        joins.join(t, o);
                }
            }
        }
        // The groups of the pads each piece reaches; -1 for a pad of none.
        QHash<int, QSet<int>> groupsOf;
        for (int t = 0; t < narrow.tracks.size(); ++t) {
            const Track &track = narrow.tracks.at(t);
            for (const Point &end : {track.from, track.to}) {
                const int p = onPadOf(track, end);
                if (p < 0)
                    continue;
                int of = -1;
                for (int g = 0; g < groups.size() && of < 0; ++g) {
                    if (groups.at(g).pins.contains(PinRef{pads.at(p).component, pads.at(p).number}))
                        of = g;
                }
                groupsOf[joins.root(t)].insert(of);
            }
        }
        for (int t = 0; t < narrow.tracks.size(); ++t) {
            const QSet<int> of = groupsOf.value(joins.root(t));
            if (of.size() != 1 || of.contains(-1))
                continue;
            const QString groupClass = groups.at(*of.cbegin()).netClass;
            for (const NetClass &netClass : m_design.project.netClasses) {
                if (netClass.name == groupClass
                    && narrow.tracks.at(t).width >= netClass.trackWidth)
                    tracks.insert(narrow.tracks.at(t).id);
            }
        }
        return tracks;
    }

    // Tracks narrower than the rules or their class allow; those of a group
    // of pins of a narrower class (narrowGroupTracks()) are held to it.
    void checkWidths()
    {
        const Coord narrowest = m_rules.trackWidths.isEmpty()
                                    ? 0
                                    : *std::min_element(m_rules.trackWidths.cbegin(),
                                                        m_rules.trackWidths.cend());
        const QSet<ObjectId> ofNarrowGroup = narrowGroupTracks();
        for (const Track &track : m_board.tracks) {
            const Point at = toNm((toMm(track.from) + toMm(track.to)) / 2);
            const NetClass *netClass = m_classes.of(track.net);
            DrcProblem *problem = nullptr;
            Coord required = 0;
            if (track.width < narrowest) {
                required = narrowest;
                problem = add(DrcKind::MinimumWidth, m_rules.minimumWidthLevel, at);
            } else if (netClass != nullptr && track.width < netClass->trackWidth
                       && !track.necked && !ofNarrowGroup.contains(track.id)) {
                required = netClass->trackWidth;
                problem = add(DrcKind::ClassWidth, m_rules.classWidthLevel, at);
            }
            if (problem == nullptr)
                continue;
            problem->items = {DrcItem{DrcItem::Kind::Track, track.id, QString(), track.net}};
            problem->actual = track.width;
            problem->required = required;
        }
    }

    // Diameters not in the drill set, when only those may be used.
    void checkDrills()
    {
        if (!m_rules.drillsOnly)
            return;
        // Each diameter, how many holes have it and where the first is.
        QMap<Coord, QPair<int, Point>> found;
        const auto take = [&found](Coord drill, const Point &at) {
            auto it = found.find(drill);
            if (it == found.end())
                found.insert(drill, qMakePair(1, at));
            else
                ++it->first;
        };
        for (const auto &[placement, pad] : std::as_const(m_padHoles))
            take(pad.hole, placedPadPoint(placement, pad.at));
        for (const Via &via : m_board.vias)
            take(via.drill, via.at);
        for (const WireLink &link : m_board.links) {
            take(link.drill, link.from);
            take(link.drill, link.to);
        }
        for (const MountingHole &hole : m_board.holes)
            take(hole.drill, hole.at);
        for (auto it = found.cbegin(); it != found.cend(); ++it) {
            if (m_rules.drills.contains(it.key()))
                continue;
            if (DrcProblem *problem =
                    add(DrcKind::DrillNotInSet, CheckLevel::Warning, it.value().second)) {
                problem->actual = it.key();
                problem->count = it.value().first;
            }
        }
    }

    void checkUnrouted()
    {
        for (const RatsnestLine &line :
             ratsnest(m_board, m_design.library, zoneFills(m_design), m_design.project)) {
            if (DrcProblem *problem =
                    add(DrcKind::Unrouted, CheckLevel::Warning,
                        toNm((toMm(line.from) + toMm(line.to)) / 2)))
                problem->name = line.net;
        }
    }

    // Copper and bodies of parts in keep-out areas on their sides.
    void checkKeepOuts()
    {
        for (const Zone &zone : m_board.zones) {
            if (zone.kind != ZoneKind::KeepOut)
                continue;
            const QPolygonF area = toPolygon(zone.points);
            const DrcItem areaItem{DrcItem::Kind::KeepOut, zone.id, QString(), QString()};
            const auto found = [&](const DrcItem &item, const QPointF &at) {
                if (DrcProblem *problem = add(DrcKind::KeepOut, CheckLevel::Error, toNm(at)))
                    problem->items = {item, areaItem};
            };
            const bool top = copperOn(zone.sides, BoardSide::Top);
            const bool bottom = copperOn(zone.sides, BoardSide::Bottom);
            for (const Shape &shape : std::as_const(m_shapes)) {
                if (shape.hole || !((shape.top && top) || (shape.bottom && bottom)))
                    continue;
                if (const std::optional<QPointF> at = copperInArea(area, shape.copper))
                    found(shape.item, *at);
            }
            for (const Placement &placement : m_board.placements) {
                if (!copperOn(zone.sides, placement.side))
                    continue;
                const QPolygonF body(placementBodyRect(placement, m_design.library));
                const QPolygonF over = body.intersected(area);
                if (!over.isEmpty())
                    found(DrcItem{DrcItem::Kind::Part, placement.id, placement.designator,
                                  QString()},
                          over.boundingRect().center());
            }
        }
    }

    // Slots narrower than a mill, and slots not wholly inside the outline.
    void checkSlots()
    {
        const QPolygonF outline = outlinePath(m_board.outline).toFillPolygon();
        for (const Zone &zone : m_board.zones) {
            if (zone.kind != ZoneKind::Slot)
                continue;
            const QPolygonF slot = toPolygon(zone.points);
            const int count = int(slot.size());
            const QList<DrcItem> items = {
                DrcItem{DrcItem::Kind::Slot, zone.id, QString(), QString()}};
            // The width across the slot from points along each side, inward
            // square to it, to the first side met; not where that is a side
            // next to it, as at a sharp corner the mill rounds anyway.
            double area = 0;
            for (int i = 0; i < count; ++i) {
                const QPointF &a = slot.at(i);
                const QPointF &b = slot.at((i + 1) % count);
                area += a.x() * b.y() - b.x() * a.y();
            }
            const QRectF bounds = slot.boundingRect();
            const double reach = bounds.width() + bounds.height() + 1;
            QLineF narrowest;
            double width = std::numeric_limits<double>::max();
            for (int i = 0; i < count; ++i) {
                const QPointF from = slot.at(i);
                const QPointF to = slot.at((i + 1) % count);
                const QLineF side(from, to);
                if (side.length() <= 0)
                    continue;
                const QPointF along = (to - from) / side.length();
                const QPointF inward =
                    area > 0 ? QPointF(-along.y(), along.x()) : QPointF(along.y(), -along.x());
                for (int k = 0; k < SLOT_WIDTH_SAMPLES; ++k) {
                    const QPointF start =
                        from + (to - from) * ((k + 0.5) / SLOT_WIDTH_SAMPLES);
                    const QLineF ray(start, start + inward * reach);
                    double first = std::numeric_limits<double>::max();
                    int firstSide = -1;
                    for (int j = 0; j < count; ++j) {
                        if (j == i)
                            continue;
                        QPointF hit;
                        const QLineF other(slot.at(j), slot.at((j + 1) % count));
                        if (ray.intersects(other, &hit) != QLineF::BoundedIntersection)
                            continue;
                        const double apart = QLineF(start, hit).length();
                        if (apart < first) {
                            first = apart;
                            firstSide = j;
                        }
                    }
                    const bool next = firstSide == (i + 1) % count
                                      || firstSide == (i + count - 1) % count;
                    if (firstSide >= 0 && !next && first < width) {
                        width = first;
                        narrowest = QLineF(start, start + inward * first);
                    }
                }
            }
            if (width < nmToMm(SLOT_MIN_WIDTH)) {
                if (DrcProblem *problem = add(DrcKind::SlotWidth, CheckLevel::Warning,
                                              toNm(narrowest.center()))) {
                    problem->items = items;
                    problem->actual = mmToNm(width);
                    problem->required = SLOT_MIN_WIDTH;
                }
            }
            if (outline.isEmpty())
                continue;
            std::optional<QPointF> out;
            for (const QPointF &corner : slot) {
                if (!outline.containsPoint(corner, Qt::OddEvenFill)) {
                    out = corner;
                    break;
                }
            }
            for (int i = 0; !out && i < count; ++i) {
                for (int j = 0; !out && j + 1 < outline.size(); ++j) {
                    const QLineF line = piecesNearest(slot.at(i), slot.at((i + 1) % count),
                                                      outline.at(j), outline.at(j + 1));
                    if (line.length() == 0)
                        out = line.p1();
                }
            }
            if (out) {
                if (DrcProblem *problem = add(DrcKind::SlotOutside, CheckLevel::Error, toNm(*out)))
                    problem->items = items;
            }
        }
    }

    // Copper areas of other nets, or of no net, overlapping on a side with
    // copper.
    void checkAreas()
    {
        const QList<Zone> &zones = m_board.zones;
        const auto item = [](const Zone &zone) {
            return DrcItem{DrcItem::Kind::Area, zone.id, QString(), zone.net};
        };
        for (int i = 0; i < zones.size(); ++i) {
            const Zone &a = zones.at(i);
            if (a.kind != ZoneKind::Copper || !copperOn(m_board.copper, zoneSide(a)))
                continue;
            for (int j = i + 1; j < zones.size(); ++j) {
                const Zone &b = zones.at(j);
                if (b.kind != ZoneKind::Copper || zoneSide(b) != zoneSide(a)
                    || (!a.net.isEmpty() && a.net == b.net))
                    continue;
                QPainterPath first;
                first.addPolygon(toPolygon(a.points));
                first.closeSubpath();
                QPainterPath second;
                second.addPolygon(toPolygon(b.points));
                second.closeSubpath();
                const QPainterPath both = first.intersected(second);
                if (both.isEmpty())
                    continue;
                if (DrcProblem *problem = add(DrcKind::AreasOverlap, CheckLevel::Error,
                                              toNm(both.boundingRect().center())))
                    problem->items = {item(a), item(b)};
            }
        }
    }

    const Design &m_design;
    const Board &m_board;
    const Rules &m_rules;
    const TrackClasses m_classes;
    // The edge of the board (boardEdgePath()) and its lines.
    QPainterPath m_edge;
    QList<QPolygonF> m_edgeLines;
    // The placements wholly off the board (placementsOffBoard()).
    QSet<ObjectId> m_off;
    QList<Shape> m_shapes;
    // The pads with holes of the placements on the board.
    QList<QPair<Placement, Pad>> m_padHoles;
    QList<DrcProblem> m_problems;
};

} // namespace

QList<DrcProblem> drcProblems(const Design &design)
{
    return Checker(design).problems();
}

} // namespace ppcb
