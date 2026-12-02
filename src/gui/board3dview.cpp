#include "board3dview.h"

#include "canvasview.h"
#include "document.h"
#include "screensizedialog.h"
#include "sheettabs.h"
#include "toolicons.h"

#include <QButtonGroup>
#include <QGridLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QToolButton>
#include <QWheelEvent>

#include <algorithm>
#include <utility>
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
    // How it is seen, one of three pressed, and which side is turned to the
    // viewer, one of two.
    QToolButton *cornerButton =
        button(SheetTabs::board3dTitle(), tr("Shows the board from a corner"));
    QToolButton *topButton = button(tr("Top view"), tr("Shows the side chosen straight on"));
    QToolButton *sideButton =
        button(tr("Side view"), tr("Shows the board from the side, its edge to you"));
    QToolButton *topSideButton = button(tr("Top side"), tr("Turns the top side to you"));
    m_bottomButton = button(tr("Bottom side"), tr("Turns the bottom side to you"));
    QButtonGroup *angles = new QButtonGroup(this);
    for (const auto &[each, angle] : {std::pair{cornerButton, BoardAngle::Corner},
                                      std::pair{topButton, BoardAngle::Top},
                                      std::pair{sideButton, BoardAngle::Side}}) {
        each->setCheckable(true);
        angles->addButton(each, int(angle));
    }
    cornerButton->setChecked(true);
    connect(angles, &QButtonGroup::idClicked, this, [this](int angle) {
        m_view.angle = BoardAngle(angle);
        m_pan = QPointF();
        update();
    });
    QButtonGroup *sides = new QButtonGroup(this);
    for (QToolButton *each : {topSideButton, m_bottomButton}) {
        each->setCheckable(true);
        sides->addButton(each);
    }
    topSideButton->setChecked(true);
    connect(m_bottomButton, &QToolButton::toggled, this, &Board3dView::setBottom);
    QToolButton *fitButton = button(tr("Fit"), tr("Fits the board into the window"));
    QToolButton *actualButton =
        button(QStringLiteral("1:1"), tr("Shows the middle of the board at its real size"));
    // On the right, out of the board's way, a row for each: the ways it is
    // seen, the sides, the turns, the fits; as wide as each other.
    setStyleSheet(overlayButtonStyle(palette().color(QPalette::Highlight)));
    QGridLayout *layout = new QGridLayout(this);
    layout->setContentsMargins(BUTTONS_MARGIN, BUTTONS_MARGIN, BUTTONS_MARGIN, BUTTONS_MARGIN);
    layout->setColumnStretch(0, 1);
    layout->setRowStretch(4, 1);
    for (QToolButton *each : {cornerButton, topButton, sideButton, topSideButton, m_bottomButton,
                              left, right, fitButton, actualButton})
        each->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    // Six columns: three buttons in a row take two each, two take three.
    layout->addWidget(cornerButton, 0, 1, 1, 2);
    layout->addWidget(topButton, 0, 3, 1, 2);
    layout->addWidget(sideButton, 0, 5, 1, 2);
    layout->addWidget(topSideButton, 1, 1, 1, 3);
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
    paintBoard3d(painter, m_document->design(), m_view, QRectF(rect()), m_zoom, m_pan);
}

void Board3dView::wheelEvent(QWheelEvent *event)
{
    event->accept();
    const int delta = event->angleDelta().y();
    if (delta == 0)
        return;
    // Within the limits, or those widened by the real size.
    const double zoom =
        std::clamp(m_zoom * std::pow(CanvasView::ZOOM_STEP,
                                     double(delta) / QWheelEvent::DefaultDeltasPerStep),
                   std::min(MIN_ZOOM, m_zoom), std::max(MAX_ZOOM, m_zoom));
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
