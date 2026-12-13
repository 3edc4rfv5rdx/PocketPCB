#include "gateswap.h"

#include "boardupdate.h"
#include "paint.h"
#include "ratsnest.h"
#include "trackedit.h"

#include <QHash>
#include <QLineF>

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace ppcb {

namespace {

// Below this the ratsnest is taken as no shorter (millimetres).
constexpr double LEAST_GAIN_MM = 0.01;

const Component *findComponent(const Schematic &schematic, const ObjectId &id)
{
    for (const Sheet &sheet : schematic.sheets) {
        for (const Component &component : sheet.components) {
            if (component.id == id)
                return &component;
        }
    }
    return nullptr;
}

// The symbol of the unit 'component' is.
const Symbol *unitSymbolOf(const Library &library, const Component &component)
{
    const Part *part = library.findPart(component.part);
    return part != nullptr ? library.findSymbol(part->unitSymbol(component.unit)) : nullptr;
}

// The groups of pins of 'symbol' that may change places
// (Symbol::swappablePins), as the indexes of their pins, in order.
QList<QList<int>> swapGroupIndexes(const Symbol &symbol)
{
    QList<QList<int>> groups;
    for (const QStringList &numbers : symbol.swappablePins) {
        QList<int> group;
        for (int i = 0; i < symbol.pins.size(); ++i) {
            if (numbers.contains(symbol.pins.at(i).number))
                group.append(i);
        }
        groups.append(group);
    }
    std::sort(groups.begin(), groups.end());
    return groups;
}

// Drawn alike: the same drawing and pins, but for the pins' numbers, and
// the same pins may change places, so that an order of swapped inputs
// (Component::pinOrder) means the same on either.
bool drawnAlike(Symbol a, Symbol b)
{
    if (a.pins.size() != b.pins.size() || swapGroupIndexes(a) != swapGroupIndexes(b))
        return false;
    for (Pin &pin : a.pins)
        pin.number.clear();
    for (Pin &pin : b.pins)
        pin.number.clear();
    a.swappablePins.clear();
    b.swappablePins.clear();
    return a == b;
}

// How long the ratsnest of the board of 'design' is, in millimetres.
double ratsnestLength(const Design &design)
{
    double length = 0;
    for (const RatsnestLine &line :
         ratsnest(design.board, design.library, {}, design.project.pinGroups))
        length += QLineF(toMm(line.from), toMm(line.to)).length();
    return length;
}

// A track ends on a pad of a pin of 'component' on the board of 'design'.
bool hasTracks(const Design &design, const Component &component)
{
    const Board &board = design.board;
    const Symbol *symbol = unitSymbolOf(design.library, component);
    if (symbol == nullptr)
        return false;
    for (const Placement &placement : board.placements) {
        if (placement.designator != component.designator)
            continue;
        const Footprint *footprint = design.library.findFootprint(placement.footprint);
        if (footprint == nullptr)
            continue;
        for (const Pad &pad : footprint->pads) {
            const bool ours = std::any_of(symbol->pins.cbegin(), symbol->pins.cend(),
                                          [&pad](const Pin &pin) {
                                              return pin.number == pad.number;
                                          });
            if (!ours)
                continue;
            const Point at = placedPadPoint(placement, pad.at);
            for (const Track &track : board.tracks) {
                if (track.from == at || track.to == at)
                    return true;
            }
        }
    }
    return false;
}

// The number each pin of 'component' has, by its index in its symbol.
QStringList pinNumbers(const Library &library, const Component &component)
{
    QStringList numbers;
    const Symbol *symbol = unitSymbolOf(library, component);
    for (int i = 0; symbol != nullptr && i < symbol->pins.size(); ++i)
        numbers.append(componentPinNumber(component, *symbol, i));
    return numbers;
}

// The lasting names of nets (Project::netsByPins) and the groups of pins
// (Project::pinGroups) held by pins of the component 'id' moved from the
// numbers 'before' to 'after', index by index: the pins changed numbers,
// not wires, so each name and group stays with its wire.
void namesFollowPins(Project &project, const ObjectId &id, const QStringList &before,
                     const QStringList &after)
{
    QHash<QString, QString> renumbered;
    for (int i = 0; i < before.size() && i < after.size(); ++i)
        renumbered.insert(before.at(i), after.at(i));
    const auto follow = [&id, &renumbered](QList<PinRef> &pins) {
        for (PinRef &pin : pins) {
            if (pin.component == id)
                pin.number = renumbered.value(pin.number, pin.number);
        }
    };
    for (NetByPins &byPins : project.netsByPins)
        follow(byPins.pins);
    for (PinGroup &group : project.pinGroups)
        follow(group.pins);
}

// The board of 'result', a swap made on 'design', brought in line with its
// schematic (boardUpdatedFromSchematic()). A track ending on a pad whose
// net the swap changed would join two nets: it goes back to the ratsnest
// with its run (trackRun()).
void bringBoardInLine(const Design &design, Design &result)
{
    const BoardUpdate update = boardUpdatedFromSchematic(result);
    result.board = update.board;
    result.project = update.project;
    QSet<ObjectId> taken;
    for (const Placement &placement : result.board.placements) {
        const auto was = std::find_if(design.board.placements.cbegin(),
                                      design.board.placements.cend(),
                                      [&placement](const Placement &old) {
                                          return old.id == placement.id;
                                      });
        const Footprint *footprint = result.library.findFootprint(placement.footprint);
        if (was == design.board.placements.cend() || footprint == nullptr
            || was->padNets == placement.padNets)
            continue;
        for (const Pad &pad : footprint->pads) {
            if (was->padNets.value(pad.number) == placement.padNets.value(pad.number))
                continue;
            const Point at = placedPadPoint(placement, pad.at);
            const CopperSides sides = padCopperSides(pad.layers, placement.side);
            for (const Track &track : result.board.tracks) {
                if (!taken.contains(track.id) && copperOn(sides, track.side)
                    && (track.from == at || track.to == at))
                    taken.unite(trackRun(result.board, result.library, track.id));
            }
        }
    }
    result.board = withoutTracks(result.board, taken);
}

} // namespace

GateSwapProblem gateSwapProblem(const Design &design, const ObjectId &a, const ObjectId &b)
{
    const Component *first = findComponent(design.schematic, a);
    const Component *second = findComponent(design.schematic, b);
    const Part *part = first != nullptr ? design.library.findPart(first->part) : nullptr;
    if (second == nullptr || part == nullptr || part->unitCount() < 2
        || first->part != second->part || first->footprint != second->footprint
        || first->value != second->value || first->offBoard || second->offBoard)
        return GateSwapProblem::NotAlike;
    if (first->designator == second->designator && first->unit == second->unit)
        return GateSwapProblem::Same;
    const Symbol *one = unitSymbolOf(design.library, *first);
    const Symbol *other = unitSymbolOf(design.library, *second);
    if (one == nullptr || other == nullptr || !drawnAlike(*one, *other))
        return GateSwapProblem::OtherShape;
    return GateSwapProblem::None;
}

Design withGatesSwapped(const Design &design, const ObjectId &a, const ObjectId &b,
                        bool updateBoard)
{
    Design result = design;
    Component *first = nullptr;
    Component *second = nullptr;
    for (Sheet &sheet : result.schematic.sheets) {
        for (Component &component : sheet.components) {
            if (component.id == a)
                first = &component;
            else if (component.id == b)
                second = &component;
        }
    }
    if (first == nullptr || second == nullptr)
        return design;
    const QStringList firstBefore = pinNumbers(result.library, *first);
    const QStringList secondBefore = pinNumbers(result.library, *second);
    std::swap(first->designator, second->designator);
    std::swap(first->unit, second->unit);
    namesFollowPins(result.project, a, firstBefore, pinNumbers(result.library, *first));
    namesFollowPins(result.project, b, secondBefore, pinNumbers(result.library, *second));
    // Each chip keeps its placement: the one tied to either is now the
    // other's.
    for (Placement &placement : result.board.placements) {
        if (placement.component == a)
            placement.component = b;
        else if (placement.component == b)
            placement.component = a;
    }
    if (updateBoard)
        bringBoardInLine(design, result);
    return result;
}

bool boardInLine(const Design &design)
{
    const BoardUpdate update = boardUpdatedFromSchematic(design);
    // A footprint the library lacks is only said: the update changes
    // nothing for it, however often it runs.
    return update.sharedNames.isEmpty()
           && std::all_of(update.changes.cbegin(), update.changes.cend(),
                          [](const BoardChange &change) {
                              return change.kind == BoardChangeKind::MissingFootprint
                                     || change.kind == BoardChangeKind::MissingFootprintNotAdded;
                          });
}

QList<QList<int>> swappableInputs(const Design &design, const ObjectId &component)
{
    QList<QList<int>> groups;
    const Component *found = findComponent(design.schematic, component);
    const Symbol *symbol = found != nullptr ? unitSymbolOf(design.library, *found) : nullptr;
    if (symbol == nullptr)
        return groups;
    for (const QStringList &numbers : symbol->swappablePins) {
        if (numbers.size() >= symbol->pins.size())
            continue;
        QList<int> group;
        for (int i = 0; i < symbol->pins.size(); ++i) {
            if (numbers.contains(symbol->pins.at(i).number))
                group.append(i);
        }
        groups.append(group);
    }
    return groups;
}

namespace {

// 'design' with the pin order of 'component' changed by 'change', given
// the order it has now (each pin its own when it has none that fits).
Design withPinOrder(const Design &design, const ObjectId &component,
                    const std::function<void(QList<int> &order)> &change, bool updateBoard)
{
    Design result = design;
    for (Sheet &sheet : result.schematic.sheets) {
        for (Component &c : sheet.components) {
            if (c.id != component)
                continue;
            const Symbol *symbol = unitSymbolOf(result.library, c);
            if (symbol == nullptr)
                return design;
            QList<int> order = c.pinOrder;
            if (!pinOrderFits(order, *symbol)) {
                order.clear();
                for (int i = 0; i < symbol->pins.size(); ++i)
                    order.append(i);
            }
            change(order);
            // Each pin its own again: nothing to write.
            bool own = true;
            for (int i = 0; i < order.size(); ++i)
                own = own && order.at(i) == i;
            const QStringList before = pinNumbers(result.library, c);
            c.pinOrder = own ? QList<int>() : order;
            namesFollowPins(result.project, c.id, before, pinNumbers(result.library, c));
        }
    }
    if (updateBoard)
        bringBoardInLine(design, result);
    return result;
}

} // namespace

Design withInputsSwapped(const Design &design, const ObjectId &component, int a, int b,
                         bool updateBoard)
{
    return withPinOrder(
        design, component, [a, b](QList<int> &order) { order.swapItemsAt(a, b); }, updateBoard);
}

Design withInputsTurnedRound(const Design &design, const ObjectId &component, bool updateBoard)
{
    const QList<QList<int>> groups = swappableInputs(design, component);
    return withPinOrder(
        design, component,
        [&groups](QList<int> &order) {
            // Swapping each pin with the next moves the group round by one.
            for (const QList<int> &group : groups) {
                for (int i = 0; i + 1 < group.size(); ++i)
                    order.swapItemsAt(group.at(i), group.at(i + 1));
            }
        },
        updateBoard);
}

Placement turnedOver(const Placement &placement, const Library &library)
{
    Placement result = placement;
    const Footprint *footprint = library.findFootprint(placement.footprint);
    if (footprint == nullptr || footprint->pads.size() != 2)
        return result;
    result.rotation = (placement.rotation + 180) % 360;
    // Moved so that the first pad lands where the second was.
    const Point delta = placedPadPoint(placement, footprint->pads.at(1).at)
                        - placedPadPoint(result, footprint->pads.at(0).at);
    result.at = result.at + delta;
    result.refAt = result.refAt - delta;
    result.valueAt = result.valueAt - delta;
    return result;
}

namespace {

// 'placement' covers the same place turned over (turnedOver()): its body,
// the pads and the silkscreen drawings, is as long on either side of the
// middle of its pads. Not so an upright part, whose body stands over one
// pad and would land on the other, where nothing has made room for it.
bool coversTheSameTurnedOver(const Placement &placement, const Library &library)
{
    // Below this two edges are taken as one (millimetres).
    constexpr double SAME_EDGE_MM = 0.001;
    const QRectF before = placementBodyRect(placement, library);
    const QRectF after = placementBodyRect(turnedOver(placement, library), library);
    return std::abs(before.left() - after.left()) < SAME_EDGE_MM
           && std::abs(before.top() - after.top()) < SAME_EDGE_MM
           && std::abs(before.right() - after.right()) < SAME_EDGE_MM
           && std::abs(before.bottom() - after.bottom()) < SAME_EDGE_MM;
}

// The placements of 'design' that may be turned over: unlocked, of a part
// of one unit whose symbol lets its two pins change places, its footprint
// of two pads of those numbers, no track on them, covering the same place
// turned over.
QList<ObjectId> turnable(const Design &design)
{
    QList<ObjectId> result;
    for (const Placement &placement : design.board.placements) {
        if (placement.locked)
            continue;
        const Component *component = findComponent(design.schematic, placement.component);
        const Part *part =
            component != nullptr ? design.library.findPart(component->part) : nullptr;
        const Symbol *symbol =
            part != nullptr ? design.library.findSymbol(part->symbol) : nullptr;
        const Footprint *footprint = design.library.findFootprint(placement.footprint);
        if (part == nullptr || part->unitCount() != 1 || symbol == nullptr
            || footprint == nullptr || footprint->pads.size() != 2)
            continue;
        const QString first = footprint->pads.at(0).number;
        const QString second = footprint->pads.at(1).number;
        const bool swappable = std::any_of(
            symbol->swappablePins.cbegin(), symbol->swappablePins.cend(),
            [&](const QStringList &group) {
                return group.contains(first) && group.contains(second) && first != second;
            });
        if (swappable && !hasTracks(design, *component)
            && coversTheSameTurnedOver(placement, design.library))
            result.append(placement.id);
    }
    return result;
}

// The component 'id' of 'design' by its designator, with its unit when
// its part has several ("DD1.1").
QString componentName(const Design &design, const ObjectId &id)
{
    const Component *component = findComponent(design.schematic, id);
    if (component == nullptr)
        return QString();
    const Part *part = design.library.findPart(component->part);
    return part != nullptr && part->unitCount() > 1
               ? component->designator
                     + unitSuffix(component->unit, design.project.designatorStyle)
               : component->designator;
}

// The designator of the placement 'id' of 'design'.
QString placementName(const Design &design, const ObjectId &id)
{
    for (const Placement &placement : design.board.placements) {
        if (placement.id == id)
            return placement.designator;
    }
    return QString();
}

// The number the pin 'index' of the component 'id' of 'design' has now.
QString pinNumberOf(const Design &design, const ObjectId &id, int index)
{
    const Component *component = findComponent(design.schematic, id);
    const Symbol *symbol =
        component != nullptr ? unitSymbolOf(design.library, *component) : nullptr;
    return symbol != nullptr && index >= 0 && index < symbol->pins.size()
               ? componentPinNumber(*component, *symbol, index)
               : QString();
}

} // namespace

Shortened connectionsShortened(const Design &design,
                               const std::function<bool(const Shortened &done)> &keepGoing)
{
    Shortened shortened;
    Design &current = shortened.design;
    current = design;
    double length = ratsnestLength(current);
    shortened.lengthBefore = length;
    shortened.lengthAfter = length;
    const auto stop = [&] {
        shortened.stopped = keepGoing && !keepGoing(shortened);
        return shortened.stopped;
    };
    for (;;) {
        // The gates that may move: on the board, of parts of several, with
        // no track on their pads.
        QList<ObjectId> gates;
        for (const Sheet &sheet : current.schematic.sheets) {
            for (const Component &component : sheet.components) {
                const Part *part = current.library.findPart(component.part);
                if (part != nullptr && part->unitCount() > 1 && !component.offBoard
                    && !hasTracks(current, component))
                    gates.append(component.id);
            }
        }
        std::optional<Design> best;
        ShortenStep bestStep;
        double bestLength = length - LEAST_GAIN_MM;
        for (const ObjectId &id : turnable(current)) {
            if (stop())
                return shortened;
            Design trial = current;
            for (Placement &placement : trial.board.placements) {
                if (placement.id == id)
                    placement = turnedOver(placement, trial.library);
            }
            const double trialLength = ratsnestLength(trial);
            if (trialLength < bestLength) {
                bestLength = trialLength;
                best = trial;
                bestStep = ShortenStep{ShortenStep::Kind::Turn, placementName(current, id), {},
                                       {}, {}};
            }
        }
        // Inputs swap on any part on the board, of one unit or of several.
        QList<ObjectId> withInputs;
        for (const Sheet &sheet : current.schematic.sheets) {
            for (const Component &component : sheet.components) {
                if (!component.offBoard && !swappableInputs(current, component.id).isEmpty()
                    && !hasTracks(current, component))
                    withInputs.append(component.id);
            }
        }
        for (const ObjectId &id : withInputs) {
            for (const QList<int> &group : swappableInputs(current, id)) {
                for (int i = 0; i < group.size(); ++i) {
                    for (int j = i + 1; j < group.size(); ++j) {
                        if (stop())
                            return shortened;
                        const Design trial =
                            withInputsSwapped(current, id, group.at(i), group.at(j), true);
                        const double trialLength = ratsnestLength(trial);
                        if (trialLength < bestLength) {
                            bestLength = trialLength;
                            best = trial;
                            bestStep = ShortenStep{ShortenStep::Kind::Inputs,
                                                   componentName(current, id), {},
                                                   pinNumberOf(current, id, group.at(i)),
                                                   pinNumberOf(current, id, group.at(j))};
                        }
                    }
                }
            }
        }
        for (int i = 0; i < gates.size(); ++i) {
            for (int j = i + 1; j < gates.size(); ++j) {
                if (stop())
                    return shortened;
                if (gateSwapProblem(current, gates.at(i), gates.at(j)) != GateSwapProblem::None)
                    continue;
                const Design trial = withGatesSwapped(current, gates.at(i), gates.at(j), true);
                const double trialLength = ratsnestLength(trial);
                if (trialLength < bestLength) {
                    bestLength = trialLength;
                    best = trial;
                    bestStep = ShortenStep{ShortenStep::Kind::Gates,
                                           componentName(current, gates.at(i)),
                                           componentName(current, gates.at(j)), {}, {}};
                }
            }
        }
        if (!best)
            return shortened;
        current = *best;
        length = bestLength;
        shortened.lengthAfter = length;
        shortened.steps.append(bestStep);
        switch (bestStep.kind) {
        case ShortenStep::Kind::Gates:
            ++shortened.swaps;
            break;
        case ShortenStep::Kind::Inputs:
            ++shortened.inputs;
            break;
        case ShortenStep::Kind::Turn:
            ++shortened.turns;
            break;
        }
    }
}

} // namespace ppcb
