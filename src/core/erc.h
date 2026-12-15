#pragma once

#include "library.h"
#include "netlist.h"
#include "project.h"
#include "schematic.h"

#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

namespace ppcb {

// The electrical rules check of a schematic: what is likely a mistake.

enum class ErcKind {
    // A component whose part has a value (not Part::noValue) with none given.
    EmptyValue,
    // A component with no designator, about its part's library name: on the
    // board and in the bill of materials it cannot be told, and units of
    // parts of several with none are taken for one chip.
    EmptyDesignator,
    // A designator two or more components have; one problem for each of them.
    // The units of a part of several share theirs: only two of one unit, or
    // a component of another part, repeat it.
    DuplicateDesignator,
    // A designator a component has and a wire link of the board has too;
    // one problem for each such component.
    LinkDesignator,
    // A unit of a part of several that no component of its designator is:
    // marked at the group's leader (unitLeaders()), about the unit ("DA1.3").
    // Its unused inputs still want tying.
    MissingUnit,
    // The same for a unit of the supply pins (Symbol::supplyUnit).
    MissingPowerUnit,
    // A pin of a component joined to no other pin, with no name on its net
    // and no no-connect mark; unless its wire is UnlabelledBusWire's.
    UnconnectedPin,
    // An end of a wire on a bus, its net given no name by a label or a power
    // symbol: a bus joins nothing, so the wire goes nowhere past it. Marked
    // at that end, about the wire, the pins of its net as subject ("LED1.K"),
    // which is empty when it has none.
    UnlabelledBusWire,
    // A pin of an off-board component on a net that reaches the board,
    // a pin of a component on the board being on it, whose wiring off the
    // board (past branches and other off-board pins) leads to no pin of a
    // connector on the board (a header, a wire pad), or meets another pin
    // on the board first: its wire has no contact of its own. A label or a
    // power symbol joins the net, not the wire.
    OffBoardPinWithoutConnector,
    // A no-connect mark on no pin of a component, or on a pin that is joined
    // to another pin or to a named net.
    MisplacedNoConnect,
    // A label that lies on no wire and no pin.
    LooseLabel,
    // An end of a wire that lies on no pin, no other wire, no bus and no
    // label: a piece of wire left behind.
    LooseWireEnd,
    // A stretch of wire lying along another, or along the same wire going
    // back over itself: one of them is likely a piece left behind. One
    // problem for each two segments, marked at the middle of the stretch
    // and about the wire that comes later.
    OverlappingWires,
    // A wire lying along the line of a component's pin, sharing more than
    // its end: likely a piece left behind. One problem for each segment and
    // pin, marked at the middle of the stretch, about the wire, the pin
    // ("R1.2") as subject.
    WireAlongPin,
    // Wires closing a loop: a segment between two points the wires already
    // lead between another way. Marked at the middle of the segment that
    // closes it, about its wire. Wires lying on each other are left to
    // OverlappingWires.
    WireLoop,
    // A component with two pins, both on one net: shorted.
    ShortedComponent,
    // A net given two or more names by its labels and power symbols.
    TwoNames,
    // A name of the table of nets (see NetByPins) with a class that no net
    // holds a pin of any more: its class is kept for nothing.
    LostTableName,
    // A label or a power symbol giving a net a name that the table of nets
    // gives another net.
    NameOfAnotherNet,
    // The checks by the types of pins (PinType), on a net with two or more
    // pins or a name: marked at its first pin of those named in the
    // subject ("DD1.3, DD2.6"), about that pin's component.
    // Two outputs or power outputs, or one and an open collector.
    JoinedOutputs,
    // A power input (a chip's supply pin) and an output: about both.
    PowerPinOnOutput,
    // Power inputs with no power symbol and no power output on their net,
    // unless it is said of PowerPinOnOutput: about the power inputs.
    UnpoweredPowerPin,
    // Inputs on a net of only inputs and unused pins, with no power
    // symbol: about the inputs.
    UndrivenInputs,
    // An unused pin (PinType::Unused) joined to another pin or a name; one
    // problem for each, about the pin. One joined to nothing is no
    // UnconnectedPin.
    ConnectedUnusedPin,
    // A group of pins given a class (Project::pinGroups) whose pins are on
    // more than one net: the wires between them were cut. About the class.
    SplitPinGroup,
};

struct ErcProblem
{
    ErcKind kind = ErcKind::EmptyValue;
    // The sheet it is on and the point to mark there; -1 for one of the
    // project as a whole, which has no point.
    int sheet = -1;
    Point at;
    // What to choose on the sheet to show it.
    ObjectId object;
    // What it is about, for the message: a designator ("R1"), a pin
    // ("R1.2"), a label's text or the names of a net ("VCC, +5V").
    QString subject;
};

bool operator==(const ErcProblem &a, const ErcProblem &b);

// Whether a problem of 'kind' is an error, which leaves the board wrong (a
// pin joined to nothing, a short, a net named twice), else a warning, which
// may be meant (an empty value, a loose piece of wire, a loop).
bool ercIsError(ErcKind kind);

// The problems of 'schematic' drawn with 'library', 'all' being its nets
// (see nets()) in 'project', the designators of the wire links of its
// board being 'links' (linkDesignators()): sheet by sheet, in the order of
// the kinds above, then those of the project as a whole.
QList<ErcProblem> checkSchematic(const Schematic &schematic, const Library &library,
                                 const Project &project, const QList<Net> &all,
                                 const QStringList &links);

} // namespace ppcb
