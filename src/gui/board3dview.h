#pragma once

#include "isometric.h"

#include <QList>
#include <QPointF>
#include <QTimer>
#include <QWidget>

#include <optional>

class QToolButton;

namespace ppcb {

class BandsTip;
class Document;

// The board of the project in three dimensions (paintBoard3d()), on a tab
// of its own beside the board's. A drag with the left button turns it round
// and raises or lowers the viewer, from straight over it down past its edge
// to straight under it; one with the right or the middle button moves it;
// the wheel zooms about the cursor. A resistor's body with colour bands
// (resistorColourBands()) under the resting cursor shows a tip of its bands
// drawn large, its designator, value, tolerance and the colours by name. Rows of buttons on the right put the
// viewer at a corner, straight over it or at its side, over or under it
// (those of where he is pressed), turn it a quarter, fit it (as a double
// click does), show it at its real size and hide its parts.
// What it shows follows every change of the project; how it is seen is not
// kept anywhere.
class Board3dView : public QWidget
{
    Q_OBJECT

public:
    explicit Board3dView(Document *document, QWidget *parent = nullptr);

    const BoardView &view() const { return m_view; }
    // How much nearer than fitted it is seen.
    double zoom() const { return m_zoom; }
    // Turns the board a quarter: to the left with 'step' -1, to the right
    // with 1.
    void turn(int step);
    // Puts the viewer as high on the side 'bottom' says.
    void setBottom(bool bottom);
    // Fits the board, as it is seen now, into the widget, in its middle.
    void fit();
    // Shows the middle of the board at its real size, in the middle.
    void showActualSize();
    // Zooms by 'steps' steps of the canvas (CanvasView::ZOOM_STEP), in when
    // more than 0, about the middle of the widget.
    void zoomBy(double steps);

protected:
    void paintEvent(QPaintEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    // The cursor entering a button hides the tip of the bands.
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    // A button that puts the viewer 'tilt' degrees over the board, turned
    // to the nearest of the turns 'turnOffset' and quarters on from it.
    struct AngleButton
    {
        QToolButton *button = nullptr;
        double tilt = 0;
        double turnOffset = 0;
    };
    // Shows the tip of the bands of the resistor under 'point', at
    // 'global'; hides it without one.
    void showBandsTip(const QPointF &point, const QPoint &global);
    // Hides it, and it does not come until the cursor rests again.
    void hideBandsTip();
    // The tip of the bands, while shown, told again after the view or the
    // project changed under the cursor and was painted.
    void updateBandsTip();
    // Shows it for where the cursor is now: hidden while that is off the
    // view, over one of its buttons, or dragging.
    void showBandsTipAtCursor();
    // Shows the view anew, the button of its height pressed.
    void viewChanged();
    // Zooms by 'steps' steps, the point 'about' of the widget staying where
    // it is.
    void zoomAbout(double steps, const QPointF &about);

    Document *m_document;
    BoardView m_view;
    double m_zoom = 1;
    QPointF m_pan;
    // Where the drag was last; null while none goes on.
    std::optional<QPointF> m_dragFrom;
    // The drag turns it rather than moves it.
    bool m_turning = false;
    QList<AngleButton> m_angleButtons;
    QToolButton *m_topSideButton = nullptr;
    QToolButton *m_bottomButton = nullptr;
    // What the last paint drew, to tell what is under the cursor.
    Board3dHits m_hits;
    // The view or the project changed since the tip was told: the next
    // paint tells it again (updateBandsTip()).
    bool m_bandsTipStale = false;
    // The tip of the bands; created when first shown.
    BandsTip *m_bandsTip = nullptr;
    // The resistor it was last shown for.
    ObjectId m_tipPlacement;
    // Runs while the cursor rests, before the tip comes.
    QTimer m_tipTimer;
};

} // namespace ppcb
