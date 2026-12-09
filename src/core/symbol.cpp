#include "symbol.h"

#include <QJsonArray>
#include <QSet>

namespace ppcb {

namespace {

const char KEY_GRAPHICS[] = "graphics";
const char KEY_PINS[] = "pins";
const char KEY_REF_AT[] = "refAt";
const char KEY_VALUE_AT[] = "valueAt";
const char KEY_SHOW_PIN_NUMBERS[] = "showPinNumbers";
const char KEY_SHOW_PIN_NAMES[] = "showPinNames";
const char KEY_POWER[] = "power";
const char KEY_HIDE_POWER_NAME[] = "hidePowerName";
const char KEY_SYMBOL_NAME[] = "name";
const char KEY_SWAPPABLE_PINS[] = "swappablePins";
const char KEY_SUPPLY_UNIT[] = "supplyUnit";

const char KEY_NUMBER[] = "number";
const char KEY_NAME[] = "name";
const char KEY_AT[] = "at";
const char KEY_SIDE[] = "side";
const char KEY_LENGTH[] = "length";
const char KEY_TYPE[] = "type";

// In the order of PinSide.
const QStringList &sideNames()
{
    static const QStringList names = {
        QStringLiteral("left"), QStringLiteral("right"), QStringLiteral("up"),
        QStringLiteral("down"),
    };
    return names;
}

// In the order of PinType.
const QStringList &typeNames()
{
    static const QStringList names = {
        QStringLiteral("passive"),       QStringLiteral("input"),
        QStringLiteral("output"),        QStringLiteral("bidirectional"),
        QStringLiteral("openCollector"), QStringLiteral("powerInput"),
        QStringLiteral("powerOutput"),   QStringLiteral("unused"),
    };
    return names;
}

QJsonObject pinToJson(const Pin &pin)
{
    QJsonObject object;
    object.insert(QLatin1String(KEY_NUMBER), pin.number);
    object.insert(QLatin1String(KEY_NAME), pin.name);
    object.insert(QLatin1String(KEY_AT), pointToJson(pin.at));
    object.insert(QLatin1String(KEY_SIDE), sideNames().at(int(pin.side)));
    object.insert(QLatin1String(KEY_LENGTH), mmToJson(pin.length));
    if (pin.type != PinType::Passive)
        object.insert(QLatin1String(KEY_TYPE), typeNames().at(int(pin.type)));
    return object;
}

Pin pinFromJson(const QJsonObject &object, const QString &where, JsonReader &reader)
{
    Pin pin;
    pin.number = reader.nonEmptyString(object, KEY_NUMBER, where);
    // Optional: no name when absent.
    if (object.contains(QLatin1String(KEY_NAME)))
        pin.name = reader.string(object, KEY_NAME, where);
    pin.at = reader.point(object, KEY_AT, where);
    pin.side = PinSide(reader.choice(object, KEY_SIDE, where, sideNames()));
    // Optional: the default length when absent.
    if (object.contains(QLatin1String(KEY_LENGTH)))
        pin.length = reader.nonNegativeMm(object, KEY_LENGTH, where);
    // Optional: passive when absent.
    if (object.contains(QLatin1String(KEY_TYPE)))
        pin.type = PinType(reader.choice(object, KEY_TYPE, where, typeNames()));

    if (reader.ok() && (pin.at.x % PIN_GRID != 0 || pin.at.y % PIN_GRID != 0))
        reader.fail(JsonReader::pathOf(where, KEY_AT), JsonReader::tr("the pin is not on the pin grid"));
    return pin;
}

} // namespace

bool operator==(const Pin &a, const Pin &b)
{
    return a.number == b.number && a.name == b.name && a.at == b.at && a.side == b.side
           && a.length == b.length && a.type == b.type;
}

PinType pinType(const Symbol &symbol, const QString &number)
{
    for (const Pin &pin : symbol.pins) {
        if (pin.number == number)
            return pin.type;
    }
    return PinType::Passive;
}

bool operator==(const Symbol &a, const Symbol &b)
{
    return a.graphics == b.graphics && a.pins == b.pins && a.refAt == b.refAt
           && a.valueAt == b.valueAt && a.showPinNumbers == b.showPinNumbers
           && a.showPinNames == b.showPinNames && a.power == b.power
           && a.hidePowerName == b.hidePowerName && a.name == b.name
           && a.swappablePins == b.swappablePins && a.supplyUnit == b.supplyUnit;
}

QJsonObject symbolToJson(const Symbol &symbol)
{
    QJsonArray graphics;
    for (const Graphic &graphic : symbol.graphics)
        graphics.append(graphicToJson(graphic));
    QJsonArray pins;
    for (const Pin &pin : symbol.pins)
        pins.append(pinToJson(pin));

    QJsonObject object;
    object.insert(QLatin1String(KEY_GRAPHICS), graphics);
    object.insert(QLatin1String(KEY_PINS), pins);
    object.insert(QLatin1String(KEY_REF_AT), pointToJson(symbol.refAt));
    object.insert(QLatin1String(KEY_VALUE_AT), pointToJson(symbol.valueAt));
    object.insert(QLatin1String(KEY_SHOW_PIN_NUMBERS), symbol.showPinNumbers);
    object.insert(QLatin1String(KEY_SHOW_PIN_NAMES), symbol.showPinNames);
    if (!symbol.swappablePins.isEmpty()) {
        QJsonArray groups;
        for (const QStringList &group : symbol.swappablePins)
            groups.append(QJsonArray::fromStringList(group));
        object.insert(QLatin1String(KEY_SWAPPABLE_PINS), groups);
    }
    if (symbol.supplyUnit)
        object.insert(QLatin1String(KEY_SUPPLY_UNIT), true);
    // Only power symbols have these.
    if (symbol.isPower()) {
        object.insert(QLatin1String(KEY_POWER), symbol.power);
        object.insert(QLatin1String(KEY_HIDE_POWER_NAME), symbol.hidePowerName);
        QJsonObject names;
        for (auto it = symbol.name.constBegin(); it != symbol.name.constEnd(); ++it)
            names.insert(it.key(), it.value());
        object.insert(QLatin1String(KEY_SYMBOL_NAME), names);
    }
    return object;
}

Symbol symbolFromJson(const QJsonObject &object, const QString &where, JsonReader &reader)
{
    Symbol symbol;

    const QList<QJsonObject> graphics = reader.objectList(object, KEY_GRAPHICS, where);
    const QString graphicsWhere = JsonReader::pathOf(where, KEY_GRAPHICS);
    for (int i = 0; i < graphics.size(); ++i) {
        symbol.graphics.append(
            graphicFromJson(graphics.at(i), JsonReader::pathOf(graphicsWhere, i), reader));
    }

    const QList<QJsonObject> pins = reader.objectList(object, KEY_PINS, where);
    const QString pinsWhere = JsonReader::pathOf(where, KEY_PINS);
    QSet<QString> numbers;
    for (int i = 0; i < pins.size(); ++i) {
        const QString pinWhere = JsonReader::pathOf(pinsWhere, i);
        const Pin pin = pinFromJson(pins.at(i), pinWhere, reader);
        if (reader.ok() && numbers.contains(pin.number)) {
            reader.fail(JsonReader::pathOf(pinWhere, KEY_NUMBER),
                        JsonReader::tr("the pin number is used twice"));
        }
        numbers.insert(pin.number);
        symbol.pins.append(pin);
    }

    symbol.refAt = reader.point(object, KEY_REF_AT, where);
    symbol.valueAt = reader.point(object, KEY_VALUE_AT, where);
    // Optional: shown when absent.
    if (object.contains(QLatin1String(KEY_SHOW_PIN_NUMBERS)))
        symbol.showPinNumbers = reader.boolean(object, KEY_SHOW_PIN_NUMBERS, where);
    if (object.contains(QLatin1String(KEY_SHOW_PIN_NAMES)))
        symbol.showPinNames = reader.boolean(object, KEY_SHOW_PIN_NAMES, where);
    // Optional: no pins swap when absent.
    if (object.contains(QLatin1String(KEY_SWAPPABLE_PINS))) {
        const QJsonArray groups = reader.array(object, KEY_SWAPPABLE_PINS, where);
        const QString groupsWhere = JsonReader::pathOf(where, KEY_SWAPPABLE_PINS);
        QSet<QString> taken;
        for (int i = 0; reader.ok() && i < groups.size(); ++i) {
            QStringList group;
            bool fine = groups.at(i).isArray() && groups.at(i).toArray().size() >= 2;
            for (const QJsonValue &value : groups.at(i).toArray()) {
                const QString number = value.toString();
                fine = fine && value.isString() && numbers.contains(number)
                       && !taken.contains(number);
                taken.insert(number);
                group.append(number);
            }
            if (!fine) {
                reader.fail(JsonReader::pathOf(groupsWhere, i),
                            JsonReader::tr("two or more pin numbers of the symbol are expected, "
                                           "none in two groups"));
            }
            symbol.swappablePins.append(group);
        }
    }
    // Optional: not a supply unit when absent.
    if (object.contains(QLatin1String(KEY_SUPPLY_UNIT)))
        symbol.supplyUnit = reader.boolean(object, KEY_SUPPLY_UNIT, where);
    // Optional: a symbol of a part when absent.
    if (object.contains(QLatin1String(KEY_POWER))) {
        symbol.power = reader.nonEmptyString(object, KEY_POWER, where);
        if (object.contains(QLatin1String(KEY_HIDE_POWER_NAME)))
            symbol.hidePowerName = reader.boolean(object, KEY_HIDE_POWER_NAME, where);
        if (object.contains(QLatin1String(KEY_SYMBOL_NAME)))
            symbol.name = reader.nameMap(object, KEY_SYMBOL_NAME, where);
        if (reader.ok() && (symbol.pins.size() != 1 || symbol.pins.first().at != Point())) {
            reader.fail(JsonReader::pathOf(where, KEY_PINS),
                        JsonReader::tr("a power symbol has one pin, at its origin"));
        }
        if (reader.ok() && symbol.supplyUnit) {
            reader.fail(JsonReader::pathOf(where, KEY_SUPPLY_UNIT),
                        JsonReader::tr("a power symbol is not a unit of a part"));
        }
    }
    return symbol;
}

} // namespace ppcb
