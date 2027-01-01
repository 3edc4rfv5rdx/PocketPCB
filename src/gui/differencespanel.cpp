#include "differencespanel.h"

#include "boardeditor.h"
#include "document.h"
#include "format.h"
#include "longtexttips.h"
#include "updateboarddialog.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QSignalBlocker>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace ppcb {

namespace {

// Where an item keeps the index of its difference; a heading has none.
const int DIFFERENCE_ROLE = Qt::UserRole;
// Where a heading keeps its group.
const int GROUP_ROLE = Qt::UserRole + 1;

const DifferenceGroup GROUPS[] = {DifferenceGroup::Parts, DifferenceGroup::Connections,
                                  DifferenceGroup::Board};

} // namespace

DifferencesPanel::DifferencesPanel(Document *document, QWidget *parent)
    : QWidget(parent)
    , m_document(document)
{
    m_heading = new QLabel(this);
    m_heading->setObjectName(QStringLiteral("differencesHeading"));
    m_heading->setWordWrap(true);
    m_tree = new QTreeWidget(this);
    m_tree->setObjectName(QStringLiteral("differencesTree"));
    // A difference cut short to fit is told whole in a tip.
    m_tree->setItemDelegate(new LongTextTipDelegate(m_tree));
    m_tree->setColumnCount(1);
    m_tree->header()->hide();
    m_tree->setSelectionMode(QAbstractItemView::SingleSelection);

    QToolButton *expandButton = new QToolButton(this);
    expandButton->setObjectName(QStringLiteral("differencesExpandAll"));
    expandButton->setText(QStringLiteral("⊞"));
    expandButton->setToolTip(expandAllText());
    QToolButton *collapseButton = new QToolButton(this);
    collapseButton->setObjectName(QStringLiteral("differencesCollapseAll"));
    collapseButton->setText(QStringLiteral("⊟"));
    collapseButton->setToolTip(collapseAllText());

    QHBoxLayout *headingRow = new QHBoxLayout;
    headingRow->addWidget(m_heading, 1);
    headingRow->addWidget(expandButton);
    headingRow->addWidget(collapseButton);
    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addLayout(headingRow);
    layout->addWidget(m_tree);

    connect(expandButton, &QToolButton::clicked, m_tree, &QTreeWidget::expandAll);
    connect(collapseButton, &QToolButton::clicked, m_tree, &QTreeWidget::collapseAll);

    connect(m_tree, &QTreeWidget::itemSelectionChanged, this, &DifferencesPanel::itemChosen);
    // A click on the difference chosen shows it again.
    connect(m_tree, &QTreeWidget::itemClicked, this, &DifferencesPanel::itemChosen);
    // Another project: its versions are not this one's.
    connect(m_document, &Document::designReset, this, [this] {
        m_hasVersion = false;
        m_version = Design();
        m_hasLater = false;
        m_later = Design();
    });
    connect(m_document, &Document::designChanged, this, [this] {
        // Two versions do not change; after designReset() there are none.
        if (m_hasLater)
            return;
        if (isVisible())
            refresh();
        else
            m_stale = true;
    });
    refresh();
}

QString DifferencesPanel::differencesTitle()
{
    return tr("Differences");
}

void DifferencesPanel::setVersion(int number, const Design &design)
{
    m_hasVersion = true;
    m_number = number;
    m_version = design;
    m_hasLater = false;
    m_later = Design();
    // Another comparison opens every heading.
    m_tree->clear();
    refresh();
}

void DifferencesPanel::setVersions(int number, const Design &design, int laterNumber,
                                   const Design &later)
{
    m_hasVersion = true;
    m_number = number;
    m_version = design;
    m_hasLater = true;
    m_laterNumber = laterNumber;
    m_later = later;
    m_tree->clear();
    refresh();
}

void DifferencesPanel::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (m_stale)
        refresh();
}

QString DifferencesPanel::differenceText(const DesignDifference &difference)
{
    const QString arrow = QStringLiteral(" → ");
    const QString count = QStringLiteral(": ") + QString::number(difference.count);
    // A change of a part told as updating the board tells it.
    const auto partChange = [&difference](BoardChangeKind kind) {
        return UpdateBoardDialog::changeText(
            BoardChange{kind, difference.name, difference.before, difference.after});
    };
    const auto netName = [](const QString &name) { return name.isEmpty() ? tr("no net") : name; };
    switch (difference.kind) {
    case DifferenceKind::PartAdded:
        return tr("%1 added").arg(difference.name);
    case DifferenceKind::PartRemoved:
        return tr("%1 removed").arg(difference.name);
    case DifferenceKind::PartRenamed:
        return partChange(BoardChangeKind::Designator);
    case DifferenceKind::PartValue:
        return partChange(BoardChangeKind::Value);
    case DifferenceKind::PartFootprint:
        return partChange(BoardChangeKind::Footprint);
    case DifferenceKind::PinMoved:
        return difference.name + QStringLiteral(": ") + netName(difference.before) + arrow
               + netName(difference.after);
    case DifferenceKind::NetAdded:
        return tr("Net %1 added").arg(difference.name) + QStringLiteral(": ") + difference.pins;
    case DifferenceKind::NetRemoved:
        return tr("Net %1 removed").arg(difference.name) + QStringLiteral(": ")
               + difference.pins;
    case DifferenceKind::NetRenamed:
        return tr("Net %1 renamed %2").arg(difference.before, difference.after);
    case DifferenceKind::PlacementAdded:
        return tr("%1 put on the board").arg(difference.name);
    case DifferenceKind::PlacementRemoved:
        return tr("%1 taken off the board").arg(difference.name);
    case DifferenceKind::PlacementMoved:
        return tr("%1 moved").arg(difference.name);
    case DifferenceKind::PlacementTurned:
        return tr("%1 turned").arg(difference.name);
    case DifferenceKind::PlacementFlipped:
        return tr("%1 moved to the other side").arg(difference.name) + QStringLiteral(": ")
               + BoardEditor::sideName(difference.side);
    case DifferenceKind::PlacementMirrored:
        return tr("%1 body mirrored").arg(difference.name);
    case DifferenceKind::TracksAdded:
        return tr("Tracks laid") + count;
    case DifferenceKind::TracksRemoved:
        return tr("Tracks taken up") + count;
    case DifferenceKind::ViasAdded:
        return tr("Vias added") + count;
    case DifferenceKind::ViasRemoved:
        return tr("Vias removed") + count;
    case DifferenceKind::LinksAdded:
        return tr("Wire links added") + count;
    case DifferenceKind::LinksRemoved:
        return tr("Wire links removed") + count;
    case DifferenceKind::HolesAdded:
        return tr("Mounting holes added") + count;
    case DifferenceKind::HolesRemoved:
        return tr("Mounting holes removed") + count;
    case DifferenceKind::HolesChanged:
        return tr("Mounting holes changed") + count;
    case DifferenceKind::ZonesAdded:
        return (difference.zone == ZoneKind::Copper    ? tr("Copper areas added")
                : difference.zone == ZoneKind::KeepOut ? tr("Keep-out areas added")
                                                       : tr("Slots added"))
               + count;
    case DifferenceKind::ZonesRemoved:
        return (difference.zone == ZoneKind::Copper    ? tr("Copper areas removed")
                : difference.zone == ZoneKind::KeepOut ? tr("Keep-out areas removed")
                                                       : tr("Slots removed"))
               + count;
    case DifferenceKind::ZonesChanged:
        return (difference.zone == ZoneKind::Copper    ? tr("Copper areas changed")
                : difference.zone == ZoneKind::KeepOut ? tr("Keep-out areas changed")
                                                       : tr("Slots changed"))
               + count;
    case DifferenceKind::OutlineChanged:
        return tr("Board outline changed");
    }
    return QString();
}

void DifferencesPanel::refresh()
{
    m_stale = false;
    const QSignalBlocker blocker(m_tree);
    // A heading closed stays closed when the list is found again.
    QSet<int> closed;
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        const QTreeWidgetItem *heading = m_tree->topLevelItem(i);
        const QVariant group = heading->data(0, GROUP_ROLE);
        if (group.isValid() && !heading->isExpanded())
            closed.insert(group.toInt());
    }
    m_tree->clear();
    m_differences.clear();
    if (!m_hasVersion) {
        m_heading->setText(tr("Choose a version in Versions to compare the project with"));
        return;
    }
    if (m_hasLater) {
        m_heading->setText(tr("Version %1 and version %2").arg(m_number).arg(m_laterNumber)
                           + QLatin1Char(':'));
        m_differences = designDifferences(m_version, m_later);
    } else {
        m_heading->setText(tr("Version %1 and the project now").arg(m_number)
                           + QLatin1Char(':'));
        m_differences = designDifferences(m_version, m_document->design());
    }
    if (m_differences.isEmpty()) {
        QTreeWidgetItem *item = new QTreeWidgetItem(m_tree, {tr("No differences")});
        item->setFlags(Qt::NoItemFlags);
        return;
    }
    for (const DifferenceGroup group : GROUPS) {
        QTreeWidgetItem *heading = nullptr;
        for (int i = 0; i < m_differences.size(); ++i) {
            const DesignDifference &difference = m_differences.at(i);
            if (differenceGroup(difference.kind) != group)
                continue;
            if (heading == nullptr) {
                const QString title = group == DifferenceGroup::Parts ? tr("Parts")
                                      : group == DifferenceGroup::Connections
                                          ? tr("Connections")
                                          : tr("Board");
                heading = new QTreeWidgetItem(m_tree, {title});
                heading->setFlags(Qt::ItemIsEnabled);
                heading->setData(0, GROUP_ROLE, int(group));
                heading->setExpanded(!closed.contains(int(group)));
            }
            QTreeWidgetItem *item = new QTreeWidgetItem(heading, {differenceText(difference)});
            item->setData(0, DIFFERENCE_ROLE, i);
        }
    }
}

void DifferencesPanel::itemChosen()
{
    const QList<QTreeWidgetItem *> chosen = m_tree->selectedItems();
    if (chosen.isEmpty())
        return;
    const QVariant index = chosen.first()->data(0, DIFFERENCE_ROLE);
    // What two versions differ in is not in the project to choose.
    if (index.isValid() && !m_hasLater)
        emit differenceChosen(m_differences.at(index.toInt()));
}

} // namespace ppcb
