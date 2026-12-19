#pragma once

#include "project.h"

#include <QSet>

#include <functional>

namespace ppcb {

// Placing the parts of the board by the program. The parts to place
// (partsToPlace()) are taken off the board and put back one by one, each
// where its connections come out shortest; then they are shifted, turned
// and swapped while that makes the board better (simulated annealing).
// Better is: the channels of a repeated circuit (repeatedChannels()) laid
// out alike, in a row or a column; parts in rows and columns, those of one
// footprint turned alike; a shorter ratsnest, fewer of its lines crossing
// lines of other nets or running into their pads, the nets of many pads,
// such as the ground, counting for less; room between parts; pads of parts
// room for tracks from the edge, and connectors and wire pads near the edge
// of the board: neighbours on the sheet and the two of the supply side by
// side and, when no part stays on the board, those at the left of the sheet
// at the left edge, those at the right at the right one. That is done
// several times, the parts put down in another order each time, and each
// placing is routed on trial (autorouted()): the one that found room for
// most parts, then the one left with the fewest unrouted connections, then
// with the fewest wire links and vias and the best by the measure above, is
// kept, without the trial tracks. A trial that does too much work
// (TrialWork) counts as worse than any; when the first does, no more are
// made, and the placing best by that measure is kept. Each part's body
// (placementBodyRect(): its texts may stand over others) stays wholly
// inside the outline, as far from its edge as the rules keep copper; parts
// keep a small gap between them, and one that a track fits through, at
// least NEW_PLACEMENT_GAP, where there is room; they keep off the parts
// that stay, the holes, tracks, vias and wire links; between copper of two
// nets, at least the clearance their classes ask, as DRC does, each pad by
// the class of its own net. A part turns by quarters and keeps its side;
// its pad 1 lands on the board's grid. The tracks of the parts moved are
// taken up (tracksOfPads()), and those of the parts that were to be placed
// but keep their place only where a part placed comes too near them. The
// outline is never changed.

// The placements 'design' places: every one not locked that does not lie
// wholly inside the outline, and those of 'chosen' that are not locked.
// Placements whose footprint the library lacks are none of them.
QSet<ObjectId> partsToPlace(const Design &design, const QSet<ObjectId> &chosen);

struct AutoplaceResult
{
    Board board;
    // The parts placed on the board, and those there was no room for,
    // packed beside it (withPlacementsPacked()). A part chosen on the board
    // that gets no new place, or that a stop comes before, keeps the one it
    // had and is neither; a part placed over such a one gives way to it.
    int placed = 0;
    int left = 0;
    // Stopped by 'progress' before the end: the best placing tried by then
    // stays, else the one being made, its parts not yet placed beside the
    // board.
    bool stopped = false;
};

// The work a trial routing is given, counted in the questions it asks
// 'progress' (every GRID_KEEP_GOING_EVERY grid points a search expands, and
// before each connection), so that it is the same on any machine: the
// first trial 'most', a later one twice the least a finished one took, no
// less than 'least' and no more than 'most'. Measured on the author's
// (fast) machine, 2026-12-10, autoplacing every part of the projects at
// hand: a trial asks 0.55 to 3.4 questions a millisecond, the slowest rate
// on the largest board (elochka, 54 parts: 1193 to 2232 questions, 1.4 to
// 3.7 s a trial). The defaults are about 5 and 2.5 seconds there at that
// rate, so about 10 and 5 on a machine half as fast; every trial measured
// finishes within them.
constexpr qint64 TRIAL_MOST_WORK = 3000;
constexpr qint64 TRIAL_LEAST_WORK = 1500;
struct TrialWork
{
    qint64 most = TRIAL_MOST_WORK;
    qint64 least = TRIAL_LEAST_WORK;
};

// What the placings of one run are chosen by, the first that differs: the
// parts without room, the connections the trial left unrouted (none without
// a trial: it does not see those of parts beside the board), and the wire
// links, the vias and the measure above together.
struct PlacingScore
{
    int withoutRoom = 0;
    int unrouted = 0;
    double rest = 0;
};
bool betterPlacing(const PlacingScore &a, const PlacingScore &b);

// The board of 'design' with the parts partsToPlace() gives placed; the
// board as it is when there are none or the outline is missing or wrong
// (outlineProblem()). The texts of the parts placed are put clear
// (withTextsClear()). 'progress', when set, is told how far it is, of
// a whole that does not change; false stops it. The same design gives the
// same board.
AutoplaceResult autoplaced(const Design &design, const QSet<ObjectId> &chosen,
                           const std::function<bool(int done, int total)> &progress = {},
                           const TrialWork &work = {});

} // namespace ppcb
