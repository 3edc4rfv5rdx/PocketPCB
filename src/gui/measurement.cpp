#include "measurement.h"

#include "format.h"
#include "paint.h"

#include <QCoreApplication>
#include <QFontMetricsF>
#include <QLineF>
#include <QPaintDevice>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace ppcb {

namespace {

// The line and the rings, and the rings' radius, in screen pixels.
const double MEASURE_PEN_PIXELS = 2.0;
const double MEASURE_END_PIXELS = 3.0;
// The plate: how far from the far end, its padding and corners, and its
// text this many times the usual size, the length larger still.
const int MEASURE_PLATE_OFFSET = 14;
const int MEASURE_PLATE_PADDING = 8;
const int MEASURE_PLATE_RADIUS = 6;
const double MEASURE_TEXT_SCALE = 1.15;
const double MEASURE_LENGTH_SCALE = 1.5;

QPen measurePen(Qt::PenStyle style)
{
    QPen pen(paintcolor::selection(), MEASURE_PEN_PIXELS, style);
    pen.setCosmetic(true);
    return pen;
}

void paintPlate(QPainter &painter, const QLineF &line, const QFont &font)
{
    // The length large, under it the distances across and up and down.
    const QString length = formatMmShortUnit(mmToNm(line.length()));
    const QString across = QStringLiteral("ΔX  ") + formatMmShort(mmToNm(line.dx()));
    const QString upDown = QStringLiteral("ΔY  ") + formatMmShort(mmToNm(line.dy()));
    // Drawn in pixels of the screen, the same size at any zoom.
    const QPointF end = painter.transform().map(line.p2());
    painter.save();
    painter.resetTransform();
    QFont small = font;
    small.setBold(true);
    if (small.pointSizeF() > 0)
        small.setPointSizeF(small.pointSizeF() * MEASURE_TEXT_SCALE);
    QFont large = small;
    if (large.pointSizeF() > 0)
        large.setPointSizeF(small.pointSizeF() * MEASURE_LENGTH_SCALE / MEASURE_TEXT_SCALE);
    const QFontMetricsF smallMetrics(small);
    const QFontMetricsF largeMetrics(large);
    const double width =
        std::max({largeMetrics.horizontalAdvance(length), smallMetrics.horizontalAdvance(across),
                  smallMetrics.horizontalAdvance(upDown)});
    const double height = largeMetrics.height() + 2 * smallMetrics.height();
    QRectF plate(0, 0, width + 2 * MEASURE_PLATE_PADDING, height + 2 * MEASURE_PLATE_PADDING);
    // Right of the end and above it, or the other way where the window
    // ends.
    const QRectF view(0, 0, painter.device()->width(), painter.device()->height());
    QPointF corner(end.x() + MEASURE_PLATE_OFFSET, end.y() - MEASURE_PLATE_OFFSET - plate.height());
    if (corner.x() + plate.width() > view.right())
        corner.setX(end.x() - MEASURE_PLATE_OFFSET - plate.width());
    if (corner.y() < view.top())
        corner.setY(end.y() + MEASURE_PLATE_OFFSET);
    plate.moveTopLeft(corner);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(QPen(paintcolor::selection(), 1.5));
    painter.setBrush(paintcolor::measureBack());
    painter.drawRoundedRect(plate, MEASURE_PLATE_RADIUS, MEASURE_PLATE_RADIUS);
    painter.setPen(paintcolor::measureText());
    QPointF at = plate.topLeft() + QPointF(MEASURE_PLATE_PADDING, MEASURE_PLATE_PADDING);
    painter.setFont(large);
    painter.drawText(at + QPointF(0, largeMetrics.ascent()), length);
    at.ry() += largeMetrics.height();
    painter.setFont(small);
    painter.drawText(at + QPointF(0, smallMetrics.ascent()), across);
    at.ry() += smallMetrics.height();
    painter.drawText(at + QPointF(0, smallMetrics.ascent()), upDown);
    painter.restore();
}

} // namespace

QString measureTitle()
{
    return QCoreApplication::translate("ppcb::Format", "Measure");
}

void paintMeasurement(QPainter &painter, const QLineF &line, const QFont &font)
{
    // A pixel of the screen in millimetres, whichever way the view turns.
    const QTransform transform = painter.transform();
    const double scale = std::hypot(transform.m11(), transform.m12());
    const double ring = scale > 0 ? MEASURE_END_PIXELS / scale : 0;
    painter.save();
    painter.setBrush(Qt::NoBrush);
    painter.setPen(measurePen(Qt::DashLine));
    painter.drawLine(line);
    painter.setPen(measurePen(Qt::SolidLine));
    for (const QPointF &end : {line.p1(), line.p2()})
        painter.drawEllipse(end, ring, ring);
    painter.restore();
    paintPlate(painter, line, font);
}

} // namespace ppcb
