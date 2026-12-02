#pragma once

#include "footprint.h"
#include "project.h"

#include <QColor>
#include <QList>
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
// A cylinder standing up in the square 'plan', from 'bottom' to 'top'.
QList<SolidFace> uprightFaces(const QRectF &plan, double bottom, double top, const QColor &color);
// A cylinder lying along the longer side of 'plan', as thick as the
// shorter, its underside at 'bottom'.
QList<SolidFace> lyingFaces(const QRectF &plan, double bottom, const QColor &color);

// The body of 'footprint' over the board, in the footprint's millimetres;
// a thin box over the drawing of its silkscreen when it has no body.
QList<SolidFace> bodyFaces(const Footprint &footprint);

// The faces of 'footprint' on a piece of board 1.6 mm thick round it: the
// board, its pads on the side of the part, and its body; a thin box over
// the drawing of its silkscreen when it has no body.
QList<SolidFace> footprintFaces(const Footprint &footprint);

// Paints the faces that face the viewer, the far ones first, each shaded by
// how it turns to the light, fitted into 'target' (the painter's units).
void paintIsometric(QPainter &painter, const QList<SolidFace> &faces, const QRectF &target);

// How a whole board is seen (paintBoard3d()): from one of its four corners,
// 'corner' 0 to 3, each the board turned a quarter on from the last, the
// first as footprintFaces() is seen; from above, or with 'bottom' from
// below, the board turned over left to right. Its 'angle' may instead be
// straight from above, its X across and Y down the picture, or from the
// side, its edge of the greatest Y nearest and its up up the picture; both
// turned by 'corner' as well.
enum class BoardAngle { Corner, Top, Side };
struct BoardView
{
    int corner = 0;
    bool bottom = false;
    BoardAngle angle = BoardAngle::Corner;
};

// Paints the board of 'design' in three dimensions as 'view' sees it: the
// board within its outline, 1.6 mm thick, with its holes; on the side seen
// its tracks and poured copper under the solder mask, its pads tinned and
// its silkscreen; the bodies of the parts (bodyFaces()), those of the other
// side showing past the board's edge; the wires of wire links over the top.
// In perspective, from where an isometric drawing is seen: what is farther
// is smaller. Fitted into 'target', then made 'zoom' times as large about its
// middle and moved by 'pan', in the painter's units.
void paintBoard3d(QPainter &painter, const Design &design, const BoardView &view,
                  const QRectF &target, double zoom = 1, const QPointF &pan = QPointF());
// The zoom of paintBoard3d() at which a millimetre across the middle of
// the board's face is 'pixelsPerMm' long: its real size on the screen.
double board3dActualZoom(const Design &design, const BoardView &view, const QRectF &target,
                         double pixelsPerMm);

} // namespace ppcb
