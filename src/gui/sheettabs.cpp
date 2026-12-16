#include "sheettabs.h"

#include "document.h"
#include "sheeteditor.h"

#include <QActionGroup>
#include <QEvent>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QSignalBlocker>
#include <QStyle>
#include <QTabBar>
#include <QTimer>
#include <QToolButton>

namespace ppcb {

namespace {

// The id a tab keeps; the tab of the board keeps the null id, and so does
// that of the board in three dimensions, which keeps this text besides.
ObjectId tabId(const QTabBar *bar, int tab)
{
    return ObjectId{bar->tabData(tab).toULongLong()};
}
const char BOARD_3D_TAB[] = "3d";

} // namespace

SheetTabs::SheetTabs(Document *document, SheetEditor *editor, QWidget *parent)
    : QWidget(parent)
    , m_document(document)
    , m_editor(editor)
{
    m_bar = new QTabBar(this);
    m_bar->setExpanding(false);
    m_bar->setDrawBase(false);
    m_bar->setMovable(true);
    m_bar->setContextMenuPolicy(Qt::CustomContextMenu);
    m_bar->installEventFilter(this);

    QToolButton *addButton = new QToolButton(this);
    addButton->setText(QStringLiteral("+"));
    addButton->setToolTip(tr("Add sheet"));
    addButton->setAutoRaise(true);

    QHBoxLayout *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_bar);
    layout->addWidget(addButton);
    layout->addStretch();

    connect(addButton, &QToolButton::clicked, this,
            [this] { addSheet(int(m_document->design().schematic.sheets.size())); });
    // 'currentChanged' covers the keyboard and a tab passing its place while
    // dragged; 'tabBarClicked' adds the click on the current tab, which
    // brings the project back from a library file.
    const auto choose = [this](int tab) {
        if (isBoard3dTab(tab)) {
            emit board3dChosen();
            return;
        }
        const int page = tab >= 0 ? pageOfTab(tab) : -1;
        if (page >= 0)
            emit pageChosen(page);
    };
    connect(m_bar, &QTabBar::currentChanged, this, choose);
    connect(m_bar, &QTabBar::tabBarClicked, this, choose);
    // A tab may take its new place while the button is still held, or after
    // it is let go; the order is taken once it is let go (see eventFilter()).
    connect(m_bar, &QTabBar::tabMoved, this, [this] {
        if (QGuiApplication::mouseButtons() == Qt::NoButton)
            applyTabOrder();
    });
    connect(m_bar, &QTabBar::tabBarDoubleClicked, this, &SheetTabs::startRename);
    connect(m_bar, &QTabBar::customContextMenuRequested, this, &SheetTabs::showMenu);
}

void SheetTabs::updatePages()
{
    const QList<Sheet> &sheets = m_document->design().schematic.sheets;
    const int count = int(sheets.size()) + 1 + (m_board3dOpen ? 1 : 0);
    // The tabs are relabelled in place, not made anew, so that a drag just
    // let go is not cut short.
    const QSignalBlocker blocker(m_bar);
    while (m_bar->count() > count)
        m_bar->removeTab(m_bar->count() - 1);
    while (m_bar->count() < count)
        m_bar->addTab(QString());
    for (int i = 0; i < sheets.size(); ++i) {
        m_bar->setTabText(i, SheetEditor::sheetName(sheets.at(i), i));
        m_bar->setTabData(i, QVariant::fromValue(sheets.at(i).id.value));
    }
    const int board = int(sheets.size());
    m_bar->setTabText(board, tr("Board"));
    m_bar->setTabData(board, QVariant::fromValue(ObjectId().value));
    if (m_board3dOpen) {
        m_bar->setTabText(board + 1, board3dTitle());
        m_bar->setTabData(board + 1, QString::fromLatin1(BOARD_3D_TAB));
    }
    // The button closing it is on its tab alone: a tab dragged takes its
    // button along.
    const auto side = QTabBar::ButtonPosition(
        m_bar->style()->styleHint(QStyle::SH_TabBar_CloseButtonPosition, nullptr, m_bar));
    for (int tab = 0; tab < m_bar->count(); ++tab) {
        QWidget *button = m_bar->tabButton(tab, side);
        if (isBoard3dTab(tab) && button == nullptr) {
            QToolButton *close = new QToolButton(m_bar);
            close->setText(QStringLiteral("×"));
            close->setToolTip(tr("Close"));
            close->setAutoRaise(true);
            // No taller than the text, so that the tabs keep their height.
            const int size = m_bar->fontMetrics().height();
            close->setFixedSize(size, size);
            connect(close, &QToolButton::clicked, this, &SheetTabs::board3dClosed);
            m_bar->setTabButton(tab, side, close);
        } else if (!isBoard3dTab(tab) && button != nullptr) {
            m_bar->setTabButton(tab, side, nullptr);
            button->deleteLater();
        }
    }
}

QString SheetTabs::board3dTitle()
{
    return tr("3D");
}

void SheetTabs::setBoard3dOpen(bool open)
{
    if (m_board3dOpen == open)
        return;
    m_board3dOpen = open;
    updatePages();
}

void SheetTabs::setBoard3dCurrent()
{
    for (int tab = 0; tab < m_bar->count(); ++tab) {
        if (isBoard3dTab(tab)) {
            const QSignalBlocker blocker(m_bar);
            m_bar->setCurrentIndex(tab);
            return;
        }
    }
}

bool SheetTabs::isBoard3dTab(int tab) const
{
    return tab >= 0 && tab < m_bar->count()
           && m_bar->tabData(tab).toString() == QLatin1String(BOARD_3D_TAB);
}

void SheetTabs::setCurrentPage(int page)
{
    const int tab = tabOfPage(page);
    if (tab < 0)
        return;
    const QSignalBlocker blocker(m_bar);
    m_bar->setCurrentIndex(tab);
}

bool SheetTabs::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_bar && event->type() == QEvent::MouseButtonRelease) {
        // Once the tab bar has dealt with the release.
        QTimer::singleShot(0, this, &SheetTabs::applyTabOrder);
    } else if (watched == m_renameEdit && event->type() == QEvent::ShortcutOverride) {
        // Esc and Enter belong to the line, not to the window's actions.
        const int key = static_cast<QKeyEvent *>(event)->key();
        if (key == Qt::Key_Escape || key == Qt::Key_Return || key == Qt::Key_Enter) {
            event->accept();
            return true;
        }
    } else if (watched == m_renameEdit && event->type() == QEvent::KeyPress
               && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
        finishRename(false);
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

int SheetTabs::pageOfTab(int tab) const
{
    if (tab < 0 || tab >= m_bar->count() || isBoard3dTab(tab))
        return -1;
    const ObjectId id = tabId(m_bar, tab);
    if (id.isNull())
        return int(m_document->design().schematic.sheets.size());
    return sheetIndex(id);
}

int SheetTabs::tabOfPage(int page) const
{
    const QList<Sheet> &sheets = m_document->design().schematic.sheets;
    if (page < 0 || page > sheets.size())
        return -1;
    const ObjectId id = page < sheets.size() ? sheets.at(page).id : ObjectId();
    for (int tab = 0; tab < m_bar->count(); ++tab) {
        if (tabId(m_bar, tab) == id && !isBoard3dTab(tab))
            return tab;
    }
    return -1;
}

int SheetTabs::sheetIndex(const ObjectId &id) const
{
    const QList<Sheet> &sheets = m_document->design().schematic.sheets;
    for (int i = 0; i < sheets.size(); ++i) {
        if (sheets.at(i).id == id)
            return i;
    }
    return -1;
}

void SheetTabs::showMenu(const QPoint &pos)
{
    QMenu menu(this);
    fillMenu(&menu, pageOfTab(m_bar->tabAt(pos)));
    menu.exec(m_bar->mapToGlobal(pos));
}

void SheetTabs::fillMenu(QMenu *menu, int page)
{
    // clear() leaves the submenus, children of the menu, behind.
    menu->clear();
    for (QMenu *submenu : menu->findChildren<QMenu *>(Qt::FindDirectChildrenOnly))
        submenu->deleteLater();
    const QList<Sheet> &sheets = m_document->design().schematic.sheets;
    const bool onSheet = page >= 0 && page < sheets.size();
    // Kept by id: a step may change the sheets before an item is chosen.
    const ObjectId id = onSheet ? sheets.at(page).id : ObjectId();

    // A new sheet goes after the sheet, else at the end.
    QAction *addAction = menu->addAction(tr("Add sheet"));
    connect(addAction, &QAction::triggered, this, [this, id] {
        const int index = sheetIndex(id);
        addSheet(index >= 0 ? index + 1 : int(m_document->design().schematic.sheets.size()));
    });
    if (!onSheet)
        return;

    QAction *renameAction = menu->addAction(tr("Rename sheet"));
    // Once the menu is gone, so that the line keeps the focus.
    connect(renameAction, &QAction::triggered, this, [this, id] {
        QTimer::singleShot(0, this, [this, id] { startRename(tabOfPage(sheetIndex(id))); });
    });
    QMenu *paperMenu = menu->addMenu(tr("Paper"));
    QActionGroup *paperGroup = new QActionGroup(paperMenu);
    for (const PaperSize paper : {PaperSize::A4, PaperSize::A3}) {
        QAction *action = paperMenu->addAction(paperSizeName(paper));
        action->setCheckable(true);
        action->setChecked(sheets.at(page).paper == paper);
        paperGroup->addAction(action);
        connect(action, &QAction::triggered, this, [this, id, paper] { setPaper(id, paper); });
    }
    paperMenu->addSeparator();
    QActionGroup *orientationGroup = new QActionGroup(paperMenu);
    for (const bool portrait : {false, true}) {
        QAction *action = paperMenu->addAction(orientationName(portrait));
        action->setCheckable(true);
        action->setChecked(sheets.at(page).portrait == portrait);
        orientationGroup->addAction(action);
        connect(action, &QAction::triggered, this,
                [this, id, portrait] { setPortrait(id, portrait); });
    }
    emit backgroundWanted(menu);
    menu->addSeparator();
    QAction *deleteAction = menu->addAction(tr("Delete sheet"));
    deleteAction->setEnabled(sheets.size() > 1);
    connect(deleteAction, &QAction::triggered, this, [this, id] { deleteSheet(id); });
}

void SheetTabs::addSheet(int index)
{
    settleEditor();
    Design design = m_document->design();
    QList<Sheet> &sheets = design.schematic.sheets;
    index = qBound(0, index, int(sheets.size()));
    Sheet sheet;
    sheet.id = newObjectId();
    sheets.insert(index, sheet);
    // No page: undone, the sheet is gone, and its place may be the board's.
    m_document->change(stepName(tr("Add sheet"), SheetEditor::sheetName(sheet, index)), design);
    emit pageChosen(index);
}

void SheetTabs::deleteSheet(const ObjectId &id)
{
    int index = sheetIndex(id);
    if (index < 0 || m_document->design().schematic.sheets.size() <= 1)
        return;
    const Sheet &sheet = m_document->design().schematic.sheets.at(index);
    const QString name = SheetEditor::sheetName(sheet, index);
    if (!isSheetEmpty(sheet)) {
        const QMessageBox::StandardButton answer = QMessageBox::question(
            this, tr("Delete sheet"),
            tr("Delete %1 with everything on it").arg(name) + QLatin1Char('?'));
        if (answer != QMessageBox::Yes)
            return;
    }
    settleEditor();
    index = sheetIndex(id);
    if (index < 0)
        return;
    Design design = m_document->design();
    design.schematic.sheets.removeAt(index);
    // No page: redone, the sheet is gone again.
    m_document->change(stepName(tr("Delete sheet"), name), design);
}

void SheetTabs::setPaper(const ObjectId &id, PaperSize paper)
{
    const int index = sheetIndex(id);
    if (index < 0)
        return;
    Design design = m_document->design();
    Sheet &sheet = design.schematic.sheets[index];
    if (sheet.paper == paper)
        return;
    sheet.paper = paper;
    m_document->change(stepName(tr("Paper") + QLatin1Char(' ') + paperSizeName(paper),
                                SheetEditor::sheetName(sheet, index)),
                       design, index);
}

void SheetTabs::setPortrait(const ObjectId &id, bool portrait)
{
    const int index = sheetIndex(id);
    if (index < 0)
        return;
    Design design = m_document->design();
    Sheet &sheet = design.schematic.sheets[index];
    if (sheet.portrait == portrait)
        return;
    sheet.portrait = portrait;
    m_document->change(stepName(orientationName(portrait), SheetEditor::sheetName(sheet, index)),
                       design, index);
}

QString SheetTabs::orientationName(bool portrait)
{
    return portrait ? tr("Portrait") : tr("Landscape");
}

void SheetTabs::startRename(int tab)
{
    const int page = pageOfTab(tab);
    const QList<Sheet> &sheets = m_document->design().schematic.sheets;
    if (page < 0 || page >= sheets.size())
        return;
    finishRename(true);
    m_renamedSheet = sheets.at(page).id;
    m_renameEdit = new QLineEdit(m_bar);
    m_renameEdit->setText(SheetEditor::sheetName(sheets.at(page), page));
    m_renameEdit->setGeometry(m_bar->tabRect(tab));
    m_renameEdit->installEventFilter(this);
    connect(m_renameEdit, &QLineEdit::editingFinished, this, [this] { finishRename(true); });
    m_renameEdit->show();
    m_renameEdit->selectAll();
    m_renameEdit->setFocus();
}

void SheetTabs::finishRename(bool keep)
{
    if (m_renameEdit == nullptr)
        return;
    // Cleared first: hiding the line ends its editing once more.
    QLineEdit *edit = m_renameEdit;
    m_renameEdit = nullptr;
    const QString text = edit->text().trimmed();
    edit->hide();
    edit->deleteLater();
    const int index = sheetIndex(m_renamedSheet);
    if (!keep || index < 0)
        return;
    Design design = m_document->design();
    Sheet &sheet = design.schematic.sheets[index];
    // The name shown, kept as it is, changes nothing; a sheet with no title
    // keeps having none.
    if (text == SheetEditor::sheetName(sheet, index))
        return;
    // Never the name of another sheet.
    Sheet renamed = sheet;
    renamed.title = text;
    const QString name = SheetEditor::sheetName(renamed, index);
    if (SheetEditor::sheetCalled(design.schematic.sheets, name, index) >= 0) {
        emit alert(Alert::error(SheetEditor::sheetNameTakenMessage(name)));
        return;
    }
    sheet.title = text;
    m_document->change(stepName(tr("Rename sheet"), SheetEditor::sheetName(sheet, index)),
                       design, index);
}

void SheetTabs::applyTabOrder()
{
    // The sheets in the order of their tabs, read before anything changes
    // the tabs again.
    QList<ObjectId> order;
    for (int tab = 0; tab < m_bar->count(); ++tab) {
        const ObjectId id = tabId(m_bar, tab);
        if (!id.isNull())
            order.append(id);
    }
    const ObjectId dragged = tabId(m_bar, m_bar->currentIndex());

    const QList<Sheet> &sheets = m_document->design().schematic.sheets;
    bool moved = false;
    for (int i = 0; i < order.size() && i < sheets.size(); ++i)
        moved = moved || order.at(i) != sheets.at(i).id;
    if (!moved || order.size() != sheets.size()) {
        // Only the tab of the board moved, or of the board in three
        // dimensions, or nothing did: they go back to the end.
        const bool board3d = isBoard3dTab(m_bar->currentIndex());
        const int page = pageOfTab(m_bar->currentIndex());
        updatePages();
        if (board3d)
            setBoard3dCurrent();
        else
            setCurrentPage(page);
        return;
    }

    settleEditor();
    Design design = m_document->design();
    QList<Sheet> ordered;
    for (const ObjectId &id : order) {
        const int index = sheetIndex(id);
        if (index < 0)
            return;
        ordered.append(design.schematic.sheets.at(index));
    }
    if (ordered.size() != design.schematic.sheets.size())
        return;
    design.schematic.sheets = ordered;
    const int index = int(order.indexOf(dragged));
    const QString name =
        index >= 0 ? SheetEditor::sheetName(ordered.at(index), index) : QString();
    // No page: undone or redone, the sheet shown stays shown.
    m_document->change(stepName(tr("Move sheet"), name), design);
}

void SheetTabs::settleEditor()
{
    m_editor->setSheet(m_editor->sheet());
}

QString SheetTabs::stepName(const QString &action, const QString &sheet)
{
    if (sheet.isEmpty())
        return action;
    return action + QStringLiteral(" (") + sheet + QLatin1Char(')');
}

} // namespace ppcb
