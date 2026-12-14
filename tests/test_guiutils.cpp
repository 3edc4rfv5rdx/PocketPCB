#include "appsettings.h"
#include "format.h"
#include "gerberexport.h"
#include "language.h"
#include "objectid.h"
#include "project.h"

#include <QDir>
#include <QFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTranslator>
#include <QtTest>

using namespace ppcb;

class TestGuiUtils : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        // Keeps the test away from the user's real settings.
        QStandardPaths::setTestModeEnabled(true);
        AppSettings::initApplication();
        QLocale::setDefault(QLocale::c());
    }

    void init()
    {
        // clear(), not deleting the file: QSettings caches files inside a process.
        QSettings(AppSettings::filePath(), QSettings::IniFormat).clear();
    }

    // An export of the library is named with the day, and keeps its path
    // from the home folder.
    void libraryArchiveIsNamedAndPlaced()
    {
        QCOMPARE(AppSettings::libraryArchiveName(QDate(2026, 11, 27)),
                 QStringLiteral("pocketpcb-library-20261127.zip"));
        QCOMPARE(AppSettings::userLibraryArchiveFolder(), QStringLiteral(".PocketPCB/library"));
    }

    // The user guide in the language of the interface where there is one,
    // else the English one.
    void helpFileFollowsTheLanguage()
    {
        QVERIFY(AppSettings::helpFile(QStringLiteral("ru")).endsWith(QStringLiteral("/help_ru.html")));
        QVERIFY(AppSettings::helpFile(QStringLiteral("uk")).endsWith(QStringLiteral("/help_uk.html")));
        for (const QString &language : {QStringLiteral("en"), QStringLiteral("de"), QString()})
            QVERIFY(AppSettings::helpFile(language).endsWith(QStringLiteral("/help.html")));
    }

    void formatFixed()
    {
        QCOMPARE(formatMmFixed(0), QStringLiteral("0.000"));
        QCOMPARE(formatMmFixed(2540000), QStringLiteral("2.540"));
        QCOMPARE(formatMmFixed(-635000), QStringLiteral("-0.635"));
        QCOMPARE(formatMmFixed(1234567890), QStringLiteral("1234.568")); // no group separator
        QCOMPARE(formatMmFixed(-400), QStringLiteral("0.000")); // not "-0.000"
    }

    // The revision and the day in the archive's name, the revision made
    // safe for a file name and left out when empty.
    void gerberArchiveNamed()
    {
        const QDate day(2026, 11, 25);
        QCOMPARE(gerberArchiveName(QStringLiteral("amp"), QString(), day),
                 QStringLiteral("amp-20261125-gerber.zip"));
        QCOMPARE(gerberArchiveName(QStringLiteral("amp"), QStringLiteral(" 1.2/b "), day),
                 QStringLiteral("amp-rev1.2_b-20261125-gerber.zip"));
    }

    // Before the files go to the factory: DRC's errors, the parts off the
    // board and the connections still to lay are counted; a clean board
    // has nothing to tell.
    void gerberExportDoubtsAreCounted()
    {
        Design design;
        for (const auto &[x, y] : {std::pair{0, 0}, std::pair{20, 0}, std::pair{20, 10},
                                   std::pair{0, 10}}) {
            OutlineCorner corner;
            corner.at = Point{mmToNm(x), mmToNm(y)};
            design.board.outline.append(corner);
        }
        QVERIFY(gerberExportDoubts(design).isEmpty());

        Pad pad;
        pad.number = QStringLiteral("1");
        pad.sizeX = pad.sizeY = mmToNm(1.6);
        pad.hole = mmToNm(0.8);
        Footprint footprint;
        footprint.pads = {pad};
        design.library.footprints.insert(QStringLiteral("one"), footprint);
        Placement placement;
        placement.id = newObjectId();
        placement.footprint = QStringLiteral("one");
        placement.designator = QStringLiteral("U1");
        placement.at = Point{mmToNm(40), mmToNm(5)};
        design.board.placements = {placement};
        // Two tracks of two nets across each other: one short.
        Track a;
        a.id = newObjectId();
        a.net = QStringLiteral("A");
        a.width = mmToNm(0.5);
        a.from = Point{mmToNm(2), mmToNm(5)};
        a.to = Point{mmToNm(18), mmToNm(5)};
        Track b = a;
        b.id = newObjectId();
        b.net = QStringLiteral("B");
        b.from = Point{mmToNm(10), mmToNm(2)};
        b.to = Point{mmToNm(10), mmToNm(8)};
        design.board.tracks = {a, b};
        QCOMPARE(gerberExportDoubts(design),
                 QStringLiteral("DRC errors: 1\nParts off the board, left out of the files: 1"));
    }

    void formatShort()
    {
        QCOMPARE(formatMmShort(635000), QStringLiteral("0.635"));
        QCOMPARE(formatMmShort(1270000), QStringLiteral("1.27"));
        QCOMPARE(formatMmShort(2540000), QStringLiteral("2.54"));
        QCOMPARE(formatMmShort(10160000), QStringLiteral("10.16"));
        QCOMPARE(formatMmShort(5000000), QStringLiteral("5"));
        QCOMPARE(formatMmShort(100000000), QStringLiteral("100")); // integer zeros stay
        QCOMPARE(formatMmShort(0), QStringLiteral("0"));
    }

    void formatUsesLocaleDecimalPoint()
    {
        QLocale::setDefault(QLocale(QLocale::Russian, QLocale::Russia));
        const QString fixedText = formatMmFixed(2540000);
        const QString shortText = formatMmShort(5000000);
        QLocale::setDefault(QLocale::c());
        QCOMPARE(fixedText, QStringLiteral("2,540"));
        QCOMPARE(shortText, QStringLiteral("5"));
    }

    void languagesAreNamedInThemselves()
    {
        QCOMPARE(languageName(QStringLiteral("en")), QStringLiteral("English"));
        QCOMPARE(languageName(QStringLiteral("uk")), QStringLiteral("Українська"));
        QCOMPARE(languageName(QStringLiteral("ru")), QStringLiteral("Русский"));
        for (const QString &code : supportedLanguages())
            QVERIFY(languageName(code) != code);
    }

    void languageFollowsTheSystem()
    {
        QCOMPARE(chooseLanguage(QString(), {"ru-RU", "en-US"}), QStringLiteral("ru"));
        QCOMPARE(chooseLanguage(QString(), {"uk_UA"}), QStringLiteral("uk"));
        QCOMPARE(chooseLanguage(QString(), {"en"}), QStringLiteral("en"));
        // The first supported language of the list wins.
        QCOMPARE(chooseLanguage(QString(), {"de-DE", "ru", "uk"}), QStringLiteral("ru"));
        // Nothing supported, an empty list, the "C" locale: English.
        QCOMPARE(chooseLanguage(QString(), {"de-DE", "fr"}), QStringLiteral("en"));
        QCOMPARE(chooseLanguage(QString(), {}), QStringLiteral("en"));
        QCOMPARE(chooseLanguage(QString(), {"C"}), QStringLiteral("en"));
    }

    void languageSettingWinsOverTheSystem()
    {
        QCOMPARE(chooseLanguage(QStringLiteral("uk"), {"ru-RU"}), QStringLiteral("uk"));
        QCOMPARE(chooseLanguage(QStringLiteral("en"), {"ru-RU"}), QStringLiteral("en"));
        QCOMPARE(chooseLanguage(QStringLiteral(" RU_ru "), {"en"}), QStringLiteral("ru"));
        // An unknown setting falls back to the system.
        QCOMPARE(chooseLanguage(QStringLiteral("xx"), {"ru-RU"}), QStringLiteral("ru"));
    }

    void everyTranslationLoads()
    {
        const QStringList languages = supportedLanguages();
        QCOMPARE(languages.first(), QStringLiteral("en"));
        for (const QString &language : languages) {
            QTranslator translator;
            // The source language has no translation file; all others must.
            const bool expected = language != languages.first();
            QVERIFY2(loadTranslation(translator, language) == expected, qPrintable(language));
        }
    }

    void translationsAreComplete()
    {
        // One of each kind of string: a menu, a choice, the unit.
        const QList<QPair<const char *, const char *>> samples = {
            {"ppcb::MainWindow", "&File"},
            {"ppcb::MainWindow", "Lines"},
            {"ppcb::MainWindow", "Full-window cross"},
            {"ppcb::Format", "mm"}};
        for (const QString &language : {QStringLiteral("uk"), QStringLiteral("ru")}) {
            QTranslator translator;
            QVERIFY(loadTranslation(translator, language));
            for (const auto &[context, sample] : samples) {
                const QString text = translator.translate(context, sample);
                QVERIFY2(!text.isEmpty(), sample);
                QVERIFY2(text != QLatin1String(sample), sample);
            }
        }
    }

    void settingsDefaults()
    {
        QVERIFY(AppSettings::language().isEmpty());
        QCOMPARE(AppSettings::gridStyle(), GridStyle::Lines);
        QCOMPARE(AppSettings::cursorStyle(), CursorStyle::SmallCross);
        QCOMPARE(AppSettings::zoomCenterAndWarp(), true);
        QVERIFY(AppSettings::windowGeometry().isEmpty());
    }

    void settingsRoundTrip()
    {
        AppSettings::setGridStyle(GridStyle::Dots);
        QCOMPARE(AppSettings::gridStyle(), GridStyle::Dots);
        AppSettings::setGridStyle(GridStyle::Lines);
        QCOMPARE(AppSettings::gridStyle(), GridStyle::Lines);

        AppSettings::setCursorStyle(CursorStyle::Arrow);
        QCOMPARE(AppSettings::cursorStyle(), CursorStyle::Arrow);
        AppSettings::setCursorStyle(CursorStyle::FullCross);
        QCOMPARE(AppSettings::cursorStyle(), CursorStyle::FullCross);
        AppSettings::setCursorStyle(CursorStyle::SmallCross);
        QCOMPARE(AppSettings::cursorStyle(), CursorStyle::SmallCross);

        AppSettings::setZoomCenterAndWarp(false);
        QCOMPARE(AppSettings::zoomCenterAndWarp(), false);

        AppSettings::setLanguage(QStringLiteral("uk"));
        QCOMPARE(AppSettings::language(), QStringLiteral("uk"));

        const QByteArray bytes("\x00\x01\xff geometry", 12);
        AppSettings::setWindowGeometry(bytes);
        QCOMPARE(AppSettings::windowGeometry(), bytes);
    }

    // A hand-edited or damaged file must give defaults, not garbage.
    void settingsUnknownValuesFallBack()
    {
        {
            QSettings raw(AppSettings::filePath(), QSettings::IniFormat);
            raw.setValue(QStringLiteral("view/gridStyle"), QStringLiteral("hexagons"));
            raw.setValue(QStringLiteral("view/cursorStyle"), 42);
        }
        QCOMPARE(AppSettings::gridStyle(), GridStyle::Lines);
        QCOMPARE(AppSettings::cursorStyle(), CursorStyle::SmallCross);
    }

    // The settings and the library of an earlier version's folders go into
    // the one home folder, the settings naming the library there; the old
    // folders are removed. Last: it takes the home folder away first.
    void aLongAutosaveIntervalIsADayAtMost()
    {
        const QString key = QStringLiteral("project/autosaveMinutes");
        const QVariant was = QSettings(AppSettings::filePath(), QSettings::IniFormat).value(key);
        QSettings(AppSettings::filePath(), QSettings::IniFormat).setValue(key, 40000);
        QCOMPARE(AppSettings::autosaveMinutes(), 24 * 60);
        QSettings(AppSettings::filePath(), QSettings::IniFormat).setValue(key, 0);
        QCOMPARE(AppSettings::autosaveMinutes(), 0);
        QSettings settings(AppSettings::filePath(), QSettings::IniFormat);
        if (was.isValid())
            settings.setValue(key, was);
        else
            settings.remove(key);
    }

    void aLibraryFolderSetByHandIsTakenFromTheHomeFolder()
    {
        const QString key = QStringLiteral("library/folder");
        const QVariant was = QSettings(AppSettings::filePath(), QSettings::IniFormat).value(key);
        const auto set = [&key](const QVariant &value) {
            QSettings settings(AppSettings::filePath(), QSettings::IniFormat);
            if (value.isValid())
                settings.setValue(key, value);
            else
                settings.remove(key);
        };
        set(QStringLiteral("mylib"));
        QCOMPARE(AppSettings::userLibraryFolder(),
                 QDir(AppSettings::homeFolder()).filePath(QStringLiteral("mylib")));
        set(QStringLiteral("~/pcb-lib"));
        QCOMPARE(AppSettings::userLibraryFolder(), QDir::homePath() + QStringLiteral("/pcb-lib"));
        set(was);
    }

    void oldFoldersAreMovedHome()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const QDir base(root.path());
        const QString config = base.filePath(QStringLiteral("config/PocketPCB"));
        const QString data = base.filePath(QStringLiteral("data/PocketPCB"));
        const QString cache = base.filePath(QStringLiteral("cache/PocketPCB"));
        const QString oldLibrary = QDir(data).filePath(QStringLiteral("library"));
        QVERIFY(QDir().mkpath(config));
        QVERIFY(QDir().mkpath(QDir(oldLibrary).filePath(QStringLiteral("parts"))));
        QVERIFY(QDir().mkpath(QDir(cache).filePath(QStringLiteral("history"))));
        {
            QSettings old(QDir(config).filePath(QStringLiteral("pocketpcb.ini")),
                          QSettings::IniFormat);
            old.setValue(QStringLiteral("library/folder"), oldLibrary);
            old.setValue(QStringLiteral("interface/language"), QStringLiteral("uk"));
        }
        QFile part(QDir(oldLibrary).filePath(QStringLiteral("parts/mine.json")));
        QVERIFY(part.open(QIODevice::WriteOnly));
        part.write("{}");
        part.close();

        QVERIFY(QDir(AppSettings::homeFolder()).removeRecursively());
        QString error;
        // The settings cannot be read: nothing is moved, nothing left
        // behind, and the next time it is done.
        const QString oldSettings = QDir(config).filePath(QStringLiteral("pocketpcb.ini"));
        const QFile::Permissions readable = QFile::permissions(oldSettings);
        QVERIFY(QFile::setPermissions(oldSettings, QFile::Permissions()));
        if (!QFile(oldSettings).open(QIODevice::ReadOnly)) {
            QCOMPARE(AppSettings::moveFolders(config, data, cache, error),
                     AppSettings::OldFolders::Failed);
            QVERIFY(!QFileInfo::exists(AppSettings::homeFolder()));
            QVERIFY(QFileInfo::exists(QDir(oldLibrary).filePath(QStringLiteral("parts/mine.json"))));
        }
        QVERIFY(QFile::setPermissions(oldSettings, readable));
        QCOMPARE(AppSettings::moveFolders(config, data, cache, error),
                 AppSettings::OldFolders::Moved);
        const QString library = QDir(AppSettings::homeFolder()).filePath(QStringLiteral("library"));
        QVERIFY(QFileInfo::exists(QDir(library).filePath(QStringLiteral("parts/mine.json"))));
        QCOMPARE(QDir::cleanPath(AppSettings::userLibraryFolder()), QDir::cleanPath(library));
        QCOMPARE(QSettings(AppSettings::filePath(), QSettings::IniFormat)
                     .value(QStringLiteral("interface/language"))
                     .toString(),
                 QStringLiteral("uk"));
        for (const QString &folder : {config, data, cache})
            QVERIFY2(!QFileInfo::exists(folder), qPrintable(folder));

        // Once the home folder is there, nothing more is done.
        QVERIFY(QDir().mkpath(config));
        QCOMPARE(AppSettings::moveFolders(config, data, cache, error),
                 AppSettings::OldFolders::None);
        QVERIFY(QFileInfo::exists(config));
    }
};

QTEST_GUILESS_MAIN(TestGuiUtils)
#include "test_guiutils.moc"
