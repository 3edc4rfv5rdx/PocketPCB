#pragma once

#include "alerts.h"

#include "bom.h"

#include <QSizeF>
#include <QWidget>

class QLabel;
class QPagedPaintDevice;
class QPainter;
class QTableWidget;
class QTableWidgetItem;

namespace ppcb {

class Document;

// The bill of materials of the project (bomRows(), then the board's wire
// links, linkRows()) as a table, built anew
// after every change: designators, value, how many, footprint and comment,
// a heading line over each group of parts. The rated power most components
// have is said once below the table; another one follows the value. The
// value and the comment are typed in the table, for every component of the
// row as one step. The footprint is chosen from a menu its cell opens, for
// every component of the selected rows as one step. A double click on the designators shows
// those components. The table is written into the project's output folder
// as plain text, comma separated values or PDF.
class BomPanel : public QWidget
{
    Q_OBJECT

public:
    explicit BomPanel(Document *document, QWidget *parent = nullptr);

    // The name of the panel and of its tab.
    static QString bomTitle();

    // The table as the panel shows it, with a heading over it and the note
    // under it, in HTML: what its PDF and the print of the project hold.
    QString html() const;
    // Prints 'html' (html()) on 'device', in pages of its paper, within the
    // margins of the PDF.
    static void printHtml(QPagedPaintDevice &device, const QString &html);
    // How many pages 'html' takes on paper 'page' (mm) as the picture of a
    // page lays it out, and page 'index' of it painted onto a page of a
    // device with 'dotsPerMm' dots in a millimetre and its origin at the
    // paper's corner. Close to the print, but laid out for the screen.
    static int previewPages(const QString &html, const QSizeF &page);
    static void paintPreviewPage(QPainter &painter, const QString &html, const QSizeF &page,
                                 int index, double dotsPerMm);
    // Writes 'html' into "<project>-bom.pdf" in the output folder of
    // 'document', on A4, the file before it left as it was when that
    // fails. What to tell the user.
    static Alert writePdf(const Document &document, const QString &html);

signals:
    // The designators of a row were double clicked: these components.
    void componentsChosen(const QSet<ObjectId> &ids);

protected:
    // A press on a footprint that can be changed opens the menu of them.
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    enum Column { Designators, Value, Quantity, Footprint, Comment, ColumnCount };
    // What a line of the table shows: no row for a group heading.
    static constexpr int NO_ROW = -1;

    void refresh();
    void cellEdited(QTableWidgetItem *item);
    // True when the parts of 'row' allow another footprint than theirs.
    bool hasOtherFootprints(const BomRow &row) const;
    // Opens the menu of the footprints for the row on 'line', or for all the
    // selected rows when it is one of them.
    void showFootprintMenu(int line);
    // Gives the components of 'rows' 'footprint', as one step.
    void setFootprint(const QList<BomRow> &rows, const QString &footprint);
    // The selected rows but those of wire links and mating parts.
    QList<BomRow> selectedParts() const;
    // The row shown on 'line' of the table; null for a group heading.
    const BomRow *rowOfLine(int line) const;
    // The line below the table naming the rated power most components
    // have (commonPowerMw()); empty when none has one.
    QString powerNote() const;
    // The value of a row of wire links: the kind of wire and its length,
    // for a bare one the span between its holes and the wire to cut.
    static QString linkValue(const BomRow &row);
    // What the Value column shows for a mating part: its value, else its
    // name in the library.
    QString matingValue(const BomRow &row) const;
    // The heading and the lines as the table shows them, a group heading
    // as a line of one field (see csvOf()).
    QList<QStringList> table() const;
    void exportText();
    void exportCsv();
    void exportPdf();
    // The size of the text of a page of paper 'page' (mm) as the picture of
    // a page lays it out, in the text document's units.
    static QSizeF previewPageSize(const QSizeF &page);
    // The file "<project>-bom.<extension>" in the output folder, which is
    // made; empty, with a word below the table, for a project not saved
    // yet or a folder that cannot be made.
    QString outputFile(const QString &extension);
    // Writes 'data' there and says where, or that it could not.
    void writeOutput(const QString &extension, const QByteArray &data);
    void tell(const Alert &alert);

    Document *m_document;
    QTableWidget *m_table = nullptr;
    QLabel *m_note = nullptr;
    QLabel *m_message = nullptr;
    QList<BomRow> m_rows;
    // For each line of the table, the index of its row in 'm_rows', or
    // NO_ROW.
    QList<int> m_lineRows;
};

} // namespace ppcb
