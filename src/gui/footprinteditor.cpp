#include "footprinteditor.h"

#include "canvasview.h"
#include "format.h"
#include "graphicedit.h"
#include "inplaceedit.h"
#include "itempanels.h"
#include "paint.h"
#include "sheeteditor.h"

#include <QAction>
#include <QButtonGroup>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineF>
#include <QMenu>
#include <QPainter>
#include <QRadioButton>
#include <QSpinBox>
#include <QToolBar>
#include <QVBoxLayout>

#include <algorithm>

namespace ppcb {

namespace {

// The grid a footprint is drawn on at first.
const Coord FOOTPRINT_GRID_STEP = 1270000;
// The pad placed first: round, 1.8 mm across, a hole of 1 mm, through.
const Coord FIRST_PAD_SIZE = 1800000;
const Coord FIRST_PAD_HOLE = 1000000;
// The pads offered by the arrow of the Pad button: size and hole.
const QList<QPair<Coord, Coord>> &padChoices()
{
    static const QList<QPair<Coord, Coord>> choices = {
        {1600000, 800000}, {1800000, 1000000}, {2000000, 1200000},
        {2500000, 1500000}, {3000000, 1800000}, {4000000, 2200000},
        {5000000, 3000000}, {6500000, 4200000},
    };
    return choices;
}
// What the size and the hole of a pad asked for may be, in millimetres;
// the hole stays this much under the size.
const double PAD_SIZE_MIN_MM = 0.2;
const double PAD_SIZE_MAX_MM = 50;
const double PAD_SIZE_STEP_MM = 0.1;
const double PAD_RING_MIN_MM = 0.1;
// The most pads a row may have.
const int MAX_ROW_PADS = 200;
// The rings round the body and round pads too near, in screen pixels.
const double MARK_PEN_PIXELS = 2.0;

Pad firstPad()
{
    Pad pad;
    pad.sizeX = FIRST_PAD_SIZE;
    pad.sizeY = FIRST_PAD_SIZE;
    pad.hole = FIRST_PAD_HOLE;
    return pad;
}

QList<Pad> padsMovedBy(QList<Pad> pads, const Point &delta)
{
    for (Pad &pad : pads)
        pad.at = pad.at + delta;
    return pads;
}

QPen markPen(const QColor &color, Qt::PenStyle style = Qt::SolidLine)
{
    QPen pen(color, MARK_PEN_PIXELS, style);
    pen.setCosmetic(true);
    return pen;
}

} // namespace

FootprintEditor::FootprintEditor(const QString &name, const Footprint &footprint,
                                 bool inUserLibrary, QWidget *parent)
    : ItemEditorOf<Footprint>(name, footprint, inUserLibrary, parent)
    , m_nextPad(firstPad())
{
    // The pads go on as the footprint's last one, if it has one.
    if (!m_item.pads.isEmpty())
        setNextPad(m_item.pads.last());
    build(new PadPanel(this, this), new BodyPanel(this, this), FOOTPRINT_GRID_STEP);
}

QString FootprintEditor::editorTitle() const
{
    return tr("Footprint editor");
}

QString FootprintEditor::padPropertiesStep()
{
    return tr("Pad properties");
}

QString FootprintEditor::newFootprintTitle()
{
    return tr("New footprint");
}

bool FootprintEditor::isInUserLibrary(const QString &name)
{
    return userLibraryHas(LIBRARY_FOOTPRINTS_FOLDER, name);
}

void FootprintEditor::addPlacingTools(QToolBar *bar)
{
    const QColor color = bar->palette().color(QPalette::WindowText);
    QAction *pad = addTool(bar, PadPanel::padTitle(), "actionPadTool", QKeySequence(Qt::Key_P),
                           std::nullopt, [this] { setMode(Mode::Place); });
    pad->setIcon(toolIcon(ToolIcon::Pad, color));
    m_modeActions.insert(int(Mode::Place), pad);
    // The arrow offers pads of the usual sizes: the one chosen is placed.
    QMenu *padMenu = new QMenu(this);
    for (const auto &[size, hole] : padChoices()) {
        QAction *choice = padMenu->addAction(formatMmShort(size) + QStringLiteral(" / ")
                                             + formatMmShortUnit(hole));
        connect(choice, &QAction::triggered, this, [this, size = size, hole = hole] {
            Pad next = m_nextPad;
            next.sizeX = size;
            next.sizeY = size;
            next.hole = hole;
            next.holeLength = 0;
            next.layers = PadLayers::Both;
            setNextPad(next);
            setMode(Mode::Place);
        });
    }
    padMenu->addSeparator();
    QAction *other = padMenu->addAction(tr("Other") + QStringLiteral("…"));
    connect(other, &QAction::triggered, this, [this] { askPadSize(); });
    addMenuButton(bar, pad, padMenu, "padButton");
    QAction *row = addTool(bar, tr("Row of pads"), "actionPadRow", QKeySequence(),
                           ToolIcon::PadRow, [this] { askRow(); });
    m_modeActions.insert(int(Mode::Row), row);
}

QRectF FootprintEditor::shownBounds() const
{
    return footprintBounds(shownItem());
}

void FootprintEditor::setClearance(Coord clearance)
{
    if (clearance == m_clearance)
        return;
    m_clearance = clearance;
    checkGaps();
    emit changed();
}

void FootprintEditor::checkGaps()
{
    const QList<PadGap> gaps =
        m_clearance > 0 ? padsTooNear(m_item, m_clearance) : QList<PadGap>();
    const bool news = gaps != m_gaps;
    m_gaps = gaps;
    if (!news || gaps.isEmpty())
        return;
    const PadGap &first = gaps.first();
    const QString number = m_item.pads.at(first.first).number;
    const QString other = m_item.pads.at(first.second).number;
    showStatus(tr("Pads %1 and %2 are %3 apart, less than the clearance %4")
                   .arg(number, other, formatMmShortUnit(first.gap),
                        formatMmShortUnit(m_clearance)));
}

void FootprintEditor::setNextPad(const Pad &pad)
{
    m_nextPad = pad;
    m_nextPad.number.clear();
    m_nextPad.at = Point{};
    emit changed();
}

QList<Pad> FootprintEditor::floatingPads() const
{
    if (!m_cursorKnown)
        return {};
    if (m_mode == Mode::Place) {
        Pad pad = m_nextPad;
        pad.at = m_cursor;
        pad.number = nextPadNumber(m_item);
        return {pad};
    }
    if (m_mode == Mode::Row)
        return padsMovedBy(m_rowPads, m_cursor);
    return {};
}

void FootprintEditor::describeChoice()
{
    if (m_chosen.terminals.size() != 2 || !m_chosen.graphics.isEmpty())
        return;
    const QList<int> two = inOrder(m_chosen.terminals);
    const Pad &a = m_item.pads.at(two.first());
    const Pad &b = m_item.pads.at(two.last());
    const Coord centres = mmToNm(QLineF(toMm(a.at), toMm(b.at)).length());
    showStatus(tr("Pads %1 and %2: %3 between the copper, %4 between the centres")
                   .arg(a.number, b.number, formatMmShortUnit(padsApart(a, b)),
                        formatMmShortUnit(centres)));
}

int FootprintEditor::terminalAt(const QPointF &at, double reach) const
{
    return padAtPoint(m_item, at, reach);
}

QSet<int> FootprintEditor::terminalsInside(const QRectF &rect) const
{
    return padsInside(m_item, rect);
}

QRectF FootprintEditor::terminalsBounds(const Footprint &item, const QSet<int> &terminals) const
{
    return padsBounds(item, terminals);
}

Point FootprintEditor::terminalPoint(int terminal) const
{
    return m_item.pads.at(terminal).at;
}

Footprint FootprintEditor::withTerminalsMoved(const Footprint &item, const QSet<int> &terminals,
                                              const Point &delta) const
{
    return withPadsMoved(item, terminals, delta);
}

Footprint FootprintEditor::withTerminalsRotated(const Footprint &item, const QSet<int> &terminals,
                                                const Point &center) const
{
    return withPadsRotated(item, terminals, center);
}

Footprint FootprintEditor::withoutTerminals(const Footprint &item, const QSet<int> &terminals) const
{
    return withoutPads(item, terminals);
}

void FootprintEditor::placeAt(const QPointF &at)
{
    Q_UNUSED(at);
    if (m_mode == Mode::Place) {
        Pad pad = m_nextPad;
        pad.at = m_cursor;
        pad.number = nextPadNumber(m_item);
        ItemChoice placed;
        placed.terminals = {int(m_item.pads.size())};
        change(tr("Place pad"), withPadsAdded(m_item, {pad}), placed);
        return;
    }
    const int first = int(m_item.pads.size());
    const int firstGraphic = int(m_item.graphics.size());
    ItemChoice placed;
    for (int k = 0; k < m_rowPads.size(); ++k)
        placed.terminals.insert(first + k);
    for (int k = 0; k < m_rowGraphics.size(); ++k)
        placed.graphics.insert(firstGraphic + k);
    Footprint changed = m_rowPasted ? withPadsPasted(m_item, m_rowPads, m_cursor)
                                    : withPadsAdded(m_item, padsMovedBy(m_rowPads, m_cursor));
    for (const Graphic &graphic : std::as_const(m_rowGraphics))
        changed.graphics.append(graphicMoved(graphic, m_cursor));
    m_mode = Mode::Select;
    updateModeButtons();
    change(m_rowPasted ? SheetEditor::actionName(SheetEditor::Action::Paste)
                       : tr("Place row of pads"),
           changed, placed);
}

void FootprintEditor::rotatePlacing()
{
    if (m_mode == Mode::Place) {
        setNextPad(padsRotated({m_nextPad}, Point{}).first());
        return;
    }
    m_rowPads = padsRotated(m_rowPads, Point{});
    QSet<int> drawings;
    for (int i = 0; i < m_rowGraphics.size(); ++i)
        drawings.insert(i);
    m_rowGraphics = withGraphicsRotated(m_rowGraphics, drawings, Point{});
    emit changed();
}

void FootprintEditor::clipTerminals(ItemClip &clip, const QSet<int> &terminals,
                                    const Point &delta) const
{
    for (const int i : inOrder(terminals))
        clip.pads.append(padsMovedBy({m_item.pads.at(i)}, delta).first());
}

bool FootprintEditor::startPasting(const ItemClip &clip)
{
    if (clip.pads.isEmpty() && clip.graphics.isEmpty())
        return false;
    m_rowPads = clip.pads;
    m_rowGraphics = clip.graphics;
    m_rowPasted = true;
    setMode(Mode::Row);
    return true;
}

void FootprintEditor::editTerminal(int pad)
{
    // The edit is tied to this pad as the footprint stands now: a step made
    // meanwhile, Undo too, drops it first (applyStep()), so the index holds.
    disconnect(m_textEdit, &InPlaceEdit::accepted, this, nullptr);
    connect(m_textEdit, &InPlaceEdit::accepted, this, [this, pad](const QString &text) {
        if (pad >= m_item.pads.size())
            return;
        Pad changed = m_item.pads.at(pad);
        changed.number = text.trimmed();
        ItemChoice chosen;
        chosen.terminals = {pad};
        change(padPropertiesStep(), withPadsReplaced(m_item, {pad}, {changed}), chosen);
    });
    m_textEdit->open(m_item.pads.at(pad).number, padRect(m_item.pads.at(pad)));
}

void FootprintEditor::paintShown(QPainter &painter, const Footprint &shown) const
{
    paintFootprint(painter, shown);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setBrush(Qt::NoBrush);
    // The pieces of the body seen from above, dashed in their colours, the
    // piece shown in the panel drawn whole; a handle in the middle of each.
    for (int i = 0; i < shown.bodies.size(); ++i) {
        const Body &body = shown.bodies.at(i);
        const QRectF plan = bodyPlan(shown, body);
        if (plan.isNull())
            continue;
        const QPen pen = markPen(QColor(body.color), i == bodyPiece() ? Qt::SolidLine : Qt::DashLine);
        painter.setPen(pen);
        if (isRoundBody(body.shape))
            painter.drawEllipse(plan);
        else
            painter.drawRect(plan);
        paintHandle(painter, Point{mmToNm(plan.center().x()), mmToNm(plan.center().y())});
    }
    // Pads too near each other, in red.
    painter.setPen(markPen(paintcolor::ercMark()));
    for (const PadGap &gap : m_gaps) {
        for (const int i : {gap.first, gap.second}) {
            if (i < shown.pads.size())
                painter.drawRect(padRect(shown.pads.at(i)));
        }
    }
    painter.restore();
}

int FootprintEditor::bodyPiece() const
{
    return std::clamp(m_bodyPiece, 0, std::max(int(m_item.bodies.size()) - 1, 0));
}

void FootprintEditor::setBodyPiece(int piece)
{
    if (piece == m_bodyPiece)
        return;
    m_bodyPiece = piece;
    emit changed();
}

QList<int> FootprintEditor::piecesWithPlans(const Footprint &footprint)
{
    QList<int> pieces;
    for (int i = 0; i < footprint.bodies.size(); ++i) {
        if (bodyMiddle(footprint, i))
            pieces.append(i);
    }
    return pieces;
}

QList<Point> FootprintEditor::itemHandles() const
{
    QList<Point> handles;
    for (const int piece : piecesWithPlans(m_item))
        handles.append(*bodyMiddle(m_item, piece));
    return handles;
}

Footprint FootprintEditor::withHandleAt(const Footprint &item, int handle, const Point &to) const
{
    const QList<int> pieces = piecesWithPlans(item);
    if (handle < 0 || handle >= pieces.size())
        return item;
    return withBodyMovedTo(item, pieces.at(handle), to);
}

void FootprintEditor::handleTaken(int handle)
{
    const QList<int> pieces = piecesWithPlans(m_item);
    if (handle >= 0 && handle < pieces.size())
        setBodyPiece(pieces.at(handle));
}

void FootprintEditor::paintChosenTerminals(QPainter &painter, const Footprint &shown) const
{
    for (const int i : m_chosen.terminals) {
        if (i >= 0 && i < shown.pads.size())
            painter.drawRect(padRect(shown.pads.at(i)));
    }
}

void FootprintEditor::paintFloating(QPainter &painter, const QList<Graphic> &graphics) const
{
    paintFootprintPads(painter, floatingPads());
    paintFootprintGraphics(painter, graphics);
    // Drawings pasted, where a click puts them.
    if (m_mode == Mode::Row && m_cursorKnown) {
        QList<Graphic> pasted;
        for (const Graphic &graphic : m_rowGraphics)
            pasted.append(graphicMoved(graphic, m_cursor));
        paintFootprintGraphics(painter, pasted);
    }
}

void FootprintEditor::askPadSize()
{
    QDialog dialog(this);
    dialog.setWindowTitle(PadPanel::padTitle());
    QFormLayout *form = new QFormLayout;
    const QString unit = QStringLiteral(", ") + mmUnit() + QLatin1Char(':');
    QDoubleSpinBox *size = mmSizeBox(m_nextPad.sizeX, PAD_SIZE_MIN_MM, PAD_SIZE_MAX_MM,
                                     PAD_SIZE_STEP_MM, &dialog);
    form->addRow(tr("Diameter") + unit, size);
    QDoubleSpinBox *hole = mmSizeBox(m_nextPad.hole, PAD_SIZE_STEP_MM,
                                     PAD_SIZE_MAX_MM - PAD_RING_MIN_MM, PAD_SIZE_STEP_MM, &dialog);
    form->addRow(PadPanel::holeTitle() + unit, hole);
    // The hole stays inside the copper.
    const auto keepHole = [size, hole] { hole->setMaximum(size->value() - PAD_RING_MIN_MM); };
    connect(size, &QDoubleSpinBox::valueChanged, &dialog, keepHole);
    keepHole();
    QDialogButtonBox *buttons =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QVBoxLayout *layout = new QVBoxLayout(&dialog);
    layout->addLayout(form);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) {
        updateModeButtons();
        return;
    }
    Pad next = m_nextPad;
    next.shape = PadShape::Circle;
    next.sizeX = mmSizeOf(size);
    next.sizeY = next.sizeX;
    next.hole = mmSizeOf(hole);
    next.holeLength = 0;
    next.layers = PadLayers::Both;
    setNextPad(next);
    setMode(Mode::Place);
}

void FootprintEditor::askRow()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Row of pads"));
    QFormLayout *form = new QFormLayout;
    QRadioButton *single = new QRadioButton(tr("One column"), &dialog);
    QRadioButton *twoColumns = new QRadioButton(tr("Two columns, numbered across"), &dialog);
    QRadioButton *dip = new QRadioButton(tr("DIP, numbered around"), &dialog);
    QButtonGroup kinds(&dialog);
    kinds.addButton(single, int(PadRowKind::Single));
    kinds.addButton(twoColumns, int(PadRowKind::Double));
    kinds.addButton(dip, int(PadRowKind::Dip));
    kinds.button(int(m_row.kind))->setChecked(true);
    QVBoxLayout *kindLayout = new QVBoxLayout;
    kindLayout->addWidget(single);
    kindLayout->addWidget(twoColumns);
    kindLayout->addWidget(dip);
    form->addRow(tr("Layout") + QLatin1Char(':'), kindLayout);
    QSpinBox *count = new QSpinBox(&dialog);
    count->setRange(1, MAX_ROW_PADS);
    count->setValue(m_row.count);
    form->addRow(tr("Pads") + QLatin1Char(':'), count);
    QDoubleSpinBox *pitch = mmSizeBox(m_row.pitch, 0.1, 100, 0.01, &dialog);
    form->addRow(tr("Pitch") + QLatin1Char(':'), pitch);
    QDoubleSpinBox *spacing = mmSizeBox(m_row.spacing, 0.1, 200, 0.01, &dialog);
    form->addRow(tr("Between columns") + QLatin1Char(':'), spacing);
    QSpinBox *first = new QSpinBox(&dialog);
    first->setRange(1, 9999);
    first->setValue(m_row.firstNumber);
    form->addRow(tr("First number") + QLatin1Char(':'), first);
    QCheckBox *square = new QCheckBox(tr("First pad square"), &dialog);
    square->setChecked(m_row.firstSquare);
    form->addRow(QString(), square);
    QLabel *problem = new QLabel(&dialog);
    problem->setStyleSheet(QStringLiteral("color: #c00000;"));
    form->addRow(problem);
    const auto update = [&] {
        const bool two = kinds.checkedId() != int(PadRowKind::Single);
        spacing->setEnabled(two);
        const bool odd = two && count->value() % 2 != 0;
        problem->setText(odd ? tr("Two columns need an even number of pads") : QString());
    };
    connect(&kinds, &QButtonGroup::idClicked, &dialog, update);
    connect(count, &QSpinBox::valueChanged, &dialog, update);
    update();

    QDialogButtonBox *buttons =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        if (problem->text().isEmpty())
            dialog.accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QVBoxLayout *layout = new QVBoxLayout(&dialog);
    layout->addLayout(form);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) {
        updateModeButtons();
        return;
    }
    m_row.kind = PadRowKind(kinds.checkedId());
    m_row.count = count->value();
    m_row.pitch = mmSizeOf(pitch);
    m_row.spacing = mmSizeOf(spacing);
    m_row.firstNumber = first->value();
    m_row.firstSquare = square->isChecked();
    m_rowPads = padRow(m_row, m_nextPad);
    m_rowGraphics.clear();
    m_rowPasted = false;
    if (m_rowPads.isEmpty()) {
        updateModeButtons();
        return;
    }
    setMode(Mode::Row);
}

const char *FootprintEditor::libraryFolder() const
{
    return LIBRARY_FOOTPRINTS_FOLDER;
}

void FootprintEditor::setLibraryItem(const LibraryItem &item)
{
    applyStep(item.footprint);
}

LibraryItem FootprintEditor::libraryItem() const
{
    LibraryItem item;
    item.kind = LibraryKind::Footprint;
    item.footprint = m_item;
    return item;
}

QString FootprintEditor::saveProblem() const
{
    for (const Pad &pad : m_item.pads) {
        const QString problem = padProblem(pad);
        if (!problem.isEmpty())
            return problem;
    }
    return QString();
}

QStringList FootprintEditor::partsUsing(const Library &library, const QString &name) const
{
    return partsUsingFootprint(library, name);
}

Part FootprintEditor::partRenamed(const Part &part, const QString &from, const QString &to) const
{
    return withFootprintRenamed(part, from, to);
}

QString FootprintEditor::nameLabel() const
{
    return tr("Footprint name");
}

QString FootprintEditor::takenQuestion(const QString &name) const
{
    return tr("The library has a footprint %1 already. Replace it").arg(name);
}

QString FootprintEditor::strandedQuestion(const QString &name, const QStringList &parts) const
{
    return tr("Built-in parts list the footprint %1 and keep that name: %2. Rename it anyway")
        .arg(name, parts.join(QStringLiteral(", ")));
}

QString FootprintEditor::unsavedQuestion() const
{
    return tr("The footprint has changes that are not saved. Save them");
}

QString FootprintEditor::renamedMessage(const QString &from, const QString &to) const
{
    return tr("Footprint %1 renamed to %2").arg(from, to);
}

} // namespace ppcb
