#include "libraryimport.h"

#include "jsonio.h"
#include "libraryfile.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace ppcb {

const char IMPORT_ABOUT_FILE[] = "about.json";

namespace {

// What stands between the user's library folder and the name of an
// import ("library.imp.atmega").
const char IMPORT_FOLDER_MARK[] = ".imp.";

const char KEY_SOURCE[] = "source";
const char KEY_IMPORTED[] = "imported";
const char KEY_SYMBOLS[] = "symbols";
const char KEY_FOOTPRINTS[] = "footprints";
const char KEY_PARTS[] = "parts";
const char KEY_RENAMED[] = "renamed";
// Between the old and the new name in "renamed"; UTF-8.
const char RENAMED_ARROW[] = " → ";

// 'name' with 'suffix', once more for each time the result is taken: by
// an item of 'existing' or 'imported', or as a new name in 'given'.
template <typename Item>
QString freeName(const QString &name, const QString &suffix, const QMap<QString, Item> &existing,
                 const QMap<QString, Item> &imported, const QSet<QString> &given)
{
    QString result = name + suffix;
    while (existing.contains(result) || imported.contains(result) || given.contains(result))
        result += suffix;
    return result;
}

// The new names of the items of 'imported' that 'existing' has under the
// same name with another content.
template <typename Item>
QMap<QString, QString> clashingNames(const QMap<QString, Item> &imported,
                                     const QMap<QString, Item> &existing, const QString &suffix)
{
    QMap<QString, QString> names;
    // The new names chosen so far: no two items get one.
    QSet<QString> given;
    for (auto it = imported.constBegin(); it != imported.constEnd(); ++it) {
        const auto there = existing.constFind(it.key());
        if (there != existing.constEnd() && *there != it.value()) {
            const QString name = freeName(it.key(), suffix, existing, imported, given);
            given.insert(name);
            names.insert(it.key(), name);
        }
    }
    return names;
}

template <typename Item>
QMap<QString, Item> renamedItems(const QMap<QString, Item> &items,
                                 const QMap<QString, QString> &names)
{
    QMap<QString, Item> result;
    for (auto it = items.constBegin(); it != items.constEnd(); ++it)
        result.insert(names.value(it.key(), it.key()), it.value());
    return result;
}

void noteRenamed(const QMap<QString, QString> &names, QStringList &renamed)
{
    for (auto it = names.constBegin(); it != names.constEnd(); ++it)
        renamed.append(it.key() + QString::fromUtf8(RENAMED_ARROW) + it.value());
}

QString renamedTo(const QString &name, const QMap<QString, QString> &names)
{
    return names.value(name, name);
}

// 'part' listing its symbols, footprints and mating part by their new names.
Part partFollowing(const Part &part, const QMap<QString, QString> &symbols,
                   const QMap<QString, QString> &footprints, const QMap<QString, QString> &parts)
{
    Part result = part;
    result.symbol = renamedTo(result.symbol, symbols);
    for (QString &unit : result.units)
        unit = renamedTo(unit, symbols);
    for (QString &footprint : result.footprints)
        footprint = renamedTo(footprint, footprints);
    result.mating = renamedTo(result.mating, parts);
    return result;
}

// The folder that holds the user's library folder, and the start of the
// names of the import folders in it.
QString importFolderStart(const QString &userFolder)
{
    return QFileInfo(QDir::cleanPath(userFolder)).fileName() + QLatin1String(IMPORT_FOLDER_MARK);
}

QDir importParent(const QString &userFolder)
{
    return QFileInfo(QDir::cleanPath(userFolder)).dir();
}

QJsonObject aboutToJson(const ImportedLibrary &library)
{
    QJsonObject root;
    writeHeader(root, FILE_TYPE_LIBRARY_IMPORT);
    root.insert(QLatin1String(KEY_SOURCE), library.source);
    root.insert(QLatin1String(KEY_IMPORTED), library.imported.toString(Qt::ISODate));
    // For people reading the file; never read back.
    root.insert(QLatin1String(KEY_SYMBOLS), int(library.items.symbols.size()));
    root.insert(QLatin1String(KEY_FOOTPRINTS), int(library.items.footprints.size()));
    root.insert(QLatin1String(KEY_PARTS), int(library.items.parts.size()));
    root.insert(QLatin1String(KEY_RENAMED), QJsonArray::fromStringList(library.renamed));
    return root;
}

} // namespace

QString importSuffix(const QString &name)
{
    return QLatin1Char('.') + name;
}

bool libraryInArchive(const QByteArray &archive, Library &library, QStringList &problems,
                      QString &error)
{
    QList<ZipEntry> entries;
    if (!zipEntries(archive, entries)) {
        error = LibraryImports::tr("this is not a zip archive");
        return false;
    }
    Library result;
    for (const ZipEntry &entry : std::as_const(entries)) {
        QStringList parts = entry.name.split(QRegularExpression(QStringLiteral("[/\\\\]")),
                                             Qt::SkipEmptyParts);
        if (parts.size() < 2 || entry.name.endsWith(QLatin1Char('/'))
            || !parts.last().endsWith(QLatin1String(LIBRARY_FILE_EXT))) {
            continue;
        }
        const QString folder = parts.at(parts.size() - 2);
        LibraryKind kind = LibraryKind::Symbol;
        if (folder == QLatin1String(LIBRARY_SYMBOLS_FOLDER))
            kind = LibraryKind::Symbol;
        else if (folder == QLatin1String(LIBRARY_FOOTPRINTS_FOLDER))
            kind = LibraryKind::Footprint;
        else if (folder == QLatin1String(LIBRARY_PARTS_FOLDER))
            kind = LibraryKind::Part;
        else
            continue;
        const QString name = parts.last().chopped(int(qstrlen(LIBRARY_FILE_EXT)));
        if (!isLibraryItemName(name)) {
            problems.append(withPlace(entry.name, LibraryImports::tr("the name is not allowed")));
            continue;
        }
        const bool repeated = kind == LibraryKind::Symbol ? result.symbols.contains(name)
                              : kind == LibraryKind::Footprint
                                  ? result.footprints.contains(name)
                                  : result.parts.contains(name);
        if (repeated) {
            problems.append(
                withPlace(entry.name, LibraryImports::tr("one of this name is in the archive already")));
            continue;
        }
        QByteArray data;
        if (!zipFileData(archive, entry, data)) {
            problems.append(withPlace(entry.name, LibraryImports::tr("cannot be unpacked")));
            continue;
        }
        LibraryItem item;
        QString itemError;
        if (!LibraryFile::parse(data, entry.name, item, itemError)) {
            problems.append(itemError);
            continue;
        }
        if (item.kind != kind) {
            problems.append(withPlace(entry.name, LibraryFolder::tr(
                                                      "the file does not belong in this folder")));
            continue;
        }
        switch (kind) {
        case LibraryKind::Symbol:
            result.symbols.insert(name, item.symbol);
            break;
        case LibraryKind::Footprint:
            result.footprints.insert(name, item.footprint);
            break;
        case LibraryKind::Part:
            result.parts.insert(name, item.part);
            break;
        }
    }
    library = result;
    return true;
}

Library importedNamesFixed(const Library &imported, const Library &existing,
                           const QString &suffix, QStringList &renamed)
{
    const QMap<QString, QString> symbols = clashingNames(imported.symbols, existing.symbols, suffix);
    const QMap<QString, QString> footprints =
        clashingNames(imported.footprints, existing.footprints, suffix);
    // A part is compared as it will be: listing the new names. A new name of
    // its mating part makes it differ in turn, so this goes on until no part
    // is added; a part once renamed stays so, which ends it.
    QMap<QString, QString> parts;
    QMap<QString, Part> following;
    for (;;) {
        following.clear();
        for (auto it = imported.parts.constBegin(); it != imported.parts.constEnd(); ++it)
            following.insert(it.key(), partFollowing(it.value(), symbols, footprints, parts));
        QMap<QString, QString> more = parts;
        more.insert(clashingNames(following, existing.parts, suffix));
        if (more.size() == parts.size())
            break;
        parts = more;
    }

    Library result;
    result.symbols = renamedItems(imported.symbols, symbols);
    result.footprints = renamedItems(imported.footprints, footprints);
    result.parts = renamedItems(following, parts);
    noteRenamed(symbols, renamed);
    noteRenamed(footprints, renamed);
    noteRenamed(parts, renamed);
    return result;
}

QStringList missingInImport(const Library &imported, const Library &existing)
{
    QStringList messages;
    const auto hasSymbol = [&](const QString &name) {
        return imported.symbols.contains(name) || existing.symbols.contains(name);
    };
    const auto hasFootprint = [&](const QString &name) {
        return imported.footprints.contains(name) || existing.footprints.contains(name);
    };
    const auto hasPart = [&](const QString &name) {
        return imported.parts.contains(name) || existing.parts.contains(name);
    };
    for (auto it = imported.parts.constBegin(); it != imported.parts.constEnd(); ++it) {
        const Part &part = it.value();
        QStringList symbols = part.units;
        symbols.prepend(part.symbol);
        for (const QString &symbol : std::as_const(symbols)) {
            if (!symbol.isEmpty() && !hasSymbol(symbol))
                messages.append(LibraryImports::tr("Part %1 lists symbol %2, which no library has")
                                    .arg(it.key(), symbol));
        }
        for (const QString &footprint : part.footprints) {
            if (!hasFootprint(footprint))
                messages.append(
                    LibraryImports::tr("Part %1 lists footprint %2, which no library has")
                        .arg(it.key(), footprint));
        }
        if (!part.mating.isEmpty() && !hasPart(part.mating))
            messages.append(LibraryImports::tr("Part %1 mates with part %2, which no library has")
                                .arg(it.key(), part.mating));
    }
    return messages;
}

QString LibraryImports::folder(const QString &userFolder, const QString &name)
{
    return importParent(userFolder).filePath(importFolderStart(userFolder) + name);
}

QStringList LibraryImports::names(const QString &userFolder)
{
    const QString start = importFolderStart(userFolder);
    QStringList result;
    const QStringList folders = importParent(userFolder).entryList(
        {start + QLatin1Char('*')}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &folder : folders) {
        const QString name = folder.mid(start.size());
        if (isLibraryItemName(name))
            result.append(name);
    }
    return result;
}

QList<ImportedLibrary> LibraryImports::read(const QString &userFolder, QStringList &problems)
{
    QList<ImportedLibrary> result;
    for (const QString &name : names(userFolder)) {
        const QString path = folder(userFolder, name);
        ImportedLibrary library;
        library.name = name;
        library.items = LibraryFolder::read(path, problems);
        QJsonObject root;
        QString error;
        const QString about = QDir(path).filePath(QLatin1String(IMPORT_ABOUT_FILE));
        bool described = JsonFile::read(about, root, error);
        if (described) {
            JsonReader reader;
            reader.header(root, FILE_TYPE_LIBRARY_IMPORT);
            described = reader.ok();
            if (!described)
                problems.append(withPlace(about, reader.error()));
        } else {
            problems.append(error);
        }
        if (described) {
            library.source = root.value(QLatin1String(KEY_SOURCE)).toString();
            library.imported = QDateTime::fromString(
                root.value(QLatin1String(KEY_IMPORTED)).toString(), Qt::ISODate);
            for (const QJsonValue &each : root.value(QLatin1String(KEY_RENAMED)).toArray())
                library.renamed.append(each.toString());
        }
        result.append(library);
    }
    // The newest first; by name, which names() keeps, among those of one date.
    std::stable_sort(result.begin(), result.end(),
                     [](const ImportedLibrary &a, const ImportedLibrary &b) {
                         if (a.imported.isValid() != b.imported.isValid())
                             return a.imported.isValid();
                         return a.imported > b.imported;
                     });
    return result;
}

bool LibraryImports::write(const QString &userFolder, const ImportedLibrary &library,
                           QString &error)
{
    const QString path = folder(userFolder, library.name);
    if (!isLibraryItemName(library.name)) {
        error = withPlace(path, tr("the name is not allowed"));
        return false;
    }
    if (QFileInfo::exists(path)) {
        error = withPlace(path, tr("the folder is there already"));
        return false;
    }
    if (!JsonFile::makeFolder(path, error))
        return false;
    Library saved;
    if (!LibraryFolder::write(path, library.items, saved, true, error)
        || !JsonFile::write(QDir(path).filePath(QLatin1String(IMPORT_ABOUT_FILE)),
                            aboutToJson(library), error)) {
        // Only what this call made: the folder was not there before.
        QDir(path).removeRecursively();
        return false;
    }
    return true;
}

bool LibraryImports::remove(const QString &userFolder, const QString &name, QString &error)
{
    const QString path = folder(userFolder, name);
    // Never the folder of the user's own library: an empty name is refused.
    if (!isLibraryItemName(name) || !QDir(path).removeRecursively()) {
        error = withPlace(path, tr("the folder cannot be removed"));
        return false;
    }
    return true;
}

} // namespace ppcb
