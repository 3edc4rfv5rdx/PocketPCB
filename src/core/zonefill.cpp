#include "zonefill.h"

#include "boardcopper.h"
#include "paint.h"
#include "trackedit.h"

#include <QLineF>
#include <QPainterPathStroker>
#include <QPolygonF>

#include <algorithm>
#include <cmath>

namespace ppcb {

namespace {

// Corners of the polygons standing for round copper, all round; drawn
// outside the circle, so that a gap kept from them is kept from the circle.
constexpr int ROUND_CORNERS = 32;

// The arc of 'radius' about 'center' from 'from' to 'to' radians, in
// 'corners' steps, its corners outside the circle; appended to 'polygon'.
void addArc(QPolygonF &polygon, const QPointF &center, double radius, double from, double to,
            int corners)
{
    const double outer = radius / std::cos(M_PI / ROUND_CORNERS);
    for (int i = 0; i <= corners; ++i) {
        const double angle = from + (to - from) * i / corners;
        polygon.append(center + QPointF(std::cos(angle), std::sin(angle)) * outer);
    }
}

// A rectangle 'width' by 'height' about 'center' with its corners rounded
// by 'radius', no more than half its narrower side.
QPolygonF roundedRect(const QPointF &center, double width, double height, double radius)
{
    radius = std::min(radius, std::min(width, height) / 2);
    const double x = width / 2 - radius;
    const double y = height / 2 - radius;
    const int quarter = ROUND_CORNERS / 4;
    QPolygonF polygon;
    addArc(polygon, center + QPointF(x, y), radius, 0, M_PI / 2, quarter);
    addArc(polygon, center + QPointF(-x, y), radius, M_PI / 2, M_PI, quarter);
    addArc(polygon, center + QPointF(-x, -y), radius, M_PI, 3 * M_PI / 2, quarter);
    addArc(polygon, center + QPointF(x, -y), radius, 3 * M_PI / 2, 2 * M_PI, quarter);
    return polygon;
}

// A line from 'from' to 'to' with round ends of 'radius'.
QPolygonF roundLine(const QPointF &from, const QPointF &to, double radius)
{
    const double along = std::atan2(to.y() - from.y(), to.x() - from.x());
    const int half = ROUND_CORNERS / 2;
    QPolygonF polygon;
    addArc(polygon, to, radius, along - M_PI / 2, along + M_PI / 2, half);
    addArc(polygon, from, radius, along + M_PI / 2, along + 3 * M_PI / 2, half);
    return polygon;
}

// The copper of 'pad' grown by 'gap' all round.
QPolygonF padGrown(const CopperPad &pad, double gap)
{
    const double width = nmToMm(pad.sizeX);
    const double height = nmToMm(pad.sizeY);
    const double corner = pad.shape == PadShape::Rect ? 0 : std::min(width, height) / 2;
    return roundedRect(toMm(pad.at), width + 2 * gap, height + 2 * gap, corner + gap);
}

void addClosed(QPainterPath &path, const QPolygonF &polygon)
{
    path.addPolygon(polygon);
    path.closeSubpath();
}

class Filler
{
public:
    explicit Filler(const Design &design)
        : m_design(design)
        , m_board(design.board)
        , m_rules(design.project.rules)
        , m_classes(design)
    {
        // The board between its edge and its slots' edges.
        const QPainterPath outline = boardEdgePath(m_board);
        const double edge = nmToMm(m_rules.edgeClearance);
        if (outline.isEmpty() || edge <= 0) {
            m_inside = outline;
            return;
        }
        QPainterPathStroker stroker;
        stroker.setWidth(2 * edge);
        stroker.setJoinStyle(Qt::RoundJoin);
        m_inside = outline.subtracted(stroker.createStroke(outline));
    }

    QList<ZoneFill> fills()
    {
        QList<ZoneFill> result;
        for (const Zone &zone : m_board.zones) {
            if (zone.kind != ZoneKind::Copper || zone.points.size() < 3
                || !copperOn(m_board.copper, zoneSide(zone)))
                continue;
            ZoneFill fill{zone.id, zoneSide(zone), zone.net, QPainterPath(), filled(zone, result)};
            fill.copper.setFillRule(Qt::OddEvenFill);
            for (const FillPiece &piece : std::as_const(fill.pieces))
                fill.copper.addPath(piece.path());
            if (!fill.pieces.isEmpty())
                result.append(fill);
        }
        return result;
    }

private:
    // The fill of 'zone', clear of the fills 'earlier' of the areas before
    // it.
    QList<FillPiece> filled(const Zone &zone, const QList<ZoneFill> &earlier) const
    {
        const BoardSide side = zoneSide(zone);
        QPainterPath area;
        addClosed(area, toPolygon(zone.points));
        if (!m_board.outline.isEmpty())
            area = area.intersected(m_inside);
        // The keep-out areas on its side left out, up to their edges.
        QPainterPath keptOut;
        for (const Zone &other : m_board.zones) {
            if (other.kind == ZoneKind::KeepOut && copperOn(other.sides, side))
                addClosed(keptOut, toPolygon(other.points));
        }
        if (!keptOut.isEmpty()) {
            keptOut.setFillRule(Qt::WindingFill);
            area = area.subtracted(keptOut);
        }
        if (area.isEmpty())
            return {};

        const bool netted = !zone.net.isEmpty();
        const auto ours = [&zone, netted](const QString &net) {
            return netted && net == zone.net;
        };
        const Coord own = std::max(zone.clearance, m_classes.clearance(zone.net));
        const auto gapTo = [this, own](const QString &net) {
            return nmToMm(std::max(own, m_classes.clearance(net)));
        };
        const NetClass *netClass = m_classes.of(zone.net);
        const double spoke =
            nmToMm(netClass != nullptr ? netClass->trackWidth : m_rules.defaultTrackWidth);

        // Copper of other nets and holes without a pad, grown by their gaps;
        // the gaps round the pads of the area's net; the spokes across them;
        // the points of copper of its net a piece kept must reach.
        QPainterPath others;
        QPainterPath gaps;
        QPainterPath spokes;
        QList<QPointF> anchors;
        for (const CopperPad &pad : copperPads(m_board, m_design.library, side)) {
            if (!ours(pad.net)) {
                addClosed(others, padGrown(pad, gapTo(pad.net)));
                continue;
            }
            anchors.append(toMm(pad.at));
            if (pad.kind != CopperPad::Kind::Part && pad.kind != CopperPad::Kind::Link)
                continue;
            const double gap = nmToMm(own);
            addClosed(gaps, padGrown(pad, gap));
            // One bar each way through the middle, over the gap into the
            // copper by a spoke's width.
            const QPointF at = toMm(pad.at);
            const double reachX = nmToMm(pad.sizeX) / 2 + gap + spoke;
            const double reachY = nmToMm(pad.sizeY) / 2 + gap + spoke;
            spokes.addRect(QRectF(at.x() - reachX, at.y() - spoke / 2, 2 * reachX, spoke));
            spokes.addRect(QRectF(at.x() - spoke / 2, at.y() - reachY, spoke, 2 * reachY));
        }
        for (const Track &track : m_board.tracks) {
            if (track.side != side)
                continue;
            const QPointF from = toMm(track.from);
            const QPointF to = toMm(track.to);
            if (ours(track.net)) {
                anchors << from << to << (from + to) / 2;
                continue;
            }
            addClosed(others, roundLine(from, to, nmToMm(track.width) / 2 + gapTo(track.net)));
        }
        const double holeGap = nmToMm(std::max(own, m_rules.clearance));
        for (const MountingHole &hole : m_board.holes) {
            if (hole.ring > 0)
                continue;
            CopperPad bare;
            bare.at = hole.at;
            bare.sizeX = bare.sizeY = drilledDiameter(hole.drill, m_rules);
            addClosed(others, padGrown(bare, holeGap));
        }
        others.setFillRule(Qt::WindingFill);
        gaps.setFillRule(Qt::WindingFill);
        spokes.setFillRule(Qt::WindingFill);

        QPainterPath room = area.subtracted(others);
        // The fills of the areas drawn before it of other nets, or of no net,
        // on its side, grown by the gap: of two areas that overlap, the one
        // drawn later gives way.
        for (const ZoneFill &before : earlier) {
            if (before.side != side || (netted && before.net == zone.net))
                continue;
            const Zone *other = findById(m_board.zones, before.zone);
            const double gap = std::max(gapTo(before.net),
                                        other != nullptr ? nmToMm(other->clearance) : 0.0);
            QPainterPathStroker stroker;
            stroker.setWidth(2 * gap);
            stroker.setJoinStyle(Qt::RoundJoin);
            stroker.setCapStyle(Qt::RoundCap);
            room = room.subtracted(before.copper.united(stroker.createStroke(before.copper)));
        }
        QPainterPath copper = room.subtracted(gaps);
        if (!spokes.isEmpty())
            copper = copper.united(room.intersected(spokes));
        copper = copper.simplified();

        const QList<FillPiece> all = fillPieces(copper);
        QList<FillPiece> kept;
        for (const FillPiece &piece : all) {
            const bool reached = !netted
                                 || std::any_of(anchors.cbegin(), anchors.cend(),
                                                [&piece](const QPointF &at) {
                                                    return piece.contains(at);
                                                });
            if (reached)
                kept.append(piece);
        }
        // An area no piece of which reaches its net yet keeps them all, to
        // be joined to it.
        return kept.isEmpty() ? all : kept;
    }

    const Design &m_design;
    const Board &m_board;
    const Rules &m_rules;
    const TrackClasses m_classes;
    // The outline less the edge clearance; empty without an outline.
    QPainterPath m_inside;
};

} // namespace

QPainterPath FillPiece::path() const
{
    QPainterPath result;
    result.setFillRule(Qt::OddEvenFill);
    addClosed(result, outer);
    for (const QPolygonF &hole : holes)
        addClosed(result, hole);
    return result;
}

bool FillPiece::contains(const QPointF &at) const
{
    if (!outer.containsPoint(at, Qt::OddEvenFill))
        return false;
    return std::none_of(holes.cbegin(), holes.cend(), [&at](const QPolygonF &hole) {
        return hole.containsPoint(at, Qt::OddEvenFill);
    });
}

std::vector<char> FillPiece::containsRow(double y, const std::vector<double> &xs) const
{
    std::vector<char> inside(xs.size(), 0);
    std::vector<double> crossings;
    // The points within 'ring' set to 'value', an edge counted where
    // QPolygonF::containsPoint() counts it: from its upper end to short of
    // its lower one, and a point on it as past it.
    const auto mark = [&](const QPolygonF &ring, char value) {
        crossings.clear();
        for (int i = 0; i < ring.size(); ++i) {
            QPointF a = ring.at(i);
            QPointF b = ring.at((i + 1) % ring.size());
            if (qFuzzyCompare(a.y(), b.y()))
                continue;
            if (b.y() < a.y())
                std::swap(a, b);
            if (y >= a.y() && y < b.y())
                crossings.push_back(a.x() + (b.x() - a.x()) / (b.y() - a.y()) * (y - a.y()));
        }
        std::sort(crossings.begin(), crossings.end());
        for (std::size_t i = 0; i + 1 < crossings.size(); i += 2) {
            const auto from = std::lower_bound(xs.begin(), xs.end(), crossings[i]);
            const auto to = std::lower_bound(from, xs.end(), crossings[i + 1]);
            std::fill(inside.begin() + (from - xs.begin()), inside.begin() + (to - xs.begin()),
                      value);
        }
    };
    mark(outer, 1);
    for (const QPolygonF &hole : holes)
        mark(hole, 0);
    return inside;
}

bool joinedByFill(const QList<ZoneFill> &fills, const QString &net, BoardSide side,
                  const Point &at)
{
    return !net.isEmpty()
           && std::any_of(fills.cbegin(), fills.cend(), [&](const ZoneFill &fill) {
                  return fill.net == net && fill.side == side
                         && std::any_of(fill.pieces.cbegin(), fill.pieces.cend(),
                                        [&at](const FillPiece &piece) {
                                            return piece.contains(toMm(at));
                                        });
              });
}

QList<FillPiece> fillPieces(const QPainterPath &copper)
{
    const QList<QPolygonF> rings = copper.toSubpathPolygons();
    // How many other rings hold each: an even number for an outer edge.
    QList<int> depth(rings.size(), 0);
    for (int i = 0; i < rings.size(); ++i) {
        if (rings.at(i).isEmpty())
            continue;
        const QPointF probe = rings.at(i).first();
        for (int j = 0; j < rings.size(); ++j) {
            if (j != i && rings.at(j).containsPoint(probe, Qt::OddEvenFill))
                ++depth[i];
        }
    }
    QList<FillPiece> result;
    QList<int> outers;
    for (int i = 0; i < rings.size(); ++i) {
        if (!rings.at(i).isEmpty() && depth.at(i) % 2 == 0) {
            result.append(FillPiece{rings.at(i), {}});
            outers.append(i);
        }
    }
    // Each hole goes to the outer edge one less deep that holds it.
    for (int i = 0; i < rings.size(); ++i) {
        if (rings.at(i).isEmpty() || depth.at(i) % 2 == 0)
            continue;
        const QPointF probe = rings.at(i).first();
        for (int k = 0; k < outers.size(); ++k) {
            const int outer = outers.at(k);
            if (depth.at(outer) == depth.at(i) - 1
                && rings.at(outer).containsPoint(probe, Qt::OddEvenFill)) {
                result[k].holes.append(rings.at(i));
                break;
            }
        }
    }
    return result;
}

QList<ZoneFill> zoneFills(const Design &design)
{
    return Filler(design).fills();
}

const QList<ZoneFill> &ZoneFillCache::fills(const Design &design)
{
    if (!m_made || design != m_design) {
        m_design = design;
        m_fills = zoneFills(design);
        m_made = true;
    }
    return m_fills;
}

} // namespace ppcb
