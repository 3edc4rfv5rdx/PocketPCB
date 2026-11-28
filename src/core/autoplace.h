#pragma once

#include "project.h"

#include <QSet>

#include <functional>

namespace ppcb {

// Placing the parts of the board by the program. The parts to place
// (partsToPlace()) are taken off the board and put back one by one, the
// one with most connections to what stands there first, each where its
// connections come out shortest; then they are shifted, turned and swapped
// while that makes the board better (simulated annealing). Better is: a
// shorter ratsnest, fewer of its lines crossing lines of other nets (each
// a wire link or a via later), connectors and wire pads near the edge of
// the board, and, a little, the parts near the middle of the board. Each
// part stays wholly inside the outline, as far from its edge as the rules
// keep copper; parts keep a gap between them that a track fits through,
// at least NEW_PLACEMENT_GAP, and keep off the parts that stay, the
// holes, tracks, vias and wire links. A part turns by quarters and keeps
// its side; its pad 1 lands on the board's grid. The tracks of the parts
// placed are taken up (tracksOfPads()). The outline is never changed.

// The placements 'design' places: those of 'chosen' that are not locked,
// when some are chosen; else every one not locked that does not lie
// wholly inside the outline. Placements whose footprint the library
// lacks are none of them.
QSet<ObjectId> partsToPlace(const Design &design, const QSet<ObjectId> &chosen);

struct AutoplaceResult
{
    Board board;
    // The parts placed on the board, and those there was no room for,
    // packed beside it (withPlacementsPacked()).
    int placed = 0;
    int left = 0;
    // Stopped by 'progress' before the end; what was placed then stays.
    bool stopped = false;
};

// The board of 'design' with the parts partsToPlace() gives placed; the
// board as it is when there are none or the outline is missing or wrong
// (outlineProblem()). 'progress', when set, is told how far it is, of a
// whole that does not change; false stops it. The same design gives the
// same board.
AutoplaceResult autoplaced(const Design &design, const QSet<ObjectId> &chosen,
                           const std::function<bool(int done, int total)> &progress = {});

} // namespace ppcb
