#include "contacts.h"

#include "netlist.h"
#include "sheetedit.h"
#include "trackedit.h"
#include "wiring.h"

#include <algorithm>

namespace ppcb {

const char WIRE_PAD_PART[] = "wire-pad";

namespace {

// The turn that points a symbol's +X along 'direction', one of the four
// across and up and down; none for no direction.
int rotationAlong(const Point &direction)
{
    if (direction.x < 0)
        return 180;
    if (direction.y > 0)
        return 90;
    if (direction.y < 0)
        return 270;
    return 0;
}

// A wire pad's footprint and a connector part: a contact for another
// part's wire (isWirePad()).
bool isWirePadOf(const QString &footprint, const QString &partName, const Library &library)
{
    const Part *part = library.findPart(partName);
    return part != nullptr && part->connector
           && footprint.startsWith(QLatin1String(WIRE_PAD_PART));
}

} // namespace

bool isWirePadComponent(const Component &component, const Library &library)
{
    return isWirePadOf(component.footprint, component.part, library);
}

QSet<ObjectId> contactsOnPinsOf(const Sheet &sheet, const Library &library,
                                const QSet<ObjectId> &ids)
{
    QSet<ObjectId> offBoard;
    QSet<ObjectId> contacts;
    for (const Component &component : sheet.components) {
        if (ids.contains(component.id)) {
            if (component.offBoard)
                offBoard.insert(component.id);
        } else if (isWirePadComponent(component, library)) {
            contacts.insert(component.id);
        }
    }
    QSet<ObjectId> found;
    if (offBoard.isEmpty() || contacts.isEmpty())
        return found;
    const QList<SheetPin> pins = sheetPins(sheet, library);
    QSet<QPair<Coord, Coord>> carried;
    for (const SheetPin &pin : pins) {
        if (offBoard.contains(pin.owner))
            carried.insert(qMakePair(pin.at.x, pin.at.y));
    }
    for (const SheetPin &pin : pins) {
        if (contacts.contains(pin.owner) && carried.contains(qMakePair(pin.at.x, pin.at.y)))
            found.insert(pin.owner);
    }
    return found;
}

QSet<ObjectId> contactsDeletedWith(const Sheet &sheet, const Library &library,
                                   const QSet<ObjectId> &ids)
{
    QSet<ObjectId> staying;
    for (const Component &component : sheet.components) {
        if (component.offBoard && !ids.contains(component.id))
            staying.insert(component.id);
    }
    QSet<ObjectId> going = contactsOnPinsOf(sheet, library, ids);
    going.subtract(contactsOnPinsOf(sheet, library, staying));
    for (const Component &component : sheet.components) {
        if (component.locked)
            going.remove(component.id);
    }
    return going;
}

QSet<ObjectId> lockedContactsOnPinsOf(const Sheet &sheet, const Library &library,
                                      const QSet<ObjectId> &ids)
{
    QSet<ObjectId> locked;
    for (const ObjectId &id : ids) {
        for (const ObjectId &contact : contactsOnPinsOf(sheet, library, {id})) {
            const Component *found = findById(sheet.components, contact);
            if (found != nullptr && found->locked)
                locked.insert(contact);
        }
    }
    return locked;
}

QSet<ObjectId> heldByLockedContacts(const Sheet &sheet, const Library &library,
                                    const QSet<ObjectId> &ids)
{
    QSet<ObjectId> held;
    for (const ObjectId &id : ids) {
        if (!lockedContactsOnPinsOf(sheet, library, {id}).isEmpty())
            held.insert(id);
    }
    return held;
}

PlacedContacts withContactsPlaced(const Design &design, const Library &source,
                                  const QSet<ObjectId> &only)
{
    PlacedContacts result{design, {}};
    Design &changed = result.design;
    changed.library = withPartFrom(changed.library, source, QLatin1String(WIRE_PAD_PART));
    const Part *part = changed.library.findPart(QLatin1String(WIRE_PAD_PART));
    const Symbol *symbol = changed.library.findSymbolOfPart(QLatin1String(WIRE_PAD_PART));
    if (part == nullptr || symbol == nullptr || symbol->pins.size() != 1
        || part->footprints.isEmpty())
        return {design, {}};
    const Point padPin = symbol->pins.first().at;
    const QString footprint = part->footprints.first();

    const QStringList links = linkDesignators(changed.board);
    for (int s = 0; s < design.schematic.sheets.size(); ++s) {
        // The sheet as it was: the pins of its off-board components asked
        // for, and the points where the pins of its wire pads are.
        const Sheet &sheet = design.schematic.sheets.at(s);
        QSet<ObjectId> far;
        QSet<ObjectId> wirePads;
        for (const Component &component : sheet.components) {
            if (component.offBoard && (only.isEmpty() || only.contains(component.id)))
                far.insert(component.id);
            if (isWirePadComponent(component, changed.library))
                wirePads.insert(component.id);
        }
        const QList<SheetPin> pins = sheetPins(sheet, changed.library);
        // The points that take no wire: a wire pad's there already, or a
        // no-connect mark.
        QSet<QPair<Coord, Coord>> padded;
        for (const SheetPin &pin : pins) {
            if (wirePads.contains(pin.owner))
                padded.insert({pin.at.x, pin.at.y});
        }
        for (const NoConnect &mark : sheet.noConnects)
            padded.insert({mark.at.x, mark.at.y});
        for (const SheetPin &pin : pins) {
            if (!far.contains(pin.owner) || padded.contains({pin.at.x, pin.at.y}))
                continue;
            Component contact =
                newComponent(changed.library, QLatin1String(WIRE_PAD_PART), footprint);
            contact.rotation = rotationAlong(pin.at - pin.bodyEnd);
            contact.at = pin.at - placedPoint(Point(), contact.rotation, false, padPin);
            // Its texts turned with it, off the wire.
            contact.refAt = placedPoint(Point(), contact.rotation, false, contact.refAt);
            contact.valueAt = placedPoint(Point(), contact.rotation, false, contact.valueAt);
            Sheet piece;
            piece.components.append(contact);
            piece = numberedOn(piece, changed.schematic, changed.library,
                               changed.project.designatorStyle, links);
            changed.schematic.sheets[s].components.append(piece.components.first());
            result.placed.insert(contact.id);
            // Another off-board pin ending here takes this one.
            padded.insert({pin.at.x, pin.at.y});
        }
    }
    if (result.placed.isEmpty())
        return {design, {}};
    return result;
}

bool isWirePad(const Placement &placement, const Design &design)
{
    for (const Sheet &sheet : design.schematic.sheets) {
        for (const Component &component : sheet.components) {
            if (component.id == placement.component)
                return isWirePadOf(placement.footprint, component.part, design.library);
        }
    }
    return false;
}

namespace {

// The off-board components of 'schematic'.
QSet<ObjectId> offBoardComponents(const Schematic &schematic)
{
    QSet<ObjectId> offBoard;
    for (const Sheet &sheet : schematic.sheets) {
        for (const Component &component : sheet.components) {
            if (component.offBoard)
                offBoard.insert(component.id);
        }
    }
    return offBoard;
}

// The net of 'nets' named 'name'; null for none.
const Net *netNamed(const QList<Net> &nets, const QString &name)
{
    const auto net = std::find_if(nets.cbegin(), nets.cend(),
                                  [&name](const Net &each) { return each.name == name; });
    return net != nets.cend() ? &*net : nullptr;
}

// The pins of the components 'offBoard' on 'net' ("BA1.1, SA1.2"); empty
// for none.
QString offBoardPinsText(const Net &net, const QSet<ObjectId> &offBoard)
{
    QList<NetPin> far;
    for (const NetPin &pin : net.pins) {
        if (offBoard.contains(pin.component))
            far.append(pin);
    }
    return pinsText(far);
}

// The part of the component 'placement' stands for; null for none.
const Part *partOf(const Placement &placement, const Design &design)
{
    for (const Sheet &sheet : design.schematic.sheets) {
        for (const Component &component : sheet.components) {
            if (component.id == placement.component)
                return design.library.findPart(component.part);
        }
    }
    return nullptr;
}

// The pins of off-board components that pins of components on the board
// stand on in 'schematic': by the board component's id, then its pin's
// number.
using PinsTouching = QHash<ObjectId, QMap<QString, QList<NetPin>>>;

PinsTouching offBoardPinsTouching(const Schematic &schematic, const Library &library)
{
    PinsTouching result;
    for (const Sheet &sheet : schematic.sheets) {
        QHash<ObjectId, const Component *> components;
        for (const Component &component : sheet.components)
            components.insert(component.id, &component);
        // The off-board pins by their points.
        QHash<QPair<Coord, Coord>, QList<NetPin>> far;
        const QList<SheetPin> pins = sheetPins(sheet, library);
        for (const SheetPin &pin : pins) {
            const Component *owner = components.value(pin.owner);
            if (owner != nullptr && owner->offBoard)
                far[{pin.at.x, pin.at.y}].append(NetPin{owner->id, owner->designator, pin.number});
        }
        if (far.isEmpty())
            continue;
        for (const SheetPin &pin : pins) {
            const Component *owner = components.value(pin.owner);
            const auto touching = far.constFind({pin.at.x, pin.at.y});
            if (owner != nullptr && !owner->offBoard && touching != far.cend())
                result[owner->id][pin.number].append(*touching);
        }
    }
    return result;
}

// What a contact on 'net' is labelled with (contactLabel()): the pins of
// the components 'offBoard' on it, else the name it was given; empty for a
// name made up.
QString netLabel(const Net &net, const QSet<ObjectId> &offBoard)
{
    const QString far = offBoardPinsText(net, offBoard);
    if (!far.isEmpty())
        return far;
    return net.named ? net.name : QString();
}

// wirePadLabel() with what it needs of the schematic made once.
QString wirePadLabelOf(const Placement &placement, const QList<Net> &nets,
                       const QSet<ObjectId> &offBoard, const PinsTouching &touching)
{
    const QMap<QString, QList<NetPin>> own = touching.value(placement.component);
    QStringList parts;
    // padNets is kept in the order of the pad numbers, which are the
    // numbers of the pins.
    for (auto it = placement.padNets.cbegin(); it != placement.padNets.cend(); ++it) {
        QString text = pinsText(own.value(it.key()));
        if (text.isEmpty()) {
            // Standing apart: as a connector's contact on that net.
            const Net *net = netNamed(nets, it.value());
            text = net != nullptr ? netLabel(*net, offBoard) : QString();
        }
        if (!text.isEmpty() && !parts.contains(text))
            parts.append(text);
    }
    return parts.join(QStringLiteral(", "));
}

} // namespace

QString wirePadLabel(const Placement &placement, const QList<Net> &nets,
                     const Schematic &schematic, const Library &library)
{
    return wirePadLabelOf(placement, nets, offBoardComponents(schematic),
                          offBoardPinsTouching(schematic, library));
}

QString contactLabel(const QString &netName, const QList<Net> &nets, const Schematic &schematic)
{
    const Net *net = netNamed(nets, netName);
    return net != nullptr ? netLabel(*net, offBoardComponents(schematic)) : QString();
}

bool hasContactLabels(const Placement &placement, const Design &design)
{
    const Part *part = partOf(placement, design);
    return part != nullptr && part->connector && !isWirePad(placement, design);
}

Board withPadLabels(const Design &design)
{
    Board board = design.board;
    QList<bool> labelled;
    QList<bool> contacts;
    for (const Placement &placement : board.placements) {
        labelled.append(placement.showLabel && isWirePad(placement, design));
        contacts.append(hasContactLabels(placement, design));
    }
    // The nets are made only for a board that has labels to show.
    const bool any = labelled.contains(true) || contacts.contains(true);
    const QList<Net> all = any ? nets(design.schematic, design.library, design.project)
                               : QList<Net>();
    const bool anyPad = labelled.contains(true);
    const QSet<ObjectId> offBoard =
        anyPad ? offBoardComponents(design.schematic) : QSet<ObjectId>();
    const PinsTouching touching =
        anyPad ? offBoardPinsTouching(design.schematic, design.library) : PinsTouching();
    for (int i = 0; i < board.placements.size(); ++i) {
        Placement &placement = board.placements[i];
        placement.padLabel =
            labelled.at(i) ? wirePadLabelOf(placement, all, offBoard, touching) : QString();
        placement.contactLabels.clear();
        if (!contacts.at(i))
            continue;
        for (auto it = placement.padNets.cbegin(); it != placement.padNets.cend(); ++it) {
            const QString text = contactLabel(it.value(), all, design.schematic);
            if (!text.isEmpty())
                placement.contactLabels.insert(it.key(), text);
        }
    }
    return board;
}

} // namespace ppcb
