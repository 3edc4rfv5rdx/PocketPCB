#pragma once

#include "boardedit.h"
#include "project.h"

#include <QHash>

namespace ppcb {

// Updating the board from the schematic, one way only: every component of
// the schematic that is on the board and has a footprint the library holds
// gets a placement, tied to it by its id; the placements of the others go.
// The units of a part of several (unitLeaders()) get one placement, tied to
// their leader, with the pads of the pins of all of them.
// A placement kept keeps where it is; its designator, value, footprint and
// the nets of its pads follow the component, named as withNetsNamedByPins()
// names them. A component on the board whose
// footprint the library lacks keeps its placement, if it has one, as it is.
// A placement removed takes its tracks with it (tracksOfPads()); one given
// another footprint keeps them on its pads (withTracksOnNewFootprints()),
// unless stretched onto copper of another net (withoutShortingStretches()).
// The copper of the board on a net, the pads of mounting holes, tracks,
// vias, wire links and copper areas, follows that net when it is renamed or
// joined to another (copperNetsFollowed()). Of a net that is gone, the
// holes' pads go on no net and the rest keeps its name, left where DRC
// and the ratsnest show it; of a net split in two, the copper goes where
// most of its pads went, and DRC shows what it shorts then.

// The net each net of the copper of 'before' (copperNetsFollowed()'s kinds)
// is on after the board became 'after' (the same placements by id, their
// pads' nets updated): the one most of the pads of placements that were on
// it are on now, the first by name among equals; else itself, while some
// pad of 'after' is still on it; else none (empty).
QHash<QString, QString> copperNetsFollowed(const Board &before, const Board &after);

// What the update does to one placement.
enum class BoardChangeKind {
    // A new placement for a component; 'after' is its footprint.
    Add,
    // A placement whose component is gone, is off the board or has no
    // footprint any more.
    Remove,
    // 'before' and 'after' are the old and the new text.
    Designator,
    Value,
    Footprint,
    // The nets of its pads changed.
    Nets,
    // A component on the board whose footprint 'after' the library lacks:
    // its placement is kept as it is.
    MissingFootprint,
    // The same for a component with no placement yet: none is added.
    MissingFootprintNotAdded,
    // The copper on net 'before' goes to net 'after'; when that is empty,
    // the net is gone and the pads of the mounting holes on it go to none.
    // 'designator' is empty.
    NetFollowed,
};

struct BoardChange
{
    BoardChangeKind kind = BoardChangeKind::Add;
    // The designator the placement has after the update; the one it had,
    // for a placement removed.
    QString designator;
    QString before;
    QString after;
};

bool operator==(const BoardChange &a, const BoardChange &b);

struct BoardUpdate
{
    Board board;
    // The project with a lasting name for every net with no name of its own
    // (withNetsNamedByPins()): the board's pads are on nets by these names;
    // its groups of pins in line with the nets (withPinGroupsKept()).
    Project project;
    // In the order of the designators (designatorLess()); for one
    // placement, its kinds in the order of BoardChangeKind.
    QList<BoardChange> changes;
    // The names each given to more than one net with pins, such as a name
    // of the nets table that a label or a power symbol gives another net
    // (naturalLess() order). While there are any the update is refused:
    // 'board' and 'project' are those of the design and 'changes' is empty.
    QStringList sharedNames;
};

// The board of 'design' brought in line with its schematic. New placements
// stand packed as withPlacementsPacked() packs them.
BoardUpdate boardUpdatedFromSchematic(const Design &design);

} // namespace ppcb
