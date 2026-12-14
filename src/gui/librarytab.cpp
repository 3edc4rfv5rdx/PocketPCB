#include "librarytab.h"

#include "appsettings.h"
#include "format.h"
#include "libraryimport.h"
#include "mainwindow.h"
#include "sheeteditor.h"

#include <QAction>
#include <QFile>
#include <QFileInfo>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QToolBar>
#include <QToolButton>

namespace ppcb {

LibraryTab::LibraryTab(const QString &name, bool inUserLibrary, QWidget *parent)
    : QWidget(parent)
    , m_name(name)
    , m_inUserLibrary(inUserLibrary)
{
    connect(&m_undoStack, &QUndoStack::cleanChanged, this, &LibraryTab::titleChanged);
}

LibraryTab::~LibraryTab()
{
    // The stack going last says it is clean no more, or again: nobody is to
    // hear it, the tab is gone.
    m_undoStack.disconnect();
}

QString LibraryTab::nameRuleMessage()
{
    return tr("A name may hold Latin letters, digits and these signs") + QStringLiteral(": . _ + -");
}

bool LibraryTab::importsHave(const char *folder, const QString &name)
{
    const QString userFolder = AppSettings::userLibraryFolder();
    for (const QString &imported : LibraryImports::names(userFolder)) {
        if (QFileInfo::exists(LibraryFolder::itemPath(LibraryImports::folder(userFolder, imported),
                                                      folder, name)))
            return true;
    }
    return false;
}

bool LibraryTab::userLibraryHas(const char *folder, const QString &name)
{
    return QFileInfo::exists(
        LibraryFolder::itemPath(AppSettings::userLibraryFolder(), folder, name));
}

QAction *LibraryTab::addTool(QToolBar *bar, const QString &text, const char *name,
                             const QKeySequence &key, std::optional<ToolIcon> icon,
                             const std::function<void()> &slot)
{
    QAction *result = new QAction(text, this);
    result->setObjectName(QLatin1String(name));
    QString tip = text;
    tip.remove(QLatin1Char('&'));
    if (!key.isEmpty()) {
        result->setShortcut(key);
        tip += QStringLiteral(" (") + key.toString(QKeySequence::NativeText) + QLatin1Char(')');
    }
    result->setToolTip(tip);
    // The keys of the tab shown only: the others are hidden.
    result->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    connect(result, &QAction::triggered, this, slot);
    addAction(result);
    if (icon) {
        result->setIcon(toolIcon(*icon, bar->palette().color(QPalette::WindowText)));
        bar->addAction(result);
    }
    return result;
}

QToolButton *LibraryTab::addMenuButton(QToolBar *bar, QAction *main, QMenu *menu,
                                       const char *name)
{
    QToolButton *button = new QToolButton(bar);
    button->setObjectName(QLatin1String(name));
    button->setDefaultAction(main);
    button->setMenu(menu);
    button->setPopupMode(QToolButton::MenuButtonPopup);
    bar->addWidget(button);
    return button;
}

void LibraryTab::addFileTools(QToolBar *bar)
{
    const QColor color = bar->palette().color(QPalette::WindowText);
    // Save, its arrow offering to save under a new name.
    QAction *saveAction = addTool(bar, MainWindow::saveTitle(), "actionSaveItem",
                                  QKeySequence::Save, std::nullopt, [this] { save(); });
    saveAction->setIcon(toolIcon(ToolIcon::Save, color));
    QAction *saveAs = addTool(bar, MainWindow::saveAsTitle() + QStringLiteral("…"),
                              "actionSaveItemAs", QKeySequence::SaveAs, std::nullopt,
                              [this] { saveUnderNewName(); });
    m_renameAction =
        addTool(bar, SheetEditor::actionName(SheetEditor::Action::Rename) + QStringLiteral("…"),
                "actionRenameItem", QKeySequence(), std::nullopt, [this] { renameItem(); });
    m_renameAction->setEnabled(canRename());
    connect(this, &LibraryTab::titleChanged, m_renameAction,
            [this] { m_renameAction->setEnabled(canRename()); });
    QAction *deleteAction =
        addTool(bar, SheetEditor::actionName(SheetEditor::Action::Delete) + QStringLiteral("…"),
                "actionDeleteFromLibrary", QKeySequence(), std::nullopt,
                [this] { emit deleteAsked(); });
    deleteAction->setToolTip(tr("Deletes it from your library"));
    deleteAction->setEnabled(canRename());
    connect(this, &LibraryTab::titleChanged, deleteAction,
            [this, deleteAction] { deleteAction->setEnabled(canRename()); });
    QMenu *saveMenu = new QMenu(this);
    saveMenu->addAction(saveAs);
    saveMenu->addAction(m_renameAction);
    saveMenu->addSeparator();
    saveMenu->addAction(deleteAction);
    QToolButton *saveButton = addMenuButton(bar, saveAction, saveMenu, "saveItemButton");
    // On red while the item is not saved.
    const auto showSaved = [this, saveButton] { showNotSaved(saveButton, !m_undoStack.isClean()); };
    connect(&m_undoStack, &QUndoStack::cleanChanged, saveButton, showSaved);
    showSaved();
    QWidget *spacer = new QWidget(bar);
    spacer->setFixedWidth(TOOL_ICON_SIZE / 2);
    bar->addWidget(spacer);
    QAction *undo = m_undoStack.createUndoAction(this, MainWindow::undoTitle());
    undo->setObjectName(QStringLiteral("actionUndoItem"));
    undo->setShortcut(QKeySequence::Undo);
    undo->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    undo->setIcon(toolIcon(ToolIcon::Undo, color));
    addAction(undo);
    bar->addAction(undo);
    QAction *redo = m_undoStack.createRedoAction(this, MainWindow::redoTitle());
    redo->setObjectName(QStringLiteral("actionRedoItem"));
    redo->setShortcut(QKeySequence::Redo);
    redo->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    redo->setIcon(toolIcon(ToolIcon::Redo, color));
    addAction(redo);
    bar->addAction(redo);
}

QString LibraryTab::tabTitle() const
{
    const QString title = m_name.isEmpty() ? newItemTitle() : m_name;
    return m_undoStack.isClean() ? title : title + QLatin1Char('*');
}

QString LibraryTab::tabTip() const
{
    QString tip = editorTitle() + QStringLiteral(": ") + (m_name.isEmpty() ? newItemTitle() : m_name);
    if (!m_name.isEmpty() && !m_inUserLibrary)
        tip += QStringLiteral(" (")
               + (importsHave(libraryFolder(), m_name) ? tr("from an imported library")
                                                       : tr("from the built-in library"))
               + QLatin1Char(')');
    return tip;
}

void LibraryTab::showStatus(const QString &text)
{
    setStatus(Alert::info(text));
}

void LibraryTab::setStatus(const Alert &status)
{
    m_status = status;
    emit statusChanged(status);
}

void LibraryTab::alert(const Alert &alert)
{
    Alerts::show(this, alert, [this](const Alert &told) { setStatus(told); });
}

bool LibraryTab::save()
{
    if (!m_name.isEmpty())
        return saveAs(m_name, true);
    const QString name = askName(MainWindow::saveTitle().remove(QLatin1Char('&')));
    return !name.isEmpty() && saveAsked(name);
}

bool LibraryTab::saveUnderNewName()
{
    const QString name = askName(MainWindow::saveAsTitle().remove(QLatin1Char('&')));
    return !name.isEmpty() && saveAsked(name);
}

bool LibraryTab::saveAsked(const QString &name)
{
    const bool written = saveAs(name, true);
    m_triedName = written ? QString() : name;
    return written;
}

QString LibraryTab::askName(const QString &title)
{
    bool ok = false;
    const QString offered = m_triedName.isEmpty() ? m_name : m_triedName;
    const QString name = QInputDialog::getText(this, title, nameLabel() + QLatin1Char(':'),
                                               QLineEdit::Normal, offered, &ok)
                             .trimmed();
    if (!ok || name.isEmpty())
        return QString();
    if (!isLibraryItemName(name)) {
        alert(Alert::warning(nameRuleMessage(), QStringLiteral("footprintName")));
        return QString();
    }
    // Its own name it keeps without asking.
    const char *folder = libraryFolder();
    const bool taken =
        name != m_name
        && (QFileInfo::exists(
                LibraryFolder::itemPath(AppSettings::userLibraryFolder(), folder, name))
            || importsHave(folder, name)
            || QFileInfo::exists(
                LibraryFolder::itemPath(AppSettings::builtInLibraryFolder(), folder, name)));
    if (taken
        && QMessageBox::question(this, title, takenQuestion(name) + QLatin1Char('?'))
               != QMessageBox::Yes)
        return QString();
    return name;
}

bool LibraryTab::saveAs(const QString &name, bool replace)
{
    takeTyping();
    const QString path =
        LibraryFolder::itemPath(AppSettings::userLibraryFolder(), libraryFolder(), name);
    if (!replace && QFileInfo::exists(path))
        return false;
    const QString problem = saveProblem();
    if (!problem.isEmpty()) {
        alert(Alert::error(capitalized(problem)));
        return false;
    }
    QString error;
    if (!AppSettings::makeUserLibraryFolders(error)) {
        alert(Alert::error(error));
        return false;
    }
    if (!LibraryFile::write(path, libraryItem(), error)) {
        alert(Alert::error(error));
        return false;
    }
    m_name = name;
    m_inUserLibrary = true;
    m_undoStack.setClean();
    emit titleChanged();
    emit written(name);
    showStatus(writtenMessage(path));
    const QString warning = saveWarning();
    if (!warning.isEmpty())
        alert(Alert::warning(capitalized(warning), QStringLiteral("itemSavedWithWarning")));
    emit saved(name);
    return true;
}

bool LibraryTab::renameItem()
{
    if (!canRename())
        return false;
    const QString title = SheetEditor::actionName(SheetEditor::Action::Rename);
    const QString name = askName(title);
    if (name.isEmpty() || name == m_name)
        return false;
    // Built-in parts listing it, not replaced by parts of the user's own,
    // keep the old name.
    QStringList problems;
    const Library builtIn = LibraryFolder::read(AppSettings::builtInLibraryFolder(), problems);
    const Library user = LibraryFolder::read(AppSettings::userLibraryFolder(), problems);
    QStringList stranded;
    for (const QString &part : partsUsing(builtIn, m_name)) {
        if (!user.parts.contains(part))
            stranded.append(part);
    }
    if (!stranded.isEmpty()
        && QMessageBox::question(this, title,
                                 strandedQuestion(m_name, stranded) + QLatin1Char('?'))
               != QMessageBox::Yes)
        return false;
    return renameTo(name);
}

bool LibraryTab::renameTo(const QString &name)
{
    if (!canRename() || name.isEmpty() || name == m_name)
        return false;
    const QString old = m_name;
    const QString userFolder = AppSettings::userLibraryFolder();
    QStringList problems;
    const Library user = LibraryFolder::read(userFolder, problems);
    if (!saveAs(name, true))
        return false;
    // The user's parts follow it.
    for (const QString &partName : partsUsing(user, old)) {
        LibraryItem item;
        item.kind = LibraryKind::Part;
        item.part = partRenamed(user.parts.value(partName), old, name);
        QString error;
        const QString path = LibraryFolder::itemPath(userFolder, LIBRARY_PARTS_FOLDER, partName);
        if (!LibraryFile::write(path, item, error)) {
            alert(Alert::error(error));
            emit saved(name);
            return false;
        }
    }
    QFile::remove(LibraryFolder::itemPath(userFolder, libraryFolder(), old));
    showStatus(renamedMessage(old, name));
    emit renamed(old, name);
    emit saved(name);
    return true;
}

void LibraryTab::takeWritten(const LibraryTab &writer)
{
    takeTyping();
    if (!m_undoStack.isClean()
        && QMessageBox::question(this, editorTitle(),
                                 tr("%1 was saved from another tab. Open that one and drop the "
                                    "changes made here")
                                         .arg(m_name)
                                     + QLatin1Char('?'))
               != QMessageBox::Yes)
        return;
    setLibraryItem(writer.libraryItem());
    m_undoStack.clear();
    m_inUserLibrary = true;
    emit titleChanged();
}

bool LibraryTab::confirmClose()
{
    takeTyping();
    if (m_undoStack.isClean())
        return true;
    const QMessageBox::StandardButton answer =
        QMessageBox::question(this, editorTitle(), unsavedQuestion() + QLatin1Char('?'),
                              QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    return answer == QMessageBox::Discard || (answer == QMessageBox::Save && save());
}

} // namespace ppcb
