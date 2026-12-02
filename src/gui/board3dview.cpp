#include "board3dview.h"

#include "canvasview.h"
#include "document.h"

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
    m_bottomButton = button(tr("Bottom side"), tr("Shows the board from below"));
    m_bottomButton->setCheckable(true);
    QToolButton *planButton =
        button(tr("Top view"), tr("Shows the board straight from above, not from a corner"));
    planButton->setCheckable(true);
    QToolButton *fitButton = button(tr("Fit"), tr("Fits the board into the window"));
    // A column on the right, out of the board's way: the sides, the turns
    // side by side, the fit; as wide as each other.
    QGridLayout *layout = new QGridLayout(this);
    layout->setContentsMargins(BUTTONS_MARGIN, BUTTONS_MARGIN, BUTTONS_MARGIN, BUTTONS_MARGIN);
    layout->setColumnStretch(0, 1);
    layout->setRowStretch(4, 1);
    for (QToolButton *each : {planButton, m_bottomButton, left, right, fitButton})
        each->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    layout->addWidget(planButton, 0, 1, 1, 2);
    layout->addWidget(m_bottomButton, 1, 1, 1, 2);
    layout->addWidget(left, 2, 1);
    layout->addWidget(right, 2, 2);
    layout->addWidget(fitButton, 3, 1, 1, 2);
    connect(left, &QToolButton::clicked, this, [this] { turn(-1); });
    connect(right, &QToolButton::clicked, this, [this] { turn(1); });
    connect(m_bottomButton, &QToolButton::toggled, this, &Board3dView::setBottom);
    connect(planButton, &QToolButton::toggled, this, [this](bool plan) {
        m_view.plan = plan;
        m_pan = QPointF();
        update();
    });
    connect(fitButton, &QToolButton::clicked, this, &Board3dView::fit);
    connect(m_document, &Document::designChanged, this, qOverload<>(&QWidget::update));
}

void Board3dView::turn(int step)
{
    m_view.corner = ((m_view.corner + step) % 4 + 4) % 4;
    m_pan = QPointF();
    update();
}

void Board3dView::setBottom(bool bottom)
{
    if (m_view.bottom == bottom)
        return;
    m_view.bottom = bottom;
    m_pan = QPointF();
    m_bottomButton->setChecked(bottom);
    update();
}

void Board3dView::fit()
{
    m_zoom = 1;
    m_pan = QPointF();
    update();
}

void Board3dView::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.fillRect(rect(), BACKGROUND);
    paintBoard3d(painter, m_document->design(), m_view, QRectF(rect()), m_zoom, m_pan);
}

void Board3dView::wheelEvent(QWheelEvent *event)
{
    event->accept();
    const int delta = event->angleDelta().y();
    if (delta == 0)
        return;
    const double zoom =
        std::clamp(m_zoom * std::pow(CanvasView::ZOOM_STEP,
                                     double(delta) / QWheelEvent::DefaultDeltasPerStep),
                   MIN_ZOOM, MAX_ZOOM);
    // The point under the cursor stays there: it is drawn this far from
    // the middle moved by the pan, a distance that grows with the zoom.
    const QPointF away = event->position() - QRectF(rect()).center();
    m_pan = away - (away - m_pan) * (zoom / m_zoom);
    m_zoom = zoom;
    update();
}

void Board3dView::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton || event->button() == Qt::MiddleButton
        || event->button() == Qt::RightButton) {
        m_dragFrom = event->position();
        setCursor(Qt::ClosedHandCursor);
    }
}

void Board3dView::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_dragFrom)
        return;
    m_pan += event->position() - *m_dragFrom;
    m_dragFrom = event->position();
    update();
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
