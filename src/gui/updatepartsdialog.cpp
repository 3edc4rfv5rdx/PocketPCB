#include "updatepartsdialog.h"

#include "format.h"
#include "language.h"

#include <QDialogButtonBox>
#include <QLabel>
#include <QListWidget>
#include <QVBoxLayout>

namespace ppcb {

namespace {

// The least width of the dialog, in pixels.
const int MIN_DIALOG_WIDTH = 520;
// Beside the name, whether a ticked line names a power symbol.
const int POWER_SYMBOL_ROLE = Qt::UserRole + 1;

} // namespace

UpdatePartsDialog::UpdatePartsDialog(const QList<PartDifference> &differences,
                                     const Library &library, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(title());

    QLabel *intro = new QLabel(tr("These parts of the project differ from the library") + QLatin1Char(':'),
                               this);
    intro->setWordWrap(true);
    m_list = new QListWidget(this);
    m_list->setObjectName(QStringLiteral("updatePartsList"));
    for (const PartDifference &difference : differences) {
        QListWidgetItem *item = new QListWidgetItem(
            displayName(difference, library) + QStringLiteral(": ") + differenceText(difference),
            m_list);
        item->setData(Qt::UserRole, difference.part);
        item->setData(POWER_SYMBOL_ROLE, difference.powerSymbol);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Checked);
    }

    QDialogButtonBox *buttons =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addWidget(intro);
    layout->addWidget(m_list, 1);
    layout->addWidget(buttons);
    resize(qMax(sizeHint().width(), MIN_DIALOG_WIDTH), sizeHint().height());
}

QString UpdatePartsDialog::title()
{
    return tr("Update parts from library");
}

QString UpdatePartsDialog::displayName(const PartDifference &difference,
                                       const Library &library)
{
    const QStringList languages = nameLanguages();
    if (difference.powerSymbol) {
        const Symbol *symbol = library.findSymbol(difference.part);
        return symbol != nullptr ? symbol->displayName(languages, difference.part)
                                 : difference.part;
    }
    const Part *part = library.findPart(difference.part);
    return part != nullptr ? part->displayName(languages, difference.part) : difference.part;
}

QString UpdatePartsDialog::differenceText(const PartDifference &difference)
{
    QStringList what;
    if (difference.fields)
        what.append(tr("part fields"));
    if (difference.drawing)
        what.append(symbolWord());
    if (difference.pins)
        what.append(tr("pins moved, wires stay where they are"));
    if (difference.footprints)
        what.append(footprintsWord());
    return what.join(QStringLiteral(", "));
}

QString UpdatePartsDialog::nothingToUpdate()
{
    return tr("Every part of the project is as in the library");
}

QStringList UpdatePartsDialog::chosen(bool powerSymbols) const
{
    QStringList names;
    for (int i = 0; i < m_list->count(); ++i) {
        const QListWidgetItem *item = m_list->item(i);
        if (item->checkState() == Qt::Checked
            && item->data(POWER_SYMBOL_ROLE).toBool() == powerSymbols)
            names.append(item->data(Qt::UserRole).toString());
    }
    return names;
}

QStringList UpdatePartsDialog::chosenParts() const
{
    return chosen(false);
}

QStringList UpdatePartsDialog::chosenPowerSymbols() const
{
    return chosen(true);
}

Design UpdatePartsDialog::updated(const Design &design, const Library &source,
                                  const QStringList &parts, const QStringList &powerSymbols)
{
    return withPowerSymbolsUpdated(withPartsUpdated(design, source, parts), source,
                                   powerSymbols);
}

} // namespace ppcb
