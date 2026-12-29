#include "footprinteditor.h"

#include "board3dview.h"
#include "document.h"

#include "itempanels.h"

#include "format.h"
#include "isometric.h"
#include "paint.h"
#include "propertiespanel.h"
#include "swatches.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <climits>

namespace ppcb {

namespace {

// The body a new one starts as: 3 mm high, black.
const Coord NEW_BODY_HEIGHT = 3000000;
// The colour button's swatch, and those of its table, in pixels.
const QSize BODY_SWATCH(14, 14);
const QSize BODY_BUTTON_SWATCH(48, 16);
// 16 columns of 10 rows: 160 colours.
const int BODY_COLOR_COLUMNS = 16;
// The first of the greys: a black plastic, not quite black.
const int BODY_DARKEST_GREY = 24;

// The colour of the table of bodies nearest to 'code', so that a
// ready-made body's colour is found in it.
QString nearestBodyColor(const QString &code)
{
    const QColor wanted(code);
    QColor best = wanted;
    int bestDistance = INT_MAX;
    for (const QColor &color : BodyPanel::bodyColors()) {
        const int r = color.red() - wanted.red();
        const int g = color.green() - wanted.green();
        const int b = color.blue() - wanted.blue();
        const int distance = r * r + g * g + b * b;
        if (distance < bestDistance) {
            bestDistance = distance;
            best = color;
        }
    }
    return best.name();
}

// The footprint as it would stand on a board, drawn in three dimensions.
class BodyPreview : public QWidget
{
public:
    BodyPreview(const FootprintEditor *editor, QWidget *parent)
        : QWidget(parent)
        , m_editor(editor)
    {
        setMinimumHeight(PREVIEW_HEIGHT);
    }

    // A click opens the part in a window of its own, titled 'title', to be
    // turned and zoomed as the board is in its 3D view.
    void setEnlargeable(const QString &title)
    {
        m_title = title;
        setCursor(Qt::PointingHandCursor);
    }

    // Draws the picture anew, here and in the window.
    void redraw()
    {
        update();
        if (m_large != nullptr)
            showInWindow();
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        Q_UNUSED(event);
        QPainter painter(this);
        painter.fillRect(rect(), paintcolor::background());
        paintIsometric(painter, footprintFaces(m_editor->footprint()), QRectF(rect()));
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (m_title.isEmpty() || event->button() != Qt::LeftButton
            || !rect().contains(event->position().toPoint()))
            return;
        if (m_large == nullptr) {
            // Not modal: the fields stay at hand, the picture following them.
            m_large = new QDialog(this);
            m_large->setObjectName(QStringLiteral("bodyPreviewWindow"));
            m_large->setAttribute(Qt::WA_DeleteOnClose);
            m_large->setWindowTitle(m_title);
            QVBoxLayout *layout = new QVBoxLayout(m_large);
            layout->setContentsMargins(0, 0, 0, 0);
            // The view takes a project: one made of this footprint alone,
            // gone with the view.
            Document *document = new Document;
            Board3dView *view = new Board3dView(document, m_large);
            document->setParent(view);
            layout->addWidget(view);
            m_large->resize(LARGE_WIDTH, LARGE_HEIGHT);
            showInWindow();
        }
        m_large->show();
        m_large->raise();
        m_large->activateWindow();
    }

    // The window goes with the panel: it would show a footprint not in sight.
    void hideEvent(QHideEvent *event) override
    {
        QWidget::hideEvent(event);
        if (m_large != nullptr && !event->spontaneous())
            m_large->close();
    }

private:
    void showInWindow()
    {
        m_large->findChild<Document *>()->change(QString(),
                                                 footprintDesign(m_editor->footprint()));
    }

    static constexpr int PREVIEW_HEIGHT = 160;
    static constexpr int LARGE_WIDTH = 900;
    static constexpr int LARGE_HEIGHT = 650;
    const FootprintEditor *m_editor;
    QString m_title;
    QPointer<QDialog> m_large;
};

// A piece of a ready-made body, its sizes in millimetres; 'color' taken
// from the table of bodies.
Body bodyOf(BodyShape shape, double sizeX, double sizeY, double height, double raised,
            const char *color, double offsetX = 0, double offsetY = 0)
{
    Body body;
    body.shape = shape;
    body.sizeX = mmToNm(sizeX);
    body.sizeY = mmToNm(sizeY);
    body.height = mmToNm(height);
    body.raised = mmToNm(raised);
    body.color = nearestBodyColor(QLatin1String(color));
    body.offset = Point{mmToNm(offsetX), mmToNm(offsetY)};
    return body;
}

// The end of a resistor: a disc on its edge 'length' long and 'thickness'
// across, its middle 'x' along.
Body resistorEnd(double length, double thickness, double raised, double x, const char *color)
{
    Body end = bodyOf(BodyShape::Lying, length, thickness, thickness, raised, color, x);
    end.across = true;
    return end;
}

// The screw hole of a standing metal tab, drawn as a dark film on one of
// its faces, 'y' across.
Body tabHole(double y, const char *color)
{
    Body hole = bodyOf(BodyShape::Lying, 3.3, 0.05, 3.3, 11.15, color, 0, y);
    hole.across = true;
    return hole;
}

} // namespace

// PadPanel

PadPanel::PadPanel(FootprintEditor *editor, QWidget *parent)
    : ItemPanel(parent)
    , m_editor(editor)
{
    m_heading = panelHeading(this);
    m_number = panelNumberEdit(this, "padNumber");
    m_shape = new QComboBox(this);
    m_shape->setObjectName(QStringLiteral("padShape"));
    // In the order of PadShape.
    m_shape->addItems({tr("Round"), tr("Rectangle"), tr("Oval")});
    m_width = panelNumberEdit(this, "padWidth");
    m_height = panelNumberEdit(this, "padHeight");
    m_hole = panelNumberEdit(this, "padHole");
    m_holeLength = panelNumberEdit(this, "padHoleLength");
    m_holeLength->setToolTip(tr("The length of an oval hole, 0 for a round one"));
    m_layers = new QComboBox(this);
    m_layers->setObjectName(QStringLiteral("padLayers"));
    // In the order of PadLayers.
    m_layers->addItems({tr("Both sides"), tr("Side of the part"), tr("Other side")});
    m_x = panelNumberEdit(this, "padX");
    m_y = panelNumberEdit(this, "padY");

    QFormLayout *form = new QFormLayout;
    const QString unit = QStringLiteral(", ") + mmUnit() + QLatin1Char(':');
    form->addRow(tr("Number") + QLatin1Char(':'), m_number);
    form->addRow(tr("Shape") + QLatin1Char(':'), m_shape);
    form->addRow(tr("Width") + unit, m_width);
    form->addRow(tr("Height") + unit, m_height);
    form->addRow(holeTitle() + unit, m_hole);
    form->addRow(tr("Hole length") + unit, m_holeLength);
    form->addRow(tr("Copper") + QLatin1Char(':'), m_layers);
    form->addRow(QStringLiteral("X") + unit, m_x);
    form->addRow(QStringLiteral("Y") + unit, m_y);
    wrapFormLabels(form);
    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addWidget(m_heading);
    layout->addLayout(form);
    layout->addStretch();

    connect(m_number, &QLineEdit::editingFinished, this, &PadPanel::commitNumber);
    for (QLineEdit *edit : {m_width, m_height, m_hole, m_holeLength, m_x, m_y})
        connect(edit, &QLineEdit::editingFinished, this, [this, edit] { commitMm(edit); });
    connect(m_shape, &QComboBox::activated, this, &PadPanel::commitShape);
    connect(m_layers, &QComboBox::activated, this, &PadPanel::commitLayers);
    refresh(true);
}

QString PadPanel::padTitle()
{
    return tr("Pad");
}

QString PadPanel::holeTitle()
{
    return tr("Hole");
}

bool PadPanel::eventFilter(QObject *watched, QEvent *event)
{
    return panelFieldEscape(watched, event, [this] { refresh(true); })
           || QWidget::eventFilter(watched, event);
}

void PadPanel::refresh(bool force)
{
    const QSet<int> &chosen = m_editor->chosen().terminals;
    if (chosen != m_shown)
        force = true;
    m_shown = chosen;
    QList<Pad> pads;
    for (const int i : inOrder(chosen))
        pads.append(m_editor->footprint().pads.at(i));
    const bool none = pads.isEmpty();
    if (none)
        pads.append(m_editor->nextPad());

    if (none)
        m_heading->setText(tr("New pads"));
    else if (pads.size() == 1)
        m_heading->setText(padTitle() + QLatin1Char(' ') + pads.first().number);
    else
        m_heading->setText(tr("Pads chosen") + QStringLiteral(": ") + QString::number(pads.size()));

    m_number->setEnabled(pads.size() == 1 && !none);
    showSame(m_number, pads, [](const Pad &pad) { return pad.number; },
             [](const QString &number) { return number; }, force);
    if (none && !isTyping(m_number, force))
        m_number->clear();
    showSameChoice(m_shape, pads, [](const Pad &pad) { return pad.shape; });
    showSame(m_width, pads, [](const Pad &pad) { return pad.sizeX; }, mmText, force);
    showSame(m_height, pads, [](const Pad &pad) { return pad.sizeY; }, mmText, force);
    // A round pad has one size.
    m_height->setEnabled(std::none_of(pads.cbegin(), pads.cend(), [](const Pad &pad) {
        return pad.shape == PadShape::Circle;
    }));
    showSame(m_hole, pads, [](const Pad &pad) { return pad.hole; }, mmText, force);
    showSame(m_holeLength, pads, [](const Pad &pad) { return pad.holeLength; }, mmText, force);
    m_holeLength->setEnabled(std::all_of(pads.cbegin(), pads.cend(),
                                         [](const Pad &pad) { return pad.hole > 0; }));
    showSameChoice(m_layers, pads, [](const Pad &pad) { return pad.layers; });
    m_x->setEnabled(!none);
    m_y->setEnabled(!none);
    showSame(m_x, pads, [](const Pad &pad) { return pad.at.x; }, mmText, force);
    showSame(m_y, pads, [](const Pad &pad) { return pad.at.y; }, mmText, force);
    if (none && !isTyping(m_x, force))
        m_x->clear();
    if (none && !isTyping(m_y, force))
        m_y->clear();
}

template <typename Apply>
void PadPanel::commit(Apply apply)
{
    const QList<int> indices = inOrder(m_shown);
    const Footprint &footprint = m_editor->footprint();
    QList<Pad> changed;
    if (indices.isEmpty())
        changed.append(m_editor->nextPad());
    for (const int i : indices)
        changed.append(footprint.pads.at(i));
    for (Pad &pad : changed) {
        if (!apply(pad)) {
            refresh(true);
            return;
        }
        // A round pad has one size and a round hole, and one with no hole
        // sits on one side.
        if (pad.shape == PadShape::Circle)
            pad.sizeY = pad.sizeX;
        if (pad.shape == PadShape::Circle || pad.hole == 0)
            pad.holeLength = 0;
        if (pad.hole == 0 && pad.layers == PadLayers::Both)
            pad.layers = PadLayers::Front;
        const QString problem = padProblem(pad);
        if (!problem.isEmpty()) {
            m_editor->showStatus(capitalized(problem));
            refresh(true);
            return;
        }
    }
    // The next pads placed are like those set.
    m_editor->setNextPad(changed.first());
    if (!indices.isEmpty()) {
        const ItemChoice chosen = m_editor->chosen();
        m_editor->change(FootprintEditor::padPropertiesStep(),
                         withPadsReplaced(footprint, indices, changed), chosen);
    }
    refresh(true);
}

void PadPanel::commitNumber()
{
    if (m_shown.size() != 1)
        return;
    const QString number = m_number->text().trimmed();
    commit([&number](Pad &pad) {
        pad.number = number;
        return true;
    });
}

void PadPanel::commitShape(int index)
{
    if (index < 0)
        return;
    commit([index](Pad &pad) {
        pad.shape = PadShape(index);
        return true;
    });
}

void PadPanel::commitLayers(int index)
{
    if (index < 0)
        return;
    commit([index](Pad &pad) {
        pad.layers = PadLayers(index);
        return true;
    });
}

void PadPanel::commitMm(QLineEdit *edit)
{
    // An empty field of pads that differ sets nothing.
    Coord nm = 0;
    if (edit->text().trimmed().isEmpty() || !parseMm(edit->text(), nm)) {
        refresh(true);
        return;
    }
    commit([this, edit, nm](Pad &pad) {
        if (edit == m_width)
            pad.sizeX = nm;
        else if (edit == m_height)
            pad.sizeY = nm;
        else if (edit == m_hole)
            pad.hole = nm;
        else if (edit == m_holeLength)
            pad = withHoleLength(pad, nm);
        else if (edit == m_x)
            pad.at.x = nm;
        else if (edit == m_y)
            pad.at.y = nm;
        return true;
    });
}

// BodyPanel

BodyPanel::BodyPanel(FootprintEditor *editor, QWidget *parent)
    : ItemPanel(parent)
    , m_editor(editor)
{
    QLabel *heading = panelHeading(this);
    heading->setText(bodyTitle());
    m_piece = new QComboBox(this);
    m_piece->setObjectName(QStringLiteral("bodyPiece"));
    m_addPiece = new QToolButton(this);
    m_addPiece->setObjectName(QStringLiteral("bodyAddPiece"));
    m_addPiece->setText(QStringLiteral("+"));
    m_addPiece->setToolTip(tr("Add a piece on top of this one"));
    m_removePiece = new QToolButton(this);
    m_removePiece->setObjectName(QStringLiteral("bodyRemovePiece"));
    m_removePiece->setText(QStringLiteral("\u2212"));
    m_removePiece->setToolTip(tr("Remove this piece"));
    m_shape = new QComboBox(this);
    m_shape->setObjectName(QStringLiteral("bodyShape"));
    // None, then in the order of BodyShape.
    m_shape->addItems({tr("None"), tr("Box"), tr("Upright cylinder"), tr("Lying cylinder"),
                       tr("Cone"), tr("Dome")});
    m_presets = new QToolButton(this);
    m_presets->setObjectName(QStringLiteral("bodyPresets"));
    m_presets->setText(tr("Ready-made"));
    m_presets->setPopupMode(QToolButton::InstantPopup);
    QMenu *presets = new QMenu(m_presets);
    struct Preset
    {
        QString name;
        QList<Body> bodies;
    };
    const char black[] = "#202020";
    const char metal[] = "#b4b4b4";
    const char beige[] = "#d9c3a0";
    const char red[] = "#c03030";
    const QList<Preset> ready = {
        {QStringLiteral("TO-92"), {bodyOf(BodyShape::Upright, 4.8, 4.8, 4.8, 2.5, black)}},
        // The plastic in front, the metal tab behind it, higher.
        {QStringLiteral("TO-220"),
         {bodyOf(BodyShape::Box, 10.2, 3.3, 9.2, 0, black, 0, 0.65),
          bodyOf(BodyShape::Box, 10.2, 1.3, 15.6, 0, metal, 0, -1.65),
          tabHole(-2.325, black), tabHole(-0.975, black)}},
        {QStringLiteral("DIP"), {bodyOf(BodyShape::Box, 0, 0, 3.5, 0.5, black)}},
        // Thick ends, a thinner middle on the same axis.
        {tr("Resistor 0.25 W"),
         {resistorEnd(1.5, 2.5, 0.5, -2.5, beige),
          bodyOf(BodyShape::Lying, 3.5, 2.1, 2.1, 0.7, beige),
          resistorEnd(1.5, 2.5, 0.5, 2.5, beige)}},
        {tr("Electrolytic 5 × 11"),
         {bodyOf(BodyShape::Upright, 5, 5, 10.6, 0, "#1f4fa0"),
          bodyOf(BodyShape::Upright, 4.4, 4.4, 0.4, 10.6, metal)}},
        // A rim, the cylinder and its round top.
        {tr("LED 5 mm"),
         {bodyOf(BodyShape::Upright, 5.8, 5.8, 1, 1, red),
          bodyOf(BodyShape::Upright, 5, 5, 5.1, 2, red),
          bodyOf(BodyShape::Dome, 5, 5, 2.5, 7.1, red)}},
    };
    for (const Preset &preset : ready) {
        connect(presets->addAction(preset.name), &QAction::triggered, this,
                [this, bodies = preset.bodies] {
                    // Made about the middle of a part: put over this one's.
                    const Point middle = footprintMiddle(m_editor->footprint());
                    QList<Body> placed = bodies;
                    for (Body &body : placed) {
                        if (hasOwnSize(body))
                            body.offset = body.offset + middle;
                    }
                    commit(placed, 0);
                });
    }
    m_presets->setMenu(presets);
    m_sizeX = panelNumberEdit(this, "bodySizeX");
    m_sizeY = panelNumberEdit(this, "bodySizeY");
    // Too long for a field of a number: told when the mouse is over it.
    m_sizeX->setToolTip(tr("by the silkscreen"));
    m_sizeY->setToolTip(tr("by the silkscreen"));
    m_height = panelNumberEdit(this, "bodyHeight");
    m_raised = panelNumberEdit(this, "bodyRaised");
    m_lift = panelNumberEdit(this, "bodyLift");
    m_offsetX = panelNumberEdit(this, "bodyOffsetX");
    m_offsetY = panelNumberEdit(this, "bodyOffsetY");
    m_topSize = panelNumberEdit(this, "bodyTopSize");
    m_across = new QCheckBox(tr("Along the shorter side"), this);
    m_across->setObjectName(QStringLiteral("bodyAcross"));
    m_across->setToolTip(tr("A disc on its edge, as the thick end of a resistor"));
    m_color = new QToolButton(this);
    m_color->setObjectName(QStringLiteral("bodyColor"));
    m_color->setIconSize(BODY_BUTTON_SWATCH);
    QMenu *colors = new QMenu(m_color);
    // Filled before it opens, so that it is placed knowing its size: under
    // the button, its right edge at the button's, over the window.
    connect(m_color, &QToolButton::clicked, this, [this, colors] {
        colors->clear();
        const Body *body = shownBody();
        addBodyColorTable(colors, body != nullptr ? QColor(body->color) : QColor(),
                          [this](const QColor &color) {
                              commitPiece([&color](Body &body) { body.color = color.name(); });
                          });
        const QSize size = colors->sizeHint();
        colors->popup(m_color->mapToGlobal(QPoint(m_color->width() - size.width(),
                                                   m_color->height())));
    });

    QHBoxLayout *pieceRow = new QHBoxLayout;
    pieceRow->addWidget(m_piece, 1);
    pieceRow->addWidget(m_addPiece);
    pieceRow->addWidget(m_removePiece);
    QHBoxLayout *shapeRow = new QHBoxLayout;
    shapeRow->addWidget(m_shape, 1);
    shapeRow->addWidget(m_presets);
    QHBoxLayout *sizeRow = new QHBoxLayout;
    sizeRow->addWidget(m_sizeX);
    sizeRow->addWidget(new QLabel(QStringLiteral("×"), this));
    sizeRow->addWidget(m_sizeY);
    sizeRow->addStretch();
    QHBoxLayout *offsetRow = new QHBoxLayout;
    offsetRow->addWidget(m_offsetX);
    offsetRow->addWidget(new QLabel(QStringLiteral(","), this));
    offsetRow->addWidget(m_offsetY);
    offsetRow->addStretch();
    QFormLayout *form = new QFormLayout;
    const QString unit = QStringLiteral(", ") + mmUnit() + QLatin1Char(':');
    form->addRow(tr("Whole body above the board") + unit, m_lift);
    form->addRow(tr("Piece") + QLatin1Char(':'), pieceRow);
    form->addRow(tr("Shape") + QLatin1Char(':'), shapeRow);
    form->addRow(tr("Size") + unit, sizeRow);
    form->addRow(tr("Height") + unit, m_height);
    form->addRow(tr("Above the board") + unit, m_raised);
    form->addRow(tr("Offset") + unit, offsetRow);
    form->addRow(tr("Top width") + unit, m_topSize);
    form->addRow(QString(), m_across);
    form->addRow(tr("Colour") + QLatin1Char(':'), m_color);
    wrapFormLabels(form);
    m_preview = new BodyPreview(editor, this);
    m_preview->setObjectName(QStringLiteral("bodyPreview"));
    static_cast<BodyPreview *>(m_preview)->setEnlargeable(tr("3D view"));
    m_preview->setToolTip(tr("Click to enlarge"));
    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addWidget(heading);
    layout->addLayout(form);
    layout->addWidget(m_preview);

    connect(m_piece, &QComboBox::activated, this, [this](int index) {
        if (index >= 0)
            m_editor->setBodyPiece(index);
    });
    connect(m_addPiece, &QToolButton::clicked, this, [this] {
        QList<Body> bodies = m_editor->footprint().bodies;
        // A copy of the piece shown standing on it, or a new box.
        Body added = newBody();
        if (const Body *body = shownBody()) {
            added = *body;
            added.raised = body->raised + mmToNm(bodyThickness(m_editor->footprint(), *body));
        }
        bodies.append(added);
        commit(bodies, int(bodies.size()) - 1);
    });
    connect(m_removePiece, &QToolButton::clicked, this, [this] { removeShown(); });
    connect(m_shape, &QComboBox::activated, this, [this](int index) {
        if (index <= 0) {
            removeShown();
            return;
        }
        if (shownBody() == nullptr) {
            Body body = newBody();
            body.shape = BodyShape(index - 1);
            commit({body}, 0);
            return;
        }
        commitPiece([index](Body &body) { body.shape = BodyShape(index - 1); });
    });
    for (QLineEdit *edit : {m_sizeX, m_sizeY, m_height, m_raised, m_offsetX, m_offsetY, m_topSize})
        connect(edit, &QLineEdit::editingFinished, this, &BodyPanel::commitMm);
    connect(m_lift, &QLineEdit::editingFinished, this, &BodyPanel::commitLift);
    connect(m_across, &QCheckBox::clicked, this, [this](bool on) {
        commitPiece([on](Body &body) { body.across = on; });
    });
    refresh(true);
}

QString BodyPanel::bodyTitle()
{
    return tr("Body");
}

void BodyPanel::addBodyColorTable(QMenu *menu, const QColor &current,
                                  const std::function<void(const QColor &)> &chosen,
                                  QMenu *closing)
{
    addSwatchTable(menu, bodyColors(), current, BODY_SWATCH, BODY_COLOR_COLUMNS,
                   [](const QColor &color) { return colorSwatch(color, BODY_SWATCH); }, chosen,
                   nullptr, closing, true);
}

QList<QColor> BodyPanel::bodyColors()
{
    // A row of greys from black to white, then a row for each shade of
    // the colours round the wheel, from dark to pale.
    struct Shade
    {
        double saturation;
        double value;
    };
    // Deep to pale, then the dull ones: browns, tans, beiges and olives.
    static const Shade shades[] = {
        {0.90, 0.30}, {0.85, 0.55}, {0.80, 0.80}, {0.70, 0.95}, {0.45, 0.97}, {0.20, 0.99},
        {0.45, 0.60}, {0.35, 0.80}, {0.25, 0.90},
    };
    QList<QColor> colors;
    for (int i = 0; i < BODY_COLOR_COLUMNS; ++i) {
        const int grey = BODY_DARKEST_GREY
                         + (255 - BODY_DARKEST_GREY) * i / (BODY_COLOR_COLUMNS - 1);
        colors.append(QColor(grey, grey, grey));
    }
    for (const Shade &shade : shades) {
        for (int i = 0; i < BODY_COLOR_COLUMNS; ++i)
            // Through its code, as a body keeps it, so that the one a body
            // has is found among them.
            colors.append(QColor(QColor::fromHsvF(double(i) / BODY_COLOR_COLUMNS,
                                                  shade.saturation, shade.value)
                                     .name()));
    }
    return colors;
}

bool BodyPanel::eventFilter(QObject *watched, QEvent *event)
{
    return panelFieldEscape(watched, event, [this] { refresh(true); })
           || QWidget::eventFilter(watched, event);
}

const Body *BodyPanel::shownBody() const
{
    const QList<Body> &bodies = m_editor->footprint().bodies;
    const int piece = m_editor->bodyPiece();
    return piece < bodies.size() ? &bodies.at(piece) : nullptr;
}

Body BodyPanel::newBody()
{
    Body body;
    body.height = NEW_BODY_HEIGHT;
    body.color = nearestBodyColor(QLatin1String(DEFAULT_BODY_COLOR));
    return body;
}

void BodyPanel::refresh(bool force)
{
    const QList<Body> &bodies = m_editor->footprint().bodies;
    const Body *body = shownBody();
    // The pieces by number from 1, the one shown chosen.
    if (m_piece->count() != bodies.size()) {
        m_piece->clear();
        for (int i = 0; i < bodies.size(); ++i)
            m_piece->addItem(QString::number(i + 1));
    }
    m_piece->setCurrentIndex(body != nullptr ? m_editor->bodyPiece() : -1);
    m_piece->setEnabled(bodies.size() > 1);
    m_addPiece->setEnabled(body != nullptr);
    m_removePiece->setEnabled(body != nullptr);
    m_shape->setCurrentIndex(body != nullptr ? int(body->shape) + 1 : 0);
    m_lift->setEnabled(!bodies.isEmpty());
    for (QWidget *field : {static_cast<QWidget *>(m_sizeX), static_cast<QWidget *>(m_sizeY),
                           static_cast<QWidget *>(m_height), static_cast<QWidget *>(m_raised),
                           static_cast<QWidget *>(m_offsetX), static_cast<QWidget *>(m_offsetY),
                           static_cast<QWidget *>(m_color)})
        field->setEnabled(body != nullptr);
    // A lying cylinder is as high as it is thick; only a cone has a top
    // width, only a lying cylinder lies across.
    m_height->setEnabled(body != nullptr && body->shape != BodyShape::Lying);
    m_topSize->setEnabled(body != nullptr && body->shape == BodyShape::Cone);
    m_across->setEnabled(body != nullptr && body->shape == BodyShape::Lying);
    m_across->setChecked(body != nullptr && body->across);
    const auto show = [force](QLineEdit *edit, const QString &text) {
        if (!isTyping(edit, force))
            edit->setText(text);
    };
    const bool sized = body != nullptr && hasOwnSize(*body);
    show(m_sizeX, sized ? mmText(body->sizeX) : QString());
    show(m_sizeY, sized ? mmText(body->sizeY) : QString());
    show(m_height, body != nullptr ? mmText(body->height) : QString());
    show(m_raised, body != nullptr ? mmText(body->raised) : QString());
    show(m_lift, !bodies.isEmpty() ? mmText(bodiesRaised(bodies)) : QString());
    show(m_offsetX, body != nullptr ? mmText(body->offset.x) : QString());
    show(m_offsetY, body != nullptr ? mmText(body->offset.y) : QString());
    show(m_topSize, body != nullptr && body->shape == BodyShape::Cone ? mmText(body->topSize)
                                                                      : QString());
    m_color->setIcon(body != nullptr ? QIcon(colorSwatch(QColor(body->color), BODY_BUTTON_SWATCH))
                                     : QIcon());
    m_color->setToolTip(body != nullptr ? body->color.toUpper() : QString());
    static_cast<BodyPreview *>(m_preview)->redraw();
}

void BodyPanel::commit(const QList<Body> &bodies, int piece)
{
    m_editor->setBodyPiece(piece);
    if (bodies == m_editor->footprint().bodies) {
        refresh(true);
        return;
    }
    Footprint changed = m_editor->footprint();
    changed.bodies = bodies;
    m_editor->change(bodyTitle(), changed, m_editor->chosen());
    refresh(true);
}

template <typename Apply>
void BodyPanel::commitPiece(Apply apply)
{
    if (shownBody() == nullptr)
        return;
    const int piece = m_editor->bodyPiece();
    QList<Body> bodies = m_editor->footprint().bodies;
    apply(bodies[piece]);
    commit(bodies, piece);
}

void BodyPanel::removeShown()
{
    if (shownBody() == nullptr) {
        refresh(true);
        return;
    }
    const int piece = m_editor->bodyPiece();
    QList<Body> bodies = m_editor->footprint().bodies;
    bodies.removeAt(piece);
    commit(bodies, std::max(piece - 1, 0));
}

void BodyPanel::commitMm()
{
    const Body *body = shownBody();
    if (body == nullptr)
        return;
    const auto read = [](const QLineEdit *edit, Coord &nm) {
        return parseMm(edit->text(), nm);
    };
    Coord sizeX = 0;
    Coord sizeY = 0;
    // Both sizes, or neither for the drawing of the silkscreen.
    const bool noSize = m_sizeX->text().trimmed().isEmpty() && m_sizeY->text().trimmed().isEmpty();
    if (!noSize && !(read(m_sizeX, sizeX) && read(m_sizeY, sizeY) && sizeX > 0 && sizeY > 0)) {
        // One typed of two: waits for the other.
        if (m_sizeX->text().trimmed().isEmpty() || m_sizeY->text().trimmed().isEmpty())
            return;
        refresh(true);
        return;
    }
    Coord height = body->height;
    Coord raised = 0;
    Point offset;
    Coord topSize = body->topSize;
    // An empty top width is none: a cone to a point.
    const bool noTop = m_topSize->text().trimmed().isEmpty();
    if (!read(m_height, height) || height <= 0 || !read(m_raised, raised) || raised < 0
        || !read(m_offsetX, offset.x) || !read(m_offsetY, offset.y)
        || (!noTop && (!read(m_topSize, topSize) || topSize < 0))) {
        refresh(true);
        return;
    }
    if (noTop)
        topSize = 0;
    const int piece = m_editor->bodyPiece();
    Footprint changed = m_editor->footprint();
    const std::optional<Point> middle = bodyMiddle(changed, piece);
    const bool wasSized = hasOwnSize(*body);
    const bool offsetKept = offset == body->offset;
    Body &edited = changed.bodies[piece];
    edited.sizeX = sizeX;
    edited.sizeY = sizeY;
    edited.height = height;
    edited.raised = raised;
    edited.offset = offset;
    if (edited.shape == BodyShape::Cone)
        edited.topSize = topSize;
    // Given a size or none, its offset is told from elsewhere (Body::offset):
    // it stays where it stood unless the offset was typed too.
    if (hasOwnSize(edited) != wasSized && offsetKept && middle)
        changed = withBodyMovedTo(changed, piece, *middle);
    commit(changed.bodies, piece);
}

void BodyPanel::commitLift()
{
    const QList<Body> &bodies = m_editor->footprint().bodies;
    Coord raised = 0;
    if (bodies.isEmpty() || !parseMm(m_lift->text(), raised) || raised < 0) {
        refresh(true);
        return;
    }
    commit(bodiesRaisedTo(bodies, raised), m_editor->bodyPiece());
}

} // namespace ppcb
