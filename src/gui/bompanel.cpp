#include "bompanel.h"

#include "document.h"
#include "format.h"
#include "language.h"
#include "project.h"
#include "propertiespanel.h"
#include "sheetedit.h"
#include "sheeteditor.h"

#include <QApplication>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPagedPaintDevice>
#include <QPainter>
#include <QPdfWriter>
#include <QPushButton>
#include <QSaveFile>
#include <QStyle>
#include <QStyleOption>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QTextDocument>
#include <QVBoxLayout>

#include <algorithm>

namespace ppcb {

namespace {

const char FILE_SUFFIX[] = "-bom";
const char TEXT_EXTENSION[] = "txt";
const char CSV_EXTENSION[] = "csv";
const char PDF_EXTENSION[] = "pdf";
// Spreadsheets take a file starting with it for UTF-8.
const char UTF8_MARK[] = "\xEF\xBB\xBF";
// The margins of a PDF page, in millimetres.
const double PDF_MARGIN_MM = 15;
// The dots in an inch of the screen a text document is laid out for, and
// the millimetres in an inch: the units of the picture of a page.
const double SCREEN_DPI = 96;
const double MM_PER_INCH = 25.4;

// The value of a row, shown with the rated power after it when it is not
// the common one; edited without it.
class ValueItem : public QTableWidgetItem
{
public:
    QString power;

    QVariant data(int role) const override
    {
        const QVariant value = QTableWidgetItem::data(role);
        if (role != Qt::DisplayRole || power.isEmpty())
            return value;
        return value.toString() + QLatin1Char(' ') + power;
    }
};

// Of an item of the Footprint column: true when another can be chosen.
const int CHOICE_ROLE = Qt::UserRole;
// The side of the square the arrow of such an item is drawn in, in pixels.
const int ARROW_SIZE = 16;

// Draws an arrow at the right of a footprint that can be changed, as a
// drop-down list has.
class FootprintDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        QStyledItemDelegate::paint(painter, option, index);
        if (!index.data(CHOICE_ROLE).toBool())
            return;
        QStyleOption arrow;
        arrow.state = QStyle::State_Enabled;
        arrow.palette = option.palette;
        arrow.rect = QRect(option.rect.right() - ARROW_SIZE + 1,
                           option.rect.center().y() - ARROW_SIZE / 2, ARROW_SIZE, ARROW_SIZE);
        const QStyle *style = option.widget != nullptr ? option.widget->style()
                                                       : QApplication::style();
        style->drawPrimitive(QStyle::PE_IndicatorArrowDown, &arrow, painter, option.widget);
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QSize size = QStyledItemDelegate::sizeHint(option, index);
        if (index.data(CHOICE_ROLE).toBool())
            size.rwidth() += ARROW_SIZE;
        return size;
    }
};

} // namespace

BomPanel::BomPanel(Document *document, QWidget *parent)
    : QWidget(parent)
    , m_document(document)
{
    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("bomTable"));
    m_table->setColumnCount(ColumnCount);
    m_table->setHorizontalHeaderLabels({tr("Designators"), PropertiesPanel::valueTitle(),
                                        tr("Quantity"), PropertiesPanel::footprintTitle(),
                                        PropertiesPanel::commentTitle()});
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setStretchLastSection(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed
                             | QAbstractItemView::AnyKeyPressed);
    m_table->setItemDelegateForColumn(Footprint, new FootprintDelegate(m_table));
    m_table->viewport()->installEventFilter(this);

    QPushButton *textButton = new QPushButton(tr("Export TXT"), this);
    QPushButton *csvButton = new QPushButton(tr("Export CSV"), this);
    QPushButton *pdfButton = new QPushButton(tr("Export PDF"), this);
    m_note = new QLabel(this);
    m_note->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_message = new QLabel(this);
    m_message->setTextInteractionFlags(Qt::TextSelectableByMouse);

    QHBoxLayout *buttons = new QHBoxLayout;
    buttons->addWidget(textButton);
    buttons->addWidget(csvButton);
    buttons->addWidget(pdfButton);
    buttons->addWidget(m_message, 1);
    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addWidget(m_table);
    layout->addWidget(m_note);
    layout->addLayout(buttons);

    connect(textButton, &QPushButton::clicked, this, &BomPanel::exportText);
    connect(csvButton, &QPushButton::clicked, this, &BomPanel::exportCsv);
    connect(pdfButton, &QPushButton::clicked, this, &BomPanel::exportPdf);
    connect(m_table, &QTableWidget::itemChanged, this, &BomPanel::cellEdited);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int line, int column) {
        const BomRow *row = rowOfLine(line);
        // The board's wire links are on no sheet.
        if (column == Designators && row != nullptr && !row->link)
            emit componentsChosen(row->ids);
    });
    connect(m_document, &Document::designChanged, this, &BomPanel::refresh);
    refresh();
}

QString BomPanel::bomTitle()
{
    return tr("BOM");
}

void BomPanel::refresh()
{
    // The same parts stay selected, on whatever lines they come to be.
    QSet<ObjectId> selected;
    for (const BomRow &row : selectedParts())
        selected.unite(row.ids);
    m_rows = bomRows(m_document->design().schematic, m_document->design().library);
    m_rows.append(linkRows(m_document->design().board));
    m_lineRows.clear();
    for (int r = 0; r < m_rows.size(); ++r) {
        if (r == 0 || m_rows.at(r).group != m_rows.at(r - 1).group)
            m_lineRows.append(NO_ROW);
        m_lineRows.append(r);
    }
    // Filling the table is not an edit.
    const QSignalBlocker blocker(m_table);
    m_table->clearSpans();
    m_table->setRowCount(int(m_lineRows.size()));
    const int commonPower = commonPowerMw(m_document->design().schematic);
    QFont headingFont = m_table->font();
    headingFont.setBold(true);
    for (int line = 0; line < m_lineRows.size(); ++line) {
        const int r = m_lineRows.at(line);
        QStringList fields;
        if (r == NO_ROW) {
            // The heading names the group of the row below it.
            fields.append(partGroupName(m_rows.at(m_lineRows.at(line + 1)).group));
            while (fields.size() < ColumnCount)
                fields.append(QString());
            m_table->setSpan(line, 0, 1, ColumnCount);
        } else {
            const BomRow &row = m_rows.at(r);
            fields = {designatorRanges(row.designators),
                      row.link     ? linkValue(row)
                      : row.mating ? matingValue(row)
                                   : row.value,
                      QString::number(row.designators.size()),
                      row.footprint,
                      row.comment};
        }
        for (int c = 0; c < ColumnCount; ++c) {
            QTableWidgetItem *item = m_table->item(line, c);
            if (item == nullptr) {
                item = c == Value ? new ValueItem : new QTableWidgetItem;
                m_table->setItem(line, c, item);
            }
            if (c == Value) {
                const int power = r == NO_ROW ? 0 : m_rows.at(r).powerMw;
                static_cast<ValueItem *>(item)->power =
                    power != commonPower ? formatPower(power) : QString();
            }
            if (c == Footprint)
                item->setData(CHOICE_ROLE, r != NO_ROW && hasOtherFootprints(m_rows.at(r)));
            item->setText(fields.at(c));
            item->setFont(r == NO_ROW ? headingFont : m_table->font());
            Qt::ItemFlags flags = Qt::ItemIsEnabled;
            if (r != NO_ROW) {
                flags |= Qt::ItemIsSelectable;
                // A wire link has no value or comment of its own, and a
                // mating part those of its part in the library.
                if ((c == Value || c == Comment) && !m_rows.at(r).link && !m_rows.at(r).mating)
                    flags |= Qt::ItemIsEditable;
            }
            item->setFlags(flags);
            item->setTextAlignment(r != NO_ROW && c == Quantity
                                       ? Qt::AlignRight | Qt::AlignVCenter
                                       : Qt::AlignLeft | Qt::AlignVCenter);
        }
    }
    m_table->clearSelection();
    for (int line = 0; line < m_lineRows.size(); ++line) {
        const BomRow *row = rowOfLine(line);
        // A row that other parts have joined is not selected: the next
        // change would go to them too.
        if (row != nullptr && !row->link && !row->mating && selected.contains(row->ids))
            m_table->selectionModel()->select(m_table->model()->index(line, 0),
                                              QItemSelectionModel::Select
                                                  | QItemSelectionModel::Rows);
    }
    m_note->setText(powerNote());
    m_note->setVisible(!m_note->text().isEmpty());
}

QString BomPanel::linkValue(const BomRow &row)
{
    if (!row.insulated)
        return tr("Bare wire") + QStringLiteral(", ")
               + tr("span %1").arg(formatMmShortUnit(row.length)) + QStringLiteral(", ")
               + tr("cut %1").arg(formatMmShortUnit(bareLinkLength(row.length)));
    return tr("Insulated wire") + QLatin1Char(' ') + formatMmShortUnit(row.length);
}

QString BomPanel::matingValue(const BomRow &row) const
{
    if (!row.value.isEmpty())
        return row.value;
    const Part *part = m_document->design().library.findPart(row.part);
    return part != nullptr ? part->displayName(nameLanguages(), row.part) : row.part;
}

QString BomPanel::powerNote() const
{
    const int common = commonPowerMw(m_document->design().schematic);
    if (common <= 0)
        return QString();
    return tr("Resistor power unless stated") + QStringLiteral(": ") + formatPower(common);
}

const BomRow *BomPanel::rowOfLine(int line) const
{
    if (line < 0 || line >= m_lineRows.size() || m_lineRows.at(line) == NO_ROW)
        return nullptr;
    return &m_rows.at(m_lineRows.at(line));
}

void BomPanel::cellEdited(QTableWidgetItem *item)
{
    const BomRow *shown = rowOfLine(item->row());
    if (shown == nullptr || shown->link || shown->mating
        || (item->column() != Value && item->column() != Comment))
        return;
    // A copy: the change below builds the rows anew.
    const BomRow row = *shown;
    // Without the power the value is shown with.
    const QString text = item->data(Qt::EditRole).toString();
    Design design = m_document->design();
    for (Sheet &sheet : design.schematic.sheets) {
        sheet = item->column() == Value ? withComponentValue(sheet, row.ids, text)
                                        : withComponentComment(sheet, row.ids, text);
    }
    const SheetEditor::Action action =
        item->column() == Value ? SheetEditor::Action::Value : SheetEditor::Action::Comment;
    const QString name = SheetEditor::actionName(action) + QLatin1Char(' ')
                         + designatorRanges(row.designators);
    // No page: undoing it leaves this tab shown.
    m_document->change(name, design, -1, row.ids);
    // Nothing changed: the table shows the row again as it is.
    refresh();
}

QList<BomRow> BomPanel::selectedParts() const
{
    QList<BomRow> rows;
    for (const QModelIndex &index : m_table->selectionModel()->selectedRows()) {
        const BomRow *row = rowOfLine(index.row());
        if (row != nullptr && !row->link && !row->mating)
            rows.append(*row);
    }
    return rows;
}

bool BomPanel::hasOtherFootprints(const BomRow &row) const
{
    const QStringList allowed = commonFootprints({row}, m_document->design().library);
    return allowed.size() > 1 || (allowed.size() == 1 && allowed.first() != row.footprint);
}

bool BomPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_table->viewport()
        && (event->type() == QEvent::MouseButtonPress
            || event->type() == QEvent::MouseButtonDblClick)) {
        const QMouseEvent *mouse = static_cast<QMouseEvent *>(event);
        const QTableWidgetItem *item = m_table->itemAt(mouse->position().toPoint());
        // With Ctrl or Shift the press selects rows, as on any other cell.
        if (mouse->button() == Qt::LeftButton && mouse->modifiers() == Qt::NoModifier
            && item != nullptr && item->column() == Footprint
            && item->data(CHOICE_ROLE).toBool()) {
            showFootprintMenu(item->row());
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void BomPanel::showFootprintMenu(int line)
{
    const BomRow *pressed = rowOfLine(line);
    if (pressed == nullptr)
        return;
    const QPoint at = m_table->viewport()->mapToGlobal(
        m_table->visualRect(m_table->model()->index(line, Footprint)).bottomLeft());
    // Copies: a value still being typed is set when the table takes the
    // focus, which builds the rows anew.
    QList<BomRow> rows{*pressed};
    if (m_table->selectionModel()->isRowSelected(line, QModelIndex()))
        rows = selectedParts();
    else
        m_table->selectRow(line);
    m_table->setFocus();

    QMenu *menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("bomFootprintMenu"));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    // A press beside the menu only closes it, as with a drop-down list.
    menu->setAttribute(Qt::WA_NoMouseReplay);
    const QStringList footprints = commonFootprints(rows, m_document->design().library);
    for (const QString &footprint : footprints) {
        QAction *action = menu->addAction(footprint);
        action->setCheckable(true);
        action->setChecked(std::all_of(rows.cbegin(), rows.cend(), [&footprint](const BomRow &row) {
            return row.footprint == footprint;
        }));
        connect(action, &QAction::triggered, this,
                [this, rows, footprint] { setFootprint(rows, footprint); });
    }
    if (footprints.isEmpty())
        menu->addAction(tr("The selected parts have no footprint in common"))->setEnabled(false);
    menu->popup(at);
}

void BomPanel::setFootprint(const QList<BomRow> &rows, const QString &footprint)
{
    QSet<ObjectId> ids;
    QStringList designators;
    for (const BomRow &row : rows) {
        ids.unite(row.ids);
        designators.append(row.designators);
    }
    // Units of one part may be in rows of their own, by their comments.
    designators.removeDuplicates();
    std::sort(designators.begin(), designators.end(), designatorLess);
    Design design = m_document->design();
    const QSet<ObjectId> all = withUnitSiblings(design.schematic, design.library, ids);
    for (Sheet &sheet : design.schematic.sheets)
        sheet = withComponentFootprint(sheet, all, footprint);
    // No page: undoing it leaves this tab shown.
    m_document->change(SheetEditor::actionName(SheetEditor::Action::Footprint) + QLatin1Char(' ')
                           + designatorRanges(designators),
                       design, -1, all);
}

QList<QStringList> BomPanel::table() const
{
    QList<QStringList> rows;
    QStringList heading;
    for (int c = 0; c < ColumnCount; ++c)
        heading.append(m_table->horizontalHeaderItem(c)->text());
    rows.append(heading);
    for (int line = 0; line < m_table->rowCount(); ++line) {
        QStringList fields;
        const int columns = rowOfLine(line) == nullptr ? 1 : ColumnCount;
        for (int c = 0; c < columns; ++c)
            fields.append(m_table->item(line, c)->text());
        rows.append(fields);
    }
    return rows;
}

QString BomPanel::outputFile(const QString &extension)
{
    QString problem;
    const QString path = projectOutputFile(*m_document,
                                           QLatin1String(FILE_SUFFIX), extension, problem);
    if (path.isEmpty())
        tell(Alert::error(problem));
    return path;
}

void BomPanel::writeOutput(const QString &extension, const QByteArray &data)
{
    const QString path = outputFile(extension);
    if (path.isEmpty())
        return;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) < 0 || !file.commit()) {
        tell(Alert::error(cannotWriteMessage(path)));
        return;
    }
    tell(Alert::info(writtenMessage(path)));
}

void BomPanel::exportText()
{
    QString text = plainTextOf(table());
    if (!powerNote().isEmpty())
        text += QLatin1Char('\n') + powerNote() + QLatin1Char('\n');
    writeOutput(QLatin1String(TEXT_EXTENSION), text.toUtf8());
}

void BomPanel::exportCsv()
{
    QList<QStringList> rows = table();
    if (!powerNote().isEmpty())
        rows << QStringList() << QStringList(powerNote());
    writeOutput(QLatin1String(CSV_EXTENSION), QByteArray(UTF8_MARK) + csvOf(rows).toUtf8());
}

QString BomPanel::html() const
{
    const QList<QStringList> rows = table();
    QString html = QStringLiteral("<h3>") + bomTitle().toHtmlEscaped() + QStringLiteral(": ")
                   + QFileInfo(m_document->projectPath()).completeBaseName().toHtmlEscaped()
                   + QStringLiteral("</h3><table border=\"1\" cellspacing=\"0\" cellpadding=\"3\">");
    for (int r = 0; r < rows.size(); ++r) {
        html += QStringLiteral("<tr>");
        if (r > 0 && rows.at(r).size() == 1) {
            // A group heading across the table.
            html += QStringLiteral("<td colspan=\"%1\"><b>").arg(ColumnCount)
                    + rows.at(r).first().toHtmlEscaped() + QStringLiteral("</b></td>");
        } else {
            const QString cell = r == 0 ? QStringLiteral("th") : QStringLiteral("td");
            for (const QString &field : rows.at(r))
                html += QLatin1Char('<') + cell + QLatin1Char('>') + field.toHtmlEscaped()
                        + QStringLiteral("</") + cell + QLatin1Char('>');
        }
        html += QStringLiteral("</tr>");
    }
    html += QStringLiteral("</table>");
    if (!powerNote().isEmpty())
        html += QStringLiteral("<p>") + powerNote().toHtmlEscaped() + QStringLiteral("</p>");
    return html;
}

void BomPanel::printHtml(QPagedPaintDevice &device, const QString &html)
{
    device.setPageMargins(QMarginsF(PDF_MARGIN_MM, PDF_MARGIN_MM, PDF_MARGIN_MM, PDF_MARGIN_MM),
                          QPageLayout::Millimeter);
    QTextDocument text;
    text.setHtml(html);
    text.print(&device);
}

int BomPanel::previewPages(const QString &html, const QSizeF &page)
{
    QTextDocument text;
    text.setHtml(html);
    text.setPageSize(previewPageSize(page));
    return text.pageCount();
}

void BomPanel::paintPreviewPage(QPainter &painter, const QString &html, const QSizeF &page,
                                int index, double dotsPerMm)
{
    QTextDocument text;
    text.setHtml(html);
    const QSizeF size = previewPageSize(page);
    text.setPageSize(size);
    // The document's units are pixels of the screen: so many in a millimetre.
    const double unitsPerMm = size.width() / (page.width() - 2 * PDF_MARGIN_MM);
    painter.save();
    painter.scale(dotsPerMm / unitsPerMm, dotsPerMm / unitsPerMm);
    painter.translate(PDF_MARGIN_MM * unitsPerMm,
                      PDF_MARGIN_MM * unitsPerMm - index * size.height());
    text.drawContents(&painter, QRectF(QPointF(0, index * size.height()), size));
    painter.restore();
}

QSizeF BomPanel::previewPageSize(const QSizeF &page)
{
    const double unitsPerMm = SCREEN_DPI / MM_PER_INCH;
    return QSizeF((page.width() - 2 * PDF_MARGIN_MM) * unitsPerMm,
                  (page.height() - 2 * PDF_MARGIN_MM) * unitsPerMm);
}

Alert BomPanel::writePdf(const Document &document, const QString &html)
{
    QString problem;
    const QString path = projectOutputFile(document, QLatin1String(FILE_SUFFIX),
                                           QLatin1String(PDF_EXTENSION), problem);
    if (path.isEmpty())
        return Alert::error(problem);
    // Into a file beside it, put in its place only when all is written: a
    // failure leaves the one written before as it was.
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return Alert::error(cannotWriteMessage(path));
    {
        QPdfWriter writer(&file);
        writer.setPageSize(QPageSize(QPageSize::A4));
        writer.setTitle(bomTitle());
        printHtml(writer, html);
    }
    // Nothing written: the printing could not paint on it.
    if (file.size() == 0) {
        file.cancelWriting();
        return Alert::error(cannotWriteMessage(path));
    }
    if (!file.commit())
        return Alert::error(cannotWriteMessage(path));
    return Alert::info(writtenMessage(path));
}

void BomPanel::exportPdf()
{
    tell(writePdf(*m_document, html()));
}

void BomPanel::tell(const Alert &alert)
{
    Alerts::show(this, alert,
                 [this](const Alert &told) { Alerts::showInLabel(m_message, told); });
}

} // namespace ppcb
