#pragma once

#include "project.h"

#include <QList>
#include <QSet>
#include <QString>

namespace ppcb {

// How a design differs from an earlier one, such as a version of the
// project (projectVersions()) from the project as it is now.

// What differs. The comments name what the fields of DesignDifference hold.
enum class DifferenceKind {
    // A part, as its units together, by its designator in 'name'.
    PartAdded,
    PartRemoved,
    // 'before' and 'after' are its designators.
    PartRenamed,
    // 'before' and 'after' are the values.
    PartValue,
    // 'before' and 'after' are the footprints; empty for none.
    PartFootprint,
    // Pin 'name' ("R5.2") went from net 'before' to net 'after'; empty for
    // no net.
    PinMoved,
    // Net 'name', of pins 'pins', is new or gone.
    NetAdded,
    NetRemoved,
    // The net's name went from 'before' to 'after'.
    NetRenamed,
    // A part on the board, by its designator in 'name'.
    PlacementAdded,
    PlacementRemoved,
    PlacementMoved,
    PlacementTurned,
    // It went to the other side: now on 'side'.
    PlacementFlipped,
    // Its body went to the other side of its pads.
    PlacementMirrored,
    // 'count' of them were laid, or taken up.
    TracksAdded,
    TracksRemoved,
    ViasAdded,
    ViasRemoved,
    LinksAdded,
    LinksRemoved,
    // 'count' of them were added, removed, or changed in any way but being
    // locked.
    HolesAdded,
    HolesRemoved,
    HolesChanged,
    // The same for the areas of kind 'zone'.
    ZonesAdded,
    ZonesRemoved,
    ZonesChanged,
    OutlineChanged,
};

// Where a difference is: what it is listed under, and where its objects are
// chosen.
enum class DifferenceGroup { Parts, Connections, Board };

DifferenceGroup differenceGroup(DifferenceKind kind);

struct DesignDifference
{
    DifferenceKind kind = DifferenceKind::PartAdded;
    QString name;
    QString before;
    QString after;
    // "R1.2, R3.1", of a net added or removed.
    QString pins;
    int count = 0;
    BoardSide side = BoardSide::Top;
    // Of the areas counted.
    ZoneKind zone = ZoneKind::Copper;
    // What it is about in the later design, to choose there: components for
    // the Parts and the Connections, board objects for the Board; none for
    // what the later design does not have.
    QSet<ObjectId> objects;
};

// How 'after' differs from 'before', in the order of the groups, then of
// the designators, pins and nets:
// - a part is all the components with one designator (its units), matched
//   by the ids of its components, so that a part renumbered is renamed;
// - a pin, by its component's id and its number, went to another net when
//   its net in 'after' is not the one its net in 'before' became: nets are
//   matched by their names when both are named, then by the most pins they
//   share; a net with no pins is left out;
// - a placement, a mounting hole and an area are matched by its id; tracks,
//   vias and wire links by where they are and their sizes, whatever their
//   ids and nets, so that one moved is one taken up and one laid.
QList<DesignDifference> designDifferences(const Design &before, const Design &after);

} // namespace ppcb
