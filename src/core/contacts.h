#pragma once

#include "netlist.h"
#include "project.h"

#include <QSet>

namespace ppcb {

// The part a contact is: a wire pad, a pad on the board a wire is soldered
// to.
extern const char WIRE_PAD_PART[];

// What withContactsPlaced() did.
struct PlacedContacts
{
    Design design;
    // The contacts placed, by id.
    QSet<ObjectId> placed;
};

// 'design' with a contact (WIRE_PAD_PART, taken from 'source' into the
// project's library when it lacks it) on every pin of an off-board
// component that has no wire pad on its end yet and no no-connect mark,
// one for all the pins ending at one point,
// of the components 'only'
// when it is not empty: a pad for the wire of each pin, whether the wire
// is soldered to it or not is the user's to say. A contact joins its pin's
// point, its body further out along the pin, on the wire that leaves it;
// it is numbered on after the others. Nothing is placed when 'source' and
// the project lack the part.
PlacedContacts withContactsPlaced(const Design &design, const Library &source,
                                  const QSet<ObjectId> &only = {});

// The contacts (isWirePadComponent()) of 'sheet' that stand with their pin
// on a pin of an off-board component of 'ids', as withContactsPlaced()
// puts them, and are not of 'ids' themselves: they go with that component
// when it is moved, turned or mirrored, so that no wire is laid to them.
QSet<ObjectId> contactsOnPinsOf(const Sheet &sheet, const Library &library,
                                const QSet<ObjectId> &ids);

// The contacts on the pins of the off-board components of 'ids'
// (contactsOnPinsOf()) that go when those are deleted, locked or not: all
// but those standing on a pin of another off-board component, which keeps
// them.
QSet<ObjectId> contactsDeletedWith(const Sheet &sheet, const Library &library,
                                   const QSet<ObjectId> &ids);

// The off-board components of 'ids' that a locked contact on one of their
// pins holds where they are: they do not move, turn or mirror, as if
// locked themselves, since the contact may not go with them.
QSet<ObjectId> heldByLockedContacts(const Sheet &sheet, const Library &library,
                                    const QSet<ObjectId> &ids);
// Those locked contacts.
QSet<ObjectId> lockedContactsOnPinsOf(const Sheet &sheet, const Library &library,
                                      const QSet<ObjectId> &ids);

// True when 'placement' of 'design' is a wire pad, a contact for the wire
// of another part: its component is of a connector part, on WIRE_PAD_PART
// or one of its kin ("wire-pads-2"). A part on such a footprint that is
// no connector, a potentiometer on the panel, has the pads for its own
// wires and is none.
bool isWirePad(const Placement &placement, const Design &design);
// The same for a component of the schematic.
bool isWirePadComponent(const Component &component, const Library &library);
// Where the wire of the wire pad 'placement' goes, by the nets of its
// pads in their order: the off-board pin its pin stands on in the
// schematic ("SA1.2"); for a pin standing on none, what a connector's
// contact on its net says (contactLabel()); each once. Empty for a pad on
// no net or on a net of a name made up with no off-board pin.
QString wirePadLabel(const Placement &placement, const QList<Net> &nets,
                     const Schematic &schematic, const Library &library);
// What the label of a connector's contact on the net 'netName' says: the
// pins of off-board components on it ("BA1.1"), else the net's name when
// it was given one (a power symbol, a label, the table of nets); empty for
// a net of a name made up (Temp5) or none.
QString contactLabel(const QString &netName, const QList<Net> &nets, const Schematic &schematic);
// True when 'placement' of 'design' labels its contacts: a connector's
// that is no wire pad, whose label is one for the whole.
bool hasContactLabels(const Placement &placement, const Design &design);
// 'design''s board with Placement::padLabel made for every wire pad that
// shows its label and Placement::contactLabels for every connector of
// hasContactLabels(), both cleared for the other parts.
Board withPadLabels(const Design &design);

} // namespace ppcb
