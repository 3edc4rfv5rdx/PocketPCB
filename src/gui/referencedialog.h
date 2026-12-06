#pragma once

#include <QDialog>
#include <QList>

class QComboBox;
class QLabel;
class QLineEdit;
class QRadioButton;

namespace ppcb {

class BandsPicture;

// The reference of part markings, a window beside the main one: a resistor's
// value, its colour bands and its SMD codes, each worked out from whichever
// is edited, and a capacitor's code and value the same way.
class ReferenceDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ReferenceDialog(QWidget *parent = nullptr);

    // Its name, for its window and the menu.
    static QString title();

private:
    // What of the resistor was edited: the rest is worked out from it; all
    // of it for None.
    enum class Source { None, Value, Bands, Smd, Eia96 };

    void showResistor(double ohms, Source source);
    // The digit bands in use: 2 or 3.
    int digitBands() const;
    void bandsEdited();
    void bandsCountChanged();
    void capacitorCodeEdited();
    void capacitorValueEdited();
    // 'edit' marked as holding what cannot be read, or not.
    static void markUnreadable(QLineEdit *edit, bool unreadable);

    QLineEdit *m_value = nullptr;
    QRadioButton *m_fourBands = nullptr;
    QRadioButton *m_fiveBands = nullptr;
    BandsPicture *m_picture = nullptr;
    QList<QComboBox *> m_digits;
    QComboBox *m_multiplier = nullptr;
    QComboBox *m_tolerance = nullptr;
    QLabel *m_noBands = nullptr;
    QLineEdit *m_smd = nullptr;
    QLineEdit *m_eia96 = nullptr;
    QLineEdit *m_capacitorCode = nullptr;
    QLineEdit *m_capacitorValue = nullptr;
    QLabel *m_capacitorTolerance = nullptr;
    // The value of the resistor shown, in ohms.
    double m_ohms = 0;
    // Set while fields are filled in, so that filling them is no edit.
    bool m_filling = false;
};

} // namespace ppcb
