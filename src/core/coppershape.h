#pragma once

#include "board.h"

#include <QLineF>
#include <QPointF>
#include <QPolygonF>

#include <optional>

namespace ppcb {

// Copper as the checks measure it (DRC, the autorouter, the shorting check,
// spreading), in millimetres: a core grown by 'radius' all round. The core
// is a point (a round pad, a via, a hole), a line (a track, an oval pad
// along its length) or a rectangle with its sides along the board's axes
// (a rectangular pad, with no radius): the copper the files for the
// factory hold, corners and all.
struct CopperShape
{
    // One, two or four corners, a rectangle's going round.
    QPolygonF core;
    double radius = 0;

    // The line 'from'-'to' with round ends of 'radius'; a point when they
    // are one.
    static CopperShape line(const QPointF &from, const QPointF &to, double radius);
    // Round copper about 'at', 'diameter' across (nanometres): a via, the
    // pad of a wire link or the ring of a hole.
    static CopperShape round(const Point &at, Coord diameter);
};

// The nearest points of the pieces 'a'-'b' and 'c'-'d'; where they cross,
// that point twice.
QLineF piecesNearest(const QPointF &a, const QPointF &b, const QPointF &c, const QPointF &d);
// The nearest points of the cores of 'a' and 'b', the first on 'a'; where
// they overlap, a point of both twice.
QLineF copperNearest(const CopperShape &a, const CopperShape &b);
// How far apart the copper of 'a' and 'b' is, edge to edge: 0 or less when
// they touch or overlap.
double copperApart(const CopperShape &a, const CopperShape &b);
// How far 'at' is from the core of 'shape': 0 on or in it.
double coreDistance(const CopperShape &shape, const QPointF &at);
// Where 'shape' has room in common with 'area': a corner of its core
// inside, a corner of the area inside its core, else a point of the edge
// of the area it comes over; nothing when they keep apart.
std::optional<QPointF> copperInArea(const QPolygonF &area, const CopperShape &shape);

// The copper of 'pad' where its footprint has it: a rectangle for a
// rectangular pad, else its long axis with round ends.
CopperShape padCopper(const Pad &pad);
// The same on the board, for 'pad' of the footprint of 'placement'.
CopperShape placedPadCopper(const Placement &placement, const Pad &pad);

} // namespace ppcb
