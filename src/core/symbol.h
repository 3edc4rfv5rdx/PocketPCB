#pragma once

#include "graphic.h"

#include <QList>
#include <QStringList>

namespace ppcb {

// Pins of every symbol sit on this grid (2.54 mm), so wires can reach them.
constexpr Coord PIN_GRID = 2540000;
// Pin length used when a file does not give one.
constexpr Coord DEFAULT_PIN_LENGTH = PIN_GRID;

// The side of the symbol a wire comes from.
enum class PinSide { Left, Right, Up, Down };

// What a pin does in the circuit, for ERC. A pin whose role depends on the
// circuit (a resistor's, a transistor's, a connector's) is passive, and ERC
// asks nothing of it but to be connected.
enum class PinType {
    Passive,
    Input,
    Output,
    // Both ways, a tri-state output included: never in conflict.
    Bidirectional,
    // Open collector or drain: several may share a net, an output may not.
    OpenCollector,
    // A supply pin of a chip: wants a power symbol or a power output.
    PowerInput,
    // A regulator's output: one per net, as an output.
    PowerOutput,
    // Not connected inside: needs no wire and no no-connect mark.
    Unused,
};

struct Pin
{
    // Connects the pin to the pad with the same number; unique in a symbol.
    QString number;
    // May be empty.
    QString name;
    // The point a wire connects to.
    Point at;
    PinSide side = PinSide::Left;
    // Length of the pin's line, drawn from 'at' towards the symbol body.
    Coord length = DEFAULT_PIN_LENGTH;
    PinType type = PinType::Passive;
};

bool operator==(const Pin &a, const Pin &b);
inline bool operator!=(const Pin &a, const Pin &b) { return !(a == b); }

// A schematic symbol. Coordinates are relative to the symbol's origin.
struct Symbol
{
    QList<Graphic> graphics;
    QList<Pin> pins;
    // Where the reference designator and the value are first placed.
    Point refAt;
    Point valueAt;
    // Off for parts like a resistor, where pin numbers and names say nothing.
    bool showPinNumbers = true;
    bool showPinNames = true;
    // Groups of pin numbers whose pins may change places, doing the same:
    // the two ends of a resistor, the inputs of a gate. Each group has two
    // or more pins of the symbol, none in two groups.
    QList<QStringList> swappablePins;
    // The unit of a part that holds only its supply pins (VCC and GND of a
    // chip of several gates): ERC calls it the power unit when no component
    // is it. Never on a power symbol.
    bool supplyUnit = false;

    // A power symbol (GND, +5V) when not empty: the net name it is placed
    // with. It has one pin, at its origin, and no part: it is placed by
    // itself and joins every power symbol of the same name into one net.
    // The net name is drawn at 'valueAt'; 'refAt' is not used.
    QString power;
    // The net name is not drawn while it is 'power': the usual ground.
    bool hidePowerName = false;
    // Name of a power symbol in the library panel, by interface language
    // code, as Part::name; may be empty.
    QMap<QString, QString> name;

    bool isPower() const { return !power.isEmpty(); }
    // As Part::displayName().
    QString displayName(const QStringList &languages, const QString &fallback) const
    {
        return localizedName(name, languages, fallback);
    }
};

// The type of the pin 'number' of 'symbol'; passive when it has none.
PinType pinType(const Symbol &symbol, const QString &number);

bool operator==(const Symbol &a, const Symbol &b);
inline bool operator!=(const Symbol &a, const Symbol &b) { return !(a == b); }

QJsonObject symbolToJson(const Symbol &symbol);
// 'where' is the path of the object for error messages. After a failure
// (see reader.ok()) the result is not meaningful.
Symbol symbolFromJson(const QJsonObject &object, const QString &where, JsonReader &reader);

} // namespace ppcb
