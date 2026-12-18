#pragma once

#include "alerts.h"
#include "appsettings.h"
#include "board.h"
#include "library.h"
#include "librarypanel.h"
#include "project.h"
#include "projectview.h"
#include "units.h"

#include <QHash>
#include <QMainWindow>
#include <QPointer>
#include <QTemporaryDir>

#include <functional>
#include <memory>
#include <optional>

class QActionGroup;
class QFileSystemWatcher;
class QTimer;
class QComboBox;
class QDockWidget;
class QLabel;
class QToolButton;
class QMenu;
class QMessageBox;

namespace ppcb {

class Board3dView;
struct Shortened;
class BoardEditor;
class BomPanel;
enum class PrintSubject;
class DrcPanel;
class DifferencesPanel;
class VersionsPanel;
struct DesignDifference;
class CanvasView;
class DesignViewItem;
class ErcPanel;
class Document;
struct Design;
class LibraryPanel;
class NetsPanel;
class PropertiesPanel;
class SheetEditor;
class SheetTabs;
class ReferenceDialog;
class LibraryViewItem;
class FootprintEditor;
class PartEditor;
class LibraryEditor;
class SymbolEditor;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);

    CanvasView *canvas() const { return m_canvas; }

    // The open project. The window starts with a new one; its pages (the
    // sheets, then the board) are the tabs over the canvas.
    Document *document() const { return m_document; }
    DesignViewItem *designItem() const { return m_designItem; }
    void newProject();
    // Both return false, with the reason in the status bar, on failure; what
    // was open before stays.
    bool openProject(const QString &path);
    // Starts looking for a newer release (Updater), at start and every five
    // hours; this is the project's window, which carries out the restart
    // into a new build. Called on that window only, never on a version copy.
    void startUpdateChecks();
    // Opens the first of the recent projects; says so in the status bar
    // when there is none.
    void openLastProject();
    // Shows version 'number', the archive 'path', unpacked into a folder of
    // the window's own, for reading only (Document::setReadOnly()), without
    // making it a recent project; what is printed or exported from it goes
    // into the output folder of 'projectPath', named with "-v<number>".
    // False, with the reason in the status bar, when it cannot be read.
    bool showVersionCopy(int number, const QString &path, const QString &projectPath);
    // Saves the project into the new folder 'name' inside 'parentFolder'
    // (see Document::saveAsNewFolder()).
    bool saveProjectAs(const QString &parentFolder, const QString &name);
    // Asks what to do with unsaved changes before the project is closed,
    // replaced by a new one or by another one opened: save them, drop them
    // or stay. True when the project may go; always true without changes.
    bool confirmLeavingProject();
    SheetEditor *sheetEditor() const { return m_sheetEditor; }
    BoardEditor *boardEditor() const { return m_boardEditor; }
    // Starts placing a part from the panel on the sheet shown. False, with
    // the reason in the status bar, when no sheet is shown.
    bool placePart(LibraryPanel::Source source, const QString &part, const QString &footprint);
    // The same for a power symbol; it becomes the one P places.
    bool placePower(LibraryPanel::Source source, const QString &symbol);
    // P and the Power button: places again the power symbol placed last,
    // the chassis at first.
    bool placeLastPower();
    // The menu of the Power button's arrow, filled as it opens: the power
    // symbols with their drawings, the one P places ticked; the one chosen
    // is placed and becomes it.
    void fillPowerMenu(QMenu *menu);
    // The menu of the Line button's arrow, filled as it opens: the line
    // styles, then the widths, those of the lines chosen ticked, or of the
    // next lines with none chosen. One chosen goes to the lines chosen, and
    // to the next ones; with no line chosen, lines are drawn next.
    void fillLineMenu(QMenu *menu);
    // The menu of the Text button's arrow, filled as it opens: the letter
    // heights, that of the texts chosen ticked, or of the next texts with
    // none chosen. One chosen goes to the texts chosen, and to the next
    // ones; with no text chosen, texts are put down next.
    void fillTextMenu(QMenu *menu);
    // Puts the letter heights of texts on a sheet into 'menu', that of the
    // texts chosen checked, or the next one's with none chosen.
    void addTextHeights(QMenu *menu);
    // The diameters of the drill set of the project's rules, the one chosen
    // checked, and Other… for a diameter typed. Choosing one places holes of
    // it; with 'chosenHoles' it is given to the holes chosen instead.
    void fillHoleMenu(QMenu *menu, bool chosenHoles);
    // "No net", then the nets of the board, those of the power class first,
    // 'current' checked: choosing one calls 'choose' with it.
    void fillNetMenu(QMenu *menu, const std::optional<QString> &current,
                     const std::function<void(const QString &)> &choose);
    // "Both sides" (when 'both'), "Top" and "Bottom", 'current' checked:
    // choosing one calls 'choose' with it.
    void fillSidesMenu(QMenu *menu, const std::optional<CopperSides> &current, bool both,
                       const std::function<void(CopperSides)> &choose);
    // The Power button shows the power symbol P places; its own picture
    // while that symbol cannot be found.
    void updatePowerIcon();
    // Starts placing labels (see SheetEditor::startPlacingLabel()).
    bool placeLabel();
    // Starts placing no-connect marks (see SheetEditor::startPlacingNoConnect()).
    bool placeNoConnect();
    // Shows page 'page' of the project and, when 'fit', the view it was last
    // seen with, or fits the view to it when it has none yet.
    void showPage(int page, bool fit = true);
    // Shows the board in three dimensions on its tab, opened after the
    // board's if it was not; nothing of the board is edited meanwhile.
    void showBoard3d();
    // Closes that tab, and shows the board if it was shown.
    void closeBoard3d();
    // Puts the canvas back in its place, the tab left open.
    void leaveBoard3d();
    // The menu of the sheet shown, for a short right click at 'globalPos':
    // what is chosen can be turned, mirrored, deleted, copied, cut or
    // duplicated, and the text of what is under the cursor edited in place;
    // with nothing chosen, things are pasted, drawn and placed.
    void showSheetMenu(const QPoint &globalPos);
    // The menu of the board at 'globalPos': for a part, a text or the
    // outline; none on the empty board yet.
    void showBoardMenu(const QPoint &globalPos);

    // Shows a symbol or footprint file of the library on the canvas in the
    // place of the project and keeps watching it: the drawing follows every
    // save of the file. The project comes back with newProject(),
    // openProject() or a click on a tab.
    // Returns false, with the reason in the status bar, when the file cannot
    // be read; what was shown before stays.
    bool openLibraryFile(const QString &path);
    // Reads the shown file again. An unreadable file keeps the last drawing
    // on screen and puts the reason into the status bar.
    bool reloadLibraryFile();
    // Path of the shown library file; empty when there is none.
    QString libraryFilePath() const { return m_libraryPath; }
    LibraryViewItem *libraryItem() const { return m_libraryItem; }

    LibraryPanel *libraryPanel() const { return m_libraryPanel; }
    // Shows the library editor and in it the footprint of the part the
    // properties panel shows (propertiesPart()), else the one
    // chosen in the library panel, while the panel is in sight; a tab
    // already open on it is shown instead. With 'newOne' a new footprint is
    // opened; with no choice in sight the window comes as it was, empty at
    // first. Returns the editor shown, null for none. Something saved there
    // reloads the library.
    FootprintEditor *openFootprintEditor(bool newOne);
    // The same for the symbol of that part, or that power symbol, else of
    // the part, or the power symbol, chosen in the library panel; with
    // 'newOne' a new symbol. Null when none is opened.
    SymbolEditor *openSymbolEditor(bool newOne);
    // The same for that part, else the part chosen in the library panel;
    // with 'newOne' a new part.
    PartEditor *openPartEditor(bool newOne);
    // The library editor window; null while it is closed.
    LibraryEditor *libraryEditor() const;
    // What the properties panel shows that the library editor opens, while
    // the panel is in sight: a component chosen alone on a sheet (or units
    // of one part, of one designator), a part
    // chosen alone on the board, or a power symbol chosen alone on a sheet,
    // which has a symbol of its own and no part or footprint.
    struct ShownPart
    {
        // Its designator, or the power symbol's net name.
        QString name;
        QString part;
        QString footprint;
        // The power symbol's; empty for a part, whose symbol its part gives.
        QString symbol;
        bool power = false;
    };
    std::optional<ShownPart> propertiesPart() const;

    // The message last put into the status bar, beside the saved mark.
    QString statusText() const;

    // The built-in library with the user's over it, as last loaded.
    const MergedLibrary &library() const { return m_library; }
    // Reads both libraries again. What cannot be read is told in the status
    // bar and left out.
    void loadLibrary();

    // Names of commands the library editors have as well.
    static QString saveTitle();
    static QString saveAsTitle();
    static QString undoTitle();
    static QString redoTitle();
    static QString selectTitle();
    static QString selectAllTitle();
    static QString zoomInTitle();
    static QString zoomOutTitle();
    static QString fitDrawingTitle();
    // "2.54 mm": a grid step in the status bar and in a step's name.
    static QString gridStepText(Coord step);
    // An error or a warning in a box as well (Alerts::show()).
    void alert(const Alert &alert);

protected:
    void closeEvent(QCloseEvent *event) override;
    // The swatches of the paper's colours: the mouse over one previews it.
    bool eventFilter(QObject *watched, QEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    // The library editor window shown, made first when it is closed.
    LibraryEditor *showLibraryEditor();
    void createMenus();
    // A checkable item of 'menu' for the switch 'field' of the project:
    // turning it is one step of Undo, and it follows the design when that
    // changes.
    void addProjectSwitch(QMenu *menu, const QString &text, const char *name,
                          bool Project::*field);
    // The strip of tools over the canvas (see updateTools()): the menu, save,
    // undo and redo, the scale, the modes of the sheet in the middle and the
    // switches of the panels on the right. F10 opens the menu.
    void createToolBar();
    // The mode buttons show what the sheet or the board editor does now:
    // those of the sheet while a sheet is edited, those of the board while
    // the board is. The tools of each work only there.
    void updateTools();
    // Esc and the Select button go to the editor of the page shown.
    void cancelEditing();
    void chooseSelectTool();
    // Asks for the size of a rectangular board and makes the outline one.
    void makeRectangleBoard();
    // Runs the autoplacer over the parts beside the board and those chosen
    // (partsToPlace()), as one step; Esc or Stop in its progress box
    // stops it.
    void placeParts();
    // The two gates chosen on the sheet swapped (withGatesSwapped()) as one
    // step, the board updated too when it was in line with the schematic;
    // why not in the status bar.
    void swapChosenGates();
    // The inputs of the gate chosen on the sheet moved round by one
    // (withInputsTurnedRound()) as one step, the board updated too when it
    // was in line with the schematic.
    void swapChosenInputs();
    // The pins on the wires chosen on the sheet put in a group of pins of
    // class 'netClass' for each net (withPinGroup()), all as one step, or
    // with an empty class left to their nets'; why not in the status bar.
    void chooseWiresClass(const QString &netClass);
    // The class of the wires chosen on the sheet, as the menu of classes
    // marks it: of the group their pins are in, or their net's own.
    struct WiresClass
    {
        // The pins on them all have the same: 'netClass', or their net's
        // with 'ofNet'.
        bool known = false;
        bool ofNet = false;
        QString netClass;
        // The class of their nets (netClassOf()); empty when the nets have
        // different ones or no pin is on the wires.
        QString netsClass;
    };
    WiresClass chosenWiresClass() const;
    // A swap, 'swapped', made the step 'title' of the document, the
    // components 'ids' chosen; the tracks it took back to the ratsnest
    // counted in the status bar.
    void applySwap(const QString &title, const Design &swapped, const QSet<ObjectId> &ids);
    // The connections of the board shortened (connectionsShortened()) as
    // one step, while the board is in line with the schematic; what was
    // done in the status bar and in a box.
    void shortenConnections();
    // The same, with a progress box; what was done, or nothing when the
    // board is not in line or the document is read only.
    std::optional<Shortened> shortenedConnections();
    static QString shortenTitle();
    // The texts of the parts chosen on the board, of all the parts on it
    // when none is, moved off what they cover (withTextsClear()) as one
    // step; how many moved in the status bar.
    void moveTextsApart();
    static QString textsApartTitle();
    // The board is not in line with the schematic, so connections are not
    // shortened.
    static QString updateBoardFirstMessage();
    // What shortening did, in a line for the status bar.
    static QString shortenedText(const Shortened &done);
    // The same as rows of a report table (reportRow()).
    static QString shortenedRows(const Shortened &done);
    // Each change it made, a line each in the order made ("DD1.1 <-> DD2.3",
    // "DD3.2: inputs 1 <-> 2", "R5: turned over"), as plain text; empty for
    // none.
    static QString shortenedSteps(const Shortened &done);
    // 'details' as the text 'box' opens with its button More…; nothing
    // when empty.
    static void setDetails(QMessageBox &box, const QString &details);
    // A time taken, 'ms' milliseconds, as [hh:[mm:]]ss: "12.3", "5:07",
    // "1:05:07"; without 'tenths' "12" under a minute too.
    static QString durationText(qint64 ms, bool tenths = true);
    static QString swapGatesTitle();
    static QString swapInputsTitle();
    static QString wiresClassTitle();
    // Runs the autorouter over every net, or over the nets of what is chosen,
    // as one step; Esc or Stop in its progress box stops it.
    void routeBoard(bool chosen);
    // The box of what the last routing did (m_lastRouteReport).
    void showRouteReport();
    // The whole page, or the library file, fills the canvas; the board in
    // 3D, while shown, fills its view.
    void fitView();
    // What is drawn on the page, without the empty paper round it, or the
    // library file, fills the canvas; the board in 3D, while shown, its view.
    void fitDrawing();
    // The canvas shows millimetres as millimetres on the screen, as far as
    // the screen tells its size; the board in 3D, while shown, too.
    void showActualSize();
    // Help > About: the name and version of the program, the day of its
    // build, what it is, its license.
    void showAbout();
    // Opens help.html (AppSettings::helpFile()) in the browser.
    void showUserGuide();
    // Help > Reference: the window of part markings, made once and shown
    // again.
    void showReference();
    static QString aboutTitle();
    void createStatusBar();
    // Adds a checkable, mutually exclusive item to a menu.
    QAction *addChoice(QMenu *menu, QActionGroup *group, const QString &text, bool checked);

    void applyGridStyle(GridStyle style);
    void applyCursorStyle(CursorStyle style);
    // Adds to 'menu' the table of colours for the paper of the sheets; a
    // click on one closes 'closing'.
    void addBackgroundMenu(QMenu *menu, QMenu *closing);
    // Keeps 'color' as the paper of the sheets and shows it.
    void applySheetBackground(const QColor &color);
    // The canvas takes the paper of the sheets when a sheet is shown, black
    // under the board, white under a library file.
    void updateCanvasBackground();
    // The sheet shown, if one is, takes 'color' until the next
    // updateCanvasBackground().
    void previewSheetBackground(const QColor &color);
    // A sheet of the project is on the canvas, not the board or a library file.
    bool isSheetShown() const;
    void applyZoomCenterAndWarp(bool on);
    // Asks for the common folder of the project folders.
    void chooseProjectsFolder();
    void chooseScreenSize();
    // Keeps 'language' (a code, or empty for the system's) for the next
    // start, and says so.
    void setInterfaceLanguage(const QString &language);

    void autosaveProject();
    // After a project is opened: offers to take back the changes of a
    // session that did not end with a save, or drops them.
    void offerAutosave();
    void chooseNewProject();
    void chooseProjectToOpen();
    // Fills the menu of recent projects from the settings.
    void updateRecentMenu();
    // The name of the command that opens the last project.
    static QString lastProjectTitle();
    // Fills 'menu' with the recent projects and Clear list; with none, a
    // line that says so.
    void fillRecentMenu(QMenu *menu);
    // Opens a project from that menu; one that is gone leaves the list.
    void openRecentProject(const QString &path);
    // Opens 'path' once the open project may be left, and remembers its folder.
    void leaveAndOpenProject(const QString &path);
    // Both return true when the project was saved.
    bool saveProject();
    bool chooseProjectToSaveAs();
    // Writes 'revision' into the title block as one step, when it is
    // another.
    void setRevision(const QString &revision);
    // File > Export Gerber and drill files: asks the revision and writes it
    // into the project (setRevision()), so that the title block and the
    // archive's name agree; saves the project, writes the files and keeps a
    // version when the project changed since the last one. A box says it
    // is done, offering to start the next revision, or what went wrong.
    void exportGerberFiles();
    // File > Save version: asks what changed, saves the project when it is
    // not saved, and makes its next version (saveProjectVersion()). True
    // when the version was made.
    bool saveVersion();
    // Puts version 'number', the archive 'path', in place of the design as
    // one step, asking first whether to keep what changed since the newest
    // version as a version; written to disk only by saving.
    void restoreVersion(int number, const QString &path);
    // Opens version 'number' in a new window for reading (showVersionCopy()).
    void openVersionCopy(int number, const QString &path);
    // Lists how the project differs from version 'number', the archive
    // 'path', in the Differences panel, shown.
    void compareWithVersion(int number, const QString &path);
    // The same for how version 'laterNumber', the archive 'laterPath',
    // differs from version 'number', the archive 'path'.
    void compareVersions(int number, const QString &path, int laterNumber,
                         const QString &laterPath);
    // A difference chosen there: what it is about chosen on its sheet or on
    // the board, centred on a part moved.
    void showDifference(const DesignDifference &difference);
    // File > Update parts from library: the parts chosen in the dialog
    // (partDifferences(), withPartsUpdated()) as one step.
    void updatePartsFromLibrary();
    // File > Update board from schematic (boardUpdatedFromSchematic()):
    // the changes are shown first and made as one step, then the board.
    void updateBoardFromSchematic();
    // File > Project properties: what the dialog gives is one step.
    void editProjectProperties();
    // Puts the project on the canvas in the place of a library file.
    void showProject();
    // The key of page 'page' among the views: a sheet's id, or the board's key.
    QString pageViewKey(int page) const;
    // Keeps how the project page shown is looked at; nothing when a library
    // file is shown instead.
    void rememberView();
    // Shows the page as it was last looked at, or fitted when never yet.
    void showPageView();
    // Keeps the view shown and writes the views beside the project file,
    // when the project has one.
    void storeViews();
    // Brings the tabs and the drawing in line with the project's content.
    void projectChanged();
    // After a change of the content: the page shown stays shown when its
    // sheet has moved; when the sheet is gone, the one in its place is.
    void keepShownPage();
    void updateTitle();
    // Colours the background of the Save button red while something is not
    // saved.
    void updateSaveButton();
    // The connections still to be routed and all there are, in the status
    // bar while the board is shown.
    void updateUnrouted();
    // Puts 'text' into the status bar until the next one. Not
    // QStatusBar::showMessage(), which would hide the saved mark.
    void showStatus(const QString &text);

    // The print dialog (printProject()) opened on 'subject', the sheet shown
    // and the 3D view as it is; 'pdf' for Export to PDF on Enter.
    void printProjectAs(PrintSubject subject, bool pdf);
    void openLibraryFolder();
    // Shows the loaded libraries and the open project's in the panel.
    void updateLibraryPanel();
    // True when a sheet is shown to place on; else says so in the status bar.
    bool canPlace();
    // Before the part, or with 'powerSymbol' the power symbol, 'name' is
    // placed from the library: when the project keeps another version of it,
    // of its symbols or footprints (which the placed one would take), asks
    // to update it there first (UpdatePartsDialog::updated(), a step of its
    // own). False when the user cancels.
    bool askToUpdateFromLibrary(const QString &name, bool powerSymbol);
    // The library a part or power symbol of the panel is taken from.
    const Library &sourceLibrary(LibraryPanel::Source source) const;
    // Reads 'path' and puts it on the canvas; the common part of opening
    // and reloading.
    bool showLibraryFile(const QString &path);
    void watchLibraryFile();

    // Shows the sheet of the first of 'ids' with those of them on it chosen.
    void showComponents(const QSet<ObjectId> &ids);
    // Shows the board centred on the placements of 'components', each unit
    // finding its chip by designator, with them chosen; false when none of
    // them is on the board.
    bool showPlacements(const QList<Component> &components);
    // Undo or Redo of a step: its page is shown and what it touched chosen.
    void showStep(int page, const QSet<ObjectId> &ids);
    // A new step: written into the history of steps when it is kept.
    void recordStep(const QString &text, int page, const Design &before);
    // The canvas takes the grid step the project keeps for the page shown,
    // and a step chosen by the user goes into the project.
    void applyProjectGrid();
    void storeGridStep(Coord step);

    void showCursorPosition(Coord x, Coord y);
    void showGridStep(Coord step);

    CanvasView *m_canvas = nullptr;
    SheetTabs *m_sheetTabs = nullptr;
    ReferenceDialog *m_reference = nullptr;
    // In the place of the canvas while it is shown.
    Board3dView *m_board3d = nullptr;
    bool m_board3dShown = false;
    Document *m_document = nullptr;
    // Owned by the canvas scene.
    DesignViewItem *m_designItem = nullptr;
    SheetEditor *m_sheetEditor = nullptr;
    BoardEditor *m_boardEditor = nullptr;
    // The view is fitted to the page after the window is first shown.
    bool m_shownOnce = false;
    // The folder of the copy of a version shown, and its name for the title.
    std::unique_ptr<QTemporaryDir> m_versionFolder;
    QString m_versionTitle;
    QLabel *m_positionLabel = nullptr;
    QLabel *m_statusText = nullptr;
    QComboBox *m_gridStepBox = nullptr;
    QMenu *m_recentMenu = nullptr;

    QString m_libraryPath;
    // Owned by the canvas scene.
    LibraryViewItem *m_libraryItem = nullptr;
    QPointer<LibraryEditor> m_libraryEditor;
    // Writing the history of steps failed once: told in the status bar since.
    bool m_historyFailed = false;
    QTimer *m_autosaveTimer = nullptr;

    // How the pages of the open project were last looked at, and the key of
    // the page shown; none right after another project came, whose view is
    // not this one's.
    ProjectView m_views;
    QString m_shownViewKey;

    MergedLibrary m_library;
    // The power symbol P places: where it was taken from, and its name.
    LibraryPanel::Source m_lastPowerSource = LibraryPanel::Source::Library;
    QString m_lastPowerSymbol = QStringLiteral("chassis");
    LibraryPanel *m_libraryPanel = nullptr;
    QDockWidget *m_libraryDock = nullptr;
    PropertiesPanel *m_propertiesPanel = nullptr;
    QDockWidget *m_propertiesDock = nullptr;
    NetsPanel *m_netsPanel = nullptr;
    QDockWidget *m_netsDock = nullptr;
    ErcPanel *m_ercPanel = nullptr;
    QDockWidget *m_ercDock = nullptr;
    DrcPanel *m_drcPanel = nullptr;
    QDockWidget *m_drcDock = nullptr;
    BomPanel *m_bomPanel = nullptr;
    QDockWidget *m_bomDock = nullptr;
    VersionsPanel *m_versionsPanel = nullptr;
    QDockWidget *m_versionsDock = nullptr;
    DifferencesPanel *m_differencesPanel = nullptr;
    QDockWidget *m_differencesDock = nullptr;
    // File, Edit, View and Settings, behind the menu button: there is no
    // menu bar.
    QMenu *m_mainMenu = nullptr;
    // The mode buttons of the strip of tools, by the tool each stands for.
    QHash<int, QAction *> m_toolActions;
    // The actions that work only while a sheet is edited; the Select button
    // is not among them.
    QList<QAction *> m_sheetActions;
    // The mode buttons of the board, by the tool each stands for, and the
    // actions that work only while the board is edited.
    QHash<int, QAction *> m_boardToolActions;
    // What the last routing of the project open did, as its box shows it;
    // empty before one. Kept for this window only.
    QString m_lastRouteReport;
    QList<QAction *> m_boardActions;
    // The one button of the outline tools: it shows the mode on, else the
    // tool chosen last from its arrow.
    QToolButton *m_outlineButton = nullptr;
    QToolButton *m_saveButton = nullptr;
    QLabel *m_unroutedLabel = nullptr;
    // The band under the canvas of a copy of a version.
    QLabel *m_versionBand = nullptr;
    // The actions of the outline's button, and of those the ones stopped
    // while the outline is locked (all but drawing a copper area).
    QList<QAction *> m_outlineButtonActions;
    // The menu of the nets of a copper area just closed is open.
    bool m_zoneMenuOpen = false;
    QList<QAction *> m_outlineActions;

    QFileSystemWatcher *m_libraryWatcher = nullptr;
    // Delays the reload a little: editors often save in several steps.
    QTimer *m_reloadTimer = nullptr;
};

} // namespace ppcb
