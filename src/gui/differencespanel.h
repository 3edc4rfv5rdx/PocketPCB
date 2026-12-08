#pragma once

#include "versiondiff.h"

#include <QWidget>

class QLabel;
class QTreeWidget;

namespace ppcb {

class Document;

// How the project differs from a version of it (designDifferences()): the
// parts, the connections and the board, each under its own heading. Found
// again after every change while the panel is shown, until another project
// is opened. Choosing one reports it with differenceChosen(). Or how a later
// version differs from an earlier one: then nothing is reported, as what
// the list is about is not in the project.
class DifferencesPanel : public QWidget
{
    Q_OBJECT

public:
    explicit DifferencesPanel(Document *document, QWidget *parent = nullptr);

    // The panel's title.
    static QString differencesTitle();
    // Compares the project with version 'number', 'design' as read from it.
    void setVersion(int number, const Design &design);
    // Compares version 'laterNumber', 'later', with version 'number',
    // 'design', as read from them.
    void setVersions(int number, const Design &design, int laterNumber, const Design &later);
    // "R1: value 1k → 2k2": a difference as the list shows it.
    static QString differenceText(const DesignDifference &difference);

signals:
    void differenceChosen(const DesignDifference &difference);

protected:
    // Shown: the list is found again when the project changed meanwhile.
    void showEvent(QShowEvent *event) override;

private:
    void refresh();
    void itemChosen();

    Document *m_document;
    QLabel *m_heading = nullptr;
    QTreeWidget *m_tree = nullptr;
    // The version compared with; none until one is, and after another
    // project is opened.
    bool m_hasVersion = false;
    int m_number = 0;
    Design m_version;
    // The later version, when two are compared; else the project is.
    bool m_hasLater = false;
    int m_laterNumber = 0;
    Design m_later;
    // The project changed while the panel was hidden.
    bool m_stale = false;
    // The differences shown, by the index kept in each item.
    QList<DesignDifference> m_differences;
};

} // namespace ppcb
