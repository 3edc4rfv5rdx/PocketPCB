#pragma once

#include "isometric.h"

#include <QPointF>
#include <QWidget>

#include <optional>

class QToolButton;

namespace ppcb {

class Document;

// The board of the project in three dimensions (paintBoard3d()), on a tab
// of its own beside the board's. Rows of buttons on the right choose how it
// is seen (from a corner, straight on, from the side) and which side is
// turned to the viewer, turn it a quarter, fit it and show it at its real
// size; the wheel zooms about the
// cursor, a drag with any button moves it, a double click fits it again. What it shows follows every change of the project;
// how it is seen is not kept anywhere.
class Board3dView : public QWidget
{
    Q_OBJECT

public:
    explicit Board3dView(Document *document, QWidget *parent = nullptr);

    const BoardView &view() const { return m_view; }
    // Turns the board a quarter: to the left with 'step' -1, to the right
    // with 1.
    void turn(int step);
    // Shows the side 'bottom' says.
    void setBottom(bool bottom);
    // Fits the board into the widget again.
    void fit();
    // Shows the middle of the board at its real size, in the middle.
    void showActualSize();

protected:
    void paintEvent(QPaintEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;

private:
    Document *m_document;
    BoardView m_view;
    double m_zoom = 1;
    QPointF m_pan;
    // Where the drag was last; null while none goes on.
    std::optional<QPointF> m_dragFrom;
    QToolButton *m_bottomButton = nullptr;
};

} // namespace ppcb
