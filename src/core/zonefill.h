#pragma once

#include "project.h"

#include <QList>
#include <QPainterPath>
#include <QPolygonF>

#include <vector>

namespace ppcb {

// The copper of the copper areas (Zone) as it is made. Each area is cut to
// the board's outline less the rules' edge clearance, less the keep-out
// areas on its side, and kept off the
// copper of other nets, and off holes without a pad, by the larger of its
// own clearance and that of their nets' classes. The pads of parts and of
// wire links on its net stand in a gap as wide, joined to it across the
// gap by thermal reliefs: a spoke each way, as wide as a track of its net;
// its tracks, vias and the rings of holes are in it solid. Of two areas of
// other nets (or of no net) that overlap, the one later in the list keeps
// off the fill of the other by the same gap. Of what is left
// only the pieces that reach copper of its net are kept; an area of no net,
// or one no piece of which reaches its net yet, keeps all of them.

// A piece of a fill apart from the others: its outer edge and the holes in
// it, in millimetres.
struct FillPiece
{
    QPolygonF outer;
    QList<QPolygonF> holes;
    // The piece as a path, filled odd-even.
    QPainterPath path() const;
    // 'at' (millimetres) lies in the copper of the piece.
    bool contains(const QPointF &at) const;
    // contains() for each of the points at 'xs', ascending, of the row 'y'.
    // Asked of a whole grid, it goes over the edges once a row, not once a
    // point.
    std::vector<char> containsRow(double y, const std::vector<double> &xs) const;
};
// The pieces of 'copper', a path of edges that neither cross nor overlap
// (as QPainterPath::simplified() leaves them).
QList<FillPiece> fillPieces(const QPainterPath &copper);

struct ZoneFill
{
    ObjectId zone;
    BoardSide side = BoardSide::Top;
    QString net;
    // In millimetres, filled odd-even: all its pieces.
    QPainterPath copper;
    QList<FillPiece> pieces;
};

// The fills of the copper areas of the board of 'design', in the order of
// the areas; an area on a side without copper, or of which nothing is
// left, has none.
QList<ZoneFill> zoneFills(const Design &design);

// 'at' lies in the copper of 'fills' of the net 'net' on 'side': the end of a
// track or a via of that net there is joined by it, as ratsnest() has it.
// No fill of no net joins.
bool joinedByFill(const QList<ZoneFill> &fills, const QString &net, BoardSide side,
                  const Point &at);

// zoneFills() made again only when the design has changed since.
class ZoneFillCache
{
public:
    const QList<ZoneFill> &fills(const Design &design);

private:
    bool m_made = false;
    Design m_design;
    QList<ZoneFill> m_fills;
};

} // namespace ppcb
