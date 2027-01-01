#pragma once

#include "footprint.h"
#include "project.h"
#include "zonefill.h"

#include <QColor>
#include <QList>
#include <QPolygonF>
#include <QRectF>

class QPainter;

namespace ppcb {

// A picture of parts in three dimensions, seen from above, in front and to
// the right at the angles of an isometric drawing: what a footprint's body
// looks like, and a whole board.

// A point in millimetres: X across and Y down the page as on the board, Z
// up from its top.
struct Point3
{
    double x = 0;
    double y = 0;
    double z = 0;
};

// One flat face of a solid, its corners going round it, and the way it
// faces out.
struct SolidFace
{
    QList<Point3> corners;
    Point3 normal;
    QColor color;
};

// The faces of a box over 'plan' (millimetres) from 'bottom' to 'top'.
QList<SolidFace> boxFaces(const QRectF &plan, double bottom, double top, const QColor &color);
// A band of colour round a cylinder, from 'from' to 'to' along its axis:
// the X or Y of its plan for a lying one, Z for an upright one.
struct ColourStripe
{
    double from = 0;
    double to = 0;
    QColor color;
};
// A cylinder standing up in the square 'plan', from 'bottom' to 'top';
// 'stripes' (ColourStripe, along Z) are painted round it where they reach
// it.
QList<SolidFace> uprightFaces(const QRectF &plan, double bottom, double top, const QColor &color,
                              const QList<ColourStripe> &stripes = {});
// A cylinder lying along the longer side of 'plan', as thick as the
// shorter, its underside at 'bottom'; with 'shortSide', along the shorter
// side, as thick as the longer: a disc on its edge.
// 'stripes' are painted round it where they reach it.
QList<SolidFace> lyingFaces(const QRectF &plan, double bottom, const QColor &color,
                            bool shortSide = false, const QList<ColourStripe> &stripes = {});
// A cone standing up in the square 'plan', from 'bottom' to 'top', its top
// 'topWidth' across (0 for a point).
QList<SolidFace> coneFaces(const QRectF &plan, double bottom, double top, double topWidth,
                           const QColor &color);
// Half an ellipsoid standing on the circle in the square 'plan', from
// 'bottom' up to its top at 'top'.
QList<SolidFace> domeFaces(const QRectF &plan, double bottom, double top, const QColor &color);

// The pieces of the body of 'footprint' over the board, in the footprint's
// millimetres, a convex solid each; none when it has no body. 'bands', the
// colour bands of a resistor (resistorColourBands()), are painted round its
// cylinders lying the way the longest one along its plan lies, laid over
// their whole length from its least X or Y by bandSpans(): the first on a
// thick end where it has one. Without such a cylinder they go round its
// tallest upright one, the first at its bottom.
QList<QList<SolidFace>> bodySolids(const Footprint &footprint, const QList<int> &bands = {});

// The colour bands bodySolids() paints round the body of 'placement': its
// resistorColourBands() when its footprint has cylinders to carry them;
// none else.
QList<int> placementBands(const Placement &placement, const Library &library);

// The leads of the body of 'footprint', in its millimetres, round wires,
// each straight piece the faces of a convex solid: from each numbered pad
// with a hole into the piece of the body nearest it, straight up into the
// lowest piece standing over it, or up and then, bent round, into the piece
// beside it (out of the middle of a box's side, of a lying cylinder's end,
// slanting into the underside of a round one). None without a body.
QList<QList<SolidFace>> leadSolids(const Footprint &footprint);

// The faces of 'footprint' on a piece of board 1.5 mm thick round it: the
// board, its pads on the side of the part, and its body and leads if it
// has a body.
QList<SolidFace> footprintFaces(const Footprint &footprint);
// A project of one piece of board, as footprintFaces() draws it, with
// 'footprint' alone on it: for the views that take a whole project.
Design footprintDesign(const Footprint &footprint);

// Paints the faces that face the viewer, the far ones first, each shaded by
// how it turns to the light, fitted into 'target' (the painter's units).
void paintIsometric(QPainter &painter, const QList<SolidFace> &faces, const QRectF &target);

// How high over the board an isometric drawing sees it, in degrees: the
// footprints' pictures (footprintFaces()) and the board from a corner.
constexpr double ISOMETRIC_TILT = 35.264389682754654;

// How a whole board is seen (paintBoard3d()): from 'turn' degrees round it,
// 0 from the middle of its edge of the greatest Y, 90 from that of the
// least X, and so on the way the board's corners go seen from the top (45
// is how footprintFaces() is seen); 'tilt' degrees over it, 0 from the
// side, 90 straight from above, its Y down the picture then, -90 straight
// from below; below it the bottom side is the one seen. 'bare' leaves out
// what is soldered onto it, the parts with their leads, the wire links
// and the solder.
struct BoardView
{
    double turn = 45;
    double tilt = ISOMETRIC_TILT;
    bool bare = false;
};

// Paints the board of 'design' in three dimensions as 'view' sees it: the
// board within its outline, 1.5 mm thick, with its holes; on the side seen
// its tracks and the fills of its copper areas ('fills', zoneFills()) under
// the solder mask, its pads tinned and
// its silkscreen; the bodies of the parts (bodySolids()), those of the other
// side showing past the board's edge; the wires of wire links over the top;
// the solder of the leads and wires through the board on the side away from
// them, the ends of the leads out of it.
// In perspective, from where an isometric drawing is seen: what is farther
// is smaller. Fitted into 'target', then made 'zoom' times as large about its
// middle and moved by 'pan', in the painter's units.
// What paintBoard3d() drew last of the solids on the side seen, over all
// else: each face seen, where it was drawn, the far ones first, and the
// placement whose body it is (a null id for leads and wires).
struct Board3dHits
{
    QList<QPolygonF> faces;
    QList<ObjectId> placements;
    // The placement whose body is drawn at 'point' over the rest; a null
    // id for none.
    ObjectId placementAt(const QPointF &point) const;
};
// 'hits', when given, is filled with what is drawn.
void paintBoard3d(QPainter &painter, const Design &design, const QList<ZoneFill> &fills,
                  const BoardView &view, const QRectF &target, double zoom = 1,
                  const QPointF &pan = QPointF(), Board3dHits *hits = nullptr);
// The zoom and the pan of paintBoard3d() that fit what it draws of 'design',
// as 'view' sees it now, into 'target', in its middle.
struct Board3dFit
{
    double zoom = 1;
    QPointF pan;
};
Board3dFit board3dFit(const Design &design, const BoardView &view, const QRectF &target);
// The zoom of paintBoard3d() at which a millimetre across the middle of
// the board's face is 'pixelsPerMm' long: its real size on the screen.
double board3dActualZoom(const Design &design, const BoardView &view, const QRectF &target,
                         double pixelsPerMm);

} // namespace ppcb
