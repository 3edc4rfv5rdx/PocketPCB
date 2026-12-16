#pragma once

#include "reference.h"
#include "smdreference.h"

#include <QDialog>
#include <QList>
#include <QRectF>
#include <QSize>

class QLabel;
class QPainter;
class QLineEdit;
class QRadioButton;
class QTabWidget;
class QTreeWidget;

namespace ppcb {

class BandsPicture;

// What the tolerance band 'colour' gives: ±5%; empty for a colour that is
// none.
QString toleranceText(int colour);
// Paints a resistor lying across 'rect', its leads out to its sides and
// 'bands' round its body (bandSpans(), the last the tolerance one), grey
// for a band of -1.
void paintResistor(QPainter &painter, const QRectF &rect, const QList<int> &bands);
// Where paintResistor() paints the body of a resistor in 'rect', and its
// 'count' bands.
QRectF resistorBodyRect(const QRectF &rect);
QList<QRectF> resistorBandRects(const QRectF &rect, int count);

// The reference of part markings, a window beside the main one: a resistor's
// value, its colour bands and its SMD codes, each worked out from whichever
// is edited, the bands read as an inductor's too, and a capacitor's and an
// SMD inductor's code and value the same way, on its first page; the packages
// of SMD parts and the codes small ones are marked with on two more.
class ReferenceDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ReferenceDialog(QWidget *parent = nullptr);

    // Its name, for its window and the menu.
    static QString title();
    // The names of the band colours (BAND_COLOURS), black first.
    static QStringList colourNames();

private:
    QWidget *codesPage();
    QWidget *packagesPage();
    QWidget *markingsPage();
    // The markings the text of the search field may stand for.
    void showMarkings();
    // The window large enough for the tables of the page chosen, and as it
    // was on the first page again.
    void fitPage(int page);
    static QString kindName(SmdKind kind);
    static QString useName(SmdUse use);
    // How the plus, the cathode or pin 1 is marked on such a part; empty for
    // one that goes either way round.
    static QString markText(SmdUse use);
    static QString solderingName(SmdSoldering soldering);

    // What of the resistor was edited: the rest is worked out from it; all
    // of it for None.
    enum class Source { None, Value, Bands, Smd, Eia96 };

    // The bands of 'value', in ohms or in microhenries (inductorBands()),
    // and what else stands for it.
    void showBands(double value, Source source);
    // The bands read as an inductor's: their value in microhenries.
    bool inductorBands() const;
    // The value field's text of 'value' as the bands are read, and back.
    QString valueText(double value) const;
    std::optional<double> valueOf(const QString &text) const;
    // The digit bands in use: 2 or 3.
    int digitBands() const;
    // The band 'band' (the last the tolerance one) clicked to 'colour'.
    void bandChosen(int band, int colour);
    void capacitorCodeEdited();
    void capacitorValueEdited();
    void inductorCodeEdited();
    void inductorValueEdited();
    // 'edit' marked as holding what cannot be read, or not.
    static void markUnreadable(QLineEdit *edit, bool unreadable);

    QTabWidget *m_pages = nullptr;
    // The size of the window on the first page, while another is shown.
    QSize m_codesSize;
    QLineEdit *m_marking = nullptr;
    QTreeWidget *m_markings = nullptr;

    // The name of the box of the bands: what they are read as.
    QLabel *m_bandsTitle = nullptr;
    QLineEdit *m_value = nullptr;
    QRadioButton *m_fourBands = nullptr;
    QRadioButton *m_fiveBands = nullptr;
    QRadioButton *m_ohmBands = nullptr;
    QRadioButton *m_henryBands = nullptr;
    BandsPicture *m_picture = nullptr;
    QLabel *m_noBands = nullptr;
    QLineEdit *m_smd = nullptr;
    QLineEdit *m_eia96 = nullptr;
    QLineEdit *m_capacitorCode = nullptr;
    QLineEdit *m_capacitorValue = nullptr;
    // The value in microfarads too.
    QLabel *m_capacitorMicrofarads = nullptr;
    QLabel *m_capacitorTolerance = nullptr;
    QLineEdit *m_inductorCode = nullptr;
    QLineEdit *m_inductorValue = nullptr;
    QLabel *m_inductorTolerance = nullptr;
    // The value the bands shown stand for, in ohms or in microhenries
    // (inductorBands()), its digit bands and multiplier band (-1 each when it
    // has none of this count), and the colour of the tolerance band.
    double m_bandsValue = 0;
    QList<int> m_bands;
    int m_tolerance = BAND_GOLD;
};

} // namespace ppcb
