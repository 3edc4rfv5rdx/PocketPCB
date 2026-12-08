#pragma once

#include <QWidget>

class QAction;
class QPushButton;
class QTreeWidget;

namespace ppcb {

class Document;

// The versions of the project (projectVersions()), the newest first: the
// number, when it was made, the revision and what changed. Read again when
// the panel is shown, a project is opened or saved, and on refresh().
// "Restore this version", "Open a copy" and "Compare with current",
// buttons over the list and in the menu of a version, report the version
// chosen with restoreRequested(), openRequested() and compareRequested().
// Two versions chosen (with Ctrl) make the last "Compare the two", reported
// with compareTwoRequested().
class VersionsPanel : public QWidget
{
    Q_OBJECT

public:
    explicit VersionsPanel(Document *document, QWidget *parent = nullptr);

    // The panel's title.
    static QString versionsTitle();
    // Reads the versions again, while the panel is shown.
    void refresh();
    // The command that puts a version back, for its button and its box.
    static QString restoreTitle();
    // The command that opens a version in a window of its own, for reading.
    static QString openCopyTitle();
    // The command that lists how the project differs from a version.
    static QString compareTitle();
    // The command that lists how a later version differs from an earlier.
    static QString compareTwoTitle();

signals:
    void restoreRequested(int number, const QString &path);
    void openRequested(int number, const QString &path);
    void compareRequested(int number, const QString &path);
    // 'number' is earlier than 'laterNumber'.
    void compareTwoRequested(int number, const QString &path, int laterNumber,
                             const QString &laterPath);

protected:
    void showEvent(QShowEvent *event) override;

private:
    // The commands follow the versions chosen: only readable ones; Compare
    // with one or two, the others with one.
    void updateRestore();
    // The number and the archive of the version chosen; false unless one,
    // readable, is.
    bool chosenVersion(int &number, QString &path) const;
    // The numbers and the archives of the versions chosen, the earliest
    // first; an archive is empty for a version that cannot be read.
    QList<QPair<int, QString>> chosenVersions() const;

    Document *m_document;
    QTreeWidget *m_tree = nullptr;
    QAction *m_restoreAction = nullptr;
    QPushButton *m_restoreButton = nullptr;
    QAction *m_openAction = nullptr;
    QPushButton *m_openButton = nullptr;
    QAction *m_compareAction = nullptr;
    QPushButton *m_compareButton = nullptr;
};

} // namespace ppcb
