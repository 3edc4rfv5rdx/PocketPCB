#include "schematicprint.h"

#include "document.h"
#include "format.h"
#include "paint.h"
#include "sheetedit.h"

#include <QCoreApplication>
#include <QPageLayout>
#include <QPainter>
#include <QPdfWriter>
#include <QPrinter>
#include <QSaveFile>

namespace ppcb {

namespace {

const char FILE_SUFFIX[] = "-schematic";
const char SHEET_SUFFIX[] = "-sheet";
const char PDF_EXTENSION[] = "pdf";
const double MM_PER_INCH = 25.4;

} // namespace

QPageLayout schematicPageLayout(const Sheet &sheet)
{
    const QPageSize size(sheet.paper == PaperSize::A3 ? QPageSize::A3 : QPageSize::A4);
    return QPageLayout(size, sheet.portrait ? QPageLayout::Portrait : QPageLayout::Landscape,
                       QMarginsF());
}

void paintSchematicPage(QPainter &painter, const Document &document, int index,
                        const QPageLayout &layout, double dotsPerMm)
{
    const Design &design = document.design();
    const Sheet &sheet = design.schematic.sheets.at(index);
    const QSizeF page = layout.fullRect(QPageLayout::Millimeter).size();
    painter.save();
    painter.setTransform(paperOnPage(paperRect(sheet), page)
                         * QTransform::fromScale(dotsPerMm, dotsPerMm));
    const MonochromeInk ink;
    paintSheet(painter, design.schematic, design.library, index, document.titleBlockShown(),
               componentShown(design.project, design.schematic, design.library));
    painter.restore();
}

QString printSchematicTitle()
{
    return QCoreApplication::translate("ppcb::SchematicPrint", "Print schematic");
}

QString exportSchematicPdfTitle()
{
    return QCoreApplication::translate("ppcb::SchematicPrint", "Export schematic to PDF");
}

bool printSheets(QPrinter &printer, const Document &document, int from, int to)
{
    // Upright pages whatever the dialog says: a driver may print a page
    // asked to lie as an upright one without turning it, cutting its sides
    // off. A sheet that lies is turned on the page here instead.
    printer.setFullPage(true);
    printer.setPageOrientation(QPageLayout::Portrait);
    const QPageLayout layout = printer.pageLayout();
    QPainter painter;
    if (!painter.begin(&printer))
        return false;
    for (int index = from; index <= to; ++index) {
        if (index > from && !printer.newPage())
            return false;
        paintSchematicPage(painter, document, index, layout, printer.resolution() / MM_PER_INCH);
    }
    return painter.end();
}

Alert writeSchematicPdf(const Document &document, int from, int to)
{
    const QList<Sheet> &sheets = document.design().schematic.sheets;
    // One sheet of several is named after its number and title, so that it
    // does not take the place of the PDF of them all.
    QString suffix = QLatin1String(FILE_SUFFIX);
    if (from == to && sheets.size() > 1) {
        const int digits = int(QString::number(sheets.size()).size());
        suffix = QLatin1String(SHEET_SUFFIX)
                 + QStringLiteral("%1").arg(from + 1, digits, 10, QLatin1Char('0'));
        const QString title = sheets.at(from).title.trimmed();
        if (!title.isEmpty())
            suffix += QLatin1Char('-') + fileNamePart(title);
    }
    QString problem;
    const QString path =
        projectOutputFile(document, suffix, QLatin1String(PDF_EXTENSION), problem);
    if (path.isEmpty())
        return Alert::error(problem);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return Alert::error(cannotWriteMessage(path));
    {
        QPdfWriter writer(&file);
        writer.setTitle(projectName(document.projectPath()));
        writer.setCreator(QCoreApplication::applicationName());
        QPageLayout layout = schematicPageLayout(sheets.at(from));
        writer.setPageLayout(layout);
        QPainter painter;
        if (!painter.begin(&writer))
            return Alert::error(cannotWriteMessage(path));
        for (int index = from; index <= to; ++index) {
            if (index > from) {
                // Each page has the paper of its sheet.
                layout = schematicPageLayout(sheets.at(index));
                writer.setPageLayout(layout);
                if (!writer.newPage())
                    return Alert::error(cannotWriteMessage(path));
            }
            paintSchematicPage(painter, document, index, layout,
                               writer.resolution() / MM_PER_INCH);
        }
        if (!painter.end())
            return Alert::error(cannotWriteMessage(path));
    }
    if (!file.commit())
        return Alert::error(cannotWriteMessage(path));
    return Alert::info(writtenMessage(path));
}

} // namespace ppcb
