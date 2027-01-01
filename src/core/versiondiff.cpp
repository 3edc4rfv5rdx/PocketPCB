#include "versiondiff.h"

#include "bom.h"
#include "netlist.h"
#include "sheetedit.h"

#include <QHash>
#include <QPair>

#include <algorithm>
#include <array>
#include <climits>
#include <map>
#include <utility>

namespace ppcb {

namespace {

// A part: its units, the components of one group (unitLeaders()), as the
// bill of materials and the board count them; one with no designator
// stands alone. Its value and footprint are those of its first unit.
struct PartEntry
{
    QSet<ObjectId> ids;
    QString designator;
    QString value;
    QString footprint;
    int unit = INT_MAX;
};

QList<PartEntry> partEntries(const Schematic &schematic, const Library &library)
{
    const QHash<ObjectId, ObjectId> leaders = unitLeaders(schematic, library);
    QList<PartEntry> entries;
    // The entry of each group, by its leader.
    QHash<ObjectId, int> byLeader;
    for (const Sheet &sheet : schematic.sheets) {
        for (const Component &component : sheet.components) {
            const ObjectId leader = leaders.value(component.id, component.id);
            int index = component.designator.isEmpty() ? -1 : byLeader.value(leader, -1);
            if (index < 0) {
                index = int(entries.size());
                entries.append(PartEntry());
                entries.last().designator = component.designator;
                if (!component.designator.isEmpty())
                    byLeader.insert(leader, index);
            }
            PartEntry &entry = entries[index];
            entry.ids.insert(component.id);
            if (component.unit < entry.unit) {
                entry.unit = component.unit;
                entry.value = component.value;
                entry.footprint = component.footprint;
            }
        }
    }
    return entries;
}

DesignDifference difference(DifferenceKind kind, const QString &name,
                            const QSet<ObjectId> &objects = QSet<ObjectId>())
{
    DesignDifference result;
    result.kind = kind;
    result.name = name;
    result.objects = objects;
    return result;
}

DesignDifference change(DifferenceKind kind, const QString &name, const QString &before,
                        const QString &after, const QSet<ObjectId> &objects)
{
    DesignDifference result = difference(kind, name, objects);
    result.before = before;
    result.after = after;
    return result;
}

// Sorts 'rows' by their names with 'less': designatorLess() for parts,
// naturalLess() for nets and pins.
void sortByName(QList<DesignDifference> &rows, bool (*less)(const QString &, const QString &))
{
    std::stable_sort(rows.begin(), rows.end(),
                     [less](const DesignDifference &a, const DesignDifference &b) {
                         return less(a.name, b.name);
                     });
}

QList<DesignDifference> partDifferences(const Design &before, const Design &after)
{
    const QList<PartEntry> was = partEntries(before.schematic, before.library);
    const QList<PartEntry> is = partEntries(after.schematic, after.library);
    QHash<ObjectId, int> isByComponent;
    for (int i = 0; i < is.size(); ++i) {
        for (const ObjectId &id : is.at(i).ids)
            isByComponent.insert(id, i);
    }
    // The parts of 'is' a part of 'was' became.
    QList<bool> matched(is.size(), false);
    QList<DesignDifference> rows;
    for (const PartEntry &old : was) {
        int found = -1;
        for (const ObjectId &id : old.ids) {
            const int index = isByComponent.value(id, -1);
            if (index >= 0 && !matched.at(index)) {
                found = index;
                break;
            }
        }
        if (found < 0) {
            rows.append(difference(DifferenceKind::PartRemoved, old.designator));
            continue;
        }
        matched[found] = true;
        const PartEntry &now = is.at(found);
        if (now.designator != old.designator)
            rows.append(change(DifferenceKind::PartRenamed, now.designator, old.designator,
                               now.designator, now.ids));
        if (now.value != old.value)
            rows.append(
                change(DifferenceKind::PartValue, now.designator, old.value, now.value, now.ids));
        if (now.footprint != old.footprint)
            rows.append(change(DifferenceKind::PartFootprint, now.designator, old.footprint,
                               now.footprint, now.ids));
    }
    for (int i = 0; i < is.size(); ++i) {
        if (!matched.at(i))
            rows.append(difference(DifferenceKind::PartAdded, is.at(i).designator, is.at(i).ids));
    }
    sortByName(rows, designatorLess);
    return rows;
}

// A pin, by its component's id and its number.
using PinKey = QPair<quint64, QString>;

PinKey pinKey(const NetPin &pin)
{
    return PinKey(pin.component.value, pin.number);
}

// The nets of 'design' that have pins.
QList<Net> netsWithPins(const Design &design)
{
    QList<Net> result = nets(design.schematic, design.library, design.project);
    result.removeIf([](const Net &net) { return net.pins.isEmpty(); });
    return result;
}

// The net of each pin of 'all', by its index.
QHash<PinKey, int> netOfPins(const QList<Net> &all)
{
    QHash<PinKey, int> result;
    for (int i = 0; i < all.size(); ++i) {
        for (const NetPin &pin : all.at(i).pins)
            result.insert(pinKey(pin), i);
    }
    return result;
}

QSet<ObjectId> componentsOf(const Net &net)
{
    QSet<ObjectId> result;
    for (const NetPin &pin : net.pins)
        result.insert(pin.component);
    return result;
}

QSet<ObjectId> componentIds(const Schematic &schematic)
{
    QSet<ObjectId> result;
    for (const Sheet &sheet : schematic.sheets) {
        for (const Component &component : sheet.components)
            result.insert(component.id);
    }
    return result;
}

// The net of 'is' each net of 'was' became, by index; -1 for none. Named
// nets go to the net of their name first, then the nets left go in pairs
// sharing the most pins.
QList<int> matchedNets(const QList<Net> &was, const QList<Net> &is,
                       const QHash<PinKey, int> &isNetOfPins)
{
    QList<int> result(was.size(), -1);
    QList<bool> taken(is.size(), false);
    QHash<QString, int> isByName;
    for (int i = 0; i < is.size(); ++i) {
        if (is.at(i).named)
            isByName.insert(is.at(i).name, i);
    }
    for (int i = 0; i < was.size(); ++i) {
        if (!was.at(i).named)
            continue;
        const int index = isByName.value(was.at(i).name, -1);
        if (index >= 0 && !taken.at(index)) {
            result[i] = index;
            taken[index] = true;
        }
    }
    // Pairs of the nets left: the pins shared, the net of 'was', of 'is'.
    QList<std::array<int, 3>> pairs;
    for (int i = 0; i < was.size(); ++i) {
        if (result.at(i) >= 0)
            continue;
        QHash<int, int> shared;
        for (const NetPin &pin : was.at(i).pins) {
            const int index = isNetOfPins.value(pinKey(pin), -1);
            if (index >= 0 && !taken.at(index))
                ++shared[index];
        }
        for (auto it = shared.cbegin(); it != shared.cend(); ++it)
            pairs.append({it.value(), i, it.key()});
    }
    // The most pins first; among equals, in the order of the nets.
    std::sort(pairs.begin(), pairs.end(), [](const auto &a, const auto &b) {
        if (a[0] != b[0])
            return a[0] > b[0];
        return a[1] != b[1] ? a[1] < b[1] : a[2] < b[2];
    });
    for (const std::array<int, 3> &pair : pairs) {
        if (result.at(pair[1]) >= 0 || taken.at(pair[2]))
            continue;
        result[pair[1]] = pair[2];
        taken[pair[2]] = true;
    }
    return result;
}

QList<DesignDifference> connectionDifferences(const Design &before, const Design &after)
{
    const QList<Net> was = netsWithPins(before);
    const QList<Net> is = netsWithPins(after);
    const QHash<PinKey, int> wasNetOfPins = netOfPins(was);
    const QHash<PinKey, int> isNetOfPins = netOfPins(is);
    const QList<int> wasToIs = matchedNets(was, is, isNetOfPins);
    QList<bool> isMatched(is.size(), false);
    for (const int index : wasToIs) {
        if (index >= 0)
            isMatched[index] = true;
    }

    QList<DesignDifference> netRows;
    for (int i = 0; i < was.size(); ++i) {
        const Net &old = was.at(i);
        const int index = wasToIs.at(i);
        if (index < 0) {
            DesignDifference row = difference(DifferenceKind::NetRemoved, old.name);
            row.pins = pinsText(old.pins);
            netRows.append(row);
            continue;
        }
        const Net &now = is.at(index);
        // An automatic name says nothing when it changes.
        if (now.name != old.name && (now.named || old.named))
            netRows.append(change(DifferenceKind::NetRenamed, now.name, old.name, now.name,
                                  componentsOf(now)));
    }
    for (int i = 0; i < is.size(); ++i) {
        if (isMatched.at(i))
            continue;
        DesignDifference row = difference(DifferenceKind::NetAdded, is.at(i).name,
                                          componentsOf(is.at(i)));
        row.pins = pinsText(is.at(i).pins);
        netRows.append(row);
    }
    sortByName(netRows, naturalLess);

    // The pins of the components in both: a pin of a part added or removed
    // is told by the part.
    const QSet<ObjectId> wasComponents = componentIds(before.schematic);
    const QSet<ObjectId> isComponents = componentIds(after.schematic);
    QSet<PinKey> keys;
    for (auto it = wasNetOfPins.cbegin(); it != wasNetOfPins.cend(); ++it)
        keys.insert(it.key());
    for (auto it = isNetOfPins.cbegin(); it != isNetOfPins.cend(); ++it)
        keys.insert(it.key());
    QList<DesignDifference> pinRows;
    for (const PinKey &key : keys) {
        const ObjectId component{key.first};
        if (!wasComponents.contains(component) || !isComponents.contains(component))
            continue;
        const int wasNet = wasNetOfPins.value(key, -1);
        const int isNet = isNetOfPins.value(key, -1);
        if (wasNet >= 0 ? wasToIs.at(wasNet) == isNet : isNet < 0)
            continue;
        // A pin that came with a net added, or went with a net removed, is
        // told by the net.
        if ((wasNet < 0 && !isMatched.at(isNet)) || (isNet < 0 && wasToIs.at(wasNet) < 0))
            continue;
        const Net &shown = isNet >= 0 ? is.at(isNet) : was.at(wasNet);
        QString name;
        for (const NetPin &pin : shown.pins) {
            if (pinKey(pin) == key) {
                name = pinsText({pin});
                break;
            }
        }
        pinRows.append(change(DifferenceKind::PinMoved, name,
                              wasNet >= 0 ? was.at(wasNet).name : QString(),
                              isNet >= 0 ? is.at(isNet).name : QString(), {component}));
    }
    sortByName(pinRows, naturalLess);
    return netRows + pinRows;
}

// Where a piece of copper is and how big, whatever its id and net.
using Shape = std::array<Coord, 7>;

// 'from' and 'to' in an order of their own, so that a piece drawn the other
// way is the same.
void putEnds(Shape &shape, Point from, Point to)
{
    if (std::make_pair(to.x, to.y) < std::make_pair(from.x, from.y))
        std::swap(from, to);
    shape[0] = from.x;
    shape[1] = from.y;
    shape[2] = to.x;
    shape[3] = to.y;
}

Shape trackShape(const Track &track)
{
    Shape shape{};
    putEnds(shape, track.from, track.to);
    shape[4] = track.width;
    shape[5] = int(track.side);
    return shape;
}

Shape viaShape(const Via &via)
{
    return Shape{via.at.x, via.at.y, via.drill, via.size, 0, 0, 0};
}

Shape linkShape(const WireLink &link)
{
    Shape shape{};
    putEnds(shape, link.from, link.to);
    shape[4] = link.drill;
    shape[5] = link.size;
    shape[6] = link.insulated ? 1 : 0;
    return shape;
}

// A row of 'count' of 'kind', choosing 'objects'; none for no count.
void appendCount(DifferenceKind kind, int count, const QSet<ObjectId> &objects,
                 QList<DesignDifference> &rows, ZoneKind zone = ZoneKind::Copper)
{
    if (count == 0)
        return;
    DesignDifference row = difference(kind, QString(), objects);
    row.count = count;
    row.zone = zone;
    rows.append(row);
}

// The objects of 'is' that 'was' has none of the same shape of, and how
// many of 'was' have none in 'is', one to one.
template <typename T, typename ShapeOf>
void compareShapes(const QList<T> &was, const QList<T> &is, ShapeOf shapeOf,
                   DifferenceKind addedKind, DifferenceKind removedKind,
                   QList<DesignDifference> &rows)
{
    std::map<Shape, int> left;
    for (const T &object : was)
        ++left[shapeOf(object)];
    QSet<ObjectId> added;
    for (const T &object : is) {
        int &count = left[shapeOf(object)];
        if (count > 0)
            --count;
        else
            added.insert(object.id);
    }
    int removed = 0;
    for (const auto &entry : left)
        removed += entry.second;
    appendCount(addedKind, int(added.size()), added, rows);
    appendCount(removedKind, removed, {}, rows);
}

// The same, unlocked: what it is, whether locked or not.
MountingHole unlocked(MountingHole hole)
{
    hole.locked = false;
    return hole;
}

Zone unlocked(Zone zone)
{
    zone.locked = false;
    return zone;
}

// Rows of the objects of 'is' that 'was' has none with the same id of, of
// those that differ from theirs ('same' says when they do not), and of how
// many of 'was' 'is' has none of; only those 'wanted' takes.
template <typename T, typename Same, typename Wanted>
void compareById(const QList<T> &was, const QList<T> &is, Same same, Wanted wanted,
                 const std::array<DifferenceKind, 3> &addedRemovedChanged,
                 QList<DesignDifference> &rows, ZoneKind zone = ZoneKind::Copper)
{
    QSet<ObjectId> isIds;
    QSet<ObjectId> added;
    QSet<ObjectId> changed;
    for (const T &now : is) {
        if (!wanted(now))
            continue;
        isIds.insert(now.id);
        const T *old = findById(was, now.id);
        if (old == nullptr || !wanted(*old))
            added.insert(now.id);
        else if (!same(*old, now))
            changed.insert(now.id);
    }
    int removed = 0;
    for (const T &old : was) {
        if (wanted(old) && !isIds.contains(old.id))
            ++removed;
    }
    appendCount(addedRemovedChanged[0], int(added.size()), added, rows, zone);
    appendCount(addedRemovedChanged[1], removed, {}, rows, zone);
    appendCount(addedRemovedChanged[2], int(changed.size()), changed, rows, zone);
}

QList<DesignDifference> boardDifferences(const Board &before, const Board &after)
{
    QList<DesignDifference> rows;
    QSet<ObjectId> isPlacements;
    for (const Placement &now : after.placements) {
        isPlacements.insert(now.id);
        const Placement *old = findById(before.placements, now.id);
        if (old == nullptr) {
            rows.append(difference(DifferenceKind::PlacementAdded, now.designator, {now.id}));
            continue;
        }
        if (now.at != old->at)
            rows.append(difference(DifferenceKind::PlacementMoved, now.designator, {now.id}));
        if (now.rotation != old->rotation)
            rows.append(difference(DifferenceKind::PlacementTurned, now.designator, {now.id}));
        if (now.side != old->side) {
            DesignDifference row =
                difference(DifferenceKind::PlacementFlipped, now.designator, {now.id});
            row.side = now.side;
            rows.append(row);
        }
        if (now.bodyMirrored != old->bodyMirrored)
            rows.append(difference(DifferenceKind::PlacementMirrored, now.designator, {now.id}));
    }
    for (const Placement &old : before.placements) {
        if (!isPlacements.contains(old.id))
            rows.append(difference(DifferenceKind::PlacementRemoved, old.designator));
    }
    sortByName(rows, designatorLess);
    compareShapes(before.tracks, after.tracks, trackShape, DifferenceKind::TracksAdded,
                  DifferenceKind::TracksRemoved, rows);
    compareShapes(before.vias, after.vias, viaShape, DifferenceKind::ViasAdded,
                  DifferenceKind::ViasRemoved, rows);
    compareShapes(before.links, after.links, linkShape, DifferenceKind::LinksAdded,
                  DifferenceKind::LinksRemoved, rows);
    compareById(
        before.holes, after.holes,
        [](const MountingHole &a, const MountingHole &b) { return unlocked(a) == unlocked(b); },
        [](const MountingHole &) { return true; },
        {DifferenceKind::HolesAdded, DifferenceKind::HolesRemoved, DifferenceKind::HolesChanged},
        rows);
    // A zone turned into another kind is one of that kind removed and one
    // of the other added.
    for (const ZoneKind kind : {ZoneKind::Copper, ZoneKind::KeepOut, ZoneKind::Slot}) {
        compareById(
            before.zones, after.zones,
            [](const Zone &a, const Zone &b) { return unlocked(a) == unlocked(b); },
            [kind](const Zone &zone) { return zone.kind == kind; },
            {DifferenceKind::ZonesAdded, DifferenceKind::ZonesRemoved,
             DifferenceKind::ZonesChanged},
            rows, kind);
    }
    if (before.outline != after.outline)
        rows.append(difference(DifferenceKind::OutlineChanged, QString()));
    return rows;
}

} // namespace

DifferenceGroup differenceGroup(DifferenceKind kind)
{
    switch (kind) {
    case DifferenceKind::PartAdded:
    case DifferenceKind::PartRemoved:
    case DifferenceKind::PartRenamed:
    case DifferenceKind::PartValue:
    case DifferenceKind::PartFootprint:
        return DifferenceGroup::Parts;
    case DifferenceKind::PinMoved:
    case DifferenceKind::NetAdded:
    case DifferenceKind::NetRemoved:
    case DifferenceKind::NetRenamed:
        return DifferenceGroup::Connections;
    case DifferenceKind::PlacementAdded:
    case DifferenceKind::PlacementRemoved:
    case DifferenceKind::PlacementMoved:
    case DifferenceKind::PlacementTurned:
    case DifferenceKind::PlacementFlipped:
    case DifferenceKind::PlacementMirrored:
    case DifferenceKind::TracksAdded:
    case DifferenceKind::TracksRemoved:
    case DifferenceKind::ViasAdded:
    case DifferenceKind::ViasRemoved:
    case DifferenceKind::LinksAdded:
    case DifferenceKind::LinksRemoved:
    case DifferenceKind::HolesAdded:
    case DifferenceKind::HolesRemoved:
    case DifferenceKind::HolesChanged:
    case DifferenceKind::ZonesAdded:
    case DifferenceKind::ZonesRemoved:
    case DifferenceKind::ZonesChanged:
    case DifferenceKind::OutlineChanged:
        return DifferenceGroup::Board;
    }
    return DifferenceGroup::Board;
}

QList<DesignDifference> designDifferences(const Design &before, const Design &after)
{
    return partDifferences(before, after)
           + connectionDifferences(before, after)
           + boardDifferences(before.board, after.board);
}

} // namespace ppcb
