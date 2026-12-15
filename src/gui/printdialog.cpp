#include "printdialog.h"

#include "boardcopper.h"
#include "bompanel.h"
#include "document.h"
#include "format.h"
#include "paint.h"
#include "schematicprint.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFont>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QPageLayout>
#include <QPainter>
#include <QPdfWriter>
#include <QPrintDialog>
#include <QPrinter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSaveFile>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtMath>

#include <algorithm>
#include <functional>

namespace ppcb {

namespace {

// The warning that a copy does not fit on the paper, hidden by its key.
const char NOT_FITTING_KEY[] = "boardDoesNotFit";

const char PDF_EXTENSION[] = "pdf";
const double MM_PER_INCH = 25.4;
// The centre holes typed, in mm: from none to this, by this step.
const double MAX_CENTRE_HOLE_MM = 3;
const double CENTRE_HOLE_STEP_MM = 0.1;
const int MAX_COPIES = 100;
// Room around the outline for its line, in mm.
const double OUTLINE_PRINT_ROOM = 0.5;
// The longer side of the picture of a copy in the dialog, in pixels.
const int PREVIEW_SIZE = 260;

// The paper's size in millimetres, upright.
QSizeF uprightSize(QPageSize::PageSizeId id)
{
    return QPageSize(id).size(QPageSize::Millimeter);
}

// "Top copper", "Bottom silkscreen" and so on.
QString layerName(BoardPrintLayer layer, BoardSide side)
{
    const bool top = side == BoardSide::Top;
    if (layer == BoardPrintLayer::Copper)
        return top ? PrintDialog::tr("Top copper") : PrintDialog::tr("Bottom copper");
    return top ? PrintDialog::tr("Top silkscreen") : PrintDialog::tr("Bottom silkscreen");
}

// What the top of each page says: the project, the layer and how it is
// printed.
QString caption(const Document &document, const BoardPrint &print)
{
    QString text = projectName(document.projectPath()) + QStringLiteral("   ")
                   + layerName(print.layer, print.side);
    if (print.mirrored)
        text += QStringLiteral(", ") + PrintDialog::tr("mirrored");
    if (print.inverted && print.layer == BoardPrintLayer::Copper)
        text += QStringLiteral(", ") + PrintDialog::tr("negative");
    return text + QStringLiteral(", 1:1");
}

// What a copy of the board holds, in the board's millimetres: the outline,
// with room for its line, or everything laid when there is none yet.
QRectF printArea(const Design &design)
{
    const Board &board = design.board;
    if (board.outline.isEmpty())
        return boardBounds(board, design.library);
    const double room = OUTLINE_PRINT_ROOM;
    return outlinePath(board.outline).boundingRect().adjusted(-room, -room, room, room);
}

// Takes the board's millimetres to a copy 'copy' with its corner at the
// origin, mirrored about its middle when 'mirrored', and keeps the painting
// inside it.
void placeCopy(QPainter &painter, const QRectF &copy, bool mirrored)
{
    painter.translate(-copy.topLeft());
    if (mirrored) {
        painter.translate(copy.left() + copy.right(), 0);
        painter.scale(-1, 1);
    }
    painter.setClipRect(copy);
}

// The drill table of the copper on paper 'page' (mm), wrapped to the width
// between its margins: "Drills   0.8 mm × 42   3.2 mm × 4", the diameters
// as they are drilled, an oval hole as "1/3 mm"; no lines for the silkscreen or no holes.
QStringList drillTable(const Design &design, const BoardPrint &print, const QSizeF &page)
{
    if (print.layer != BoardPrintLayer::Copper)
        return QStringList();
    const QList<DrillHole> holes =
        drillHoles(design.board, design.library, design.project.rules);
    if (holes.isEmpty())
        return QStringList();
    QStringList entries{PrintDialog::tr("Drills")};
    const auto add = [&entries](const QString &size, int count) {
        entries.append(size + QStringLiteral(" × ") + QString::number(count));
    };
    const QMap<Coord, int> counts = drillCounts(holes);
    for (auto it = counts.cbegin(); it != counts.cend(); ++it)
        add(formatMmShortUnit(it.key()), it.value());
    // An oval hole by its width and length.
    const QMap<QPair<Coord, Coord>, int> ovals = ovalDrillCounts(holes);
    for (auto it = ovals.cbegin(); it != ovals.cend(); ++it)
        add(formatMmShort(it.key().first) + QLatin1Char('/')
                + formatMmShortUnit(it.key().second),
            it.value());
    return boardPrintDrillLines(entries, page.width() - 2 * BOARD_PRINT_MARGIN);
}

// The data of the list of what to print: a sheet by its index, all the
// sheets, a layer of a side of the board, the board in three dimensions,
// the bill of materials.
const int ALL_SHEETS = -1;
const int LAYER_BASE = 1000;
const int BOARD_3D = 2000;
const int BOM = 3000;

int layerChoice(BoardPrintLayer layer, BoardSide side)
{
    return LAYER_BASE + int(layer) * 2 + int(side);
}

BoardPrintLayer choiceLayer(int choice)
{
    return BoardPrintLayer((choice - LAYER_BASE) / 2);
}

BoardSide choiceSide(int choice)
{
    return BoardSide((choice - LAYER_BASE) % 2);
}

PrintSubject choiceSubject(int choice)
{
    if (choice == BOM)
        return PrintSubject::Bom;
    if (choice == BOARD_3D)
        return PrintSubject::Board3d;
    return choice >= LAYER_BASE ? PrintSubject::Board : PrintSubject::Schematic;
}

// The paper of the board in three dimensions in a PDF: A4 lying, and of the
// bill of materials: A4 upright, in mm.
const QSizeF PAGE_3D(297, 210);
const QSizeF PAGE_BOM(210, 297);
// The height of the caption over it, in mm.
const double CAPTION_3D_HEIGHT = 4;

// The board in three dimensions as 'view' sees it on a page 'page' (mm) of a
// device of 'dotsPerMm', its origin at the paper's corner: the project's
// name at the top, the board as large as fits under it, within the margins.
void paint3dPage(QPainter &painter, const Document &document, const QList<ZoneFill> &fills,
                 const BoardView &view, const QSizeF &page, double dotsPerMm)
{
    const double margin = BOARD_PRINT_MARGIN * dotsPerMm;
    const double header = BOARD_PRINT_HEADER * dotsPerMm;
    const double width = page.width() * dotsPerMm - 2 * margin;
    painter.save();
    QFont font = painter.font();
    font.setPixelSize(std::max(1, qRound(CAPTION_3D_HEIGHT * dotsPerMm)));
    painter.setFont(font);
    painter.setPen(Qt::black);
    painter.drawText(QRectF(margin, margin, width, header), Qt::AlignLeft | Qt::AlignTop,
                     projectName(document.projectPath()) + QStringLiteral("   ")
                         + PrintDialog::tr("Board in 3D"));
    paintBoard3d(painter, document.design(), fills, view,
                 QRectF(margin, margin + header, width,
                        page.height() * dotsPerMm - 2 * margin - header));
    painter.restore();
}

// A picture of a page of paper 'page' (mm) at most 'size' pixels long,
// sharp at the screen's 'ratio', white with a grey edge, 'paint' given
// the painter and the dots in a millimetre.
QImage pagePicture(const QSizeF &page, int size, qreal ratio,
                   const std::function<void(QPainter &, double)> &paint)
{
    const double dotsPerMm = size / std::max(page.width(), page.height()) * ratio;
    QImage image(QSize(qCeil(page.width() * dotsPerMm), qCeil(page.height() * dotsPerMm)),
                 QImage::Format_RGB32);
    image.fill(Qt::white);
    {
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        paint(painter, dotsPerMm);
    }
    {
        QPainter painter(&image);
        painter.setPen(QPen(Qt::gray, 0));
        painter.drawRect(image.rect().adjusted(0, 0, -1, -1));
    }
    image.setDevicePixelRatio(ratio);
    return image;
}

// Asks for the printer with its dialog titled 'title', no range of pages
// offered: the print dialog chose what to print. False when cancelled.
bool askPrinter(QPrinter &printer, const Document &document, const QString &title,
                QWidget *parent)
{
    printer.setDocName(projectName(document.projectPath()));
    printer.setFullPage(true);
    QPrintDialog dialog(&printer, parent);
    dialog.setWindowTitle(title);
    dialog.setOption(QAbstractPrintDialog::PrintPageRange, false);
    dialog.setOption(QAbstractPrintDialog::PrintCurrentPage, false);
    dialog.setOption(QAbstractPrintDialog::PrintSelection, false);
    return dialog.exec() == QDialog::Accepted;
}

} // namespace

QString printBoardTitle()
{
    return PrintDialog::tr("Print board");
}

QString exportBoardPdfTitle()
{
    return PrintDialog::tr("Export board to PDF");
}

bool paintBoardPages(QPagedPaintDevice &device, const QSizeF &page, double dotsPerMm,
                     const Document &document, const BoardPrint &print, bool &fits)
{
    const Design design = designAsMade(document.design());
    const Board &board = design.board;
    const QList<ZoneFill> fills = zoneFills(design);
    const QRectF area = printArea(design);
    const QRectF copy = boardPrintCopyRect(area, print.registrationMarks);
    const QStringList drills = drillTable(design, print, page);
    const BoardPrintLayout layout =
        boardPrintLayout(copy.size(), page, print.copies, boardPrintHeader(drills.size()));
    fits = layout.fits;
    const QString title = caption(document, print);
    const QString rulerLabel =
        QString::number(SCALE_RULER_LENGTH) + QLatin1Char(' ') + mmUnit();

    QPainter painter;
    if (!painter.begin(&device))
        return false;
    for (int index = 0; index < layout.pages.size(); ++index) {
        if (index > 0 && !device.newPage())
            return false;
        painter.resetTransform();
        painter.scale(dotsPerMm, dotsPerMm);
        paintBoardPrintHeader(painter, QPointF(BOARD_PRINT_MARGIN, BOARD_PRINT_MARGIN), title,
                              rulerLabel, drills);
        for (const QPointF &corner : layout.pages.at(index)) {
            painter.save();
            // Read from the last: the board mirrored about the middle of
            // the copy, its corner taken to the origin, turned a quarter
            // clockwise when the layout says so, then to its place.
            painter.translate(corner);
            if (layout.turned) {
                painter.translate(copy.height(), 0);
                painter.rotate(90);
            }
            placeCopy(painter, copy, print.mirrored);
            paintBoardLayerPrint(painter, board, design.library, fills, print, area);
            painter.restore();
        }
    }
    return painter.end();
}

namespace {

// A layer of the board 1:1 on the printer asked for, or into its PDF.
Alert printBoardLayer(QWidget *parent, const Document &document, const BoardPrint &print,
                      bool toPrinter)
{
    const QString notFitting = PrintDialog::tr("The board does not fit on the paper");
    bool fits = true;

    if (toPrinter) {
        QPrinter printer(QPrinter::HighResolution);
        if (!askPrinter(printer, document, printBoardTitle(), parent))
            return Alert();
        // Black from the black toner alone, not mixed of colours.
        printer.setColorMode(QPrinter::GrayScale);
        // Upright pages, as for the schematic: the layout turns the copies
        // instead of a driver that might not turn the page.
        printer.setFullPage(true);
        printer.setPageOrientation(QPageLayout::Portrait);
        const QSizeF page = printer.pageLayout().fullRect(QPageLayout::Millimeter).size();
        if (!paintBoardPages(printer, page, printer.resolution() / MM_PER_INCH, document, print,
                             fits))
            return Alert::error(cannotPrintMessage());
        return fits ? Alert::info(sentToPrinterMessage())
                    : Alert::warning(notFitting, QLatin1String(NOT_FITTING_KEY));
    }

    const QString suffix =
        (print.layer == BoardPrintLayer::Copper ? QStringLiteral("-brd") : QStringLiteral("-silk"))
        + (print.side == BoardSide::Top ? QStringLiteral("-top") : QStringLiteral("-bot"));
    QString problem;
    const QString path = projectOutputFile(document, suffix,
                                           QLatin1String(PDF_EXTENSION), problem);
    if (path.isEmpty())
        return Alert::error(problem);
    // A4, or A3 when a copy does not fit on A4.
    const Design design = designAsMade(document.design());
    const QRectF copy = boardPrintCopyRect(printArea(design), print.registrationMarks);
    QPageSize::PageSizeId paper = QPageSize::A4;
    const QSizeF a4 = uprightSize(paper);
    const double a4Header = boardPrintHeader(drillTable(design, print, a4).size());
    if (!boardPrintLayout(copy.size(), a4, 1, a4Header).fits)
        paper = QPageSize::A3;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return Alert::error(cannotWriteMessage(path));
    {
        QPdfWriter writer(&file);
        writer.setTitle(projectName(document.projectPath()));
        writer.setCreator(QCoreApplication::applicationName());
        writer.setPageLayout(QPageLayout(QPageSize(paper), QPageLayout::Portrait, QMarginsF()));
        if (!paintBoardPages(writer, uprightSize(paper), writer.resolution() / MM_PER_INCH,
                             document, print, fits))
            return Alert::error(cannotWriteMessage(path));
    }
    if (!file.commit())
        return Alert::error(cannotWriteMessage(path));
    return fits ? Alert::info(writtenMessage(path))
                : Alert::warning(writtenMessage(path) + QStringLiteral(". ") + notFitting,
                                 QLatin1String(NOT_FITTING_KEY));
}

// The board in three dimensions on the printer asked for, in colour, or
// into its PDF.
Alert printBoard3d(QWidget *parent, const Document &document, const BoardView &view,
                   bool toPrinter)
{
    const QList<ZoneFill> fills = zoneFills(document.design());
    if (toPrinter) {
        QPrinter printer(QPrinter::HighResolution);
        printer.setPageOrientation(QPageLayout::Landscape);
        if (!askPrinter(printer, document, PrintDialog::tr("Print"), parent))
            return Alert();
        printer.setFullPage(true);
        QPainter painter;
        if (!painter.begin(&printer))
            return Alert::error(cannotPrintMessage());
        painter.setRenderHint(QPainter::Antialiasing);
        paint3dPage(painter, document, fills, view,
                    printer.pageLayout().fullRect(QPageLayout::Millimeter).size(),
                    printer.resolution() / MM_PER_INCH);
        if (!painter.end())
            return Alert::error(cannotPrintMessage());
        return Alert::info(sentToPrinterMessage());
    }

    QString problem;
    const QString path =
        projectOutputFile(document, QStringLiteral("-3d"), QLatin1String(PDF_EXTENSION), problem);
    if (path.isEmpty())
        return Alert::error(problem);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return Alert::error(cannotWriteMessage(path));
    {
        QPdfWriter writer(&file);
        writer.setTitle(projectName(document.projectPath()));
        writer.setCreator(QCoreApplication::applicationName());
        writer.setPageLayout(
            QPageLayout(QPageSize(QPageSize::A4), QPageLayout::Landscape, QMarginsF()));
        QPainter painter;
        if (!painter.begin(&writer))
            return Alert::error(cannotWriteMessage(path));
        painter.setRenderHint(QPainter::Antialiasing);
        paint3dPage(painter, document, fills, view, PAGE_3D, writer.resolution() / MM_PER_INCH);
        if (!painter.end())
            return Alert::error(cannotWriteMessage(path));
    }
    if (!file.commit())
        return Alert::error(cannotWriteMessage(path));
    return Alert::info(writtenMessage(path));
}

// The sheets chosen on the printer asked for.
Alert printSchematicSheets(QWidget *parent, const Document &document, int from, int to)
{
    QPrinter printer(QPrinter::HighResolution);
    if (!askPrinter(printer, document, printSchematicTitle(), parent))
        return Alert();
    if (!printSheets(printer, document, from, to))
        return Alert::error(cannotPrintMessage());
    return Alert::info(sentToPrinterMessage());
}

// The bill of materials on the printer asked for.
Alert printBom(QWidget *parent, const Document &document, const QString &html)
{
    QPrinter printer(QPrinter::HighResolution);
    if (!askPrinter(printer, document, BomPanel::bomTitle(), parent))
        return Alert();
    // Within the margins the text is laid out for.
    printer.setFullPage(false);
    BomPanel::printHtml(printer, html);
    return Alert::info(sentToPrinterMessage());
}

} // namespace

Alert printProject(QWidget *parent, const Document &document, PrintSubject subject, int sheet,
                   const BoardView &view, const QString &bomHtml, bool pdf)
{
    PrintDialog dialog(document, subject, sheet, view, bomHtml, pdf, parent);
    if (dialog.exec() != QDialog::Accepted)
        return Alert();
    const PrintChoice choice = dialog.choice();
    const bool toPrinter = dialog.output() == PrintDialog::Output::Printer;
    switch (choice.subject) {
    case PrintSubject::Schematic:
        return toPrinter
                   ? printSchematicSheets(parent, document, choice.fromSheet, choice.toSheet)
                   : writeSchematicPdf(document, choice.fromSheet, choice.toSheet);
    case PrintSubject::Board:
        return printBoardLayer(parent, document, choice.board, toPrinter);
    case PrintSubject::Board3d:
        return printBoard3d(parent, document, view, toPrinter);
    case PrintSubject::Bom:
        return toPrinter ? printBom(parent, document, bomHtml)
                         : BomPanel::writePdf(document, bomHtml);
    }
    return Alert();
}

PrintDialog::PrintDialog(const Document &document, PrintSubject subject, int sheet,
                         const BoardView &view, const QString &bomHtml, bool pdf,
                         QWidget *parent)
    : QDialog(parent)
    , m_document(document)
    , m_view(view)
    , m_bomHtml(bomHtml)
    , m_fills(zoneFills(document.design()))
    , m_made(designAsMade(document.design()))
    , m_madeFills(zoneFills(m_made))
{
    setWindowTitle(tr("Print"));
    const Design &design = document.design();
    const Board &board = m_made.board;
    const QList<Sheet> &sheets = design.schematic.sheets;
    const BoardPrint defaults;

    // The sheets, all of them first when there are several; the copper of
    // the sides that have it, the silkscreen of those with something on
    // it; the board in three dimensions; the bill of materials.
    m_subject = new QComboBox(this);
    m_subject->setObjectName(QStringLiteral("printSubject"));
    if (sheets.size() > 1)
        m_subject->addItem(tr("Schematic, all sheets"), ALL_SHEETS);
    for (int i = 0; i < sheets.size(); ++i) {
        QString name = tr("Schematic, sheet %1").arg(i + 1);
        if (!sheets.at(i).title.trimmed().isEmpty())
            name += QStringLiteral(": ") + sheets.at(i).title.trimmed();
        m_subject->addItem(name, i);
    }
    for (const BoardSide side : {BoardSide::Top, BoardSide::Bottom}) {
        if (copperOn(board.copper, side))
            m_subject->addItem(layerName(BoardPrintLayer::Copper, side),
                               layerChoice(BoardPrintLayer::Copper, side));
    }
    for (const BoardSide side : {BoardSide::Top, BoardSide::Bottom}) {
        if (silkscreenUsed(board, side))
            m_subject->addItem(layerName(BoardPrintLayer::Silkscreen, side),
                               layerChoice(BoardPrintLayer::Silkscreen, side));
    }
    m_subject->addItem(tr("Board in 3D"), BOARD_3D);
    m_subject->addItem(BomPanel::bomTitle(), BOM);
    // What it starts on: the sheet shown, else all of them; the first layer
    // of the board; the board in three dimensions; the bill of materials.
    int start = subject == PrintSubject::Bom ? BOM : BOARD_3D;
    if (subject == PrintSubject::Schematic && !sheets.isEmpty())
        start = sheet >= 0 && sheet < sheets.size() ? sheet : sheets.size() > 1 ? ALL_SHEETS : 0;
    else if (subject == PrintSubject::Board && m_subject->count() > 1) {
        for (int i = 0; i < m_subject->count(); ++i) {
            if (choiceSubject(m_subject->itemData(i).toInt()) == PrintSubject::Board) {
                start = m_subject->itemData(i).toInt();
                break;
            }
        }
    }
    m_subject->setCurrentIndex(m_subject->findData(start));
    m_shownPage = subject == PrintSubject::Schematic ? std::max(0, sheet) : 0;

    m_mirrored = new QCheckBox(this);
    m_mirrored->setObjectName(QStringLiteral("printMirrored"));
    m_inverted = new QCheckBox(this);
    m_inverted->setObjectName(QStringLiteral("printInverted"));
    m_inverted->setChecked(defaults.inverted);
    m_centreHole = mmSizeBox(defaults.centreHole, 0, MAX_CENTRE_HOLE_MM, CENTRE_HOLE_STEP_MM, this);
    m_centreHole->setObjectName(QStringLiteral("printCentreHole"));
    m_centreHole->setSuffix(QLatin1Char(' ') + mmUnit());
    m_centreHole->setSpecialValueText(tr("None"));
    m_copies = new QSpinBox(this);
    m_copies->setObjectName(QStringLiteral("printCopies"));
    m_copies->setRange(1, MAX_COPIES);
    m_copies->setValue(defaults.copies);
    m_marks = new QCheckBox(this);
    m_marks->setObjectName(QStringLiteral("printMarks"));
    m_marks->setChecked(defaults.registrationMarks);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    QPushButton *printButton =
        buttons->addButton(tr("Print") + QStringLiteral("…"), QDialogButtonBox::AcceptRole);
    printButton->setObjectName(QStringLiteral("printToPrinter"));
    QPushButton *pdfButton = buttons->addButton(tr("Export to PDF"), QDialogButtonBox::AcceptRole);
    pdfButton->setObjectName(QStringLiteral("printToPdf"));
    (pdf ? pdfButton : printButton)->setDefault(true);
    connect(printButton, &QPushButton::clicked, this, [this] {
        m_output = Output::Printer;
        accept();
    });
    connect(pdfButton, &QPushButton::clicked, this, [this] {
        m_output = Output::Pdf;
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    m_preview = new QLabel(this);
    m_preview->setObjectName(QStringLiteral("printPreview"));
    m_preview->setAlignment(Qt::AlignCenter);
    m_preview->setMinimumSize(PREVIEW_SIZE, PREVIEW_SIZE);
    // Under the picture of one of several pages: one back, which of them,
    // one on.
    m_pageSteps = new QWidget(this);
    m_previousPage = new QToolButton(m_pageSteps);
    m_previousPage->setObjectName(QStringLiteral("printPreviousPage"));
    m_previousPage->setArrowType(Qt::LeftArrow);
    m_nextPage = new QToolButton(m_pageSteps);
    m_nextPage->setObjectName(QStringLiteral("printNextPage"));
    m_nextPage->setArrowType(Qt::RightArrow);
    m_pageShown = new QLabel(m_pageSteps);
    auto *steps = new QHBoxLayout(m_pageSteps);
    steps->setContentsMargins(0, 0, 0, 0);
    steps->addStretch();
    steps->addWidget(m_previousPage);
    steps->addWidget(m_pageShown);
    steps->addWidget(m_nextPage);
    steps->addStretch();
    // The picture keeps the page within those there are.
    const auto step = [this](int by) {
        m_shownPage = std::max(0, m_shownPage + by);
        updatePreview();
    };
    connect(m_previousPage, &QToolButton::clicked, this, [step] { step(-1); });
    connect(m_nextPage, &QToolButton::clicked, this, [step] { step(1); });

    subjectChosen();
    connect(m_subject, &QComboBox::currentIndexChanged, this, &PrintDialog::subjectChosen);
    // The picture follows every choice it shows.
    for (QCheckBox *box : {m_mirrored, m_inverted, m_marks})
        connect(box, &QCheckBox::toggled, this, &PrintDialog::updatePreview);
    connect(m_centreHole, &QDoubleSpinBox::valueChanged, this, &PrintDialog::updatePreview);

    auto *form = new QFormLayout;
    form->addRow(m_subject);
    form->addRow(capitalized(tr("mirrored")), m_mirrored);
    form->addRow(tr("Negative for photoresist"), m_inverted);
    form->addRow(tr("Centre holes"), m_centreHole);
    form->addRow(tr("Copies"), m_copies);
    form->addRow(tr("Registration marks"), m_marks);
    auto *pictureColumn = new QVBoxLayout;
    pictureColumn->addWidget(m_preview, 1);
    pictureColumn->addWidget(m_pageSteps);
    auto *row = new QHBoxLayout;
    row->addLayout(form);
    row->addLayout(pictureColumn, 1);
    auto *layout = new QVBoxLayout(this);
    layout->addLayout(row);
    layout->addWidget(buttons);
}

void PrintDialog::subjectChosen()
{
    const int choice = m_subject->currentData().toInt();
    // A layer starts mirrored or not by its side; the negative and the
    // centre holes are for the copper. The rest is for a layer alone.
    const bool layer = choiceSubject(choice) == PrintSubject::Board;
    if (layer) {
        const QSignalBlocker blocker(m_mirrored);
        m_mirrored->setChecked(printMirroredByDefault(choiceSide(choice)));
    }
    const bool copper = layer && choiceLayer(choice) == BoardPrintLayer::Copper;
    m_mirrored->setEnabled(layer);
    m_inverted->setEnabled(copper);
    m_centreHole->setEnabled(copper);
    m_copies->setEnabled(layer);
    m_marks->setEnabled(layer);
    m_pageSteps->setVisible(choice == ALL_SHEETS
                            || (choice == BOM
                                && BomPanel::previewPages(m_bomHtml, PAGE_BOM) > 1));
    if (choice == BOM)
        m_shownPage = 0;
    updatePreview();
}

void PrintDialog::updatePreview()
{
    const int choice = m_subject->currentData().toInt();
    const qreal ratio = devicePixelRatioF();
    const Design &design = m_document.design();
    switch (choiceSubject(choice)) {
    case PrintSubject::Schematic: {
        const int count = int(design.schematic.sheets.size());
        if (choice == ALL_SHEETS)
            m_shownPage = std::clamp(m_shownPage, 0, count - 1);
        const int index = choice == ALL_SHEETS ? m_shownPage : choice;
        m_pageShown->setText(tr("Sheet %1 of %2").arg(index + 1).arg(count));
        m_previousPage->setEnabled(index > 0);
        m_nextPage->setEnabled(index < count - 1);
        // As the PDF has it: the sheet on its own paper.
        const QPageLayout layout = schematicPageLayout(design.schematic.sheets.at(index));
        m_preview->setPixmap(QPixmap::fromImage(pagePicture(
            layout.fullRect(QPageLayout::Millimeter).size(), PREVIEW_SIZE, ratio,
            [this, index, &layout](QPainter &painter, double dotsPerMm) {
                paintSchematicPage(painter, m_document, index, layout, dotsPerMm);
            })));
        return;
    }
    case PrintSubject::Board3d:
        // As the PDF has it: on A4 lying.
        m_preview->setPixmap(QPixmap::fromImage(
            pagePicture(PAGE_3D, PREVIEW_SIZE, ratio, [this](QPainter &painter, double dotsPerMm) {
                paint3dPage(painter, m_document, m_fills, m_view, PAGE_3D, dotsPerMm);
            })));
        return;
    case PrintSubject::Bom: {
        const int count = BomPanel::previewPages(m_bomHtml, PAGE_BOM);
        m_shownPage = std::clamp(m_shownPage, 0, std::max(0, count - 1));
        m_pageShown->setText(tr("Page %1 of %2").arg(m_shownPage + 1).arg(count));
        m_previousPage->setEnabled(m_shownPage > 0);
        m_nextPage->setEnabled(m_shownPage < count - 1);
        m_preview->setPixmap(QPixmap::fromImage(pagePicture(
            PAGE_BOM, PREVIEW_SIZE, ratio, [this](QPainter &painter, double dotsPerMm) {
                BomPanel::paintPreviewPage(painter, m_bomHtml, PAGE_BOM, m_shownPage, dotsPerMm);
            })));
        return;
    }
    case PrintSubject::Board:
        break;
    }

    // A copy of the layer as large as fits, of the board as it is made.
    const BoardPrint print = boardPrint();
    const QRectF area = printArea(m_made);
    const QRectF copy = boardPrintCopyRect(area, print.registrationMarks);
    if (copy.isEmpty()) {
        m_preview->clear();
        return;
    }
    m_preview->setPixmap(QPixmap::fromImage(
        pagePicture(copy.size(), PREVIEW_SIZE, ratio,
                    [this, &print, &area, &copy](QPainter &painter, double dotsPerMm) {
                        painter.setRenderHint(QPainter::Antialiasing, false);
                        painter.scale(dotsPerMm, dotsPerMm);
                        placeCopy(painter, copy, print.mirrored);
                        paintBoardLayerPrint(painter, m_made.board, m_made.library, m_madeFills,
                                             print, area);
                    })));
}

BoardPrint PrintDialog::boardPrint() const
{
    const int choice = m_subject->currentData().toInt();
    BoardPrint print;
    if (choiceSubject(choice) != PrintSubject::Board)
        return print;
    print.layer = choiceLayer(choice);
    print.side = choiceSide(choice);
    print.mirrored = m_mirrored->isChecked();
    print.inverted = print.layer == BoardPrintLayer::Copper && m_inverted->isChecked();
    print.centreHole = mmSizeOf(m_centreHole);
    print.copies = m_copies->value();
    print.registrationMarks = m_marks->isChecked();
    return print;
}

PrintChoice PrintDialog::choice() const
{
    const int choice = m_subject->currentData().toInt();
    PrintChoice result;
    result.subject = choiceSubject(choice);
    if (result.subject == PrintSubject::Schematic) {
        const bool all = choice == ALL_SHEETS;
        result.fromSheet = all ? 0 : choice;
        result.toSheet = all ? int(m_document.design().schematic.sheets.size()) - 1 : choice;
    }
    result.board = boardPrint();
    return result;
}
} // namespace ppcb
