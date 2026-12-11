#pragma once

#include "alerts.h"

#include <QString>

class QPageLayout;
class QPainter;
class QPrinter;

namespace ppcb {

class Document;
struct Sheet;

// The schematic on paper and in a PDF: black on white, a sheet on a page,
// with its frame and title block, without the selection or the marks of the
// rules check.

// The names of the two commands, for their menu items, buttons and dialogs.
QString printSchematicTitle();
QString exportSchematicPdfTitle();

// The page sheet 'sheet' is laid out for: its paper, upright or lying.
QPageLayout schematicPageLayout(const Sheet &sheet);

// Sheet 'index' of 'document' drawn on the page of 'layout', whose device
// has 'dotsPerMm' dots in a millimetre and its origin at the paper's
// corner: the sheet turned and sized to fit the page.
void paintSchematicPage(QPainter &painter, const Document &document, int index,
                        const QPageLayout &layout, double dotsPerMm);

// Prints the sheets 'from' to 'to' of 'document' (indices, both in range)
// on 'printer' as the dialog set it up, on upright pages of its paper
// whatever way it was asked to lay them, each sheet turned and sized to
// fit. False when the printer cannot be printed on.
bool printSheets(QPrinter &printer, const Document &document, int from, int to);

// Writes the sheets 'from' to 'to' into "<project>-schematic.pdf" in the
// project's output folder, each on a page of its own paper, 1:1; one sheet
// of several into "<project>-sheet2-<its title>.pdf" ("-sheet2.pdf" with
// no title; "-sheet02" with ten sheets or more). What to tell the user: an
// error when it is not written.
Alert writeSchematicPdf(const Document &document, int from, int to);

} // namespace ppcb
