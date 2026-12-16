#pragma once

#include "alerts.h"
#include "objectid.h"
#include "schematic.h"

#include <QWidget>

class QLineEdit;
class QMenu;
class QTabBar;

namespace ppcb {

class Document;
class SheetEditor;

// The pages of the project as tabs over the canvas: the sheets, then the
// board, which stays last. A sheet is added with the "+" button beside the
// tabs or from the menu of a tab, renamed with a double click on its tab or
// from that menu, where its paper is chosen and it is deleted too (the same
// menu is View > Sheet for the sheet shown); dragging its tab moves it. Each
// of these is one step of the history.
//
// A tab knows its page by the sheet's id, not by its place, so that a tab
// dragged halfway still stands for its sheet.
//
// After the board's tab, while it is open, the tab of the board in three
// dimensions, with a button that closes it.
class SheetTabs : public QWidget
{
    Q_OBJECT

public:
    SheetTabs(Document *document, SheetEditor *editor, QWidget *parent = nullptr);

    // Fills 'menu', emptied first, with what can be done to page 'page': a
    // sheet is added after it, renamed, given its paper or deleted; for the
    // board or no page, a sheet is added at the end.
    void fillMenu(QMenu *menu, int page);

    // Brings the tabs in line with the sheets of the project.
    void updatePages();
    // Makes the tab of page 'page' (the sheets, then the board) the current
    // one, without pageChosen().
    void setCurrentPage(int page);
    // "3D": the name of the tab of the board in three dimensions, and of
    // the button that opens it.
    static QString board3dTitle();
    // Opens or closes the tab of the board in three dimensions, without a
    // signal.
    void setBoard3dOpen(bool open);
    // Makes that tab, when open, the current one, without board3dChosen().
    void setBoard3dCurrent();

signals:
    // A tab was chosen or clicked, or a sheet added: 'page' is to be shown.
    void pageChosen(int page);
    // The tab of the board in three dimensions was chosen or clicked, or
    // its button closing it.
    void board3dChosen();
    void board3dClosed();
    // fillMenu() fills 'menu' for a sheet and has come to what its paper
    // looks like: who listens adds the choice of its background there.
    void backgroundWanted(QMenu *menu);
    // What to tell the user (MainWindow::alert()).
    void alert(const ppcb::Alert &alert);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    // The page a tab stands for; -1 for a tab of a sheet that is gone and
    // for the tab of the board in three dimensions.
    int pageOfTab(int tab) const;
    bool isBoard3dTab(int tab) const;
    int tabOfPage(int page) const;
    // The place of the sheet 'id' among the sheets; -1 when it is gone.
    int sheetIndex(const ObjectId &id) const;

    void showMenu(const QPoint &pos);
    // Adds an empty sheet at 'index' among the sheets and shows it.
    void addSheet(int index);
    void deleteSheet(const ObjectId &id);
    void setPaper(const ObjectId &id, PaperSize paper);
    void setPortrait(const ObjectId &id, bool portrait);
    // A line over tab 'tab' for the sheet's name: Enter or a click elsewhere
    // keeps it, Esc drops it. An empty name gives the sheet back its number.
    void startRename(int tab);
    void finishRename(bool keep);
    // After a drag of a tab: the sheets take the order of their tabs, and
    // the board's tab goes back to the end.
    void applyTabOrder();
    // Ends what the sheet editor has in hand, such as a text being typed,
    // while the sheets are still where it began it.
    void settleEditor();
    // "<action> (<sheet>)": the name of a step.
    static QString stepName(const QString &action, const QString &sheet);
    // "Landscape" or "Portrait": in the menu and in the name of the step.
    static QString orientationName(bool portrait);

    Document *m_document;
    SheetEditor *m_editor;
    QTabBar *m_bar;
    bool m_board3dOpen = false;
    // The line of a sheet being renamed, and the sheet; null when none is.
    QLineEdit *m_renameEdit = nullptr;
    ObjectId m_renamedSheet;
};

} // namespace ppcb
