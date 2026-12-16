#pragma once

#include <QColor>
#include <QIcon>

class QToolBar;
class QWidget;

namespace ppcb {

// The pictures of the buttons on the strip of tools over the canvas, and of
// the menu items they stand for.
enum class ToolIcon {
    Menu,
    Recent,
    ProjectProperties,
    Save,
    Print,
    Pdf,
    Undo,
    Redo,
    Select,
    Wire,
    Bus,
    Label,
    Power,
    NoConnect,
    Outline,
    CutOut,
    Zone,
    KeepOut,
    Slot,
    RectangleBoard,
    Hole,
    Track,
    Autoplace,
    Autoroute,
    UpdateBoard,
    Lock,
    Rotate,
    Mirror,
    Delete,
    ZoomIn,
    ZoomOut,
    ZoomFit,
    ZoomFitDrawing,
    ActualSize,
    BrightGrid,
    HideSilkscreen,
    Library,
    Properties,
    Nets,
    Erc,
    Drc,
    Bom,
    Versions,
    FootprintEditor,
    Pad,
    PadRow,
    Origin,
    DrawLine,
    DrawRect,
    DrawCircle,
    DrawArc,
    DrawPolygon,
    DrawText,
    SheetText,
    Measure,
    Pin,
    ReadyMade,
    Board3d,
    Help,
};

// 'icon' drawn in lines of 'color' on a square of TOOL_ICON_SIZE pixels,
// sharp on screens of twice the pixels too.
QIcon toolIcon(ToolIcon icon, const QColor &color);
// The layer button: two sheets, 'front' over 'back', framed in 'color'.
QIcon layerIcon(const QColor &front, const QColor &back, const QColor &color);
constexpr int TOOL_ICON_SIZE = 24;
// Stands the Save button 'button' on red while something is not saved.
void showNotSaved(QWidget *button, bool notSaved);
// Dresses 'bar' as a strip of tools over a canvas: pictures alone, of
// TOOL_ICON_SIZE, the buttons lit under the mouse and framed while pressed.
void styleToolBar(QToolBar *bar);
// The style sheet that gives the buttons inside widgets of the class
// 'scope' ("QDockWidget"), or all buttons when it is empty, the one grey
// blue of the panels, to stand out from the lists round them.
QString panelButtonStyle(const QString &scope);
// Those buttons as tool buttons over a picture, such as the board in three
// dimensions: one pressed is filled with 'highlight', its text bold in
// 'highlightedText'.
QString overlayButtonStyle(const QColor &highlight, const QColor &highlightedText);
// A bold question mark of 'color' for a question box, 'size' pixels high,
// sharp on a screen of 'ratio' pixels to one.
QPixmap questionPixmap(const QColor &color, int size, qreal ratio);

} // namespace ppcb
