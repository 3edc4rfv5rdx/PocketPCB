#include "library.h"
#include "libraryfile.h"
#include "libraryimport.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtTest>

using namespace ppcb;

namespace {

Symbol sampleSymbol(bool pinNames = true)
{
    Symbol symbol;
    Pin pin;
    pin.number = QStringLiteral("1");
    pin.at = Point{-2 * PIN_GRID, 0};
    symbol.pins.append(pin);
    symbol.refAt = Point{0, -PIN_GRID};
    symbol.showPinNames = pinNames;
    return symbol;
}

Footprint sampleFootprint(Coord size = 1800000)
{
    Footprint footprint;
    Pad pad;
    pad.number = QStringLiteral("1");
    pad.sizeX = size;
    pad.sizeY = size;
    pad.hole = 900000;
    footprint.pads.append(pad);
    return footprint;
}

Part samplePart(const QString &symbol, const QString &footprint,
                const QString &mating = QString())
{
    Part part;
    part.symbol = symbol;
    part.footprints = QStringList({footprint});
    part.prefix = QStringLiteral("U");
    part.prefixGost = QStringLiteral("DD");
    part.mating = mating;
    return part;
}

// What a library file of 'item' holds.
QByteArray fileData(const LibraryItem &item)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("item.json"));
    QString error;
    if (!LibraryFile::write(path, item, error))
        return QByteArray();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return QByteArray();
    return file.readAll();
}

QByteArray symbolData(const Symbol &symbol)
{
    LibraryItem item;
    item.kind = LibraryKind::Symbol;
    item.symbol = symbol;
    return fileData(item);
}

QByteArray footprintData(const Footprint &footprint)
{
    LibraryItem item;
    item.kind = LibraryKind::Footprint;
    item.footprint = footprint;
    return fileData(item);
}

QByteArray partData(const Part &part)
{
    LibraryItem item;
    item.kind = LibraryKind::Part;
    item.part = part;
    return fileData(item);
}

} // namespace

class TestLibraryImport : public QObject
{
    Q_OBJECT

private slots:
    // Library files are found by their folder whatever stands before it;
    // other files are passed over, broken ones and bad names told.
    void archiveIsReadByTheLastTwoParts()
    {
        const QList<OutputFile> files{
            {QStringLiteral(".PocketPCB/library/symbols/mcu.json"), symbolData(sampleSymbol())},
            {QStringLiteral("other/footprints/dip28.json"), footprintData(sampleFootprint())},
            {QStringLiteral("parts/atmega8.json"),
             partData(samplePart(QStringLiteral("mcu"), QStringLiteral("dip28")))},
            {QStringLiteral("readme.txt"), QByteArray("hello")},
            {QStringLiteral("symbols/notes.txt"), QByteArray("hello")},
            {QStringLiteral("symbols/bad name.json"), symbolData(sampleSymbol())},
            {QStringLiteral("again/symbols/mcu.json"), symbolData(sampleSymbol(false))},
            {QStringLiteral("parts/wrong.json"), symbolData(sampleSymbol())},
            {QStringLiteral("parts/broken.json"), QByteArray("{")},
        };
        Library library;
        QStringList problems;
        QString error;
        QVERIFY2(libraryInArchive(zipArchive(files, QDateTime::currentDateTime()), library,
                                  problems, error),
                 qPrintable(error));
        QCOMPARE(library.symbols.keys(), QStringList({QStringLiteral("mcu")}));
        QVERIFY(library.symbols.value(QStringLiteral("mcu")) == sampleSymbol());
        QCOMPARE(library.footprints.keys(), QStringList({QStringLiteral("dip28")}));
        QCOMPARE(library.parts.keys(), QStringList({QStringLiteral("atmega8")}));
        // The bad name, the second mcu, the symbol among parts, the broken file.
        QCOMPARE(problems.size(), 4);
    }

    void notAnArchiveIsAnError()
    {
        Library library;
        QStringList problems;
        QString error;
        QVERIFY(!libraryInArchive(QByteArray("not a zip"), library, problems, error));
        QVERIFY(!error.isEmpty());
    }

    // An item of another content under a taken name gets the suffix, and the
    // parts listing it follow; the same content keeps its name.
    void clashingNamesGetTheSuffix()
    {
        Library existing;
        existing.symbols.insert(QStringLiteral("mcu"), sampleSymbol());
        existing.footprints.insert(QStringLiteral("dip28"), sampleFootprint());
        existing.parts.insert(QStringLiteral("atmega8"),
                              samplePart(QStringLiteral("mcu"), QStringLiteral("dip28")));

        Library imported;
        imported.symbols.insert(QStringLiteral("mcu"), sampleSymbol());
        imported.footprints.insert(QStringLiteral("dip28"), sampleFootprint(2000000));
        imported.footprints.insert(QStringLiteral("tqfp32"), sampleFootprint(500000));
        // The same as the existing part, but its footprint is another now.
        imported.parts.insert(QStringLiteral("atmega8"),
                              samplePart(QStringLiteral("mcu"), QStringLiteral("dip28")));
        // Mates with the renamed part only.
        imported.parts.insert(QStringLiteral("socket"),
                              samplePart(QStringLiteral("mcu"), QStringLiteral("tqfp32"),
                                         QStringLiteral("atmega8")));
        existing.parts.insert(QStringLiteral("socket"),
                              samplePart(QStringLiteral("mcu"), QStringLiteral("tqfp32"),
                                         QStringLiteral("atmega8")));

        QStringList renamed;
        const Library fixed =
            importedNamesFixed(imported, existing, importSuffix(QStringLiteral("atmega")), renamed);
        QCOMPARE(fixed.symbols.keys(), QStringList({QStringLiteral("mcu")}));
        QCOMPARE(fixed.footprints.keys(),
                 QStringList({QStringLiteral("dip28.atmega"), QStringLiteral("tqfp32")}));
        QCOMPARE(fixed.parts.keys(),
                 QStringList({QStringLiteral("atmega8.atmega"), QStringLiteral("socket.atmega")}));
        QCOMPARE(fixed.parts.value(QStringLiteral("atmega8.atmega")).footprints,
                 QStringList({QStringLiteral("dip28.atmega")}));
        QCOMPARE(fixed.parts.value(QStringLiteral("socket.atmega")).mating,
                 QStringLiteral("atmega8.atmega"));
        QCOMPARE(renamed, QStringList({QStringLiteral("dip28 → dip28.atmega"),
                                       QStringLiteral("atmega8 → atmega8.atmega"),
                                       QStringLiteral("socket → socket.atmega")}));
    }

    // A new name that is taken as well gets the suffix once more.
    void suffixIsRepeatedWhileTaken()
    {
        Library existing;
        existing.footprints.insert(QStringLiteral("dip28"), sampleFootprint());
        existing.footprints.insert(QStringLiteral("dip28.atmega"), sampleFootprint());
        Library imported;
        imported.footprints.insert(QStringLiteral("dip28"), sampleFootprint(2000000));
        QStringList renamed;
        const Library fixed =
            importedNamesFixed(imported, existing, importSuffix(QStringLiteral("atmega")), renamed);
        QCOMPARE(fixed.footprints.keys(), QStringList({QStringLiteral("dip28.atmega.atmega")}));
    }

    // Two items are never given one new name: "r" would become "r.atm.atm",
    // which "r.atm" would become too.
    void newNamesAreNotGivenTwice()
    {
        Library existing;
        existing.footprints.insert(QStringLiteral("r"), sampleFootprint());
        existing.footprints.insert(QStringLiteral("r.atm"), sampleFootprint());
        Library imported;
        imported.footprints.insert(QStringLiteral("r"), sampleFootprint(2000000));
        imported.footprints.insert(QStringLiteral("r.atm"), sampleFootprint(500000));
        QStringList renamed;
        const Library fixed =
            importedNamesFixed(imported, existing, importSuffix(QStringLiteral("atm")), renamed);
        QCOMPARE(fixed.footprints.keys(), QStringList({QStringLiteral("r.atm.atm"),
                                                       QStringLiteral("r.atm.atm.atm")}));
        QCOMPARE(fixed.footprints.value(QStringLiteral("r.atm.atm")), sampleFootprint(2000000));
        QCOMPARE(fixed.footprints.value(QStringLiteral("r.atm.atm.atm")), sampleFootprint(500000));
        QCOMPARE(renamed, QStringList({QStringLiteral("r → r.atm.atm"),
                                       QStringLiteral("r.atm → r.atm.atm.atm")}));
    }

    void missingItemsAreTold()
    {
        Library existing;
        existing.symbols.insert(QStringLiteral("mcu"), sampleSymbol());
        Library imported;
        imported.footprints.insert(QStringLiteral("dip28"), sampleFootprint());
        imported.parts.insert(QStringLiteral("good"),
                              samplePart(QStringLiteral("mcu"), QStringLiteral("dip28")));
        imported.parts.insert(QStringLiteral("bad"),
                              samplePart(QStringLiteral("opamp"), QStringLiteral("so8"),
                                         QStringLiteral("housing")));
        const QStringList missing = missingInImport(imported, existing);
        QCOMPARE(missing.size(), 3);
        QVERIFY(missing.at(0).contains(QStringLiteral("opamp")));
        QVERIFY(missing.at(1).contains(QStringLiteral("so8")));
        QVERIFY(missing.at(2).contains(QStringLiteral("housing")));
    }

    // Written beside the user's library under its name, read back the
    // newest first, and removed whole.
    void importsLiveInFoldersOfTheirOwn()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString userFolder = dir.filePath(QStringLiteral("library"));
        QVERIFY(QDir().mkpath(userFolder));

        ImportedLibrary older;
        older.name = QStringLiteral("zeta");
        older.source = QStringLiteral("zeta.zip");
        older.imported = QDateTime(QDate(2026, 12, 1), QTime(10, 0), QTimeZone::utc());
        older.items.footprints.insert(QStringLiteral("dip28"), sampleFootprint());
        ImportedLibrary newer;
        newer.name = QStringLiteral("atmega");
        newer.source = QStringLiteral("atmega.zip");
        newer.imported = QDateTime(QDate(2026, 12, 9), QTime(10, 0), QTimeZone::utc());
        newer.renamed = QStringList({QStringLiteral("dip28 → dip28.atmega")});
        newer.items.symbols.insert(QStringLiteral("mcu"), sampleSymbol());
        newer.items.parts.insert(QStringLiteral("atmega8"),
                                 samplePart(QStringLiteral("mcu"), QStringLiteral("dip28")));
        QString error;
        QVERIFY2(LibraryImports::write(userFolder, older, error), qPrintable(error));
        QVERIFY2(LibraryImports::write(userFolder, newer, error), qPrintable(error));
        QVERIFY(QFileInfo::exists(dir.filePath(QStringLiteral("library.imp.atmega/about.json"))));
        QVERIFY(QFileInfo::exists(
            dir.filePath(QStringLiteral("library.imp.zeta/footprints/dip28.json"))));
        // Not over one that is there, nor under a name an item cannot have.
        QVERIFY(!LibraryImports::write(userFolder, newer, error));
        ImportedLibrary bad = newer;
        bad.name = QStringLiteral("bad name");
        QVERIFY(!LibraryImports::write(userFolder, bad, error));
        // A folder of another library is not an import.
        QVERIFY(QDir().mkpath(dir.filePath(QStringLiteral("other.imp.x"))));

        QStringList problems;
        const QList<ImportedLibrary> read = LibraryImports::read(userFolder, problems);
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QLatin1Char('\n'))));
        QCOMPARE(read.size(), 2);
        QVERIFY(read.at(0) == newer);
        QVERIFY(read.at(1) == older);

        QVERIFY2(LibraryImports::remove(userFolder, QStringLiteral("zeta"), error),
                 qPrintable(error));
        QCOMPARE(LibraryImports::names(userFolder), QStringList({QStringLiteral("atmega")}));
        // Never the user's own folder.
        QVERIFY(!LibraryImports::remove(userFolder, QString(), error));
        QVERIFY(QFileInfo(userFolder).isDir());
    }

    // The user's library over the imported ones, a newer import over an
    // older one, all of them over the built-in one.
    void importsAreBetweenBuiltInAndUser()
    {
        Library builtIn;
        builtIn.footprints.insert(QStringLiteral("dip28"), sampleFootprint(1000000));
        builtIn.parts.insert(QStringLiteral("resistor"), Part());
        ImportedLibrary older;
        older.name = QStringLiteral("old");
        older.items.footprints.insert(QStringLiteral("dip28"), sampleFootprint(2000000));
        older.items.parts.insert(QStringLiteral("atmega8"), Part());
        ImportedLibrary newer;
        newer.name = QStringLiteral("new");
        newer.items.footprints.insert(QStringLiteral("dip28"), sampleFootprint(3000000));
        Library user;
        user.parts.insert(QStringLiteral("atmega8"), samplePart(QStringLiteral("mcu"),
                                                                QStringLiteral("dip28")));

        const MergedLibrary merged = mergeLibraries(builtIn, {newer, older}, user);
        QVERIFY(merged.items.footprints.value(QStringLiteral("dip28")) == sampleFootprint(3000000));
        QVERIFY(merged.items.parts.value(QStringLiteral("atmega8")) == user.parts.first());
        QCOMPARE(merged.replacedParts, QSet<QString>({QStringLiteral("atmega8")}));
        // The first section of the panel: no imports in it.
        QVERIFY(merged.ownAndBuiltIn.footprints.value(QStringLiteral("dip28"))
                == sampleFootprint(1000000));
        QCOMPARE(merged.ownAndBuiltIn.parts.keys(),
                 QStringList({QStringLiteral("atmega8"), QStringLiteral("resistor")}));
        QCOMPARE(merged.imports.size(), 2);
    }
};

QTEST_GUILESS_MAIN(TestLibraryImport)
#include "test_libraryimport.moc"
