#include "gateswap.h"

#include "boardupdate.h"
#include "ratsnest.h"

#include <QLineF>

#include <algorithm>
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

// Drawn alike: the same drawing and pins, but for the pins' numbers.
bool drawnAlike(Symbol a, Symbol b)
{
    if (a.pins.size() != b.pins.size())
        return false;
    for (Pin &pin : a.pins)
        pin.number.clear();
    for (Pin &pin : b.pins)
        pin.number.clear();
    a.swappablePins.clear();
    b.swappablePins.clear();
    return a == b;
}

// How long the ratsnest of 'board' is, in millimetres.
double ratsnestLength(const Board &board, const Library &library)
{
    double length = 0;
    for (const RatsnestLine &line : ratsnest(board, library))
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
    std::swap(first->designator, second->designator);
    std::swap(first->unit, second->unit);
    // Each chip keeps its placement: the one tied to either is now the
    // other's.
    for (Placement &placement : result.board.placements) {
        if (placement.component == a)
            placement.component = b;
        else if (placement.component == b)
            placement.component = a;
    }
    if (updateBoard) {
        const BoardUpdate update = boardUpdatedFromSchematic(result);
        result.board = update.board;
        result.project = update.project;
    }
    return result;
}

bool boardInLine(const Design &design)
{
    const BoardUpdate update = boardUpdatedFromSchematic(design);
    return update.sharedNames.isEmpty() && update.changes.isEmpty();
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

// The placements of 'design' that may be turned over: unlocked, of a part
// of one unit whose symbol lets its two pins change places, its footprint
// of two pads of those numbers, no track on them.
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
        if (swappable && !hasTracks(design, *component))
            result.append(placement.id);
    }
    return result;
}

} // namespace

Shortened connectionsShortened(const Design &design,
                               const std::function<bool(int swaps, int turns)> &keepGoing)
{
    Shortened shortened;
    Design &current = shortened.design;
    current = design;
    double length = ratsnestLength(current.board, current.library);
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
        bool bestIsSwap = false;
        double bestLength = length - LEAST_GAIN_MM;
        for (const ObjectId &id : turnable(current)) {
            if (keepGoing && !keepGoing(shortened.swaps, shortened.turns))
                return shortened;
            Design trial = current;
            for (Placement &placement : trial.board.placements) {
                if (placement.id == id)
                    placement = turnedOver(placement, trial.library);
            }
            const double trialLength = ratsnestLength(trial.board, trial.library);
            if (trialLength < bestLength) {
                bestLength = trialLength;
                best = trial;
                bestIsSwap = false;
            }
        }
        for (int i = 0; i < gates.size(); ++i) {
            for (int j = i + 1; j < gates.size(); ++j) {
                if (keepGoing && !keepGoing(shortened.swaps, shortened.turns))
                    return shortened;
                if (gateSwapProblem(current, gates.at(i), gates.at(j)) != GateSwapProblem::None)
                    continue;
                const Design trial = withGatesSwapped(current, gates.at(i), gates.at(j), true);
                const double trialLength = ratsnestLength(trial.board, trial.library);
                if (trialLength < bestLength) {
                    bestLength = trialLength;
                    best = trial;
                    bestIsSwap = true;
                }
            }
        }
        if (!best)
            return shortened;
        current = *best;
        length = bestLength;
        ++(bestIsSwap ? shortened.swaps : shortened.turns);
    }
}

} // namespace ppcb
