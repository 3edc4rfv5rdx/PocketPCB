#pragma once

#include "sheetedit.h"

#include <QDialog>

class QListWidget;

namespace ppcb {

// The parts and power symbols of the project that the library has
// otherwise, each with what differs and a box to tick for it to be
// updated; all ticked at first.
class UpdatePartsDialog : public QDialog
{
    Q_OBJECT

public:
    // 'library' gives the names the parts are shown by.
    UpdatePartsDialog(const QList<PartDifference> &differences, const Library &library,
                      QWidget *parent = nullptr);

    // The name of the dialog, of its command and of the step it makes.
    static QString title();
    // The name 'difference' is shown by, from 'library'.
    static QString displayName(const PartDifference &difference, const Library &library);
    // What differs in 'difference', as a list of words.
    static QString differenceText(const PartDifference &difference);
    // 'design' with 'parts' and the symbols 'powerSymbols' taken from
    // 'source' (withPartsUpdated(), withPowerSymbolsUpdated()).
    static Design updated(const Design &design, const Library &source, const QStringList &parts,
                          const QStringList &powerSymbols);
    // Said instead of the dialog when no part differs.
    static QString nothingToUpdate();

    // The library names of the parts ticked, and of the power symbols.
    QStringList chosenParts() const;
    QStringList chosenPowerSymbols() const;

private:
    QStringList chosen(bool powerSymbols) const;

    QListWidget *m_list = nullptr;
};

} // namespace ppcb
