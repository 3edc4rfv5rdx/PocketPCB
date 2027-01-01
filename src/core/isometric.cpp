#include "isometric.h"

#include "boardcopper.h"
#include "footprintedit.h"
#include "paint.h"
#include "ratsnest.h"
#include "reference.h"

#include <QHash>
#include <QLineF>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QTransform>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <numeric>
#include <optional>
#include <queue>

namespace ppcb {

namespace {

// Pieces a round side is cut into.
const int ROUND_PIECES = 32;
// The board under a footprint: its thickness, and how far it reaches
// beyond the part.
const double BOARD_THICKNESS = 1.5;
const double BOARD_MARGIN = 1.5;
// Pads and holes lie just over the top of the board, so as to be seen on it.
const double PAD_LIFT = 0.02;
const double HOLE_LIFT = 0.04;
// The light comes from above, a little from the front and less from the
// right; a face turned away from it keeps this much of its colour.
const Point3 LIGHT{0.2, 0.5, 1.0};
const double SHADOW = 0.35;
// The share of the target the picture fills.
const double FILL_SHARE = 0.92;
// How far over the top of a standing part the lead from its top rises
// before it bends down to its pad, in millimetres.
const double OVER_TOP_RISE = 1.0;
const QColor HOLE_COLOR(40, 40, 40);
// Bare wire: of wire links and of the leads of parts.
const QColor BARE_WIRE_COLOR(200, 200, 200);
// A lead is a round wire this share of its pad's hole thick, its round
// side cut into this many pieces.
const double LEAD_SHARE = 0.75;
const int LEAD_PIECES = 12;
// A lead bends round this many times its thickness, in this many pieces.
const double LEAD_BEND = 1.5;
const int BEND_PIECES = 6;

const double COS30 = 0.8660254037844386;
const double SIN30 = 0.5;

QPointF projected(const Point3 &point)
{
    return QPointF((point.x - point.y) * COS30, (point.x + point.y) * SIN30 - point.z);
}

double dot(const Point3 &a, const Point3 &b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

double length(const Point3 &a)
{
    return std::sqrt(dot(a, a));
}

Point3 minus(const Point3 &a, const Point3 &b)
{
    return Point3{a.x - b.x, a.y - b.y, a.z - b.z};
}

Point3 cross(const Point3 &a, const Point3 &b)
{
    return Point3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

Point3 scaled(const Point3 &a, double factor)
{
    return Point3{a.x * factor, a.y * factor, a.z * factor};
}

Point3 plus(const Point3 &a, const Point3 &b)
{
    return Point3{a.x + b.x, a.y + b.y, a.z + b.z};
}

// How far a corner may lie inside the plane of a face and still count as
// beyond it, in millimetres: pieces of a body touching each other.
const double PLANE_TOLERANCE = 1e-6;

// Which of the convex solids 'a' and 'b' is painted first, so that the
// nearer covers the farther, when the plane of a face of one has the other
// wholly beyond it: -1 for 'a' first, 1 for 'b' first, 0 when no face
// tells, or two tell against each other: such solids cannot cover one
// another, and an order between them could close a ring with a third.
// 'eyeOutside(face)' says whether the viewer is beyond the plane of
// 'face', on the side its normal points to.
template <typename EyeOutside>
int paintOrder(const QList<SolidFace> &a, const QList<SolidFace> &b, EyeOutside eyeOutside)
{
    // Whether every corner of 'solid' is beyond the plane of 'face'.
    const auto beyond = [](const SolidFace &face, const QList<SolidFace> &solid) {
        const double scale = length(face.normal);
        if (face.corners.isEmpty() || scale <= 0)
            return false;
        for (const SolidFace &other : solid) {
            for (const Point3 &corner : other.corners) {
                if (dot(face.normal, minus(corner, face.corners.first())) / scale
                    < -PLANE_TOLERANCE)
                    return false;
            }
        }
        return true;
    };
    // The one beyond a face is nearer when the viewer is beyond it too.
    bool aFirst = false;
    bool bFirst = false;
    for (const SolidFace &face : a) {
        if (beyond(face, b))
            (eyeOutside(face) ? aFirst : bFirst) = true;
    }
    for (const SolidFace &face : b) {
        if (beyond(face, a))
            (eyeOutside(face) ? bFirst : aFirst) = true;
    }
    if (aFirst == bFirst)
        return 0;
    return aFirst ? -1 : 1;
}

// 'items', in the order they are painted, with the members of each group
// ('groups', by item; -1 for none), the pieces of one body, put in the
// places they take in the order paintOrder() asks for between them: such
// pieces touch, and the order of their middles may be wrong (a tall metal
// tab behind a low body). 'facesOf(item)' gives an item's faces.
template <typename T, typename FacesOf, typename EyeOutside>
void orderWithinGroups(QList<T> &items, const QList<int> &groups, FacesOf facesOf,
                       EyeOutside eyeOutside)
{
    QHash<int, QList<int>> places;
    for (int i = 0; i < items.size(); ++i) {
        if (groups.at(i) >= 0)
            places[groups.at(i)].append(i);
    }
    for (const QList<int> &at : std::as_const(places)) {
        if (at.size() < 2)
            continue;
        QList<T> left;
        for (const int i : at)
            left.append(items.at(i));
        // Each time the first left that none left must come before; the
        // first left when they ask in a ring.
        for (const int place : at) {
            int pick = 0;
            for (int i = 0; i < left.size(); ++i) {
                bool free = true;
                for (int j = 0; j < left.size() && free; ++j)
                    free = j == i || paintOrder(facesOf(left.at(j)), facesOf(left.at(i)), eyeOutside) >= 0;
                if (free) {
                    pick = i;
                    break;
                }
            }
            items[place] = left.takeAt(pick);
        }
    }
}

// The viewer stands towards +X, +Y and +Z.
bool facesViewer(const SolidFace &face)
{
    return face.normal.x + face.normal.y + face.normal.z > 1e-9;
}

// The colour of 'face' as the light falls on it.
QColor shadedColor(const SolidFace &face)
{
    const double turned =
        std::max(0.0, dot(face.normal, LIGHT) / (length(LIGHT) * length(face.normal)));
    const double share = SHADOW + (1 - SHADOW) * turned;
    return QColor::fromRgbF(face.color.redF() * share, face.color.greenF() * share,
                            face.color.blueF() * share);
}

// Paints 'face', shaded, where it is drawn: 'polygon'.
void fillFace(QPainter &painter, const SolidFace &face, const QPolygonF &polygon)
{
    const QColor shaded = shadedColor(face);
    painter.setPen(QPen(shaded, 0.5));
    painter.setBrush(shaded);
    painter.drawPolygon(polygon);
}

// Paints 'face', shaded, its projection scaled by 'scale' and moved by
// 'shift'.
void drawFace(QPainter &painter, const SolidFace &face, double scale, const QPointF &shift)
{
    QPolygonF polygon;
    for (const Point3 &corner : face.corners)
        polygon.append(shift + projected(corner) * scale);
    fillFace(painter, face, polygon);
}

SolidFace face(const QList<Point3> &corners, const Point3 &normal, const QColor &color)
{
    return SolidFace{corners, normal, color};
}

// A flat face on the top of the board, its outline 'outline' at 'z'.
SolidFace flat(const QPolygonF &outline, double z, const QColor &color)
{
    QList<Point3> corners;
    for (const QPointF &point : outline)
        corners.append(Point3{point.x(), point.y(), z});
    return face(corners, Point3{0, 0, 1}, color);
}

QPolygonF circlePolygon(const QPointF &center, double radius)
{
    QPolygonF polygon;
    for (int i = 0; i < ROUND_PIECES; ++i) {
        const double angle = 2 * M_PI * i / ROUND_PIECES;
        polygon.append(center + QPointF(radius * std::cos(angle), radius * std::sin(angle)));
    }
    return polygon;
}

// The outline of a shape with round ends of 'radius' about the points
// 'reach' either way from 'center'; a circle when that is (0, 0).
QPolygonF roundEndsPolygon(const QPointF &center, const QPointF &reach, double radius)
{
    if (reach.isNull())
        return circlePolygon(center, radius);
    QPolygonF polygon;
    for (const QPointF &end : {reach, -reach}) {
        // Half a circle about this end, round the way out.
        const double start = std::atan2(end.y(), end.x()) - M_PI / 2;
        for (int i = 0; i <= ROUND_PIECES / 2; ++i) {
            const double angle = start + 2 * M_PI * i / ROUND_PIECES;
            polygon.append(center + end
                           + QPointF(radius * std::cos(angle), radius * std::sin(angle)));
        }
    }
    return polygon;
}

QPolygonF padOutline(const Pad &pad)
{
    const QRectF rect = padRect(pad);
    switch (pad.shape) {
    case PadShape::Circle:
        return circlePolygon(rect.center(), rect.width() / 2);
    case PadShape::Rect:
        return QPolygonF(rect);
    case PadShape::Oval: {
        const double round = std::min(rect.width(), rect.height()) / 2;
        return roundEndsPolygon(rect.center(),
                                QPointF(rect.width() / 2 - round, rect.height() / 2 - round),
                                round);
    }
    }
    return QPolygonF(rect);
}

// The faces of a round wire 'width' thick from 'a' to 'b'.
QList<SolidFace> rodFaces(const Point3 &a, const Point3 &b, double width, const QColor &color)
{
    const double span = length(minus(b, a));
    if (span <= 1e-9)
        return {};
    const Point3 along = scaled(minus(b, a), 1 / span);
    // Two ways square to it: one level when it is not upright.
    Point3 side = cross(along, Point3{0, 0, 1});
    side = length(side) > 1e-9 ? scaled(side, 1 / length(side)) : Point3{1, 0, 0};
    const Point3 up = cross(side, along);
    // The way out of its round side at 'angle'.
    const auto out = [&](double angle) {
        return plus(scaled(side, std::cos(angle)), scaled(up, std::sin(angle)));
    };
    const double radius = width / 2;
    QList<SolidFace> faces;
    QList<Point3> fromEnd;
    QList<Point3> toEnd;
    for (int i = 0; i < LEAD_PIECES; ++i) {
        const double p = 2 * M_PI * i / LEAD_PIECES;
        const double q = 2 * M_PI * (i + 1) / LEAD_PIECES;
        const Point3 ap = plus(a, scaled(out(p), radius));
        const Point3 aq = plus(a, scaled(out(q), radius));
        const Point3 bp = plus(b, scaled(out(p), radius));
        const Point3 bq = plus(b, scaled(out(q), radius));
        faces.append(face({ap, aq, bq, bp}, out((p + q) / 2), color));
        fromEnd.prepend(ap);
        toEnd.append(bp);
    }
    faces.append(face(fromEnd, scaled(along, -1), color));
    faces.append(face(toEnd, along, color));
    return faces;
}

// The points of a wire along 'corners', each inner corner rounded by an
// arc 'radius' or less, as much as half the pieces on either side allow.
QList<Point3> roundedCorners(const QList<Point3> &corners, double radius)
{
    if (corners.size() < 3)
        return corners;
    QList<Point3> points{corners.first()};
    for (int i = 1; i + 1 < corners.size(); ++i) {
        const Point3 &before = corners.at(i - 1);
        const Point3 &corner = corners.at(i);
        const Point3 &after = corners.at(i + 1);
        const double into = length(minus(corner, before));
        const double outOf = length(minus(after, corner));
        if (into <= 1e-9 || outOf <= 1e-9) {
            points.append(corner);
            continue;
        }
        const Point3 in = scaled(minus(corner, before), 1 / into);
        const Point3 out = scaled(minus(after, corner), 1 / outOf);
        // How far the arc starts before the corner: radius times the tangent
        // of half the turn.
        const double turn = std::acos(std::clamp(dot(in, out), -1.0, 1.0));
        const double cut = std::min({radius * std::tan(turn / 2), into / 2, outOf / 2});
        const Point3 start = minus(corner, scaled(in, cut));
        const Point3 end = plus(corner, scaled(out, cut));
        // A curve from start to end pulled towards the corner.
        for (int k = 0; k <= BEND_PIECES; ++k) {
            const double t = double(k) / BEND_PIECES;
            points.append(plus(plus(scaled(start, (1 - t) * (1 - t)), scaled(corner, 2 * t * (1 - t))),
                               scaled(end, t * t)));
        }
    }
    points.append(corners.last());
    return points;
}

// How far the point 'at' of the board is from under the body over 'plan':
// 0 under it.
double distanceFrom(BodyShape shape, const QRectF &plan, const QPointF &at)
{
    if (isRoundBody(shape))
        return std::max(0.0, QLineF(plan.center(), at).length()
                                 - std::min(plan.width(), plan.height()) / 2);
    const double dx = std::max({plan.left() - at.x(), 0.0, at.x() - plan.right()});
    const double dy = std::max({plan.top() - at.y(), 0.0, at.y() - plan.bottom()});
    return std::hypot(dx, dy);
}

// How high the underside of 'body', standing over 'plan' from 'bottom', is
// over the point 'at' under it: the round side of a lying cylinder rises
// away from its lowest line.
double undersideAt(const Body &body, const QRectF &plan, double bottom, const QPointF &at)
{
    if (body.shape != BodyShape::Lying)
        return bottom;
    const bool alongX = lyingAlongX(plan, body.across);
    const double radius = lyingThickness(plan, body.across) / 2;
    const double off = alongX ? at.y() - plan.center().y() : at.x() - plan.center().x();
    return bottom + radius - std::sqrt(std::max(radius * radius - off * off, 0.0));
}

// Where the lead of a pad at 'at', beside the body over 'plan' from
// 'bottom' to 'top', goes into it, the lead 'width' across: out of the
// middle of a box's nearest side, of a lying cylinder's end in line with the pad,
// into a round one's underside at its rim.
Point3 leadEntry(const Body &body, const QRectF &plan, double bottom, double top,
                 const QPointF &at, double width)
{
    const QPointF center = plan.center();
    switch (body.shape) {
    case BodyShape::Box: {
        const QPointF side(std::clamp(at.x(), plan.left(), plan.right()),
                           std::clamp(at.y(), plan.top(), plan.bottom()));
        // A little into it, so that the ends meet.
        const QLineF out(side, at);
        const QPointF in = out.length() > 0 ? side - (at - side) * (width / 2 / out.length())
                                            : side;
        return Point3{in.x(), in.y(), (bottom + top) / 2};
    }
    case BodyShape::Lying: {
        const bool alongX = lyingAlongX(plan, body.across);
        const double radius = lyingThickness(plan, body.across) / 2;
        const double from = (alongX ? plan.left() : plan.top()) + width / 2;
        const double to = (alongX ? plan.right() : plan.bottom()) - width / 2;
        const double along = std::clamp(alongX ? at.x() : at.y(), std::min(from, to),
                                        std::max(from, to));
        // Across the axis where its pad is, inside the end: the two leads
        // of a radial part laid down go in side by side.
        const double reach = std::max(radius - width / 2, 0.0);
        const double axis = alongX ? center.y() : center.x();
        const double side = std::clamp(alongX ? at.y() : at.x(), axis - reach, axis + reach);
        return alongX ? Point3{along, side, bottom + radius} : Point3{side, along, bottom + radius};
    }
    case BodyShape::Upright:
    case BodyShape::Cone:
    case BodyShape::Dome: {
        const QLineF out(center, at);
        const double rim =
            std::max(std::min(plan.width(), plan.height()) / 2 - width / 2, 0.0);
        const QPointF in = out.length() > 0 ? center + (at - center) * (rim / out.length())
                                            : center;
        return Point3{in.x(), in.y(), std::max(bottom, width / 2)};
    }
    }
    return Point3{center.x(), center.y(), bottom};
}

} // namespace

QList<SolidFace> boxFaces(const QRectF &plan, double bottom, double top, const QColor &color)
{
    const double x0 = plan.left();
    const double x1 = plan.right();
    const double y0 = plan.top();
    const double y1 = plan.bottom();
    return {
        face({{x0, y0, top}, {x1, y0, top}, {x1, y1, top}, {x0, y1, top}}, {0, 0, 1}, color),
        face({{x0, y0, bottom}, {x0, y1, bottom}, {x1, y1, bottom}, {x1, y0, bottom}}, {0, 0, -1},
             color),
        face({{x1, y0, bottom}, {x1, y1, bottom}, {x1, y1, top}, {x1, y0, top}}, {1, 0, 0}, color),
        face({{x0, y0, bottom}, {x0, y0, top}, {x0, y1, top}, {x0, y1, bottom}}, {-1, 0, 0}, color),
        face({{x0, y1, bottom}, {x0, y1, top}, {x1, y1, top}, {x1, y1, bottom}}, {0, 1, 0}, color),
        face({{x0, y0, bottom}, {x1, y0, bottom}, {x1, y0, top}, {x0, y0, top}}, {0, -1, 0}, color),
    };
}

namespace {

// The pieces of a cylinder from 'from' to 'to' along its axis, each of its
// colour: 'color' between the bands of 'bands' (in order along it) that
// reach it.
QList<ColourStripe> stripesAlong(double from, double to, const QColor &color,
                                 const QList<ColourStripe> &bands)
{
    QList<ColourStripe> stripes;
    double laid = from;
    for (const ColourStripe &band : bands) {
        const double start = std::clamp(band.from, laid, to);
        const double end = std::clamp(band.to, start, to);
        if (end <= start)
            continue;
        if (start > laid)
            stripes.append(ColourStripe{laid, start, color});
        stripes.append(ColourStripe{start, end, band.color});
        laid = end;
    }
    if (to > laid)
        stripes.append(ColourStripe{laid, to, color});
    return stripes;
}

} // namespace

QList<SolidFace> uprightFaces(const QRectF &plan, double bottom, double top, const QColor &color,
                              const QList<ColourStripe> &bands)
{
    const QList<ColourStripe> stripes = stripesAlong(bottom, top, color, bands);
    const QPointF center = plan.center();
    const double radius = std::min(plan.width(), plan.height()) / 2;
    QList<SolidFace> faces;
    QList<Point3> topRing;
    QList<Point3> bottomRing;
    for (int i = 0; i < ROUND_PIECES; ++i) {
        const double a = 2 * M_PI * i / ROUND_PIECES;
        const double b = 2 * M_PI * (i + 1) / ROUND_PIECES;
        const double middle = (a + b) / 2;
        const Point3 pa{center.x() + radius * std::cos(a), center.y() + radius * std::sin(a), 0};
        const Point3 pb{center.x() + radius * std::cos(b), center.y() + radius * std::sin(b), 0};
        for (const ColourStripe &stripe : stripes)
            faces.append(face({{pa.x, pa.y, stripe.from}, {pb.x, pb.y, stripe.from},
                               {pb.x, pb.y, stripe.to}, {pa.x, pa.y, stripe.to}},
                              {std::cos(middle), std::sin(middle), 0}, stripe.color));
        topRing.append(Point3{pa.x, pa.y, top});
        bottomRing.prepend(Point3{pa.x, pa.y, bottom});
    }
    faces.append(face(topRing, {0, 0, 1}, color));
    faces.append(face(bottomRing, {0, 0, -1}, color));
    return faces;
}

QList<SolidFace> lyingFaces(const QRectF &plan, double bottom, const QColor &color,
                            bool shortSide, const QList<ColourStripe> &bands)
{
    // Along X when the plan is wider than it is deep, else along Y; the
    // other way along its shorter side.
    const bool alongX = lyingAlongX(plan, shortSide);
    const double radius = lyingThickness(plan, shortSide) / 2;
    const double from = alongX ? plan.left() : plan.top();
    const double to = alongX ? plan.right() : plan.bottom();
    const double across = alongX ? plan.center().y() : plan.center().x();
    const double axisZ = bottom + radius;
    // A point on the round side: 'along' the axis, at 'angle' round it.
    const auto at = [&](double along, double angle) {
        const double side = across + radius * std::cos(angle);
        const double z = axisZ + radius * std::sin(angle);
        return alongX ? Point3{along, side, z} : Point3{side, along, z};
    };
    const QList<ColourStripe> stripes = stripesAlong(from, to, color, bands);
    QList<SolidFace> faces;
    QList<Point3> farEnd;
    QList<Point3> nearEnd;
    for (int i = 0; i < ROUND_PIECES; ++i) {
        const double a = 2 * M_PI * i / ROUND_PIECES;
        const double b = 2 * M_PI * (i + 1) / ROUND_PIECES;
        const double middle = (a + b) / 2;
        const Point3 normal = alongX ? Point3{0, std::cos(middle), std::sin(middle)}
                                     : Point3{std::cos(middle), 0, std::sin(middle)};
        for (const ColourStripe &stripe : std::as_const(stripes))
            faces.append(face({at(stripe.from, a), at(stripe.to, a), at(stripe.to, b),
                               at(stripe.from, b)},
                              normal, stripe.color));
        farEnd.append(at(from, a));
        nearEnd.prepend(at(to, a));
    }
    faces.append(face(farEnd, alongX ? Point3{-1, 0, 0} : Point3{0, -1, 0}, color));
    faces.append(face(nearEnd, alongX ? Point3{1, 0, 0} : Point3{0, 1, 0}, color));
    return faces;
}

QList<SolidFace> coneFaces(const QRectF &plan, double bottom, double top, double topWidth,
                           const QColor &color)
{
    const QPointF center = plan.center();
    const double radius = std::min(plan.width(), plan.height()) / 2;
    const double topRadius = std::clamp(topWidth / 2, 0.0, radius);
    const double height = top - bottom;
    // The side leans in by 'radius - topRadius' over 'height': its normal
    // leans up by as much as that.
    const double rise = height > 0 ? (radius - topRadius) / height : 0;
    QList<SolidFace> faces;
    QList<Point3> topRing;
    QList<Point3> bottomRing;
    for (int i = 0; i < ROUND_PIECES; ++i) {
        const double a = 2 * M_PI * i / ROUND_PIECES;
        const double b = 2 * M_PI * (i + 1) / ROUND_PIECES;
        const double middle = (a + b) / 2;
        const auto ring = [&](double angle, double r, double z) {
            return Point3{center.x() + r * std::cos(angle), center.y() + r * std::sin(angle), z};
        };
        QList<Point3> side = {ring(a, radius, bottom), ring(b, radius, bottom)};
        if (topRadius > 0)
            side << ring(b, topRadius, top) << ring(a, topRadius, top);
        else
            side << ring(a, 0, top);
        faces.append(face(side, {std::cos(middle), std::sin(middle), rise}, color));
        topRing.append(ring(a, topRadius, top));
        bottomRing.prepend(ring(a, radius, bottom));
    }
    if (topRadius > 0)
        faces.append(face(topRing, {0, 0, 1}, color));
    faces.append(face(bottomRing, {0, 0, -1}, color));
    return faces;
}

QList<SolidFace> domeFaces(const QRectF &plan, double bottom, double top, const QColor &color)
{
    const QPointF center = plan.center();
    const double radius = std::min(plan.width(), plan.height()) / 2;
    const double height = std::max(top - bottom, 0.0);
    // Rings of latitude from the rim up to the top.
    const int rings = ROUND_PIECES / 4;
    const auto at = [&](double around, double up) {
        return Point3{center.x() + radius * std::cos(up) * std::cos(around),
                      center.y() + radius * std::cos(up) * std::sin(around),
                      bottom + height * std::sin(up)};
    };
    // The normal of the ellipsoid at a point of it: (x/r², y/r², z/h²).
    const auto normalAt = [&](double around, double up) {
        const double r = std::max(radius, 1e-9);
        const double h = std::max(height, 1e-9);
        return Point3{std::cos(up) * std::cos(around) / r, std::cos(up) * std::sin(around) / r,
                      std::sin(up) / h};
    };
    QList<SolidFace> faces;
    QList<Point3> bottomRing;
    for (int i = 0; i < ROUND_PIECES; ++i) {
        const double a = 2 * M_PI * i / ROUND_PIECES;
        const double b = 2 * M_PI * (i + 1) / ROUND_PIECES;
        for (int j = 0; j < rings; ++j) {
            const double low = M_PI / 2 * j / rings;
            const double high = M_PI / 2 * (j + 1) / rings;
            QList<Point3> corners = {at(a, low), at(b, low)};
            // The top ring is a point: three corners.
            if (j + 1 < rings)
                corners << at(b, high) << at(a, high);
            else
                corners << at(a, high);
            faces.append(face(corners, normalAt((a + b) / 2, (low + high) / 2), color));
        }
        bottomRing.prepend(at(a, 0));
    }
    faces.append(face(bottomRing, {0, 0, -1}, color));
    return faces;
}

namespace {

// The piece 'body' of the body of 'footprint', 'bands' round it when it is
// a cylinder; none when it has no plan.
QList<SolidFace> bodyPieceFaces(const Footprint &footprint, const Body &body,
                                const QList<ColourStripe> &bands)
{
    const QRectF plan = bodyPlan(footprint, body);
    if (plan.isNull())
        return {};
    const QColor color(body.color);
    const double bottom = nmToMm(body.raised);
    const double top = bottom + nmToMm(body.height);
    switch (body.shape) {
    case BodyShape::Box:
        return boxFaces(plan, bottom, top, color);
    case BodyShape::Upright:
        return uprightFaces(plan, bottom, top, color, bands);
    case BodyShape::Lying:
        return lyingFaces(plan, bottom, color, body.across, bands);
    case BodyShape::Cone:
        return coneFaces(plan, bottom, top, nmToMm(body.topSize), color);
    case BodyShape::Dome:
        return domeFaces(plan, bottom, top, color);
    }
    return {};
}

// Whether a lying cylinder of 'footprint' lies along X, as lyingFaces()
// lays it.
bool liesAlongX(const Footprint &footprint, const Body &body)
{
    return lyingAlongX(bodyPlan(footprint, body), body.across);
}

// The cylinders of a footprint that carry the colour bands of a resistor:
// those lying the way the longest one along its plan lies ('axisX'), or
// without one the tallest upright one ('upright'); neither for a body
// without such cylinders.
struct BandCarriers
{
    std::optional<bool> axisX;
    const Body *upright = nullptr;
    bool any() const { return axisX.has_value() || upright != nullptr; }
};

BandCarriers bandCarriers(const Footprint &footprint)
{
    BandCarriers carriers;
    double longest = 0;
    for (const Body &body : footprint.bodies) {
        const QRectF plan = bodyPlan(footprint, body);
        if (body.shape != BodyShape::Lying || body.across || plan.isNull())
            continue;
        const double length = std::max(plan.width(), plan.height());
        if (length > longest) {
            longest = length;
            carriers.axisX = liesAlongX(footprint, body);
        }
    }
    if (carriers.axisX)
        return carriers;
    for (const Body &body : footprint.bodies) {
        if (body.shape == BodyShape::Upright && body.height > 0
            && !bodyPlan(footprint, body).isNull()
            && (carriers.upright == nullptr || body.height > carriers.upright->height))
            carriers.upright = &body;
    }
    return carriers;
}

} // namespace

QList<int> placementBands(const Placement &placement, const Library &library)
{
    const Footprint *footprint = library.findFootprint(placement.footprint);
    if (footprint == nullptr || !bandCarriers(*footprint).any())
        return {};
    return resistorColourBands(placement.designator, placement.value);
}

QList<QList<SolidFace>> bodySolids(const Footprint &footprint, const QList<int> &bands)
{
    const auto alongX = [&footprint](const Body &body) { return liesAlongX(footprint, body); };
    std::optional<bool> axisX;
    const Body *upright = nullptr;
    if (!bands.isEmpty()) {
        const BandCarriers carriers = bandCarriers(footprint);
        axisX = carriers.axisX;
        upright = carriers.upright;
    }
    // Those lying that way, end to end: the bands laid over them all; or
    // that upright one.
    const auto banded = [&](const Body &body) {
        if (upright != nullptr)
            return &body == upright;
        return axisX && body.shape == BodyShape::Lying && alongX(body) == *axisX
               && !bodyPlan(footprint, body).isNull();
    };
    QList<ColourStripe> stripes;
    if (axisX) {
        double from = 0;
        double to = 0;
        bool first = true;
        for (const Body &body : footprint.bodies) {
            if (!banded(body))
                continue;
            const QRectF plan = bodyPlan(footprint, body);
            const double start = *axisX ? plan.left() : plan.top();
            const double end = *axisX ? plan.right() : plan.bottom();
            from = first ? start : std::min(from, start);
            to = first ? end : std::max(to, end);
            first = false;
        }
        const QList<BandSpan> spans = bandSpans(int(bands.size()));
        for (int k = 0; k < spans.size(); ++k)
            stripes.append(ColourStripe{from + (to - from) * spans.at(k).from,
                                        from + (to - from) * spans.at(k).to,
                                        bandColour(bands.at(k))});
    } else if (upright != nullptr) {
        // Up from its bottom.
        const double bottom = nmToMm(upright->raised);
        const double height = nmToMm(upright->height);
        const QList<BandSpan> spans = bandSpans(int(bands.size()));
        for (int k = 0; k < spans.size(); ++k)
            stripes.append(ColourStripe{bottom + height * spans.at(k).from,
                                        bottom + height * spans.at(k).to,
                                        bandColour(bands.at(k))});
    }
    QList<QList<SolidFace>> solids;
    for (const Body &body : footprint.bodies) {
        const QList<SolidFace> faces =
            bodyPieceFaces(footprint, body, banded(body) ? stripes : QList<ColourStripe>());
        if (!faces.isEmpty())
            solids.append(faces);
    }
    return solids;
}

QList<QList<SolidFace>> leadSolids(const Footprint &footprint)
{
    // The pieces of the body that have a plan.
    struct Piece
    {
        const Body *body;
        QRectF plan;
    };
    QList<Piece> pieces;
    for (const Body &body : footprint.bodies) {
        const QRectF plan = bodyPlan(footprint, body);
        if (!plan.isNull())
            pieces.append(Piece{&body, plan});
    }
    if (pieces.isEmpty())
        return {};
    QList<QList<SolidFace>> solids;
    // A piece of round wire between each two points of 'path'.
    const auto wire = [&solids](const QList<Point3> &path, double width) {
        for (int i = 0; i + 1 < path.size(); ++i) {
            const QList<SolidFace> faces =
                rodFaces(path.at(i), path.at(i + 1), width, BARE_WIRE_COLOR);
            if (!faces.isEmpty())
                solids.append(faces);
        }
    };
    // The piece nearest a pad at 'at', the lowest of those over it, and how
    // far it is.
    struct Nearest
    {
        const Piece *piece = nullptr;
        double distance = 0;
    };
    const auto nearestTo = [&pieces](const QPointF &at) {
        Nearest nearest;
        for (const Piece &piece : pieces) {
            const double distance = distanceFrom(piece.body->shape, piece.plan, at);
            if (nearest.piece == nullptr || distance < nearest.distance
                || (distance == nearest.distance
                    && piece.body->raised < nearest.piece->body->raised))
                nearest = Nearest{&piece, distance};
        }
        return nearest;
    };
    // The leads: from the pads with holes, not those of screws.
    QList<const Pad *> leads;
    for (const Pad &pad : footprint.pads) {
        if (pad.hole > 0 && !pad.number.isEmpty())
            leads.append(&pad);
    }
    // A part standing on one of two leads, a standing resistor or diode:
    // the other, beside it, comes out of the top of the upright cylinder
    // over the first.
    const Pad *overTop = nullptr;
    if (leads.size() == 2) {
        for (int i = 0; i < 2; ++i) {
            const Nearest under = nearestTo(toMm(leads.at(i)->at));
            const Nearest beside = nearestTo(toMm(leads.at(1 - i)->at));
            if (under.distance <= 0 && beside.distance > 0 && under.piece == beside.piece
                && under.piece->body->shape == BodyShape::Upright)
                overTop = leads.at(1 - i);
        }
    }
    for (const Pad *lead : std::as_const(leads)) {
        const Pad &pad = *lead;
        const QPointF at = toMm(pad.at);
        const double width = nmToMm(pad.hole) * LEAD_SHARE;
        const Point3 foot{at.x(), at.y(), 0};
        const Nearest found = nearestTo(at);
        const Piece *nearest = found.piece;
        const double nearestDistance = found.distance;
        const Body &body = *nearest->body;
        const double bottom = nmToMm(body.raised);
        const double top = bottom + bodyThickness(footprint, body);
        if (&pad == overTop) {
            // Up past the top, over and down into its middle, bent round.
            const QPointF middle = nearest->plan.center();
            const double over = top + std::max(OVER_TOP_RISE, 2 * width);
            wire(roundedCorners({foot, Point3{at.x(), at.y(), over},
                                 Point3{middle.x(), middle.y(), over},
                                 Point3{middle.x(), middle.y(), top}},
                                LEAD_BEND * width),
                 width);
            continue;
        }
        if (nearestDistance <= 0) {
            // Straight up into the body when it stands over the board.
            const double underside = undersideAt(body, nearest->plan, bottom, at);
            if (underside > 0)
                wire({foot, Point3{at.x(), at.y(), underside}}, width);
            continue;
        }
        const Point3 entry = leadEntry(body, nearest->plan, bottom, top, at, width);
        // Up from the pad, then into the body: level out of a box or a lying
        // cylinder, slanting into a round one from half its height; bent
        // round.
        const double bend = isRoundBody(body.shape) ? entry.z / 2 : entry.z;
        wire(roundedCorners({foot, Point3{at.x(), at.y(), bend}, entry}, LEAD_BEND * width),
             width);
    }
    return solids;
}

namespace {

// The piece of board a footprint stands on: it reaches round the pads, the
// drawing and the body.
QRectF footprintBoard(const Footprint &footprint)
{
    QSet<int> all;
    for (int i = 0; i < footprint.pads.size(); ++i)
        all.insert(i);
    QRectF extent;
    for (const QRectF &rect : {padsBounds(footprint, all), footprintBodyBounds(footprint),
                               bodiesPlan(footprint)}) {
        if (rect.isNull())
            continue;
        extent = extent.isNull() ? rect : extent.united(rect);
    }
    if (extent.isNull())
        extent = QRectF(-BOARD_MARGIN, -BOARD_MARGIN, 2 * BOARD_MARGIN, 2 * BOARD_MARGIN);
    extent.adjust(-BOARD_MARGIN, -BOARD_MARGIN, BOARD_MARGIN, BOARD_MARGIN);
    return extent;
}

} // namespace

Design footprintDesign(const Footprint &footprint)
{
    const QString name = QStringLiteral("preview");
    Design design = newDesign(name);
    design.library.footprints.insert(name, footprint);
    const QRectF extent = footprintBoard(footprint);
    for (const QPointF &corner : {extent.topLeft(), extent.topRight(), extent.bottomRight(),
                                  extent.bottomLeft()})
        design.board.outline.append(OutlineCorner{{mmToNm(corner.x()), mmToNm(corner.y())}});
    Placement placement;
    placement.id = ObjectId{1};
    placement.footprint = name;
    placement.showRef = false;
    design.board.placements.append(placement);
    return design;
}

QList<SolidFace> footprintFaces(const Footprint &footprint)
{
    const QRectF extent = footprintBoard(footprint);

    QList<SolidFace> faces = boxFaces(extent, -BOARD_THICKNESS, 0, paintcolor::maskTop());
    for (const Pad &pad : footprint.pads) {
        // The pads under the part show on its side.
        if (pad.layers == PadLayers::Back)
            continue;
        faces.append(flat(padOutline(pad), PAD_LIFT, paintcolor::padBoth()));
        if (pad.hole > 0)
            faces.append(flat(roundEndsPolygon(toMm(pad.at), toMm(holeReach(pad)),
                                               nmToMm(pad.hole) / 2),
                              HOLE_LIFT, HOLE_COLOR));
    }
    // The body and its leads, the farthest from the viewer first, the
    // pieces of the body in the order their faces ask for.
    struct Item
    {
        QList<SolidFace> faces;
        int group = -1;
    };
    QList<Item> solids;
    for (const QList<SolidFace> &lead : leadSolids(footprint))
        solids.append(Item{lead, -1});
    for (const QList<SolidFace> &piece : bodySolids(footprint))
        solids.append(Item{piece, 0});
    const auto nearness = [](const QList<SolidFace> &solid) {
        double sum = 0;
        int count = 0;
        for (const SolidFace &face : solid) {
            for (const Point3 &corner : face.corners) {
                sum += corner.x + corner.y + corner.z;
                ++count;
            }
        }
        return count > 0 ? sum / count : 0;
    };
    std::stable_sort(solids.begin(), solids.end(), [&nearness](const Item &a, const Item &b) {
        return nearness(a.faces) < nearness(b.faces);
    });
    QList<int> groups;
    for (const Item &item : std::as_const(solids))
        groups.append(item.group);
    orderWithinGroups(
        solids, groups, [](const Item &item) -> const QList<SolidFace> & { return item.faces; },
        [](const SolidFace &face) { return dot(face.normal, Point3{1, 1, 1}) > 0; });
    for (const Item &solid : std::as_const(solids))
        faces.append(solid.faces);
    return faces;
}

void paintIsometric(QPainter &painter, const QList<SolidFace> &faces, const QRectF &target)
{
    QRectF bounds;
    for (const SolidFace &face : faces) {
        if (!facesViewer(face))
            continue;
        for (const Point3 &corner : face.corners) {
            const QPointF point = projected(corner);
            bounds = bounds.isNull() ? QRectF(point, QSizeF(1e-9, 1e-9))
                                     : bounds.united(QRectF(point, QSizeF(1e-9, 1e-9)));
        }
    }
    if (bounds.isNull() || target.isEmpty())
        return;
    const double scale = FILL_SHARE * std::min(target.width() / bounds.width(),
                                               target.height() / bounds.height());
    const QPointF shift = target.center() - bounds.center() * scale;
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    // Each solid is convex, so its faces turned to the viewer never cover
    // each other; one solid covers those before it.
    for (const SolidFace &face : faces) {
        if (facesViewer(face))
            drawFace(painter, face, scale, shift);
    }
    painter.restore();
}

namespace {

// The board seen whole: the mask over the copper of its tracks, the tin of
// its pads, the edge of its glass-fibre core, and the wires of its wire
// links, bare and insulated.
const QColor TRACK_COLOR(70, 175, 95);
const QColor TIN_COLOR(205, 205, 195);
const QColor EDGE_COLOR(205, 190, 140);
const QColor INSULATED_WIRE_COLOR(60, 90, 200);
// The layers on the side seen lie just over the board, in this order.
const double TRACK_LIFT = 0.01;
const double TIN_LIFT = 0.02;
const double SILKSCREEN_LIFT = 0.03;
// A wire link: straight up from its pads, across this high over the board.
const double LINK_HEIGHT = 0.3;
// A lead soldered: a cone of solder over this share of its pad's shorter
// side, this share of that high but no higher than the most, and the end of
// the lead standing out of it, in millimetres.
const double SOLDER_WIDTH_SHARE = 0.9;
const double SOLDER_HEIGHT_SHARE = 0.45;
const double SOLDER_MOST_HEIGHT = 1.2;
const double LEAD_END = 0.5;
// The across, down and way to the viewer of an isometric picture, in its
// space (projected()).
const Point3 PICTURE_ACROSS{1 / std::sqrt(2.0), -1 / std::sqrt(2.0), 0};
const Point3 PICTURE_DOWN{1 / std::sqrt(6.0), 1 / std::sqrt(6.0), -2 / std::sqrt(6.0)};
const Point3 PICTURE_TOWARDS{1 / std::sqrt(3.0), 1 / std::sqrt(3.0), 1 / std::sqrt(3.0)};
// The viewer stands this many times the size of the whole picture away
// from its middle: near enough for what is far to look smaller.
const double EYE_DISTANCE = 2.5;

// A solid of the board picture, in the viewer's space (BoardScene::seen()).
struct Solid
{
    QList<SolidFace> faces;
    // The middle of its corners.
    Point3 middle;
    // The pieces of one body have one, the index of their placement; -1
    // for the others.
    int group = -1;
    // The box it fills, on the board as footprints are placed on it.
    Point3 low;
    Point3 high;
};

// 'footprint' with its body turned over, as it lies with its leads bent the
// other way (Placement::bodyMirrored): what was at the board is on top. A
// mark lying on a piece, such as the hole of a metal tab, lies on what is
// the top of that piece now.
Footprint withBodyTurnedOver(const Footprint &footprint)
{
    // The thickest mark.
    constexpr Coord MARK = NM_PER_MM / 10;
    const auto thickness = [&footprint](const Body &body) {
        return mmToNm(bodyThickness(footprint, body));
    };
    Coord top = 0;
    for (const Body &body : footprint.bodies) {
        if (thickness(body) > MARK)
            top = std::max(top, body.raised + thickness(body));
    }
    Footprint result = footprint;
    for (Body &body : result.bodies) {
        const Coord thick = thickness(body);
        const auto under = std::find_if(
            footprint.bodies.cbegin(), footprint.bodies.cend(), [&](const Body &other) {
                return thick <= MARK && thickness(other) > MARK
                       && other.raised + thickness(other) == body.raised
                       && bodyPlan(footprint, other).contains(bodyPlan(footprint, body).center());
            });
        body.raised = under != footprint.bodies.cend()
                          ? top - under->raised
                          : std::max<Coord>(top - body.raised - thick, 0);
    }
    return result;
}

// A footprint's point 'p' on the board as 'placement' puts it: flipped left
// to right when isPlacedMirrored(), under the board on the bottom side,
// turned and moved.
Point3 placedPoint3(const Placement &placement, const Point3 &p, bool normal)
{
    const bool bottom = placement.side == BoardSide::Bottom;
    double x = isPlacedMirrored(placement) ? -p.x : p.x;
    double y = p.y;
    // A quarter turn clockwise on the board, where Y grows downwards.
    for (int turn = 0; turn < placement.rotation / 90; ++turn) {
        const double was = x;
        x = -y;
        y = was;
    }
    if (normal)
        return Point3{x, y, bottom ? -p.z : p.z};
    const QPointF at = toMm(placement.at);
    return Point3{at.x() + x, at.y() + y, bottom ? -BOARD_THICKNESS - p.z : p.z};
}

// The board of a design as a viewer sees it from where a BoardView puts
// him: his space has the board's side he sees on top, its face at z = 0,
// and the board turned his way.
class BoardScene
{
public:
    // 'fills' are those of the copper areas painted; none when only sized.
    BoardScene(const Design &design, const BoardView &view,
               const QList<ZoneFill> *fills = nullptr)
        : m_design(design)
        , m_fills(fills)
        , m_bottom(view.tilt < 0)
        , m_near(m_bottom ? BoardSide::Bottom : BoardSide::Top)
    {
        const Board &board = design.board;
        const QRectF bounds = boardBounds(board, design.library);
        m_xy = QTransform::fromTranslate(-bounds.center().x(), -bounds.center().y());
        if (m_bottom)
            m_xy *= QTransform::fromScale(-1, 1);
        // The viewer's right, down and way to him, on the board.
        const double turn = qDegreesToRadians(view.turn);
        const double tilt = qDegreesToRadians(std::clamp(view.tilt, -90.0, 90.0));
        m_towards = Point3{std::cos(tilt) * std::sin(turn), std::cos(tilt) * std::cos(turn),
                           std::sin(tilt)};
        m_right = Point3{std::cos(turn), -std::sin(turn), 0};
        m_down = cross(m_towards, m_right);
        // From below, in the space of the bottom side up: the board turned
        // over left to right, the viewer with it.
        if (m_bottom) {
            for (Point3 *axis : {&m_towards, &m_right, &m_down})
                *axis = Point3{-axis->x, axis->y, -axis->z};
        }
        m_outline = boardEdgePath(board);
        m_edgeLines = boardEdgeLines(board);
        makeSolids();
        placeEye();
        // After the eye: a bare board stays as large, in the same place.
        if (view.bare) {
            m_far.clear();
            m_nearSolids.clear();
        }
    }

    // The rectangle of everything drawn, before it is fitted; null when
    // nothing is.
    // How many times what is drawn is made larger to fit 'target': the
    // ball round everything, so that the board keeps its size from
    // wherever it is seen.
    double fitScale(const QRectF &target) const
    {
        if (m_radius <= 0 || target.isEmpty())
            return 0;
        // The ball's widest, nearest the viewer, as projected() draws it.
        const double drawn = 2 * m_radius * std::sqrt(1.5) * m_eyeDistance
                             / std::max(m_eyeDistance - m_radius, 1e-6);
        return FILL_SHARE * std::min(target.width(), target.height()) / drawn;
    }
    // How long a millimetre along X at the middle of the board's face is
    // drawn, before it is fitted.
    double millimetreDrawn() const
    {
        const QPointF middle = boardBounds(m_design.board, m_design.library).center();
        return QLineF(screenOf(onPlane(middle, 0)),
                      screenOf(onPlane(middle + QPointF(1, 0), 0)))
            .length();
    }

    void paint(QPainter &painter, const QRectF &target, double zoom, const QPointF &pan,
               Board3dHits *hits)
    {
        if (!fitInto(target, zoom, pan))
            return;

        painter.save();
        painter.setRenderHint(QPainter::Antialiasing, true);
        m_base = painter.worldTransform();
        paintSolids(painter, m_far);
        paintSolids(painter, m_walls);
        paintNearSide(painter);
        paintSolids(painter, m_nearSolids, hits);
        painter.restore();
    }

    // Sets how it is drawn into 'target'; false when nothing is.
    bool fitInto(const QRectF &target, double zoom, const QPointF &pan)
    {
        const double fit = fitScale(target);
        if (fit <= 0)
            return false;
        m_scale = fit * zoom;
        // The middle of the ball, drawn at the origin, in the middle.
        m_shift = target.center() + pan;
        return true;
    }

    // The zoom and the pan that fit all it draws into 'target', in the
    // middle; zoom 1 and no pan when nothing is drawn.
    Board3dFit fitAll(const QRectF &target)
    {
        if (!fitInto(target, 1, QPointF()))
            return {};
        // Where everything is drawn at zoom 1, from the middle of 'target'.
        double left = 0;
        double right = 0;
        double top = 0;
        double bottom = 0;
        bool first = true;
        for (const Point3 &corner : corners()) {
            const QPointF at = screenOf(corner) * m_scale;
            left = first ? at.x() : std::min(left, at.x());
            right = first ? at.x() : std::max(right, at.x());
            top = first ? at.y() : std::min(top, at.y());
            bottom = first ? at.y() : std::max(bottom, at.y());
            first = false;
        }
        if (first || right - left <= 0 || bottom - top <= 0)
            return {};
        const double zoom = FILL_SHARE
                            * std::min(target.width() / (right - left),
                                       target.height() / (bottom - top));
        return Board3dFit{zoom, -QPointF((left + right) / 2, (top + bottom) / 2) * zoom};
    }

private:
    // 'p' of the board in the viewer's space.
    Point3 seen(const Point3 &p) const
    {
        const QPointF xy = m_xy.map(QPointF(p.x, p.y));
        return tilted(Point3{xy.x(), xy.y(), m_bottom ? -BOARD_THICKNESS - p.z : p.z});
    }
    Point3 seenNormal(const Point3 &n) const
    {
        const QPointF xy = m_xy.map(QPointF(n.x, n.y)) - m_xy.map(QPointF(0, 0));
        return tilted(Point3{xy.x(), xy.y(), m_bottom ? -n.z : n.z});
    }
    // 'p', already on the board's side seen, in the space of an isometric
    // drawing that has the viewer where the BoardView puts him: its right,
    // down and way to him the picture's across, down and way to its viewer.
    Point3 tilted(const Point3 &p) const
    {
        return inBasis(p, m_right, m_down, m_towards, PICTURE_ACROSS, PICTURE_DOWN,
                       PICTURE_TOWARDS);
    }
    // The other way: from that space back to the board's side seen.
    Point3 untilted(const Point3 &p) const
    {
        return inBasis(p, PICTURE_ACROSS, PICTURE_DOWN, PICTURE_TOWARDS, m_right, m_down,
                       m_towards);
    }
    // 'p' measured along the square axes 'a', 'b' and 'c', made of 'x',
    // 'y' and 'z' as much.
    static Point3 inBasis(const Point3 &p, const Point3 &a, const Point3 &b, const Point3 &c,
                          const Point3 &x, const Point3 &y, const Point3 &z)
    {
        const double along = dot(p, a);
        const double down = dot(p, b);
        const double up = dot(p, c);
        return Point3{along * x.x + down * y.x + up * z.x, along * x.y + down * y.y + up * z.y,
                      along * x.z + down * y.z + up * z.z};
    }
    // 'faces' of the board as a solid in the viewer's space.
    Solid seenSolid(const QList<SolidFace> &faces) const
    {
        Solid solid;
        Point3 sum;
        int count = 0;
        bool first = true;
        for (const SolidFace &face : faces) {
            for (const Point3 &corner : face.corners) {
                solid.low = first ? corner
                                  : Point3{std::min(solid.low.x, corner.x),
                                           std::min(solid.low.y, corner.y),
                                           std::min(solid.low.z, corner.z)};
                solid.high = first ? corner
                                   : Point3{std::max(solid.high.x, corner.x),
                                            std::max(solid.high.y, corner.y),
                                            std::max(solid.high.z, corner.z)};
                first = false;
            }
            SolidFace turned = face;
            turned.normal = seenNormal(face.normal);
            for (Point3 &corner : turned.corners) {
                corner = seen(corner);
                sum = Point3{sum.x + corner.x, sum.y + corner.y, sum.z + corner.z};
                ++count;
            }
            solid.faces.append(turned);
        }
        if (count > 0)
            solid.middle = Point3{sum.x / count, sum.y / count, sum.z / count};
        return solid;
    }

    // The corners of everything drawn, and those of the board's rectangle
    // on the side seen, in the viewer's space.
    QList<Point3> corners() const
    {
        QList<Point3> result;
        for (const QList<Solid> *solids : {&m_far, &m_walls, &m_nearSolids}) {
            for (const Solid &solid : *solids) {
                for (const SolidFace &face : solid.faces)
                    result.append(face.corners);
            }
        }
        for (const QPointF &corner : boardRectCorners())
            result.append(onPlane(corner, 0));
        return result;
    }
    QList<QPointF> boardRectCorners() const
    {
        const QRectF board = boardBounds(m_design.board, m_design.library);
        return {board.topLeft(), board.topRight(), board.bottomRight(), board.bottomLeft()};
    }
    // The point 'xy' of the board 'lift' over the side seen, in the
    // viewer's space.
    Point3 onPlane(const QPointF &xy, double lift) const
    {
        const QPointF at = m_xy.map(xy);
        return tilted(Point3{at.x(), at.y(), lift});
    }

    // The viewer looks at the middle of everything drawn from where an
    // isometric drawing looks, EYE_DISTANCE times the width of the ball
    // round it away; the middle and the ball are taken on the board, not
    // as it is seen, so that they stay wherever it is seen from. The solids
    // are put in the order they are painted, the farthest first.
    void placeEye()
    {
        const QList<Point3> all = corners();
        if (all.isEmpty())
            return;
        Point3 low = untilted(all.first());
        Point3 high = low;
        for (const Point3 &each : std::as_const(all)) {
            const Point3 p = untilted(each);
            low = Point3{std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
            high = Point3{std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
        }
        m_middle =
            tilted(Point3{(low.x + high.x) / 2, (low.y + high.y) / 2, (low.z + high.z) / 2});
        m_radius = 0;
        for (const Point3 &each : std::as_const(all))
            m_radius = std::max(m_radius, length(minus(each, m_middle)));
        m_eyeDistance = std::max(EYE_DISTANCE * 2 * m_radius, 1.0);
        const double step = m_eyeDistance / std::sqrt(3.0);
        m_eye = Point3{m_middle.x + step, m_middle.y + step, m_middle.z + step};
        for (QList<Solid> *solids : {&m_far, &m_walls, &m_nearSolids})
            *solids = inPaintOrder(*solids);
    }

    // 'p' of the viewer's space back on the board (seen() undone).
    Point3 onBoard(const Point3 &p) const
    {
        const Point3 q = untilted(p);
        const QPointF xy = m_xy.inverted().map(QPointF(q.x, q.y));
        return Point3{xy.x(), xy.y(), m_bottom ? -BOARD_THICKNESS - q.z : q.z};
    }
    // Where the picture of 'solid' lies, before it is fitted.
    QRectF pictureOf(const Solid &solid) const
    {
        QPolygonF points;
        for (const SolidFace &face : solid.faces) {
            for (const Point3 &corner : face.corners)
                points.append(screenOf(corner));
        }
        return points.boundingRect();
    }
    // Which of 'a' and 'b' is painted first: -1 for 'a', 1 for 'b', 0 when
    // nothing tells. A plane square to an axis of the board between their
    // boxes is tried first, then the planes of their faces (paintOrder()).
    int paintedFirst(const Solid &a, const Solid &b, const Point3 &eye) const
    {
        const auto axis = [](const Point3 &p, int k) { return k == 0 ? p.x : k == 1 ? p.y : p.z; };
        for (int k = 0; k < 3; ++k) {
            // The one on the viewer's side of the plane is the nearer.
            if (axis(a.high, k) <= axis(b.low, k) + PLANE_TOLERANCE)
                return axis(eye, k) > (axis(a.high, k) + axis(b.low, k)) / 2 ? -1 : 1;
            if (axis(b.high, k) <= axis(a.low, k) + PLANE_TOLERANCE)
                return axis(eye, k) > (axis(b.high, k) + axis(a.low, k)) / 2 ? 1 : -1;
        }
        return paintOrder(a.faces, b.faces, [this](const SolidFace &face) {
            return !face.corners.isEmpty()
                   && dot(face.normal, minus(m_eye, face.corners.first())) > 0;
        });
    }
    // 'solids' in the order they are painted, the nearer over the farther:
    // of two whose pictures overlap, the one paintedFirst() says, across
    // parts and for leads too; else, and in a ring, the one whose middle
    // is farther from the viewer.
    QList<Solid> inPaintOrder(QList<Solid> solids) const
    {
        std::stable_sort(solids.begin(), solids.end(), [this](const Solid &a, const Solid &b) {
            return length(minus(a.middle, m_eye)) > length(minus(b.middle, m_eye));
        });
        const qsizetype count = solids.size();
        const Point3 eye = onBoard(m_eye);
        QList<QRectF> pictures;
        for (const Solid &solid : std::as_const(solids))
            pictures.append(pictureOf(solid));
        // The pairs whose pictures overlap, met from left to right.
        QList<qsizetype> byLeft(count);
        std::iota(byLeft.begin(), byLeft.end(), 0);
        std::sort(byLeft.begin(), byLeft.end(), [&pictures](qsizetype a, qsizetype b) {
            return pictures.at(a).left() < pictures.at(b).left();
        });
        QList<QList<qsizetype>> later(count);
        QList<int> waiting(count, 0);
        for (qsizetype n = 0; n < count; ++n) {
            const qsizetype i = byLeft.at(n);
            const QRectF &picture = pictures.at(i);
            for (qsizetype m = n + 1; m < count; ++m) {
                const qsizetype j = byLeft.at(m);
                const QRectF &other = pictures.at(j);
                if (other.left() > picture.right())
                    break;
                if (other.top() > picture.bottom() || other.bottom() < picture.top())
                    continue;
                const int order = paintedFirst(solids.at(i), solids.at(j), eye);
                if (order < 0) {
                    later[i].append(j);
                    ++waiting[j];
                } else if (order > 0) {
                    later[j].append(i);
                    ++waiting[i];
                }
            }
        }
        // Each time the farthest that waits for none.
        std::priority_queue<qsizetype, std::vector<qsizetype>, std::greater<>> ready;
        for (qsizetype i = 0; i < count; ++i) {
            if (waiting.at(i) == 0)
                ready.push(i);
        }
        QList<bool> painted(count, false);
        qsizetype farthest = 0;
        QList<Solid> result;
        while (result.size() < count) {
            qsizetype i = -1;
            while (!ready.empty() && i < 0) {
                if (!painted.at(ready.top()))
                    i = ready.top();
                ready.pop();
            }
            if (i < 0) {
                while (painted.at(farthest))
                    ++farthest;
                i = farthest;
            }
            painted[i] = true;
            result.append(solids.at(i));
            for (const qsizetype j : std::as_const(later.at(i))) {
                if (--waiting[j] == 0 && !painted.at(j))
                    ready.push(j);
            }
        }
        return result;
    }

    // Where 'p' of the viewer's space is drawn, before it is fitted: the
    // farther from the viewer, the nearer the middle.
    QPointF screenOf(const Point3 &p) const
    {
        const Point3 from = minus(p, m_middle);
        // How far it is towards the viewer from the middle.
        const double towards = (from.x + from.y + from.z) / std::sqrt(3.0);
        const double share = m_eyeDistance / std::max(m_eyeDistance - towards, 1e-6);
        return projected(from) * share;
    }
    // Whether 'face' is turned to the viewer.
    bool seesFace(const SolidFace &face) const
    {
        return !face.corners.isEmpty()
               && dot(face.normal, minus(m_eye, face.corners.first())) > 1e-9;
    }

    // The solder of a lead 'wire' thick at 'at' on 'side', on a pad 'pad'
    // across, and the end of the lead out of it; none without copper there.
    void addSolder(const QPointF &at, double pad, double wire, BoardSide side)
    {
        if (!copperOn(m_design.board.copper, side))
            return;
        const double width = std::max(pad * SOLDER_WIDTH_SHARE, wire);
        const double height = std::min(pad * SOLDER_HEIGHT_SHARE, SOLDER_MOST_HEIGHT);
        const QRectF plan(at - QPointF(width / 2, width / 2), QSizeF(width, width));
        for (QList<SolidFace> faces :
             {coneFaces(plan, 0, height, wire, TIN_COLOR),
              rodFaces(Point3{at.x(), at.y(), height}, Point3{at.x(), at.y(), height + LEAD_END},
                       wire, BARE_WIRE_COLOR)}) {
            if (side == BoardSide::Bottom) {
                for (SolidFace &face : faces) {
                    face.normal.z = -face.normal.z;
                    for (Point3 &corner : face.corners)
                        corner.z = -BOARD_THICKNESS - corner.z;
                }
            }
            (side == m_near ? m_nearSolids : m_far).append(seenSolid(faces));
        }
    }
    // The solder of the leads of 'placement' on 'footprint', on the side
    // away from it: the pads leadSolids() leads come from.
    void addSolder(const Placement &placement, const Footprint &footprint)
    {
        if (footprint.bodies.isEmpty())
            return;
        const BoardSide side =
            placement.side == BoardSide::Top ? BoardSide::Bottom : BoardSide::Top;
        for (const Pad &pad : footprint.pads) {
            if (pad.hole > 0 && !pad.number.isEmpty()
                && copperOn(padCopperSides(pad.layers, placement.side), side))
                addSolder(toMm(placedPadPoint(placement, pad.at)),
                          nmToMm(std::min(pad.sizeX, pad.sizeY)), nmToMm(pad.hole) * LEAD_SHARE,
                          side);
        }
    }

    void makeSolids()
    {
        const Board &board = m_design.board;
        for (int p = 0; p < board.placements.size(); ++p) {
            const Placement &placement = board.placements.at(p);
            const Footprint *found = m_design.library.findFootprint(placement.footprint);
            if (found == nullptr)
                continue;
            const Footprint footprint =
                placement.bodyMirrored ? withBodyTurnedOver(*found) : *found;
            addSolder(placement, footprint);
            // The body and each straight piece of its leads, a convex
            // solid each.
            QList<QList<SolidFace>> solids = leadSolids(footprint);
            const qsizetype leads = solids.size();
            solids.append(bodySolids(withBodyColor(footprint, placement.bodyColor),
                                     placementBands(placement, m_design.library)));
            for (qsizetype i = 0; i < solids.size(); ++i) {
                QList<SolidFace> &faces = solids[i];
                if (faces.isEmpty())
                    continue;
                for (SolidFace &face : faces) {
                    face.normal = placedPoint3(placement, face.normal, true);
                    for (Point3 &corner : face.corners)
                        corner = placedPoint3(placement, corner, false);
                }
                Solid solid = seenSolid(faces);
                if (i >= leads)
                    solid.group = p;
                (placement.side == m_near ? m_nearSolids : m_far).append(solid);
            }
        }
        for (const WireLink &link : board.links) {
            const QColor color = link.insulated ? INSULATED_WIRE_COLOR : BARE_WIRE_COLOR;
            const double wire = nmToMm(WIRE_LINK_WIRE);
            const QPointF from = toMm(link.from);
            const QPointF to = toMm(link.to);
            for (const QPointF &end : {from, to})
                addSolder(end, nmToMm(link.size), wire, BoardSide::Bottom);
            // A round wire up from each pad and across, bent round as the
            // leads of parts are; each straight piece a convex solid of its
            // own.
            const double across = LINK_HEIGHT + wire / 2;
            const QList<Point3> path = roundedCorners(
                {Point3{from.x(), from.y(), 0}, Point3{from.x(), from.y(), across},
                 Point3{to.x(), to.y(), across}, Point3{to.x(), to.y(), 0}},
                LEAD_BEND * wire);
            QList<Solid> &side = m_near == BoardSide::Top ? m_nearSolids : m_far;
            for (int i = 0; i + 1 < path.size(); ++i) {
                const QList<SolidFace> faces = rodFaces(path.at(i), path.at(i + 1), wire, color);
                if (!faces.isEmpty())
                    side.append(seenSolid(faces));
            }
        }

        // The edge of the board: a wall under each side of its outline,
        // facing out of the board, and of each slot's, facing into the slot.
        for (int line = 0; line < m_edgeLines.size(); ++line) {
            const QPolygonF &polygon = m_edgeLines.at(line);
            double area = 0;
            for (int i = 0; i + 1 < polygon.size(); ++i)
                area += polygon.at(i).x() * polygon.at(i + 1).y()
                        - polygon.at(i + 1).x() * polygon.at(i).y();
            // The outline is the first line; a slot's wall faces the other way.
            const bool outward = (area > 0) == (line == 0);
            for (int i = 0; i + 1 < polygon.size(); ++i) {
                const QPointF a = polygon.at(i);
                const QPointF b = polygon.at(i + 1);
                const QPointF d = b - a;
                if (QLineF(a, b).length() <= 0)
                    continue;
                const Point3 out = outward ? Point3{d.y(), -d.x(), 0} : Point3{-d.y(), d.x(), 0};
                m_walls.append(seenSolid({face({{a.x(), a.y(), -BOARD_THICKNESS},
                                                {b.x(), b.y(), -BOARD_THICKNESS},
                                                {b.x(), b.y(), 0},
                                                {a.x(), a.y(), 0}},
                                               out, EDGE_COLOR)}));
            }
        }
    }

    // 'hits', when given, takes each face drawn, with its placement.
    void paintSolids(QPainter &painter, const QList<Solid> &solids,
                     Board3dHits *hits = nullptr) const
    {
        painter.setWorldTransform(m_base);
        for (const Solid &solid : solids) {
            const ObjectId placement = solid.group >= 0
                                           ? m_design.board.placements.at(solid.group).id
                                           : ObjectId();
            for (const SolidFace &face : solid.faces) {
                if (!seesFace(face))
                    continue;
                QPolygonF polygon;
                for (const Point3 &corner : face.corners)
                    polygon.append(m_shift + screenOf(corner) * m_scale);
                fillFace(painter, face, polygon);
                if (hits != nullptr) {
                    hits->faces.append(polygon);
                    hits->placements.append(placement);
                }
            }
        }
    }

    // Draws on the plane of the board's side seen, 'lift' over it, in the
    // board's millimetres; false when that plane cannot be drawn on.
    bool onSide(QPainter &painter, double lift) const
    {
        // The plane 'lift' over the side seen, in perspective and fitted:
        // taken by where the corners of the board's rectangle go.
        QPolygonF plane;
        QPolygonF drawn;
        for (const QPointF &corner : boardRectCorners()) {
            plane.append(corner);
            drawn.append(screenOf(onPlane(corner, lift)));
        }
        QTransform projection;
        if (!QTransform::quadToQuad(plane, drawn, projection))
            return false;
        const QTransform fitted(m_scale, 0, 0, m_scale, m_shift.x(), m_shift.y());
        m_onSide = projection * fitted * m_base;
        painter.setWorldTransform(m_onSide);
        return true;
    }

    // Fills 'path', in the board's millimetres, on the plane onSide() last
    // chose, its inner rings left open. Taken to the device here: in
    // perspective the painter fills it as if its rings all were filled.
    void fillOnSide(QPainter &painter, const QPainterPath &path) const
    {
        // Its curves made into lines as fine as it is drawn.
        const double fine = std::max(m_scale, 1.0);
        const QTransform back = QTransform::fromScale(1 / fine, 1 / fine) * m_onSide;
        QPainterPath drawn;
        drawn.setFillRule(Qt::OddEvenFill);
        for (const QPolygonF &ring : path.toSubpathPolygons(QTransform::fromScale(fine, fine)))
            drawn.addPolygon(back.map(ring));
        painter.save();
        painter.setWorldTransform(QTransform());
        painter.drawPath(drawn);
        painter.restore();
    }

    void paintNearSide(QPainter &painter) const
    {
        const Board &board = m_design.board;
        const Library &library = m_design.library;
        const BoardSide side = m_near;
        // Nothing of it from under its plane, as from the side.
        const QPointF middle = boardBounds(board, library).center();
        if (dot(tilted(Point3{0, 0, 1}), minus(m_eye, onPlane(middle, 0))) <= 1e-9)
            return;
        // The board's face, its holes open.
        if (!onSide(painter, 0))
            return;
        if (!m_outline.isEmpty()) {
            QPainterPath face = m_outline;
            face.setFillRule(Qt::OddEvenFill);
            for (const DrillHole &hole : drillHoles(board, library, m_design.project.rules))
                face.addPath(holePath(toMm(hole.at), toMm(hole.reach), nmToMm(hole.diameter)));
            painter.setPen(Qt::NoPen);
            painter.setBrush(paintcolor::maskTop());
            fillOnSide(painter, face);
        }
        // The tracks and the poured copper under the mask.
        onSide(painter, TRACK_LIFT);
        painter.setBrush(Qt::NoBrush);
        for (const Track &track : board.tracks) {
            if (track.side != side)
                continue;
            QPen pen(TRACK_COLOR, nmToMm(track.width), Qt::SolidLine, Qt::RoundCap);
            painter.setPen(pen);
            painter.drawLine(toMm(track.from), toMm(track.to));
        }
        painter.setPen(Qt::NoPen);
        painter.setBrush(TRACK_COLOR);
        if (m_fills != nullptr) {
            for (const ZoneFill &fill : *m_fills) {
                if (fill.side == side)
                    fillOnSide(painter, fill.copper);
            }
        }
        // The pads, tinned, their holes open.
        onSide(painter, TIN_LIFT);
        painter.setBrush(TIN_COLOR);
        for (const CopperPad &pad : copperPads(board, library, side)) {
            const QPointF at = toMm(pad.at);
            const QSizeF size(nmToMm(pad.sizeX), nmToMm(pad.sizeY));
            const QRectF rect(at - QPointF(size.width() / 2, size.height() / 2), size);
            QPainterPath path;
            path.setFillRule(Qt::OddEvenFill);
            switch (pad.shape) {
            case PadShape::Circle:
                path.addEllipse(rect);
                break;
            case PadShape::Rect:
                path.addRect(rect);
                break;
            case PadShape::Oval: {
                const double round = std::min(rect.width(), rect.height()) / 2;
                path.addRoundedRect(rect, round, round);
                break;
            }
            }
            if (pad.drill > 0)
                path.addPath(holePath(at, toMm(pad.drillReach), nmToMm(pad.drill)));
            fillOnSide(painter, path);
        }
        onSide(painter, SILKSCREEN_LIFT);
        paintSilkscreenLayer(painter, board, library, side, paintcolor::silkscreenTop());
    }

    const Design &m_design;
    const QList<ZoneFill> *m_fills = nullptr;
    // Seen from below: the bottom side is the one seen.
    bool m_bottom;
    BoardSide m_near;
    // From the board's X and Y to those of the side seen, the middle at 0.
    QTransform m_xy;
    // The viewer's right, down and way to him in that space.
    Point3 m_right;
    Point3 m_down;
    Point3 m_towards;
    // The edge of the board, its slots in it (boardEdgePath()), and its lines.
    QPainterPath m_outline;
    QList<QPolygonF> m_edgeLines;
    // The solids beyond the board, its edge, and those on the side seen,
    // each the far ones first.
    QList<Solid> m_far;
    QList<Solid> m_walls;
    QList<Solid> m_nearSolids;
    // The middle of the picture, the viewer, and how far apart they are.
    Point3 m_middle;
    Point3 m_eye;
    double m_eyeDistance = 1;
    // How far from the middle the farthest corner is.
    double m_radius = 0;
    QTransform m_base;
    // The plane onSide() last chose, to the device.
    mutable QTransform m_onSide;
    double m_scale = 1;
    QPointF m_shift;
};

} // namespace

void paintBoard3d(QPainter &painter, const Design &design, const QList<ZoneFill> &fills,
                  const BoardView &view, const QRectF &target, double zoom, const QPointF &pan,
                  Board3dHits *hits)
{
    if (hits != nullptr)
        *hits = Board3dHits();
    BoardScene(design, view, &fills).paint(painter, target, zoom, pan, hits);
}

ObjectId Board3dHits::placementAt(const QPointF &point) const
{
    // The last drawn there is the one seen.
    for (qsizetype i = faces.size() - 1; i >= 0; --i) {
        if (faces.at(i).containsPoint(point, Qt::OddEvenFill))
            return placements.at(i);
    }
    return ObjectId();
}

Board3dFit board3dFit(const Design &design, const BoardView &view, const QRectF &target)
{
    return BoardScene(design, view).fitAll(target);
}

double board3dActualZoom(const Design &design, const BoardView &view, const QRectF &target,
                         double pixelsPerMm)
{
    const BoardScene scene(design, view);
    const double drawn = scene.fitScale(target) * scene.millimetreDrawn();
    return drawn > 0 ? pixelsPerMm / drawn : 1;
}

} // namespace ppcb
