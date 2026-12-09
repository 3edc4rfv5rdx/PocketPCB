#include "coppershape.h"

#include "paint.h"
#include "ratsnest.h"
#include "trackedit.h"

#include <algorithm>
#include <functional>
#include <limits>

namespace ppcb {

namespace {

// The number of sides of 'core': one for a point or a line, the corners'
// for a rectangle.
int sideCount(const QPolygonF &core)
{
    return core.size() >= 3 ? int(core.size()) : 1;
}

// Side 'i' of 'core' (sideCount()): a point is a side of no length.
QLineF side(const QPolygonF &core, int i)
{
    if (core.size() < 3)
        return QLineF(core.first(), core.last());
    return QLineF(core.at(i), core.at((i + 1) % core.size()));
}

// 'at' lies inside the rectangle 'core'; never for a point or a line.
bool coreHolds(const QPolygonF &core, const QPointF &at)
{
    return core.size() >= 3 && core.containsPoint(at, Qt::OddEvenFill);
}

// The copper of 'pad', its points put on the board by 'place'.
CopperShape padShape(const Pad &pad, const std::function<QPointF(const Point &)> &place)
{
    CopperShape shape;
    if (pad.shape == PadShape::Rect) {
        const Coord x = pad.sizeX / 2;
        const Coord y = pad.sizeY / 2;
        for (const Point &corner : {Point{-x, -y}, Point{x, -y}, Point{x, y}, Point{-x, y}})
            shape.core.append(place(pad.at + corner));
        return shape;
    }
    const Coord narrow = std::min(pad.sizeX, pad.sizeY);
    const Point half = pad.sizeX > pad.sizeY ? Point{(pad.sizeX - narrow) / 2, 0}
                                             : Point{0, (pad.sizeY - narrow) / 2};
    return CopperShape::line(place(pad.at - half), place(pad.at + half), nmToMm(narrow) / 2);
}

} // namespace

CopperShape CopperShape::line(const QPointF &from, const QPointF &to, double radius)
{
    CopperShape shape;
    shape.core.append(from);
    if (to != from)
        shape.core.append(to);
    shape.radius = radius;
    return shape;
}

CopperShape CopperShape::round(const Point &at, Coord diameter)
{
    return line(toMm(at), toMm(at), nmToMm(diameter) / 2);
}

QLineF piecesNearest(const QPointF &a, const QPointF &b, const QPointF &c, const QPointF &d)
{
    if (piecesApart(a, b, c, d) == 0) {
        // Crossing: where the lines meet.
        QPointF at;
        if (QLineF(a, b).intersects(QLineF(c, d), &at) == QLineF::BoundedIntersection)
            return QLineF(at, at);
    }
    const QLineF candidates[] = {QLineF(nearestOnPiece(a, b, c), c),
                                 QLineF(nearestOnPiece(a, b, d), d),
                                 QLineF(a, nearestOnPiece(c, d, a)),
                                 QLineF(b, nearestOnPiece(c, d, b))};
    return *std::min_element(std::cbegin(candidates), std::cend(candidates),
                             [](const QLineF &x, const QLineF &y) { return x.length() < y.length(); });
}

QLineF copperNearest(const CopperShape &a, const CopperShape &b)
{
    for (const QPointF &corner : b.core) {
        if (coreHolds(a.core, corner))
            return QLineF(corner, corner);
    }
    for (const QPointF &corner : a.core) {
        if (coreHolds(b.core, corner))
            return QLineF(corner, corner);
    }
    QLineF nearest;
    double best = std::numeric_limits<double>::max();
    for (int i = 0; i < sideCount(a.core); ++i) {
        const QLineF x = side(a.core, i);
        for (int j = 0; j < sideCount(b.core); ++j) {
            const QLineF y = side(b.core, j);
            const QLineF line = piecesNearest(x.p1(), x.p2(), y.p1(), y.p2());
            if (line.length() < best) {
                best = line.length();
                nearest = line;
            }
        }
    }
    return nearest;
}

double copperApart(const CopperShape &a, const CopperShape &b)
{
    return copperNearest(a, b).length() - a.radius - b.radius;
}

double coreDistance(const CopperShape &shape, const QPointF &at)
{
    if (coreHolds(shape.core, at))
        return 0;
    double nearest = std::numeric_limits<double>::max();
    for (int i = 0; i < sideCount(shape.core); ++i) {
        const QLineF piece = side(shape.core, i);
        nearest = std::min(nearest,
                           QLineF(nearestOnPiece(piece.p1(), piece.p2(), at), at).length());
    }
    return nearest;
}

std::optional<QPointF> copperInArea(const QPolygonF &area, const CopperShape &shape)
{
    for (const QPointF &corner : shape.core) {
        if (area.containsPoint(corner, Qt::OddEvenFill))
            return corner;
    }
    for (const QPointF &corner : area) {
        if (coreHolds(shape.core, corner))
            return corner;
    }
    for (int i = 0; i < area.size(); ++i) {
        const CopperShape edge = CopperShape::line(area.at(i), area.at((i + 1) % area.size()), 0);
        const QLineF near = copperNearest(edge, shape);
        // Crossing a core of no radius, a rectangle's, is coming over too.
        if (near.length() < shape.radius || near.length() == 0)
            return near.p1();
    }
    return std::nullopt;
}

CopperShape padCopper(const Pad &pad)
{
    return padShape(pad, [](const Point &at) { return toMm(at); });
}

CopperShape placedPadCopper(const Placement &placement, const Pad &pad)
{
    return padShape(pad, [&placement](const Point &at) {
        return toMm(placedPadPoint(placement, at));
    });
}

} // namespace ppcb
