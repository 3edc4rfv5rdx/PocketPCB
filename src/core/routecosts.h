#pragma once

#include "project.h"

#include <QRectF>

#include <algorithm>
#include <cmath>

namespace ppcb {

// What a way of a track across the grid costs (GridRouteRules), shared by
// the autorouter and the tracks dragged round what is in their way.

// Its steps and its bends. Counted on the coarsest grid (ROUTE_STEP_MAX):
// on a finer one what is not a step costs as many more steps
// (scaledRouteCost()), as dear in millimetres.
inline constexpr int STRAIGHT_COST = 10;
inline constexpr int DIAGONAL_COST = 14;
inline constexpr int BEND45_COST = 2;
inline constexpr int BEND90_COST = 6;
// Room kept from the copper of other nets beyond the clearance when there is
// room for it, in millimetres, and what a step into it adds: tracks keep to
// the middle of the room they run in, as the author moves them by hand.
inline constexpr double SOFT_ROOM_MM = 1.0;
inline constexpr int CROWDED_COST = 6;
// The coarsest grid tracks are laid on, in nanometres: 0.635 mm.
inline constexpr Coord ROUTE_STEP_MAX = 635000;
// The step for the finest grid the board can be set to, and the most places
// of a grid finer than it: the memory must not hang on a number in the file.
inline constexpr Coord ROUTE_STEP_FINE = ROUTE_STEP_MAX / 2;
inline constexpr double ROUTE_FINE_PLACES = 2e6;

// The step of the grid the tracks of 'project' are laid on over 'region'
// (millimetres), with 'places' at each node (its sides by widths): half the
// board's step, no coarser than ROUTE_STEP_MAX, which every pitch of pads on
// the board's grids is a whole number of; ROUTE_STEP_FINE where a finer one
// would have more than ROUTE_FINE_PLACES.
inline Coord routeStep(const Project &project, const QRectF &region, int places)
{
    const Coord step = std::clamp<Coord>(project.boardGridStep / 2, 1, ROUTE_STEP_MAX);
    // In doubles: on the finest grids the number is past any integer.
    const double cell = nmToMm(step);
    const double all = (region.width() / cell) * (region.height() / cell) * places;
    return step < ROUTE_STEP_FINE && all > ROUTE_FINE_PLACES ? ROUTE_STEP_FINE : step;
}

// What is not a step, 'cost' on the grid of ROUTE_STEP_MAX, on the grid of
// 'step': as dear in millimetres.
inline int scaledRouteCost(int cost, Coord step)
{
    return int(std::llround(double(cost) * double(ROUTE_STEP_MAX) / double(step)));
}

} // namespace ppcb
