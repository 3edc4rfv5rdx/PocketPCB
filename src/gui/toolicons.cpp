#include "toolicons.h"

#include <QFont>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPolygonF>
#include <QToolBar>

namespace ppcb {

namespace {

// The height of the letters of the Versions and the Text pictures, in units
// of the square.
const int VERSIONS_TEXT_SIZE = 9;

// The pictures are drawn on a square of TOOL_ICON_SIZE units, a unit a
// pixel. Lines are two units wide and straight ones run on whole units, so
// that each covers two whole rows of pixels and stays sharp; the bus four.
const qreal LINE_WIDTH = 2.0;
const qreal BUS_WIDTH = 4.0;
const qreal DOT_RADIUS = 2.0;
// The knobs of the sliders of Project properties.
const qreal KNOB_RADIUS = 3.0;
// Pixels per unit of the larger of the two pixmaps.
const int SHARP_SCALE = 2;
// The buttons of the strip of tools: how much of the colour of the text
// shows behind one under the mouse and one held down, and how much of the
// colour of a choice behind one that stays pressed, 0 to 255; a frame of
// that colour goes round it. Every button has a frame, unseen unless
// pressed, so that none grows when pressed and moves the others.
const int HOVER_ALPHA = 30;
const int HELD_ALPHA = 60;
const int PRESSED_ALPHA = 90;
// The arrow beside a button that has a menu, in pixels.
const int MENU_ARROW_WIDTH = 12;

QPolygonF polygon(std::initializer_list<QPointF> points)
{
    return QPolygonF(QList<QPointF>(points));
}

void dot(QPainter &painter, const QPointF &at, const QColor &color)
{
    painter.save();
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    painter.drawEllipse(at, DOT_RADIUS, DOT_RADIUS);
    painter.restore();
}

// A curved arrow going left and back: undo, and mirrored, redo.
void drawUndoArrow(QPainter &painter)
{
    QPainterPath path;
    path.moveTo(20, 19);
    path.cubicTo(20, 11, 16, 9, 6, 9);
    painter.drawPath(path);
    painter.drawPolyline(polygon({{10, 5}, {6, 9}, {10, 13}}));
}

void draw(QPainter &painter, ToolIcon icon, const QColor &color)
{
    switch (icon) {
    case ToolIcon::Menu:
        for (const qreal y : {6.0, 12.0, 18.0})
            painter.drawLine(QPointF(4, y), QPointF(20, y));
        break;
    case ToolIcon::ProjectProperties:
        // Three upright sliders, each with its knob, bolder than a dot: not
        // to be taken for the lines of the menu.
        for (const QPointF &knob : {QPointF(5, 9), QPointF(12, 16), QPointF(19, 7)}) {
            painter.drawLine(QPointF(knob.x(), 3), QPointF(knob.x(), 21));
            painter.save();
            painter.setPen(Qt::NoPen);
            painter.setBrush(color);
            painter.drawEllipse(knob, KNOB_RADIUS, KNOB_RADIUS);
            painter.restore();
        }
        break;
    case ToolIcon::Save:
        painter.drawPolygon(polygon({{4, 4}, {17, 4}, {20, 7}, {20, 20}, {4, 20}}));
        painter.drawRect(QRectF(8, 4, 7, 5));
        painter.drawRect(QRectF(7, 13, 10, 7));
        break;
    case ToolIcon::Recent:
        // A clock.
        painter.drawEllipse(QPointF(12, 12), 8, 8);
        painter.drawPolyline(polygon({{12, 7}, {12, 12}, {16, 12}}));
        break;
    case ToolIcon::Print:
        // A printer: the paper in, the body, the sheet out.
        painter.drawPolyline(polygon({{7, 9}, {7, 4}, {17, 4}, {17, 9}}));
        painter.drawRect(QRectF(4, 9, 16, 8));
        painter.drawRect(QRectF(7, 14, 10, 6));
        break;
    case ToolIcon::Pdf:
        // A page with its corner folded and an arrow down out of it.
        painter.drawPolyline(polygon({{14, 4}, {6, 4}, {6, 20}, {18, 20}, {18, 8}, {14, 4}, {14, 8},
                                      {18, 8}}));
        painter.drawLine(QPointF(12, 9), QPointF(12, 17));
        painter.drawPolyline(polygon({{9, 14}, {12, 17}, {15, 14}}));
        break;
    case ToolIcon::Undo:
        drawUndoArrow(painter);
        break;
    case ToolIcon::Redo:
        painter.save();
        painter.translate(TOOL_ICON_SIZE, 0);
        painter.scale(-1, 1);
        drawUndoArrow(painter);
        painter.restore();
        break;
    case ToolIcon::Select:
        painter.drawPolygon(polygon({{6, 3}, {6, 19}, {10, 15.5}, {13, 21.5}, {15.5, 20.5},
                                     {12.5, 14.5}, {18, 14.5}}));
        break;
    case ToolIcon::Wire:
        painter.drawPolyline(polygon({{3, 19}, {10, 19}, {10, 6}, {21, 6}}));
        dot(painter, {3, 19}, color);
        dot(painter, {21, 6}, color);
        break;
    case ToolIcon::Bus: {
        // Upright, two wires coming in from the left with a slant.
        painter.drawPolyline(polygon({{3, 7}, {10, 7}, {14, 11}}));
        painter.drawPolyline(polygon({{3, 15}, {10, 15}, {14, 19}}));
        QPen bus = painter.pen();
        bus.setWidthF(BUS_WIDTH);
        painter.setPen(bus);
        painter.drawLine(QPointF(16, 3), QPointF(16, 21));
        break;
    }
    case ToolIcon::Label:
        painter.drawPolygon(polygon({{3, 8}, {15, 8}, {20, 12}, {15, 16}, {3, 16}}));
        painter.drawLine(QPointF(20, 12), QPointF(22, 12));
        break;
    case ToolIcon::Power:
        painter.drawLine(QPointF(12, 3), QPointF(12, 12));
        painter.drawLine(QPointF(5, 12), QPointF(19, 12));
        painter.drawLine(QPointF(8, 16), QPointF(16, 16));
        painter.drawLine(QPointF(11, 20), QPointF(13, 20));
        break;
    case ToolIcon::NoConnect:
        painter.drawLine(QPointF(2, 12), QPointF(12, 12));
        painter.drawLine(QPointF(7, 7), QPointF(17, 17));
        painter.drawLine(QPointF(17, 7), QPointF(7, 17));
        break;
    case ToolIcon::Outline:
        // A board with a corner cut off, drawn corner by corner.
        painter.drawPolyline(polygon({{4, 20}, {4, 4}, {14, 4}, {20, 10}, {20, 15}}));
        dot(painter, {4, 20}, color);
        dot(painter, {20, 15}, color);
        break;
    case ToolIcon::CutOut: {
        // A board with a notch in its top edge, and the rectangle that made it.
        painter.drawPolygon(
            polygon({{3, 9}, {9, 9}, {9, 14}, {15, 14}, {15, 9}, {21, 9}, {21, 20}, {3, 20}}));
        QPen cut = painter.pen();
        cut.setStyle(Qt::DotLine);
        painter.setPen(cut);
        painter.drawPolyline(polygon({{9, 9}, {9, 3}, {15, 3}, {15, 9}}));
        break;
    }
    case ToolIcon::Zone: {
        // A copper area: an outline drawn corner by corner, hatched inside.
        const QPolygonF area = polygon({{4, 20}, {4, 4}, {14, 4}, {20, 10}, {20, 20}});
        painter.drawPolygon(area);
        painter.save();
        QPainterPath clip;
        clip.addPolygon(area);
        painter.setClipPath(clip);
        for (int x = -16; x <= 20; x += 5)
            painter.drawLine(QPointF(x, 22), QPointF(x + 18, 4));
        painter.restore();
        break;
    }
    case ToolIcon::HideSilkscreen: {
        // An eye crossed out.
        QPainterPath eye(QPointF(2, 12));
        eye.quadTo(QPointF(12, 2), QPointF(22, 12));
        eye.quadTo(QPointF(12, 22), QPointF(2, 12));
        painter.drawPath(eye);
        painter.drawEllipse(QPointF(12, 12), 3, 3);
        painter.drawLine(QPointF(4, 20), QPointF(20, 4));
        break;
    }
    case ToolIcon::KeepOut: {
        // A keep-out area: the same outline, crossed out.
        painter.drawPolygon(polygon({{4, 20}, {4, 4}, {14, 4}, {20, 10}, {20, 20}}));
        painter.drawLine(QPointF(7, 7), QPointF(17, 17));
        painter.drawLine(QPointF(7, 17), QPointF(17, 7));
        break;
    }
    case ToolIcon::Slot:
        // A board with a long narrow slot through it.
        painter.drawRect(QRectF(3, 4, 18, 16));
        painter.drawRoundedRect(QRectF(7, 10, 10, 4), 2, 2);
        break;
    case ToolIcon::RectangleBoard:
        // A board with its width marked over it.
        painter.drawRect(QRectF(4, 9, 16, 11));
        painter.drawLine(QPointF(4, 5), QPointF(20, 5));
        painter.drawLine(QPointF(4, 3), QPointF(4, 7));
        painter.drawLine(QPointF(20, 3), QPointF(20, 7));
        break;
    case ToolIcon::Hole:
        // A hole with its middle marked.
        painter.drawEllipse(QPointF(12, 12), 7, 7);
        painter.drawLine(QPointF(12, 2), QPointF(12, 8));
        painter.drawLine(QPointF(12, 16), QPointF(12, 22));
        painter.drawLine(QPointF(2, 12), QPointF(8, 12));
        painter.drawLine(QPointF(16, 12), QPointF(22, 12));
        break;
    case ToolIcon::Track: {
        // A track from pad to pad with a bend at 45 degrees.
        QPen track = painter.pen();
        track.setWidthF(BUS_WIDTH);
        painter.save();
        painter.setPen(track);
        painter.drawPolyline(polygon({{5, 19}, {11, 19}, {19, 11}, {19, 5}}));
        painter.restore();
        dot(painter, {5, 19}, color);
        dot(painter, {19, 5}, color);
        break;
    }
    case ToolIcon::Autoplace:
        // A board with two parts in it, and an arrow bringing a third in
        // from the right.
        painter.drawRect(QRectF(3, 3, 12, 18));
        painter.drawRect(QRectF(6, 6, 6, 4));
        painter.drawRect(QRectF(6, 14, 6, 4));
        painter.drawLine(QPointF(21, 12), QPointF(15, 12));
        painter.drawPolyline(polygon({{18, 9}, {15, 12}, {18, 15}}));
        break;
    case ToolIcon::Autoroute: {
        // A track from pad to pad laid round a square in its way.
        painter.drawRect(QRectF(9, 9, 8, 8));
        QPen track = painter.pen();
        track.setWidthF(BUS_WIDTH);
        painter.save();
        painter.setPen(track);
        painter.drawPolyline(polygon({{4, 20}, {4, 7}, {7, 4}, {20, 4}}));
        painter.restore();
        dot(painter, {4, 20}, color);
        dot(painter, {20, 4}, color);
        break;
    }
    case ToolIcon::UpdateBoard:
        // A sheet, an arrow down and right from it, and a board with two pads.
        painter.drawRect(QRectF(3, 3, 9, 7));
        painter.drawPolyline(polygon({{7, 10}, {7, 16}, {12, 16}}));
        painter.drawPolyline(polygon({{10, 14}, {12, 16}, {10, 18}}));
        painter.drawRect(QRectF(13, 11, 8, 10));
        painter.drawEllipse(QPointF(15.5, 16), 1, 1);
        painter.drawEllipse(QPointF(18.5, 16), 1, 1);
        break;
    case ToolIcon::Lock:
        // A padlock: its body and the shackle over it.
        painter.drawRect(QRectF(6, 11, 12, 9));
        painter.drawPolyline(polygon({{8, 11}, {8, 8}}));
        painter.drawPolyline(polygon({{16, 11}, {16, 8}}));
        painter.drawArc(QRectF(8, 4, 8, 8), 0, 180 * 16);
        painter.drawLine(QPointF(12, 14), QPointF(12, 17));
        break;
    case ToolIcon::Rotate:
        // Three quarters round from the top, ending on the right going up.
        painter.drawArc(QRectF(5, 5, 14, 14), 90 * 16, 270 * 16);
        painter.drawPolyline(polygon({{16, 13}, {19, 9.5}, {22, 13}}));
        break;
    case ToolIcon::Mirror: {
        painter.drawPolygon(polygon({{10, 5}, {10, 19}, {3, 19}}));
        painter.save();
        painter.setBrush(color);
        painter.drawPolygon(polygon({{14, 5}, {14, 19}, {21, 19}}));
        painter.restore();
        QPen axis = painter.pen();
        axis.setStyle(Qt::DashLine);
        painter.setPen(axis);
        painter.drawLine(QPointF(12, 2), QPointF(12, 22));
        break;
    }
    case ToolIcon::Delete:
        painter.drawLine(QPointF(4, 6), QPointF(20, 6));
        painter.drawPolyline(polygon({{9, 6}, {9, 3}, {15, 3}, {15, 6}}));
        painter.drawPolyline(polygon({{6, 6}, {7, 21}, {17, 21}, {18, 6}}));
        painter.drawLine(QPointF(10, 10), QPointF(10, 17));
        painter.drawLine(QPointF(14, 10), QPointF(14, 17));
        break;
    case ToolIcon::ZoomIn:
    case ToolIcon::ZoomOut:
        painter.drawEllipse(QPointF(10, 10), 6.5, 6.5);
        painter.drawLine(QPointF(15, 15), QPointF(21, 21));
        painter.drawLine(QPointF(7, 10), QPointF(13, 10));
        if (icon == ToolIcon::ZoomIn)
            painter.drawLine(QPointF(10, 7), QPointF(10, 13));
        break;
    case ToolIcon::ZoomFit:
    case ToolIcon::ZoomFitDrawing:
        // The page, or a zigzag for what is drawn on it, and arrows out.
        if (icon == ToolIcon::ZoomFit)
            painter.drawRect(QRectF(8, 8, 8, 8));
        else
            painter.drawPolyline(polygon({{8, 12}, {9, 9}, {11, 15}, {13, 9}, {15, 15}, {16, 12}}));
        for (const QPointF &corner : {QPointF(3, 3), QPointF(21, 3), QPointF(21, 21), QPointF(3, 21)}) {
            // An arrow from the middle to the corner.
            const QPointF from = corner + (QPointF(12, 12) - corner) * 0.45;
            painter.drawLine(from, corner);
            const QPointF along((corner.x() > 12 ? -4 : 4), 0);
            const QPointF down(0, (corner.y() > 12 ? -4 : 4));
            painter.drawPolyline(polygon({corner + along, corner, corner + down}));
        }
        break;
    case ToolIcon::ActualSize: {
        painter.drawLine(QPointF(5, 7), QPointF(7, 5));
        painter.drawLine(QPointF(7, 5), QPointF(7, 19));
        painter.drawLine(QPointF(17, 7), QPointF(19, 5));
        painter.drawLine(QPointF(19, 5), QPointF(19, 19));
        dot(painter, {13, 9.5}, color);
        dot(painter, {13, 15.5}, color);
        break;
    }
    case ToolIcon::BrightGrid:
        // A grid of three lines each way.
        for (const qreal at : {6.0, 12.0, 18.0}) {
            painter.drawLine(QPointF(at, 3), QPointF(at, 21));
            painter.drawLine(QPointF(3, at), QPointF(21, at));
        }
        break;
    case ToolIcon::Library:
        painter.drawRect(QRectF(3, 5, 4, 15));
        painter.drawRect(QRectF(9, 5, 4, 15));
        painter.drawPolygon(polygon({{15, 6}, {18, 5}, {21, 19}, {18, 20}}));
        break;
    case ToolIcon::Properties:
        for (const qreal y : {6.0, 12.0, 18.0}) {
            dot(painter, {5, y}, color);
            painter.drawLine(QPointF(9, y), QPointF(20, y));
        }
        break;
    case ToolIcon::Nets:
        painter.drawPolyline(polygon({{5, 18}, {12, 6}, {19, 16}}));
        painter.drawLine(QPointF(12, 6), QPointF(12, 20));
        dot(painter, {5, 18}, color);
        dot(painter, {12, 6}, color);
        dot(painter, {19, 16}, color);
        dot(painter, {12, 20}, color);
        break;
    case ToolIcon::Erc:
        painter.drawPolygon(polygon({{12, 3}, {21.5, 20}, {2.5, 20}}));
        painter.drawLine(QPointF(12, 9), QPointF(12, 14));
        dot(painter, {12, 17}, color);
        break;
    case ToolIcon::Drc:
        // A board with a mark of warning on it.
        painter.drawRect(QRectF(3, 4, 18, 16));
        painter.drawLine(QPointF(12, 8), QPointF(12, 13));
        dot(painter, {12, 16.5}, color);
        break;
    case ToolIcon::Bom:
        painter.drawRect(QRectF(4, 4, 16, 16));
        for (const qreal y : {9.0, 13.0, 17.0})
            painter.drawLine(QPointF(4, y), QPointF(20, y));
        painter.drawLine(QPointF(9, 9), QPointF(9, 20));
        break;
    case ToolIcon::Versions:
    case ToolIcon::SheetText: {
        // "Ver" or "Txt" in bold letters in a frame, as a picture: the same
        // in every language.
        painter.drawRect(QRectF(2, 4, 20, 16));
        QFont font = painter.font();
        font.setBold(true);
        font.setPixelSize(VERSIONS_TEXT_SIZE);
        painter.setFont(font);
        painter.drawText(QRectF(0, 0, TOOL_ICON_SIZE, TOOL_ICON_SIZE), Qt::AlignCenter,
                         icon == ToolIcon::Versions ? QStringLiteral("Ver")
                                                    : QStringLiteral("Txt"));
        break;
    }
    case ToolIcon::FootprintEditor:
        // The body of a DIP package seen from above, three pads on each side.
        painter.drawRect(QRectF(8, 3, 8, 18));
        for (const qreal y : {6.0, 12.0, 18.0}) {
            painter.drawLine(QPointF(3, y), QPointF(6, y));
            painter.drawLine(QPointF(18, y), QPointF(21, y));
        }
        break;
    case ToolIcon::Pad:
        // A round pad with its hole.
        painter.drawEllipse(QPointF(12, 12), 8, 8);
        painter.drawEllipse(QPointF(12, 12), 3, 3);
        break;
    case ToolIcon::PadRow:
        // A column of pads, the first square.
        painter.drawRect(QRectF(9, 2, 6, 6));
        painter.drawEllipse(QPointF(12, 13), 3, 3);
        painter.drawEllipse(QPointF(12, 20), 3, 3);
        break;
    case ToolIcon::Origin:
        // A cross with a ring: the point the part is held by.
        painter.drawEllipse(QPointF(12, 12), 5, 5);
        painter.drawLine(QPointF(12, 2), QPointF(12, 22));
        painter.drawLine(QPointF(2, 12), QPointF(22, 12));
        break;
    case ToolIcon::DrawLine:
        // A line between its two ends.
        painter.drawLine(QPointF(5, 19), QPointF(19, 5));
        dot(painter, {5, 19}, color);
        dot(painter, {19, 5}, color);
        break;
    case ToolIcon::DrawRect:
        painter.drawRect(QRectF(4, 6, 16, 12));
        break;
    case ToolIcon::DrawCircle:
        painter.drawEllipse(QPointF(12, 12), 8, 8);
        dot(painter, {12, 12}, color);
        break;
    case ToolIcon::DrawArc: {
        // A quarter round its centre.
        QPainterPath arc;
        arc.moveTo(20, 12);
        arc.arcTo(QRectF(4, 4, 16, 16), 0, 90);
        painter.drawPath(arc);
        dot(painter, {12, 12}, color);
        break;
    }
    case ToolIcon::DrawPolygon:
        painter.drawPolygon(polygon({{4, 18}, {9, 5}, {20, 9}, {17, 19}}));
        break;
    case ToolIcon::Measure:
        // A ruler with its marks.
        painter.drawRect(QRectF(2, 8, 20, 8));
        for (const qreal x : {6.0, 10.0, 14.0, 18.0})
            painter.drawLine(QPointF(x, 8), QPointF(x, x == 10.0 || x == 18.0 ? 13 : 11));
        break;
    case ToolIcon::DrawText:
        // A T.
        painter.drawLine(QPointF(5, 5), QPointF(19, 5));
        painter.drawLine(QPointF(12, 5), QPointF(12, 20));
        break;
    case ToolIcon::Pin:
        // The edge of a body and a pin out of it, its end where a wire goes.
        painter.drawLine(QPointF(14, 4), QPointF(14, 20));
        painter.drawLine(QPointF(4, 12), QPointF(14, 12));
        dot(painter, {4, 12}, color);
        break;
    case ToolIcon::ReadyMade:
        // A resistor: the simplest of the pieces drawn to the standards.
        painter.drawRect(QRectF(7, 9, 10, 6));
        painter.drawLine(QPointF(2, 12), QPointF(7, 12));
        painter.drawLine(QPointF(17, 12), QPointF(22, 12));
        break;
    case ToolIcon::Board3d:
        // A board seen from a corner, its edge below, a box standing on it.
        painter.drawPolygon(polygon({{2, 14}, {12, 9}, {22, 14}, {12, 19}}));
        painter.drawPolyline(polygon({{2, 14}, {2, 16}, {12, 21}, {22, 16}, {22, 14}}));
        painter.drawLine(QPointF(12, 19), QPointF(12, 21));
        painter.drawPolygon(polygon({{8, 9}, {12, 7}, {16, 9}, {12, 11}}));
        painter.drawPolyline(polygon({{8, 9}, {8, 12}, {12, 14}, {16, 12}, {16, 9}}));
        painter.drawLine(QPointF(12, 11), QPointF(12, 14));
        break;
    case ToolIcon::Help: {
        // A question mark in a circle.
        painter.drawEllipse(QPointF(12, 12), 9.5, 9.5);
        QPainterPath hook(QPointF(9, 9));
        hook.arcTo(QRectF(9, 6, 6, 6), 180, -270);
        hook.lineTo(QPointF(12, 14.5));
        painter.drawPath(hook);
        dot(painter, {12, 17.5}, color);
        break;
    }
    }
}

// A picture 'drawing' paints on the square of units, with lines of 'color'.
template <typename Drawing>
QPixmap pixmap(const QColor &color, int scale, Drawing drawing)
{
    QPixmap result(TOOL_ICON_SIZE * scale, TOOL_ICON_SIZE * scale);
    result.fill(Qt::transparent);
    QPainter painter(&result);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.scale(scale, scale);
    // Square ends and corners: they end on whole units too.
    painter.setPen(QPen(color, LINE_WIDTH, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    painter.setBrush(Qt::NoBrush);
    drawing(painter);
    painter.end();
    result.setDevicePixelRatio(scale);
    return result;
}

// The same picture at both scales.
template <typename Drawing>
QIcon sharpIcon(const QColor &color, Drawing drawing)
{
    QIcon result;
    result.addPixmap(pixmap(color, 1, drawing));
    result.addPixmap(pixmap(color, SHARP_SCALE, drawing));
    return result;
}

} // namespace

void showNotSaved(QWidget *button, bool notSaved)
{
    // The red of the Save button while something is not saved.
    static const char NOT_SAVED_COLOR[] = "#c25450";
    button->setStyleSheet(notSaved ? QStringLiteral("QToolButton { background: %1; }")
                                         .arg(QLatin1String(NOT_SAVED_COLOR))
                                   : QString());
}

QIcon toolIcon(ToolIcon icon, const QColor &color)
{
    return sharpIcon(color, [icon, &color](QPainter &painter) { draw(painter, icon, color); });
}

QPixmap questionPixmap(const QColor &color, int size, qreal ratio)
{
    QPixmap result(QSize(size, size) * ratio);
    result.setDevicePixelRatio(ratio);
    result.fill(Qt::transparent);
    QPainter painter(&result);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QFont font = painter.font();
    font.setBold(true);
    font.setPixelSize(size);
    painter.setFont(font);
    painter.setPen(color);
    painter.drawText(QRect(0, 0, size, size), Qt::AlignCenter, QStringLiteral("?"));
    return result;
}

QIcon layerIcon(const QColor &front, const QColor &back, const QColor &color)
{
    return sharpIcon(color, [&front, &back](QPainter &painter) {
        // Two sheets of copper, the one chosen in front, framed in the
        // colour of the lines.
        painter.setBrush(back);
        painter.drawRect(QRectF(9, 3, 12, 12));
        painter.setBrush(front);
        painter.drawRect(QRectF(3, 9, 12, 12));
    });
}

void styleToolBar(QToolBar *bar)
{
    bar->setIconSize(QSize(TOOL_ICON_SIZE, TOOL_ICON_SIZE));
    bar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    const QColor color = bar->palette().color(QPalette::WindowText);
    const QColor pressed = bar->palette().color(QPalette::Highlight);
    const auto rgba = [](const QColor &c, int alpha) {
        return QStringLiteral("rgba(%1, %2, %3, %4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(alpha);
    };
    bar->setStyleSheet(
        QStringLiteral("QToolButton { border: 1px solid transparent; border-radius: 3px; "
                       "padding: 2px; background: transparent; }"
                       "QToolButton:hover { background-color: %1; }"
                       "QToolButton:pressed { background-color: %2; }"
                       "QToolButton:checked { background-color: %3; border-color: %4; }"
                       "QToolButton::menu-indicator { image: none; }"
                       "QToolButton[popupMode=\"1\"] { padding-right: %5px; }"
                       "QToolButton::menu-button { border: none; width: %5px; }")
            .arg(rgba(color, HOVER_ALPHA), rgba(color, HELD_ALPHA), rgba(pressed, PRESSED_ALPHA),
                 pressed.name(), QString::number(MENU_ARROW_WIDTH)));
}

namespace {

// The rules of the grey blue buttons for the buttons 'button' picks.
QString greyBlueButtons(const QString &button)
{
    return QStringLiteral("%1 { background-color: #d3dde8; color: #1e2a36;"
                          " border: 1px solid #8fa3b8; border-radius: 3px; padding: 4px 10px; }"
                          "%1:hover { background-color: #c3d2e1; }"
                          "%1:pressed { background-color: #aebfd1; }"
                          "%1:disabled { background-color: #e6e9ed; color: #9aa3ad;"
                          " border-color: #c4ccd5; }")
        .arg(button);
}

} // namespace

QString panelButtonStyle(const QString &scope)
{
    return greyBlueButtons(scope.isEmpty() ? QStringLiteral("QPushButton")
                                           : scope + QStringLiteral(" QPushButton"));
}

QString overlayButtonStyle(const QColor &highlight, const QColor &highlightedText)
{
    // Solid, to stand out from the grey blue at a glance.
    return greyBlueButtons(QStringLiteral("QToolButton"))
           + QStringLiteral("QToolButton:checked { background-color: %1; color: %2;"
                            " border-color: %1; font-weight: bold; }")
                 .arg(highlight.name(), highlightedText.name());
}

} // namespace ppcb
