#include "mainwindow.h"

#include "alerts.h"
#include "autoplace.h"
#include "gateswap.h"
#include "autoroute.h"
#include "board3dview.h"
#include "boardeditor.h"
#include "printdialog.h"
#include "bompanel.h"
#include "boardcopper.h"
#include "canvasview.h"
#include "designviewitem.h"
#include "differencespanel.h"
#include "drcpanel.h"
#include "ercpanel.h"
#include "document.h"
#include "footprinteditor.h"
#include "symboleditor.h"
#include "libraryeditor.h"
#include "libraryimport.h"
#include "parteditor.h"
#include "format.h"
#include "gerberexport.h"
#include "grid.h"
#include "language.h"
#include "librarypanel.h"
#include "measurement.h"
#include "netlist.h"
#include "paint.h"
#include "netspanel.h"
#include "outline.h"
#include "projectpropertiesdialog.h"
#include "propertiespanel.h"
#include "ratsnest.h"
#include "rectangleboarddialog.h"
#include "referencedialog.h"
#include "sheeteditor.h"
#include "sheettabs.h"
#include "swatches.h"
#include "textplace.h"
#include "toolicons.h"
#include "updater.h"
#include "version.h"
#include "updateboarddialog.h"
#include "updatepartsdialog.h"
#include "stephistory.h"
#include "projectversions.h"
#include "versionspanel.h"
#include "libraryviewitem.h"
#include "saveprojectdialog.h"
#include "schematicprint.h"
#include "screensizedialog.h"

#include <QAction>
#include <QApplication>
#include <QScreen>
#include <QToolBar>
#include <QActionGroup>
#include <QCloseEvent>
#include <QComboBox>
#include <QCursor>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDockWidget>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QDateTime>
#include <QInputDialog>
#include <QLineEdit>
#include <QWidgetAction>
#include <QGraphicsScene>
#include <QGridLayout>
#include <QIcon>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QElapsedTimer>
#include <QLocale>
#include <QMessageBox>
#include <QTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QProgressDialog>
#include <QPainter>
#include <QPixmap>
#include <QAbstractButton>
#include <QEventLoop>
#include <QPushButton>
#include <QShowEvent>
#include <QStatusBar>
#include <QStyle>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QUndoStack>
#include <QUrl>

#include <functional>
#include <QVBoxLayout>
#include <QWidgetAction>

#include <algorithm>

namespace ppcb {

namespace {

const int DEFAULT_WIDTH = 1100;
// The widths the Line button's arrow offers for lines on a sheet.
const Coord SHEET_LINE_WIDTHS[] = {150000, 200000, 250000, 350000, 500000};
const int DEFAULT_HEIGHT = 750;
// Wait after a change of the watched file before reading it, milliseconds.
const int RELOAD_DELAY_MS = 150;
const int MS_PER_MINUTE = 60 * 1000;
// The size Rectangular board offers for a board without an outline.
const Coord DEFAULT_BOARD_WIDTH = 100 * NM_PER_MM;
const Coord DEFAULT_BOARD_HEIGHT = 80 * NM_PER_MM;
// How long the autorouter runs before its progress box shows, milliseconds.
const int ROUTE_BOX_DELAY_MS = 500;
// The turning bar in the autorouter's progress box: its pictures, and how
// often it turns at most, in milliseconds, whatever the router asks.
const char SPINNER_FRAMES[] = "-\\|/";
const int SPINNER_STEP_MS = 200;
const int MS_PER_SECOND = 1000;
const int SECONDS_PER_MINUTE = 60;
const int MINUTES_PER_HOUR = 60;
// The question mark of a question asked before deleting much, in pixels.
const int QUESTION_PIXELS = 48;
// The gaps between the file buttons and Undo, and between the zoom buttons
// and the modes, in pixels.
const int GROUP_GAP = TOOL_ICON_SIZE;
// The table of the colours of the paper: its swatches, in pixels, and how
// many stand in a row. The one chosen has a frame in the selection colour.
const int SWATCH_WIDTH = 72;
const int SWATCH_HEIGHT = 45;
const int SWATCH_COLUMNS = 5;
const int SWATCH_EDGE = 3;
// The menu of the sheet stands out from the paper under it: a dark frame,
// the item under the mouse in the colour of the selection.
// The columns of the drills in the menu of a hole's diameter.
const int DRILL_MENU_COLUMNS = 3;

const char SHEET_MENU_STYLE[] =
    "QMenu { background: #ffffff; border: 1px solid #505050; padding: 2px; }"
    "QMenu::item { padding: 3px 20px 3px 10px; }"
    "QMenu::item:selected { background: %1; color: #ffffff; }"
    "QMenu::separator { height: 1px; background: #c8c8c8; margin: 2px 6px; }";

const char APP_TITLE[] = "PocketPCB";

// The count of unrouted connections: black, with a gap after it.
const char UNROUTED_STYLE[] = "QLabel { color: black; margin-right: 12px; }";
const char VERSION_BAND_STYLE[] =
    "QLabel { background-color: #f0b44a; color: #2b1d05; font-weight: bold; padding: 5px 10px; }";

// A piece of paper of 'color' with a wire and a symbol on it, edged in
// black so that a pale one stands out from the menu.
QPixmap paperSwatch(const QColor &color)
{
    QPixmap pixmap(SWATCH_WIDTH, SWATCH_HEIGHT);
    pixmap.fill(color);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const int middle = SWATCH_HEIGHT / 2;
    painter.setPen(QPen(paintcolor::wire(), 2));
    painter.drawLine(4, middle, SWATCH_WIDTH / 2, middle);
    painter.setPen(QPen(paintcolor::symbol(), 2));
    painter.drawRect(SWATCH_WIDTH / 2, middle - SWATCH_HEIGHT / 4, SWATCH_WIDTH / 3,
                     SWATCH_HEIGHT / 2);
    painter.setPen(QPen(Qt::black, SWATCH_EDGE, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    painter.setBrush(Qt::NoBrush);
    const qreal inset = SWATCH_EDGE / 2.0;
    painter.drawRect(QRectF(inset, inset, SWATCH_WIDTH - SWATCH_EDGE, SWATCH_HEIGHT - SWATCH_EDGE));
    return pixmap;
}

// A row of a report box: a name and its value, white on 'color' when it is
// set. The colours as attributes: the rich text of a label does not take
// them from a cell's style.
QString reportRow(const QString &name, const QString &value, const QColor &color = QColor())
{
    const auto inked = [&color](const QString &text) {
        return color.isValid() ? QStringLiteral("<font color=\"%1\">%2</font>")
                                     .arg(QColor(Qt::white).name(), text)
                               : text;
    };
    const QString ground =
        color.isValid() ? QStringLiteral(" bgcolor=\"%1\"").arg(color.name()) : QString();
    return QStringLiteral("<tr><td%3>%1</td><td align=\"right\"%3>&nbsp;%2</td></tr>")
        .arg(inked(name.toHtmlEscaped() + QLatin1Char(':')), inked(value), ground);
}

// The rows of a report box (reportRow()) as its table.
QString reportTable(const QString &rows)
{
    return QStringLiteral("<table cellspacing=\"0\" cellpadding=\"2\">") + rows
           + QStringLiteral("</table>");
}

// Lets the program paint and take events in the middle of a search that has
// the progress box 'box'; false when Stop was pressed. The box keeps clicks
// and keys off the window only once it is shown (ROUTE_BOX_DELAY_MS): till
// then they wait, or a second click would start the search inside itself.
bool goesOn(const QProgressDialog &box)
{
    QCoreApplication::processEvents(box.isVisible() ? QEventLoop::AllEvents
                                                    : QEventLoop::ExcludeUserInputEvents);
    return !box.wasCanceled();
}

// A line of a report box above its table, ended with a full stop.
QString reportLine(const QString &text)
{
    return QStringLiteral("<p>%1.</p>").arg(text.toHtmlEscaped());
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    m_canvas = new CanvasView(this);
    m_canvas->setGridStyle(AppSettings::gridStyle());
    m_canvas->setCursorStyle(AppSettings::cursorStyle());
    m_canvas->setZoomCenterAndWarp(AppSettings::zoomCenterAndWarp());

    m_document = new Document(this);
    m_document->setBackupCount(AppSettings::backupCount());
    m_autosaveTimer = new QTimer(this);
    connect(m_autosaveTimer, &QTimer::timeout, this, &MainWindow::autosaveProject);
    if (AppSettings::autosaveMinutes() > 0)
        m_autosaveTimer->start(AppSettings::autosaveMinutes() * MS_PER_MINUTE);
    m_designItem = new DesignViewItem(m_document, m_canvas->scene()->sceneRect());
    m_canvas->scene()->addItem(m_designItem);
    m_sheetEditor = new SheetEditor(m_document, m_canvas, this);
    m_boardEditor = new BoardEditor(m_document, m_canvas, this);

    // The pages of the project as tabs over the canvas.
    m_sheetTabs = new SheetTabs(m_document, m_sheetEditor, this);
    QWidget *central = new QWidget(this);
    QVBoxLayout *layout = new QVBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    // Under the canvas of a copy of a version, a band saying so.
    m_versionBand = new QLabel(central);
    m_versionBand->setObjectName(QStringLiteral("versionBand"));
    m_versionBand->setStyleSheet(QLatin1String(VERSION_BAND_STYLE));
    m_versionBand->hide();
    m_board3d = new Board3dView(m_document, central);
    m_board3d->hide();
    layout->addWidget(m_sheetTabs);
    layout->addWidget(m_canvas);
    layout->addWidget(m_board3d);
    layout->addWidget(m_versionBand);
    setCentralWidget(central);
    // Another project opened in the window is not the copy.
    connect(m_document, &Document::designReset, this,
            [this] { m_versionBand->setVisible(m_document->isReadOnly()); });
    connect(m_sheetTabs, &SheetTabs::pageChosen, this, [this](int page) { showPage(page); });
    connect(m_sheetTabs, &SheetTabs::board3dChosen, this, &MainWindow::showBoard3d);
    connect(m_sheetTabs, &SheetTabs::board3dClosed, this, &MainWindow::closeBoard3d);
    connect(m_sheetTabs, &SheetTabs::alert, this, &MainWindow::alert);
    connect(m_sheetTabs, &SheetTabs::backgroundWanted, this, [this](QMenu *menu) {
        // All the menus it is in close: View > Sheet is two deep.
        QMenu *outermost = menu;
        while (QMenu *parent = qobject_cast<QMenu *>(outermost->parentWidget()))
            outermost = parent;
        addBackgroundMenu(menu, outermost);
    });
    // Another project opened starts without it; the page it shows is
    // settled after the reset (see projectChanged()).
    connect(m_document, &Document::designReset, this, [this] {
        m_sheetTabs->setBoard3dOpen(false);
        leaveBoard3d();
    });

    m_designItem->setEditor(m_sheetEditor);
    m_designItem->setBoardEditor(m_boardEditor);
    m_designItem->setDrawingCoordinatesShown(AppSettings::drawingCoordinatesShown());
    m_designItem->setRatsnestArcs(AppSettings::ratsnestArcs());
    connect(m_sheetEditor, &SheetEditor::changed, this, [this] { m_designItem->update(); });
    connect(m_boardEditor, &BoardEditor::changed, this, [this] { m_designItem->update(); });
    connect(m_boardEditor, &BoardEditor::message, this, &MainWindow::showStatus);
    connect(m_boardEditor, &BoardEditor::alert, this, &MainWindow::alert);
    // Queued: the menu opens after the click that closed the area is done.
    connect(
        m_boardEditor, &BoardEditor::zoneNetWanted, this,
        [this] {
            // A double click on the first corner asks twice: one menu.
            if (m_zoneMenuOpen)
                return;
            m_zoneMenuOpen = true;
            QMenu menu(this);
            fillNetMenu(&menu, std::nullopt,
                        [this](const QString &name) { m_boardEditor->closeZone(name); });
            menu.exec(QCursor::pos());
            m_zoneMenuOpen = false;
        },
        Qt::QueuedConnection);
    connect(m_sheetEditor, &SheetEditor::message, this, &MainWindow::showStatus);
    connect(m_document, &Document::stepApplied, this, &MainWindow::showStep);
    connect(m_document, &Document::stepMade, this, &MainWindow::recordStep);
    // The part being placed follows the cursor.
    connect(m_canvas, &CanvasView::cursorMoved, m_sheetEditor,
            [this](Coord x, Coord y) { m_sheetEditor->hover(Point{x, y}); });
    // The side of the board outline being drawn follows it too.
    connect(m_canvas, &CanvasView::cursorMoved, m_boardEditor,
            [this](Coord x, Coord y) { m_boardEditor->hover(Point{x, y}); });
    // A short right click ends placing and drawing wires, as Esc does; else
    // it opens the menu of the sheet. On the board it closes the outline or
    // the copper area drawn, once it has three corners, and ends drawing
    // anything else.
    connect(m_canvas, &CanvasView::contextMenuRequested, this, [this](const QPoint &globalPos) {
        // On the board it ends placing holes too.
        if (m_boardEditor->isActive()) {
            if (m_boardEditor->closeOutline())
                return;
            if (m_boardEditor->isDrawing())
                m_boardEditor->cancel();
            else
                showBoardMenu(globalPos);
        } else if (m_sheetEditor->isPlacing() || m_sheetEditor->isWiring()
                   || m_sheetEditor->tool() == SheetEditor::Tool::Text) {
            m_sheetEditor->cancel();
        } else {
            showSheetMenu(globalPos);
        }
    });
    connect(m_document, &Document::designChanged, this, &MainWindow::projectChanged);
    connect(m_document, &Document::modifiedChanged, this, &MainWindow::updateTitle);
    // The title block shows the date of the last save.
    connect(m_document, &Document::savedDateChanged, this, [this] { m_designItem->update(); });
    connect(m_document, &Document::changeRefused, this,
            [this] { showStatus(Document::readOnlyMessage()); });

    m_libraryWatcher = new QFileSystemWatcher(this);
    m_reloadTimer = new QTimer(this);
    m_reloadTimer->setSingleShot(true);
    m_reloadTimer->setInterval(RELOAD_DELAY_MS);
    connect(m_libraryWatcher, &QFileSystemWatcher::fileChanged, m_reloadTimer,
            qOverload<>(&QTimer::start));
    connect(m_reloadTimer, &QTimer::timeout, this, &MainWindow::reloadLibraryFile);

    m_libraryPanel = new LibraryPanel(this);
    m_libraryDock = new QDockWidget(LibraryPanel::libraryTitle(), this);
    // The name keeps the dock's place in the saved window state.
    m_libraryDock->setObjectName(QStringLiteral("libraryDock"));
    m_libraryDock->setWidget(m_libraryPanel);
    addDockWidget(Qt::RightDockWidgetArea, m_libraryDock);
    // The properties of what is chosen, under the library.
    m_propertiesPanel = new PropertiesPanel(m_document, m_sheetEditor, m_boardEditor, this);
    m_propertiesDock = new QDockWidget(PropertiesPanel::propertiesTitle(), this);
    m_propertiesDock->setObjectName(QStringLiteral("propertiesDock"));
    m_propertiesDock->setWidget(m_propertiesPanel);
    splitDockWidget(m_libraryDock, m_propertiesDock, Qt::Vertical);
    // The table of nets, under the properties.
    m_netsPanel = new NetsPanel(m_document, m_sheetEditor, this);
    m_netsDock = new QDockWidget(NetsPanel::netsTitle(), this);
    m_netsDock->setObjectName(QStringLiteral("netsDock"));
    m_netsDock->setWidget(m_netsPanel);
    splitDockWidget(m_propertiesDock, m_netsDock, Qt::Vertical);
    // The problems of the rules check, under the nets.
    m_ercPanel = new ErcPanel(m_document, m_sheetEditor, this);
    m_ercDock = new QDockWidget(ErcPanel::ercTitle(), this);
    m_ercDock->setObjectName(QStringLiteral("ercDock"));
    m_ercDock->setWidget(m_ercPanel);
    splitDockWidget(m_netsDock, m_ercDock, Qt::Vertical);
    // The problems of the board's rules check, under those of the sheets;
    // hidden until asked for.
    m_drcPanel = new DrcPanel(m_document, m_boardEditor, this);
    m_drcDock = new QDockWidget(DrcPanel::drcTitle(), this);
    m_drcDock->setObjectName(QStringLiteral("drcDock"));
    m_drcDock->setWidget(m_drcPanel);
    splitDockWidget(m_ercDock, m_drcDock, Qt::Vertical);
    m_drcDock->hide();
    // The BOM, under the problems; hidden until asked for.
    m_bomPanel = new BomPanel(m_document, this);
    m_bomDock = new QDockWidget(BomPanel::bomTitle(), this);
    m_bomDock->setObjectName(QStringLiteral("bomDock"));
    m_bomDock->setWidget(m_bomPanel);
    splitDockWidget(m_drcDock, m_bomDock, Qt::Vertical);
    m_bomDock->hide();
    // The versions of the project, under the BOM; hidden until asked for.
    m_versionsPanel = new VersionsPanel(m_document, this);
    m_versionsDock = new QDockWidget(VersionsPanel::versionsTitle(), this);
    m_versionsDock->setObjectName(QStringLiteral("versionsDock"));
    m_versionsDock->setWidget(m_versionsPanel);
    splitDockWidget(m_bomDock, m_versionsDock, Qt::Vertical);
    m_versionsDock->hide();
    // How the project differs from a version, under the versions; hidden
    // until a version is compared.
    m_differencesPanel = new DifferencesPanel(m_document, this);
    m_differencesDock = new QDockWidget(DifferencesPanel::differencesTitle(), this);
    m_differencesDock->setObjectName(QStringLiteral("differencesDock"));
    m_differencesDock->setWidget(m_differencesPanel);
    splitDockWidget(m_versionsDock, m_differencesDock, Qt::Vertical);
    m_differencesDock->hide();
    setStyleSheet(panelButtonStyle(QStringLiteral("QDockWidget")));
    connect(m_versionsPanel, &VersionsPanel::restoreRequested, this, &MainWindow::restoreVersion);
    connect(m_versionsPanel, &VersionsPanel::openRequested, this, &MainWindow::openVersionCopy);
    connect(m_versionsPanel, &VersionsPanel::compareRequested, this,
            &MainWindow::compareWithVersion);
    connect(m_versionsPanel, &VersionsPanel::compareTwoRequested, this,
            &MainWindow::compareVersions);
    connect(m_differencesPanel, &DifferencesPanel::differenceChosen, this,
            &MainWindow::showDifference);
    connect(m_bomPanel, &BomPanel::componentsChosen, this, &MainWindow::showComponents);
    // A problem chosen there is shown: its sheet, centred on it, with what
    // it is about chosen; a missing value is typed in at once.
    connect(m_ercPanel, &ErcPanel::problemChosen, this, [this](const ErcProblem &problem) {
        showPage(problem.sheet);
        m_canvas->setView(toMm(problem.at), m_canvas->pixelsPerMm());
        m_sheetEditor->setSelection({problem.object});
        if (problem.kind == ErcKind::EmptyValue)
            m_sheetEditor->editInPlace(problem.object);
    });
    // The rings on the sheet go with the panel.
    connect(m_ercDock->toggleViewAction(), &QAction::toggled, this,
            [this](bool shown) { m_designItem->setErcMarksShown(shown); });
    // A problem of the board chosen is shown: the board, centred on it,
    // with what it is about chosen; Check shows the board.
    connect(m_drcPanel, &DrcPanel::problemChosen, this, [this](const DrcProblem &problem) {
        if (m_designItem->page() != m_designItem->boardPage())
            showPage(m_designItem->boardPage());
        m_canvas->setView(toMm(problem.at), m_canvas->pixelsPerMm());
        m_boardEditor->setChosen(DrcPanel::problemObjects(problem));
    });
    connect(m_drcPanel, &DrcPanel::checkRequested, this, [this] {
        if (m_designItem->page() != m_designItem->boardPage())
            showPage(m_designItem->boardPage());
    });
    connect(m_drcDock->toggleViewAction(), &QAction::toggled, this,
            [this](bool shown) { m_designItem->setDrcMarksShown(shown); });
    // A net chosen there is shown: on the first sheet it is on, unless the
    // sheet shown has it.
    connect(m_netsPanel, &NetsPanel::netChosen, this, [this](const QString &name) {
        const Design &design = m_document->design();
        for (const Net &net : m_sheetEditor->nets()) {
            if (net.name != name)
                continue;
            const QList<int> sheets = netSheets(net, design.schematic);
            if (!sheets.isEmpty() && !sheets.contains(m_designItem->page()))
                showPage(sheets.first());
            return;
        }
    });
    connect(m_libraryPanel, &LibraryPanel::reloadRequested, this, &MainWindow::loadLibrary);
    connect(m_libraryPanel, &LibraryPanel::placeRequested, this, &MainWindow::placePart);
    connect(m_libraryPanel, &LibraryPanel::placePowerRequested, this, &MainWindow::placePower);
    // A component double-clicked on the sheet is shown in the panel: its
    // part, with its footprint below the list.
    connect(m_sheetEditor, &SheetEditor::componentOpened, m_libraryPanel,
            &LibraryPanel::showProjectPart);
    // A part dragged out of the panel is placed the same way: it follows the
    // mouse, R and X turn it, and letting go over the sheet puts it down and
    // placing goes on; letting go anywhere else calls it off.
    connect(m_libraryPanel, &LibraryPanel::dragStarted, this, &MainWindow::placePart);
    connect(m_libraryPanel, &LibraryPanel::powerDragStarted, this, &MainWindow::placePower);
    connect(m_libraryPanel, &LibraryPanel::dragMoved, this, [this](const QPoint &at) {
        if (m_sheetEditor->isPlacing())
            m_canvas->followGlobalPos(at);
    });
    connect(m_libraryPanel, &LibraryPanel::dragEnded, this, [this](const QPoint &at) {
        if (!m_sheetEditor->isPlacing())
            return;
        QPointF scenePos;
        if (m_canvas->sceneAtGlobal(at, scenePos))
            m_sheetEditor->press(scenePos, false);
        else
            m_sheetEditor->stopPlacing();
    });

    createMenus();
    createToolBar();
    createStatusBar();
    loadLibrary();
    projectChanged();
    updateTitle();

    resize(DEFAULT_WIDTH, DEFAULT_HEIGHT);
    // Both do nothing when given data that was never saved.
    restoreGeometry(AppSettings::windowGeometry());
    restoreState(AppSettings::windowState());
    // The window may come back full screen.
    if (QAction *fullScreen = findChild<QAction *>(QStringLiteral("actionFullScreen")))
        fullScreen->setChecked(isFullScreen());
    m_designItem->setErcMarksShown(!m_ercDock->isHidden());
    m_designItem->setDrcMarksShown(!m_drcDock->isHidden());
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    // The library editor first: it may keep the window open.
    if (!m_libraryEditor.isNull() && !m_libraryEditor->close()) {
        event->ignore();
        return;
    }
    if (!confirmLeavingProject()) {
        event->ignore();
        return;
    }
    // A copy of a version keeps nothing: the window of the project does.
    if (m_document->isReadOnly()) {
        QMainWindow::closeEvent(event);
        return;
    }
    storeViews();
    AppSettings::setWindowGeometry(saveGeometry());
    AppSettings::setWindowState(saveState());
    QMainWindow::closeEvent(event);
}

void MainWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);
    if (m_shownOnce)
        return;
    m_shownOnce = true;
    // Once the window has been laid out and the canvas knows its size.
    QTimer::singleShot(0, this, [this] {
        if (m_designItem->isVisible())
            showPageView();
    });
}

void MainWindow::addProjectSwitch(QMenu *menu, const QString &text, const char *name,
                                  bool Project::*field)
{
    QAction *action = menu->addAction(text);
    action->setObjectName(QLatin1String(name));
    action->setCheckable(true);
    connect(action, &QAction::triggered, this, [this, action, field](bool on) {
        Design design = m_document->design();
        design.project.*field = on;
        m_document->change(action->text(), design);
    });
    const auto show = [this, action, field] {
        action->setChecked(m_document->design().project.*field);
    };
    connect(m_document, &Document::designChanged, action, show);
    connect(m_document, &Document::designReset, action, show);
}

void MainWindow::createMenus()
{
    m_mainMenu = new QMenu(this);
    QMenu *fileMenu = m_mainMenu->addMenu(tr("&File"));

    QAction *newAction = fileMenu->addAction(tr("&New project"));
    newAction->setObjectName(QStringLiteral("actionNewProject"));
    newAction->setShortcut(QKeySequence::New);
    connect(newAction, &QAction::triggered, this, &MainWindow::chooseNewProject);

    QAction *openAction = fileMenu->addAction(tr("&Open project") + QStringLiteral("…"));
    openAction->setObjectName(QStringLiteral("actionOpenProject"));
    openAction->setShortcut(QKeySequence::Open);
    connect(openAction, &QAction::triggered, this, &MainWindow::chooseProjectToOpen);

    QAction *lastAction = fileMenu->addAction(lastProjectTitle());
    lastAction->setObjectName(QStringLiteral("actionOpenLastProject"));
    lastAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_O));
    connect(lastAction, &QAction::triggered, this, &MainWindow::openLastProject);

    m_recentMenu = fileMenu->addMenu(tr("Recent projects"));
    m_recentMenu->setObjectName(QStringLiteral("menuRecentProjects"));
    m_recentMenu->setToolTipsVisible(true);
    // The list may change in another window of the program as well.
    connect(fileMenu, &QMenu::aboutToShow, this, &MainWindow::updateRecentMenu);
    updateRecentMenu();

    QAction *saveAction = fileMenu->addAction(saveTitle());
    saveAction->setObjectName(QStringLiteral("actionSaveProject"));
    saveAction->setShortcut(QKeySequence::Save);
    connect(saveAction, &QAction::triggered, this, &MainWindow::saveProject);

    QAction *saveAsAction = fileMenu->addAction(saveAsTitle() + QStringLiteral("…"));
    saveAsAction->setObjectName(QStringLiteral("actionSaveProjectAs"));
    saveAsAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S));
    connect(saveAsAction, &QAction::triggered, this, &MainWindow::chooseProjectToSaveAs);
    QAction *versionAction = fileMenu->addAction(tr("Save version") + QStringLiteral("…"));
    versionAction->setObjectName(QStringLiteral("actionSaveVersion"));
    connect(versionAction, &QAction::triggered, this, &MainWindow::saveVersion);
    fileMenu->addSeparator();

    QAction *printAction = fileMenu->addAction(printSchematicTitle() + QStringLiteral("…"));
    printAction->setObjectName(QStringLiteral("actionPrintSchematic"));
    printAction->setShortcut(QKeySequence::Print);
    connect(printAction, &QAction::triggered, this,
            [this] { printProjectAs(PrintSubject::Schematic, false); });
    QAction *pdfAction = fileMenu->addAction(exportSchematicPdfTitle());
    pdfAction->setObjectName(QStringLiteral("actionExportSchematicPdf"));
    connect(pdfAction, &QAction::triggered, this,
            [this] { printProjectAs(PrintSubject::Schematic, true); });
    QAction *boardPrintAction = fileMenu->addAction(printBoardTitle() + QStringLiteral("…"));
    boardPrintAction->setObjectName(QStringLiteral("actionPrintBoard"));
    connect(boardPrintAction, &QAction::triggered, this, [this] {
        printProjectAs(m_board3dShown ? PrintSubject::Board3d : PrintSubject::Board, false);
    });
    QAction *gerberAction = fileMenu->addAction(exportGerberTitle());
    gerberAction->setObjectName(QStringLiteral("actionExportGerber"));
    connect(gerberAction, &QAction::triggered, this, &MainWindow::exportGerberFiles);
    fileMenu->addSeparator();

    QAction *propertiesAction =
        fileMenu->addAction(ProjectPropertiesDialog::title() + QStringLiteral("…"));
    propertiesAction->setObjectName(QStringLiteral("actionProjectProperties"));
    connect(propertiesAction, &QAction::triggered, this, &MainWindow::editProjectProperties);
    QAction *updatePartsAction =
        fileMenu->addAction(UpdatePartsDialog::title() + QStringLiteral("…"));
    updatePartsAction->setObjectName(QStringLiteral("actionUpdateParts"));
    connect(updatePartsAction, &QAction::triggered, this, &MainWindow::updatePartsFromLibrary);
    QAction *updateBoardAction =
        fileMenu->addAction(UpdateBoardDialog::title() + QStringLiteral("…"));
    updateBoardAction->setObjectName(QStringLiteral("actionUpdateBoard"));
    updateBoardAction->setShortcut(QKeySequence(Qt::Key_F8));
    connect(updateBoardAction, &QAction::triggered, this, &MainWindow::updateBoardFromSchematic);
    fileMenu->addSeparator();

    QAction *libraryFolderAction = fileMenu->addAction(tr("Open library folder"));
    libraryFolderAction->setObjectName(QStringLiteral("actionOpenLibraryFolder"));
    connect(libraryFolderAction, &QAction::triggered, this, &MainWindow::openLibraryFolder);
    QAction *importLibraryAction =
        fileMenu->addAction(LibraryEditor::importLibraryTitle() + QStringLiteral("…"));
    importLibraryAction->setObjectName(QStringLiteral("actionImportLibrary"));
    connect(importLibraryAction, &QAction::triggered, this, [this] {
        alert(LibraryEditor::importLibrary(this));
        loadLibrary();
    });
    QAction *exportLibraryAction =
        fileMenu->addAction(LibraryEditor::exportLibraryTitle() + QStringLiteral("…"));
    exportLibraryAction->setObjectName(QStringLiteral("actionExportLibrary"));
    connect(exportLibraryAction, &QAction::triggered, this,
            [this] { alert(LibraryEditor::exportUserLibrary(this)); });
    fileMenu->addSeparator();

    QAction *quitAction = fileMenu->addAction(tr("&Quit"));
    quitAction->setObjectName(QStringLiteral("actionQuit"));
    quitAction->setShortcut(QKeySequence::Quit);
    connect(quitAction, &QAction::triggered, this, &QWidget::close);

    // The stack's own actions: they carry the name of the step ("Undo Move")
    // and switch themselves off when there is nothing to undo.
    QMenu *editMenu = m_mainMenu->addMenu(tr("&Edit"));
    QAction *undoAction = m_document->undoStack()->createUndoAction(this, undoTitle());
    undoAction->setObjectName(QStringLiteral("actionUndo"));
    undoAction->setShortcut(QKeySequence::Undo);
    editMenu->addAction(undoAction);
    QAction *redoAction = m_document->undoStack()->createRedoAction(this, redoTitle());
    redoAction->setObjectName(QStringLiteral("actionRedo"));
    redoAction->setShortcut(QKeySequence::Redo);
    editMenu->addAction(redoAction);
    editMenu->addSeparator();

    const auto addEditAction = [this, editMenu](const QString &text, const char *name,
                                                const QKeySequence &key, auto slot) {
        QAction *action = editMenu->addAction(text);
        action->setObjectName(QLatin1String(name));
        action->setShortcut(key);
        connect(action, &QAction::triggered, m_sheetEditor, slot);
        return action;
    };
    QAction *copyAction =
        addEditAction(SheetEditor::actionName(SheetEditor::Action::Copy), "actionCopy",
                      QKeySequence::Copy, &SheetEditor::copySelection);
    addEditAction(SheetEditor::actionName(SheetEditor::Action::Cut), "actionCut",
                  QKeySequence::Cut, &SheetEditor::cutSelection);
    QAction *pasteAction =
        addEditAction(SheetEditor::actionName(SheetEditor::Action::Paste), "actionPaste",
                      QKeySequence::Paste, &SheetEditor::paste);
    QAction *duplicateAction =
        addEditAction(SheetEditor::actionName(SheetEditor::Action::Duplicate), "actionDuplicate",
                      QKeySequence(Qt::CTRL | Qt::Key_D), &SheetEditor::duplicateSelection);
    // On the board the holes and texts chosen; the sheet editor has no sheet then.
    connect(copyAction, &QAction::triggered, this, [this] {
        if (m_boardEditor->isActive())
            m_boardEditor->copyChosen();
    });
    connect(pasteAction, &QAction::triggered, this, [this] {
        if (m_boardEditor->isActive())
            m_boardEditor->paste();
    });
    connect(duplicateAction, &QAction::triggered, this, [this] {
        if (m_boardEditor->isActive())
            m_boardEditor->duplicateChosen();
    });
    editMenu->addSeparator();
    QAction *powerAction = editMenu->addAction(tr("Place power symbol"));
    powerAction->setObjectName(QStringLiteral("actionPlacePower"));
    powerAction->setShortcut(QKeySequence(Qt::Key_P));
    connect(powerAction, &QAction::triggered, this, &MainWindow::placeLastPower);
    QAction *labelAction = editMenu->addAction(tr("Place label"));
    labelAction->setObjectName(QStringLiteral("actionPlaceLabel"));
    labelAction->setShortcut(QKeySequence(Qt::Key_L));
    connect(labelAction, &QAction::triggered, this, &MainWindow::placeLabel);
    QAction *noConnectAction = editMenu->addAction(tr("Place no-connect mark"));
    noConnectAction->setObjectName(QStringLiteral("actionPlaceNoConnect"));
    noConnectAction->setShortcut(QKeySequence(Qt::Key_X));
    connect(noConnectAction, &QAction::triggered, this, &MainWindow::placeNoConnect);
    // Wire pads for the off-board parts, from the library when the project
    // lacks the part.
    QAction *contactsAction =
        editMenu->addAction(SheetEditor::actionName(SheetEditor::Action::PlaceContacts));
    contactsAction->setObjectName(QStringLiteral("actionPlaceContacts"));
    connect(contactsAction, &QAction::triggered, this,
            [this] { m_sheetEditor->placeContacts(m_library.items); });
    // Every designator anew, by GOST 2.702, as one step.
    QAction *renumberAction = editMenu->addAction(tr("Renumber designators"));
    renumberAction->setObjectName(QStringLiteral("actionRenumber"));
    connect(renumberAction, &QAction::triggered, this, [this, renumberAction] {
        m_document->change(renumberAction->text(), renumbered(m_document->design()));
    });
    QAction *swapGatesAction = editMenu->addAction(swapGatesTitle());
    swapGatesAction->setObjectName(QStringLiteral("actionSwapGates"));
    connect(swapGatesAction, &QAction::triggered, this, &MainWindow::swapChosenGates);
    QAction *swapInputsAction = editMenu->addAction(swapInputsTitle());
    swapInputsAction->setObjectName(QStringLiteral("actionSwapInputs"));
    connect(swapInputsAction, &QAction::triggered, this, &MainWindow::swapChosenInputs);
    // The class the wires chosen are routed in on the board: a class of
    // the project, or the net's own; made when it opens, as the classes
    // change.
    QMenu *wiresClassMenu = editMenu->addMenu(wiresClassTitle());
    wiresClassMenu->menuAction()->setObjectName(QStringLiteral("actionWiresClass"));
    connect(wiresClassMenu, &QMenu::aboutToShow, this, [this, wiresClassMenu] {
        wiresClassMenu->clear();
        const Design &design = m_document->design();
        const WiresClass current = chosenWiresClass();
        for (const NetClass &netClass : design.project.netClasses) {
            const QString name = netClass.name;
            QAction *choice = wiresClassMenu->addAction(name);
            choice->setCheckable(true);
            choice->setChecked(current.known && !current.ofNet && current.netClass == name);
            connect(choice, &QAction::triggered, this, [this, name] { chooseWiresClass(name); });
        }
        wiresClassMenu->addSeparator();
        QString ofNet = tr("The net's class");
        if (!current.netsClass.isEmpty())
            ofNet += QStringLiteral(" (") + current.netsClass + QLatin1Char(')');
        QAction *netsChoice = wiresClassMenu->addAction(ofNet);
        netsChoice->setCheckable(true);
        netsChoice->setChecked(current.known && current.ofNet);
        connect(netsChoice, &QAction::triggered, this, [this] { chooseWiresClass(QString()); });
    });
    addEditAction(SheetEditor::actionName(SheetEditor::Action::Wire), "actionWire",
                  QKeySequence(Qt::Key_W), &SheetEditor::startWiring);
    addEditAction(tr("Draw bus"), "actionBus", QKeySequence(Qt::Key_B),
                  &SheetEditor::startDrawingBus);
    // Lines that connect nothing: mechanical links, frames.
    addEditAction(tr("Draw line"), "actionDrawSheetLine", QKeySequence(),
                  &SheetEditor::startDrawingLines);
    addEditAction(tr("Place text"), "actionPlaceSheetText", QKeySequence(),
                  &SheetEditor::startPlacingTexts);
    QAction *cornerAction =
        addEditAction(tr("Turn the wire corner the other way"), "actionWireCorner",
                      QKeySequence(Qt::Key_Space), &SheetEditor::swapWireCorner);
    // On the board it turns the corner of the track being laid.
    connect(cornerAction, &QAction::triggered, this, [this] {
        if (m_boardEditor->isActive())
            m_boardEditor->swapTrackCorner();
    });
    QAction *slantAction = addEditAction(tr("Slant the wire corner"), "actionWireSlant",
                                         QKeySequence(Qt::Key_Slash),
                                         &SheetEditor::toggleWireSlant);
    // The key of '/' gives '.' on the Russian layout, which Qt does not take
    // for '/' as it takes Latin letters for the shortcuts on other layouts.
    slantAction->setShortcuts({QKeySequence(Qt::Key_Slash), QKeySequence(Qt::Key_Period)});
    editMenu->addSeparator();
    QAction *rotateAction =
        addEditAction(SheetEditor::actionName(SheetEditor::Action::Rotate), "actionRotate",
                      QKeySequence(Qt::Key_R), &SheetEditor::rotateSelection);
    // On the board the placements chosen turn; the sheet editor has no sheet then.
    connect(rotateAction, &QAction::triggered, this, [this] {
        if (m_boardEditor->isActive())
            m_boardEditor->rotateChosen();
    });
    addEditAction(SheetEditor::actionName(SheetEditor::Action::Mirror), "actionMirror",
                  QKeySequence(Qt::Key_M), &SheetEditor::mirrorSelection);
    addEditAction(SheetEditor::actionName(SheetEditor::Action::Flip), "actionFlipVertically",
                  QKeySequence(Qt::SHIFT | Qt::Key_M), &SheetEditor::flipSelection);
    // The board's parts chosen go to its other side; only on the board.
    QAction *flipAction =
        editMenu->addAction(BoardEditor::actionName(BoardEditor::Action::FlipParts));
    flipAction->setObjectName(QStringLiteral("actionFlip"));
    flipAction->setShortcut(QKeySequence(Qt::Key_F));
    connect(flipAction, &QAction::triggered, this, [this] {
        if (m_boardEditor->isActive())
            m_boardEditor->flipChosen();
    });
    // The key mirrors top to bottom on the sheet, whose action is off here.
    QAction *mirrorBodyAction =
        editMenu->addAction(BoardEditor::actionName(BoardEditor::Action::MirrorBodies));
    mirrorBodyAction->setObjectName(QStringLiteral("actionMirrorBody"));
    mirrorBodyAction->setShortcut(QKeySequence(Qt::SHIFT | Qt::Key_M));
    connect(mirrorBodyAction, &QAction::triggered, m_boardEditor,
            &BoardEditor::mirrorChosenBodies);
    QAction *deleteAction =
        addEditAction(SheetEditor::actionName(SheetEditor::Action::Delete), "actionDelete",
                      QKeySequence::Delete, &SheetEditor::deleteSelection);
    // On the board the holes chosen go; the sheet editor has no sheet then.
    connect(deleteAction, &QAction::triggered, this, [this] {
        if (m_boardEditor->isActive())
            m_boardEditor->deleteChosen();
    });
    editMenu->addSeparator();
    QAction *selectAllAction = editMenu->addAction(selectAllTitle());
    selectAllAction->setObjectName(QStringLiteral("actionSelectAll"));
    selectAllAction->setShortcut(QKeySequence::SelectAll);
    connect(selectAllAction, &QAction::triggered, this, [this] {
        if (m_boardEditor->isActive()) {
            // What is chosen all is shown: the silkscreen and the tracks come
            // back.
            for (const char *name : {"actionSilkscreen", "actionHideTracks", "actionHideLinks"}) {
                if (QAction *hide = findChild<QAction *>(QLatin1String(name)))
                    hide->setChecked(false);
            }
            m_boardEditor->chooseAll();
        } else
            m_sheetEditor->selectAll();
    });
    // Locks or unlocks what is chosen, whatever it is; pressed while it is
    // locked.
    QAction *lockAction = editMenu->addAction(lockName(true));
    lockAction->setObjectName(QStringLiteral("actionLock"));
    lockAction->setCheckable(true);
    connect(lockAction, &QAction::triggered, this, [this](bool locked) {
        if (m_boardEditor->isActive())
            m_boardEditor->setChosenLocked(locked);
        else
            m_sheetEditor->setChosenLocked(locked);
        updateTools();
    });
    QAction *deselectAction = editMenu->addAction(tr("Deselect"));
    deselectAction->setObjectName(QStringLiteral("actionDeselect"));
    deselectAction->setShortcut(QKeySequence(Qt::Key_Escape));
    connect(deselectAction, &QAction::triggered, this, &MainWindow::cancelEditing);
    editMenu->addSeparator();

    // The board.
    const auto addBoardAction = [this, editMenu](BoardEditor::Action action, const char *name,
                                                 auto slot) {
        QAction *item = editMenu->addAction(BoardEditor::actionName(action));
        item->setObjectName(QLatin1String(name));
        connect(item, &QAction::triggered, m_boardEditor, slot);
        return item;
    };
    addBoardAction(BoardEditor::Action::DrawOutline, "actionDrawOutline",
                   &BoardEditor::startDrawingOutline);
    addBoardAction(BoardEditor::Action::CutOut, "actionCutOut", &BoardEditor::startCuttingOut);
    addBoardAction(BoardEditor::Action::DrawZone, "actionDrawZone",
                   &BoardEditor::startDrawingZone);
    addBoardAction(BoardEditor::Action::DrawKeepOut, "actionDrawKeepOut",
                   &BoardEditor::startDrawingKeepOut);
    addBoardAction(BoardEditor::Action::DrawSlot, "actionDrawSlot",
                   &BoardEditor::startDrawingSlot);
    QAction *rectangleAction = editMenu->addAction(
        BoardEditor::actionName(BoardEditor::Action::RectangleBoard) + QStringLiteral("…"));
    rectangleAction->setObjectName(QStringLiteral("actionRectangleBoard"));
    connect(rectangleAction, &QAction::triggered, this, &MainWindow::makeRectangleBoard);
    addBoardAction(BoardEditor::Action::PlaceHole, "actionPlaceHole",
                   &BoardEditor::startPlacingHoles);
    QAction *layTrack = addBoardAction(BoardEditor::Action::LayTrack, "actionLayTrack",
                                       &BoardEditor::startLayingTracks);
    layTrack->setShortcut(QKeySequence(Qt::Key_T));
    addBoardAction(BoardEditor::Action::ViaAndOtherSide, "actionVia",
                   &BoardEditor::viaAndOtherSide)
        ->setShortcut(QKeySequence(Qt::Key_V));
    addBoardAction(BoardEditor::Action::OtherSide, "actionOtherSide", &BoardEditor::switchSide)
        ->setShortcut(QKeySequence(Qt::Key_S));
    addBoardAction(BoardEditor::Action::LayWireLink, "actionWireLink",
                   &BoardEditor::wireLinkAndOn)
        ->setShortcut(QKeySequence(Qt::Key_J));
    // M mirrors on the sheet; on the board, where nothing mirrors, it measures.
    QAction *measureAction = editMenu->addAction(measureTitle());
    measureAction->setObjectName(QStringLiteral("actionMeasureBoard"));
    measureAction->setShortcut(QKeySequence(Qt::Key_M));
    connect(measureAction, &QAction::triggered, m_boardEditor, &BoardEditor::startMeasuring);
    QAction *placeAction =
        editMenu->addAction(BoardEditor::actionName(BoardEditor::Action::Autoplace));
    placeAction->setObjectName(QStringLiteral("actionAutoplace"));
    connect(placeAction, &QAction::triggered, this, &MainWindow::placeParts);
    QAction *shortenAction = editMenu->addAction(shortenTitle());
    shortenAction->setObjectName(QStringLiteral("actionShorten"));
    connect(shortenAction, &QAction::triggered, this, &MainWindow::shortenConnections);
    QAction *textsApartAction = editMenu->addAction(textsApartTitle());
    textsApartAction->setObjectName(QStringLiteral("actionTextsApart"));
    connect(textsApartAction, &QAction::triggered, this, &MainWindow::moveTextsApart);
    QAction *routeAll = editMenu->addAction(tr("Route all"));
    routeAll->setObjectName(QStringLiteral("actionRouteAll"));
    connect(routeAll, &QAction::triggered, this, [this] { routeBoard(false); });
    QAction *routeChosen = editMenu->addAction(tr("Route chosen"));
    routeChosen->setObjectName(QStringLiteral("actionRouteChosen"));
    connect(routeChosen, &QAction::triggered, this, [this] { routeBoard(true); });
    // Kept to the bottom, as the project has it.
    addProjectSwitch(editMenu, tr("Prefer bottom"), "actionRoutePreferBottom",
                     &Project::routePreferBottom);

    QMenu *viewMenu = m_mainMenu->addMenu(tr("&View"));

    QAction *nextStepAction = viewMenu->addAction(tr("Next grid step"));
    nextStepAction->setObjectName(QStringLiteral("actionGridNext"));
    nextStepAction->setShortcut(QKeySequence(Qt::Key_N));
    connect(nextStepAction, &QAction::triggered, this,
            [this] { m_canvas->setGridStep(nextGridStep(m_canvas->gridStep())); });

    QAction *prevStepAction = viewMenu->addAction(tr("Previous grid step"));
    prevStepAction->setObjectName(QStringLiteral("actionGridPrevious"));
    prevStepAction->setShortcut(QKeySequence(Qt::SHIFT | Qt::Key_N));
    connect(prevStepAction, &QAction::triggered, this,
            [this] { m_canvas->setGridStep(prevGridStep(m_canvas->gridStep())); });

    viewMenu->addSeparator();

    QMenu *gridStyleMenu = viewMenu->addMenu(tr("Grid style"));
    QActionGroup *gridStyleGroup = new QActionGroup(this);
    const GridStyle gridStyle = m_canvas->gridStyle();
    QAction *linesAction = addChoice(gridStyleMenu, gridStyleGroup, tr("Lines"),
                                     gridStyle == GridStyle::Lines);
    connect(linesAction, &QAction::triggered, this,
            [this] { applyGridStyle(GridStyle::Lines); });
    QAction *dotsAction = addChoice(gridStyleMenu, gridStyleGroup, tr("Dots"),
                                    gridStyle == GridStyle::Dots);
    connect(dotsAction, &QAction::triggered, this,
            [this] { applyGridStyle(GridStyle::Dots); });

    QMenu *cursorMenu = viewMenu->addMenu(tr("Cursor"));
    QActionGroup *cursorGroup = new QActionGroup(this);
    const CursorStyle cursorStyle = m_canvas->cursorStyle();
    QAction *arrowAction = addChoice(cursorMenu, cursorGroup, tr("Arrow only"),
                                     cursorStyle == CursorStyle::Arrow);
    connect(arrowAction, &QAction::triggered, this,
            [this] { applyCursorStyle(CursorStyle::Arrow); });
    QAction *smallCrossAction = addChoice(cursorMenu, cursorGroup, tr("Small cross"),
                                          cursorStyle == CursorStyle::SmallCross);
    connect(smallCrossAction, &QAction::triggered, this,
            [this] { applyCursorStyle(CursorStyle::SmallCross); });
    QAction *fullCrossAction = addChoice(cursorMenu, cursorGroup, tr("Full-window cross"),
                                         cursorStyle == CursorStyle::FullCross);
    connect(fullCrossAction, &QAction::triggered, this,
            [this] { applyCursorStyle(CursorStyle::FullCross); });

    // What the menu of a sheet's tab does, for the sheet shown.
    QMenu *sheetMenu = viewMenu->addMenu(tr("Sheet"));
    connect(sheetMenu, &QMenu::aboutToShow, this, [this, sheetMenu] {
        m_sheetTabs->fillMenu(sheetMenu, isSheetShown() ? m_designItem->page() : -1);
    });

    viewMenu->addSeparator();

    viewMenu->addAction(m_libraryDock->toggleViewAction());
    viewMenu->addAction(m_propertiesDock->toggleViewAction());
    viewMenu->addAction(m_netsDock->toggleViewAction());
    viewMenu->addAction(m_ercDock->toggleViewAction());
    viewMenu->addAction(m_drcDock->toggleViewAction());
    viewMenu->addAction(m_bomDock->toggleViewAction());
    viewMenu->addAction(m_versionsDock->toggleViewAction());
    viewMenu->addAction(m_differencesDock->toggleViewAction());
    viewMenu->addSeparator();

    QAction *zoomInAction = viewMenu->addAction(zoomInTitle());
    zoomInAction->setObjectName(QStringLiteral("actionZoomIn"));
    zoomInAction->setShortcut(QKeySequence::ZoomIn);
    connect(zoomInAction, &QAction::triggered, this, [this] {
        if (m_board3dShown)
            m_board3d->zoomBy(1);
        else
            m_canvas->setView(m_canvas->viewCenter(),
                              m_canvas->pixelsPerMm() * CanvasView::ZOOM_STEP);
    });
    QAction *zoomOutAction = viewMenu->addAction(zoomOutTitle());
    zoomOutAction->setObjectName(QStringLiteral("actionZoomOut"));
    zoomOutAction->setShortcut(QKeySequence::ZoomOut);
    connect(zoomOutAction, &QAction::triggered, this, [this] {
        if (m_board3dShown)
            m_board3d->zoomBy(-1);
        else
            m_canvas->setView(m_canvas->viewCenter(),
                              m_canvas->pixelsPerMm() / CanvasView::ZOOM_STEP);
    });
    QAction *fitAction = viewMenu->addAction(tr("Fit the page"));
    fitAction->setObjectName(QStringLiteral("actionZoomFit"));
    fitAction->setShortcut(QKeySequence(Qt::Key_Home));
    connect(fitAction, &QAction::triggered, this, &MainWindow::fitView);
    QAction *fitDrawingAction = viewMenu->addAction(fitDrawingTitle());
    fitDrawingAction->setObjectName(QStringLiteral("actionZoomFitDrawing"));
    fitDrawingAction->setShortcut(QKeySequence(Qt::SHIFT | Qt::Key_Home));
    connect(fitDrawingAction, &QAction::triggered, this, &MainWindow::fitDrawing);
    QAction *actualSizeAction = viewMenu->addAction(tr("Actual size"));
    actualSizeAction->setObjectName(QStringLiteral("actionActualSize"));
    actualSizeAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_0));
    connect(actualSizeAction, &QAction::triggered, this, &MainWindow::showActualSize);
    // Kept maximized under it: leaving full screen goes back to that.
    QAction *fullScreenAction = viewMenu->addAction(tr("Full screen"));
    fullScreenAction->setObjectName(QStringLiteral("actionFullScreen"));
    fullScreenAction->setCheckable(true);
    fullScreenAction->setShortcut(QKeySequence(Qt::Key_F11));
    connect(fullScreenAction, &QAction::toggled, this, [this](bool on) {
        setWindowState(on ? windowState() | Qt::WindowFullScreen
                          : windowState() & ~Qt::WindowFullScreen);
    });
    viewMenu->addSeparator();

    QAction *warpAction = viewMenu->addAction(tr("Center and warp cursor on zoom"));
    warpAction->setCheckable(true);
    warpAction->setChecked(m_canvas->zoomCenterAndWarp());
    connect(warpAction, &QAction::toggled, this, &MainWindow::applyZoomCenterAndWarp);

    QAction *coordinatesAction = viewMenu->addAction(tr("Coordinates while drawing the board"));
    coordinatesAction->setObjectName(QStringLiteral("actionDrawingCoordinates"));
    coordinatesAction->setCheckable(true);
    coordinatesAction->setChecked(AppSettings::drawingCoordinatesShown());
    connect(coordinatesAction, &QAction::toggled, this, [this](bool on) {
        AppSettings::setDrawingCoordinatesShown(on);
        m_designItem->setDrawingCoordinatesShown(on);
    });

    // What the board shows, on the screen only. The silkscreen of both
    // sides hidden: pads, holes and copper stay.
    QAction *silkscreen = viewMenu->addAction(tr("Hide silkscreen"));
    silkscreen->setObjectName(QStringLiteral("actionSilkscreen"));
    silkscreen->setCheckable(true);
    silkscreen->setChecked(!m_designItem->boardLayers().contains(BoardLayer::SilkscreenTop));
    connect(silkscreen, &QAction::toggled, this, [this](bool hidden) {
        const bool shown = !hidden;
        BoardLayerSet layers = m_designItem->boardLayers();
        layers.set(BoardLayer::SilkscreenTop, shown);
        layers.set(BoardLayer::SilkscreenBottom, shown);
        m_designItem->setBoardLayers(layers);
        m_boardEditor->setSilkscreenShown(shown);
    });
    // The tracks and vias hidden for a while, to see what is still to be
    // joined; laying a track shows them again.
    QAction *hideTracks = viewMenu->addAction(tr("Hide tracks"));
    hideTracks->setObjectName(QStringLiteral("actionHideTracks"));
    hideTracks->setCheckable(true);
    connect(hideTracks, &QAction::toggled, this, [this](bool hidden) {
        m_boardEditor->setTracksShown(!hidden);
        updateTools();
    });
    connect(layTrack, &QAction::triggered, hideTracks,
            [hideTracks] { hideTracks->setChecked(false); });
    // The wires of the wire links hidden, or shown with the silkscreen
    // hidden: their pads stay, as copper.
    QAction *hideLinks = viewMenu->addAction(tr("Hide wire links"));
    hideLinks->setObjectName(QStringLiteral("actionHideLinks"));
    hideLinks->setCheckable(true);
    connect(hideLinks, &QAction::toggled, this,
            [this](bool hidden) { m_boardEditor->setLinkWiresShown(!hidden); });
    // The labels of wire pads and contacts that are on the screen only
    // hidden; those on the silkscreen stay.
    QAction *hidePadLabels = viewMenu->addAction(tr("Hide pad labels"));
    hidePadLabels->setObjectName(QStringLiteral("actionHidePadLabels"));
    hidePadLabels->setCheckable(true);
    connect(hidePadLabels, &QAction::toggled, this,
            [this](bool hidden) { m_boardEditor->setPadLabelsShown(!hidden); });
    // The tracks the autorouter narrowed, ringed.
    QAction *narrowPlaces = viewMenu->addAction(tr("Show narrow places"));
    narrowPlaces->setObjectName(QStringLiteral("actionShowNarrowPlaces"));
    narrowPlaces->setCheckable(true);
    connect(narrowPlaces, &QAction::toggled, this,
            [this](bool shown) { m_designItem->setNarrowPlacesShown(shown); });
    // What is still to be joined, bold and with its ends marked.
    QAction *unrouted = viewMenu->addAction(tr("Bold unrouted"));
    unrouted->setObjectName(QStringLiteral("actionShowUnrouted"));
    unrouted->setCheckable(true);
    connect(unrouted, &QAction::toggled, this,
            [this](bool bright) { m_designItem->setRatsnestBright(bright); });
    // What the last routing did, shown again.
    QAction *routeReport = viewMenu->addAction(tr("Last routing result"));
    routeReport->setObjectName(QStringLiteral("actionRouteReport"));
    connect(routeReport, &QAction::triggered, this, &MainWindow::showRouteReport);
    // The board in three dimensions, on a tab of its own.
    QAction *board3d = viewMenu->addAction(tr("3D view"));
    board3d->setObjectName(QStringLiteral("actionBoard3d"));
    connect(board3d, &QAction::triggered, this, &MainWindow::showBoard3d);

    QAction *arcsAction = viewMenu->addAction(tr("Unrouted as arcs"));
    arcsAction->setObjectName(QStringLiteral("actionRatsnestArcs"));
    arcsAction->setCheckable(true);
    arcsAction->setChecked(AppSettings::ratsnestArcs());
    connect(arcsAction, &QAction::toggled, this, [this](bool on) {
        AppSettings::setRatsnestArcs(on);
        m_designItem->setRatsnestArcs(on);
    });

    // The language of the interface, each named in itself; it is taken at
    // the next start.
    QMenu *settingsMenu = m_mainMenu->addMenu(tr("&Settings"));
    QMenu *languageMenu = settingsMenu->addMenu(tr("Language"));
    QActionGroup *languageGroup = new QActionGroup(this);
    const QString language = AppSettings::language();
    QAction *systemAction =
        addChoice(languageMenu, languageGroup, tr("System language"), language.isEmpty());
    connect(systemAction, &QAction::triggered, this, [this] { setInterfaceLanguage(QString()); });
    languageMenu->addSeparator();
    for (const QString &code : supportedLanguages()) {
        QAction *action =
            addChoice(languageMenu, languageGroup, languageName(code), language == code);
        connect(action, &QAction::triggered, this, [this, code] { setInterfaceLanguage(code); });
    }

    addBackgroundMenu(settingsMenu, settingsMenu);

    QAction *screenAction = settingsMenu->addAction(ScreenSizeDialog::title() + QStringLiteral("…"));
    screenAction->setObjectName(QStringLiteral("actionScreenSize"));
    connect(screenAction, &QAction::triggered, this, &MainWindow::chooseScreenSize);

    QAction *projectsAction = settingsMenu->addAction(tr("Projects folder") + QStringLiteral("…"));
    projectsAction->setObjectName(QStringLiteral("actionProjectsFolder"));
    connect(projectsAction, &QAction::triggered, this, &MainWindow::chooseProjectsFolder);

    QAction *historyAction = settingsMenu->addAction(tr("Keep a history of steps"));
    historyAction->setCheckable(true);
    historyAction->setChecked(AppSettings::keepStepHistory());
    connect(historyAction, &QAction::toggled, this, &AppSettings::setKeepStepHistory);
    // The warnings hidden by "Do not show again" come back.
    QAction *warningsAction = settingsMenu->addAction(Alerts::showWarningsAgainTitle());
    warningsAction->setObjectName(QStringLiteral("actionShowWarningsAgain"));
    connect(warningsAction, &QAction::triggered, this,
            [] { AppSettings::setHiddenWarnings(QStringList()); });

    // Unasked checks are made only where the program can replace itself.
    if (Updater::replacesItself()) {
        QAction *updatesAction = settingsMenu->addAction(Updater::checkAtStartTitle());
        updatesAction->setObjectName(QStringLiteral("actionCheckUpdatesAtStart"));
        updatesAction->setCheckable(true);
        updatesAction->setChecked(AppSettings::checkUpdates());
        connect(updatesAction, &QAction::toggled, this, &AppSettings::setCheckUpdates);
    }

    QMenu *helpMenu = m_mainMenu->addMenu(tr("&Help"));
    helpMenu->setObjectName(QStringLiteral("menuHelp"));
    QAction *guideAction = helpMenu->addAction(tr("User guide"));
    guideAction->setObjectName(QStringLiteral("actionUserGuide"));
    guideAction->setShortcut(QKeySequence::HelpContents);
    connect(guideAction, &QAction::triggered, this, &MainWindow::showUserGuide);
    QAction *referenceAction =
        helpMenu->addAction(ReferenceDialog::title() + QStringLiteral("…"));
    referenceAction->setObjectName(QStringLiteral("actionReference"));
    connect(referenceAction, &QAction::triggered, this, &MainWindow::showReference);
    QAction *checkAction = helpMenu->addAction(Updater::checkNowTitle() + QStringLiteral("…"));
    checkAction->setObjectName(QStringLiteral("actionCheckUpdates"));
    connect(checkAction, &QAction::triggered, Updater::instance(), &Updater::checkNow);
    QAction *aboutAction = helpMenu->addAction(aboutTitle() + QStringLiteral("…"));
    aboutAction->setObjectName(QStringLiteral("actionAbout"));
    connect(aboutAction, &QAction::triggered, this, &MainWindow::showAbout);
}

void MainWindow::startUpdateChecks()
{
    // A new build put in place starts in the place of this program, with
    // this window's project open, once this window has closed; then every
    // window closes: the copies of versions go too, and are never what it
    // opens. A build that does not start gives this window back.
    connect(Updater::instance(), &Updater::restartAsked, this, [this](const QString &program) {
        const QString project = m_document->projectPath();
        // Closing the last window would end the program before it is known
        // whether the new build starts.
        const bool quitOnLast = QGuiApplication::quitOnLastWindowClosed();
        QGuiApplication::setQuitOnLastWindowClosed(false);
        const bool closed = close();
        const bool started =
            closed
            && QProcess::startDetached(program, project.isEmpty() ? QStringList()
                                                                  : QStringList{project});
        if (started)
            QApplication::closeAllWindows();
        QGuiApplication::setQuitOnLastWindowClosed(quitOnLast);
        if (!closed)
            return;
        if (!started) {
            show();
            alert(Alert::error(Updater::cannotStartText(program)));
            return;
        }
        // A window that would not close (a library editor with unsaved
        // changes) keeps the program on until it is closed.
        const QWidgetList windows = QApplication::topLevelWidgets();
        if (std::none_of(windows.cbegin(), windows.cend(),
                         [](const QWidget *window) { return window->isVisible(); }))
            QCoreApplication::quit();
    });
    Updater::instance()->startChecking(this);
}

void MainWindow::setInterfaceLanguage(const QString &language)
{
    if (language == AppSettings::language())
        return;
    AppSettings::setLanguage(language);
    QMessageBox::information(this, tr("Language"),
                             tr("The language changes after a restart") + QLatin1Char('.'));
}

void MainWindow::createStatusBar()
{
    // On the left, the saved mark, then the messages.
    // A click on the mark saves, as File > Save does.
    m_statusText = new QLabel(this);
    statusBar()->addWidget(m_statusText, 1);

    // How much of the board is still to be routed, while it is shown.
    m_unroutedLabel = new QLabel(this);
    m_unroutedLabel->setObjectName(QStringLiteral("unroutedLabel"));
    m_unroutedLabel->setStyleSheet(QLatin1String(UNROUTED_STYLE));
    statusBar()->addPermanentWidget(m_unroutedLabel);

    m_positionLabel = new QLabel(this);
    statusBar()->addPermanentWidget(m_positionLabel);

    m_gridStepBox = new QComboBox(this);
    m_gridStepBox->setObjectName(QStringLiteral("gridStepBox"));
    for (Coord step : gridSteps()) {
        m_gridStepBox->addItem(gridStepText(step),
                               QVariant::fromValue<qlonglong>(step));
    }
    statusBar()->addPermanentWidget(m_gridStepBox);

    // 'activated' fires only on the user's choice, so showGridStep() below
    // cannot loop back into setGridStep().
    connect(m_gridStepBox, &QComboBox::activated, this, [this](int index) {
        m_canvas->setGridStep(m_gridStepBox->itemData(index).toLongLong());
    });
    connect(m_canvas, &CanvasView::gridStepChanged, this, &MainWindow::showGridStep);
    connect(m_canvas, &CanvasView::gridStepChanged, this, &MainWindow::storeGridStep);
    connect(m_canvas, &CanvasView::cursorMoved, this, &MainWindow::showCursorPosition);

    showGridStep(m_canvas->gridStep());
    showCursorPosition(0, 0);
}

void MainWindow::showSheetMenu(const QPoint &globalPos)
{
    QPointF at;
    if (m_sheetEditor->sheet() < 0 || !m_canvas->sceneAtGlobal(globalPos, at))
        return;
    const ObjectId editable = m_sheetEditor->chooseForMenu(at);
    QMenu menu(this);
    menu.setStyleSheet(
        QString::fromLatin1(SHEET_MENU_STYLE).arg(paintcolor::selection().name()));
    // The items of the Edit menu, with their keys.
    const auto add = [this, &menu](const char *name) {
        if (QAction *action = findChild<QAction *>(QLatin1String(name)))
            menu.addAction(action);
    };
    // Wires crossing at the point clicked, joined there or not.
    if (m_sheetEditor->canJoinWiresAt(at)) {
        QAction *join = menu.addAction(SheetEditor::actionName(SheetEditor::Action::JoinWires));
        connect(join, &QAction::triggered, m_sheetEditor,
                [this, at] { m_sheetEditor->joinWiresAt(at); });
        menu.addSeparator();
    } else if (m_sheetEditor->canSeparateWiresAt(at)) {
        QAction *separate =
            menu.addAction(SheetEditor::actionName(SheetEditor::Action::SeparateWires));
        connect(separate, &QAction::triggered, m_sheetEditor,
                [this, at] { m_sheetEditor->separateWiresAt(at); });
        menu.addSeparator();
    }
    if (m_sheetEditor->hasChosen()) {
        if (!editable.isNull()) {
            QAction *edit = menu.addAction(m_sheetEditor->editInPlaceName(editable));
            connect(edit, &QAction::triggered, m_sheetEditor,
                    [this, editable] { m_sheetEditor->editInPlace(editable); });
            if (m_sheetEditor->isBus(editable)) {
                QAction *name = menu.addAction(tr("Add name here"));
                connect(name, &QAction::triggered, m_sheetEditor,
                        [this, editable, at] { m_sheetEditor->addBusName(editable, at); });
            }
            menu.addSeparator();
        }
        // The letter height of the texts chosen, notes of values too.
        if (!m_sheetEditor->chosenSheetTexts().isEmpty()) {
            addTextHeights(menu.addMenu(
                SheetEditor::actionName(SheetEditor::Action::TextHeight)));
            menu.addSeparator();
        }
        // The rated power of the resistors chosen, without the panel.
        const QList<Component> chosen = m_sheetEditor->chosenComponents();
        if (PropertiesPanel::havePower(chosen, m_document->design().library)) {
            QMenu *power = menu.addMenu(PropertiesPanel::powerTitle());
            QSet<ObjectId> ids;
            for (const Component &component : chosen)
                ids.insert(component.id);
            for (const auto &[text, powerMw] : PropertiesPanel::powerChoices()) {
                QAction *choice = power->addAction(text);
                choice->setCheckable(true);
                choice->setChecked(std::all_of(chosen.cbegin(), chosen.cend(),
                                               [powerMw](const Component &c) {
                                                   return c.powerMw == powerMw;
                                               }));
                connect(choice, &QAction::triggered, m_sheetEditor,
                        [this, ids, powerMw] { m_sheetEditor->setComponentPower(ids, powerMw); });
            }
            menu.addSeparator();
        }
        // The class the wires chosen are routed in.
        if (!m_sheetEditor->chosenWireLines().isEmpty()) {
            add("actionWiresClass");
            menu.addSeparator();
        }
        // Contacts for the off-board parts chosen.
        QSet<ObjectId> offBoard;
        for (const Component &component : chosen) {
            if (component.offBoard)
                offBoard.insert(component.id);
        }
        if (!offBoard.isEmpty()) {
            QAction *contacts =
                menu.addAction(SheetEditor::actionName(SheetEditor::Action::PlaceContacts));
            connect(contacts, &QAction::triggered, m_sheetEditor,
                    [this, offBoard] { m_sheetEditor->placeContacts(m_library.items, offBoard); });
            menu.addSeparator();
        }
        // Two gates that may swap.
        if (chosen.size() == 2
            && gateSwapProblem(m_document->design(), chosen.at(0).id, chosen.at(1).id)
                   == GateSwapProblem::None) {
            add("actionSwapGates");
            menu.addSeparator();
        }
        // A gate whose inputs may swap.
        if (chosen.size() == 1
            && !swappableInputs(m_document->design(), chosen.first().id).isEmpty()) {
            add("actionSwapInputs");
            menu.addSeparator();
        }
        // The units of a part of several that are not placed yet.
        if (chosen.size() == 1
            && !missingUnits(m_document->design().schematic, m_document->design().library,
                             chosen.first().id)
                    .isEmpty()) {
            const ObjectId id = chosen.first().id;
            QAction *units = menu.addAction(tr("Place missing units"));
            connect(units, &QAction::triggered, m_sheetEditor,
                    [this, id] { m_sheetEditor->placeMissingUnits(id); });
            menu.addSeparator();
        }
        // The line from the texts of the parts chosen to their symbols.
        if (!chosen.isEmpty()) {
            QSet<ObjectId> ids;
            for (const Component &component : chosen)
                ids.insert(component.id);
            QAction *line =
                menu.addAction(SheetEditor::actionName(SheetEditor::Action::LineToPart));
            line->setCheckable(true);
            line->setChecked(std::all_of(chosen.cbegin(), chosen.cend(),
                                         [](const Component &c) { return c.lineToPart; }));
            connect(line, &QAction::triggered, m_sheetEditor,
                    [this, ids](bool lined) { m_sheetEditor->setComponentsLined(ids, lined); });
        }
        // A note with the value of the parts chosen, in place of it at each.
        const SheetEditor::NoteChoices notes = m_sheetEditor->noteChoices();
        const auto addNote = [this, &menu](SheetEditor::Action action, void (SheetEditor::*run)()) {
            QAction *item = menu.addAction(SheetEditor::actionName(action));
            connect(item, &QAction::triggered, m_sheetEditor, run);
            return item;
        };
        if (!notes.parts.isEmpty() && notes.note.isNull())
            addNote(SheetEditor::Action::ValueNote, &SheetEditor::makeValueNotes);
        if (!notes.note.isNull() && notes.outside)
            addNote(SheetEditor::Action::AddToNote, &SheetEditor::addToValueNote)
                ->setEnabled(notes.fits);
        if (notes.noted)
            addNote(SheetEditor::Action::RemoveFromNote, &SheetEditor::removeFromValueNotes);
        // Where the parts chosen are on the board.
        if (!chosen.isEmpty()) {
            QAction *show = menu.addAction(tr("Show on board"));
            connect(show, &QAction::triggered, this, [this, chosen] {
                if (!showPlacements(chosen))
                    showStatus(tr("Not on the board"));
            });
            menu.addSeparator();
        }
        add("actionRotate");
        // Texts are not mirrored.
        if (!m_sheetEditor->onlyTextsChosen()) {
            add("actionMirror");
            add("actionFlipVertically");
        }
        add("actionDelete");
        // Locking what is chosen, or unlocking it when all of it is locked.
        if (m_sheetEditor->canLockChosen()) {
            const bool locked = m_sheetEditor->chosenLocked();
            QAction *lock = menu.addAction(lockName(!locked));
            connect(lock, &QAction::triggered, this, [this, locked] {
                m_sheetEditor->setChosenLocked(!locked);
                updateTools();
            });
        }
        menu.addSeparator();
        add("actionCopy");
        add("actionCut");
        add("actionDuplicate");
        // The panel of properties, shown, the keyboard in its first field.
        if (!chosen.isEmpty()) {
            menu.addSeparator();
            QAction *properties = menu.addAction(PropertiesPanel::propertiesTitle());
            connect(properties, &QAction::triggered, this, [this] {
                m_propertiesDock->show();
                m_propertiesDock->raise();
                m_propertiesPanel->focusFirstField();
            });
        }
    } else {
        add("actionPaste");
        menu.addSeparator();
        add("actionWire");
        add("actionBus");
        add("actionDrawSheetLine");
        add("actionPlaceSheetText");
        add("actionPlaceLabel");
        add("actionPlacePower");
        menu.addSeparator();
        add("actionSelectAll");
    }
    menu.exec(globalPos);
}

void MainWindow::showBoardMenu(const QPoint &globalPos)
{
    QPointF at;
    if (!m_canvas->sceneAtGlobal(globalPos, at))
        return;
    const BoardEditor::MenuTarget target = m_boardEditor->chooseForMenu(at);
    QMenu menu(this);
    menu.setStyleSheet(
        QString::fromLatin1(SHEET_MENU_STYLE).arg(paintcolor::selection().name()));
    const auto add = [this, &menu](const char *name) {
        if (QAction *action = findChild<QAction *>(QLatin1String(name)))
            menu.addAction(action);
    };
    // Locking what is chosen, or unlocking it when all of it is locked.
    const auto addLock = [this, &menu] {
        const bool locked = m_boardEditor->chosenLocked();
        QAction *lock = menu.addAction(lockName(!locked));
        connect(lock, &QAction::triggered, this, [this, locked] {
            m_boardEditor->setChosenLocked(!locked);
            updateTools();
        });
    };
    // What the empty board offers: a text, pasting, what is shown, the
    // tracks; inside a copper area too, after its own items.
    const auto addBoardItems = [this, &menu, &add] {
        {
            QAction *text = menu.addAction(
                BoardEditor::actionName(BoardEditor::Action::PlaceText) + QStringLiteral("…"));
            connect(text, &QAction::triggered, m_boardEditor, &BoardEditor::placeMenuText);
            QAction *paste = menu.addAction(BoardEditor::actionName(BoardEditor::Action::Paste));
            paste->setEnabled(m_boardEditor->hasClipboard());
            connect(paste, &QAction::triggered, m_boardEditor, &BoardEditor::paste);
        }
        menu.addSeparator();
        // What the board shows.
        add("actionSilkscreen");
        add("actionHideTracks");
        add("actionHideLinks");
        add("actionHidePadLabels");
        add("actionShowUnrouted");
        add("actionRatsnestArcs");
        menu.addSeparator();
        {
            QAction *spread =
                menu.addAction(BoardEditor::actionName(BoardEditor::Action::SpreadTracks));
            spread->setEnabled(!m_document->design().board.tracks.isEmpty());
            connect(spread, &QAction::triggered, m_boardEditor, &BoardEditor::spreadTracks);
        }
        {
            QAction *stubs =
                menu.addAction(BoardEditor::actionName(BoardEditor::Action::DeleteTrackStubs));
            stubs->setEnabled(m_boardEditor->hasTrackStubs());
            connect(stubs, &QAction::triggered, m_boardEditor, &BoardEditor::deleteTrackStubs);
        }
        {
            const QString title = BoardEditor::actionName(BoardEditor::Action::DeleteAllTracks);
            QAction *clear = menu.addAction(title + QStringLiteral("…"));
            const Board &board = m_document->design().board;
            clear->setEnabled(!board.tracks.isEmpty() || !board.vias.isEmpty());
            connect(clear, &QAction::triggered, this, [this, title] {
                QMessageBox box(QMessageBox::NoIcon, title,
                                title + QLatin1Char('?'),
                                QMessageBox::Yes | QMessageBox::No, this);
                box.setIconPixmap(questionPixmap(paintcolor::deleteQuestion(), QUESTION_PIXELS,
                                                 devicePixelRatioF()));
                if (box.exec() == QMessageBox::Yes)
                    m_boardEditor->deleteAllTracks();
            });
        }
    };
    switch (target) {
    case BoardEditor::MenuTarget::Placement: {
        add("actionRotate");
        add("actionFlip");
        add("actionMirrorBody");
        addLock();
        const bool shown = m_boardEditor->chosenValuesShown();
        // A wire pad has no value: its label stands there, on the
        // silkscreen or not.
        QAction *value = nullptr;
        if (m_boardEditor->chosenAreWirePads()) {
            const bool labelled = m_boardEditor->chosenLabelsShown();
            QAction *label =
                menu.addAction(BoardEditor::actionName(BoardEditor::Action::ShowLabel));
            label->setCheckable(true);
            label->setChecked(labelled);
            connect(label, &QAction::triggered, m_boardEditor,
                    [this, labelled] { m_boardEditor->setChosenLabelsShown(!labelled); });
            value = menu.addAction(
                BoardEditor::actionName(BoardEditor::Action::LabelOnSilkscreen));
            value->setCheckable(true);
            value->setChecked(shown);
            value->setEnabled(labelled);
        } else {
            value = menu.addAction(BoardEditor::actionName(
                shown ? BoardEditor::Action::HideValue : BoardEditor::Action::ShowValue));
        }
        connect(value, &QAction::triggered, m_boardEditor,
                [this, shown] { m_boardEditor->setChosenValuesShown(!shown); });
        // A connector's contacts are labelled on the screen always.
        if (m_boardEditor->chosenHaveContactLabels()) {
            const bool onSilk = m_boardEditor->chosenContactLabelsOnSilkscreen();
            QAction *contacts = menu.addAction(
                BoardEditor::actionName(BoardEditor::Action::ContactLabelsOnSilkscreen));
            contacts->setCheckable(true);
            contacts->setChecked(onSilk);
            connect(contacts, &QAction::triggered, m_boardEditor, [this, onSilk] {
                m_boardEditor->setChosenContactLabelsOnSilkscreen(!onSilk);
            });
        }
        // The components of the parts chosen, on their sheet.
        QSet<ObjectId> components;
        for (const Placement &placement : m_document->design().board.placements) {
            if (m_boardEditor->chosenPlacements().contains(placement.id))
                components.insert(placement.component);
        }
        // Silkscreen lines from the texts to the parts.
        QAction *line =
            menu.addAction(BoardEditor::actionName(BoardEditor::Action::LineToPart));
        line->setCheckable(true);
        line->setChecked(m_boardEditor->chosenLined());
        connect(line, &QAction::triggered, m_boardEditor, &BoardEditor::setChosenLined);
        // The colour of their bodies in 3D, in place of the footprint's.
        QMenu *colour = menu.addMenu(BoardEditor::actionName(BoardEditor::Action::BodyColor));
        colour->setEnabled(m_boardEditor->chosenHaveBodies()
                           || m_boardEditor->chosenHaveOwnBodyColor());
        QAction *fromFootprint = colour->addAction(tr("From the footprint"));
        fromFootprint->setCheckable(true);
        fromFootprint->setChecked(!m_boardEditor->chosenHaveOwnBodyColor());
        connect(fromFootprint, &QAction::triggered, m_boardEditor,
                [this] { m_boardEditor->setChosenBodyColor(QString()); });
        BodyPanel::addBodyColorTable(
            colour, QColor(m_boardEditor->chosenBodyColor()),
            [this](const QColor &color) { m_boardEditor->setChosenBodyColor(color.name()); },
            &menu);
        QAction *show = menu.addAction(tr("Show on schematic"));
        connect(show, &QAction::triggered, this,
                [this, components] { showComponents(components); });
        // Moves them off the board (BoardEditor::deleteChosen()).
        menu.addSeparator();
        add("actionDelete");
        // The panel of properties, shown, to read them.
        menu.addSeparator();
        QAction *properties = menu.addAction(PropertiesPanel::propertiesTitle());
        connect(properties, &QAction::triggered, this, [this] {
            m_propertiesDock->show();
            m_propertiesDock->raise();
        });
        break;
    }
    case BoardEditor::MenuTarget::Hole: {
        addLock();
        // A locked hole keeps its diameter, plating and ring.
        const bool locked = m_boardEditor->chosenHolesLocked();
        QMenu *diameter =
            menu.addMenu(BoardEditor::actionName(BoardEditor::Action::HoleDiameter));
        diameter->setEnabled(!locked);
        fillHoleMenu(diameter, true);
        const bool plated = m_boardEditor->chosenHolesPlated();
        QAction *plating =
            menu.addAction(BoardEditor::actionName(BoardEditor::Action::PlatedHoles));
        plating->setCheckable(true);
        plating->setChecked(plated);
        plating->setEnabled(!locked);
        connect(plating, &QAction::triggered, m_boardEditor,
                &BoardEditor::setChosenHolesPlated);
        QAction *ring = menu.addAction(
            BoardEditor::actionName(BoardEditor::Action::CopperRing) + QStringLiteral("…"));
        ring->setEnabled(!locked);
        connect(ring, &QAction::triggered, m_boardEditor, &BoardEditor::editMenuHoleRing);
        // The side of the pad, on a board of two sides; a plated hole has
        // it on both.
        const bool pads = m_boardEditor->chosenHolesHavePads();
        if (m_document->design().board.copper == CopperSides::Both) {
            QMenu *sides = menu.addMenu(BoardEditor::actionName(BoardEditor::Action::PadSides));
            sides->setEnabled(!locked && pads && m_boardEditor->chosenHolesPlatedNone());
            fillSidesMenu(sides, m_boardEditor->chosenHolesPadSides(), true,
                          [this](CopperSides value) { m_boardEditor->setChosenHolesPadSides(value); });
        }
        QMenu *net = menu.addMenu(BoardEditor::actionName(BoardEditor::Action::PadNet));
        net->setEnabled(!locked && pads);
        fillNetMenu(net, m_boardEditor->chosenHolesNet(),
                    [this](const QString &name) { m_boardEditor->setChosenHolesNet(name); });
        menu.addSeparator();
        add("actionCopy");
        add("actionDuplicate");
        add("actionDelete");
        break;
    }
    case BoardEditor::MenuTarget::Track: {
        // Width and side for the tracks chosen; a via has neither.
        const Board &board = m_document->design().board;
        const QSet<ObjectId> chosen = m_boardEditor->chosenTracks();
        bool onTop = false;
        bool onBottom = false;
        for (const Track &track : board.tracks) {
            if (chosen.contains(track.id))
                (track.side == BoardSide::Top ? onTop : onBottom) = true;
        }
        const bool tracks = onTop || onBottom;
        QMenu *width = menu.addMenu(BoardEditor::actionName(BoardEditor::Action::TrackWidth));
        width->setEnabled(tracks);
        const Coord current = m_boardEditor->chosenTracksWidth();
        for (const Coord size : m_document->design().project.rules.trackWidths) {
            QAction *choice = width->addAction(formatMmShortUnit(size));
            choice->setCheckable(true);
            choice->setChecked(size == current);
            connect(choice, &QAction::triggered, m_boardEditor,
                    [this, size] { m_boardEditor->setChosenTracksWidth(size); });
        }
        width->addSeparator();
        QAction *other = width->addAction(tr("Other") + QStringLiteral("…"));
        connect(other, &QAction::triggered, m_boardEditor, &BoardEditor::editMenuTrackWidth);
        if (board.copper == CopperSides::Both) {
            QMenu *layer = menu.addMenu(BoardEditor::actionName(BoardEditor::Action::TrackSide));
            layer->setEnabled(tracks);
            for (const BoardSide side : {BoardSide::Top, BoardSide::Bottom}) {
                QAction *choice = layer->addAction(BoardEditor::sideName(side));
                choice->setCheckable(true);
                choice->setChecked(side == BoardSide::Top ? onTop && !onBottom
                                                          : onBottom && !onTop);
                connect(choice, &QAction::triggered, m_boardEditor,
                        [this, side] { m_boardEditor->setChosenTracksSide(side); });
            }
        }
        QAction *bend = menu.addAction(BoardEditor::actionName(BoardEditor::Action::AddBend));
        bend->setEnabled(m_boardEditor->canAddMenuBend());
        connect(bend, &QAction::triggered, m_boardEditor, &BoardEditor::addMenuBend);
        QAction *spread =
            menu.addAction(BoardEditor::actionName(BoardEditor::Action::SpreadTracks));
        spread->setEnabled(tracks);
        connect(spread, &QAction::triggered, m_boardEditor, &BoardEditor::spreadChosenTracks);
        if (m_boardEditor->linksChosen()) {
            QAction *replace =
                menu.addAction(BoardEditor::actionName(BoardEditor::Action::ReplaceLinks));
            connect(replace, &QAction::triggered, m_boardEditor,
                    &BoardEditor::replaceChosenLinks);
        }
        menu.addSeparator();
        add("actionDelete");
        break;
    }
    case BoardEditor::MenuTarget::Text: {
        QAction *edit =
            menu.addAction(BoardEditor::actionName(BoardEditor::Action::EditText) + QStringLiteral("…"));
        connect(edit, &QAction::triggered, m_boardEditor, &BoardEditor::editMenuText);
        QMenu *height = menu.addMenu(BoardEditor::actionName(BoardEditor::Action::TextHeight));
        const Coord current = m_boardEditor->chosenTextsHeight();
        for (const Coord size : BOARD_TEXT_HEIGHTS) {
            QAction *choice = height->addAction(formatMmShortUnit(size));
            choice->setCheckable(true);
            choice->setChecked(size == current);
            connect(choice, &QAction::triggered, m_boardEditor,
                    [this, size] { m_boardEditor->setChosenTextsHeight(size); });
        }
        height->addSeparator();
        QAction *other = height->addAction(tr("Other") + QStringLiteral("…"));
        connect(other, &QAction::triggered, m_boardEditor, &BoardEditor::editMenuTextHeight);
        QMenu *layer = menu.addMenu(BoardEditor::actionName(BoardEditor::Action::TextSide));
        const std::optional<BoardSide> side = m_boardEditor->chosenTextsSide();
        for (const BoardSide choiceSide : {BoardSide::Top, BoardSide::Bottom}) {
            QAction *choice = layer->addAction(BoardEditor::sideName(choiceSide));
            choice->setCheckable(true);
            choice->setChecked(side == choiceSide);
            connect(choice, &QAction::triggered, m_boardEditor,
                    [this, choiceSide] { m_boardEditor->setChosenTextsSide(choiceSide); });
        }
        add("actionRotate");
        menu.addSeparator();
        add("actionCopy");
        add("actionDuplicate");
        add("actionDelete");
        break;
    }
    case BoardEditor::MenuTarget::Zone: {
        // A net for copper areas only; both sides for keep-outs only; a
        // slot goes through the board.
        const std::optional<ZoneKind> kind = m_boardEditor->chosenZonesKind();
        const bool keepOut = kind == ZoneKind::KeepOut;
        if (kind == ZoneKind::Copper) {
            QMenu *net = menu.addMenu(BoardEditor::actionName(BoardEditor::Action::ZoneNet));
            fillNetMenu(net, m_boardEditor->chosenZonesNet(),
                        [this](const QString &name) { m_boardEditor->setChosenZonesNet(name); });
        }
        if (m_document->design().board.copper == CopperSides::Both
            && kind != ZoneKind::Slot) {
            QMenu *layer = menu.addMenu(BoardEditor::actionName(
                keepOut ? BoardEditor::Action::KeepOutSides : BoardEditor::Action::ZoneSide));
            fillSidesMenu(layer, m_boardEditor->chosenZonesSides(), keepOut,
                          [this](CopperSides sides) { m_boardEditor->setChosenZonesSides(sides); });
        }
        addLock();
        menu.addSeparator();
        add("actionDelete");
        menu.addSeparator();
        addBoardItems();
        break;
    }
    case BoardEditor::MenuTarget::Corner:
    case BoardEditor::MenuTarget::Side:
        addLock();
        if (target == BoardEditor::MenuTarget::Corner && !m_boardEditor->isOutlineLocked()) {
            QAction *round =
                menu.addAction(BoardEditor::actionName(BoardEditor::Action::RoundCorner));
            connect(round, &QAction::triggered, m_boardEditor,
                    &BoardEditor::editMenuCornerRadius);
            // A board keeps three corners at least.
            if (m_document->design().board.outline.size() > 3) {
                QAction *remove =
                    menu.addAction(BoardEditor::actionName(BoardEditor::Action::DeleteCorner));
                connect(remove, &QAction::triggered, m_boardEditor,
                        &BoardEditor::deleteMenuCorner);
            }
        }
        break;
    case BoardEditor::MenuTarget::None:
        addBoardItems();
        break;
    }
    menu.exec(globalPos);
}

QAction *MainWindow::addChoice(QMenu *menu, QActionGroup *group, const QString &text, bool checked)
{
    QAction *action = menu->addAction(text);
    action->setCheckable(true);
    action->setChecked(checked);
    group->addAction(action);
    return action;
}

void MainWindow::applyGridStyle(GridStyle style)
{
    m_canvas->setGridStyle(style);
    AppSettings::setGridStyle(style);
}

void MainWindow::applyCursorStyle(CursorStyle style)
{
    m_canvas->setCursorStyle(style);
    AppSettings::setCursorStyle(style);
}

void MainWindow::addBackgroundMenu(QMenu *menu, QMenu *closing)
{
    // A table of pale colours, each a piece of paper with a wire and a
    // symbol on it; its code is its tip. The sheet shown takes the colour
    // under the mouse until the mouse leaves it or the menu closes.
    QMenu *backgroundMenu = menu->addMenu(tr("Sheet background"));
    backgroundMenu->setObjectName(QStringLiteral("menuSheetBackground"));
    connect(backgroundMenu, &QMenu::aboutToHide, this, &MainWindow::updateCanvasBackground);
    // Made anew each time: the colour may have been chosen in another menu.
    connect(backgroundMenu, &QMenu::aboutToShow, this, [this, backgroundMenu, closing] {
        backgroundMenu->clear();
        addSwatchTable(backgroundMenu, AppSettings::sheetBackgrounds(),
                       AppSettings::sheetBackground(), QSize(SWATCH_WIDTH, SWATCH_HEIGHT),
                       SWATCH_COLUMNS, paperSwatch,
                       [this](const QColor &color) { applySheetBackground(color); }, this,
                       closing);
    });
}

void MainWindow::applySheetBackground(const QColor &color)
{
    AppSettings::setSheetBackground(color);
    updateCanvasBackground();
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Enter || event->type() == QEvent::Leave) {
        const QVariant color = watched->property(SWATCH_COLOR_PROPERTY);
        if (color.isValid() && event->type() == QEvent::Enter)
            previewSheetBackground(color.value<QColor>());
        else if (color.isValid())
            updateCanvasBackground();
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::previewSheetBackground(const QColor &color)
{
    if (isSheetShown())
        m_canvas->setBackgroundColor(color);
}

bool MainWindow::isSheetShown() const
{
    return m_designItem->isVisible() && m_designItem->page() != m_designItem->boardPage();
}

void MainWindow::updateCanvasBackground()
{
    if (isSheetShown())
        m_canvas->setBackgroundColor(AppSettings::sheetBackground());
    else if (m_designItem->isVisible())
        m_canvas->setBackgroundColor(paintcolor::boardBackground());
    else
        m_canvas->setBackgroundColor(paintcolor::background());
}

void MainWindow::applyZoomCenterAndWarp(bool on)
{
    m_canvas->setZoomCenterAndWarp(on);
    AppSettings::setZoomCenterAndWarp(on);
}

void MainWindow::newProject()
{
    storeViews();
    m_views.clear();
    m_shownViewKey.clear();
    m_document->startNew();
    m_lastRouteReport.clear();
    showPage(0);
    updateTitle();
    showStatus(QString());
}

bool MainWindow::openProject(const QString &path)
{
    QString error;
    QStringList problems;
    // Opened from the board, the project opens on its board.
    const bool fromBoard = m_boardEditor->isActive();
    storeViews();
    if (!m_document->open(path, error, &problems)) {
        alert(Alert::error(error));
        return false;
    }
    m_views = readProjectView(path);
    m_shownViewKey.clear();
    m_lastRouteReport.clear();
    showPage(fromBoard ? m_designItem->boardPage() : 0);
    updateTitle();
    AppSettings::addRecentProject(path);
    // The first problem in full, and how many more there are; or where it is.
    if (problems.isEmpty()) {
        showStatus(path);
    } else {
        QString message = problems.first();
        if (problems.size() > 1) {
            message += QStringLiteral(" — ") + tr("more problems with the project library")
                       + QStringLiteral(": ") + QString::number(problems.size() - 1);
        }
        alert(Alert::warning(message, QStringLiteral("projectLibraryProblems")));
    }
    offerAutosave();
    return true;
}

bool MainWindow::saveProjectAs(const QString &parentFolder, const QString &name)
{
    QString error;
    if (!m_document->saveAsNewFolder(parentFolder, name, error)) {
        alert(Alert::error(error));
        return false;
    }
    updateTitle();
    AppSettings::addRecentProject(m_document->projectPath());
    showStatus(m_document->projectPath());
    return true;
}

bool MainWindow::confirmLeavingProject()
{
    if (!m_document->isModified()) {
        // Changes undone back to the files may have left a copy behind.
        m_document->dropAutosave();
        return true;
    }
    QMessageBox box(QMessageBox::Warning, tr("Unsaved changes"),
                    tr("Save the changes to the project") + QLatin1Char('?'),
                    QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
    box.setObjectName(QStringLiteral("unsavedChangesBox"));
    box.setDefaultButton(QMessageBox::Save);
    switch (box.exec()) {
    case QMessageBox::Save:
        // A save that failed or was cancelled keeps the project open.
        return saveProject();
    case QMessageBox::Discard:
        m_document->dropAutosave();
        return true;
    default:
        return false;
    }
}

void MainWindow::autosaveProject()
{
    QString error;
    if (!m_document->autosave(error))
        alert(Alert::error(error));
}

void MainWindow::offerAutosave()
{
    if (!Document::hasAutosave(m_document->projectPath()))
        return;
    QMessageBox box(QMessageBox::Question, tr("Unsaved changes"),
                    tr("The project has changes that were not saved last time") + QStringLiteral(".\n")
                        + tr("Restore them") + QLatin1Char('?'),
                    QMessageBox::Yes | QMessageBox::No, this);
    box.setObjectName(QStringLiteral("restoreAutosaveBox"));
    box.setDefaultButton(QMessageBox::Yes);
    if (box.exec() != QMessageBox::Yes) {
        m_document->dropAutosave();
        return;
    }
    QString error;
    if (!m_document->restoreAutosave(error))
        alert(Alert::error(error));
}

void MainWindow::chooseProjectsFolder()
{
    const QString folder = QFileDialog::getExistingDirectory(this, tr("Projects folder"),
                                                             AppSettings::projectsFolder());
    if (folder.isEmpty())
        return;
    AppSettings::setProjectsFolder(folder);
    // The dialogs start there from now on.
    AppSettings::setLastProjectFolder(folder);
}

void MainWindow::chooseNewProject()
{
    if (confirmLeavingProject())
        newProject();
}

void MainWindow::chooseProjectToOpen()
{
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Open project"), AppSettings::projectDialogFolder(),
        tr("PocketPCB projects") + QStringLiteral(" (*") + QLatin1String(FILE_EXT_PROJECT)
            + QLatin1Char(')'));
    // Asked once a project is chosen: a dialog closed without one leaves
    // the open project as it is.
    if (!path.isEmpty())
        leaveAndOpenProject(path);
}

void MainWindow::leaveAndOpenProject(const QString &path)
{
    if (!confirmLeavingProject())
        return;
    // The project file lies in the project's own folder.
    AppSettings::setLastProjectFolder(QFileInfo(QFileInfo(path).absolutePath()).absolutePath());
    openProject(path);
}

void MainWindow::updateRecentMenu()
{
    fillRecentMenu(m_recentMenu);
    const bool any = !AppSettings::recentProjects().isEmpty();
    m_recentMenu->setEnabled(any);
    if (QAction *last = findChild<QAction *>(QStringLiteral("actionOpenLastProject")))
        last->setEnabled(any);
}

QString MainWindow::lastProjectTitle()
{
    return tr("Open last project");
}

void MainWindow::openLastProject()
{
    const QStringList paths = AppSettings::recentProjects();
    if (paths.isEmpty()) {
        showStatus(tr("No recent projects"));
        return;
    }
    openRecentProject(paths.first());
}

void MainWindow::fillRecentMenu(QMenu *menu)
{
    menu->clear();
    const QStringList paths = AppSettings::recentProjects();
    if (paths.isEmpty()) {
        menu->addAction(tr("No recent projects"))->setEnabled(false);
        return;
    }
    for (const QString &path : paths) {
        QAction *action = menu->addAction(QFileInfo(path).completeBaseName());
        action->setToolTip(QDir::toNativeSeparators(path));
        connect(action, &QAction::triggered, this, [this, path] { openRecentProject(path); });
    }
    menu->addSeparator();
    QAction *clearAction = menu->addAction(tr("Clear list"));
    clearAction->setObjectName(QStringLiteral("actionClearRecentProjects"));
    connect(clearAction, &QAction::triggered, this, [] { AppSettings::clearRecentProjects(); });
}

void MainWindow::openRecentProject(const QString &path)
{
    if (!QFileInfo::exists(path)) {
        AppSettings::removeRecentProject(path);
        alert(Alert::error(tr("The project is no longer there") + QStringLiteral(": ")
                           + QDir::toNativeSeparators(path)));
        return;
    }
    leaveAndOpenProject(path);
}

bool MainWindow::saveProject()
{
    if (m_document->projectPath().isEmpty())
        return chooseProjectToSaveAs();
    QString error;
    if (!m_document->save(error)) {
        alert(Alert::error(error));
        return false;
    }
    showStatus(m_document->projectPath());
    return true;
}

void MainWindow::setRevision(const QString &revision)
{
    if (revision == m_document->design().project.titleBlock.revision)
        return;
    Design changed = m_document->design();
    changed.project.titleBlock.revision = revision;
    m_document->change(revision.isEmpty() ? revisionWord()
                                          : revisionWord() + QLatin1Char(' ') + revision,
                       changed);
}

void MainWindow::openVersionCopy(int number, const QString &path)
{
    auto *window = new MainWindow;
    window->setAttribute(Qt::WA_DeleteOnClose);
    if (!window->showVersionCopy(number, path, m_document->projectPath())) {
        alert(Alert::error(window->statusText()));
        window->deleteLater();
        return;
    }
    window->show();
}

void MainWindow::compareWithVersion(int number, const QString &path)
{
    Design design;
    QString error;
    if (!readProjectVersion(path, design, error)) {
        QMessageBox::warning(this, VersionsPanel::compareTitle(), error);
        return;
    }
    m_differencesPanel->setVersion(number, design);
    m_differencesDock->show();
    m_differencesDock->raise();
}

void MainWindow::compareVersions(int number, const QString &path, int laterNumber,
                                 const QString &laterPath)
{
    Design design;
    Design later;
    QString error;
    if (!readProjectVersion(path, design, error) || !readProjectVersion(laterPath, later, error)) {
        QMessageBox::warning(this, VersionsPanel::compareTwoTitle(), error);
        return;
    }
    m_differencesPanel->setVersions(number, design, laterNumber, later);
    m_differencesDock->show();
    m_differencesDock->raise();
}

void MainWindow::showDifference(const DesignDifference &difference)
{
    if (differenceGroup(difference.kind) != DifferenceGroup::Board) {
        showComponents(difference.objects);
        return;
    }
    if (m_designItem->page() != m_designItem->boardPage())
        showPage(m_designItem->boardPage());
    if (difference.objects.size() == 1) {
        const Placement *placement =
            findById(m_document->design().board.placements, *difference.objects.cbegin());
        if (placement != nullptr)
            m_canvas->setView(toMm(placement->at), m_canvas->pixelsPerMm());
    }
    m_boardEditor->setChosen(difference.objects);
}

bool MainWindow::showVersionCopy(int number, const QString &path, const QString &projectPath)
{
    auto folder = std::make_unique<QTemporaryDir>();
    QString copyPath;
    QString error;
    if (!folder->isValid() || !unpackProjectVersion(path, folder->path(), copyPath, error)
        || !m_document->open(copyPath, error)) {
        // The window opening it tells it.
        showStatus(error.isEmpty() ? Document::readOnlyMessage() : error);
        return false;
    }
    m_document->setReadOnly(true);
    // What is printed or exported from it goes beside the project's own.
    m_document->setOutputPlace(projectPath, QStringLiteral("-v%1").arg(number));
    m_versionFolder = std::move(folder);
    m_versionTitle = tr("Version %1").arg(number);
    m_versionBand->setText(m_versionTitle + QStringLiteral(", ") + tr("read only"));
    m_versionBand->show();
    m_views.clear();
    m_shownViewKey.clear();
    showPage(0);
    updateTitle();
    showStatus(Document::readOnlyMessage());
    return true;
}

void MainWindow::exportGerberFiles()
{
    // The files for the factory are made from the project, not a copy.
    if (m_document->isReadOnly()) {
        showStatus(Document::readOnlyMessage());
        return;
    }
    QString message = gerberExportProblem(m_document->design());
    if (message.isEmpty()) {
        if (!askGerberDoubts(this, gerberExportDoubts(m_document->design())))
            return;
        QString revision = m_document->design().project.titleBlock.revision;
        if (!askGerberRevision(this, revision))
            return;
        setRevision(revision);
        // What goes to the factory is saved, and kept as a version.
        if ((m_document->projectPath().isEmpty() || m_document->isModified()) && !saveProject())
            return;
        if (exportGerber(*m_document, message)) {
            QString versionPath;
            QString error;
            if (!saveChangedProjectVersion(m_document->projectPath(),
                                           m_document->design().project,
                                           QStringLiteral("Gerber"),
                                           QDateTime::currentDateTime(), versionPath, error)) {
                QMessageBox::warning(this, exportGerberTitle(),
                                     message + QLatin1Char('\n') + error);
                return;
            }
            if (!versionPath.isEmpty()) {
                message += QLatin1Char('\n') + writtenMessage(versionPath);
                m_versionsPanel->refresh();
            }
            // The work after the files went to the factory goes on under the
            // next revision, when the user says so.
            QMessageBox box(QMessageBox::Information, exportGerberTitle(), message,
                            QMessageBox::Ok, this);
            box.setObjectName(QStringLiteral("gerberDoneBox"));
            const QString next = nextRevision(revision);
            QAbstractButton *nextButton =
                box.addButton(tr("Start revision %1").arg(next), QMessageBox::ActionRole);
            nextButton->setObjectName(QStringLiteral("startNextRevision"));
            box.exec();
            if (box.clickedButton() == nextButton)
                setRevision(next);
            return;
        }
    }
    QMessageBox::warning(this, exportGerberTitle(), message);
}

bool MainWindow::saveVersion()
{
    if (m_document->isReadOnly()) {
        showStatus(Document::readOnlyMessage());
        return false;
    }
    bool ok = false;
    const QString description =
        QInputDialog::getText(this, tr("Save version"), tr("What changed") + QLatin1Char(':'),
                              QLineEdit::Normal, QString(), &ok)
            .trimmed();
    if (!ok)
        return false;
    if ((m_document->projectPath().isEmpty() || m_document->isModified()) && !saveProject())
        return false;
    QString path;
    QString error;
    if (!saveProjectVersion(m_document->projectPath(), m_document->design().project, description,
                            QDateTime::currentDateTime(), path, error)) {
        QMessageBox::warning(this, tr("Save version"), error);
        return false;
    }
    showStatus(writtenMessage(path));
    m_versionsPanel->refresh();
    return true;
}

void MainWindow::restoreVersion(int number, const QString &path)
{
    // What is not kept in a version yet may be kept first.
    bool changed = m_document->isModified();
    QString error;
    if (!changed
        && !projectChangedSinceVersion(m_document->projectPath(), m_document->design().project,
                                       changed, error))
        changed = true;
    if (changed) {
        QMessageBox box(QMessageBox::Question, VersionsPanel::restoreTitle(),
                        tr("Save the current project as a version first") + QLatin1Char('?'),
                        QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, this);
        box.setObjectName(QStringLiteral("saveBeforeRestoreBox"));
        box.setDefaultButton(QMessageBox::Yes);
        const int answer = box.exec();
        if (answer == QMessageBox::Cancel || (answer == QMessageBox::Yes && !saveVersion()))
            return;
    }
    Design design;
    if (!readProjectVersion(path, design, error)) {
        QMessageBox::warning(this, VersionsPanel::restoreTitle(), error);
        return;
    }
    m_document->change(tr("Restore version %1").arg(number), design);
}

bool MainWindow::chooseProjectToSaveAs()
{
    const QString path = m_document->projectPath();
    const QString name = path.isEmpty() ? tr("untitled") : QFileInfo(path).completeBaseName();
    const QString parentFolder = AppSettings::projectDialogFolder();

    SaveProjectDialog dialog(name, parentFolder, this);
    if (dialog.exec() != QDialog::Accepted)
        return false;
    AppSettings::setLastProjectFolder(dialog.parentFolder());
    return saveProjectAs(dialog.parentFolder(), dialog.name());
}

void MainWindow::updatePartsFromLibrary()
{
    // A copy: the dialog waits for the user.
    const Design design = m_document->design();
    const QList<PartDifference> differences = partDifferences(design, m_library.items);
    if (differences.isEmpty()) {
        QMessageBox::information(this, UpdatePartsDialog::title(),
                                 UpdatePartsDialog::nothingToUpdate() + QLatin1Char('.'));
        return;
    }
    UpdatePartsDialog dialog(differences, m_library.items, this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    m_document->change(UpdatePartsDialog::title(),
                       UpdatePartsDialog::updated(design, m_library.items, dialog.chosenParts(),
                                                  dialog.chosenPowerSymbols()));
}

void MainWindow::updateBoardFromSchematic()
{
    const BoardUpdate update = boardUpdatedFromSchematic(m_document->design());
    if (!update.sharedNames.isEmpty()) {
        QMessageBox::warning(this, UpdateBoardDialog::title(),
                             UpdateBoardDialog::sharedNamesText(update.sharedNames));
        return;
    }
    if (update.changes.isEmpty()) {
        QMessageBox::information(this, UpdateBoardDialog::title(),
                                 UpdateBoardDialog::nothingToUpdate() + QLatin1Char('.'));
        return;
    }
    UpdateBoardDialog dialog(update.changes, this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    Design design = m_document->design();
    design.board = update.board;
    design.project = update.project;
    const int board = m_designItem->boardPage();
    m_document->change(UpdateBoardDialog::title(), design, board);
    showPage(board);
}

void MainWindow::editProjectProperties()
{
    ProjectPropertiesDialog dialog(m_document->design(), this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    m_document->change(ProjectPropertiesDialog::title(), dialog.design());
}

void MainWindow::showComponents(const QSet<ObjectId> &ids)
{
    const QList<Sheet> &sheets = m_document->design().schematic.sheets;
    for (int page = 0; page < sheets.size(); ++page) {
        for (const Component &component : sheets.at(page).components) {
            if (ids.contains(component.id)) {
                showPage(page);
                m_sheetEditor->setSelection(ids);
                return;
            }
        }
    }
}

bool MainWindow::showPlacements(const QList<Component> &components)
{
    QSet<QString> designators;
    for (const Component &component : components)
        designators.insert(component.designator);
    QSet<ObjectId> found;
    QRectF around;
    for (const Placement &placement : m_document->design().board.placements) {
        if (!designators.contains(placement.designator))
            continue;
        found.insert(placement.id);
        const QRectF at(toMm(placement.at), QSizeF(0, 0));
        around = around.isNull() ? at : around.united(at);
    }
    if (found.isEmpty())
        return false;
    if (m_designItem->page() != m_designItem->boardPage())
        showPage(m_designItem->boardPage());
    m_canvas->setView(around.center(), m_canvas->pixelsPerMm());
    m_boardEditor->setChosen(found);
    return true;
}

void MainWindow::showPage(int page, bool fit)
{
    leaveBoard3d();
    rememberView();
    showProject();
    m_designItem->setPage(page);
    m_shownViewKey = pageViewKey(m_designItem->page());
    updateCanvasBackground();
    // The tab follows the page, not the other way round.
    m_sheetTabs->setCurrentPage(m_designItem->page());
    const int shown = m_designItem->page();
    m_sheetEditor->setSheet(shown == m_designItem->boardPage() ? -1 : shown);
    m_boardEditor->setActive(shown == m_designItem->boardPage());
    applyProjectGrid();
    updateUnrouted();
    if (fit)
        showPageView();
}

void MainWindow::showBoard3d()
{
    if (!m_board3dShown)
        showPage(m_designItem->boardPage());
    m_sheetTabs->setBoard3dOpen(true);
    m_sheetTabs->setBoard3dCurrent();
    if (m_board3dShown)
        return;
    m_board3dShown = true;
    m_boardEditor->setActive(false);
    m_canvas->hide();
    m_board3d->show();
    m_board3d->setFocus();
    updateTools();
    updateUnrouted();
}

void MainWindow::leaveBoard3d()
{
    if (!m_board3dShown)
        return;
    m_board3dShown = false;
    m_board3d->hide();
    m_canvas->show();
}

void MainWindow::closeBoard3d()
{
    m_sheetTabs->setBoard3dOpen(false);
    if (m_board3dShown)
        showPage(m_designItem->boardPage());
}

QString MainWindow::pageViewKey(int page) const
{
    const QList<Sheet> &sheets = m_document->design().schematic.sheets;
    if (page >= 0 && page < sheets.size())
        return idToString(sheets.at(page).id);
    return QLatin1String(BOARD_VIEW_KEY);
}

void MainWindow::rememberView()
{
    if (m_designItem->isVisible() && !m_shownViewKey.isEmpty()) {
        m_views.insert(m_shownViewKey,
                       PageView{m_canvas->viewCenter(), m_canvas->pixelsPerMm()});
    }
}

void MainWindow::createToolBar()
{
    QToolBar *bar = new QToolBar(tr("Tools"), this);
    bar->setObjectName(QStringLiteral("mainBar"));
    bar->setMovable(false);
    // The menu is on it: it cannot be hidden.
    bar->toggleViewAction()->setVisible(false);
    styleToolBar(bar);
    addToolBar(Qt::TopToolBarArea, bar);
    const QColor color = bar->palette().color(QPalette::WindowText);

    // The menus hold the actions but are not on the window: the window
    // takes their keys itself.
    const std::function<void(const QMenu *)> takeKeys = [this, &takeKeys](const QMenu *menu) {
        for (QAction *action : menu->actions()) {
            if (action->menu() != nullptr)
                takeKeys(action->menu());
            else if (!action->shortcuts().isEmpty())
                addAction(action);
        }
    };
    takeKeys(m_mainMenu);

    QToolButton *menuButton = new QToolButton(bar);
    menuButton->setObjectName(QStringLiteral("mainMenuButton"));
    menuButton->setIcon(toolIcon(ToolIcon::Menu, color));
    menuButton->setMenu(m_mainMenu);
    menuButton->setPopupMode(QToolButton::InstantPopup);
    const QKeySequence menuKey(Qt::Key_F10);
    menuButton->setToolTip(tr("Menu") + QStringLiteral(" (")
                           + menuKey.toString(QKeySequence::NativeText) + QLatin1Char(')'));
    bar->addWidget(menuButton);
    QAction *menuKeyAction = new QAction(this);
    menuKeyAction->setShortcut(menuKey);
    connect(menuKeyAction, &QAction::triggered, menuButton, &QToolButton::showMenu);
    addAction(menuKeyAction);

    // An action of the menus with its picture, and its key in its tip.
    const auto dress = [this, &color](const char *name, ToolIcon icon) {
        QAction *action = findChild<QAction *>(QLatin1String(name));
        Q_ASSERT(action != nullptr);
        action->setIcon(toolIcon(icon, color));
        QString tip = action->text();
        tip.remove(QLatin1Char('&'));
        if (!action->shortcut().isEmpty())
            tip += QStringLiteral(" (") + action->shortcut().toString(QKeySequence::NativeText)
                   + QLatin1Char(')');
        action->setToolTip(tip);
        return action;
    };
    // The same, put on the strip.
    const auto put = [bar, &dress](const char *name, ToolIcon icon) {
        QAction *action = dress(name, icon);
        bar->addAction(action);
        return action;
    };
    // A gap that grows with the window: the modes stay in the middle.
    const auto stretch = [bar] {
        QWidget *spacer = new QWidget(bar);
        spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        bar->addWidget(spacer);
    };

    // The recent projects, read again each time the button opens them: the
    // list may change in another window of the program as well.
    QMenu *recentMenu = new QMenu(this);
    recentMenu->setToolTipsVisible(true);
    connect(recentMenu, &QMenu::aboutToShow, this,
            [this, recentMenu] { fillRecentMenu(recentMenu); });
    // A click opens the last project, the arrow the list.
    QAction *lastTool = new QAction(lastProjectTitle(), this);
    lastTool->setObjectName(QStringLiteral("actionOpenLastProjectTool"));
    lastTool->setIcon(toolIcon(ToolIcon::Recent, color));
    lastTool->setToolTip(
        lastProjectTitle() + QStringLiteral(" (")
        + QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_O).toString(QKeySequence::NativeText)
        + QStringLiteral("), ") + m_recentMenu->title().toLower());
    connect(lastTool, &QAction::triggered, this, &MainWindow::openLastProject);
    QToolButton *recentButton = new QToolButton(bar);
    recentButton->setObjectName(QStringLiteral("recentProjectsButton"));
    recentButton->setDefaultAction(lastTool);
    recentButton->setMenu(recentMenu);
    recentButton->setPopupMode(QToolButton::MenuButtonPopup);
    bar->addWidget(recentButton);
    // Without the dots of the menu item in its tip: the button opens it.
    QAction *properties = put("actionProjectProperties", ToolIcon::ProjectProperties);
    properties->setToolTip(ProjectPropertiesDialog::title());
    m_saveButton = qobject_cast<QToolButton *>(
        bar->widgetForAction(put("actionSaveProject", ToolIcon::Save)));
    // On red while something is not saved.
    updateSaveButton();
    // Print and PDF act on the page shown: the print dialog opens on it
    // (see updateTools()), PDF its button Enter presses.
    struct PageTool
    {
        const char *name;
        ToolIcon icon;
        const char *schematic;
    };
    for (const PageTool &page : {PageTool{"actionPrintTool", ToolIcon::Print, "actionPrintSchematic"},
                                 PageTool{"actionPdfTool", ToolIcon::Pdf,
                                          "actionExportSchematicPdf"}}) {
        // The menu items keep their pictures.
        dress(page.schematic, page.icon);
        QAction *tool = new QAction(this);
        tool->setObjectName(QLatin1String(page.name));
        tool->setIcon(toolIcon(page.icon, color));
        const bool pdf = page.icon == ToolIcon::Pdf;
        connect(tool, &QAction::triggered, this, [this, pdf] {
            const bool board = m_designItem->page() == m_designItem->boardPage();
            printProjectAs(m_board3dShown ? PrintSubject::Board3d
                           : board        ? PrintSubject::Board
                                          : PrintSubject::Schematic,
                           pdf);
        });
        bar->addAction(tool);
    }
    dress("actionPrintBoard", ToolIcon::Print);
    // The user guide, and the rest of Help under the arrow.
    QToolButton *helpButton = new QToolButton(bar);
    helpButton->setObjectName(QStringLiteral("helpButton"));
    helpButton->setDefaultAction(dress("actionUserGuide", ToolIcon::Help));
    helpButton->setMenu(findChild<QMenu *>(QStringLiteral("menuHelp")));
    helpButton->setPopupMode(QToolButton::MenuButtonPopup);
    bar->addWidget(helpButton);
    // A gap that does not grow.
    const auto gap = [bar] {
        QWidget *spacer = new QWidget(bar);
        spacer->setFixedWidth(GROUP_GAP);
        return bar->addWidget(spacer);
    };
    // Undo and Redo a gap away from the file buttons, the zoom buttons a
    // gap after them.
    gap();
    put("actionUndo", ToolIcon::Undo);
    put("actionRedo", ToolIcon::Redo);
    gap();
    put("actionZoomIn", ToolIcon::ZoomIn);
    put("actionZoomOut", ToolIcon::ZoomOut);
    put("actionZoomFit", ToolIcon::ZoomFit);
    put("actionZoomFitDrawing", ToolIcon::ZoomFitDrawing);
    put("actionActualSize", ToolIcon::ActualSize);
    // The grid lit while the button is held down.
    QAction *brightGrid = new QAction(tr("Brighter grid while held"), this);
    brightGrid->setObjectName(QStringLiteral("actionBrightGrid"));
    put("actionBrightGrid", ToolIcon::BrightGrid);
    if (auto *button = qobject_cast<QToolButton *>(bar->widgetForAction(brightGrid))) {
        connect(button, &QToolButton::pressed, m_canvas, [this] { m_canvas->setGridBright(true); });
        connect(button, &QToolButton::released, m_canvas,
                [this] { m_canvas->setGridBright(false); });
    }
    stretch();

    // The modes in the middle, one pressed: those of the sheet editor or of
    // the board editor, whichever page is shown; Select serves both.
    // Update board from schematic, on the strip of the board a gap before
    // the lock: an action of its own, so that the File menu keeps its item.
    // Its gap goes with it.
    QAction *updateBoardTool = new QAction(
        findChild<QAction *>(QStringLiteral("actionUpdateBoard"))->text(), this);
    updateBoardTool->setObjectName(QStringLiteral("actionUpdateBoardTool"));
    updateBoardTool->setIcon(toolIcon(ToolIcon::UpdateBoard, color));
    QString updateTip = updateBoardTool->text();
    updateTip.remove(QStringLiteral("…"));
    updateBoardTool->setToolTip(updateTip + QStringLiteral(" (")
                                + QKeySequence(Qt::Key_F8).toString(QKeySequence::NativeText)
                                + QLatin1Char(')'));
    connect(updateBoardTool, &QAction::triggered, this, &MainWindow::updateBoardFromSchematic);
    bar->addAction(updateBoardTool);
    QAction *updateGap = gap();
    updateGap->setObjectName(QStringLiteral("updateBoardGap"));
    // The lock a gap before the modes.
    put("actionLock", ToolIcon::Lock);
    gap();
    QAction *select = new QAction(selectTitle(), this);
    select->setObjectName(QStringLiteral("actionSelectTool"));
    select->setCheckable(true);
    connect(select, &QAction::triggered, this, &MainWindow::chooseSelectTool);
    put("actionSelectTool", ToolIcon::Select);
    select->setToolTip(select->text() + QStringLiteral(" (")
                       + QKeySequence(Qt::Key_Escape).toString(QKeySequence::NativeText)
                       + QLatin1Char(')'));
    connect(select, &QAction::triggered, this, &MainWindow::updateTools);
    // After the action's own work: a click on a pressed button leaves it
    // pressed while the mode goes on.
    const auto addModes = [this](const QList<QPair<int, QAction *>> &modes,
                                 QHash<int, QAction *> &toolActions, QList<QAction *> &actions) {
        for (const auto &[tool, action] : modes) {
            action->setCheckable(true);
            toolActions.insert(tool, action);
            actions.append(action);
            connect(action, &QAction::triggered, this, &MainWindow::updateTools);
        }
    };
    addModes({{int(SheetEditor::Tool::Wire), put("actionWire", ToolIcon::Wire)},
              {int(SheetEditor::Tool::Bus), put("actionBus", ToolIcon::Bus)},
              {int(SheetEditor::Tool::Label), put("actionPlaceLabel", ToolIcon::Label)},
              {int(SheetEditor::Tool::Power), put("actionPlacePower", ToolIcon::Power)},
              {int(SheetEditor::Tool::NoConnect),
               put("actionPlaceNoConnect", ToolIcon::NoConnect)},
              {int(SheetEditor::Tool::Line), put("actionDrawSheetLine", ToolIcon::DrawLine)},
              {int(SheetEditor::Tool::Text),
               put("actionPlaceSheetText", ToolIcon::SheetText)}},
             m_toolActions, m_sheetActions);
    // The outline of the board is drawn, cut and made a rectangle from one
    // button, and copper areas drawn the same way: it does what was chosen
    // last from its arrow, the first of it, Rectangular board, at first.
    QAction *rectangleBoard = put("actionRectangleBoard", ToolIcon::RectangleBoard);
    QAction *drawOutline = dress("actionDrawOutline", ToolIcon::Outline);
    QAction *cutOut = dress("actionCutOut", ToolIcon::CutOut);
    QAction *drawZone = dress("actionDrawZone", ToolIcon::Zone);
    QAction *drawKeepOut = dress("actionDrawKeepOut", ToolIcon::KeepOut);
    QAction *drawSlot = dress("actionDrawSlot", ToolIcon::Slot);
    addModes({{int(BoardEditor::Tool::Outline), drawOutline},
              {int(BoardEditor::Tool::CutOut), cutOut}},
             m_boardToolActions, m_boardActions);
    m_boardActions.append(rectangleBoard);
    // A locked outline is not drawn anew, cut or made a rectangle (see
    // updateTools()); these are the actions it stops.
    m_outlineActions = m_boardActions;
    addModes({{int(BoardEditor::Tool::Zone), drawZone},
              {int(BoardEditor::Tool::KeepOut), drawKeepOut},
              {int(BoardEditor::Tool::Slot), drawSlot}},
             m_boardToolActions, m_boardActions);
    m_outlineButtonActions = m_outlineActions;
    m_outlineButtonActions << drawZone << drawKeepOut << drawSlot;
    auto *outlineButton = qobject_cast<QToolButton *>(bar->widgetForAction(rectangleBoard));
    Q_ASSERT(outlineButton != nullptr);
    m_outlineButton = outlineButton;
    QMenu *outlineMenu = new QMenu(this);
    outlineMenu->addActions({rectangleBoard, cutOut, drawOutline});
    outlineMenu->addSeparator();
    outlineMenu->addActions({drawZone, drawKeepOut, drawSlot});
    outlineButton->setMenu(outlineMenu);
    outlineButton->setPopupMode(QToolButton::MenuButtonPopup);
    connect(outlineMenu, &QMenu::triggered, outlineButton, &QToolButton::setDefaultAction);
    // Holes: the button places them, its arrow chooses their diameter.
    QAction *placeHole = put("actionPlaceHole", ToolIcon::Hole);
    addModes({{int(BoardEditor::Tool::Hole), placeHole},
              {int(BoardEditor::Tool::Track), put("actionLayTrack", ToolIcon::Track)},
              {int(BoardEditor::Tool::Measure), put("actionMeasureBoard", ToolIcon::Measure)}},
             m_boardToolActions, m_boardActions);
    // The via, side and wire link keys are only in the menu, and only on the
    // board.
    m_boardActions.append(findChild<QAction *>(QStringLiteral("actionVia")));
    m_boardActions.append(findChild<QAction *>(QStringLiteral("actionOtherSide")));
    m_boardActions.append(findChild<QAction *>(QStringLiteral("actionWireLink")));
    // The layer tracks are laid on: a click goes to the other one, as S
    // does, the arrow chooses one; the picture shows the one chosen in front
    // (see updateTools()).
    QAction *layer = new QAction(tr("Layer"), this);
    layer->setObjectName(QStringLiteral("actionLayer"));
    layer->setToolTip(layer->text() + QStringLiteral(" (")
                      + QKeySequence(Qt::Key_S).toString(QKeySequence::NativeText)
                      + QLatin1Char(')'));
    connect(layer, &QAction::triggered, m_boardEditor, &BoardEditor::switchSide);
    bar->addAction(layer);
    m_boardActions.append(layer);
    auto *layerButton = qobject_cast<QToolButton *>(bar->widgetForAction(layer));
    Q_ASSERT(layerButton != nullptr);
    QMenu *layerMenu = new QMenu(this);
    connect(layerMenu, &QMenu::aboutToShow, this, [this, layerMenu] {
        layerMenu->clear();
        for (const BoardSide side : {BoardSide::Top, BoardSide::Bottom}) {
            QAction *choice = layerMenu->addAction(BoardEditor::sideName(side));
            choice->setCheckable(true);
            choice->setChecked(m_boardEditor->trackSide() == side);
            connect(choice, &QAction::triggered, m_boardEditor,
                    [this, side] { m_boardEditor->setTrackSide(side); });
        }
    });
    layerButton->setMenu(layerMenu);
    layerButton->setPopupMode(QToolButton::MenuButtonPopup);
    // The silkscreen hidden while the button is down; its arrow hides the
    // rest. In the menus its mark shows, not the picture.
    QAction *hideSilkscreen = put("actionSilkscreen", ToolIcon::HideSilkscreen);
    hideSilkscreen->setIconVisibleInMenu(false);
    auto *hideButton = qobject_cast<QToolButton *>(bar->widgetForAction(hideSilkscreen));
    Q_ASSERT(hideButton != nullptr);
    QMenu *hideMenu = new QMenu(this);
    for (const char *name : {"actionHideTracks", "actionHideLinks", "actionHidePadLabels"})
        hideMenu->addAction(findChild<QAction *>(QLatin1String(name)));
    hideButton->setMenu(hideMenu);
    hideButton->setPopupMode(QToolButton::MenuButtonPopup);
    // The autoplacer, before the autorouter.
    // Its arrow shortens the connections of the parts as they stand, and
    // moves their texts apart.
    QAction *autoplace = put("actionAutoplace", ToolIcon::Autoplace);
    QMenu *placeMenu = new QMenu(this);
    placeMenu->addAction(findChild<QAction *>(QStringLiteral("actionShorten")));
    placeMenu->addAction(findChild<QAction *>(QStringLiteral("actionTextsApart")));
    auto *placeButton = qobject_cast<QToolButton *>(bar->widgetForAction(autoplace));
    Q_ASSERT(placeButton != nullptr);
    placeButton->setMenu(placeMenu);
    placeButton->setPopupMode(QToolButton::MenuButtonPopup);
    m_boardActions.append(autoplace);
    m_boardActions.append(findChild<QAction *>(QStringLiteral("actionShorten")));
    m_boardActions.append(findChild<QAction *>(QStringLiteral("actionTextsApart")));
    // The autorouter: the button lays every net, its arrow chooses which.
    QAction *autoroute =
        new QAction(BoardEditor::actionName(BoardEditor::Action::Autoroute), this);
    autoroute->setObjectName(QStringLiteral("actionAutoroute"));
    autoroute->setIcon(toolIcon(ToolIcon::Autoroute, color));
    connect(autoroute, &QAction::triggered, this, [this] { routeBoard(false); });
    bar->addAction(autoroute);
    QMenu *routeMenu = new QMenu(this);
    routeMenu->addActions({findChild<QAction *>(QStringLiteral("actionRouteAll")),
                           findChild<QAction *>(QStringLiteral("actionRouteChosen")),
                           findChild<QAction *>(QStringLiteral("actionRoutePreferBottom")),
                           findChild<QAction *>(QStringLiteral("actionRouteReport"))});
    auto *routeButton = qobject_cast<QToolButton *>(bar->widgetForAction(autoroute));
    Q_ASSERT(routeButton != nullptr);
    routeButton->setMenu(routeMenu);
    routeButton->setPopupMode(QToolButton::MenuButtonPopup);
    for (const char *name :
         {"actionAutoroute", "actionRouteAll", "actionRouteChosen", "actionRoutePreferBottom",
          "actionRouteReport"})
        m_boardActions.append(findChild<QAction *>(QLatin1String(name)));
    // The board in three dimensions, after the routing: a button saying so.
    QAction *board3dTool = put("actionBoard3d", ToolIcon::Board3d);
    board3dTool->setIconText(SheetTabs::board3dTitle());
    if (auto *button = qobject_cast<QToolButton *>(bar->widgetForAction(board3dTool))) {
        button->setToolButtonStyle(Qt::ToolButtonTextOnly);
        // As heavy as the lines of the pictures beside it.
        QFont font = button->font();
        font.setBold(true);
        button->setFont(font);
    }
    m_boardActions.append(board3dTool);
    // What is shown of the board, in View and the menu of the empty board.
    for (const char *name :
         {"actionSilkscreen", "actionHideTracks", "actionHideLinks", "actionHidePadLabels",
          "actionShowNarrowPlaces", "actionShowUnrouted"})
        m_boardActions.append(findChild<QAction *>(QLatin1String(name)));
    auto *holeButton = qobject_cast<QToolButton *>(bar->widgetForAction(placeHole));
    Q_ASSERT(holeButton != nullptr);
    QMenu *holeMenu = new QMenu(this);
    connect(holeMenu, &QMenu::aboutToShow, this,
            [this, holeMenu] { fillHoleMenu(holeMenu, false); });
    holeButton->setMenu(holeMenu);
    holeButton->setPopupMode(QToolButton::MenuButtonPopup);
    // The arrow of the Power button chooses the symbol it places.
    QMenu *powerMenu = new QMenu(this);
    connect(powerMenu, &QMenu::aboutToShow, this, [this, powerMenu] { fillPowerMenu(powerMenu); });
    auto *powerButton = qobject_cast<QToolButton *>(
        bar->widgetForAction(m_toolActions.value(int(SheetEditor::Tool::Power))));
    Q_ASSERT(powerButton != nullptr);
    powerButton->setMenu(powerMenu);
    powerButton->setPopupMode(QToolButton::MenuButtonPopup);
    // The arrow of the Line button sets the style and the width of lines.
    QMenu *lineMenu = new QMenu(this);
    connect(lineMenu, &QMenu::aboutToShow, this, [this, lineMenu] { fillLineMenu(lineMenu); });
    auto *lineButton = qobject_cast<QToolButton *>(
        bar->widgetForAction(m_toolActions.value(int(SheetEditor::Tool::Line))));
    Q_ASSERT(lineButton != nullptr);
    lineButton->setMenu(lineMenu);
    lineButton->setPopupMode(QToolButton::MenuButtonPopup);
    // The arrow of the Text button sets the letter height.
    QMenu *textMenu = new QMenu(this);
    connect(textMenu, &QMenu::aboutToShow, this, [this, textMenu] { fillTextMenu(textMenu); });
    auto *textButton = qobject_cast<QToolButton *>(
        bar->widgetForAction(m_toolActions.value(int(SheetEditor::Tool::Text))));
    Q_ASSERT(textButton != nullptr);
    textButton->setMenu(textMenu);
    textButton->setPopupMode(QToolButton::MenuButtonPopup);
    // In the menu and the menu of the sheet only, with their pictures.
    // Turning and deleting serve the board as well.
    dress("actionRotate", ToolIcon::Rotate);
    m_sheetActions.append(dress("actionMirror", ToolIcon::Mirror));
    m_sheetActions.append(findChild<QAction *>(QStringLiteral("actionFlipVertically")));
    m_sheetActions.append(findChild<QAction *>(QStringLiteral("actionSwapGates")));
    m_sheetActions.append(findChild<QAction *>(QStringLiteral("actionSwapInputs")));
    m_sheetActions.append(findChild<QAction *>(QStringLiteral("actionWiresClass")));
    dress("actionDelete", ToolIcon::Delete);

    // The switches of the panels, on the right, after the footprint
    // editor: a click opens the footprint chosen in the library, the arrow
    // offers a new one.
    stretch();
    QAction *footprintTool = new QAction(LibraryEditor::libraryEditorTitle(), this);
    footprintTool->setObjectName(QStringLiteral("actionFootprintEditor"));
    footprintTool->setIcon(toolIcon(ToolIcon::FootprintEditor, color));
    connect(footprintTool, &QAction::triggered, this, [this] { openFootprintEditor(false); });
    // Symbols first, then footprints, then parts.
    QMenu *footprintMenu = new QMenu(this);
    QAction *newSymbol = footprintMenu->addAction(SymbolEditor::newSymbolTitle());
    newSymbol->setObjectName(QStringLiteral("actionNewSymbol"));
    connect(newSymbol, &QAction::triggered, this, [this] { openSymbolEditor(true); });
    LibraryEditor::addNewSymbolFromActions(
        footprintMenu->addMenu(SymbolEditor::newSymbolFromTitle()),
        [this] { return showLibraryEditor(); });
    QAction *editSymbol = footprintMenu->addAction(tr("Edit symbol from library"));
    editSymbol->setObjectName(QStringLiteral("actionEditSymbol"));
    connect(editSymbol, &QAction::triggered, this, [this] { openSymbolEditor(false); });
    footprintMenu->addSeparator();
    QAction *newFootprint = footprintMenu->addAction(FootprintEditor::newFootprintTitle());
    newFootprint->setObjectName(QStringLiteral("actionNewFootprint"));
    connect(newFootprint, &QAction::triggered, this, [this] { openFootprintEditor(true); });
    QAction *editFootprint = footprintMenu->addAction(tr("Edit footprint from library"));
    editFootprint->setObjectName(QStringLiteral("actionEditFootprint"));
    connect(editFootprint, &QAction::triggered, this, [this] {
        // The footprint of the choice in sight; openFootprintEditor() would
        // show the window empty without one.
        if (!propertiesPart()
            && (!m_libraryDock->isVisible() || m_libraryPanel->currentFootprint().isEmpty())) {
            showStatus(tr("Choose a part in the library panel first"));
            return;
        }
        openFootprintEditor(false);
    });
    footprintMenu->addSeparator();
    QAction *newPart = footprintMenu->addAction(PartEditor::newPartTitle());
    newPart->setObjectName(QStringLiteral("actionNewPart"));
    connect(newPart, &QAction::triggered, this, [this] { openPartEditor(true); });
    QAction *editPart = footprintMenu->addAction(tr("Edit part from library"));
    editPart->setObjectName(QStringLiteral("actionEditPart"));
    connect(editPart, &QAction::triggered, this, [this] { openPartEditor(false); });
    // The parts of the project made like the library's again, as in File.
    footprintMenu->addSeparator();
    footprintMenu->addAction(findChild<QAction *>(QStringLiteral("actionUpdateParts")));
    QToolButton *footprintButton = new QToolButton(bar);
    footprintButton->setObjectName(QStringLiteral("footprintEditorButton"));
    footprintButton->setDefaultAction(footprintTool);
    footprintButton->setMenu(footprintMenu);
    footprintButton->setPopupMode(QToolButton::MenuButtonPopup);
    bar->addWidget(footprintButton);
    gap();
    const QList<QPair<QAction *, ToolIcon>> panels = {
        {m_libraryDock->toggleViewAction(), ToolIcon::Library},
        {m_propertiesDock->toggleViewAction(), ToolIcon::Properties},
        {m_netsDock->toggleViewAction(), ToolIcon::Nets},
        {m_ercDock->toggleViewAction(), ToolIcon::Erc},
        {m_drcDock->toggleViewAction(), ToolIcon::Drc},
        {m_bomDock->toggleViewAction(), ToolIcon::Bom},
        {m_versionsDock->toggleViewAction(), ToolIcon::Versions}};
    for (const auto &[action, icon] : panels) {
        action->setIcon(toolIcon(icon, color));
        bar->addAction(action);
    }

    connect(m_sheetEditor, &SheetEditor::changed, this, &MainWindow::updateTools);
    connect(m_boardEditor, &BoardEditor::changed, this, &MainWindow::updateTools);
    updateTools();
}

void MainWindow::updateTools()
{
    const bool sheet = m_sheetEditor->sheet() >= 0;
    const bool board = m_boardEditor->isActive();
    // The modes of the other page step aside, from the strip and the menu.
    for (QAction *action : std::as_const(m_sheetActions)) {
        action->setEnabled(sheet);
        action->setVisible(!board);
    }
    for (QAction *action : std::as_const(m_boardActions)) {
        action->setEnabled(board);
        action->setVisible(board);
    }
    findChild<QAction *>(QStringLiteral("actionRouteReport"))
        ->setEnabled(board && !m_lastRouteReport.isEmpty());
    const int sheetTool = int(m_sheetEditor->tool());
    for (auto it = m_toolActions.cbegin(); it != m_toolActions.cend(); ++it)
        it.value()->setChecked(sheet && it.key() == sheetTool);
    const int boardTool = int(m_boardEditor->tool());
    for (auto it = m_boardToolActions.cbegin(); it != m_boardToolActions.cend(); ++it)
        it.value()->setChecked(board && it.key() == boardTool);
    // A mode of the outline on shows on its button, pressed.
    if (QAction *on = m_boardToolActions.value(boardTool); board && on != nullptr
        && m_outlineButtonActions.contains(on) && m_outlineButton != nullptr
        && m_outlineButton->defaultAction() != on)
        m_outlineButton->setDefaultAction(on);
    // A locked outline is not drawn anew, cut or made a rectangle; its
    // button draws copper areas then, which it does not stop.
    if (board && m_boardEditor->isOutlineLocked()) {
        for (QAction *action : std::as_const(m_outlineActions))
            action->setEnabled(false);
        if (m_outlineButton != nullptr
            && m_outlineActions.contains(m_outlineButton->defaultAction()))
            m_outlineButton->setDefaultAction(
                findChild<QAction *>(QStringLiteral("actionDrawZone")));
    }
    // The layer button shows the side chosen in front, and goes only on a
    // board with copper on both sides.
    if (QAction *layer = findChild<QAction *>(QStringLiteral("actionLayer"))) {
        const BoardSide side = m_boardEditor->trackSide();
        const BoardSide other = side == BoardSide::Top ? BoardSide::Bottom : BoardSide::Top;
        layer->setIcon(layerIcon(boardLayerColor(copperLayer(side)),
                                 boardLayerColor(copperLayer(other)),
                                 palette().color(QPalette::WindowText)));
        layer->setEnabled(board && m_document->design().board.copper == CopperSides::Both);
    }
    findChild<QAction *>(QStringLiteral("actionRotate"))->setEnabled(sheet || board);
    QAction *flip = findChild<QAction *>(QStringLiteral("actionFlip"));
    flip->setEnabled(board);
    flip->setVisible(board);
    QAction *mirrorBody = findChild<QAction *>(QStringLiteral("actionMirrorBody"));
    mirrorBody->setEnabled(board && m_boardEditor->canMirrorChosenBodies());
    mirrorBody->setVisible(board);
    findChild<QAction *>(QStringLiteral("actionDelete"))->setEnabled(sheet || board);
    if (QAction *updateBoardTool = findChild<QAction *>(QStringLiteral("actionUpdateBoardTool"))) {
        updateBoardTool->setVisible(board);
        updateBoardTool->setEnabled(board);
    }
    if (QAction *updateGap = findChild<QAction *>(QStringLiteral("updateBoardGap")))
        updateGap->setVisible(board);
    QAction *lock = findChild<QAction *>(QStringLiteral("actionLock"));
    lock->setEnabled(board ? m_boardEditor->hasChosen() : sheet && m_sheetEditor->canLockChosen());
    lock->setChecked(board ? m_boardEditor->chosenLocked()
                           : sheet && m_sheetEditor->chosenLocked());
    // Ctrl+P prints the page shown; the strip's Print and PDF name what
    // they do there.
    QAction *printSchematicAction = findChild<QAction *>(QStringLiteral("actionPrintSchematic"));
    QAction *printBoardAction = findChild<QAction *>(QStringLiteral("actionPrintBoard"));
    printSchematicAction->setShortcut(board ? QKeySequence() : QKeySequence(QKeySequence::Print));
    printBoardAction->setShortcut(board ? QKeySequence(QKeySequence::Print) : QKeySequence());
    const QString printKey = QStringLiteral(" (")
                             + QKeySequence(QKeySequence::Print).toString(QKeySequence::NativeText)
                             + QLatin1Char(')');
    if (QAction *printTool = findChild<QAction *>(QStringLiteral("actionPrintTool")))
        printTool->setToolTip((board ? printBoardTitle() : printSchematicTitle()) + printKey);
    if (QAction *pdfTool = findChild<QAction *>(QStringLiteral("actionPdfTool")))
        pdfTool->setToolTip(board ? exportBoardPdfTitle() : exportSchematicPdfTitle());
    QAction *select = findChild<QAction *>(QStringLiteral("actionSelectTool"));
    select->setEnabled(sheet || board);
    select->setChecked((sheet && m_sheetEditor->tool() == SheetEditor::Tool::Select)
                       || (board && m_boardEditor->tool() == BoardEditor::Tool::Select));
}

void MainWindow::cancelEditing()
{
    if (m_boardEditor->isActive())
        m_boardEditor->cancel();
    else
        m_sheetEditor->cancel();
}

void MainWindow::chooseSelectTool()
{
    if (m_boardEditor->isActive())
        m_boardEditor->chooseSelectTool();
    else
        m_sheetEditor->chooseSelectTool();
}

void MainWindow::makeRectangleBoard()
{
    if (!m_boardEditor->isActive())
        return;
    // The size of the outline there is, else a common one.
    const QRectF bounds = m_boardEditor->outlineBounds();
    const Coord width = bounds.isEmpty() ? DEFAULT_BOARD_WIDTH : mmToNm(bounds.width());
    const Coord height = bounds.isEmpty() ? DEFAULT_BOARD_HEIGHT : mmToNm(bounds.height());
    RectangleBoardDialog dialog(width, height, m_canvas->gridStep(), this);
    if (dialog.exec() == QDialog::Accepted)
        m_boardEditor->makeRectangleBoard(dialog.boardWidth(), dialog.boardHeight());
}

QString MainWindow::swapGatesTitle()
{
    return tr("Swap gates");
}

void MainWindow::swapChosenGates()
{
    if (m_sheetEditor->sheet() < 0)
        return;
    const QList<Component> chosen = m_sheetEditor->chosenComponents();
    if (chosen.size() != 2) {
        showStatus(tr("Choose two gates to swap"));
        return;
    }
    const Design &design = m_document->design();
    switch (gateSwapProblem(design, chosen.at(0).id, chosen.at(1).id)) {
    case GateSwapProblem::None:
        break;
    case GateSwapProblem::NotAlike:
        showStatus(tr("Only gates of the same part, footprint and value swap"));
        return;
    case GateSwapProblem::OtherShape:
        showStatus(tr("These units are not alike"));
        return;
    case GateSwapProblem::Same:
        return;
    }
    applySwap(swapGatesTitle(),
              withGatesSwapped(design, chosen.at(0).id, chosen.at(1).id, boardInLine(design)),
              {chosen.at(0).id, chosen.at(1).id});
}

void MainWindow::applySwap(const QString &title, const Design &swapped,
                           const QSet<ObjectId> &ids)
{
    const qsizetype taken =
        m_document->design().board.tracks.size() - swapped.board.tracks.size();
    m_document->change(title, swapped, -1, ids);
    if (taken > 0 && !m_document->isReadOnly())
        showStatus(tr("Tracks taken back to the ratsnest") + QStringLiteral(": %1").arg(taken));
}

void MainWindow::chooseWiresClass(const QString &netClass)
{
    const int sheet = m_sheetEditor->sheet();
    if (sheet < 0)
        return;
    const QList<QPair<ObjectId, QList<Point>>> lines = m_sheetEditor->chosenWireLines();
    if (lines.isEmpty()) {
        showStatus(tr("Choose the wires between the pins"));
        return;
    }
    const Design &design = m_document->design();
    const QList<Net> &all = m_sheetEditor->nets();
    const WiresPinGroups groups =
        pinGroupsOfWires(all, design.schematic, design.library, sheet, lines);
    if (groups.ofNets.isEmpty()) {
        showStatus(tr("The wires chosen touch no pin"));
        return;
    }
    Design changed = design;
    for (const QList<PinRef> &pins : groups.ofNets)
        changed.project = withPinGroup(changed.project, all, pins, netClass);
    QStringList status;
    if (!(changed.project == design.project)) {
        // The pins of the class on the nets now, as the groups grow piece by
        // piece.
        QList<NetPin> classPins;
        for (const PinGroup &grown : std::as_const(changed.project.pinGroups)) {
            const bool isChosen =
                std::any_of(groups.ofNets.cbegin(), groups.ofNets.cend(),
                            [&grown](const QList<PinRef> &pins) {
                                return grown.pins.contains(pins.first());
                            });
            if (netClass.isEmpty() || !isChosen)
                continue;
            for (const Net &net : all) {
                for (const NetPin &pin : net.pins) {
                    if (grown.pins.contains(PinRef{pin.component, pin.number}))
                        classPins.append(pin);
                }
            }
        }
        if (!classPins.isEmpty())
            status.append(netClass + QStringLiteral(": ") + pinsText(classPins));
        const QString shown = netClass.isEmpty() ? tr("The net's class") : netClass;
        m_document->change(wiresClassTitle() + QStringLiteral(": ") + shown, changed);
    }
    if (groups.withoutPins > 0)
        status.append(tr("Wires touching no pin")
                      + QStringLiteral(": %1").arg(groups.withoutPins));
    if (!status.isEmpty())
        showStatus(status.join(QStringLiteral("; ")));
}

MainWindow::WiresClass MainWindow::chosenWiresClass() const
{
    WiresClass current;
    const int sheet = m_sheetEditor->sheet();
    const QList<QPair<ObjectId, QList<Point>>> lines = m_sheetEditor->chosenWireLines();
    if (sheet < 0 || lines.isEmpty())
        return current;
    const Design &design = m_document->design();
    const QList<Net> &all = m_sheetEditor->nets();
    const WiresPinGroups groups =
        pinGroupsOfWires(all, design.schematic, design.library, sheet, lines);
    // The classes of the nets, and of the group of each pin, empty for none:
    // one for all, or they differ and none is shown or marked.
    QSet<QString> netsClasses;
    QSet<QString> classes;
    for (const QList<PinRef> &pins : groups.ofNets) {
        const PinRef &first = pins.first();
        for (const Net &net : all) {
            if (netHasPin(net, first.component, first.number))
                netsClasses.insert(netClassOf(net, design.project, design.schematic));
        }
        for (const PinRef &pin : pins) {
            QString of;
            for (const PinGroup &pinGroup : design.project.pinGroups) {
                if (pinGroup.pins.contains(pin))
                    of = pinGroup.netClass;
            }
            classes.insert(of);
        }
    }
    if (netsClasses.size() == 1)
        current.netsClass = *netsClasses.cbegin();
    if (classes.size() == 1) {
        current.known = true;
        current.netClass = *classes.cbegin();
        current.ofNet = current.netClass.isEmpty();
    }
    return current;
}

QString MainWindow::wiresClassTitle()
{
    return tr("Class of the chosen wires");
}

QString MainWindow::swapInputsTitle()
{
    return tr("Swap inputs");
}

void MainWindow::swapChosenInputs()
{
    if (m_sheetEditor->sheet() < 0)
        return;
    const QList<Component> chosen = m_sheetEditor->chosenComponents();
    const Design &design = m_document->design();
    if (chosen.size() != 1 || swappableInputs(design, chosen.first().id).isEmpty()) {
        showStatus(tr("Choose a gate whose inputs may swap"));
        return;
    }
    applySwap(swapInputsTitle(),
              withInputsTurnedRound(design, chosen.first().id, boardInLine(design)),
              {chosen.first().id});
}

QString MainWindow::durationText(qint64 ms, bool tenths)
{
    const qint64 seconds = ms / MS_PER_SECOND;
    if (seconds < SECONDS_PER_MINUTE) {
        return tenths ? QLocale().toString(double(ms) / MS_PER_SECOND, 'f', 1)
                      : QString::number(seconds);
    }
    const auto twoDigits = [](qint64 n) { return QStringLiteral("%1").arg(n, 2, 10, QLatin1Char('0')); };
    const qint64 minutes = seconds / SECONDS_PER_MINUTE;
    const qint64 hours = minutes / MINUTES_PER_HOUR;
    const QString tail = twoDigits(seconds % SECONDS_PER_MINUTE);
    if (hours == 0)
        return QString::number(minutes) + QLatin1Char(':') + tail;
    return QString::number(hours) + QLatin1Char(':') + twoDigits(minutes % MINUTES_PER_HOUR)
           + QLatin1Char(':') + tail;
}

QString MainWindow::updateBoardFirstMessage()
{
    return tr("Update the board from the schematic first");
}

QString MainWindow::shortenTitle()
{
    return tr("Shorten connections");
}

QString MainWindow::shortenedText(const Shortened &done)
{
    return tr("Gates swapped") + QStringLiteral(": %1, ").arg(done.swaps) + tr("inputs swapped")
           + QStringLiteral(": %1, ").arg(done.inputs) + tr("parts turned over")
           + QStringLiteral(": %1").arg(done.turns);
}

QString MainWindow::shortenedRows(const Shortened &done)
{
    const auto length = [](double mm) {
        return QString::number(qRound(mm)) + QLatin1Char(' ') + mmUnit();
    };
    const auto count = [](int n) { return QString::number(n); };
    return reportRow(tr("Gates swapped"), count(done.swaps))
           + reportRow(tr("Inputs swapped"), count(done.inputs))
           + reportRow(tr("Parts turned over"), count(done.turns))
           + reportRow(tr("Connections were"), length(done.lengthBefore))
           + reportRow(tr("Connections are"), length(done.lengthAfter));
}

QString MainWindow::shortenedSteps(const Shortened &done)
{
    const QString both = QStringLiteral(" \u2194 ");
    QStringList lines;
    for (const ShortenStep &step : done.steps) {
        switch (step.kind) {
        case ShortenStep::Kind::Gates:
            lines.append(step.part + both + step.other);
            break;
        case ShortenStep::Kind::Inputs:
            lines.append(step.part + QStringLiteral(": ") + tr("inputs") + QLatin1Char(' ')
                         + step.pinA + both + step.pinB);
            break;
        case ShortenStep::Kind::Turn:
            lines.append(step.part + QStringLiteral(": ") + tr("turned over"));
            break;
        }
    }
    return lines.join(QLatin1Char('\n'));
}

void MainWindow::setDetails(QMessageBox &box, const QString &details)
{
    if (details.isEmpty())
        return;
    box.setDetailedText(details);
    // Qt's own button says "Show Details..." and changes its words on each
    // click: its words are set again after Qt's, by whether the details
    // are open.
    QAbstractButton *button = nullptr;
    for (QAbstractButton *each : box.buttons()) {
        if (box.buttonRole(each) == QMessageBox::ActionRole)
            button = each;
    }
    auto *text = box.findChild<QTextEdit *>();
    if (button == nullptr || text == nullptr)
        return;
    const auto label = [button, text, &box] {
        button->setText((text->isVisibleTo(&box) ? tr("Hide") : tr("More"))
                        + QStringLiteral("\u2026"));
    };
    label();
    connect(button, &QAbstractButton::clicked, &box, label);
}

std::optional<Shortened> MainWindow::shortenedConnections()
{
    const Design &design = m_document->design();
    if (m_document->isReadOnly() || !boardInLine(design))
        return std::nullopt;
    const Updater::Hold updatesHeld;
    QProgressDialog box(shortenTitle(), tr("Stop"), 0, 0, this);
    box.setWindowModality(Qt::WindowModal);
    box.setMinimumDuration(ROUTE_BOX_DELAY_MS);
    const Shortened shortened = connectionsShortened(design, [&box](const Shortened &so) {
        box.setLabelText(shortenedText(so));
        return goesOn(box);
    });
    box.reset();
    m_document->change(shortenTitle(), shortened.design);
    return shortened;
}

void MainWindow::shortenConnections()
{
    if (!m_boardEditor->isActive())
        return;
    // Why it does not start is told in a box, as what it did is.
    if (m_document->isReadOnly()) {
        QMessageBox::warning(this, shortenTitle(),
                             Document::readOnlyMessage() + QLatin1Char('.'));
        return;
    }
    const std::optional<Shortened> done = shortenedConnections();
    if (!done) {
        QMessageBox box(QMessageBox::Warning, shortenTitle(),
                        updateBoardFirstMessage() + QLatin1Char('.'), QMessageBox::Cancel, this);
        QPushButton *update = box.addButton(tr("Update board"), QMessageBox::AcceptRole);
        box.setDefaultButton(update);
        box.exec();
        if (box.clickedButton() == update)
            updateBoardFromSchematic();
        return;
    }
    showStatus(shortenedText(*done));
    QString report;
    if (done->stopped)
        report += reportLine(tr("Shortening stopped"));
    else if (done->swaps + done->inputs + done->turns == 0)
        report += reportLine(tr("Nothing to shorten"));
    QMessageBox box(QMessageBox::Information, shortenTitle(),
                    report + reportTable(shortenedRows(*done)), QMessageBox::Ok, this);
    setDetails(box, shortenedSteps(*done));
    box.exec();
}

QString MainWindow::textsApartTitle()
{
    return tr("Move texts apart");
}

void MainWindow::moveTextsApart()
{
    if (!m_boardEditor->isActive())
        return;
    if (m_document->isReadOnly()) {
        showStatus(Document::readOnlyMessage());
        return;
    }
    Design design = m_document->design();
    QSet<ObjectId> ids = m_boardEditor->chosenPlacements();
    if (ids.isEmpty()) {
        for (const Placement &placement : design.board.placements)
            ids.insert(placement.id);
    }
    // Those beside the board wait to be placed.
    ids -= placementsOffBoard(design.board, design.library);
    const QList<Placement> before = design.board.placements;
    design.board = withTextsClear(design.board, design.library, ids);
    int moved = 0;
    for (int i = 0; i < before.size(); ++i) {
        const Placement &placement = design.board.placements.at(i);
        moved += int(placement.refAt != before.at(i).refAt)
                 + int(placement.valueAt != before.at(i).valueAt);
    }
    m_document->change(textsApartTitle(), design);
    showStatus(tr("Texts moved") + QStringLiteral(": %1").arg(moved));
}

void MainWindow::placeParts()
{
    if (!m_boardEditor->isActive())
        return;
    if (m_document->isReadOnly()) {
        showStatus(Document::readOnlyMessage());
        return;
    }
    const Design &design = m_document->design();
    if (design.board.outline.isEmpty()
        || outlineProblem(design.board.outline) != OutlineProblem::None) {
        showStatus(tr("Draw the board outline first"));
        return;
    }
    const QSet<ObjectId> chosen = m_boardEditor->chosenPlacements();
    if (partsToPlace(design, chosen).isEmpty()) {
        showStatus(tr("No parts to place"));
        return;
    }
    const QString title = BoardEditor::actionName(BoardEditor::Action::Autoplace);
    const Updater::Hold updatesHeld;
    QProgressDialog box(title, tr("Stop"), 0, 0, this);
    box.setWindowModality(Qt::WindowModal);
    box.setMinimumDuration(ROUTE_BOX_DELAY_MS);
    const AutoplaceResult result = autoplaced(design, chosen, [&box](int done, int total) {
        box.setMaximum(total);
        box.setValue(done);
        return goesOn(box);
    });
    box.reset();
    m_boardEditor->applyPlaced(result.board);
    QString text = tr("Placed") + QStringLiteral(": %1").arg(result.placed);
    if (result.left > 0)
        text += QStringLiteral(", ") + tr("no room") + QStringLiteral(": %1").arg(result.left);
    // What was done, in a box too; the parts left with no room white on red.
    QString report;
    QString rows = reportRow(tr("Placed"), QString::number(result.placed))
                   + reportRow(tr("No room"), QString::number(result.left),
                               result.left > 0 ? paintcolor::error() : QColor());
    if (result.stopped) {
        text = tr("Placing stopped") + QStringLiteral(". ") + text;
        report += reportLine(tr("Placing stopped"));
    } else if (const std::optional<Shortened> done = shortenedConnections()) {
        // Then the connections shortened, as a step of its own.
        text += QStringLiteral(". ") + shortenedText(*done);
        rows += shortenedRows(*done);
    } else {
        // Not shortened, and why.
        text += QStringLiteral(". ") + updateBoardFirstMessage();
        report += reportLine(updateBoardFirstMessage());
    }
    showStatus(text);
    QMessageBox::information(this, title, report + reportTable(rows));
}

void MainWindow::routeBoard(bool chosen)
{
    if (!m_boardEditor->isActive())
        return;
    if (m_document->isReadOnly()) {
        showStatus(Document::readOnlyMessage());
        return;
    }
    QSet<QString> nets;
    if (chosen) {
        nets = m_boardEditor->chosenNets();
        if (nets.isEmpty()) {
            showStatus(tr("Choose parts or tracks to route"));
            return;
        }
    }
    const QString title = BoardEditor::actionName(BoardEditor::Action::Autoroute);
    const Updater::Hold updatesHeld;
    QElapsedTimer clock;
    clock.start();
    QProgressDialog box(title, tr("Stop"), 0, 0, this);
    box.setWindowModality(Qt::WindowModal);
    box.setMinimumDuration(ROUTE_BOX_DELAY_MS);
    // At the bottom left, level with Stop: a bar that turns while the router
    // works, also when the share done stands still, and the time it has
    // taken; turned by time, not by every question. The bar has a cell as
    // wide as its widest picture, so that the time beside it stands still.
    QLabel *spinner = new QLabel(&box);
    QLabel *elapsed = new QLabel(&box);
    spinner->setAlignment(Qt::AlignCenter);
    elapsed->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    const int frames = int(qstrlen(SPINNER_FRAMES));
    int spinnerWidth = 0;
    for (int i = 0; i < frames; ++i) {
        spinnerWidth = std::max(spinnerWidth, spinner->fontMetrics().horizontalAdvance(
                                                  QLatin1Char(SPINNER_FRAMES[i])));
    }
    int frame = 0;
    qint64 turnedAt = 0;
    const auto progress = [&box, &clock, spinner, elapsed, spinnerWidth, &frame, &turnedAt,
                           frames](int done, int total) {
        if (clock.elapsed() - turnedAt >= SPINNER_STEP_MS) {
            turnedAt = clock.elapsed();
            frame = (frame + 1) % frames;
            spinner->setText(QString(QLatin1Char(SPINNER_FRAMES[frame])));
            elapsed->setText(durationText(turnedAt, false));
            // The box lays out its own pieces: the labels follow them.
            const QWidget *stop = box.findChild<QPushButton *>();
            const QWidget *bar = box.findChild<QProgressBar *>();
            if (stop != nullptr && bar != nullptr) {
                const int gap = spinnerWidth;
                spinner->setGeometry(bar->x(), stop->y(), spinnerWidth, stop->height());
                const int timeX = bar->x() + spinnerWidth + gap;
                elapsed->setGeometry(timeX, stop->y(), std::max(0, stop->x() - timeX),
                                     stop->height());
                spinner->show();
                elapsed->show();
            }
        }
        box.setMaximum(total);
        box.setValue(done);
        return goesOn(box);
    };
    const Board before = m_document->design().board;
    AutorouteResult result = autorouted(m_document->design(), nets, progress);
    box.reset();
    m_boardEditor->applyRouted(result.board);
    // What was done, in a box; the row of connections left unrouted white
    // on red, of wire links laid white on blue.
    // The routing's own time, without that of a question between its runs.
    qint64 spent = clock.elapsed();
    const auto reportOf = [this](const AutorouteResult &done, qint64 time) {
        QString report;
        if (done.stopped)
            report += reportLine(tr("Routing stopped"));
        return report
               + reportTable(
                   reportRow(tr("Connections"), QString::number(done.total))
                   + reportRow(tr("Routed"), QString::number(done.routed))
                   + reportRow(tr("Unrouted"), QString::number(done.unrouted),
                               done.unrouted > 0 ? paintcolor::error() : QColor())
                   + reportRow(BoardEditor::viasCountName(), QString::number(done.vias))
                   + reportRow(tr("Wire links"), QString::number(done.links),
                               done.links > 0 ? paintcolor::noteCount() : QColor())
                   + reportRow(tr("Narrow places"), QString::number(done.narrowPlaces),
                               done.narrowPlaces > 0 ? paintcolor::noteCount() : QColor())
                   + reportRow(tr("Time"), durationText(time)));
    };
    // On a board of two sides what tracks and vias left may be laid again,
    // asked first, with wire links; one step of its own, what both laid counted.
    if (!result.stopped && result.unrouted > 0
        && m_document->design().board.copper == CopperSides::Both) {
        const QString question = QStringLiteral("<p>%1?</p>").arg(
            tr("Lay wire links for the unrouted").toHtmlEscaped());
        QMessageBox ask(QMessageBox::Question, title, reportOf(result, spent) + question,
                        QMessageBox::Yes | QMessageBox::No, this);
        if (ask.exec() == QMessageBox::Yes) {
            clock.restart();
            turnedAt = 0;
            const AutorouteResult linked = autorouted(m_document->design(), result.unroutedNets,
                                                      progress, WireLinks::Any);
            box.reset();
            m_boardEditor->applyRouted(linked.board);
            result.board = linked.board;
            result.unrouted = linked.unrouted;
            result.unroutedNets = linked.unroutedNets;
            result.routed = std::max(0, result.total - linked.unrouted);
            countLaid(result, before);
            result.stopped = linked.stopped;
            spent += clock.elapsed();
        }
    }
    const QString routed = tr("Routed") + QStringLiteral(": %1").arg(result.routed);
    showStatus(result.stopped ? tr("Routing stopped") + QStringLiteral(". ") + routed : routed);
    m_lastRouteReport = reportOf(result, spent);
    updateTools();
    showRouteReport();
}

void MainWindow::showRouteReport()
{
    if (m_lastRouteReport.isEmpty())
        return;
    QMessageBox::information(this, BoardEditor::actionName(BoardEditor::Action::Autoroute),
                             m_lastRouteReport);
}

void MainWindow::fitView()
{
    if (m_board3dShown)
        m_board3d->fit();
    else if (m_libraryItem != nullptr && m_libraryItem->isVisible())
        m_canvas->fitRect(m_libraryItem->boundingRect());
    else
        m_canvas->fitRect(m_designItem->pageBounds());
}

void MainWindow::fitDrawing()
{
    if (m_board3dShown)
        m_board3d->fit();
    else if (m_libraryItem != nullptr && m_libraryItem->isVisible())
        m_canvas->fitRect(m_libraryItem->boundingRect());
    else
        m_canvas->fitRect(m_designItem->drawingBounds());
}

void MainWindow::showActualSize()
{
    if (m_board3dShown) {
        m_board3d->showActualSize();
        return;
    }
    const QScreen *screen = m_canvas->screen();
    if (screen == nullptr)
        return;
    m_canvas->setView(m_canvas->viewCenter(), screenPixelsPerMm(screen));
}

LibraryEditor *MainWindow::libraryEditor() const
{
    return m_libraryEditor;
}

LibraryEditor *MainWindow::showLibraryEditor()
{
    if (m_libraryEditor.isNull()) {
        m_libraryEditor = new LibraryEditor(this);
        // Where it was closed last; the first time in the middle of this
        // window, not where the window manager likes.
        if (!m_libraryEditor->restoreGeometry(AppSettings::libraryEditorGeometry()))
            m_libraryEditor->move(frameGeometry().center() - m_libraryEditor->rect().center());
        connect(m_libraryEditor, &LibraryEditor::saved, this, &MainWindow::loadLibrary);
        // The pads are checked with the clearance of the project open.
        const auto clearance = [this] {
            m_libraryEditor->setClearance(m_document->design().project.rules.clearance);
        };
        connect(m_document, &Document::designChanged, m_libraryEditor.data(), clearance);
        connect(m_document, &Document::designReset, m_libraryEditor.data(), clearance);
    }
    m_libraryEditor->setLibrary(&m_library.items);
    m_libraryEditor->setClearance(m_document->design().project.rules.clearance);
    m_libraryEditor->show();
    m_libraryEditor->raise();
    m_libraryEditor->activateWindow();
    return m_libraryEditor;
}

std::optional<MainWindow::ShownPart> MainWindow::propertiesPart() const
{
    if (!m_propertiesDock->isVisible())
        return std::nullopt;
    const Design &design = m_document->design();
    if (m_boardEditor->isActive()) {
        const QSet<ObjectId> chosen = m_boardEditor->chosenPlacements();
        if (chosen.size() != 1)
            return std::nullopt;
        const Placement *placement = findById(design.board.placements, *chosen.cbegin());
        if (placement == nullptr)
            return std::nullopt;
        ShownPart shown{placement->designator, QString(), placement->footprint, QString(), false};
        for (const Sheet &sheet : design.schematic.sheets) {
            if (const Component *component = findById(sheet.components, placement->component))
                shown.part = component->part;
        }
        return shown;
    }
    const int index = m_sheetEditor->sheet();
    if (index < 0)
        return std::nullopt;
    const QList<Component> chosen = m_sheetEditor->chosenComponents();
    // Units of one part are one part.
    const bool onePart =
        !chosen.isEmpty() && (chosen.size() == 1 || !chosen.first().designator.isEmpty())
        && std::all_of(chosen.cbegin(), chosen.cend(), [&chosen](const Component &each) {
               return each.designator == chosen.first().designator
                      && each.part == chosen.first().part;
           });
    if (onePart) {
        const Component &component = chosen.first();
        return ShownPart{component.designator, component.part, component.footprint, QString(), false};
    }
    const QSet<ObjectId> &selection = m_sheetEditor->selection();
    if (chosen.isEmpty() && selection.size() == 1) {
        const Sheet &sheet = design.schematic.sheets.at(index);
        if (const PowerSymbol *power = findById(sheet.powerSymbols, *selection.cbegin()))
            return ShownPart{power->name, QString(), QString(), power->symbol, true};
    }
    return std::nullopt;
}

FootprintEditor *MainWindow::openFootprintEditor(bool newOne)
{
    // The footprint of the part in the properties panel, as the library
    // has it, else as the project does.
    if (const std::optional<ShownPart> component = newOne ? std::nullopt : propertiesPart()) {
        const QString name = component->footprint;
        const Footprint *found = m_library.items.findFootprint(name);
        if (found == nullptr)
            found = m_document->design().library.findFootprint(name);
        if (found == nullptr) {
            showStatus(tr("%1 has no footprint").arg(component->name));
            return nullptr;
        }
        return showLibraryEditor()->openFootprint(name, *found,
                                                  FootprintEditor::isInUserLibrary(name));
    }
    // Only a choice in sight is opened: with the panel hidden it is not.
    const QString name =
        newOne || !m_libraryDock->isVisible() ? QString() : m_libraryPanel->currentFootprint();
    LibraryEditor *editorWindow = showLibraryEditor();
    if (newOne)
        return editorWindow->openNewFootprint();
    if (!name.isEmpty()) {
        const Library &library = m_libraryPanel->currentSource() == LibraryPanel::Source::Project
                                     ? m_document->design().library
                                     : m_library.items;
        const Footprint *found = library.findFootprint(name);
        return editorWindow->openFootprint(name, found != nullptr ? *found : Footprint(),
                                           FootprintEditor::isInUserLibrary(name));
    }
    // The window as it was, empty at first: +, Open… and Copy are over its
    // tabs.
    return editorWindow->currentFootprintEditor();
}

SymbolEditor *MainWindow::openSymbolEditor(bool newOne)
{
    if (newOne)
        return showLibraryEditor()->openNewSymbol();
    // The symbol of the part in the properties panel, or the power symbol
    // there, as the library has them, else as the project does.
    if (const std::optional<ShownPart> component = propertiesPart()) {
        const Library &project = m_document->design().library;
        const Part *part = m_library.items.findPart(component->part);
        if (part == nullptr)
            part = project.findPart(component->part);
        const QString name = component->power ? component->symbol
                             : part != nullptr ? part->symbol
                                               : QString();
        const Symbol *symbol = m_library.items.findSymbol(name);
        if (symbol == nullptr)
            symbol = project.findSymbol(name);
        if (symbol == nullptr) {
            showStatus(component->power
                           ? tr("The symbol of %1 is not in the library").arg(component->name)
                           : tr("The part of %1 is not in the library").arg(component->name));
            return nullptr;
        }
        return showLibraryEditor()->openSymbol(name, *symbol,
                                               SymbolEditor::isInUserLibrary(name));
    }
    // The symbol of the part chosen in sight, or the power symbol itself.
    const QString part = m_libraryDock->isVisible() ? m_libraryPanel->currentPart() : QString();
    const Library &library = m_libraryPanel->currentSource() == LibraryPanel::Source::Project
                                 ? m_document->design().library
                                 : m_library.items;
    QString name;
    if (m_libraryPanel->currentIsPower()) {
        name = part;
    } else if (const Part *found = library.findPart(part)) {
        name = found->symbol;
    }
    const Symbol *symbol = library.findSymbol(name);
    if (symbol == nullptr) {
        showStatus(tr("Choose a part in the library panel first"));
        return nullptr;
    }
    return showLibraryEditor()->openSymbol(name, *symbol, SymbolEditor::isInUserLibrary(name));
}

PartEditor *MainWindow::openPartEditor(bool newOne)
{
    if (newOne)
        return showLibraryEditor()->openNewPart();
    // The part in the properties panel, as the library has it, else as the
    // project does; a power symbol has none.
    if (const std::optional<ShownPart> component = propertiesPart()) {
        if (component->power) {
            showStatus(tr("%1 has no part").arg(component->name));
            return nullptr;
        }
        const QString name = component->part;
        const Part *part = m_library.items.findPart(name);
        if (part == nullptr)
            part = m_document->design().library.findPart(name);
        if (part == nullptr) {
            showStatus(tr("The part of %1 is not in the library").arg(component->name));
            return nullptr;
        }
        return showLibraryEditor()->openPart(name, *part, PartEditor::isInUserLibrary(name));
    }
    const QString name = m_libraryDock->isVisible() && !m_libraryPanel->currentIsPower()
                             ? m_libraryPanel->currentPart()
                             : QString();
    const Library &library = m_libraryPanel->currentSource() == LibraryPanel::Source::Project
                                 ? m_document->design().library
                                 : m_library.items;
    const Part *part = library.findPart(name);
    if (part == nullptr) {
        showStatus(tr("Choose a part in the library panel first"));
        return nullptr;
    }
    return showLibraryEditor()->openPart(name, *part, PartEditor::isInUserLibrary(name));
}

QString MainWindow::saveTitle()
{
    return tr("&Save");
}

QString MainWindow::saveAsTitle()
{
    return tr("Save &as");
}

QString MainWindow::undoTitle()
{
    return tr("Undo");
}

QString MainWindow::redoTitle()
{
    return tr("Redo");
}

QString MainWindow::selectTitle()
{
    return tr("Select");
}

QString MainWindow::selectAllTitle()
{
    return tr("Select all");
}

QString MainWindow::zoomInTitle()
{
    return tr("Zoom in");
}

QString MainWindow::zoomOutTitle()
{
    return tr("Zoom out");
}

QString MainWindow::fitDrawingTitle()
{
    return tr("Fit the drawing");
}

QString MainWindow::aboutTitle()
{
    return tr("About %1").arg(QCoreApplication::applicationName());
}

void MainWindow::showUserGuide()
{
    const QString path = AppSettings::helpFile(currentLanguage());
    if (!QFileInfo(path).isFile() || !QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
        alert(Alert::error(tr("Cannot open the user guide") + QLatin1Char(' ')
                           + QDir::toNativeSeparators(path)));
}

void MainWindow::showReference()
{
    if (m_reference == nullptr)
        m_reference = new ReferenceDialog(this);
    m_reference->show();
    m_reference->raise();
    m_reference->activateWindow();
}

void MainWindow::showAbout()
{
    QString text = QStringLiteral("<h3>%1 %2</h3>").arg(QCoreApplication::applicationName(),
                                                         QLatin1String(appVersion()));
    const QString buildDate = QLatin1String(appBuildDate());
    if (!buildDate.isEmpty())
        text += QStringLiteral("<p>") + tr("Built on %1").arg(buildDate) + QStringLiteral("</p>");
    text += QStringLiteral("<p>")
            + tr("A small, simple editor for schematics and double-sided printed circuit boards")
            + QStringLiteral(".</p><p>") + tr("License") + QStringLiteral(": GPL-3.0-or-later.<br>")
            + tr("The Newstroke font is taken from KiCad") + QStringLiteral(".</p>");
    QMessageBox::about(this, aboutTitle(), text);
}

void MainWindow::chooseScreenSize()
{
    const QScreen *screen = m_canvas->screen();
    if (screen == nullptr)
        return;
    ScreenSizeDialog dialog(screen, this);
    if (dialog.exec() == QDialog::Accepted)
        AppSettings::setScreenDotsPerMm(dialog.dotsPerMm());
}

void MainWindow::showPageView()
{
    const auto found = m_views.constFind(pageViewKey(m_designItem->page()));
    if (found != m_views.constEnd())
        m_canvas->setView(found->center, found->pixelsPerMm);
    else
        m_canvas->fitRect(m_designItem->pageBounds());
}

void MainWindow::storeViews()
{
    rememberView();
    // The views of sheets that are gone go too.
    QSet<QString> keys{QLatin1String(BOARD_VIEW_KEY)};
    for (const Sheet &sheet : m_document->design().schematic.sheets)
        keys.insert(idToString(sheet.id));
    for (auto it = m_views.begin(); it != m_views.end();) {
        if (keys.contains(it.key()))
            ++it;
        else
            it = m_views.erase(it);
    }
    const QString path = m_document->projectPath();
    if (path.isEmpty())
        return;
    // A view not written is not worth a word: the page is fitted next time.
    QString error;
    writeProjectView(path, m_views, error);
}

void MainWindow::recordStep(const QString &text, int page, const Design &before)
{
    // Into the project's folder, once it has one.
    if (!AppSettings::keepStepHistory() || m_document->projectPath().isEmpty())
        return;
    const QString folder = DesignFiles::historyPath(m_document->projectPath());
    if (!writeStep(folder, text, page, m_document->projectPath(), before.schematic, m_document->design().schematic, before.board,
                   m_document->design().board)) {
        // Once a session in a box: it would come again at every step.
        const QString text = tr("Cannot write the history of steps into") + QLatin1Char(' ')
                             + QDir::toNativeSeparators(folder);
        alert(m_historyFailed ? Alert::info(text) : Alert::error(text));
        m_historyFailed = true;
    }
}

void MainWindow::showStep(int page, const QSet<ObjectId> &ids)
{
    if (page < 0)
        return;
    if (page != m_designItem->page() || !m_designItem->isVisible())
        showPage(page, false);
    if (m_boardEditor->isActive())
        m_boardEditor->setChosen(ids);
    else
        m_sheetEditor->setSelection(ids);
}

void MainWindow::applyProjectGrid()
{
    const Project &project = m_document->design().project;
    const bool board = m_designItem->page() == m_designItem->boardPage();
    m_canvas->setGridStep(board ? project.boardGridStep : project.schematicGridStep);
}

void MainWindow::storeGridStep(Coord step)
{
    // A library file on the canvas has no project grid.
    if (!m_designItem->isVisible())
        return;
    const bool board = m_designItem->page() == m_designItem->boardPage();
    Design design = m_document->design();
    Coord &stored = board ? design.project.boardGridStep : design.project.schematicGridStep;
    if (stored == step)
        return;
    stored = step;
    m_document->change(tr("Grid step") + QLatin1Char(' ') + gridStepText(step), design);
}

QString MainWindow::gridStepText(Coord step)
{
    return formatMmShortUnit(step);
}

void MainWindow::showProject()
{
    // The library file is let go: nothing of it is shown or watched.
    if (m_libraryItem != nullptr)
        m_libraryItem->setVisible(false);
    m_libraryPath.clear();
    watchLibraryFile();
    m_designItem->setVisible(true);
}

void MainWindow::projectChanged()
{
    keepShownPage();
    m_designItem->contentChanged();

    m_sheetTabs->updatePages();
    if (m_board3dShown)
        m_sheetTabs->setBoard3dCurrent();
    else
        m_sheetTabs->setCurrentPage(m_designItem->page());
    // The sheet edited may be gone, and so may what was chosen on it.
    const int shown = m_designItem->page();
    const int sheet = shown == m_designItem->boardPage() ? -1 : shown;
    if (m_sheetEditor->sheet() != sheet)
        m_sheetEditor->setSheet(sheet);
    else
        m_sheetEditor->setSelection(m_sheetEditor->selection());
    // The board in three dimensions is not edited.
    const bool board = shown == m_designItem->boardPage() && !m_board3dShown;
    if (m_boardEditor->isActive() != board)
        m_boardEditor->setActive(board);
    applyProjectGrid();
    updateLibraryPanel();
    updateUnrouted();
}

void MainWindow::updateUnrouted()
{
    if (m_unroutedLabel == nullptr)
        return;
    const bool board = m_boardEditor->isActive();
    m_unroutedLabel->setVisible(board);
    if (!board)
        return;
    const Design &design = m_document->design();
    const RoutingProgress progress =
        routingProgress(design.board, design.library, m_document->zoneFills(), design.project);
    m_unroutedLabel->setText(tr("Unrouted") + QStringLiteral(": %1/%2")
                                                  .arg(progress.unrouted)
                                                  .arg(progress.total));
}

void MainWindow::keepShownPage()
{
    // Nothing shown yet, or a project just started.
    if (m_shownViewKey.isEmpty())
        return;
    for (int page = 0; page < m_designItem->pageCount(); ++page) {
        if (pageViewKey(page) == m_shownViewKey) {
            m_designItem->setPage(page);
            return;
        }
    }
    // The sheet shown is gone: the one now in its place, or the last one,
    // never the board.
    const int sheets = int(m_document->design().schematic.sheets.size());
    m_designItem->setPage(qMin(m_designItem->page(), sheets - 1));
    m_shownViewKey = pageViewKey(m_designItem->page());
    if (m_designItem->isVisible())
        showPageView();
}

void MainWindow::updateTitle()
{
    const QString path = m_document->projectPath();
    QString name = path.isEmpty() ? tr("untitled") : QFileInfo(path).fileName();
    if (m_document->isReadOnly())
        name = m_versionTitle + QStringLiteral(": ") + name + QStringLiteral(" (")
               + tr("read only") + QLatin1Char(')');
    // "[*]" is where Qt puts the mark of unsaved changes.
    setWindowTitle(name + QStringLiteral("[*] — ") + QLatin1String(APP_TITLE));
    setWindowModified(m_document->isModified());
    updateSaveButton();
}

void MainWindow::updateSaveButton()
{
    // The Save button stands on red while something is not saved.
    if (m_saveButton != nullptr)
        showNotSaved(m_saveButton, m_document->isModified());
}

void MainWindow::showStatus(const QString &text)
{
    Alerts::showInLabel(m_statusText, Alert::info(text));
}

void MainWindow::alert(const Alert &alert)
{
    Alerts::show(this, alert,
                 [this](const Alert &told) { Alerts::showInLabel(m_statusText, told); });
}

QString MainWindow::statusText() const
{
    return m_statusText->text();
}

void MainWindow::loadLibrary()
{
    QStringList problems;
    QString error;
    if (!AppSettings::makeUserLibraryFolders(error))
        problems.append(error);
    const Library builtIn = LibraryFolder::read(AppSettings::builtInLibraryFolder(), problems);
    const QList<ImportedLibrary> imports =
        LibraryImports::read(AppSettings::userLibraryFolder(), problems);
    const Library user = LibraryFolder::read(AppSettings::userLibraryFolder(), problems);
    m_library = mergeLibraries(builtIn, imports, user);
    // Its part tabs read the library: told it changed.
    if (!m_libraryEditor.isNull())
        m_libraryEditor->setLibrary(&m_library.items);
    updateLibraryPanel();
    updatePowerIcon();
    if (!problems.isEmpty())
        alert(Alert::warning(problems.first(), QStringLiteral("libraryProblems")));
}

bool MainWindow::placePart(LibraryPanel::Source source, const QString &part,
                           const QString &footprint)
{
    if (!canPlace())
        return false;
    if (source == LibraryPanel::Source::Library && !askToUpdateFromLibrary(part, false))
        return false;
    m_sheetEditor->startPlacing(sourceLibrary(source), part, footprint);
    m_canvas->setFocus();
    return m_sheetEditor->isPlacing();
}

bool MainWindow::askToUpdateFromLibrary(const QString &name, bool powerSymbol)
{
    const Design &design = m_document->design();
    const PartDifference difference =
        powerSymbol ? placedPowerSymbolDifference(design.library, m_library.items, name)
                    : placedPartDifference(design.library, m_library.items, name);
    // Tests, which no one answers, place the project's version.
    if (!difference.any() || !Alerts::boxesShown())
        return true;
    const QString shown = UpdatePartsDialog::displayName(difference, m_library.items);
    QMessageBox box(QMessageBox::Question, UpdatePartsDialog::title(),
                    tr("The project has another version of %1").arg(shown) + QStringLiteral(": ")
                        + UpdatePartsDialog::differenceText(difference) + QLatin1Char('.'),
                    QMessageBox::Cancel, this);
    box.setObjectName(QStringLiteral("updatePlacedPartBox"));
    QAbstractButton *update = box.addButton(tr("Update in project"), QMessageBox::AcceptRole);
    QAbstractButton *keep = box.addButton(tr("Keep project's"), QMessageBox::RejectRole);
    box.setDefaultButton(qobject_cast<QPushButton *>(update));
    box.exec();
    if (box.clickedButton() == update) {
        const QStringList names = {name};
        m_document->change(UpdatePartsDialog::title(),
                           UpdatePartsDialog::updated(design, m_library.items,
                                                      powerSymbol ? QStringList() : names,
                                                      powerSymbol ? names : QStringList()));
        return true;
    }
    return box.clickedButton() == keep;
}

bool MainWindow::placePower(LibraryPanel::Source source, const QString &symbol)
{
    if (!canPlace())
        return false;
    if (source == LibraryPanel::Source::Library && !askToUpdateFromLibrary(symbol, true))
        return false;
    m_sheetEditor->startPlacingPower(sourceLibrary(source), symbol);
    m_canvas->setFocus();
    if (!m_sheetEditor->isPlacing())
        return false;
    m_lastPowerSource = source;
    m_lastPowerSymbol = symbol;
    updatePowerIcon();
    return true;
}

bool MainWindow::placeLabel()
{
    if (!canPlace())
        return false;
    m_sheetEditor->startPlacingLabel();
    m_canvas->setFocus();
    return m_sheetEditor->isPlacing();
}

bool MainWindow::placeNoConnect()
{
    if (!canPlace())
        return false;
    m_sheetEditor->startPlacingNoConnect();
    m_canvas->setFocus();
    return m_sheetEditor->isPlacing();
}

void MainWindow::updatePowerIcon()
{
    QAction *action = findChild<QAction *>(QStringLiteral("actionPlacePower"));
    if (action == nullptr)
        return;
    const QColor color = palette().color(QPalette::WindowText);
    const Symbol *symbol = sourceLibrary(m_lastPowerSource).findSymbol(m_lastPowerSymbol);
    action->setIcon(symbol != nullptr ? symbolIcon(*symbol, TOOL_ICON_SIZE, color)
                                      : toolIcon(ToolIcon::Power, color));
}

bool MainWindow::placeLastPower()
{
    return placePower(m_lastPowerSource, m_lastPowerSymbol);
}

void MainWindow::fillSidesMenu(QMenu *menu, const std::optional<CopperSides> &current, bool both,
                               const std::function<void(CopperSides)> &choose)
{
    QList<QPair<CopperSides, QString>> choices;
    if (both)
        choices.append({CopperSides::Both, tr("Both sides")});
    choices.append({CopperSides::Top, tr("Top")});
    choices.append({CopperSides::Bottom, tr("Bottom")});
    for (const auto &[value, text] : std::as_const(choices)) {
        QAction *choice = menu->addAction(text);
        choice->setCheckable(true);
        choice->setChecked(current == value);
        connect(choice, &QAction::triggered, this, [choose, value] { choose(value); });
    }
}

void MainWindow::fillNetMenu(QMenu *menu, const std::optional<QString> &current,
                             const std::function<void(const QString &)> &choose)
{
    const Design &design = m_document->design();
    // The nets of the board: of the pads of its parts and of its holes.
    QSet<QString> boardNets;
    for (const Placement &placement : design.board.placements) {
        for (const QString &name : placement.padNets)
            boardNets.insert(name);
    }
    for (const MountingHole &hole : design.board.holes)
        boardNets.insert(hole.net);
    boardNets.remove(QString());
    // Those of the power class first, then the others, each by name.
    QSet<QString> power;
    for (const Net &net : m_sheetEditor->nets()) {
        if (netClassOf(net, design.project, design.schematic) == design.project.powerClass)
            power.insert(net.name);
    }
    QStringList names(boardNets.cbegin(), boardNets.cend());
    std::sort(names.begin(), names.end(), [&power](const QString &a, const QString &b) {
        if (power.contains(a) != power.contains(b))
            return power.contains(a);
        return QString::localeAwareCompare(a, b) < 0;
    });
    names.prepend(QString());

    for (const QString &name : std::as_const(names)) {
        QAction *choice = menu->addAction(name.isEmpty() ? tr("No net") : name);
        choice->setCheckable(true);
        choice->setChecked(current == name);
        connect(choice, &QAction::triggered, m_boardEditor, [choose, name] { choose(name); });
    }
}

void MainWindow::fillHoleMenu(QMenu *menu, bool chosenHoles)
{
    menu->clear();
    const Coord current =
        chosenHoles ? m_boardEditor->chosenHolesDrill() : m_boardEditor->holeDrill();
    // The drills in a grid of buttons, row by row, the one in use pressed.
    QWidget *grid = new QWidget(menu);
    auto *layout = new QGridLayout(grid);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    const QList<Coord> &drills = m_document->design().project.rules.drills;
    for (int i = 0; i < drills.size(); ++i) {
        const Coord drill = drills.at(i);
        auto *button = new QToolButton(grid);
        button->setText(formatMmShortUnit(drill));
        button->setCheckable(true);
        button->setChecked(drill == current);
        button->setAutoRaise(true);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        layout->addWidget(button, i / DRILL_MENU_COLUMNS, i % DRILL_MENU_COLUMNS);
        connect(button, &QToolButton::clicked, this, [this, drill, chosenHoles] {
            // A button in a menu does not close it as an item does: the
            // menu and those it opened from close.
            while (QWidget *popup = QApplication::activePopupWidget())
                popup->close();
            if (chosenHoles)
                m_boardEditor->setChosenHolesDrill(drill);
            else
                m_boardEditor->setHoleDrill(drill);
            updateTools();
        });
    }
    auto *gridAction = new QWidgetAction(menu);
    gridAction->setDefaultWidget(grid);
    menu->addAction(gridAction);
    menu->addSeparator();
    QAction *other = menu->addAction(tr("Other") + QStringLiteral("…"));
    if (chosenHoles) {
        // Typed in place, over the hole.
        connect(other, &QAction::triggered, m_boardEditor, &BoardEditor::editMenuHoleDrill);
        return;
    }
    connect(other, &QAction::triggered, this, [this] {
        bool ok = false;
        const QString text = QInputDialog::getText(
            this, BoardEditor::actionName(BoardEditor::Action::HoleDiameter),
            BoardEditor::actionName(BoardEditor::Action::HoleDiameter) + QStringLiteral(", ")
                + mmUnit() + QLatin1Char(':'),
            QLineEdit::Normal, formatMmShort(m_boardEditor->holeDrill()), &ok);
        if (!ok)
            return;
        Coord drill = 0;
        if (!parseMm(text, drill) || drill <= 0) {
            showStatus(BoardEditor::diameterHint());
            return;
        }
        m_boardEditor->setHoleDrill(drill);
        updateTools();
    });
}

void MainWindow::fillLineMenu(QMenu *menu)
{
    menu->clear();
    // The groups of the last time the menu opened.
    qDeleteAll(menu->findChildren<QActionGroup *>(Qt::FindDirectChildrenOnly));
    const QList<SheetGraphic> chosen = m_sheetEditor->chosenDrawings();
    // The one all the lines chosen have, or the next one; none when they differ.
    std::optional<LineStyle> style = m_sheetEditor->nextLineStyle();
    std::optional<Coord> width = m_sheetEditor->nextLineWidth();
    if (!chosen.isEmpty()) {
        const SheetGraphic &first = chosen.first();
        const auto sameStyle = [&first](const SheetGraphic &item) {
            return item.style == first.style;
        };
        const auto sameWidth = [&first](const SheetGraphic &item) {
            return item.graphic.width == first.graphic.width;
        };
        style = std::all_of(chosen.cbegin(), chosen.cend(), sameStyle)
                    ? std::optional<LineStyle>(first.style)
                    : std::nullopt;
        width = std::all_of(chosen.cbegin(), chosen.cend(), sameWidth)
                    ? std::optional<Coord>(first.graphic.width)
                    : std::nullopt;
    }
    // With no line chosen, a choice goes on to draw lines; a line begun
    // stays.
    const auto drawAfter = [this, noneChosen = chosen.isEmpty()] {
        if (noneChosen && m_sheetEditor->tool() != SheetEditor::Tool::Line) {
            m_sheetEditor->startDrawingLines();
            updateTools();
        }
    };
    QActionGroup *styles = new QActionGroup(menu);
    for (const LineStyle each :
         {LineStyle::Solid, LineStyle::Dashed, LineStyle::DashDot, LineStyle::Double}) {
        QAction *action = menu->addAction(SheetEditor::lineStyleName(each));
        action->setCheckable(true);
        action->setChecked(style == each);
        styles->addAction(action);
        connect(action, &QAction::triggered, this, [this, each, drawAfter] {
            m_sheetEditor->setLineStyle(each);
            drawAfter();
        });
    }
    menu->addSeparator();
    QActionGroup *widths = new QActionGroup(menu);
    for (const Coord each : SHEET_LINE_WIDTHS) {
        QAction *action = menu->addAction(formatMmShortUnit(each));
        action->setCheckable(true);
        action->setChecked(width == each);
        widths->addAction(action);
        connect(action, &QAction::triggered, this, [this, each, drawAfter] {
            m_sheetEditor->setLineWidth(each);
            drawAfter();
        });
    }
}

void MainWindow::fillTextMenu(QMenu *menu)
{
    menu->clear();
    // The group of the last time the menu opened.
    qDeleteAll(menu->findChildren<QActionGroup *>(Qt::FindDirectChildrenOnly));
    addTextHeights(menu);
    // A frame and a leader, for the texts chosen: checked when all have it.
    const QList<SheetGraphic> chosen = m_sheetEditor->chosenSheetTexts();
    if (chosen.isEmpty())
        return;
    menu->addSeparator();
    const auto allHave = [&chosen](const std::function<bool(const SheetGraphic &)> &has) {
        return std::all_of(chosen.cbegin(), chosen.cend(), has);
    };
    QAction *frame = menu->addAction(SheetEditor::actionName(SheetEditor::Action::TextFrame));
    frame->setCheckable(true);
    const bool framed = allHave([](const SheetGraphic &item) { return item.framed; });
    frame->setChecked(framed);
    connect(frame, &QAction::triggered, this,
            [this, framed] { m_sheetEditor->setTextsFramed(!framed); });
    QAction *leader = menu->addAction(SheetEditor::actionName(SheetEditor::Action::TextLeader));
    leader->setCheckable(true);
    const bool led = allHave([](const SheetGraphic &item) { return item.leader.has_value(); });
    leader->setChecked(led);
    connect(leader, &QAction::triggered, this,
            [this, led] { m_sheetEditor->setTextsLeader(!led); });
}

void MainWindow::addTextHeights(QMenu *menu)
{
    const QList<SheetGraphic> chosen = m_sheetEditor->chosenSheetTexts();
    // The one all the texts chosen have, or the next one; none when they differ.
    std::optional<Coord> height = m_sheetEditor->nextTextHeight();
    if (!chosen.isEmpty()) {
        const Coord first = chosen.first().graphic.height;
        height = std::all_of(chosen.cbegin(), chosen.cend(),
                             [first](const SheetGraphic &item) {
                                 return item.graphic.height == first;
                             })
                     ? std::optional<Coord>(first)
                     : std::nullopt;
    }
    QActionGroup *heights = new QActionGroup(menu);
    for (const Coord each : SHEET_TEXT_HEIGHTS) {
        QAction *action = menu->addAction(formatMmShortUnit(each));
        action->setCheckable(true);
        action->setChecked(height == each);
        heights->addAction(action);
        // With no text chosen, texts are put down next.
        connect(action, &QAction::triggered, this,
                [this, each, noneChosen = chosen.isEmpty()] {
                    m_sheetEditor->setTextHeight(each);
                    if (noneChosen && m_sheetEditor->tool() != SheetEditor::Tool::Text) {
                        m_sheetEditor->startPlacingTexts();
                        updateTools();
                    }
                });
    }
}

void MainWindow::fillPowerMenu(QMenu *menu)
{
    menu->clear();
    // The library's power symbols, then those only the project has, each
    // by name.
    struct Choice
    {
        LibraryPanel::Source source;
        QString symbol;
        QString name;
    };
    QList<Choice> choices;
    const QStringList languages = nameLanguages();
    const auto collect = [&choices, &languages](LibraryPanel::Source source, const Library &library,
                                                const Library *skipped) {
        QList<Choice> found;
        for (auto it = library.symbols.constBegin(); it != library.symbols.constEnd(); ++it) {
            if (it.value().isPower()
                && (skipped == nullptr || !skipped->symbols.contains(it.key())))
                found.append({source, it.key(), it.value().displayName(languages, it.key())});
        }
        std::sort(found.begin(), found.end(), [](const Choice &a, const Choice &b) {
            return QString::localeAwareCompare(a.name, b.name) < 0;
        });
        choices += found;
    };
    collect(LibraryPanel::Source::Library, m_library.items, nullptr);
    collect(LibraryPanel::Source::Project, m_document->design().library, &m_library.items);

    const int iconSize = style()->pixelMetric(QStyle::PM_SmallIconSize);
    const QColor color = palette().color(QPalette::WindowText);
    for (const Choice &choice : std::as_const(choices)) {
        const Symbol &symbol = *sourceLibrary(choice.source).findSymbol(choice.symbol);
        QAction *action = menu->addAction(symbolIcon(symbol, iconSize, color),
                                          choice.name + QStringLiteral(" (") + symbol.power
                                              + QLatin1Char(')'));
        // The one the button places now is ticked.
        action->setCheckable(true);
        action->setChecked(choice.source == m_lastPowerSource
                           && choice.symbol == m_lastPowerSymbol);
        const LibraryPanel::Source source = choice.source;
        const QString name = choice.symbol;
        connect(action, &QAction::triggered, this,
                [this, source, name] { placePower(source, name); });
    }
    if (choices.isEmpty())
        menu->addAction(tr("The library has no power symbols"))->setEnabled(false);
}

bool MainWindow::canPlace()
{
    if (m_designItem->isVisible() && m_sheetEditor->sheet() >= 0)
        return true;
    showStatus(tr("Open a sheet to place parts on"));
    return false;
}

const Library &MainWindow::sourceLibrary(LibraryPanel::Source source) const
{
    return source == LibraryPanel::Source::Project ? m_document->design().library
                                                   : m_library.items;
}

void MainWindow::updateLibraryPanel()
{
    const Design &design = m_document->design();
    m_libraryPanel->setLibraries(m_library, design.library);
}

void MainWindow::printProjectAs(PrintSubject subject, bool pdf)
{
    alert(printProject(this, *m_document, subject, m_sheetEditor->sheet(), m_board3d->view(),
                       m_bomPanel->html(), pdf));
}

void MainWindow::openLibraryFolder()
{
    QDesktopServices::openUrl(QUrl::fromLocalFile(AppSettings::userLibraryFolder()));
}

bool MainWindow::openLibraryFile(const QString &path)
{
    if (!showLibraryFile(path))
        return false;
    m_libraryPath = path;
    watchLibraryFile();
    m_canvas->fitRect(m_libraryItem->boundingRect());
    return true;
}

bool MainWindow::reloadLibraryFile()
{
    if (m_libraryPath.isEmpty())
        return false;
    // An editor that saves by replacing the file ends the watch on the old
    // one, so the watch is set again on every reload.
    watchLibraryFile();
    return showLibraryFile(m_libraryPath);
}

bool MainWindow::showLibraryFile(const QString &path)
{
    LibraryItem content;
    QString error;
    if (!LibraryFile::read(path, content, error)) {
        alert(Alert::error(error));
        return false;
    }

    if (m_libraryItem == nullptr) {
        m_libraryItem = new LibraryViewItem(content);
        m_canvas->scene()->addItem(m_libraryItem);
    } else {
        m_libraryItem->setContent(content);
    }
    // The library file takes the place of the project on the canvas.
    rememberView();
    m_libraryItem->setVisible(true);
    m_designItem->setVisible(false);
    updateCanvasBackground();

    const QString name = QFileInfo(path).fileName();
    QString message;
    switch (content.kind) {
    case LibraryKind::Symbol:
        message = tr("Symbol") + QLatin1String(": ") + name;
        break;
    case LibraryKind::Footprint:
        message = PropertiesPanel::footprintTitle() + QLatin1String(": ") + name;
        break;
    case LibraryKind::Part:
        message = tr("Part") + QLatin1String(": ") + name + QStringLiteral(" — ") + symbolWord()
                  + QLatin1Char(' ') + content.part.symbol + QStringLiteral(" — ")
                  + footprintsWord() + QLatin1Char(' ')
                  + content.part.footprints.join(QLatin1String(", "));
        break;
    }
    showStatus(message);
    return true;
}

void MainWindow::watchLibraryFile()
{
    const QStringList watched = m_libraryWatcher->files();
    for (const QString &path : watched) {
        if (path != m_libraryPath)
            m_libraryWatcher->removePath(path);
    }
    if (!watched.contains(m_libraryPath) && QFileInfo::exists(m_libraryPath))
        m_libraryWatcher->addPath(m_libraryPath);
}

void MainWindow::showCursorPosition(Coord x, Coord y)
{
    m_positionLabel->setText(formatPosition(x, y));
}

void MainWindow::showGridStep(Coord step)
{
    // -1 (no selection) for a step that is not in the list.
    m_gridStepBox->setCurrentIndex(m_gridStepBox->findData(QVariant::fromValue<qlonglong>(step)));
}

} // namespace ppcb
