#include "boardcopper.h"

#include "paint.h"
#include "project.h"
#include "ratsnest.h"
#include "trackedit.h"

#include <QPainterPath>

#include <algorithm>

namespace ppcb {

namespace {

const int QUARTER_TURN = 90;

// True when a placement turned by 'rotation' lays its pads' X along the
// board's Y.
bool turnedAcross(int rotation)
{
    return ((rotation / QUARTER_TURN) % 2) != 0;
}

// holeReach() of 'pad' of the footprint of 'placement', on the board.
Point placedHoleReach(const Placement &placement, const Pad &pad)
{
    return placedPadPoint(placement, pad.at + holeReach(pad)) - placedPadPoint(placement, pad.at);
}

} // namespace

QList<CopperPad> copperPads(const Board &board, const Library &library, BoardSide side)
{
    QList<CopperPad> pads;
    for (const Placement &placement : board.placements) {
        const Footprint *footprint = library.findFootprint(placement.footprint);
        if (footprint == nullptr)
            continue;
        const bool across = turnedAcross(placement.rotation);
        for (const Pad &pad : footprint->pads) {
            if (!copperOn(padCopperSides(pad.layers, placement.side), side))
                continue;
            CopperPad copper;
            copper.kind = CopperPad::Kind::Part;
            copper.at = placedPadPoint(placement, pad.at);
            copper.shape = pad.shape;
            copper.sizeX = across ? pad.sizeY : pad.sizeX;
            copper.sizeY = across ? pad.sizeX : pad.sizeY;
            copper.drill = pad.hole;
            copper.drillReach = placedHoleReach(placement, pad);
            copper.net = placement.padNets.value(pad.number);
            pads.append(copper);
        }
    }
    const auto round = [](CopperPad::Kind kind, const Point &at, Coord size, Coord drill,
                          const QString &net) {
        CopperPad copper;
        copper.kind = kind;
        copper.at = at;
        copper.sizeX = copper.sizeY = size;
        copper.drill = drill;
        copper.net = net;
        return copper;
    };
    for (const Via &via : board.vias)
        pads.append(round(CopperPad::Kind::Via, via.at, via.size, via.drill, via.net));
    if (copperOn(board.copper, side)) {
        for (const WireLink &link : board.links) {
            for (const Point &end : {link.from, link.to})
                pads.append(
                    round(CopperPad::Kind::Link, end, link.size, link.drill, link.net));
        }
    }
    for (const MountingHole &hole : board.holes) {
        if (hole.ring > 0 && holePadOn(board, hole, side))
            pads.append(round(CopperPad::Kind::Hole, hole.at, holeOuterDiameter(hole),
                              hole.drill, hole.net));
    }
    return pads;
}

QSet<ObjectId> placementsOffBoard(const Board &board, const Library &library)
{
    QSet<ObjectId> off;
    const QPainterPath edge = boardEdgePath(board);
    if (edge.isEmpty())
        return off;
    for (const Placement &placement : board.placements) {
        const Footprint *footprint = library.findFootprint(placement.footprint);
        if (footprint == nullptr || footprint->pads.isEmpty())
            continue;
        const bool onBoard =
            std::any_of(footprint->pads.cbegin(), footprint->pads.cend(), [&](const Pad &pad) {
                return edge.contains(toMm(placedPadPoint(placement, pad.at)));
            });
        if (!onBoard)
            off.insert(placement.id);
    }
    return off;
}

Design designAsMade(const Design &design)
{
    Design made = design;
    const QSet<ObjectId> off = placementsOffBoard(design.board, design.library);
    made.board.placements.removeIf(
        [&off](const Placement &placement) { return off.contains(placement.id); });
    return made;
}

QList<DrillHole> drillHoles(const Board &board, const Library &library, const Rules &rules)
{
    QList<DrillHole> holes;
    const auto add = [&holes, &rules](const Point &at, Coord diameter, bool plated,
                                      const Point &reach = Point()) {
        if (diameter > 0)
            holes.append(DrillHole{at, drilledDiameter(diameter, rules), plated, reach});
    };
    for (const Placement &placement : board.placements) {
        const Footprint *footprint = library.findFootprint(placement.footprint);
        if (footprint == nullptr)
            continue;
        for (const Pad &pad : footprint->pads)
            add(placedPadPoint(placement, pad.at), pad.hole, true,
                placedHoleReach(placement, pad));
    }
    for (const Via &via : board.vias)
        add(via.at, via.drill, true);
    for (const WireLink &link : board.links) {
        add(link.from, link.drill, true);
        add(link.to, link.drill, true);
    }
    for (const MountingHole &hole : board.holes)
        add(hole.at, hole.drill, hole.plated);
    return holes;
}

Coord holeExtent(const MountingHole &hole, const Rules &rules)
{
    return hole.ring > 0 ? holeOuterDiameter(hole) : drilledDiameter(hole.drill, rules);
}

bool holesMeet(const DrillHole &a, const DrillHole &b)
{
    return piecesApart(toMm(a.at - a.reach), toMm(a.at + a.reach), toMm(b.at - b.reach),
                       toMm(b.at + b.reach))
           < nmToMm(a.diameter + b.diameter) / 2;
}

QMap<Coord, int> drillCounts(const QList<DrillHole> &holes)
{
    QMap<Coord, int> counts;
    for (const DrillHole &hole : holes) {
        if (!hole.isOval())
            ++counts[hole.diameter];
    }
    return counts;
}

QMap<QPair<Coord, Coord>, int> ovalDrillCounts(const QList<DrillHole> &holes)
{
    QMap<QPair<Coord, Coord>, int> counts;
    for (const DrillHole &hole : holes) {
        if (hole.isOval())
            ++counts[qMakePair(hole.diameter, hole.length())];
    }
    return counts;
}

Coord drilledDiameter(Coord diameter, const Rules &rules)
{
    if (!rules.drillsOnly)
        return diameter;
    for (const Coord drill : rules.drills) {
        if (drill >= diameter)
            return drill;
    }
    return diameter;
}

} // namespace ppcb
