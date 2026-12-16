#pragma once

#include <QColor>
#include <QList>
#include <QString>

#include <optional>

namespace ppcb {

// The reference of codes parts are marked with: the colour bands of a
// resistor, the codes of SMD resistors and the codes of capacitors. Values
// are in ohms and farads.

// The colours of the bands: black to white are the digits 0 to 9, then gold
// and silver.
constexpr int BAND_GOLD = 10;
constexpr int BAND_SILVER = 11;
constexpr int BAND_COLOURS = 12;

// How a band of 'colour' is painted.
QColor bandColour(int colour);

// The power of ten the multiplier band of 'colour' stands for: 0 to 9 for
// black to white, -1 for gold, -2 for silver.
int bandPower(int colour);

// The colours a tolerance band may have and the tolerance in percent of
// each, from the tightest.
struct ToleranceBand
{
    int colour = 0;
    double percent = 0;
};
const QList<ToleranceBand> &toleranceBands();

// The digit bands and the multiplier band of 'ohms' with 'digits' digit
// bands (2 or 3): none when the value has more significant digits than
// that, or needs a multiplier beyond the colours.
std::optional<QList<int>> resistorBands(double ohms, int digits);
// The colour bands a part of 'designator' marked 'value' is painted with
// when it is a resistor, R and a digit: four, two digits, the multiplier and
// gold (5%), or five, three digits, the multiplier and brown (1%) when its
// value needs three digits. None for another part or a value that is not
// one or does not fit.
QList<int> resistorColourBands(const QString &designator, const QString &value);
// Where 'count' bands lie along a resistor's body, the last the tolerance
// one: the start and the end of each as shares of its length, the first
// ones a band apart, the tolerance one further, near the right end.
struct BandSpan
{
    double from = 0;
    double to = 0;
};
QList<BandSpan> bandSpans(int count);

// The value of the digit bands 'digits' and the multiplier band
// 'multiplier'.
double bandsValue(const QList<int> &digits, int multiplier);

// The SMD code of 'ohms' of 'digits' characters (3 or 4): the significant
// digits and the power of ten, or R for the point below 10 ohms (4R7, R47).
// Empty when the value does not fit.
QString smdCode(double ohms, int digits);
// The EIA-96 code of 'ohms' (01C): empty when it is not a value of the E96
// row or its multiplier has no letter.
QString eia96Code(double ohms);
// The ohms an SMD code of 3 or 4 characters, digits with R for the point
// or not, stands for; none for a code that is not one.
std::optional<double> smdValue(const QString &code);
// The ohms an EIA-96 code stands for; none for a code that is not one.
std::optional<double> eia96Value(const QString &code);

// The code a capacitor of 'farads' is marked with: three digits of
// picofarads, two significant and the power of ten, or R for the point
// below 10 pF (4R7). Empty when it does not fit.
QString capacitorCode(double farads);
// What a code of a capacitor or an inductor stands for: its farads or
// henries, the tolerance its letter gives (J ±5%), empty without one, and the
// volts the letter before the code of a tantalum or electrolytic capacitor
// gives (C107: 16 V), 0 without one.
struct Marking
{
    double value = 0;
    QString tolerance;
    double volts = 0;
};
std::optional<Marking> capacitorValue(const QString &code);

// The code an SMD inductor of 'henries' is marked with: three digits of
// microhenries, two significant and the power of ten, or R for the point
// below 10 µH (4R7, R47), or N for it in nanohenries (4N7), last from 10 to
// 99 nH (47N). Empty when it does not fit.
QString inductorCode(double henries);
std::optional<Marking> inductorValue(const QString &code);

// A value as written on a schematic, in ohms, farads or henries: 4.7k, 4k7,
// 470R, R47, 100n, 0.1u, 2.2µF, 10uH, with or without its unit. None for one
// that is not.
std::optional<double> parseValue(const QString &text);
// 'value' with the prefix that leaves it from 1 to 999 and the unit 'unit':
// 4.7 kΩ, 100 nF.
QString formatValue(double value, const QString &unit);
// 'farads' in microfarads, in plain digits however small: 0.1 µF,
// 0.0000047 µF.
QString formatMicrofarads(double farads);

} // namespace ppcb
