#pragma once

#include "jsonio.h"

#include <QMap>
#include <QString>
#include <QStringList>

namespace ppcb {

// A part of the library: ties a symbol to the footprints it may be built
// with. Pins and pads are matched by their numbers.
struct Part
{
    // Library name of the symbol; of the first unit of a part of several.
    QString symbol;
    // A part of several units (the amplifiers of a dual op amp, its power
    // pins apart): the symbols of the units after the first, each with the
    // numbers of its own pins. Each unit is a component of its own on the
    // sheet, all of one designator; the board has one footprint for them.
    QStringList units;
    // Library names of the allowed footprints; the first is the default.
    // Empty for a part that is never on the board (a panel jack, a battery).
    QStringList footprints;
    // Reference designator prefix in the international style (R, D, Q, U)
    // and in the GOST style (R, VD, VT, DD).
    QString prefix;
    QString prefixGost;
    // Value a new part starts with; may be empty.
    QString value;
    // Connectors and wire pads: they carry nets off the board (used by ERC).
    bool connector = false;
    // The library name of the part it mates with (the housing a pin header
    // takes), which the bill of materials lists too, one for each component
    // of this part. Empty for none.
    QString mating;
    // A part that needs no value (a button, a connector): the sheet shows no
    // mark in place of an empty one, and ERC asks for none.
    bool noValue = false;
    // Rated power a new component of the part starts with, in milliwatts;
    // 0 for a part that has none (only resistors have).
    int powerMw = 0;
    // The group of the library panel the part is in, by key ("resistors");
    // partGroupName() gives its name, bomGroup() the group the bill of
    // materials puts it under. Empty for none.
    QString group;
    // Name shown in the library panel, by interface language code
    // ("en", "uk", "ru"); may be empty.
    QMap<QString, QString> name;

    // The name in the first of 'languages' that has one; 'fallback' (the
    // library name of the part) when none has.
    QString displayName(const QStringList &languages, const QString &fallback) const;
    // How many units it has: 1 for a part of one.
    int unitCount() const { return 1 + int(units.size()); }
    // The symbol of unit 'unit' (0 the first); empty out of range.
    QString unitSymbol(int unit) const;
};

// Rated powers of resistors offered, in milliwatts, the least first.
QList<int> standardPowersMw();
// A rated power in watts, in the current locale: "0.125 W"; empty for 0.
QString formatPower(int powerMw);
// The same as a drawing says it, whatever the language: "0.25 W".
QString formatSheetPower(int powerMw);
// The language of the strings in the code ("en"): the one a part's name
// must be given in, the others being optional.
extern const char CODE_LANGUAGE[];
// The largest power, in milliwatts, a component may be given.
constexpr int MAX_POWER_MW = 1000000;
// 'number' (1 to 3999) in Roman numerals: the mark of a power of 5 W and
// more. Empty for a number out of that range.
QString romanNumeral(int number);

// The name of the part group 'key' in the interface language: the key
// itself for one the program does not know, "Other" for an empty one.
QString partGroupName(const QString &key);
// The group no part has: the board's wire links in the bill of materials.
extern const char LINK_GROUP[];
// The group no part has: the mating parts in the bill of materials.
extern const char MATING_GROUP[];
// The place of the part group 'key' in the library panel: the program's
// groups in their order, then the groups it does not know, no group last.
int partGroupRank(const QString &key);
// The group the bill of materials puts a part of group 'key' under: the
// same key, but "chips" for the empty chip packages, which only become
// chips once placed, and "connectors" for plugs, sockets and terminals.
QString bomGroup(const QString &key);
// The keys of the program's groups a part may be put under, in the order
// of the library panel; LINK_GROUP and MATING_GROUP, which no part has,
// left out.
QStringList partGroupKeys();

bool operator==(const Part &a, const Part &b);
inline bool operator!=(const Part &a, const Part &b) { return !(a == b); }

QJsonObject partToJson(const Part &part);
// 'where' is the path of the object for error messages. After a failure
// (see reader.ok()) the result is not meaningful.
Part partFromJson(const QJsonObject &object, const QString &where, JsonReader &reader);

} // namespace ppcb
