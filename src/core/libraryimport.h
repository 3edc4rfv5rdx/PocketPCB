#pragma once

#include "library.h"

#include <QCoreApplication>
#include <QList>
#include <QString>
#include <QStringList>

namespace ppcb {

// A library imported from an archive (an export of someone's library) is
// kept apart from the user's own: in a folder of its own beside the user's
// library folder, named after the name the user gives it ("atmega" in
// "<user folder>.imp.atmega"), with the three folders of a library and a
// description, about.json. It is read only; the program
// looks for an item in the user's library first, then in the imported
// ones, the newest first, then in the built-in one.
//
// Names stay unique across them: an item of the archive whose name some
// library already has with another content is given the import's name as
// a suffix (".atmega") when it is imported, and the parts of the archive
// listing it follow. So the name of an import is Latin as the names of
// items are (isLibraryItemName()).

// The file of the description in the folder of an imported library.
extern const char IMPORT_ABOUT_FILE[];

// The suffix of the items of the import 'name' given a new name: ".atmega".
QString importSuffix(const QString &name);

// The library files an archive holds, by the last two parts of their names
// ("<anything>/footprints/dip8.json"); other files are passed over. A file
// that cannot be read, holds something else than its folder is for, or has
// a name a library item cannot have, is left out with a message for the
// user in 'problems', as is a second file of one kind and name. False, with
// a message in 'error', when 'archive' is not a zip archive at all.
bool libraryInArchive(const QByteArray &archive, Library &library, QStringList &problems,
                      QString &error);

// 'imported' made ready to sit beside 'existing' (every library the program
// reads now, merged): an item 'existing' has under its name with another
// content gets 'suffix', and the parts of 'imported' listing it (as a
// symbol, a footprint or the part they mate with) are changed to match.
// "old → new" for each goes into 'renamed'.
Library importedNamesFixed(const Library &imported, const Library &existing,
                           const QString &suffix, QStringList &renamed);

// A message for the user for each symbol, footprint or mating part a part
// of 'imported' lists that neither 'imported' nor 'existing' has.
QStringList missingInImport(const Library &imported, const Library &existing);

// The folders of imported libraries beside the user's library folder
// 'userFolder'.
class LibraryImports
{
    Q_DECLARE_TR_FUNCTIONS(ppcb::LibraryImports)

public:
    // The folder of the import 'name': "<userFolder>.imp.atmega".
    static QString folder(const QString &userFolder, const QString &name);
    // The names of the imports there, by their folders.
    static QStringList names(const QString &userFolder);
    // Every import there, the newest first by the date in its about.json,
    // those without one last. Files that cannot be read go into 'problems'
    // as for LibraryFolder::read(); an import whose about.json cannot be
    // read is still used.
    static QList<ImportedLibrary> read(const QString &userFolder, QStringList &problems);
    // Writes 'library' into its folder, which must not be there yet. On
    // failure the folder is removed again and false returned, with a
    // message for the user in 'error'.
    static bool write(const QString &userFolder, const ImportedLibrary &library, QString &error);
    // Removes the folder of the import 'name' with everything in it. False,
    // with a message for the user in 'error', when it cannot.
    static bool remove(const QString &userFolder, const QString &name, QString &error);
};

} // namespace ppcb
