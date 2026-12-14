#pragma once

#include "alerts.h"
#include "library.h"
#include "updatecheck.h"
#include "wiring.h"

#include <QByteArray>
#include <QColor>
#include <QDate>
#include <QString>
#include <QStringList>

namespace ppcb {

enum class GridStyle { Lines, Dots };
enum class CursorStyle { Arrow, SmallCross, FullCross };

// Program-wide settings (not project settings), kept in an INI file in the
// home folder of the program, ~/.PocketPCB, with the user's library. Every
// key of that file, and every path of the user's own, is named only here.
class AppSettings
{
public:
    // Sets the application name and version. Call once, before anything
    // that reads settings or standard paths.
    static void initApplication();

    // The folder of all the user's own the program keeps: the settings file
    // and the user's library. ~/.PocketPCB; under the test folder of
    // QStandardPaths in its test mode.
    static QString homeFolder();
    // The settings file in it.
    static QString filePath();
    // What moveOldFolders() did.
    enum class OldFolders { None, Moved, Failed };
    // Moves the settings and the library from the folders an earlier
    // version kept them in (~/.config/PocketPCB, ~/.local/share/PocketPCB)
    // into homeFolder() when it is not there yet, and removes those and
    // ~/.cache/PocketPCB; all or nothing, so that a move that fails is tried
    // again at the next start. Call once, after initApplication(), before
    // any setting is read; 'error' names what could not be moved.
    static OldFolders moveOldFolders(QString &error);
    // The same from the folders given, whatever the test mode; the old ones
    // are removed only when named PocketPCB.
    static OldFolders moveFolders(const QString &oldConfig, const QString &oldData,
                                  const QString &oldCache, QString &error);
    // What the user is told about it, in the interface language.
    static Alert oldFoldersAlert(OldFolders result, const QString &error);

    // Interface language code ("en", "uk", "ru"); empty: follow the system.
    static QString language();
    static void setLanguage(const QString &language);

    static GridStyle gridStyle();
    static void setGridStyle(GridStyle style);

    static CursorStyle cursorStyle();
    static void setCursorStyle(CursorStyle style);

    // The paper of the schematic sheets; white by default. Not kept in the
    // project: each user sees their own.
    static QColor sheetBackground();
    static void setSheetBackground(const QColor &color);
    // The pale colours offered for it, white first.
    static QList<QColor> sheetBackgrounds();

    // The dots of the screen in a millimetre, as set in Settings > Screen
    // size; 0 (by default): as the screen reports its size.
    static double screenDotsPerMm();
    static void setScreenDotsPerMm(double dots);

    // How wires are laid again when what they are joined to goes; on the
    // grid by default.
    static WireRouting wireRouting();
    static void setWireRouting(WireRouting routing);

    // true: the point under the cursor is moved to the view centre on zoom
    // and the mouse cursor follows it; false: the point stays where it is.
    static bool zoomCenterAndWarp();
    static void setZoomCenterAndWarp(bool on);

    // Whether the coordinates of the corner being drawn on the board are
    // shown beside it; on by default.
    static bool drawingCoordinatesShown();
    static void setDrawingCoordinatesShown(bool on);

    // Whether the lines of the ratsnest are drawn as gentle arcs instead of
    // straight; straight by default.
    static bool ratsnestArcs();
    static void setRatsnestArcs(bool on);

    // Whether every step made in a saved project is written into its history
    // folder (DesignFiles::historyPath()), for finding out what went wrong in
    // one (see writeStep()); off by default.
    static bool keepStepHistory();
    static void setKeepStepHistory(bool on);

    // Whether a newer release is looked for at start and every five hours
    // after (Updater); on by default.
    static bool checkUpdates();
    static void setCheckUpdates(bool on);
    // The offers of updates the user answered (updateDue()).
    static UpdateOffers updateOffers();
    static void setUpdateOffers(const UpdateOffers &offers);

    // The user's library: a folder with symbols/, footprints/ and parts/.
    // By default "library" in homeFolder(); set in the file by hand for
    // now, and the first read writes the default there. A path set so may
    // start with ~ for the user's home; a relative one is from homeFolder().
    static QString userLibraryFolder();
    // The user's library as an archive names it: its path from the home
    // folder (.PocketPCB/library), so that unpacked there it is in place;
    // its folder's name alone when it is not in the home folder.
    static QString userLibraryArchiveFolder();
    // The name an export of the user's library is offered, dated 'day':
    // pocketpcb-library-20261127.zip.
    static QString libraryArchiveName(const QDate &day);
    // Makes the user's library folder and its three folders when missing.
    static bool makeUserLibraryFolders(QString &error);
    // The built-in library, read only: beside the program in an AppImage
    // (<program folder>/../share/pocketpcb/library), else the one in the
    // source tree the program was built from.
    static QString builtInLibraryFolder();
    // The user guide in 'language' (help_ru.html), or in English (help.html)
    // when it has none: beside the program in an AppImage, as the built-in
    // library is, else the one in the source tree.
    static QString helpFile(const QString &language);

    // Folder that holds the folder of the last project opened or saved.
    static QString lastProjectFolder();
    static void setLastProjectFolder(const QString &folder);
    // The common folder of the project folders: "PocketPCB-Projects" beside the
    // program, or beside the AppImage file it runs from, unless another is
    // chosen. Only a chosen folder is written into the settings file, so the
    // default follows the program when it is moved; the program makes the
    // folder when it starts.
    static QString projectsFolder();
    static void setProjectsFolder(const QString &folder);
    // Where the dialogs that open and save projects start: the folder of the
    // last project, else the projects folder, made when missing.
    static QString projectDialogFolder();

    // Project files opened or saved lately, the latest first, at most
    // RECENT_PROJECTS_MAX of them.
    static const int RECENT_PROJECTS_MAX = 7;
    static QStringList recentProjects();
    // The kinds of warnings the user asked not to see again (Alert::key).
    static QStringList hiddenWarnings();
    static void setHiddenWarnings(const QStringList &keys);
    // Puts 'path' first, once; the oldest beyond the limit drops out.
    static void addRecentProject(const QString &path);
    static void removeRecentProject(const QString &path);
    static void clearRecentProjects();

    // Library items opened or saved lately in the library editor, the latest
    // first, at most RECENT_LIBRARY_ITEMS_MAX of them.
    struct RecentLibraryItem
    {
        LibraryKind kind = LibraryKind::Symbol;
        QString name;
    };
    static const int RECENT_LIBRARY_ITEMS_MAX = 10;
    static QList<RecentLibraryItem> recentLibraryItems();
    // Puts the item first, once; the oldest beyond the limit drops out.
    static void addRecentLibraryItem(LibraryKind kind, const QString &name);
    static void removeRecentLibraryItem(LibraryKind kind, const QString &name);

    // How many earlier versions of each project file a save keeps (see
    // Document::setBackupCount()). Set in the file by hand for now; the
    // first read writes the default there.
    static int backupCount();
    // How often the open project is autosaved, in minutes, at most a day; 0:
    // never. Set in the file by hand for now; the first read writes the
    // default there.
    static int autosaveMinutes();

    static QByteArray windowGeometry();
    static void setWindowGeometry(const QByteArray &geometry);

    static QByteArray windowState();
    static void setWindowState(const QByteArray &state);

    // Where the library editor window was last closed, as saveGeometry()
    // gives it; empty before.
    static QByteArray libraryEditorGeometry();
    static void setLibraryEditorGeometry(const QByteArray &geometry);

    // The width of the panels beside the canvas of the symbol and the
    // footprint editors, in pixels, as the user left it; 0 before: as
    // narrow as they go.
    static int itemPanelWidth();
    static void setItemPanelWidth(int width);
    // The same for the fields beside the drawing of the part editor.
    static int partPanelWidth();
    static void setPartPanelWidth(int width);
};

} // namespace ppcb
