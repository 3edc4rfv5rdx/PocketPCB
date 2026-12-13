#include "board3dview.h"

#include "canvasview.h"
#include "document.h"
#include "screensizedialog.h"
#include "sheettabs.h"
#include "toolicons.h"

#include <QGridLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QToolButton>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace ppcb {

namespace {

// The room round the buttons in the corner, in pixels.
const int BUTTONS_MARGIN = 6;
// How far it may be zoomed out and in from the board fitted.
const double MIN_ZOOM = 0.2;
const double MAX_ZOOM = 40;
// A quarter turn, and where the corner preset turns to from it.
const double QUARTER = 90;
const double CORNER_TURN = 45;
// How far a drag of a pixel turns it, in degrees.
const double DEGREES_PER_PIXEL = 0.25;
// How near a preset's height the viewer is for its button to be pressed.
const double TILT_MATCH = 0.01;
// Behind the board.
const QColor BACKGROUND(48, 48, 52);

} // namespace

Board3dView::Board3dView(Document *document, QWidget *parent)
    : QWidget(parent)
    , m_document(document)
{
    setObjectName(QStringLiteral("board3dView"));
    setFocusPolicy(Qt::StrongFocus);
    // All the room under the tabs, as the canvas it stands in for takes.
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    const auto button = [this](const QString &text, const QString &tip) {
        QToolButton *result = new QToolButton(this);
        result->setText(text);
        result->setToolTip(tip);
        return result;
    };
    QToolButton *left = button(QStringLiteral("↺"), tr("Turn left"));
    QToolButton *right = button(QStringLiteral("↻"), tr("Turn right"));
    // How high the viewer is, over or under the board, and which side he
    // is on: the buttons of where he is pressed.
    QToolButton *cornerButton =
        button(SheetTabs::board3dTitle(), tr("Shows the board from a corner"));
    QToolButton *topButton = button(tr("Top view"), tr("Shows the side chosen straight on"));
    QToolButton *sideButton =
        button(tr("Side view"), tr("Shows the board from the side, its edge to you"));
    m_topSideButton = button(tr("Top side"), tr("Turns the top side to you"));
    m_bottomButton = button(tr("Bottom side"), tr("Turns the bottom side to you"));
    // Each puts the viewer that high, turned to the nearest corner or edge.
    m_angleButtons = {AngleButton{cornerButton, ISOMETRIC_TILT, CORNER_TURN},
                      AngleButton{topButton, 90, 0}, AngleButton{sideButton, 0, 0}};
    for (const AngleButton &each : std::as_const(m_angleButtons)) {
        each.button->setCheckable(true);
        const double tilt = each.tilt;
        const double offset = each.turnOffset;
        connect(each.button, &QToolButton::clicked, this, [this, tilt, offset] {
            // On the side he is on.
            m_view.tilt = m_view.tilt < 0 ? -tilt : tilt;
            m_view.turn = offset + QUARTER * std::round((m_view.turn - offset) / QUARTER);
            m_pan = QPointF();
            viewChanged();
        });
    }
    for (QToolButton *each : {m_topSideButton, m_bottomButton}) {
        each->setCheckable(true);
        connect(each, &QToolButton::clicked, this,
                [this, each] { setBottom(each == m_bottomButton); });
    }
    QToolButton *fitButton = button(tr("Fit"), tr("Fits the board into the window"));
    QToolButton *actualButton =
        button(QStringLiteral("1:1"), tr("Shows the middle of the board at its real size"));
    // On the right, out of the board's way, a row for each: the ways it is
    // seen, the sides, the turns, the fits; as wide as each other.
    setStyleSheet(overlayButtonStyle(palette().color(QPalette::Highlight),
                                     palette().color(QPalette::HighlightedText)));
    QGridLayout *layout = new QGridLayout(this);
    layout->setContentsMargins(BUTTONS_MARGIN, BUTTONS_MARGIN, BUTTONS_MARGIN, BUTTONS_MARGIN);
    layout->setColumnStretch(0, 1);
    layout->setRowStretch(4, 1);
    for (QToolButton *each : {cornerButton, topButton, sideButton, m_topSideButton, m_bottomButton,
                              left, right, fitButton, actualButton})
        each->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    // Six columns: three buttons in a row take two each, two take three.
    layout->addWidget(cornerButton, 0, 1, 1, 2);
    layout->addWidget(topButton, 0, 3, 1, 2);
    layout->addWidget(sideButton, 0, 5, 1, 2);
    layout->addWidget(m_topSideButton, 1, 1, 1, 3);
    layout->addWidget(m_bottomButton, 1, 4, 1, 3);
    layout->addWidget(left, 2, 1, 1, 3);
    layout->addWidget(right, 2, 4, 1, 3);
    layout->addWidget(fitButton, 3, 1, 1, 3);
    layout->addWidget(actualButton, 3, 4, 1, 3);
    connect(left, &QToolButton::clicked, this, [this] { turn(-1); });
    connect(right, &QToolButton::clicked, this, [this] { turn(1); });
    connect(fitButton, &QToolButton::clicked, this, &Board3dView::fit);
    connect(actualButton, &QToolButton::clicked, this, &Board3dView::showActualSize);
    connect(m_document, &Document::designChanged, this, qOverload<>(&QWidget::update));
    viewChanged();
}

void Board3dView::turn(int step)
{
    m_view.turn = std::fmod(m_view.turn + step * QUARTER, 360.0);
    m_pan = QPointF();
    viewChanged();
}

void Board3dView::viewChanged()
{
    const double height = std::abs(m_view.tilt);
    for (const AngleButton &each : std::as_const(m_angleButtons))
        each.button->setChecked(std::abs(height - each.tilt) < TILT_MATCH);
    // At its side he is on neither.
    m_topSideButton->setChecked(m_view.tilt >= TILT_MATCH);
    m_bottomButton->setChecked(m_view.tilt <= -TILT_MATCH);
    update();
}

void Board3dView::setBottom(bool bottom)
{
    // As high on the other side; from the side, as high as from a corner.
    const double height = std::abs(m_view.tilt) < TILT_MATCH ? ISOMETRIC_TILT
                                                              : std::abs(m_view.tilt);
    m_view.tilt = bottom ? -height : height;
    m_pan = QPointF();
    viewChanged();
}

void Board3dView::fit()
{
    m_zoom = 1;
    m_pan = QPointF();
    update();
}

void Board3dView::showActualSize()
{
    if (screen() == nullptr)
        return;
    m_zoom = board3dActualZoom(m_document->design(), m_view, QRectF(rect()),
                               screenPixelsPerMm(screen()));
    m_pan = QPointF();
    update();
}

void Board3dView::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.fillRect(rect(), BACKGROUND);
    paintBoard3d(painter, m_document->design(), m_document->zoneFills(), m_view, QRectF(rect()),
                 m_zoom, m_pan);
}

void Board3dView::wheelEvent(QWheelEvent *event)
{
    event->accept();
    const int delta = event->angleDelta().y();
    if (delta == 0)
        return;
    zoomAbout(double(delta) / QWheelEvent::DefaultDeltasPerStep, event->position());
}

void Board3dView::zoomBy(double steps)
{
    zoomAbout(steps, QRectF(rect()).center());
}

void Board3dView::zoomAbout(double steps, const QPointF &about)
{
    // Within the limits, or those widened by the real size.
    const double zoom = std::clamp(m_zoom * std::pow(CanvasView::ZOOM_STEP, steps),
                                   std::min(MIN_ZOOM, m_zoom), std::max(MAX_ZOOM, m_zoom));
    // The point 'about' stays there: it is drawn this far from the middle
    // moved by the pan, a distance that grows with the zoom.
    const QPointF away = about - QRectF(rect()).center();
    m_pan = away - (away - m_pan) * (zoom / m_zoom);
    m_zoom = zoom;
    update();
}

void Board3dView::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton || event->button() == Qt::MiddleButton
        || event->button() == Qt::RightButton) {
        m_dragFrom = event->position();
        m_turning = event->button() == Qt::LeftButton;
        setCursor(m_turning ? Qt::SizeAllCursor : Qt::ClosedHandCursor);
    }
}

void Board3dView::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_dragFrom)
        return;
    const QPointF moved = event->position() - *m_dragFrom;
    m_dragFrom = event->position();
    if (!m_turning) {
        m_pan += moved;
        update();
        return;
    }
    // Across turns it round, down raises the viewer, up lowers him, under
    // the board at last.
    m_view.turn = std::fmod(m_view.turn - moved.x() * DEGREES_PER_PIXEL, 360.0);
    m_view.tilt = std::clamp(m_view.tilt + moved.y() * DEGREES_PER_PIXEL, -90.0, 90.0);
    viewChanged();
}

void Board3dView::mouseReleaseEvent(QMouseEvent *)
{
    m_dragFrom.reset();
    unsetCursor();
}

void Board3dView::mouseDoubleClickEvent(QMouseEvent *)
{
    fit();
}

} // namespace ppcb
