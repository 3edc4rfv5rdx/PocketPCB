#pragma once

#include "alerts.h"

#include "boardprint.h"
#include "isometric.h"
#include "zonefill.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPagedPaintDevice;
class QSpinBox;
class QToolButton;

namespace ppcb {

class Document;
struct Design;

// The names of the command that prints the board, for its menu item, its
// button and its dialog, and of the button that writes the PDF instead.
QString printBoardTitle();
QString exportBoardPdfTitle();

// What the print of a project is of: sheets of the schematic, a layer of
// the board 1:1, the board in three dimensions, or the bill of materials.
enum class PrintSubject { Schematic, Board, Board3d, Bom };

// What is printed, as PrintDialog was left.
struct PrintChoice
{
    PrintSubject subject = PrintSubject::Board;
    // The sheets, indices, both in range: for the schematic.
    int fromSheet = 0;
    int toSheet = 0;
    // The layer and how: for the board.
    BoardPrint board;
};

// Asks what to print of 'document' (PrintDialog), starting on 'subject':
// sheet 'sheet' of the schematic (-1 for none shown), a layer of the board,
// the board in three dimensions as 'view' sees it, or the bill of
// materials 'bomHtml' (BomPanel::html()); 'pdf' makes Export to PDF the
// button Enter presses. Then prints it on the printer chosen, or writes it
// into the project's output folder:
// - the sheets as printSheets() and writeSchematicPdf() do;
// - a layer 1:1 into "<project>-copper-top.pdf" (-copper-bottom,
//   -silkscreen-top, -silkscreen-bottom), on A4 or, for a larger board, A3;
// - the board in three dimensions in colour, as large as fits the page, into
//   "<project>-3d.pdf" on A4 lying;
// - the bill of materials as BomPanel::printHtml() and writePdf() do.
// What to tell the user: an error when it is not done, a warning when a copy
// of a layer does not fit on the paper; none when cancelled.
Alert printProject(QWidget *parent, const Document &document, PrintSubject subject, int sheet,
                   const BoardView &view, const QString &bomHtml, bool pdf);

// Paints the copies 'print' asks for on 'device', a page of paper 'page'
// (millimetres, upright) at a time, 1:1 at 'dotsPerMm', each page with the
// caption and the scale ruler. False when the device cannot be painted on.
// 'fits' is set to whether a copy fits on the paper (BoardPrintLayout).
bool paintBoardPages(QPagedPaintDevice &device, const QSizeF &page, double dotsPerMm,
                     const Document &document, const BoardPrint &print, bool &fits);

// The choices of a print of the project: what (each sheet of the
// schematic, all of them, the copper of a side of the board that has it,
// the silkscreen of a side with something on it, the board in three
// dimensions, the bill of materials); for a layer of the board mirrored, the negative and the
// centre holes (for the copper), the copies and the registration marks;
// then Print or Export to PDF. Beside them a picture of a page or a copy as
// it will be printed, following the choices; for all the sheets and for a
// bill of materials of several pages, one page at a time, with buttons to
// go through them.
class PrintDialog : public QDialog
{
    Q_OBJECT

public:
    enum class Output { Printer, Pdf };

    PrintDialog(const Document &document, PrintSubject subject, int sheet,
                const BoardView &view, const QString &bomHtml, bool pdf,
                QWidget *parent = nullptr);

    PrintChoice choice() const;
    // What the dialog was closed with, when accepted.
    Output output() const { return m_output; }

private:
    // The board's choices on or off, and the buttons through the pages
    // shown or not, for what is chosen.
    void subjectChosen();
    // Draws the picture again.
    void updatePreview();
    BoardPrint boardPrint() const;

    const Document &m_document;
    const BoardView m_view;
    const QString m_bomHtml;
    // The fills of its copper areas, made once for the preview in 3D.
    const QList<ZoneFill> m_fills;
    // The design with its board as it is made (designAsMade()), and its
    // fills, for the choices of layers and the preview of a copy.
    const Design m_made;
    const QList<ZoneFill> m_madeFills;
    // The page the picture shows while all the sheets, or the bill of
    // materials, are chosen.
    int m_shownPage = 0;
    QLabel *m_preview = nullptr;
    QComboBox *m_subject = nullptr;
    QCheckBox *m_mirrored = nullptr;
    QCheckBox *m_inverted = nullptr;
    QDoubleSpinBox *m_centreHole = nullptr;
    QSpinBox *m_copies = nullptr;
    QCheckBox *m_marks = nullptr;
    QWidget *m_pageSteps = nullptr;
    QToolButton *m_previousPage = nullptr;
    QToolButton *m_nextPage = nullptr;
    QLabel *m_pageShown = nullptr;
    Output m_output = Output::Printer;
};

} // namespace ppcb
