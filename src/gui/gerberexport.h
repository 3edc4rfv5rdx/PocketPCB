#pragma once

#include <QDate>
#include <QString>

class QWidget;

namespace ppcb {

class Document;
struct Design;

// The name of the command that writes the factory's files, for its menu
// item.
QString exportGerberTitle();

// The name of the archive for the factory:
// "<project>-rev<revision>-<yyyymmdd>-gerber.zip", the revision of the title block left out when empty, its characters
// other than letters, digits, '.', '-' and '_' made '_'.
QString gerberArchiveName(const QString &project, const QString &revision, const QDate &date);

// What keeps the board's files from being made, to tell the user; empty
// when nothing does.
QString gerberExportProblem(const Design &design);

// What DRC finds that the factory would make as it is: the count of its
// errors, of the parts off the board (left out of the files) and of the
// connections still to lay, a line each for those that are not none;
// empty when the board is clean of them.
QString gerberExportDoubts(const Design &design);

// Tells 'doubts' (gerberExportDoubts()) and asks whether to make the files
// all the same, No chosen first. True when there are none to tell, or the
// boxes are off (tests).
bool askGerberDoubts(QWidget *parent, const QString &doubts);

// Asks which revision the files are made for, starting with 'revision';
// 'revision' is what was typed, trimmed. False when cancelled.
bool askGerberRevision(QWidget *parent, QString &revision);

// Writes the board's Gerber and drill files (gerberFiles()) into one
// archive in the project's output folder (gerberArchiveName(), today), and
// nowhere else: no folder of loose files to outlive the board they were of. False when they could not
// be written; 'message' says what to tell the user either way.
bool exportGerber(const Document &document, QString &message);

} // namespace ppcb
