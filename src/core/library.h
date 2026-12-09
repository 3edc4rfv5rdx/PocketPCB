#pragma once

#include "footprint.h"
#include "part.h"
#include "symbol.h"
#include "zipfile.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QList>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>

namespace ppcb {

// The folders of a library — the built-in one, the user's or a project's —
// and the extension of its files. A symbol, footprint or part is known by the name of its file
// without the extension ("symbols/resistor.json" is the symbol "resistor").
extern const char LIBRARY_SYMBOLS_FOLDER[];
extern const char LIBRARY_FOOTPRINTS_FOLDER[];
extern const char LIBRARY_PARTS_FOLDER[];
extern const char LIBRARY_FILE_EXT[];

// Whether 'name' may name a library item, which is the name of its file:
// Latin letters, digits and the signs . _ + -, a letter or a digit first.
bool isLibraryItemName(const QString &name);

// What a library file holds.
enum class LibraryKind { Symbol, Footprint, Part };

// The content of one library folder, by name. A project keeps one of its
// own (Design::library): what it uses, copied in so that it does not change
// when the user's library does; it may hold items nothing uses any more.
struct Library
{
    QMap<QString, Symbol> symbols;
    QMap<QString, Footprint> footprints;
    QMap<QString, Part> parts;

    // Null when the library lacks it. The pointers last until the library
    // is changed.
    const Part *findPart(const QString &name) const;
    const Footprint *findFootprint(const QString &name) const;
    const Symbol *findSymbol(const QString &name) const;
    // The symbol of unit 'unit' of the part 'partName' (Part::units), the
    // first by default; null when the library lacks either, or the part
    // has no such unit.
    const Symbol *findSymbolOfPart(const QString &partName, int unit = 0) const;
};

bool operator==(const Library &a, const Library &b);
inline bool operator!=(const Library &a, const Library &b) { return !(a == b); }

// A library imported from an archive, as libraryimport.h keeps it: what
// its about.json says and what its folder holds.
struct ImportedLibrary
{
    // The name the user gave it ("atmega"): of its folder and of the suffix
    // of its renamed items, and shown in the library panel.
    QString name;
    // The name of the archive it came from.
    QString source;
    QDateTime imported;
    // "dip8 → dip8.atmega" for each item given the suffix.
    QStringList renamed;
    // What its folder holds.
    Library items;
};

bool operator==(const ImportedLibrary &a, const ImportedLibrary &b);
inline bool operator!=(const ImportedLibrary &a, const ImportedLibrary &b) { return !(a == b); }

// The built-in library, the imported ones over it (libraryimport.h), the
// newest on top, and the user's over them all: a file of the user's
// replaces one of the same kind and name below it.
struct MergedLibrary
{
    Library items;
    // The built-in library with the user's over it alone, the imported
    // ones left out: what the library panel lists before them.
    Library ownAndBuiltIn;
    // The names the user's library replaces, by kind.
    QSet<QString> replacedSymbols;
    QSet<QString> replacedFootprints;
    QSet<QString> replacedParts;
    // The imported libraries, the newest first.
    QList<ImportedLibrary> imports;
};

// 'imports' the newest first, as LibraryImports::read() gives them.
MergedLibrary mergeLibraries(const Library &builtIn, const QList<ImportedLibrary> &imports,
                             const Library &user);

// The files of a library folder: '<folder>/symbols/<name>.json' and so on.
// A project's library has the format of the user's, so files can be copied
// between them by hand.
class LibraryFolder
{
    Q_DECLARE_TR_FUNCTIONS(ppcb::LibraryFolder)

public:
    // Reads every library file in the folder; a missing folder is an empty
    // library. A file that cannot be read, or holds something else than its
    // folder is for, is left out, and a message for the user about it goes
    // into 'problems'.
    static Library read(const QString &folder, QStringList &problems);
    // The file of the item 'name' kept in 'subfolder' (LIBRARY_PARTS_FOLDER
    // and so on) of the library folder 'folder'.
    static QString itemPath(const QString &folder, const char *subfolder, const QString &name);
    // The subfolder of items of 'kind'.
    static const char *subfolder(LibraryKind kind);
    // The library files of the folder 'folder', as they go into an archive:
    // each named '<prefix>/<subfolder>/<name>.json', the symbols first,
    // then the footprints and the parts, each in the order of their names.
    // False, with a message for the user in 'error', when one cannot be
    // read.
    static bool archiveFiles(const QString &folder, const QString &prefix,
                             QList<OutputFile> &files, QString &error);
    // Writes the items of 'library' that differ from those in 'saved', all
    // of them when 'everything', and those whose file is missing, making the
    // folders they need inside the folder that holds 'folder', which must be
    // there: it is the project's.
    // Every item written is put into 'saved'. No file is ever removed. On
    // failure returns false with a message for the user in 'error'.
    static bool write(const QString &folder, const Library &library, Library &saved,
                      bool everything, QString &error);
};

} // namespace ppcb
