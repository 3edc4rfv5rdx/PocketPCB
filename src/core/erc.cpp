#include "erc.h"

#include "joins.h"
#include "sheetedit.h"
#include "wiring.h"

#include <QHash>

#include <algorithm>
#include <climits>

namespace ppcb {

namespace {

// Where to look a pin up: its component and number.
QString pinKey(const ObjectId &component, const QString &number)
{
    return idToString(component) + QLatin1Char('.') + number;
}

ErcProblem problem(ErcKind kind, int sheet, const Point &at, const ObjectId &object,
                   const QString &subject)
{
    ErcProblem result;
    result.kind = kind;
    result.sheet = sheet;
    result.at = at;
    result.object = object;
    result.subject = subject;
    return result;
}

// The ids of what gives a net a name: labels and power symbols.
QSet<ObjectId> nameGivers(const Schematic &schematic)
{
    QSet<ObjectId> ids;
    for (const Sheet &sheet : schematic.sheets) {
        for (const Label &label : sheet.labels)
            ids.insert(label.id);
        for (const PowerSymbol &power : sheet.powerSymbols)
            ids.insert(power.id);
    }
    return ids;
}

// True when a label or a power symbol of 'givers' is on 'net'.
bool hasNameGiver(const Net &net, const QSet<ObjectId> &givers)
{
    for (const QSet<ObjectId> &objects : net.objects) {
        for (const ObjectId &id : objects) {
            if (givers.contains(id))
                return true;
        }
    }
    return false;
}

// The designators more than one component has, but for the units of one
// part of several, each once.
QSet<QString> repeatedDesignators(const Schematic &schematic, const Library &library)
{
    struct Holders
    {
        // Components of parts of one unit, and parts of several.
        int single = 0;
        QSet<QString> parts;
        QSet<QPair<QString, int>> units;
        bool unitTwice = false;
    };
    QHash<QString, Holders> holders;
    for (const Sheet &sheet : schematic.sheets) {
        for (const Component &component : sheet.components) {
            if (component.designator.isEmpty())
                continue;
            Holders &h = holders[component.designator];
            const Part *part = library.findPart(component.part);
            if (part == nullptr || part->unitCount() < 2) {
                ++h.single;
                continue;
            }
            h.parts.insert(component.part);
            const QPair<QString, int> unit{component.part, component.unit};
            h.unitTwice = h.unitTwice || h.units.contains(unit);
            h.units.insert(unit);
        }
    }
    QSet<QString> repeated;
    for (auto it = holders.cbegin(); it != holders.cend(); ++it) {
        if (it->single + it->parts.size() > 1 || it->unitTwice)
            repeated.insert(it.key());
    }
    return repeated;
}

// The units of parts of several that no component is, marked at the
// leaders of their groups.
void checkUnits(const Schematic &schematic, const Library &library, DesignatorStyle style,
                QList<ErcProblem> &problems)
{
    const QHash<ObjectId, ObjectId> leaders = unitLeaders(schematic, library);
    QHash<ObjectId, QSet<int>> unitsOf;
    for (const Sheet &sheet : schematic.sheets) {
        for (const Component &component : sheet.components) {
            const auto it = leaders.constFind(component.id);
            if (it != leaders.constEnd())
                unitsOf[*it].insert(component.unit);
        }
    }
    for (int s = 0; s < schematic.sheets.size(); ++s) {
        for (const Component &component : schematic.sheets.at(s).components) {
            if (!unitsOf.contains(component.id))
                continue;
            const Part *part = library.findPart(component.part);
            for (int unit = 0; unit < part->unitCount(); ++unit) {
                if (!unitsOf.value(component.id).contains(unit)) {
                    const Symbol *symbol = library.findSymbolOfPart(component.part, unit);
                    const ErcKind kind = symbol != nullptr && symbol->supplyUnit
                                             ? ErcKind::MissingPowerUnit
                                             : ErcKind::MissingUnit;
                    problems.append(problem(kind, s, component.at, component.id,
                                            component.designator + unitSuffix(unit, style)));
                }
            }
        }
    }
}

void checkComponents(const Sheet &sheet, int index, const Library &library,
                     const QSet<QString> &repeated, const QSet<QString> &links,
                     QList<ErcProblem> &problems)
{
    for (const Component &component : sheet.components) {
        const Part *part = library.findPart(component.part);
        if (component.value.trimmed().isEmpty() && part != nullptr && !part->noValue) {
            problems.append(problem(ErcKind::EmptyValue, index, component.at, component.id,
                                    component.designator));
        }
    }
    for (const Component &component : sheet.components) {
        if (component.designator.trimmed().isEmpty()) {
            problems.append(problem(ErcKind::EmptyDesignator, index, component.at, component.id,
                                    component.part));
        }
    }
    for (const Component &component : sheet.components) {
        if (repeated.contains(component.designator)) {
            problems.append(problem(ErcKind::DuplicateDesignator, index, component.at,
                                    component.id, component.designator));
        }
    }
    for (const Component &component : sheet.components) {
        if (links.contains(component.designator)) {
            problems.append(problem(ErcKind::LinkDesignator, index, component.at, component.id,
                                    component.designator));
        }
    }
}

// The ids of the power symbols.
QSet<ObjectId> powerSymbolIds(const Schematic &schematic)
{
    QSet<ObjectId> ids;
    for (const Sheet &sheet : schematic.sheets) {
        for (const PowerSymbol &power : sheet.powerSymbols)
            ids.insert(power.id);
    }
    return ids;
}

// The type of the pin 'number' of the component 'component', drawn with
// 'symbols' (by component); passive when its symbol is missing.
PinType typeOf(const QHash<ObjectId, const Symbol *> &symbols, const ObjectId &component,
               const QString &number)
{
    const Symbol *symbol = symbols.value(component, nullptr);
    return symbol == nullptr ? PinType::Passive : pinType(*symbol, number);
}

// The symbols of the components of 'sheet', by component.
void addSymbols(const Sheet &sheet, const Library &library,
                QHash<ObjectId, const Symbol *> &symbols)
{
    for (const Component &component : sheet.components) {
        const Symbol *symbol = library.findSymbolOfPart(component.part, component.unit);
        if (symbol != nullptr)
            symbols.insert(component.id, symbol);
    }
}

// Ends of wires on a bus whose net has no name from 'givers', one problem
// for each point. Returns the nets of those wires: with no name they are on
// this sheet alone.
QSet<int> checkBusWires(const Sheet &sheet, int index, const QList<Net> &all,
                        const QSet<ObjectId> &givers, QList<ErcProblem> &problems)
{
    QHash<ObjectId, int> netOfObject;
    for (int n = 0; n < all.size(); ++n) {
        for (const ObjectId &id : all.at(n).objects.value(index))
            netOfObject.insert(id, n);
    }
    QSet<int> found;
    QList<Point> marked;
    for (const Wire &wire : sheet.wires) {
        const int net = netOfObject.value(wire.id, -1);
        if (wire.points.isEmpty() || net < 0 || hasNameGiver(all.at(net), givers))
            continue;
        for (const Point &end : {wire.points.first(), wire.points.last()}) {
            if (marked.contains(end) || !isOnBus(sheet, end))
                continue;
            marked.append(end);
            found.insert(net);
            problems.append(problem(ErcKind::UnlabelledBusWire, index, end, wire.id,
                                    pinsText(all.at(net).pins)));
        }
    }
    return found;
}

// Pins joined to nothing, but those on the nets 'busNets', whose wires are
// told of where they enter a bus; and no-connect marks where they do not
// belong.
void checkPins(const Sheet &sheet, int index, const Library &library, const QList<Net> &all,
               const QHash<QString, int> &netOfPin, const QSet<ObjectId> &givers,
               const QSet<int> &busNets, QList<ErcProblem> &problems)
{
    QHash<ObjectId, QString> designators;
    for (const Component &component : sheet.components)
        designators.insert(component.id, component.designator);
    QHash<ObjectId, const Symbol *> symbols;
    addSymbols(sheet, library, symbols);
    QList<ErcProblem> marks;
    for (const SheetPin &pin : sheetPins(sheet, library)) {
        // A power symbol's point has no number.
        if (pin.number.isEmpty())
            continue;
        const int net = netOfPin.value(pinKey(pin.owner, pin.number), -1);
        const bool joined = net >= 0
                            && (all.at(net).pins.size() > 1 || hasNameGiver(all.at(net), givers));
        const auto mark = std::find_if(sheet.noConnects.cbegin(), sheet.noConnects.cend(),
                                       [&pin](const NoConnect &m) { return m.at == pin.at; });
        const QString name = designators.value(pin.owner) + QLatin1Char('.') + pin.number;
        // An unused pin wants nothing; one joined is ConnectedUnusedPin.
        const bool unused = typeOf(symbols, pin.owner, pin.number) == PinType::Unused;
        if (!joined && mark == sheet.noConnects.cend() && !unused && !busNets.contains(net))
            problems.append(problem(ErcKind::UnconnectedPin, index, pin.at, pin.owner, name));
        else if (joined && mark != sheet.noConnects.cend())
            marks.append(problem(ErcKind::MisplacedNoConnect, index, mark->at, mark->id, name));
    }
    const QList<Point> partPins = partPinPoints(sheet, library);
    for (const NoConnect &mark : sheet.noConnects) {
        if (!partPins.contains(mark.at))
            marks.append(problem(ErcKind::MisplacedNoConnect, index, mark.at, mark.id, QString()));
    }
    problems.append(marks);
}

// The nets of 'all' that reach the board: a pin of a component on the
// board is on them.
QSet<int> boardNets(const Schematic &schematic, const QList<Net> &all)
{
    QSet<ObjectId> onBoard;
    for (const Sheet &sheet : schematic.sheets) {
        for (const Component &component : sheet.components) {
            if (!component.offBoard)
                onBoard.insert(component.id);
        }
    }
    QSet<int> reaching;
    for (int n = 0; n < all.size(); ++n) {
        const bool reaches = std::any_of(all.at(n).pins.cbegin(), all.at(n).pins.cend(),
                                         [&onBoard](const NetPin &pin) {
                                             return onBoard.contains(pin.component);
                                         });
        if (reaches)
            reaching.insert(n);
    }
    return reaching;
}

void checkLabelsAndWires(const Sheet &sheet, int index, const Library &library,
                         QList<ErcProblem> &problems)
{
    const QList<SheetPin> allPins = sheetPins(sheet, library);
    QList<Point> pins;
    for (const SheetPin &pin : allPins)
        pins.append(pin.at);
    const auto onAWire = [&sheet](const Point &point, const ObjectId &except) {
        return std::any_of(sheet.wires.cbegin(), sheet.wires.cend(), [&](const Wire &wire) {
            return wire.id != except && isOnWire(wire, point);
        });
    };
    for (const Label &label : sheet.labels) {
        if (!pins.contains(label.at) && !onAWire(label.at, ObjectId()))
            problems.append(problem(ErcKind::LooseLabel, index, label.at, label.id, label.text));
    }
    for (const Wire &wire : sheet.wires) {
        if (wire.points.isEmpty())
            continue;
        QList<Point> ends = {wire.points.first()};
        if (wire.points.size() > 1)
            ends.append(wire.points.last());
        for (const Point &end : ends) {
            // A pin holds it when it joins the wire, not when the wire runs
            // on along its line (pinJoinsWire()).
            const bool onPin = std::any_of(
                allPins.cbegin(), allPins.cend(), [&](const SheetPin &pin) {
                    return pin.at == end && pinJoinsWire(pin, wire.points);
                });
            const bool held =
                onPin || onAWire(end, wire.id) || isOnBus(sheet, end)
                || std::any_of(sheet.labels.cbegin(), sheet.labels.cend(),
                               [&end](const Label &label) { return label.at == end; });
            if (!held)
                problems.append(problem(ErcKind::LooseWireEnd, index, end, wire.id, QString()));
        }
    }
}

Coord cross(const Point &a, const Point &b)
{
    return a.x * b.y - a.y * b.x;
}

// The middle of the stretch the segments a1-a2 and b1-b2 share, when they
// lie on one line and share more than a point.
bool sharedMiddle(const Point &a1, const Point &a2, const Point &b1, const Point &b2, Point &middle)
{
    const Point along = a2 - a1;
    if (along == Point() || b1 == b2 || cross(b1 - a1, along) != 0 || cross(b2 - a1, along) != 0)
        return false;
    // Measured along the axis the segment runs most along.
    const bool byX = qAbs(along.x) >= qAbs(along.y);
    const auto axis = [byX](const Point &p) { return byX ? p.x : p.y; };
    const Coord low = qMax(qMin(axis(a1), axis(a2)), qMin(axis(b1), axis(b2)));
    const Coord high = qMin(qMax(axis(a1), axis(a2)), qMax(axis(b1), axis(b2)));
    if (high <= low)
        return false;
    const Coord at = low + (high - low) / 2;
    const Coord span = axis(a2) - axis(a1);
    const Coord offset = at - axis(a1);
    middle = byX ? Point{at, a1.y + along.y * offset / span}
                 : Point{a1.x + along.x * offset / span, at};
    return true;
}

void checkOverlaps(const Sheet &sheet, int index, QList<ErcProblem> &problems)
{
    for (int i = 0; i < sheet.wires.size(); ++i) {
        const QList<Point> &a = sheet.wires.at(i).points;
        for (int j = i; j < sheet.wires.size(); ++j) {
            const Wire &later = sheet.wires.at(j);
            const QList<Point> &b = later.points;
            for (int sa = 0; sa + 1 < a.size(); ++sa) {
                // On the same wire, each two segments once.
                for (int sb = i == j ? sa + 1 : 0; sb + 1 < b.size(); ++sb) {
                    Point middle;
                    if (sharedMiddle(a.at(sa), a.at(sa + 1), b.at(sb), b.at(sb + 1), middle)) {
                        problems.append(problem(ErcKind::OverlappingWires, index, middle,
                                                later.id, QString()));
                    }
                }
            }
        }
    }
}

void checkWiresAlongPins(const Sheet &sheet, int index, const Library &library,
                         QList<ErcProblem> &problems)
{
    QHash<ObjectId, QString> designators;
    for (const Component &component : sheet.components)
        designators.insert(component.id, component.designator);
    const QList<SheetPin> pins = sheetPins(sheet, library);
    for (const Wire &wire : sheet.wires) {
        for (int s = 0; s + 1 < wire.points.size(); ++s) {
            for (const SheetPin &pin : pins) {
                // A power symbol's point has no number and no line.
                if (pin.number.isEmpty())
                    continue;
                Point middle;
                if (sharedMiddle(wire.points.at(s), wire.points.at(s + 1), pin.at, pin.bodyEnd,
                                 middle)) {
                    problems.append(problem(ErcKind::WireAlongPin, index, middle, wire.id,
                                            designators.value(pin.owner) + QLatin1Char('.')
                                                + pin.number));
                }
            }
        }
    }
}

// True when 'point' lies on the segment a-b, ends included.
bool onSegment(const Point &a, const Point &b, const Point &point)
{
    return cross(point - a, b - a) == 0 && point.x >= qMin(a.x, b.x) && point.x <= qMax(a.x, b.x)
           && point.y >= qMin(a.y, b.y) && point.y <= qMax(a.y, b.y);
}

// The wires as a graph: its nodes are the corners and ends of the wires,
// one lying on another's segment cutting it there; a segment cut this way
// gives an edge for each piece. A crossing makes no node. An edge between
// nodes already joined closes a loop; one met before (wires lying on each
// other) is left out.
void checkLoops(const Sheet &sheet, int index, QList<ErcProblem> &problems)
{
    QList<Point> nodes;
    QHash<QPair<Coord, Coord>, int> nodeAt;
    for (const Wire &wire : sheet.wires) {
        for (const Point &point : wire.points) {
            const QPair<Coord, Coord> key(point.x, point.y);
            if (!nodeAt.contains(key)) {
                nodeAt.insert(key, int(nodes.size()));
                nodes.append(point);
            }
        }
    }
    Joins joins;
    for (int i = 0; i < nodes.size(); ++i)
        joins.add();
    QSet<QPair<int, int>> edges;
    for (const Wire &wire : sheet.wires) {
        for (int s = 0; s + 1 < wire.points.size(); ++s) {
            const Point a = wire.points.at(s);
            const Point b = wire.points.at(s + 1);
            if (a == b)
                continue;
            // The nodes on the segment, from 'a' on.
            QList<int> on;
            for (int n = 0; n < nodes.size(); ++n) {
                if (onSegment(a, b, nodes.at(n)))
                    on.append(n);
            }
            const auto distance = [&](int n) {
                return qAbs(nodes.at(n).x - a.x) + qAbs(nodes.at(n).y - a.y);
            };
            std::sort(on.begin(), on.end(), [&](int l, int r) { return distance(l) < distance(r); });
            for (int k = 0; k + 1 < on.size(); ++k) {
                const QPair<int, int> edge(qMin(on.at(k), on.at(k + 1)),
                                           qMax(on.at(k), on.at(k + 1)));
                if (edges.contains(edge))
                    continue;
                edges.insert(edge);
                if (joins.root(edge.first) == joins.root(edge.second)) {
                    const Point from = nodes.at(edge.first);
                    const Point to = nodes.at(edge.second);
                    const Point middle{from.x + (to.x - from.x) / 2, from.y + (to.y - from.y) / 2};
                    problems.append(problem(ErcKind::WireLoop, index, middle, wire.id, QString()));
                } else {
                    joins.join(edge.first, edge.second);
                }
            }
        }
    }
}

// Pins of off-board components on the nets of 'reaching' with no way of
// their own to a pin of a connector on the board: the wires setting out
// from the pin one way, past corners, branches and other off-board pins,
// up to the connectors' pins, must reach one and no pin of another
// component on the board. Wires of several off-board pins may so meet at
// one connector; a wire meeting a pin on the board first is the board's
// net, not the pin's own, and a label or a power symbol joins a net, not a
// wire to a contact.
void checkOffBoardPins(const Sheet &sheet, int index, const Library &library,
                       const QHash<QString, int> &netOfPin, const QSet<int> &reaching,
                       QList<ErcProblem> &problems)
{
    QHash<ObjectId, const Component *> components;
    for (const Component &component : sheet.components)
        components.insert(component.id, &component);
    // The nodes: the corners and ends of the wires and the pins, one per
    // point; what stands on each.
    QList<Point> nodes;
    QHash<QPair<Coord, Coord>, int> nodeAt;
    QList<bool> connectorAt;
    QList<bool> boardPinAt;
    const auto nodeOf = [&](const Point &point) {
        const QPair<Coord, Coord> key(point.x, point.y);
        const auto it = nodeAt.constFind(key);
        if (it != nodeAt.constEnd())
            return *it;
        nodeAt.insert(key, int(nodes.size()));
        nodes.append(point);
        connectorAt.append(false);
        boardPinAt.append(false);
        return int(nodes.size()) - 1;
    };
    QList<SheetPin> farPins;
    for (const SheetPin &pin : sheetPins(sheet, library)) {
        const Component *component = components.value(pin.owner, nullptr);
        if (component == nullptr || pin.number.isEmpty())
            continue;
        const int node = nodeOf(pin.at);
        if (component->offBoard) {
            farPins.append(pin);
            continue;
        }
        const Part *part = library.findPart(component->part);
        if (part != nullptr && part->connector)
            connectorAt[node] = true;
        else
            boardPinAt[node] = true;
    }
    // What joins a wire where it lies on it: a pin and an end of a wire,
    // as the nets have it; another wire's corner does not. The pins'
    // nodes are all made by now.
    QSet<int> joining;
    for (int n = 0; n < nodes.size(); ++n)
        joining.insert(n);
    for (const Wire &wire : sheet.wires) {
        for (int k = 0; k < wire.points.size(); ++k) {
            const int node = nodeOf(wire.points.at(k));
            if (k == 0 || k + 1 == wire.points.size())
                joining.insert(node);
        }
    }
    // Each segment cut at the nodes joining it: an edge for each piece.
    QList<QSet<int>> adjacent(nodes.size());
    for (const Wire &wire : sheet.wires) {
        for (int k = 0; k + 1 < wire.points.size(); ++k) {
            const Point from = wire.points.at(k);
            const Point to = wire.points.at(k + 1);
            if (from == to)
                continue;
            QList<int> on{nodeAt.value({from.x, from.y}), nodeAt.value({to.x, to.y})};
            for (const int n : joining) {
                if (!on.contains(n) && onSegment(from, to, nodes.at(n)))
                    on.append(n);
            }
            const auto distance = [&](int n) {
                return qAbs(nodes.at(n).x - from.x) + qAbs(nodes.at(n).y - from.y);
            };
            std::sort(on.begin(), on.end(), [&](int l, int r) { return distance(l) < distance(r); });
            for (int i = 0; i + 1 < on.size(); ++i) {
                adjacent[on.at(i)].insert(on.at(i + 1));
                adjacent[on.at(i + 1)].insert(on.at(i));
            }
        }
    }
    // The wiring off the board from 'start' that sets out to 'first',
    // past branches and off-board pins up to the connectors' pins, reaches
    // one and no pin on the board.
    const auto wayServes = [&](int start, int first) {
        QSet<int> seen{start};
        QList<int> next;
        bool connector = false;
        const auto visit = [&](int node) {
            seen.insert(node);
            // The wiring off the board ends at a connector's pin.
            if (connectorAt.at(node)) {
                connector = true;
                return true;
            }
            // The board's net met with no connector between.
            if (boardPinAt.at(node))
                return false;
            next.append(node);
            return true;
        };
        if (!visit(first))
            return false;
        while (!next.isEmpty()) {
            const int node = next.takeLast();
            for (const int other : adjacent.at(node)) {
                if (!seen.contains(other) && !visit(other))
                    return false;
            }
        }
        return connector;
    };
    // A pin with a way of its own to a connector, whatever its other wires
    // join.
    const auto served = [&](int start) {
        if (connectorAt.at(start))
            return true;
        for (const int first : adjacent.at(start)) {
            if (wayServes(start, first))
                return true;
        }
        return false;
    };
    for (const SheetPin &pin : farPins) {
        if (!reaching.contains(netOfPin.value(pinKey(pin.owner, pin.number), -1))
            || served(nodeAt.value({pin.at.x, pin.at.y})))
            continue;
        problems.append(problem(ErcKind::OffBoardPinWithoutConnector, index, pin.at, pin.owner,
                                components.value(pin.owner)->designator + QLatin1Char('.')
                                    + pin.number));
    }
}

// Components with two pins, both on one net.
void checkShorts(const Sheet &sheet, int index, const Library &library,
                 const QHash<QString, int> &netOfPin, QList<ErcProblem> &problems)
{
    for (const Component &component : sheet.components) {
        const Symbol *symbol = library.findSymbolOfPart(component.part, component.unit);
        if (symbol == nullptr || symbol->pins.size() != 2)
            continue;
        const int first =
            netOfPin.value(pinKey(component.id, componentPinNumber(component, *symbol, 0)), -1);
        const int second =
            netOfPin.value(pinKey(component.id, componentPinNumber(component, *symbol, 1)), -1);
        if (first >= 0 && first == second) {
            problems.append(problem(ErcKind::ShortedComponent, index, component.at, component.id,
                                    component.designator));
        }
    }
}

// Nets with two names, and names given that the table gives another net.
void checkNames(const Schematic &schematic, const QList<Net> &all, QList<ErcProblem> &problems)
{
    QHash<ObjectId, int> netOfObject;
    QHash<QString, int> netOfTableName;
    for (int n = 0; n < all.size(); ++n) {
        for (const QSet<ObjectId> &objects : all.at(n).objects) {
            for (const ObjectId &id : objects)
                netOfObject.insert(id, n);
        }
        if (!all.at(n).tableName.isEmpty())
            netOfTableName.insert(all.at(n).tableName, n);
    }

    // The first label or power symbol, sheet by sheet, giving net 'net' one
    // of 'names'; 'sheet' is -1 when there is none.
    struct Giver
    {
        int sheet = -1;
        Point at;
        ObjectId id;
    };
    const auto giverOf = [&](int net, const QStringList &names) {
        for (int s = 0; s < schematic.sheets.size(); ++s) {
            const Sheet &sheet = schematic.sheets.at(s);
            for (const PowerSymbol &power : sheet.powerSymbols) {
                if (names.contains(power.name) && netOfObject.value(power.id, -1) == net)
                    return Giver{s, power.at, power.id};
            }
            for (const Label &label : sheet.labels) {
                if (names.contains(label.text) && netOfObject.value(label.id, -1) == net)
                    return Giver{s, label.at, label.id};
            }
        }
        return Giver();
    };

    for (int n = 0; n < all.size(); ++n) {
        const Net &net = all.at(n);
        if (net.otherNames.isEmpty())
            continue;
        const Giver giver = giverOf(n, net.otherNames);
        problems.append(problem(ErcKind::TwoNames, giver.sheet, giver.at, giver.id,
                                (QStringList{net.name} + net.otherNames).join(QStringLiteral(", "))));
    }

    for (int s = 0; s < schematic.sheets.size(); ++s) {
        const Sheet &sheet = schematic.sheets.at(s);
        const auto check = [&](const ObjectId &id, const Point &at, const QString &name) {
            const int owner = netOfTableName.value(name, -1);
            if (owner >= 0 && netOfObject.value(id, -1) != owner)
                problems.append(problem(ErcKind::NameOfAnotherNet, s, at, id, name));
        };
        for (const PowerSymbol &power : sheet.powerSymbols)
            check(power.id, power.at, power.name);
        for (const Label &label : sheet.labels)
            check(label.id, label.at, label.text);
    }
}

// The checks by the types of pins of the nets 'all': see JoinedOutputs and
// the kinds after it.
void checkPinTypes(const Schematic &schematic, const Library &library, const QList<Net> &all,
                   const QSet<ObjectId> &givers, QList<ErcProblem> &problems)
{
    struct Place
    {
        int sheet = -1;
        Point at;
    };
    QHash<QString, Place> placeOf;
    QHash<ObjectId, const Symbol *> symbols;
    for (int s = 0; s < schematic.sheets.size(); ++s) {
        const Sheet &sheet = schematic.sheets.at(s);
        addSymbols(sheet, library, symbols);
        for (const SheetPin &pin : sheetPins(sheet, library)) {
            if (!pin.number.isEmpty())
                placeOf.insert(pinKey(pin.owner, pin.number), Place{s, pin.at});
        }
    }
    const QSet<ObjectId> powers = powerSymbolIds(schematic);
    // A problem about 'pins', marked at the first of them.
    const auto report = [&](ErcKind kind, const QList<NetPin> &pins) {
        const NetPin &first = pins.first();
        const Place place = placeOf.value(pinKey(first.component, first.number));
        problems.append(problem(kind, place.sheet, place.at, first.component, pinsText(pins)));
    };

    for (const Net &net : all) {
        // A pin joined to nothing is UnconnectedPin's.
        if (net.pins.size() < 2 && !hasNameGiver(net, givers))
            continue;
        // The pins of the net of the types 'types', in its order.
        const auto pinsOf = [&](std::initializer_list<PinType> types) {
            QList<NetPin> found;
            for (const NetPin &pin : net.pins) {
                const PinType type = typeOf(symbols, pin.component, pin.number);
                if (std::find(types.begin(), types.end(), type) != types.end())
                    found.append(pin);
            }
            return found;
        };
        const QList<NetPin> outputs = pinsOf({PinType::Output, PinType::PowerOutput});
        const QList<NetPin> plainOutputs = pinsOf({PinType::Output});
        const QList<NetPin> collectors = pinsOf({PinType::OpenCollector});
        const QList<NetPin> supplies = pinsOf({PinType::PowerInput});
        const QList<NetPin> inputs = pinsOf({PinType::Input});
        const QList<NetPin> unused = pinsOf({PinType::Unused});
        const bool powerSymbol = hasNameGiver(net, powers);

        if (outputs.size() >= 2 || (!outputs.isEmpty() && !collectors.isEmpty()))
            report(ErcKind::JoinedOutputs, pinsOf({PinType::Output, PinType::PowerOutput,
                                                   PinType::OpenCollector}));
        if (!supplies.isEmpty() && !plainOutputs.isEmpty())
            report(ErcKind::PowerPinOnOutput, pinsOf({PinType::PowerInput, PinType::Output}));
        else if (!supplies.isEmpty() && !powerSymbol
                 && pinsOf({PinType::PowerOutput}).isEmpty())
            report(ErcKind::UnpoweredPowerPin, supplies);
        if (!inputs.isEmpty() && inputs.size() + unused.size() == net.pins.size() && !powerSymbol)
            report(ErcKind::UndrivenInputs, inputs);
        for (const NetPin &pin : unused)
            report(ErcKind::ConnectedUnusedPin, {pin});
    }
}

void checkPinGroups(const Project &project, const QHash<QString, int> &netOfPin,
                    QList<ErcProblem> &problems)
{
    for (const PinGroup &group : project.pinGroups) {
        QSet<int> nets;
        for (const PinRef &pin : group.pins) {
            const int net = netOfPin.value(pinKey(pin.component, pin.number), -1);
            if (net >= 0)
                nets.insert(net);
        }
        if (nets.size() > 1)
            problems.append(
                problem(ErcKind::SplitPinGroup, -1, Point(), ObjectId(), group.netClass));
    }
}

void checkTableNames(const Project &project, const QList<Net> &all, QList<ErcProblem> &problems)
{
    for (const NetByPins &byPins : project.netsByPins) {
        // A name with no class only names a net for the board: nothing is lost.
        if (!project.classOfNet.contains(byPins.name))
            continue;
        const bool held = std::any_of(all.cbegin(), all.cend(), [&byPins](const Net &net) {
            return net.tableName == byPins.name || net.mergedTableNames.contains(byPins.name);
        });
        if (!held)
            problems.append(problem(ErcKind::LostTableName, -1, Point(), ObjectId(), byPins.name));
    }
}

} // namespace

bool operator==(const ErcProblem &a, const ErcProblem &b)
{
    return a.kind == b.kind && a.sheet == b.sheet && a.at == b.at && a.object == b.object
           && a.subject == b.subject;
}

bool ercIsError(ErcKind kind)
{
    switch (kind) {
    case ErcKind::EmptyDesignator:
    case ErcKind::DuplicateDesignator:
    case ErcKind::LinkDesignator:
    case ErcKind::UnconnectedPin:
    case ErcKind::UnlabelledBusWire:
    case ErcKind::OffBoardPinWithoutConnector:
    case ErcKind::ShortedComponent:
    case ErcKind::TwoNames:
    case ErcKind::NameOfAnotherNet:
    case ErcKind::JoinedOutputs:
    case ErcKind::PowerPinOnOutput:
        return true;
    case ErcKind::EmptyValue:
    case ErcKind::MissingUnit:
    case ErcKind::MissingPowerUnit:
    case ErcKind::MisplacedNoConnect:
    case ErcKind::LooseLabel:
    case ErcKind::LooseWireEnd:
    case ErcKind::OverlappingWires:
    case ErcKind::WireAlongPin:
    case ErcKind::WireLoop:
    case ErcKind::LostTableName:
    case ErcKind::UnpoweredPowerPin:
    case ErcKind::UndrivenInputs:
    case ErcKind::ConnectedUnusedPin:
    case ErcKind::SplitPinGroup:
        break;
    }
    return false;
}

QList<ErcProblem> checkSchematic(const Schematic &schematic, const Library &library,
                                 const Project &project, const QList<Net> &all,
                                 const QStringList &links)
{
    const QSet<QString> linkSet(links.cbegin(), links.cend());
    const QSet<QString> repeated = repeatedDesignators(schematic, library);
    QHash<QString, int> netOfPin;
    for (int n = 0; n < all.size(); ++n) {
        for (const NetPin &pin : all.at(n).pins)
            netOfPin.insert(pinKey(pin.component, pin.number), n);
    }
    const QSet<ObjectId> givers = nameGivers(schematic);
    const QSet<int> reaching = boardNets(schematic, all);

    QList<ErcProblem> problems;
    for (int s = 0; s < schematic.sheets.size(); ++s) {
        const Sheet &sheet = schematic.sheets.at(s);
        checkComponents(sheet, s, library, repeated, linkSet, problems);
        const QSet<int> busNets = checkBusWires(sheet, s, all, givers, problems);
        checkPins(sheet, s, library, all, netOfPin, givers, busNets, problems);
        checkOffBoardPins(sheet, s, library, netOfPin, reaching, problems);
        checkLabelsAndWires(sheet, s, library, problems);
        checkOverlaps(sheet, s, problems);
        checkWiresAlongPins(sheet, s, library, problems);
        checkLoops(sheet, s, problems);
        checkShorts(sheet, s, library, netOfPin, problems);
    }
    checkUnits(schematic, library, project.designatorStyle, problems);
    checkNames(schematic, all, problems);
    checkPinTypes(schematic, library, all, givers, problems);
    checkTableNames(project, all, problems);
    checkPinGroups(project, netOfPin, problems);

    // Sheet by sheet, the project's own last; kind by kind on each.
    std::stable_sort(problems.begin(), problems.end(),
                     [](const ErcProblem &a, const ErcProblem &b) {
                         const int sheetA = a.sheet < 0 ? INT_MAX : a.sheet;
                         const int sheetB = b.sheet < 0 ? INT_MAX : b.sheet;
                         if (sheetA != sheetB)
                             return sheetA < sheetB;
                         return int(a.kind) < int(b.kind);
                     });
    return problems;
}

} // namespace ppcb
