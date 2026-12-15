#include "ercpanel.h"

#include "document.h"
#include "format.h"
#include "longtexttips.h"
#include "paint.h"
#include "rulescheck.h"
#include "sheeteditor.h"

#include <QHeaderView>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace ppcb {

namespace {

// Where an item keeps the index of its problem; a group has none.
const int PROBLEM_ROLE = Qt::UserRole;

} // namespace

ErcPanel::ErcPanel(Document *document, SheetEditor *editor, QWidget *parent)
    : QWidget(parent)
    , m_document(document)
    , m_editor(editor)
{
    m_check = new RulesCheck(
        document, [this] { return isVisible() && m_editor->sheet() >= 0; },
        [this] { m_editor->findProblems(); }, this);
    QPushButton *checkButton = new QPushButton(checkButtonText(), this);
    checkButton->setObjectName(QStringLiteral("ercCheckButton"));
    m_tree = new QTreeWidget(this);
    m_tree->setObjectName(QStringLiteral("ercTree"));
    // A problem cut short to fit is told whole in a tip.
    m_tree->setItemDelegate(new LongTextTipDelegate(m_tree));
    m_tree->setColumnCount(1);
    m_tree->header()->hide();
    m_tree->setSelectionMode(QAbstractItemView::SingleSelection);

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addWidget(checkButton);
    layout->addWidget(m_tree);

    connect(m_tree, &QTreeWidget::itemSelectionChanged, this, &ErcPanel::itemChosen);
    // A click on the problem chosen shows it again.
    connect(m_tree, &QTreeWidget::itemClicked, this, &ErcPanel::itemChosen);
    connect(checkButton, &QPushButton::clicked, m_check, &RulesCheck::check);
    connect(m_editor, &SheetEditor::problemsChanged, this, &ErcPanel::refresh);
    connect(m_check, &RulesCheck::waitingChanged, this, &ErcPanel::refresh);
    connect(m_editor, &SheetEditor::changed, this, &ErcPanel::followSelection);
    // A sheet shown, or the board.
    connect(m_editor, &SheetEditor::changed, m_check, &RulesCheck::poke);
    refresh();
}

void ErcPanel::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    m_check->poke();
}

QString ErcPanel::ercTitle()
{
    return tr("ERC");
}

QString ErcPanel::problemText(const ErcProblem &problem)
{
    switch (problem.kind) {
    case ErcKind::EmptyValue:
        return tr("%1 has no value").arg(problem.subject);
    case ErcKind::EmptyDesignator:
        return tr("Part %1 has no designator").arg(problem.subject);
    case ErcKind::DuplicateDesignator:
        return tr("Designator %1 repeats").arg(problem.subject);
    case ErcKind::LinkDesignator:
        return tr("Designator %1 is also a wire link on the board").arg(problem.subject);
    case ErcKind::MissingUnit:
        return tr("Unit %1 is not placed").arg(problem.subject) + QStringLiteral(": ")
               + tr("tie its unused inputs");
    case ErcKind::MissingPowerUnit:
        return tr("Power unit %1 is not placed").arg(problem.subject);
    case ErcKind::UnconnectedPin:
        return tr("Pin %1 is not connected").arg(problem.subject);
    case ErcKind::UnlabelledBusWire: {
        const QString text = tr("Wire enters a bus with no label");
        return problem.subject.isEmpty() ? text : text + QStringLiteral(": ") + problem.subject;
    }
    case ErcKind::OffBoardPinWithoutConnector:
        return tr("Off-board pin %1 is wired to no connector or wire pad").arg(problem.subject);
    case ErcKind::MisplacedNoConnect:
        return problem.subject.isEmpty()
                   ? tr("No-connect mark on no pin")
                   : tr("No-connect mark on connected pin %1").arg(problem.subject);
    case ErcKind::LooseLabel:
        return tr("Label %1 joins nothing").arg(problem.subject);
    case ErcKind::LooseWireEnd:
        return tr("Wire end joins nothing");
    case ErcKind::OverlappingWires:
        return tr("Wires lie on top of each other");
    case ErcKind::WireAlongPin:
        return tr("Wire lies along pin %1").arg(problem.subject);
    case ErcKind::WireLoop:
        return tr("Wires make a loop");
    case ErcKind::ShortedComponent:
        return tr("%1 is shorted").arg(problem.subject);
    case ErcKind::TwoNames:
        return tr("Net has two names") + QStringLiteral(": ") + problem.subject;
    case ErcKind::LostTableName:
        return tr("Net name %1 has no pins left").arg(problem.subject);
    case ErcKind::SplitPinGroup:
        return tr("Pins given class %1 are on different nets").arg(problem.subject);
    case ErcKind::NameOfAnotherNet:
        return tr("Name %1 belongs to another net").arg(problem.subject);
    case ErcKind::JoinedOutputs:
        return tr("Outputs joined together") + QStringLiteral(": ") + problem.subject;
    case ErcKind::PowerPinOnOutput:
        return tr("Supply pin joined to an output") + QStringLiteral(": ") + problem.subject;
    case ErcKind::UnpoweredPowerPin:
        return tr("No power symbol or power output on supply pin") + QStringLiteral(": ")
               + problem.subject;
    case ErcKind::UndrivenInputs:
        return tr("Nothing drives input") + QStringLiteral(": ") + problem.subject;
    case ErcKind::ConnectedUnusedPin:
        return tr("Not connected pin %1 is wired").arg(problem.subject);
    }
    return QString();
}

void ErcPanel::refresh()
{
    const QSignalBlocker blocker(m_tree);
    m_tree->clear();
    m_problems = m_editor->problems();
    if (m_check->waiting() || m_problems.isEmpty()) {
        QTreeWidgetItem *item = new QTreeWidgetItem(
            m_tree, {m_check->waiting() ? notCheckedMessage() : noProblemsMessage()});
        item->setFlags(Qt::NoItemFlags);
        return;
    }
    const QList<Sheet> &sheets = m_document->design().schematic.sheets;
    // The problems come sheet by sheet, the project's own last.
    QTreeWidgetItem *group = nullptr;
    int groupSheet = -2;
    for (int i = 0; i < m_problems.size(); ++i) {
        const ErcProblem &problem = m_problems.at(i);
        if (group == nullptr || problem.sheet != groupSheet) {
            groupSheet = problem.sheet;
            const QString title = problem.sheet >= 0 && problem.sheet < sheets.size()
                                      ? SheetEditor::sheetName(sheets.at(problem.sheet),
                                                               problem.sheet)
                                      : tr("Whole project");
            group = new QTreeWidgetItem(m_tree, {title});
            group->setFlags(Qt::ItemIsEnabled);
            group->setExpanded(true);
        }
        QTreeWidgetItem *item = new QTreeWidgetItem(group, {problemText(problem)});
        item->setData(0, PROBLEM_ROLE, i);
        item->setForeground(0, ercIsError(problem.kind) ? paintcolor::error()
                                                        : paintcolor::warning());
    }
}

void ErcPanel::itemChosen()
{
    const QList<QTreeWidgetItem *> chosen = m_tree->selectedItems();
    if (chosen.isEmpty())
        return;
    const QVariant index = chosen.first()->data(0, PROBLEM_ROLE);
    if (!index.isValid())
        return;
    const ErcProblem &problem = m_problems.at(index.toInt());
    if (problem.sheet < 0)
        return;
    m_showing = true;
    emit problemChosen(problem);
    m_showing = false;
}

void ErcPanel::followSelection()
{
    if (m_showing)
        return;
    const QSet<ObjectId> &selection = m_editor->selection();
    const int sheet = m_editor->sheet();
    const auto fits = [&](const QTreeWidgetItem *item) {
        const QVariant index = item->data(0, PROBLEM_ROLE);
        if (!index.isValid())
            return false;
        const ErcProblem &problem = m_problems.at(index.toInt());
        return problem.sheet == sheet && selection.contains(problem.object);
    };
    const QList<QTreeWidgetItem *> chosen = m_tree->selectedItems();
    if (!chosen.isEmpty() && fits(chosen.first()))
        return;
    const QSignalBlocker blocker(m_tree);
    m_tree->clearSelection();
    for (int g = 0; g < m_tree->topLevelItemCount(); ++g) {
        QTreeWidgetItem *group = m_tree->topLevelItem(g);
        for (int i = 0; i < group->childCount(); ++i) {
            if (fits(group->child(i))) {
                group->child(i)->setSelected(true);
                m_tree->scrollToItem(group->child(i));
                return;
            }
        }
    }
}

} // namespace ppcb
