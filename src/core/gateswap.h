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
// line with the schematic (boardUpdatedFromSchematic()). Tracks are left as
// they are.
Design withGatesSwapped(const Design &design, const ObjectId &a, const ObjectId &b,
                        bool updateBoard);

// The board is in line with the schematic: updating it would change
// nothing. Only then does a swap update it, so that it brings in nothing
// but the swap.
bool boardInLine(const Design &design);

// 'placement' turned by 180 degrees so that the two pads of its footprint
// change places, its texts staying where they are.
Placement turnedOver(const Placement &placement, const Library &library);

// What shortening the connections did.
struct Shortened
{
    Design design;
    // Gates swapped, parts of two pads turned over.
    int swaps = 0;
    int turns = 0;
};

// 'design', its board in line with the schematic (boardInLine()), with its
// connections shortened one change at a time, each time the one that
// shortens the ratsnest the most, while one does: two gates swapped, or a
// part of two pads that may change places (Symbol::swappablePins), such as
// a resistor, turned over (turnedOver()). Gates and parts with a track on a
// pad of theirs stay, and so do locked parts. 'keepGoing', when set, is
// asked between trials with the swaps and the turns made so far: false
// stops it with what is done.
Shortened connectionsShortened(const Design &design,
                               const std::function<bool(int swaps, int turns)> &keepGoing = {});

} // namespace ppcb
