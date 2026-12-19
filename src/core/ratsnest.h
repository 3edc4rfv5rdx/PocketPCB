#pragma once

#include "board.h"
#include "library.h"
#include "project.h"
#include "zonefill.h"

#include <QList>
#include <QSet>

namespace ppcb {

// A line of the ratsnest: two pads of 'net' still to be joined, or a pad
// and a piece of a copper area's fill not joined to its net yet ('area':
// 'to' is the corner of the piece nearest to the pads of the net).
struct RatsnestLine
{
    Point from;
    Point to;
    QString net;
    bool area = false;
    // Between two pads of a group of pins (PinGroup): its class, which the
    // connection is laid in instead of the net's; empty for any other.
    QString netClass = {};
};
bool operator==(const RatsnestLine &a, const RatsnestLine &b);

// The groups of pins of a project (Project::pinGroups) and the classes they
// are laid in, for ratsnest().
struct PinGroups
{
    PinGroups() = default;
    // Those of 'project'.
    PinGroups(const Project &project)
        : groups(project.pinGroups)
        , classes(project.netClasses)
    {
    }
    QList<PinGroup> groups;
    QList<NetClass> classes;
};

// 'board', its pads drawn with 'library', with only the copper that carries
// a connection laid with tracks 'trackWidth' wide and vias 'viaSize' big:
// the tracks at least as wide, the narrower necks (Track::necked) whose
// ends both go on in that copper or on a pad, and the vias at least as big.
// The pads of a group of pins (PinGroup) count as joined in its class only
// through this copper.
Board copperAsWide(const Board &board, const Library &library, Coord trackWidth,
                   Coord viaSize);

// The lines that show which pads of the board are still to be joined: for
// every net, the shortest tree over the centres of its pads, each pad tied
// to the nearest one already in the tree, with no line between pads the
// copper joins already (copperGroups()). A net with one pad has none.
// A piece of 'fills' (zoneFills()) joins the copper of its net and side
// that lies in it: the middles of pads and vias, the ends of tracks; a
// piece that joins none of it is a point of the tree of its own.
// The pads of the pins of each of 'groups' on a net, two or more, are tied
// to each other first, by a tree of their own whose lines carry the group's
// class, as joined only by copper as wide as that class (copperAsWide()) or
// by a piece of a fill; the other points of the net are tied to the tree
// after, as to copper that joins them.
QList<RatsnestLine> ratsnest(const Board &board, const Library &library,
                             const QList<ZoneFill> &fills = {}, const PinGroups &groups = {});
// Which way each of 'lines' is bent when drawn as an arc: 1 to the left of
// its way from 'from' to 'to', -1 to the right. At a point where lines
// meet, each bends away from the line nearest to it in angle there, so that
// arcs from one pad part; where its two ends disagree, the end whose
// neighbour is nearer decides. A line meeting none bends left.
QList<int> ratsnestBends(const QList<RatsnestLine> &lines);

// How far the routing is: the connections still to be made (the lines of
// the ratsnest, with 'groups') and all there are, one fewer than the pads of each net; the
// pads of wire links are not counted, as they only join the others.
struct RoutingProgress
{
    int unrouted = 0;
    int total = 0;
};
RoutingProgress routingProgress(const Board &board, const Library &library,
                                const QList<ZoneFill> &fills = {}, const PinGroups &groups = {});

// A pad of the board on a net: its centre and its size, in nanometres.
struct NetPad
{
    Point at;
    Coord sizeX = 0;
    Coord sizeY = 0;
    QString net;
    // The sides of the board it has copper on.
    bool top = true;
    bool bottom = true;
    // A pad of a placement: the schematic component it stands for and the
    // pad's number, which is its pin's; none for the pad of a hole or of a
    // wire link.
    ObjectId component;
    QString number;
};
// The pads of the placements of 'board' that are on a net, then the pads
// of its mounting holes that are, then those at the ends of its wire links.
QList<NetPad> netPads(const Board &board, const Library &library);

// The group of copper each of 'pads' is in: pads joined by the tracks and
// vias of 'board' have one number, pads not joined different ones. A track
// joins what its ends lie on, on its side: a pad, a via, the end or the
// middle of a track; a via joins both sides, and a wire link the pads at
// its ends.
QList<int> copperGroups(const Board &board, const QList<NetPad> &pads);
// The same group for each of 'pads', then for each track, then for each via
// of 'board', in their order.
QList<int> copperRoots(const Board &board, const QList<NetPad> &pads);
// The same with what the pieces of 'fills' (zoneFills()) join too, and then
// the group of each of these pieces, in their order: a piece joins the copper
// of its net and side that lies in it, the middles of pads and vias and the
// ends of tracks. One that joins none has for its group its own index in the
// result.
QList<int> copperRoots(const Board &board, const QList<NetPad> &pads,
                       const QList<ZoneFill> &fills);
// The tracks and the vias joined to the track or the via 'id' as
// copperGroups() joins copper, through the pads of its net too: all that is
// laid of its part of the net. Empty when there is no such track or via.
QSet<ObjectId> joinedCopper(const Board &board, const Library &library, const ObjectId &id);

// The class of the group of pins of 'groups' whose copper on 'net' is at
// 'at': the middle of a pad of the group, or a pad, a track or a via that
// copper as wide as the class (copperAsWide()) joins to one; only for a
// group with two pads or more on that net, as ratsnest() ties them. Empty
// when there is none.
QString pinGroupClassAt(const Board &board, const Library &library, const PinGroups &groups,
                        const Point &at, const QString &net);

// Where the pad at 'padAt' of a footprint stands on the board when the
// footprint is placed by 'placement': flipped for the bottom side, turned,
// then moved, as the board draws it.
Point placedPadPoint(const Placement &placement, const Point &padAt);

} // namespace ppcb
