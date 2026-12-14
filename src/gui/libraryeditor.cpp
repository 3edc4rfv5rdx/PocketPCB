#include "libraryeditor.h"

#include "alerts.h"
#include "appsettings.h"
#include "canvasview.h"
#include "footprintedit.h"
#include "footprinteditor.h"
#include "format.h"
#include "graphicedit.h"
#include "itemchooser.h"
#include "jsonio.h"
#include "libraryimport.h"
#include "librarypanel.h"
#include "parteditor.h"
#include "sheeteditor.h"
#include "symboledit.h"
#include "symboleditor.h"
#include "toolicons.h"

#include <QCloseEvent>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace ppcb {

namespace {

// The "+" over the tabs: bold and this many times the usual size.
const double ADD_BUTTON_SCALE = 1.4;
// The buttons of an empty window, at least this wide, in pixels.
const int START_BUTTON_WIDTH = 220;
// The gap above the import, its delete and the export among them, in pixels.
const int START_EXPORT_GAP = 32;
// The size of the window at first, in pixels.
const int EDITOR_WIDTH = 900;
const int EDITOR_HEIGHT = 650;

// The tab of 'tabs' where an editor of the kind 'Editor' has the item
// 'name' open; null when none has.
template <class Editor>
Editor *openTab(const QTabWidget *tabs, const QString &name)
{
    for (int i = 0; i < tabs->count(); ++i) {
        Editor *open = qobject_cast<Editor *>(tabs->widget(i));
        if (open != nullptr && open->name() == name)
            return open;
    }
    return nullptr;
}

} // namespace

LibraryEditor::LibraryEditor(QWidget *parent)
    : QMainWindow(parent)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowFlag(Qt::Window);
    setWindowTitle(libraryEditorTitle());
    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(QStringLiteral("libraryEditorTabs"));
    m_tabs->setDocumentMode(true);
    m_tabs->setTabsClosable(true);
    m_tabs->setMovable(true);

    // An empty window: the buttons the tabs would have, in its middle.
    m_start = new QWidget(this);
    m_start->setObjectName(QStringLiteral("libraryEditorStart"));
    m_start->setStyleSheet(panelButtonStyle(QString()));
    QPushButton *startFootprint = new QPushButton(FootprintEditor::newFootprintTitle(), m_start);
    startFootprint->setObjectName(QStringLiteral("startNewFootprint"));
    connect(startFootprint, &QPushButton::clicked, this, &LibraryEditor::openNewFootprint);
    QPushButton *startSymbol = new QPushButton(SymbolEditor::newSymbolTitle(), m_start);
    startSymbol->setObjectName(QStringLiteral("startNewSymbol"));
    connect(startSymbol, &QPushButton::clicked, this, &LibraryEditor::openNewSymbol);
    QPushButton *startPart = new QPushButton(PartEditor::newPartTitle(), m_start);
    startPart->setObjectName(QStringLiteral("startNewPart"));
    connect(startPart, &QPushButton::clicked, this, &LibraryEditor::openNewPart);
    QWidget *startOpen = openButtons(m_start, "startOpenItem");
    QPushButton *startImport = new QPushButton(importLibraryTitle() + QStringLiteral("…"), m_start);
    startImport->setObjectName(QStringLiteral("startImportLibrary"));
    connect(startImport, &QPushButton::clicked, this, [this] {
        Alerts::show(this, importLibrary(this),
                     [this](const Alert &told) { Alerts::showInLabel(m_status, told); });
        emit saved();
    });
    QPushButton *startDeleteImport =
        new QPushButton(deleteImportTitle() + QStringLiteral("…"), m_start);
    startDeleteImport->setObjectName(QStringLiteral("startDeleteImport"));
    connect(startDeleteImport, &QPushButton::clicked, this, [this] {
        Alerts::show(this, deleteImport(this),
                     [this](const Alert &told) { Alerts::showInLabel(m_status, told); });
        emit saved();
    });
    QPushButton *startExport = new QPushButton(exportLibraryTitle() + QStringLiteral("…"), m_start);
    startExport->setObjectName(QStringLiteral("startExportLibrary"));
    connect(startExport, &QPushButton::clicked, this, [this] {
        Alerts::show(this, exportUserLibrary(this),
                     [this](const Alert &told) { Alerts::showInLabel(m_status, told); });
    });
    QVBoxLayout *startLayout = new QVBoxLayout(m_start);
    startLayout->addStretch();
    // Symbols first, then footprints, then parts.
    for (QWidget *button : std::initializer_list<QWidget *>{startSymbol, startFootprint, startPart,
                                                            startOpen, startImport,
                                                            startDeleteImport, startExport}) {
        button->setMinimumWidth(START_BUTTON_WIDTH);
        // The import, its delete and the export, which edit nothing, set
        // apart below.
        if (button == startImport)
            startLayout->addSpacing(START_EXPORT_GAP);
        startLayout->addWidget(button, 0, Qt::AlignHCenter);
    }
    startLayout->addStretch();

    m_pages = new QStackedWidget(this);
    m_pages->addWidget(m_start);
    m_pages->addWidget(m_tabs);
    setCentralWidget(m_pages);

    QWidget *corner = new QWidget(m_tabs);
    corner->setStyleSheet(panelButtonStyle(QString()));
    QHBoxLayout *cornerLayout = new QHBoxLayout(corner);
    cornerLayout->setContentsMargins(2, 2, 2, 2);
    // + offers a new symbol, footprint or part, in that order.
    QToolButton *add = new QToolButton(corner);
    add->setObjectName(QStringLiteral("newItemTab"));
    add->setText(QStringLiteral("+"));
    add->setAutoRaise(true);
    add->setPopupMode(QToolButton::InstantPopup);
    QFont bold = add->font();
    bold.setBold(true);
    if (bold.pointSizeF() > 0)
        bold.setPointSizeF(bold.pointSizeF() * ADD_BUTTON_SCALE);
    add->setFont(bold);
    QMenu *addMenu = new QMenu(add);
    connect(addMenu->addAction(SymbolEditor::newSymbolTitle()), &QAction::triggered, this,
            &LibraryEditor::openNewSymbol);
    addNewSymbolFromActions(addMenu->addMenu(SymbolEditor::newSymbolFromTitle()),
                            [this] { return this; });
    connect(addMenu->addAction(FootprintEditor::newFootprintTitle()), &QAction::triggered, this,
            &LibraryEditor::openNewFootprint);
    connect(addMenu->addAction(PartEditor::newPartTitle()), &QAction::triggered, this,
            &LibraryEditor::openNewPart);
    add->setMenu(addMenu);
    QWidget *open = openButtons(corner, "openItemTab");
    QPushButton *copy = new QPushButton(tr("Copy"), corner);
    copy->setObjectName(QStringLiteral("copyItemTab"));
    connect(copy, &QPushButton::clicked, this, &LibraryEditor::openCopy);
    cornerLayout->addWidget(add);
    cornerLayout->addWidget(open);
    cornerLayout->addWidget(copy);
    m_tabs->setCornerWidget(corner, Qt::TopRightCorner);
    m_status = new QLabel(this);
    statusBar()->addWidget(m_status, 1);
    m_position = new QLabel(formatPosition(0, 0), this);
    statusBar()->addPermanentWidget(m_position);
    connect(m_tabs, &QTabWidget::currentChanged, this, &LibraryEditor::tabShown);
    showTabsOrStart();
    connect(m_tabs, &QTabWidget::tabCloseRequested, this, &LibraryEditor::closeTab);
    resize(EDITOR_WIDTH, EDITOR_HEIGHT);
}

QString LibraryEditor::libraryEditorTitle()
{
    return tr("Library editor");
}

QString LibraryEditor::exportLibraryTitle()
{
    return tr("Export library");
}

Alert LibraryEditor::exportUserLibrary(QWidget *parent)
{
    QList<OutputFile> files;
    QString error;
    if (!LibraryFolder::archiveFiles(AppSettings::userLibraryFolder(),
                                     AppSettings::userLibraryArchiveFolder(), files, error))
        return Alert::error(error);
    if (files.isEmpty())
        return Alert::info(tr("Your library is empty"));
    const QString offered = QDir(AppSettings::projectsFolder())
                                .filePath(AppSettings::libraryArchiveName(QDate::currentDate()));
    const QString path = QFileDialog::getSaveFileName(
        parent, exportLibraryTitle(), offered, tr("Zip archives") + QStringLiteral(" (*.zip)"));
    if (path.isEmpty())
        return Alert::info(QString());
    if (!JsonFile::writeData(path, zipArchive(files, QDateTime::currentDateTime()), error))
        return Alert::error(error);
    return Alert::info(writtenMessage(path));
}

QString LibraryEditor::importLibraryTitle()
{
    return tr("Import library");
}

Alert LibraryEditor::importLibrary(QWidget *parent)
{
    const QString path = QFileDialog::getOpenFileName(
        parent, importLibraryTitle(), AppSettings::projectsFolder(),
        tr("Zip archives") + QStringLiteral(" (*.zip)"));
    if (path.isEmpty())
        return Alert::info(QString());
    const QString shownPath = QDir::toNativeSeparators(path);
    QByteArray archive;
    QString error;
    if (!JsonFile::readData(path, archive, error))
        return Alert::error(error);
    Library found;
    QStringList problems;
    if (!libraryInArchive(archive, found, problems, error))
        return Alert::error(withPlace(shownPath, error));
    if (found.symbols.isEmpty() && found.footprints.isEmpty() && found.parts.isEmpty()) {
        problems.prepend(tr("%1 holds no library files").arg(shownPath));
        return Alert::error(problems.join(QLatin1Char('\n')));
    }

    // Its name, until one is given that may be and is not taken.
    const QString userFolder = AppSettings::userLibraryFolder();
    QString name = QFileInfo(path).completeBaseName();
    for (;;) {
        bool ok = false;
        name = QInputDialog::getText(parent, importLibraryTitle(),
                                     tr("Library name, Latin") + QLatin1Char(':'),
                                     QLineEdit::Normal, name, &ok)
                   .trimmed();
        if (!ok || name.isEmpty())
            return Alert::info(QString());
        if (!isLibraryItemName(name)) {
            QMessageBox::warning(parent, importLibraryTitle(), LibraryTab::nameRuleMessage());
            continue;
        }
        if (QFileInfo::exists(LibraryImports::folder(userFolder, name))) {
            QMessageBox::warning(parent, importLibraryTitle(),
                                 tr("An imported library %1 is there already").arg(name));
            continue;
        }
        break;
    }

    QStringList ignored;
    const MergedLibrary existing =
        mergeLibraries(LibraryFolder::read(AppSettings::builtInLibraryFolder(), ignored),
                       LibraryImports::read(userFolder, ignored),
                       LibraryFolder::read(userFolder, ignored));
    ImportedLibrary imported;
    imported.name = name;
    imported.source = QFileInfo(path).fileName();
    imported.imported = QDateTime::currentDateTime();
    imported.items = importedNamesFixed(found, existing.items, importSuffix(name),
                                        imported.renamed);
    problems.append(missingInImport(imported.items, existing.items));
    if (!LibraryImports::write(userFolder, imported, error))
        return Alert::error(error);

    QStringList told{tr("Library %1 imported: symbols %2, footprints %3, parts %4")
                         .arg(name)
                         .arg(imported.items.symbols.size())
                         .arg(imported.items.footprints.size())
                         .arg(imported.items.parts.size())};
    if (imported.renamed.isEmpty() && problems.isEmpty())
        return Alert::info(told.first());
    if (!imported.renamed.isEmpty())
        told.append(tr("Renamed, as other libraries have others of these names") + QLatin1Char(':')
                    + QLatin1Char('\n') + imported.renamed.join(QLatin1Char('\n')));
    if (!problems.isEmpty())
        told.append(problems.join(QLatin1Char('\n')));
    return Alert::warning(told.join(QStringLiteral("\n\n")), QString());
}

QString LibraryEditor::deleteImportTitle()
{
    return tr("Delete import");
}

Alert LibraryEditor::deleteImport(QWidget *parent)
{
    const QString userFolder = AppSettings::userLibraryFolder();
    const QStringList names = LibraryImports::names(userFolder);
    if (names.isEmpty())
        return Alert::info(tr("There are no imported libraries"));
    bool ok = false;
    const QString name =
        QInputDialog::getItem(parent, deleteImportTitle(),
                              LibraryPanel::importedLibraryTitle() + QLatin1Char(':'), names, 0,
                              false, &ok);
    if (!ok || name.isEmpty())
        return Alert::info(QString());
    if (QMessageBox::warning(parent, deleteImportTitle(),
                             tr("Delete the imported library %1 with all its files").arg(name)
                                 + QStringLiteral("? ")
                                 + tr("Projects keep their own copies of what they use")
                                 + QLatin1Char('.'),
                             QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
        != QMessageBox::Yes) {
        return Alert::info(QString());
    }
    QString error;
    if (!LibraryImports::remove(userFolder, name, error))
        return Alert::error(error);
    return Alert::info(tr("Imported library %1 deleted").arg(name));
}

void LibraryEditor::addEditorTab(LibraryTab *editor)
{
    connect(editor, &LibraryTab::titleChanged, this, [this, editor] { updateTab(editor); });
    connect(editor, &LibraryTab::saved, this, &LibraryEditor::saved);
    connect(editor, &LibraryTab::saved, this, [editor](const QString &name) {
        AppSettings::addRecentLibraryItem(tabKind(editor), name);
    });
    // Another tab of the item written in its place takes it.
    connect(editor, &LibraryTab::written, this, [this, editor](const QString &name) {
        for (int i = 0; i < m_tabs->count(); ++i) {
            LibraryTab *other = qobject_cast<LibraryTab *>(m_tabs->widget(i));
            if (other != nullptr && other != editor && other->name() == name
                && tabKind(other) == tabKind(editor))
                other->takeWritten(editor->libraryItem());
        }
    });
    // Parts open listing the item renamed follow it, as their files did;
    // built-in ones keep the old name (LibraryTab::renameItem()).
    connect(editor, &LibraryTab::renamed, this,
            [this, editor](const QString &from, const QString &to) {
                for (int i = 0; i < m_tabs->count(); ++i) {
                    PartEditor *part = qobject_cast<PartEditor *>(m_tabs->widget(i));
                    if (part == nullptr || part == editor
                        || (!part->name().isEmpty() && !part->inUserLibrary()))
                        continue;
                    part->followRename([editor, &from, &to](const Part &listing) {
                        return editor->partRenamed(listing, from, to);
                    });
                }
            });
    connect(editor, &LibraryTab::deleteAsked, this,
            [this, editor] { deleteFromLibrary(tabKind(editor), editor->name()); });
    AppSettings::addRecentLibraryItem(tabKind(editor), editor->name());
    connect(editor, &LibraryTab::statusChanged, this, [this, editor](const Alert &told) {
        if (m_tabs->currentWidget() == editor)
            Alerts::showInLabel(m_status, told);
    });
    if (const ItemEditor *drawing = qobject_cast<ItemEditor *>(editor)) {
        connect(drawing->canvas(), &CanvasView::cursorMoved, this,
                [this, editor](Coord x, Coord y) {
                    if (m_tabs->currentWidget() == editor)
                        m_position->setText(formatPosition(x, y));
                });
    }
    m_tabs->setCurrentIndex(m_tabs->addTab(editor, editor->tabTitle()));
    updateTab(editor);
    showTabsOrStart();
}

FootprintEditor *LibraryEditor::openFootprint(const QString &name, const Footprint &footprint,
                                              bool inUserLibrary)
{
    if (!name.isEmpty()) {
        if (FootprintEditor *open = openTab<FootprintEditor>(m_tabs, name)) {
            m_tabs->setCurrentWidget(open);
            return open;
        }
    }
    FootprintEditor *editor = new FootprintEditor(name, footprint, inUserLibrary, m_tabs);
    editor->setClearance(m_clearance);
    addEditorTab(editor);
    return editor;
}

SymbolEditor *LibraryEditor::openSymbol(const QString &name, const Symbol &symbol,
                                        bool inUserLibrary)
{
    if (!name.isEmpty()) {
        if (SymbolEditor *open = openTab<SymbolEditor>(m_tabs, name)) {
            m_tabs->setCurrentWidget(open);
            return open;
        }
    }
    SymbolEditor *editor = new SymbolEditor(name, symbol, inUserLibrary, m_tabs);
    addEditorTab(editor);
    return editor;
}

PartEditor *LibraryEditor::openPart(const QString &name, const Part &part, bool inUserLibrary)
{
    if (!name.isEmpty()) {
        if (PartEditor *open = openTab<PartEditor>(m_tabs, name)) {
            m_tabs->setCurrentWidget(open);
            return open;
        }
    }
    PartEditor *editor = new PartEditor(name, part, inUserLibrary, m_library, m_tabs);
    addEditorTab(editor);
    return editor;
}

void LibraryEditor::setLibrary(const Library *library)
{
    m_library = library;
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (PartEditor *editor = qobject_cast<PartEditor *>(m_tabs->widget(i)))
            editor->setLibrary(library);
    }
}

void LibraryEditor::setClearance(Coord clearance)
{
    m_clearance = clearance;
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (FootprintEditor *editor = qobject_cast<FootprintEditor *>(m_tabs->widget(i)))
            editor->setClearance(clearance);
    }
}

FootprintEditor *LibraryEditor::openNewFootprint()
{
    Footprint footprint;
    footprint.refAt = Point{0, -NEW_ITEM_TEXT_OFFSET};
    footprint.valueAt = Point{0, NEW_ITEM_TEXT_OFFSET};
    return openFootprint(QString(), footprint, false);
}

SymbolEditor *LibraryEditor::openNewSymbol()
{
    Symbol symbol;
    symbol.refAt = Point{0, -NEW_ITEM_TEXT_OFFSET};
    symbol.valueAt = Point{0, NEW_ITEM_TEXT_OFFSET};
    return openSymbol(QString(), symbol, false);
}

PartEditor *LibraryEditor::openNewPart()
{
    return openPart(QString(), Part(), false);
}

SymbolEditor *LibraryEditor::openSymbolFrom(const Symbol &symbol)
{
    SymbolEditor *editor = openSymbol(QString(), symbol, false);
    // Not saved anywhere yet: closing it asks.
    editor->undoStack()->resetClean();
    return editor;
}

void LibraryEditor::addNewSymbolFromActions(QMenu *menu,
                                            const std::function<LibraryEditor *()> &window)
{
    SymbolEditor::addPieceActions(
        menu, [window](const Symbol &piece) { window()->openSymbolFrom(piece); },
        [window] { window()->openNewSymbol()->askChip(); });
}

LibraryTab *LibraryEditor::openCopy()
{
    LibraryTab *copy = nullptr;
    if (const auto *footprint = qobject_cast<FootprintEditor *>(m_tabs->currentWidget()))
        copy = openFootprint(QString(), footprint->footprint(), false);
    else if (const auto *symbol = qobject_cast<SymbolEditor *>(m_tabs->currentWidget()))
        copy = openSymbol(QString(), symbol->symbol(), false);
    else if (const auto *part = qobject_cast<PartEditor *>(m_tabs->currentWidget()))
        copy = openPart(QString(), part->part(), false);
    // Not saved anywhere yet: closing it asks.
    if (copy != nullptr)
        copy->undoStack()->resetClean();
    return copy;
}

QWidget *LibraryEditor::openButtons(QWidget *parent, const char *name)
{
    QWidget *row = new QWidget(parent);
    QHBoxLayout *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    QPushButton *open = new QPushButton(tr("Open") + QStringLiteral("…"), row);
    open->setObjectName(QLatin1String(name));
    connect(open, &QPushButton::clicked, this, &LibraryEditor::askOpen);
    QPushButton *recent = new QPushButton(QStringLiteral("▾"), row);
    recent->setObjectName(QLatin1String(name) + QStringLiteral("Recent"));
    recent->setToolTip(tr("Recent items"));
    QMenu *menu = new QMenu(recent);
    connect(menu, &QMenu::aboutToShow, this, [this, menu] { fillRecentMenu(menu); });
    recent->setMenu(menu);
    layout->addWidget(open, 1);
    layout->addWidget(recent);
    return row;
}

void LibraryEditor::fillRecentMenu(QMenu *menu)
{
    menu->clear();
    const QList<AppSettings::RecentLibraryItem> items = AppSettings::recentLibraryItems();
    for (const LibraryKind kind :
         {LibraryKind::Symbol, LibraryKind::Footprint, LibraryKind::Part}) {
        bool titled = false;
        for (const AppSettings::RecentLibraryItem &item : items) {
            if (item.kind != kind)
                continue;
            if (!titled)
                menu->addSection(ItemChooser::kindTitle(kind));
            titled = true;
            const QString name = item.name;
            connect(menu->addAction(name), &QAction::triggered, this,
                    [this, kind, name] { openRecent(kind, name); });
        }
    }
    if (items.isEmpty())
        menu->addAction(tr("No recent items"))->setEnabled(false);
}

LibraryTab *LibraryEditor::openRecent(LibraryKind kind, const QString &name)
{
    QStringList problems;
    const Library user = LibraryFolder::read(AppSettings::userLibraryFolder(), problems);
    const Library builtIn = LibraryFolder::read(AppSettings::builtInLibraryFolder(), problems);
    const bool own = kind == LibraryKind::Symbol      ? user.findSymbol(name) != nullptr
                     : kind == LibraryKind::Footprint ? user.findFootprint(name) != nullptr
                                                      : user.findPart(name) != nullptr;
    // Not the user's: the one the program uses, imported or built-in.
    const Library &from = own ? user : m_library != nullptr ? *m_library : builtIn;
    switch (kind) {
    case LibraryKind::Symbol:
        if (const Symbol *symbol = from.findSymbol(name))
            return openSymbol(name, *symbol, own);
        break;
    case LibraryKind::Footprint:
        if (const Footprint *footprint = from.findFootprint(name))
            return openFootprint(name, *footprint, own);
        break;
    case LibraryKind::Part:
        if (const Part *part = from.findPart(name))
            return openPart(name, *part, own);
        break;
    }
    AppSettings::removeRecentLibraryItem(kind, name);
    Alerts::showInLabel(m_status,
                        Alert::warning(tr("%1 is no longer in the library").arg(name), QString()));
    return nullptr;
}

LibraryTab *LibraryEditor::askOpen()
{
    if (m_library == nullptr)
        return nullptr;
    // What the tab shown edits, at first.
    if (qobject_cast<SymbolEditor *>(m_tabs->currentWidget()) != nullptr)
        m_openKind = LibraryKind::Symbol;
    else if (qobject_cast<FootprintEditor *>(m_tabs->currentWidget()) != nullptr)
        m_openKind = LibraryKind::Footprint;
    else if (qobject_cast<PartEditor *>(m_tabs->currentWidget()) != nullptr)
        m_openKind = LibraryKind::Part;
    QStringList problems;
    const Library builtIn = LibraryFolder::read(AppSettings::builtInLibraryFolder(), problems);
    Library user = LibraryFolder::read(AppSettings::userLibraryFolder(), problems);
    const QList<ImportedLibrary> imports =
        LibraryImports::read(AppSettings::userLibraryFolder(), problems);
    ItemChooser::Options options;
    options.builtIn = &builtIn;
    options.user = &user;
    options.imports = &imports;
    options.source = m_openSource;
    options.imported = m_openImport;
    options.remove = [this, &user](LibraryKind kind, const QString &name) {
        if (!deleteFromLibrary(kind, name))
            return false;
        QStringList ignored;
        user = LibraryFolder::read(AppSettings::userLibraryFolder(), ignored);
        return true;
    };
    const QString name = ItemChooser::choose(
        this, tr("Open"), *m_library,
        {LibraryKind::Symbol, LibraryKind::Footprint, LibraryKind::Part}, m_openKind,
        QDialogButtonBox::Open, QString(), &options);
    m_openSource = options.source;
    m_openImport = options.imported;
    if (name.isEmpty())
        return nullptr;
    const Library *from = m_library;
    if (m_openSource == ItemChooser::Source::BuiltIn)
        from = &builtIn;
    else if (m_openSource == ItemChooser::Source::User)
        from = &user;
    else if (m_openSource == ItemChooser::Source::Imported) {
        for (const ImportedLibrary &each : imports) {
            if (each.name == m_openImport)
                from = &each.items;
        }
    }
    switch (m_openKind) {
    case LibraryKind::Symbol: {
        const Symbol *symbol = from->findSymbol(name);
        return symbol == nullptr
                   ? nullptr
                   : openSymbol(name, *symbol, SymbolEditor::isInUserLibrary(name));
    }
    case LibraryKind::Footprint: {
        const Footprint *footprint = from->findFootprint(name);
        return footprint == nullptr
                   ? nullptr
                   : openFootprint(name, *footprint, FootprintEditor::isInUserLibrary(name));
    }
    case LibraryKind::Part: {
        const Part *part = from->findPart(name);
        return part == nullptr ? nullptr
                               : openPart(name, *part, PartEditor::isInUserLibrary(name));
    }
    }
    return nullptr;
}

bool LibraryEditor::deleteFromLibrary(LibraryKind kind, const QString &name)
{
    const char *subfolder = LibraryFolder::subfolder(kind);
    const QString path = LibraryFolder::itemPath(AppSettings::userLibraryFolder(), subfolder, name);
    if (name.isEmpty() || !QFileInfo::exists(path))
        return false;
    QStringList using_;
    if (m_library != nullptr) {
        if (kind == LibraryKind::Symbol)
            using_ = partsUsingSymbol(*m_library, name);
        else if (kind == LibraryKind::Footprint)
            using_ = partsUsingFootprint(*m_library, name);
    }
    QString question = tr("Delete %1 from your library").arg(name);
    if (!using_.isEmpty())
        question += QStringLiteral(". ")
                    + tr("These parts list it: %1").arg(using_.join(QStringLiteral(", ")));
    if (LibraryTab::importsHave(subfolder, name))
        question += QStringLiteral(". ") + tr("The imported one of that name is used again");
    else if (QFileInfo::exists(
                 LibraryFolder::itemPath(AppSettings::builtInLibraryFolder(), subfolder, name)))
        question += QStringLiteral(". ") + tr("The built-in one of that name is used again");
    if (QMessageBox::warning(this, SheetEditor::actionName(SheetEditor::Action::Delete),
                             question + QLatin1Char('?'),
                             QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
        != QMessageBox::Yes)
        return false;
    // Its tab closes first; unsaved changes are asked about.
    for (int i = 0; i < m_tabs->count(); ++i) {
        LibraryTab *tab = qobject_cast<LibraryTab *>(m_tabs->widget(i));
        if (tab == nullptr || tab->name() != name || tabKind(tab) != kind)
            continue;
        if (!tab->confirmClose())
            return false;
        m_tabs->removeTab(i);
        tab->deleteLater();
        showTabsOrStart();
        break;
    }
    if (!QFile::remove(path)) {
        const Alert error = Alert::error(tr("Could not delete %1").arg(QDir::toNativeSeparators(path)));
        Alerts::show(this, error,
                     [this](const Alert &told) { Alerts::showInLabel(m_status, told); });
        return false;
    }
    Alerts::showInLabel(m_status, Alert::info(tr("%1 deleted from your library").arg(name)));
    emit saved();
    return true;
}

LibraryKind LibraryEditor::tabKind(const QWidget *tab)
{
    if (qobject_cast<const SymbolEditor *>(tab) != nullptr)
        return LibraryKind::Symbol;
    if (qobject_cast<const FootprintEditor *>(tab) != nullptr)
        return LibraryKind::Footprint;
    return LibraryKind::Part;
}

ItemEditor *LibraryEditor::currentEditor() const
{
    return qobject_cast<ItemEditor *>(m_tabs->currentWidget());
}

FootprintEditor *LibraryEditor::currentFootprintEditor() const
{
    return qobject_cast<FootprintEditor *>(m_tabs->currentWidget());
}

bool LibraryEditor::closeTab(int index)
{
    LibraryTab *editor = qobject_cast<LibraryTab *>(m_tabs->widget(index));
    if (editor != nullptr && !editor->confirmClose())
        return false;
    QWidget *tab = m_tabs->widget(index);
    m_tabs->removeTab(index);
    tab->deleteLater();
    if (m_tabs->count() == 0)
        close();
    return true;
}

void LibraryEditor::closeEvent(QCloseEvent *event)
{
    for (int i = 0; i < m_tabs->count(); ++i) {
        LibraryTab *editor = qobject_cast<LibraryTab *>(m_tabs->widget(i));
        if (editor == nullptr)
            continue;
        m_tabs->setCurrentIndex(i);
        if (!editor->confirmClose()) {
            event->ignore();
            return;
        }
    }
    AppSettings::setLibraryEditorGeometry(saveGeometry());
    QMainWindow::closeEvent(event);
}

void LibraryEditor::showTabsOrStart()
{
    m_pages->setCurrentWidget(m_tabs->count() > 0 ? static_cast<QWidget *>(m_tabs) : m_start);
}

void LibraryEditor::tabShown(int index)
{
    LibraryTab *editor = qobject_cast<LibraryTab *>(m_tabs->widget(index));
    Alerts::showInLabel(m_status, editor != nullptr ? editor->status() : Alert());
    // The keys of a tab work while the keyboard is in it.
    if (editor != nullptr)
        editor->takeFocus();
}

void LibraryEditor::updateTab(QWidget *tab)
{
    const int index = m_tabs->indexOf(tab);
    LibraryTab *editor = qobject_cast<LibraryTab *>(tab);
    if (index < 0 || editor == nullptr)
        return;
    m_tabs->setTabText(index, editor->tabTitle());
    m_tabs->setTabToolTip(index, editor->tabTip());
}

} // namespace ppcb
