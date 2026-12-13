#pragma once

#include "project.h"

#include <QString>

#include <functional>

namespace ppcb {

// Gate swapping: two units of parts of several (Part::units) that are drawn
// alike change places, so that the connections on the board come out
// shorter. Each symbol stays on the sheet with its wires; it takes the
// other's designator and unit, and with them its pins' numbers, so its nets
// go to the other gate's pads. Gates of one chip or of two chips of the same
// part, footprint and value swap; the placements stay where they are.

// Why two components cannot swap, or nothing when they can.
enum class GateSwapProblem {
    None,
    // Not two units of parts of several, of one part, footprint and value.
    NotAlike,
    // Their units are drawn differently, such as a gate and the power unit.
    OtherShape,
    // The same unit of the same chip.
    Same,
};
GateSwapProblem gateSwapProblem(const Design &design, const ObjectId &a, const ObjectId &b);

// 'design' with the components 'a' and 'b' swapped (gateSwapProblem() must
// find none): their designators and units exchanged, the placements tied to
// either tied to the other, and with 'updateBoard' the board brought in
// line with the schematic (boardUpdatedFromSchematic()), the tracks ending
// on a pad whose net changed taken back to the ratsnest with their runs
// (trackRun()), here and in the input swaps below. Here and in the input swaps below the lasting names of nets
// (Project::netsByPins) and the groups of pins (Project::pinGroups) follow
// the pins' new numbers, so that each net keeps its name, its class and the
// name on its copper, and each group its pins.
Design withGatesSwapped(const Design &design, const ObjectId &a, const ObjectId &b,
                        bool updateBoard);

// The board is in line with the schematic: updating it would change
// nothing, a footprint the library lacks being only said. Only then does a
// swap update it, so that it brings in nothing but the swap.
bool boardInLine(const Design &design);

// Input swapping: the pins of a component that may change places
// (Symbol::swappablePins), such as the inputs of a gate, take each other's
// numbers (Component::pinOrder); the wires stay where they are. A group
// that holds every pin of its symbol, the two ends of a resistor, is not
// one of inputs: such a part is turned over on the board instead.

// The groups of inputs of 'component' that may swap, each the indexes of
// its pins in the symbol; empty when it has none or no symbol.
QList<QList<int>> swappableInputs(const Design &design, const ObjectId &component);

// 'design' with the inputs of 'component' at the pin indexes 'a' and 'b',
// of one group of swappableInputs(), swapped, and with 'updateBoard' the
// board brought in line with the schematic.
Design withInputsSwapped(const Design &design, const ObjectId &component, int a, int b,
                         bool updateBoard);

// 'design' with each group of inputs of 'component' moved round by one:
// the number of the second pin on the first, of the third on the second,
// of the first on the last; two inputs swap.
Design withInputsTurnedRound(const Design &design, const ObjectId &component, bool updateBoard);

// 'placement' turned by 180 degrees so that the two pads of its footprint
// change places, its texts staying where they are.
Placement turnedOver(const Placement &placement, const Library &library);

// One change shortening the connections made.
struct ShortenStep
{
    enum class Kind { Gates, Inputs, Turn };
    Kind kind = Kind::Gates;
    // The gate or the part as it was before the change, with its unit when
    // its part has several ("DD1.1", "R5").
    QString part;
    // Gates: the other gate, as 'part'.
    QString other;
    // Inputs: the numbers the two pins had.
    QString pinA;
    QString pinB;
};

// What shortening the connections did.
struct Shortened
{
    Design design;
    // Gates swapped, parts of two pads turned over, inputs swapped.
    int swaps = 0;
    int turns = 0;
    int inputs = 0;
    // The changes, in the order made.
    QList<ShortenStep> steps;
    // How long the ratsnest is, in millimetres, before and after.
    double lengthBefore = 0;
    double lengthAfter = 0;
    // 'keepGoing' stopped it.
    bool stopped = false;
};

// 'design', its board in line with the schematic (boardInLine()), with its
// connections shortened one change at a time, each time the one that
// shortens the ratsnest the most, while one does: two gates swapped, two
// inputs of a gate swapped (swappableInputs()), or a part of two pads that
// may change places (Symbol::swappablePins), such as a resistor, turned
// over (turnedOver()) when it covers the same place so, unlike an upright
// one. Gates and parts with a track on a pad of theirs
// stay; locked parts are not turned over, but their gates and inputs may
// swap: Lock keeps a part's place, not its pins. 'keepGoing', when set, is asked between
// trials with what is done so far: false stops it with that.
Shortened connectionsShortened(const Design &design,
                               const std::function<bool(const Shortened &done)> &keepGoing = {});

} // namespace ppcb
