#include "reference.h"

#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <iterator>

namespace ppcb {

namespace {

// The values of the E96 row from 100 to 976, by EIA-96 index from 1.
constexpr int E96[] = {100, 102, 105, 107, 110, 113, 115, 118, 121, 124, 127, 130, 133, 137,
                       140, 143, 147, 150, 154, 158, 162, 165, 169, 174, 178, 182, 187, 191,
                       196, 200, 205, 210, 215, 221, 226, 232, 237, 243, 249, 255, 261, 267,
                       274, 280, 287, 294, 301, 309, 316, 324, 332, 340, 348, 357, 365, 374,
                       383, 392, 402, 412, 422, 432, 442, 453, 464, 475, 487, 499, 511, 523,
                       536, 549, 562, 576, 590, 604, 619, 634, 649, 665, 681, 698, 715, 732,
                       750, 768, 787, 806, 825, 845, 866, 887, 909, 931, 953, 976};
constexpr int E96_COUNT = int(sizeof(E96) / sizeof(E96[0]));

// The multiplier letters of EIA-96 from 0.001 up, and the other letter some
// makers use for the same power.
constexpr int EIA96_LOWEST_POWER = -3;
const char EIA96_LETTERS[] = "ZYXABCDEF";
const char EIA96_OTHER_LETTERS[] = "-RS-H----";

// The volts a letter before the code of a tantalum or electrolytic
// capacitor stands for.
const struct
{
    char letter;
    double volts;
} VOLTAGE_LETTERS[] = {{'G', 4},  {'J', 6.3}, {'A', 10}, {'C', 16}, {'D', 20},
                       {'E', 25}, {'V', 35},  {'H', 50}, {'T', 50}};

bool same(double a, double b)
{
    return std::abs(a - b) <= 1e-9 * std::max(std::abs(a), std::abs(b));
}

double powerOfTen(int power)
{
    return std::pow(10.0, power);
}

// 'value' as 'digits' significant digits and a power of ten, exactly.
struct Significant
{
    long long digits = 0;
    int power = 0;
};
std::optional<Significant> significant(double value, int digits)
{
    if (!(value > 0) || !std::isfinite(value))
        return std::nullopt;
    int power = int(std::floor(std::log10(value))) - (digits - 1);
    long long mantissa = std::llround(value / powerOfTen(power));
    if (mantissa >= std::llround(powerOfTen(digits))) {
        ++power;
        mantissa = std::llround(value / powerOfTen(power));
    }
    if (!same(double(mantissa) * powerOfTen(power), value))
        return std::nullopt;
    return Significant{mantissa, power};
}

// 'value' in 'digits' digits with 'point' for the point (4R7, R47, 47R5):
// empty when it does not fit.
QString pointCode(double value, int digits, QChar point = QLatin1Char('R'))
{
    if (!(value > 0) || !std::isfinite(value))
        return {};
    const int whole = value >= 1 ? int(std::floor(std::log10(value))) + 1 : 0;
    const int fraction = digits - whole;
    if (fraction < 1)
        return {};
    const long long all = std::llround(value * powerOfTen(fraction));
    if (!same(double(all) / powerOfTen(fraction), value))
        return {};
    QString text = QString::number(all).rightJustified(digits, QLatin1Char('0'));
    if (text.size() != digits)
        return {};
    text.insert(whole, point);
    return text;
}

// The value of a code with 'point' for the point: none for one without it.
std::optional<double> pointValue(const QString &code, QChar point = QLatin1Char('R'))
{
    const QRegularExpression pattern(QStringLiteral("^(\\d*)%1(\\d*)$").arg(point));
    const QRegularExpressionMatch match = pattern.match(code);
    if (!match.hasMatch() || (match.capturedLength(1) == 0 && match.capturedLength(2) == 0))
        return std::nullopt;
    return QStringLiteral("%1.%2")
        .arg(match.capturedLength(1) > 0 ? match.captured(1) : QStringLiteral("0"),
             match.capturedLength(2) > 0 ? match.captured(2) : QStringLiteral("0"))
        .toDouble();
}

// The tolerance the letter at the end of the code 'text' gives (J ±5%),
// taken off it; empty without one.
QString takeTolerance(QString &text)
{
    static const QList<std::pair<QChar, QString>> tolerances = {
        {QLatin1Char('B'), QStringLiteral("±0.1 pF")},
        {QLatin1Char('C'), QStringLiteral("±0.25 pF")},
        {QLatin1Char('D'), QStringLiteral("±0.5 pF")},
        {QLatin1Char('F'), QStringLiteral("±1%")},
        {QLatin1Char('G'), QStringLiteral("±2%")},
        {QLatin1Char('J'), QStringLiteral("±5%")},
        {QLatin1Char('K'), QStringLiteral("±10%")},
        {QLatin1Char('M'), QStringLiteral("±20%")},
        {QLatin1Char('Z'), QStringLiteral("+80/−20%")}};
    for (const auto &[letter, tolerance] : tolerances) {
        if (text.size() > 1 && text.endsWith(letter)) {
            text.chop(1);
            return tolerance;
        }
    }
    return {};
}

} // namespace

QColor bandColour(int colour)
{
    static const QColor colours[BAND_COLOURS] = {
        QColor(0, 0, 0),       QColor(140, 70, 20),  QColor(220, 0, 0),
        QColor(255, 140, 0),   QColor(255, 220, 0),  QColor(0, 160, 0),
        QColor(0, 70, 220),    QColor(150, 0, 210),  QColor(128, 128, 128),
        QColor(255, 255, 255), QColor(212, 175, 55), QColor(192, 192, 192)};
    return colours[std::clamp(colour, 0, BAND_COLOURS - 1)];
}

int bandPower(int colour)
{
    if (colour == BAND_GOLD)
        return -1;
    if (colour == BAND_SILVER)
        return -2;
    return colour;
}

const QList<ToleranceBand> &toleranceBands()
{
    static const QList<ToleranceBand> bands = {{8, 0.05}, {7, 0.1}, {6, 0.25}, {5, 0.5},
                                               {1, 1},    {2, 2},   {BAND_GOLD, 5},
                                               {BAND_SILVER, 10}};
    return bands;
}

std::optional<QList<int>> resistorBands(double ohms, int digits)
{
    const std::optional<Significant> value = significant(ohms, digits);
    if (!value || value->power < -2 || value->power > 9)
        return std::nullopt;
    QList<int> bands;
    const QString text = QString::number(value->digits);
    for (const QChar digit : text)
        bands.append(digit.digitValue());
    bands.append(value->power >= 0 ? value->power
                                   : (value->power == -1 ? BAND_GOLD : BAND_SILVER));
    return bands;
}

QList<int> resistorColourBands(const QString &designator, const QString &value)
{
    if (designator.size() < 2 || designator.at(0) != QLatin1Char('R')
        || !designator.at(1).isDigit())
        return {};
    const std::optional<double> ohms = parseValue(value);
    if (!ohms || *ohms <= 0)
        return {};
    if (std::optional<QList<int>> bands = resistorBands(*ohms, 2)) {
        bands->append(BAND_GOLD);
        return *bands;
    }
    if (std::optional<QList<int>> bands = resistorBands(*ohms, 3)) {
        bands->append(1);
        return *bands;
    }
    return {};
}

QList<BandSpan> bandSpans(int count)
{
    // A band is a tenth of the body.
    const double band = 1.0 / 10;
    QList<BandSpan> spans;
    double at = band * 1.5;
    for (int i = 0; i + 1 < count; ++i) {
        spans.append(BandSpan{at, at + band});
        at += band * 1.6;
    }
    if (count > 0)
        spans.append(BandSpan{1 - band * 2, 1 - band});
    return spans;
}

double bandsValue(const QList<int> &digits, int multiplier)
{
    long long mantissa = 0;
    for (const int digit : digits)
        mantissa = mantissa * 10 + digit;
    return double(mantissa) * powerOfTen(bandPower(multiplier));
}

QString smdCode(double ohms, int digits)
{
    if (ohms == 0)
        return QString(digits, QLatin1Char('0'));
    const std::optional<Significant> value = significant(ohms, digits - 1);
    if (value && value->power >= 0 && value->power <= 9)
        return QString::number(value->digits) + QString::number(value->power);
    return pointCode(ohms, digits - 1);
}

QString eia96Code(double ohms)
{
    const std::optional<Significant> value = significant(ohms, 3);
    if (!value)
        return {};
    const int *found = std::find(E96, E96 + E96_COUNT, int(value->digits));
    const int letter = value->power - EIA96_LOWEST_POWER;
    if (found == E96 + E96_COUNT || letter < 0 || letter >= int(qstrlen(EIA96_LETTERS)))
        return {};
    return QStringLiteral("%1%2")
        .arg(int(found - E96) + 1, 2, 10, QLatin1Char('0'))
        .arg(QLatin1Char(EIA96_LETTERS[letter]));
}

std::optional<double> eia96Value(const QString &code)
{
    const QString text = code.trimmed().toUpper();
    static const QRegularExpression pattern(QStringLiteral("^(\\d\\d)([A-Z])$"));
    const QRegularExpressionMatch match = pattern.match(text);
    if (!match.hasMatch())
        return std::nullopt;
    const int index = match.captured(1).toInt();
    const char letter = char(match.captured(2).at(0).toLatin1());
    for (int i = 0; i < int(qstrlen(EIA96_LETTERS)); ++i) {
        if (index >= 1 && index <= E96_COUNT
            && (EIA96_LETTERS[i] == letter || EIA96_OTHER_LETTERS[i] == letter))
            return E96[index - 1] * powerOfTen(i + EIA96_LOWEST_POWER);
    }
    return std::nullopt;
}

std::optional<double> smdValue(const QString &code)
{
    const QString text = code.trimmed().toUpper();
    if (text.size() < 3 || text.size() > 4)
        return std::nullopt;
    if (const std::optional<double> value = pointValue(text))
        return value;
    static const QRegularExpression digits(QStringLiteral("^\\d+$"));
    if (!digits.match(text).hasMatch())
        return std::nullopt;
    return text.left(text.size() - 1).toDouble() * powerOfTen(text.right(1).toInt());
}

QString capacitorCode(double farads)
{
    const double picofarads = farads * 1e12;
    const std::optional<Significant> value = significant(picofarads, 2);
    if (value && value->power >= 0 && value->power <= 7)
        return QString::number(value->digits) + QString::number(value->power);
    return pointCode(picofarads, 2);
}

std::optional<Marking> capacitorValue(const QString &code)
{
    QString text = code.trimmed().toUpper();
    Marking marking;
    static const QRegularExpression withVolts(QStringLiteral("^[A-Z]\\d{3}"));
    if (withVolts.match(text).hasMatch()) {
        const auto letter = std::find_if(std::begin(VOLTAGE_LETTERS), std::end(VOLTAGE_LETTERS),
                                         [&text](const auto &each) {
                                             return text.at(0) == QLatin1Char(each.letter);
                                         });
        if (letter == std::end(VOLTAGE_LETTERS))
            return std::nullopt;
        marking.volts = letter->volts;
        text.remove(0, 1);
    }
    marking.tolerance = takeTolerance(text);
    double picofarads = 0;
    static const QRegularExpression digits(QStringLiteral("^\\d{1,3}$"));
    if (const std::optional<double> value = pointValue(text)) {
        picofarads = *value;
    } else if (!digits.match(text).hasMatch()) {
        return std::nullopt;
    } else if (text.size() < 3) {
        picofarads = text.toDouble();
    } else {
        // The third digit the power of ten; 8 and 9 stand for 0.01 and 0.1.
        const int power = text.right(1).toInt();
        const int shift = power == 8 ? -2 : (power == 9 ? -1 : power);
        picofarads = text.left(2).toDouble() * powerOfTen(shift);
    }
    marking.value = picofarads * 1e-12;
    return marking;
}

QString inductorCode(double henries)
{
    const double microhenries = henries * 1e6;
    const std::optional<Significant> value = significant(microhenries, 2);
    if (value && value->power >= 0 && value->power <= 9)
        return QString::number(value->digits) + QString::number(value->power);
    // Below 0.1 µH in nanohenries (22N, not R02 beside it).
    const bool micro = microhenries >= 0.1 || same(microhenries, 0.1);
    const QString code = micro ? pointCode(microhenries, 2) : QString();
    if (!code.isEmpty())
        return code;
    const double nanohenries = henries * 1e9;
    const QString nano = pointCode(nanohenries, 2, QLatin1Char('N'));
    if (!nano.isEmpty())
        return nano;
    // From 10 to 99 nH the N comes last: 47N.
    const long long whole = std::llround(nanohenries);
    if (whole >= 10 && whole <= 99 && same(double(whole), nanohenries))
        return QString::number(whole) + QLatin1Char('N');
    return {};
}

std::optional<Marking> inductorValue(const QString &code)
{
    QString text = code.trimmed().toUpper();
    Marking marking;
    marking.tolerance = takeTolerance(text);
    static const QRegularExpression digits(QStringLiteral("^\\d{1,3}$"));
    if (const std::optional<double> nanohenries = pointValue(text, QLatin1Char('N'))) {
        marking.value = *nanohenries * 1e-9;
    } else if (const std::optional<double> microhenries = pointValue(text)) {
        marking.value = *microhenries * 1e-6;
    } else if (!digits.match(text).hasMatch()) {
        return std::nullopt;
    } else if (text.size() < 3) {
        marking.value = text.toDouble() * 1e-6;
    } else {
        marking.value = text.left(2).toDouble() * powerOfTen(text.right(1).toInt()) * 1e-6;
    }
    return marking;
}

std::optional<double> parseValue(const QString &text)
{
    QString value = text.trimmed();
    value.remove(QLatin1Char(' '));
    // The unit, when written.
    for (const QString &unit : {QStringLiteral("Ω"), QStringLiteral("ohm"), QStringLiteral("F"),
                                QStringLiteral("H")}) {
        if (value.size() > unit.size() && value.endsWith(unit, Qt::CaseInsensitive)) {
            value.chop(unit.size());
            break;
        }
    }
    static const QRegularExpression pattern(
        QStringLiteral("^(\\d+(?:[.,]\\d+)?|[.,]\\d+)?([pnuµμmkKMGRr])?(\\d+)?$"));
    const QRegularExpressionMatch match = pattern.match(value);
    if (!match.hasMatch() || (match.capturedLength(1) == 0 && match.capturedLength(3) == 0))
        return std::nullopt;
    QString number = match.captured(1);
    number.replace(QLatin1Char(','), QLatin1Char('.'));
    const QString prefix = match.captured(2);
    if (match.capturedLength(3) > 0) {
        // A letter for the point, 4k7: no point besides.
        if (prefix.isEmpty() || number.contains(QLatin1Char('.')))
            return std::nullopt;
        number = (number.isEmpty() ? QStringLiteral("0") : number) + QLatin1Char('.')
                 + match.captured(3);
    }
    static const QString prefixes = QStringLiteral("pnuµμmkKMG");
    static const int powers[] = {-12, -9, -6, -6, -6, -3, 3, 3, 6, 9};
    const int at = prefixes.indexOf(prefix);
    const int power = prefix.isEmpty() || at < 0 ? 0 : powers[at];
    return number.toDouble() * powerOfTen(power);
}

QString formatValue(double value, const QString &unit)
{
    static const QString prefixes[] = {QStringLiteral("p"), QStringLiteral("n"),
                                       QStringLiteral("µ"), QStringLiteral("m"), QString(),
                                       QStringLiteral("k"), QStringLiteral("M"),
                                       QStringLiteral("G")};
    constexpr int LOWEST = -12;
    constexpr int HIGHEST = 9;
    if (value == 0 || !std::isfinite(value))
        return QStringLiteral("0 ") + unit;
    int power = std::clamp(int(std::floor(std::log10(std::abs(value)) / 3)) * 3, LOWEST, HIGHEST);
    double shown = value / powerOfTen(power);
    if (std::abs(shown) >= 999.9995 && power < HIGHEST) {
        power += 3;
        shown /= 1000;
    }
    return QString::number(shown, 'g', 6) + QLatin1Char(' ') + prefixes[(power - LOWEST) / 3]
           + unit;
}

QString formatMicrofarads(double farads)
{
    // To a hundredth of a picofarad, the zeros after the last digit left out.
    constexpr int DECIMALS = 8;
    QString text = QString::number(farads * 1e6, 'f', DECIMALS);
    while (text.endsWith(QLatin1Char('0')))
        text.chop(1);
    if (text.endsWith(QLatin1Char('.')))
        text.chop(1);
    return text + QStringLiteral(" µF");
}

} // namespace ppcb
