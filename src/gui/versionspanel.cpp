#include "versionspanel.h"

#include "document.h"
#include "paint.h"
#include "projectversions.h"

#include <QDir>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QAction>
#include <QLocale>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace ppcb {

namespace {

enum Column { NumberColumn, MadeColumn, RevisionColumn, DescriptionColumn, ColumnCount };
// Where an item keeps its archive; empty for one that cannot be read.
const int PATH_ROLE = Qt::UserRole;

} // namespace

VersionsPanel::VersionsPanel(Document *document, QWidget *parent)
    : QWidget(parent)
    , m_document(document)
{
    m_tree = new QTreeWidget(this);
    m_tree->setObjectName(QStringLiteral("versionsTree"));
    m_tree->setColumnCount(ColumnCount);
    m_tree->setHeaderLabels({tr("Number"), tr("Date"), revisionWord(), tr("Description")});
    m_tree->setRootIsDecorated(false);
    // Two may be chosen, to compare them.
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_tree->header()->setStretchLastSection(true);
    m_tree->setContextMenuPolicy(Qt::ActionsContextMenu);
    m_restoreAction = new QAction(restoreTitle() + QStringLiteral("…"), this);
    m_openAction = new QAction(openCopyTitle(), this);
    m_compareAction = new QAction(compareTitle(), this);
    m_tree->addActions({m_restoreAction, m_openAction, m_compareAction});
    m_restoreButton = new QPushButton(restoreTitle() + QStringLiteral("…"), this);
    m_restoreButton->setObjectName(QStringLiteral("restoreVersionButton"));
    m_openButton = new QPushButton(openCopyTitle(), this);
    m_openButton->setObjectName(QStringLiteral("openVersionCopyButton"));
    m_compareButton = new QPushButton(compareTitle(), this);
    m_compareButton->setObjectName(QStringLiteral("compareVersionButton"));
    m_compareButton->setToolTip(
        tr("Choose two versions with Ctrl to compare them with each other"));

    QHBoxLayout *buttons = new QHBoxLayout;
    buttons->addWidget(m_restoreButton);
    buttons->addWidget(m_openButton);
    buttons->addWidget(m_compareButton);
    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addLayout(buttons);
    layout->addWidget(m_tree);

    const auto restore = [this] {
        int number = 0;
        QString path;
        if (chosenVersion(number, path))
            emit restoreRequested(number, path);
    };
    const auto open = [this] {
        int number = 0;
        QString path;
        if (chosenVersion(number, path))
            emit openRequested(number, path);
    };
    const auto compare = [this] {
        const QList<QPair<int, QString>> chosen = chosenVersions();
        for (const QPair<int, QString> &version : chosen) {
            if (version.second.isEmpty())
                return;
        }
        if (chosen.size() == 1)
            emit compareRequested(chosen.first().first, chosen.first().second);
        else if (chosen.size() == 2)
            emit compareTwoRequested(chosen.first().first, chosen.first().second,
                                     chosen.last().first, chosen.last().second);
    };
    connect(m_tree, &QTreeWidget::itemSelectionChanged, this, &VersionsPanel::updateRestore);
    connect(m_restoreAction, &QAction::triggered, this, restore);
    connect(m_restoreButton, &QPushButton::clicked, this, restore);
    connect(m_openAction, &QAction::triggered, this, open);
    connect(m_openButton, &QPushButton::clicked, this, open);
    connect(m_compareAction, &QAction::triggered, this, compare);
    connect(m_compareButton, &QPushButton::clicked, this, compare);
    // A double click opens the copy.
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, open);
    updateRestore();

    connect(m_document, &Document::designReset, this, &VersionsPanel::refresh);
    // Saving may have put the project in another folder.
    connect(m_document, &Document::modifiedChanged, this, &VersionsPanel::refresh);
}

QString VersionsPanel::versionsTitle()
{
    return tr("Versions");
}

QString VersionsPanel::restoreTitle()
{
    return tr("Restore this version");
}

QString VersionsPanel::openCopyTitle()
{
    return tr("Open a copy");
}

QString VersionsPanel::compareTitle()
{
    return tr("Compare with current");
}

QString VersionsPanel::compareTwoTitle()
{
    return tr("Compare the two");
}

QList<QPair<int, QString>> VersionsPanel::chosenVersions() const
{
    QList<QPair<int, QString>> result;
    for (const QTreeWidgetItem *item : m_tree->selectedItems())
        result.append(qMakePair(item->text(NumberColumn).toInt(),
                                item->data(NumberColumn, PATH_ROLE).toString()));
    std::sort(result.begin(), result.end(),
              [](const auto &a, const auto &b) { return a.first < b.first; });
    return result;
}

bool VersionsPanel::chosenVersion(int &number, QString &path) const
{
    const QList<QPair<int, QString>> chosen = chosenVersions();
    if (chosen.size() != 1)
        return false;
    number = chosen.first().first;
    path = chosen.first().second;
    return !path.isEmpty();
}

void VersionsPanel::updateRestore()
{
    int number = 0;
    QString path;
    const bool one = chosenVersion(number, path);
    const QList<QPair<int, QString>> chosen = chosenVersions();
    const bool two = chosen.size() == 2 && !chosen.first().second.isEmpty()
                     && !chosen.last().second.isEmpty();
    for (QAction *action : {m_restoreAction, m_openAction})
        action->setEnabled(one);
    for (QPushButton *button : {m_restoreButton, m_openButton})
        button->setEnabled(one);
    const QString compare = two ? compareTwoTitle() : compareTitle();
    m_compareAction->setText(compare);
    m_compareAction->setEnabled(one || two);
    m_compareButton->setText(compare);
    m_compareButton->setEnabled(one || two);
}

void VersionsPanel::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    refresh();
}

void VersionsPanel::refresh()
{
    if (!isVisible())
        return;
    m_tree->clear();
    if (m_document->projectPath().isEmpty())
        return;
    const QLocale locale;
    for (const ProjectVersion &version : projectVersions(m_document->projectPath())) {
        auto *item = new QTreeWidgetItem(m_tree);
        item->setText(NumberColumn, QString::number(version.number));
        item->setTextAlignment(NumberColumn, Qt::AlignRight | Qt::AlignVCenter);
        if (!version.readable) {
            item->setText(DescriptionColumn, tr("Cannot be read"));
            item->setForeground(DescriptionColumn, Qt::red);
        } else {
            item->setText(MadeColumn, locale.toString(version.made, QLocale::ShortFormat));
            item->setText(RevisionColumn, version.revision);
            item->setText(DescriptionColumn, version.description);
            item->setData(NumberColumn, PATH_ROLE, version.path);
        }
        item->setToolTip(DescriptionColumn, QDir::toNativeSeparators(version.path));
    }
    for (int column = 0; column + 1 < ColumnCount; ++column)
        m_tree->resizeColumnToContents(column);
    updateRestore();
}

} // namespace ppcb
