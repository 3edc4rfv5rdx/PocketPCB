#pragma once

#include "project.h"

#include <QList>
#include <QString>

namespace ppcb {

// The design rules check of the board: what the copper, the holes and the
// tracks of the board break of the project's rules (Rules), each at the
// level the rules give it; a check set Off finds nothing.

enum class DrcKind {
    // Copper of two nets touching or overlapping, on a side both are on;
    // always an error. Copper of no net counts as a net of its own.
    Short,
    // Copper of two nets nearer than the clearance of their classes, the
    // larger of the two; or copper nearer than it to a hole without a pad.
    Clearance,
    // Copper nearer to the edge of the board or of a slot than the edge
    // clearance, or off the board.
    EdgeClearance,
    // The copper round the hole of a pad, a via, a wire link's pad or a
    // mounting hole's ring narrower than the rules allow.
    AnnularRing,
    // A track narrower than its net's class asks for.
    ClassWidth,
    // A track narrower than the smallest of the rules' track widths.
    MinimumWidth,
    // Holes of a diameter not in the drill set, when only those may be
    // used (Rules::drillsOnly): one problem for each diameter; a warning.
    DrillNotInSet,
    // A placement whose pads all lie out of the outline: one problem for it,
    // and its pads are left out of the other checks; a warning.
    OffBoard,
    // A connection of the ratsnest still to be laid; a warning.
    Unrouted,
    // Copper, or the body of a part, in a keep-out area on its side; always
    // an error. Its items: what is there, then the area.
    KeepOut,
    // A slot narrower than a mill (SLOT_MIN_WIDTH) somewhere; a warning.
    SlotWidth,
    // A slot not wholly inside the outline: crossing or touching it, or
    // off the board; always an error.
    SlotOutside,
    // Two copper areas of other nets, or of no net, overlapping on a side
    // both are on; always an error. The fill of the later one keeps off the
    // other's, so the board shorts nothing, but neither fills as drawn.
    AreasOverlap,
};

// Copper or a hole a problem is about.
struct DrcItem
{
    enum class Kind { Pad, Track, Via, LinkPad, HolePad, Hole, Part, KeepOut, Slot, Area };
    Kind kind = Kind::Track;
    // The track, via, wire link, mounting hole, keep-out area, slot, copper
    // area, or for a pad or a part, placement.
    ObjectId id;
    // The pad's designator and number ("R1.2"), a wire link's or a part's
    // designator, else empty.
    QString name;
    QString net;
};

struct DrcProblem
{
    DrcKind kind = DrcKind::Short;
    // An error, else a warning.
    bool error = true;
    // Where to look on the board: between the two items, at the narrow
    // place, the hole, the middle of a connection.
    Point at;
    // What it is about: two items for Short, Clearance and AreasOverlap,
    // one for most,
    // none for DrillNotInSet and Unrouted.
    QList<DrcItem> items;
    // What there is and what the rules ask for, in nanometres: the gap and
    // the clearance, the width, the ring; the diameter for DrillNotInSet;
    // the slot's width and a mill's for SlotWidth.
    Coord actual = 0;
    Coord required = 0;
    // The holes of that diameter, for DrillNotInSet.
    int count = 0;
    // For OffBoard, the placement's designator; for Unrouted, the net.
    QString name;
};

// The problems of the board of 'design', errors first, then by kind in the
// order of DrcKind, then from the top left.
QList<DrcProblem> drcProblems(const Design &design);

} // namespace ppcb
