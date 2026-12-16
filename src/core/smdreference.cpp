#include "smdreference.h"

#include <algorithm>

namespace ppcb {

namespace {

// The markings, by code. Checked against the SMD Code Book
// (marsport.org.uk/smd); those of the Chinese makers are the usual ones.
const struct
{
    const char *code;
    const char *part;
    SmdKind kind;
    const char *ratings;
    const char *package;
    const char *pins;
} MARKINGS[] = {
    {"1A", "BC846A", SmdKind::Npn, "65 V, 0.1 A", "SOT-23", "B E C"},
    {"1A", "MMBT3904", SmdKind::Npn, "40 V, 0.2 A", "SOT-23", "B E C"},
    {"1B", "BC846B", SmdKind::Npn, "65 V, 0.1 A", "SOT-23", "B E C"},
    {"1D", "MMBTA42", SmdKind::Npn, "300 V, 0.5 A", "SOT-23", "B E C"},
    {"1E", "BC847A", SmdKind::Npn, "45 V, 0.1 A", "SOT-23", "B E C"},
    {"1F", "BC847B", SmdKind::Npn, "45 V, 0.1 A", "SOT-23", "B E C"},
    {"1G", "BC847C", SmdKind::Npn, "45 V, 0.1 A", "SOT-23", "B E C"},
    {"1J", "BC848A", SmdKind::Npn, "30 V, 0.1 A", "SOT-23", "B E C"},
    {"1K", "BC848B", SmdKind::Npn, "30 V, 0.1 A", "SOT-23", "B E C"},
    {"1L", "BC848C", SmdKind::Npn, "30 V, 0.1 A", "SOT-23", "B E C"},
    {"1P", "MMBT2222A", SmdKind::Npn, "40 V, 0.6 A", "SOT-23", "B E C"},
    {"2A", "MMBT3906", SmdKind::Pnp, "40 V, 0.2 A", "SOT-23", "B E C"},
    {"2B", "BC849B", SmdKind::Npn, "30 V, 0.1 A", "SOT-23", "B E C"},
    {"2C", "BC849C", SmdKind::Npn, "30 V, 0.1 A", "SOT-23", "B E C"},
    {"2D", "MMBTA92", SmdKind::Pnp, "300 V, 0.5 A", "SOT-23", "B E C"},
    {"2F", "BC850B", SmdKind::Npn, "45 V, 0.1 A", "SOT-23", "B E C"},
    {"2F", "MMBT2907A", SmdKind::Pnp, "60 V, 0.6 A", "SOT-23", "B E C"},
    {"2G", "BC850C", SmdKind::Npn, "45 V, 0.1 A", "SOT-23", "B E C"},
    {"2T1", "S9012", SmdKind::Pnp, "25 V, 0.5 A", "SOT-23", "B E C"},
    {"2TY", "S8550", SmdKind::Pnp, "25 V, 0.5 A", "SOT-23", "B E C"},
    {"3A", "BC856A", SmdKind::Pnp, "65 V, 0.1 A", "SOT-23", "B E C"},
    {"3B", "BC856B", SmdKind::Pnp, "65 V, 0.1 A", "SOT-23", "B E C"},
    {"3E", "BC857A", SmdKind::Pnp, "45 V, 0.1 A", "SOT-23", "B E C"},
    {"3F", "BC857B", SmdKind::Pnp, "45 V, 0.1 A", "SOT-23", "B E C"},
    {"3G", "BC857C", SmdKind::Pnp, "45 V, 0.1 A", "SOT-23", "B E C"},
    {"3J", "BC858A", SmdKind::Pnp, "30 V, 0.1 A", "SOT-23", "B E C"},
    {"3K", "BC858B", SmdKind::Pnp, "30 V, 0.1 A", "SOT-23", "B E C"},
    {"3L", "BC858C", SmdKind::Pnp, "30 V, 0.1 A", "SOT-23", "B E C"},
    {"4A", "BC859A", SmdKind::Pnp, "30 V, 0.1 A", "SOT-23", "B E C"},
    {"4B", "BC859B", SmdKind::Pnp, "30 V, 0.1 A", "SOT-23", "B E C"},
    {"4C", "BC859C", SmdKind::Pnp, "30 V, 0.1 A", "SOT-23", "B E C"},
    {"5A", "BC807-16", SmdKind::Pnp, "45 V, 0.5 A", "SOT-23", "B E C"},
    {"5B", "BC807-25", SmdKind::Pnp, "45 V, 0.5 A", "SOT-23", "B E C"},
    {"5C", "BC807-40", SmdKind::Pnp, "45 V, 0.5 A", "SOT-23", "B E C"},
    {"662K", "XC6206P332", SmdKind::Regulator, "3.3 V, 0.2 A", "SOT-23", "GND OUT IN"},
    {"6A", "BC817-16", SmdKind::Npn, "45 V, 0.5 A", "SOT-23", "B E C"},
    {"6B", "BC817-25", SmdKind::Npn, "45 V, 0.5 A", "SOT-23", "B E C"},
    {"6C", "BC817-40", SmdKind::Npn, "45 V, 0.5 A", "SOT-23", "B E C"},
    {"702", "2N7002", SmdKind::NMosfet, "60 V, 0.1 A", "SOT-23", "G S D"},
    {"72", "2N7002", SmdKind::NMosfet, "60 V, 0.1 A", "SOT-23", "G S D"},
    {"73", "BAS70", SmdKind::Schottky, "70 V, 0.07 A", "SOT-23", "A – K"},
    {"A09T", "AO3400", SmdKind::NMosfet, "30 V, 5.8 A", "SOT-23", "G S D"},
    {"A1", "BAW56", SmdKind::DiodesCommonAnode, "75 V, 0.2 A", "SOT-23", "K K A"},
    {"A19T", "AO3401", SmdKind::PMosfet, "30 V, 4 A", "SOT-23", "G S D"},
    {"A1SHB", "SI2301", SmdKind::PMosfet, "20 V, 2.3 A", "SOT-23", "G S D"},
    {"A2SHB", "SI2302", SmdKind::NMosfet, "20 V, 2.5 A", "SOT-23", "G S D"},
    {"A4", "BAV70", SmdKind::DiodesCommonCathode, "75 V, 0.2 A", "SOT-23", "A A K"},
    {"A6", "BAS16", SmdKind::Diode, "75 V, 0.2 A", "SOT-23", "A – K"},
    {"A7", "BAV99", SmdKind::DiodesInSeries, "75 V, 0.2 A", "SOT-23", "A K AK"},
    {"AH", "BCX53", SmdKind::Pnp, "80 V, 1 A", "SOT-89", "B C E"},
    {"BH", "BCX56", SmdKind::Npn, "80 V, 1 A", "SOT-89", "B C E"},
    {"J3", "S9013", SmdKind::Npn, "25 V, 0.5 A", "SOT-23", "B E C"},
    {"J3Y", "S8050", SmdKind::Npn, "25 V, 0.5 A", "SOT-23", "B E C"},
    {"J6", "S9014", SmdKind::Npn, "45 V, 0.1 A", "SOT-23", "B E C"},
    {"J8", "S9018", SmdKind::Npn, "15 V, 0.05 A", "SOT-23", "B E C"},
    {"JV3", "BAT54", SmdKind::Schottky, "30 V, 0.2 A", "SOT-23", "A – K"},
    {"L4", "BAT54", SmdKind::Schottky, "30 V, 0.2 A", "SOT-23", "A – K"},
    {"L42", "BAT54A", SmdKind::SchottkyCommonAnode, "30 V, 0.2 A", "SOT-23", "K K A"},
    {"L43", "BAT54C", SmdKind::SchottkyCommonCathode, "30 V, 0.2 A", "SOT-23", "A A K"},
    {"L44", "BAT54S", SmdKind::SchottkyInSeries, "30 V, 0.2 A", "SOT-23", "A K AK"},
    {"M1", "1N4001", SmdKind::Diode, "50 V, 1 A", "SMA", ""},
    {"M2", "1N4002", SmdKind::Diode, "100 V, 1 A", "SMA", ""},
    {"M3", "1N4003", SmdKind::Diode, "200 V, 1 A", "SMA", ""},
    {"M4", "1N4004", SmdKind::Diode, "400 V, 1 A", "SMA", ""},
    {"M5", "1N4005", SmdKind::Diode, "600 V, 1 A", "SMA", ""},
    {"M6", "1N4006", SmdKind::Diode, "800 V, 1 A", "SMA", ""},
    {"M6", "S9015", SmdKind::Pnp, "45 V, 0.1 A", "SOT-23", "B E C"},
    {"M7", "1N4007", SmdKind::Diode, "1000 V, 1 A", "SMA", ""},
    {"SA", "BSS123", SmdKind::NMosfet, "100 V, 0.17 A", "SOT-23", "G S D"},
    {"SP", "BSS84", SmdKind::PMosfet, "50 V, 0.13 A", "SOT-23", "G S D"},
    {"SS", "BSS138", SmdKind::NMosfet, "50 V, 0.2 A", "SOT-23", "G S D"},
    {"SS12", "SS12", SmdKind::Schottky, "20 V, 1 A", "SMA", ""},
    {"SS14", "SS14", SmdKind::Schottky, "40 V, 1 A", "SMA", ""},
    {"SS16", "SS16", SmdKind::Schottky, "60 V, 1 A", "SMA", ""},
    {"SS34", "SS34", SmdKind::Schottky, "40 V, 3 A", "SMA", ""},
    {"T4", "1N4148W", SmdKind::Diode, "75 V, 0.15 A", "SOD-123", ""},
    {"V3", "BAT54A", SmdKind::SchottkyCommonAnode, "30 V, 0.2 A", "SOT-23", "K K A"},
    {"V4", "BAT54S", SmdKind::SchottkyInSeries, "30 V, 0.2 A", "SOT-23", "A K AK"},
    {"W1", "BAT54C", SmdKind::SchottkyCommonCathode, "30 V, 0.2 A", "SOT-23", "A A K"},
    {"W3", "BZX84-C2V4", SmdKind::Zener, "2.4 V", "SOT-23", "A – K"},
    {"W4", "BZX84-C2V7", SmdKind::Zener, "2.7 V", "SOT-23", "A – K"},
    {"W5", "BZX84-C3V0", SmdKind::Zener, "3.0 V", "SOT-23", "A – K"},
    {"W6", "BZX84-C3V3", SmdKind::Zener, "3.3 V", "SOT-23", "A – K"},
    {"W7", "BZX84-C3V6", SmdKind::Zener, "3.6 V", "SOT-23", "A – K"},
    {"W8", "BZX84-C3V9", SmdKind::Zener, "3.9 V", "SOT-23", "A – K"},
    {"W9", "BZX84-C4V3", SmdKind::Zener, "4.3 V", "SOT-23", "A – K"},
    {"Y1", "BZX84-C11", SmdKind::Zener, "11 V", "SOT-23", "A – K"},
    {"Y1", "SS8050", SmdKind::Npn, "25 V, 1.5 A", "SOT-23", "B E C"},
    {"Y2", "BZX84-C12", SmdKind::Zener, "12 V", "SOT-23", "A – K"},
    {"Y2", "SS8550", SmdKind::Pnp, "25 V, 1.5 A", "SOT-23", "B E C"},
    {"Y3", "BZX84-C13", SmdKind::Zener, "13 V", "SOT-23", "A – K"},
    {"Y4", "BZX84-C15", SmdKind::Zener, "15 V", "SOT-23", "A – K"},
    {"Y5", "BZX84-C16", SmdKind::Zener, "16 V", "SOT-23", "A – K"},
    {"Y6", "BZX84-C18", SmdKind::Zener, "18 V", "SOT-23", "A – K"},
    {"Y7", "BZX84-C20", SmdKind::Zener, "20 V", "SOT-23", "A – K"},
    {"Y8", "BZX84-C22", SmdKind::Zener, "22 V", "SOT-23", "A – K"},
    {"Y9", "BZX84-C24", SmdKind::Zener, "24 V", "SOT-23", "A – K"},
    {"Z1", "BZX84-C4V7", SmdKind::Zener, "4.7 V", "SOT-23", "A – K"},
    {"Z11", "BZX84-C2V4", SmdKind::Zener, "2.4 V", "SOT-23", "A – K"},
    {"Z12", "BZX84-C2V7", SmdKind::Zener, "2.7 V", "SOT-23", "A – K"},
    {"Z13", "BZX84-C3V0", SmdKind::Zener, "3.0 V", "SOT-23", "A – K"},
    {"Z14", "BZX84-C3V3", SmdKind::Zener, "3.3 V", "SOT-23", "A – K"},
    {"Z15", "BZX84-C3V6", SmdKind::Zener, "3.6 V", "SOT-23", "A – K"},
    {"Z16", "BZX84-C3V9", SmdKind::Zener, "3.9 V", "SOT-23", "A – K"},
    {"Z17", "BZX84-C4V3", SmdKind::Zener, "4.3 V", "SOT-23", "A – K"},
    {"Z2", "BZX84-C5V1", SmdKind::Zener, "5.1 V", "SOT-23", "A – K"},
    {"Z3", "BZX84-C5V6", SmdKind::Zener, "5.6 V", "SOT-23", "A – K"},
    {"Z4", "BZX84-C6V2", SmdKind::Zener, "6.2 V", "SOT-23", "A – K"},
    {"Z5", "BZX84-C6V8", SmdKind::Zener, "6.8 V", "SOT-23", "A – K"},
    {"Z6", "BZX84-C7V5", SmdKind::Zener, "7.5 V", "SOT-23", "A – K"},
    {"Z7", "BZX84-C8V2", SmdKind::Zener, "8.2 V", "SOT-23", "A – K"},
    {"Z8", "BZX84-C9V1", SmdKind::Zener, "9.1 V", "SOT-23", "A – K"},
    {"Z9", "BZX84-C10", SmdKind::Zener, "10 V", "SOT-23", "A – K"},
};

// What makers put before or after a code: the place it was made, as pA7,
// tA7 and WA7 (or A7p, A7t, A7W) for A7, or s.
const char MAKER_LETTERS[] = "PTWS";
// The most characters after a code that are still its maker's or date.
constexpr int CODE_TAIL = 2;
// The fewest characters looked for in the name of a part.
constexpr int PART_PIECE = 3;

// How well 'marking' answers 'text' (upper case): 0 the code itself, 1 the
// code with something beside it, 2 its start, 3 the part's name; -1 not.
int markingRank(const SmdMarking &marking, const QString &text)
{
    const QString code = marking.code;
    if (code == text)
        return 0;
    if (text.startsWith(code) && text.size() - code.size() <= CODE_TAIL)
        return 1;
    if (text.size() > code.size() && QLatin1String(MAKER_LETTERS).contains(text.at(0))
        && text.mid(1) == code)
        return 1;
    if (code.startsWith(text))
        return 2;
    if (text.size() >= PART_PIECE && marking.part.contains(text, Qt::CaseInsensitive))
        return 3;
    return -1;
}

} // namespace

const QList<SmdMarking> &smdMarkings()
{
    static const QList<SmdMarking> markings = [] {
        QList<SmdMarking> list;
        for (const auto &each : MARKINGS)
            list.append(SmdMarking{QString::fromUtf8(each.code), QString::fromUtf8(each.part),
                                   each.kind, QString::fromUtf8(each.ratings),
                                   QString::fromUtf8(each.package),
                                   QString::fromUtf8(each.pins)});
        return list;
    }();
    return markings;
}

QList<SmdMarking> smdMarkingsOf(const QString &text)
{
    const QString wanted = text.trimmed().toUpper();
    if (wanted.isEmpty())
        return smdMarkings();
    QList<SmdMarking> found;
    for (const SmdMarking &marking : smdMarkings()) {
        if (markingRank(marking, wanted) >= 0)
            found.append(marking);
    }
    std::stable_sort(found.begin(), found.end(),
                     [&wanted](const SmdMarking &a, const SmdMarking &b) {
                         return markingRank(a, wanted) < markingRank(b, wanted);
                     });
    // J3Y is a code of its own, not J3 with a letter beside it.
    if (!found.isEmpty() && markingRank(found.first(), wanted) == 0)
        found.removeIf([&wanted](const SmdMarking &marking) {
            return markingRank(marking, wanted) == 1;
        });
    return found;
}

const QList<SmdPackage> &smdPackages()
{
    const auto size = [](const char *text) { return QString::fromUtf8(text); };
    static const QList<SmdPackage> packages = {
        {QStringLiteral("0402"), size("1.0 × 0.5"), SmdUse::Passive, 0.063, 0, SmdSoldering::Hard},
        {QStringLiteral("0603"), size("1.6 × 0.8"), SmdUse::Passive, 0.1, 0, SmdSoldering::Fair},
        {QStringLiteral("0805"), size("2.0 × 1.25"), SmdUse::Passive, 0.125, 0, SmdSoldering::Easy},
        {QStringLiteral("1206"), size("3.2 × 1.6"), SmdUse::Passive, 0.25, 0, SmdSoldering::Easy},
        {QStringLiteral("1210"), size("3.2 × 2.5"), SmdUse::Passive, 0.5, 0, SmdSoldering::Easy},
        {QStringLiteral("2010"), size("5.0 × 2.5"), SmdUse::Passive, 0.75, 0, SmdSoldering::Easy},
        {QStringLiteral("2512"), size("6.3 × 3.2"), SmdUse::Passive, 1, 0, SmdSoldering::Easy},
        {QStringLiteral("A (3216)"), size("3.2 × 1.6"), SmdUse::Tantalum, 0, 0, SmdSoldering::Easy},
        {QStringLiteral("B (3528)"), size("3.5 × 2.8"), SmdUse::Tantalum, 0, 0, SmdSoldering::Easy},
        {QStringLiteral("C (6032)"), size("6.0 × 3.2"), SmdUse::Tantalum, 0, 0, SmdSoldering::Easy},
        {QStringLiteral("D (7343)"), size("7.3 × 4.3"), SmdUse::Tantalum, 0, 0, SmdSoldering::Easy},
        {QStringLiteral("D5"), size("5.3 × 5.3"), SmdUse::Electrolytic, 0, 0, SmdSoldering::Easy},
        {QStringLiteral("D6.3"), size("6.6 × 6.6"), SmdUse::Electrolytic, 0, 0, SmdSoldering::Easy},
        {QStringLiteral("D8"), size("8.3 × 8.3"), SmdUse::Electrolytic, 0, 0, SmdSoldering::Easy},
        {QStringLiteral("0805"), size("2.0 × 1.25"), SmdUse::Led, 0, 0, SmdSoldering::Easy},
        {QStringLiteral("1206"), size("3.2 × 1.6"), SmdUse::Led, 0, 0, SmdSoldering::Easy},
        {QStringLiteral("3528"), size("3.5 × 2.8"), SmdUse::Led, 0, 0, SmdSoldering::Easy},
        {QStringLiteral("5050"), size("5.0 × 5.0"), SmdUse::Led, 0, 1.7, SmdSoldering::Easy},
        {QStringLiteral("SOD-323"), size("1.7 × 1.25"), SmdUse::Diode, 0, 0, SmdSoldering::Fair},
        {QStringLiteral("SOD-123"), size("2.7 × 1.6"), SmdUse::Diode, 0, 0, SmdSoldering::Easy},
        {QStringLiteral("MiniMELF"), size("3.5 × 1.5"), SmdUse::Diode, 0, 0, SmdSoldering::Fair},
        {QStringLiteral("SMA"), size("4.3 × 2.6"), SmdUse::Diode, 0, 0, SmdSoldering::Easy},
        {QStringLiteral("SMB"), size("4.5 × 3.6"), SmdUse::Diode, 0, 0, SmdSoldering::Easy},
        {QStringLiteral("SOT-23"), size("2.9 × 1.3"), SmdUse::Transistor, 0, 0.95, SmdSoldering::Easy},
        {QStringLiteral("SOT-89"), size("4.5 × 2.5"), SmdUse::PowerTransistor, 0, 1.5, SmdSoldering::Fair},
        {QStringLiteral("SOT-223"), size("6.5 × 3.5"), SmdUse::PowerTransistor, 0, 2.3, SmdSoldering::Easy},
        {QStringLiteral("DPAK"), size("6.6 × 6.1"), SmdUse::PowerTransistor, 0, 2.28, SmdSoldering::Fair},
        {QStringLiteral("SO-8"), size("4.9 × 3.9"), SmdUse::Chip, 0, 1.27, SmdSoldering::Easy},
        {QStringLiteral("SO-14"), size("8.65 × 3.9"), SmdUse::Chip, 0, 1.27, SmdSoldering::Easy},
        {QStringLiteral("SO-16"), size("9.9 × 3.9"), SmdUse::Chip, 0, 1.27, SmdSoldering::Easy},
        {QStringLiteral("TQFP-32"), size("7.0 × 7.0"), SmdUse::Chip, 0, 0.8, SmdSoldering::Hard},
        {QStringLiteral("TSSOP-16"), size("5.0 × 4.4"), SmdUse::Chip, 0, 0.65, SmdSoldering::Hard},
    };
    return packages;
}

} // namespace ppcb
