#include "netlist.h"

#include "joins.h"
#include "sheetedit.h"
#include "wiring.h"

#include <QHash>

#include <algorithm>

namespace ppcb {

namespace {

// What a net's table name starts with, a number after it.
const char TABLE_NAME_PREFIX[] = "NN";
// What the name of a net with no name of its own starts with, a number
// after it.
const char AUTO_NAME_PREFIX[] = "TempN";

// What a node of the nets stands for.
struct Node
{
    enum class Kind { Wire, Pin, Power, Label };
    Kind kind = Kind::Wire;
    int sheet = 0;
    ObjectId id;
    // A pin: of the component 'id'.
    NetPin pin;
    // A power symbol or a label: the name it gives.
    QString name;
};

bool pinLess(const NetPin &a, const NetPin &b)
{
    if (a.designator != b.designator)
        return naturalLess(a.designator, b.designator);
    return naturalLess(a.number, b.number);
}

} // namespace

bool operator==(const NetPin &a, const NetPin &b)
{
    return a.component == b.component && a.designator == b.designator && a.number == b.number;
}

bool netHasPin(const Net &net, const ObjectId &component, const QString &number)
{
    return std::any_of(net.pins.cbegin(), net.pins.cend(), [&](const NetPin &pin) {
        return pin.component == component && pin.number == number;
    });
}

int netAt(const QList<Net> &nets, const Schematic &schematic, const Library &library, int sheet,
          const QPointF &point, double tolerance)
{
    if (sheet < 0 || sheet >= schematic.sheets.size())
        return -1;
    const Sheet &on = schematic.sheets.at(sheet);
    // The net drawn with a wire, a label or a power symbol of the sheet.
    const auto netOf = [&](const ObjectId &id) {
        for (int i = 0; i < nets.size(); ++i) {
            if (nets.at(i).objects.value(sheet).contains(id))
                return i;
        }
        return -1;
    };
    // The power shown after a value would only widen the rectangle of a
    // component, which is on no net itself: without it is near enough.
    const QList<SheetObjectShape> shapes = sheetObjectShapes(on, library, ComponentShown());
    const ObjectId hit = objectAt(shapes, point, tolerance);
    // A wire comes first, as objectAt() takes a line before a rectangle.
    const bool byLine =
        std::any_of(shapes.cbegin(), shapes.cend(), [&hit](const SheetObjectShape &shape) {
            return shape.id == hit && !shape.polyline.isEmpty();
        });
    if (byLine) {
        const int net = netOf(hit);
        if (net >= 0)
            return net;
    }
    // Then the line of a pin, thinner than the rectangle around its owner.
    for (const SheetPin &pin : sheetPins(on, library)) {
        QPolygonF line;
        line << toMm(pin.at) << toMm(pin.bodyEnd);
        if (!isNearPolyline(line, point, tolerance))
            continue;
        // A power symbol is drawn with its net; a component's pin is on one.
        const int net = netOf(pin.owner);
        if (net >= 0)
            return net;
        for (int i = 0; i < nets.size(); ++i) {
            if (netHasPin(nets.at(i), pin.owner, pin.number))
                return i;
        }
        return -1;
    }
    return netOf(hit);
}

bool naturalLess(const QString &a, const QString &b)
{
    int i = 0;
    int j = 0;
    while (i < a.size() && j < b.size()) {
        if (a.at(i).isDigit() && b.at(j).isDigit()) {
            int ei = i;
            int ej = j;
            while (ei < a.size() && a.at(ei).isDigit())
                ++ei;
            while (ej < b.size() && b.at(ej).isDigit())
                ++ej;
            // Without the zeros in front, the longer number is the larger.
            QString x = a.mid(i, ei - i);
            QString y = b.mid(j, ej - j);
            while (x.size() > 1 && x.startsWith(QLatin1Char('0')))
                x.remove(0, 1);
            while (y.size() > 1 && y.startsWith(QLatin1Char('0')))
                y.remove(0, 1);
            if (x.size() != y.size())
                return x.size() < y.size();
            if (x != y)
                return x < y;
            i = ei;
            j = ej;
            continue;
        }
        if (a.at(i) != b.at(j))
            return a.at(i) < b.at(j);
        ++i;
        ++j;
    }
    return a.size() - i < b.size() - j;
}

QList<Net> nets(const Schematic &schematic, const Library &library, const Project &project)
{
    Joins joins;
    QList<Node> nodes;
    const auto addNode = [&](const Node &node) {
        nodes.append(node);
        return joins.add();
    };
    // The first node of each name: the others of that name join it.
    QHash<QString, int> byName;
    const auto joinName = [&](const QString &name, int node) {
        const auto it = byName.constFind(name);
        if (it == byName.constEnd())
            byName.insert(name, node);
        else
            joins.join(node, *it);
    };

    for (int s = 0; s < schematic.sheets.size(); ++s) {
        const Sheet &sheet = schematic.sheets.at(s);
        // The things with a point: pins, power symbols and labels. The
        // lines of the pins, in the order of sheetPins(), as the other end
        // of each thing's line: its own point for a label.
        QList<QPair<Point, int>> points;
        QList<Point> lineEnds;
        const QList<SheetPin> pins = sheetPins(sheet, library);
        for (const Component &component : sheet.components) {
            const Symbol *symbol = library.findSymbolOfPart(component.part, component.unit);
            if (symbol == nullptr)
                continue;
            for (int i = 0; i < symbol->pins.size(); ++i) {
                Node node;
                node.kind = Node::Kind::Pin;
                node.sheet = s;
                node.id = component.id;
                node.pin = NetPin{component.id, component.designator,
                                  componentPinNumber(component, *symbol, i)};
                const SheetPin &pin = pins.at(points.size());
                points.append({pin.at, addNode(node)});
                lineEnds.append(pin.bodyEnd);
            }
        }
        for (const PowerSymbol &power : sheet.powerSymbols) {
            Node node;
            node.kind = Node::Kind::Power;
            node.sheet = s;
            node.id = power.id;
            node.name = power.name;
            const int index = addNode(node);
            points.append({power.at, index});
            lineEnds.append(pins.at(points.size() - 1).bodyEnd);
            joinName(power.name, index);
        }
        for (const Label &label : sheet.labels) {
            Node node;
            node.kind = Node::Kind::Label;
            node.sheet = s;
            node.id = label.id;
            node.name = label.text;
            const int index = addNode(node);
            points.append({label.at, index});
            lineEnds.append(label.at);
            joinName(label.text, index);
        }
        // What stands at one point is joined.
        for (int i = 0; i < points.size(); ++i) {
            for (int j = i + 1; j < points.size(); ++j) {
                if (points.at(i).first == points.at(j).first)
                    joins.join(points.at(i).second, points.at(j).second);
            }
        }
        QList<int> wireNodes;
        for (const Wire &wire : sheet.wires) {
            Node node;
            node.kind = Node::Kind::Wire;
            node.sheet = s;
            node.id = wire.id;
            const int index = addNode(node);
            wireNodes.append(index);
            for (int i = 0; i < points.size(); ++i) {
                if (pinJoinsWire(points.at(i).first, lineEnds.at(i), wire.points))
                    joins.join(index, points.at(i).second);
            }
        }
        for (int i = 0; i < sheet.wires.size(); ++i) {
            for (int j = i + 1; j < sheet.wires.size(); ++j) {
                if (wiresJoined(sheet.wires.at(i).points, sheet.wires.at(j).points))
                    joins.join(wireNodes.at(i), wireNodes.at(j));
            }
        }
    }

    // The nodes gathered by net.
    QMap<int, Net> byRoot;
    QHash<int, QStringList> powerNames;
    QHash<int, QStringList> labelNames;
    for (int i = 0; i < nodes.size(); ++i) {
        const Node &node = nodes.at(i);
        const int root = joins.root(i);
        Net &net = byRoot[root];
        switch (node.kind) {
        case Node::Kind::Pin:
            net.pins.append(node.pin);
            break;
        case Node::Kind::Power:
            powerNames[root].append(node.name);
            net.objects[node.sheet].insert(node.id);
            break;
        case Node::Kind::Label:
            labelNames[root].append(node.name);
            net.objects[node.sheet].insert(node.id);
            break;
        case Node::Kind::Wire:
            net.objects[node.sheet].insert(node.id);
            break;
        }
    }

    // The nets kept, and the names given to each.
    QList<Net> kept;
    QList<QStringList> givenNames;
    for (auto it = byRoot.begin(); it != byRoot.end(); ++it) {
        Net net = it.value();
        // A pin with nothing joined to it is no net.
        if (net.objects.isEmpty() && net.pins.size() < 2)
            continue;
        std::sort(net.pins.begin(), net.pins.end(), pinLess);
        QStringList names = powerNames.value(it.key());
        names.removeDuplicates();
        std::sort(names.begin(), names.end(), naturalLess);
        QStringList labels = labelNames.value(it.key());
        labels.removeDuplicates();
        std::sort(labels.begin(), labels.end(), naturalLess);
        kept.append(net);
        // A power symbol's name first, then a label's.
        givenNames.append(names + labels);
    }

    // The table names go to the nets holding most of their pins.
    QHash<ObjectId, QHash<QString, int>> netOfPin;
    for (int i = 0; i < kept.size(); ++i) {
        for (const NetPin &pin : kept.at(i).pins)
            netOfPin[pin.component].insert(pin.number, i);
    }
    QList<NetByPins> tableNames = project.netsByPins;
    std::sort(tableNames.begin(), tableNames.end(),
              [](const NetByPins &a, const NetByPins &b) { return naturalLess(a.name, b.name); });
    // The table names each net is given, in alphabetical order.
    QMap<int, QStringList> givenTableNames;
    for (const NetByPins &tableName : tableNames) {
        QHash<int, int> held;
        for (const PinRef &pin : tableName.pins) {
            const int net = netOfPin.value(pin.component).value(pin.number, -1);
            if (net >= 0)
                ++held[net];
        }
        int best = -1;
        for (auto it = held.cbegin(); it != held.cend(); ++it) {
            if (best < 0 || it.value() > held.value(best)
                || (it.value() == held.value(best)
                    && pinLess(kept.at(it.key()).pins.first(), kept.at(best).pins.first()))) {
                best = it.key();
            }
        }
        if (best >= 0)
            givenTableNames[best].append(tableName.name);
    }
    for (auto it = givenTableNames.cbegin(); it != givenTableNames.cend(); ++it) {
        QString strongest = it.value().first();
        for (const QString &name : it.value()) {
            if (strongerClass(project, project.classOfNet.value(name),
                              project.classOfNet.value(strongest))) {
                strongest = name;
            }
        }
        Net &net = kept[it.key()];
        net.tableName = strongest;
        for (const QString &name : it.value()) {
            if (name != strongest)
                net.mergedTableNames.append(name);
        }
    }

    QList<Net> named;
    QList<Net> unnamed;
    for (int i = 0; i < kept.size(); ++i) {
        Net net = kept.at(i);
        const QStringList &given = givenNames.at(i);
        if (given.isEmpty()) {
            if (net.tableName.isEmpty()) {
                unnamed.append(net);
            } else {
                net.name = net.tableName;
                net.named = true;
                named.append(net);
            }
            continue;
        }
        net.name = given.first();
        net.named = true;
        for (const QString &name : given) {
            if (name != net.name && !net.otherNames.contains(name))
                net.otherNames.append(name);
        }
        std::sort(net.otherNames.begin(), net.otherNames.end(), naturalLess);
        named.append(net);
    }
    std::sort(named.begin(), named.end(),
              [](const Net &a, const Net &b) { return naturalLess(a.name, b.name); });
    // The nets with no name are numbered in the order of their first pins;
    // those with no pin come last, in the order of their sheet.
    std::stable_sort(unnamed.begin(), unnamed.end(), [](const Net &a, const Net &b) {
        if (a.pins.isEmpty() != b.pins.isEmpty())
            return b.pins.isEmpty();
        if (!a.pins.isEmpty())
            return pinLess(a.pins.first(), b.pins.first());
        return a.objects.firstKey() < b.objects.firstKey();
    });
    // A label or a power symbol may give a name like one of these: the
    // number goes on past it, so that no two nets have one name.
    QSet<QString> given;
    for (const Net &net : std::as_const(named)) {
        given.insert(net.name);
        for (const QString &name : net.otherNames)
            given.insert(name);
    }
    int number = 0;
    for (Net &net : unnamed) {
        do
            net.name = QLatin1String(AUTO_NAME_PREFIX) + QString::number(++number);
        while (given.contains(net.name));
    }
    return named + unnamed;
}

QString pinsText(const QList<NetPin> &pins)
{
    QStringList texts;
    for (const NetPin &pin : pins)
        texts.append(pin.designator + QLatin1Char('.') + pin.number);
    return texts.join(QStringLiteral(", "));
}

QList<int> netSheets(const Net &net, const Schematic &schematic)
{
    QList<int> result;
    for (int s = 0; s < schematic.sheets.size(); ++s) {
        const QList<Component> &components = schematic.sheets.at(s).components;
        const bool hasPin = std::any_of(net.pins.cbegin(), net.pins.cend(), [&](const NetPin &pin) {
            return findById(components, pin.component) != nullptr;
        });
        if (net.objects.contains(s) || hasPin)
            result.append(s);
    }
    return result;
}

bool strongerClass(const Project &project, const QString &a, const QString &b)
{
    // The track width of a class, -1 for one not in the list.
    const auto width = [&project](const QString &name) {
        for (const NetClass &netClass : project.netClasses) {
            if (netClass.name == name)
                return netClass.trackWidth;
        }
        return Coord(-1);
    };
    return width(a) > width(b);
}

QString netClassOf(const Net &net, const Project &project, const Schematic &schematic)
{
    // The strongest of 'classes' in the project's list; empty when none is.
    const auto strongest = [&project](const QStringList &classes) {
        QString result;
        for (const QString &name : classes) {
            if (strongerClass(project, name, result))
                result = name;
        }
        return result;
    };
    // An automatic name ("TempN" and a number) belongs to no net for good.
    QStringList keys{net.tableName};
    if (net.named)
        keys += QStringList{net.name} + net.otherNames;
    QStringList chosen;
    for (const QString &key : keys) {
        if (!key.isEmpty() && project.classOfNet.contains(key))
            chosen.append(project.classOfNet.value(key));
    }
    const QString fromTable = strongest(chosen);
    if (!fromTable.isEmpty())
        return fromTable;
    QStringList fromLabels;
    bool powered = false;
    for (auto it = net.objects.cbegin(); it != net.objects.cend(); ++it) {
        if (it.key() < 0 || it.key() >= schematic.sheets.size())
            continue;
        const Sheet &sheet = schematic.sheets.at(it.key());
        for (const Label &label : sheet.labels) {
            if (it.value().contains(label.id))
                fromLabels.append(label.netClass);
        }
        for (const PowerSymbol &power : sheet.powerSymbols)
            powered = powered || it.value().contains(power.id);
    }
    const QString fromLabel = strongest(fromLabels);
    if (!fromLabel.isEmpty())
        return fromLabel;
    return powered ? project.powerClass : project.defaultClass;
}

bool isNetClassUsed(const Design &design, const QString &name)
{
    for (const QString &netClass : design.project.classOfNet) {
        if (netClass == name)
            return true;
    }
    for (const Sheet &sheet : design.schematic.sheets) {
        for (const Label &label : sheet.labels) {
            if (label.netClass == name)
                return true;
        }
    }
    for (const PinGroup &group : design.project.pinGroups) {
        if (group.netClass == name)
            return true;
    }
    return false;
}

Design withNetClasses(const Design &design, const QList<NetClassEdit> &edits,
                      const QString &defaultClass, const QString &powerClass)
{
    // The new name of each class kept, by its old one; the names before.
    QHash<QString, QString> renamed;
    QSet<QString> before;
    for (const NetClass &netClass : design.project.netClasses)
        before.insert(netClass.name);
    Design result = design;
    result.project.netClasses.clear();
    for (const NetClassEdit &edit : edits) {
        if (!edit.original.isEmpty())
            renamed.insert(edit.original, edit.netClass.name);
        result.project.netClasses.append(edit.netClass);
    }
    result.project.defaultClass = defaultClass;
    result.project.powerClass = powerClass;
    // A name that was no class before counts for nothing and stays so.
    for (QString &netClass : result.project.classOfNet) {
        if (before.contains(netClass))
            netClass = renamed.value(netClass, defaultClass);
    }
    for (Sheet &sheet : result.schematic.sheets) {
        for (Label &label : sheet.labels) {
            if (before.contains(label.netClass))
                label.netClass = renamed.value(label.netClass);
        }
    }
    // A group of pins of a class left out goes: its pins are of their net's.
    QList<PinGroup> &groups = result.project.pinGroups;
    for (PinGroup &group : groups) {
        if (before.contains(group.netClass))
            group.netClass = renamed.value(group.netClass);
    }
    groups.removeIf([](const PinGroup &group) { return group.netClass.isEmpty(); });
    return result;
}

namespace {

// The names a new table name must not take: those of the nets of 'all' and
// those 'project' gives.
QSet<QString> takenNetNames(const Project &project, const QList<Net> &all)
{
    QSet<QString> taken;
    for (const Net &net : all) {
        taken.insert(net.name);
        for (const QString &name : net.otherNames)
            taken.insert(name);
    }
    for (const NetByPins &byPins : project.netsByPins)
        taken.insert(byPins.name);
    for (auto it = project.classOfNet.cbegin(); it != project.classOfNet.cend(); ++it)
        taken.insert(it.key());
    return taken;
}

// "NN" and the first number whose name is not in 'taken'; it is added there.
QString nextTableName(QSet<QString> &taken)
{
    int number = 1;
    while (taken.contains(QLatin1String(TABLE_NAME_PREFIX) + QString::number(number)))
        ++number;
    const QString name = QLatin1String(TABLE_NAME_PREFIX) + QString::number(number);
    taken.insert(name);
    return name;
}

// The pins of 'net' as the table of nets keeps them.
QList<PinRef> pinRefsOf(const Net &net)
{
    QList<PinRef> pins;
    for (const NetPin &pin : net.pins)
        pins.append(PinRef{pin.component, pin.number});
    return pins;
}

} // namespace

Project withNetClass(const Project &project, const QList<Net> &all, const Net &net,
                     const QString &netClass)
{
    Project result = project;
    for (const QString &merged : net.mergedTableNames)
        result.classOfNet.remove(merged);
    result.netsByPins.removeIf([&net](const NetByPins &byPins) {
        return net.mergedTableNames.contains(byPins.name);
    });
    // Named by a power symbol or a label.
    if (net.named && net.name != net.tableName) {
        result.classOfNet.insert(net.name, netClass);
        return result;
    }
    QString name = net.tableName;
    if (name.isEmpty()) {
        if (net.pins.isEmpty())
            return project;
        QSet<QString> taken = takenNetNames(project, all);
        name = nextTableName(taken);
        result.netsByPins.append(NetByPins{name, {}});
    }
    for (NetByPins &byPins : result.netsByPins) {
        if (byPins.name == name)
            byPins.pins = pinRefsOf(net);
    }
    result.classOfNet.insert(name, netClass);
    return result;
}

Project withNetsNamedByPins(const Project &project, const QList<Net> &all)
{
    Project result = project;
    // A name no net holds any more goes, unless it keeps a class.
    QSet<QString> held;
    for (const Net &net : all) {
        if (!net.tableName.isEmpty())
            held.insert(net.tableName);
        for (const QString &merged : net.mergedTableNames)
            held.insert(merged);
    }
    result.netsByPins.removeIf([&held, &project](const NetByPins &byPins) {
        return !held.contains(byPins.name) && !project.classOfNet.contains(byPins.name);
    });
    QSet<QString> taken = takenNetNames(project, all);
    for (const Net &net : all) {
        if (net.pins.isEmpty())
            continue;
        if (!net.tableName.isEmpty()) {
            // Its pins as they are now, so that it keeps the name as it
            // grows; not while it holds others' pins as well, so that
            // parting it again gives each its name back.
            if (!net.mergedTableNames.isEmpty())
                continue;
            for (NetByPins &byPins : result.netsByPins) {
                if (byPins.name == net.tableName)
                    byPins.pins = pinRefsOf(net);
            }
        } else if (!net.named) {
            result.netsByPins.append(NetByPins{nextTableName(taken), pinRefsOf(net)});
        }
    }
    return result;
}

Project withPinGroupsKept(const Project &project, const QList<Net> &all)
{
    Project result = project;
    QList<PinGroup> &groups = result.pinGroups;
    // The net of each pin.
    QHash<QPair<ObjectId, QString>, int> netOfPin;
    for (int n = 0; n < all.size(); ++n) {
        for (const NetPin &pin : all.at(n).pins)
            netOfPin.insert({pin.component, pin.number}, n);
    }
    QList<QSet<int>> netsOf;
    for (PinGroup &group : groups) {
        group.pins.removeIf([&netOfPin](const PinRef &pin) {
            return !netOfPin.contains({pin.component, pin.number});
        });
        QSet<int> nets;
        for (const PinRef &pin : std::as_const(group.pins))
            nets.insert(netOfPin.value({pin.component, pin.number}));
        netsOf.append(nets);
    }
    // A later group of a class sharing a net with an earlier one goes into
    // it, which may then share a net with another: until none does.
    for (bool merged = true; merged;) {
        merged = false;
        for (int i = 0; i < groups.size(); ++i) {
            for (int j = i + 1; j < groups.size(); ++j) {
                if (groups.at(j).pins.isEmpty() || groups.at(i).pins.isEmpty()
                    || groups.at(j).netClass != groups.at(i).netClass
                    || !netsOf.at(i).intersects(netsOf.at(j)))
                    continue;
                groups[i].pins += groups.at(j).pins;
                groups[j].pins.clear();
                netsOf[i].unite(netsOf.at(j));
                merged = true;
            }
        }
    }
    groups.removeIf([](const PinGroup &group) { return group.pins.isEmpty(); });
    return result;
}

WiresPinGroups pinGroupsOfWires(const QList<Net> &nets, const Schematic &schematic,
                                const Library &library, int sheet,
                                const QList<QPair<ObjectId, QList<Point>>> &lines)
{
    WiresPinGroups result;
    if (sheet < 0 || sheet >= schematic.sheets.size())
        return result;
    const Sheet &on = schematic.sheets.at(sheet);
    // The nets of the wires, each with its lines.
    QList<QPair<int, QList<QList<Point>>>> linesOfNets;
    for (const auto &line : lines) {
        const auto net = std::find_if(nets.cbegin(), nets.cend(), [&](const Net &candidate) {
            return candidate.objects.value(sheet).contains(line.first);
        });
        if (net == nets.cend()) {
            ++result.withoutPins;
            continue;
        }
        const int index = int(net - nets.cbegin());
        const auto known = std::find_if(linesOfNets.begin(), linesOfNets.end(),
                                        [index](const auto &each) { return each.first == index; });
        if (known != linesOfNets.end())
            known->second.append(line.second);
        else
            linesOfNets.append({index, {line.second}});
    }
    QSet<ObjectId> components;
    for (const Component &component : on.components)
        components.insert(component.id);
    const QList<SheetPin> sheetsPins = sheetPins(on, library);
    for (const auto &[index, netLines] : std::as_const(linesOfNets)) {
        QList<PinRef> joined;
        for (const SheetPin &pin : sheetsPins) {
            if (components.contains(pin.owner)
                && std::any_of(netLines.cbegin(), netLines.cend(),
                               [&pin](const QList<Point> &line) { return isOnWire(line, pin.at); }))
                joined.append(PinRef{pin.owner, pin.number});
        }
        QList<PinRef> pins;
        for (const NetPin &pin : nets.at(index).pins) {
            const PinRef ref{pin.component, pin.number};
            if (joined.contains(ref))
                pins.append(ref);
        }
        if (pins.isEmpty())
            result.withoutPins += int(netLines.size());
        else
            result.ofNets.append(pins);
    }
    return result;
}

Project withPinGroup(const Project &project, const QList<Net> &nets, const QList<PinRef> &pins,
                     const QString &netClass)
{
    Project result = project;
    // The group of the class holding pins of their net, found before they
    // are taken out, so that pins chosen again stay where they were.
    int joined = -1;
    if (!netClass.isEmpty() && !pins.isEmpty()) {
        const PinRef &first = pins.first();
        const auto net = std::find_if(nets.cbegin(), nets.cend(), [&first](const Net &candidate) {
            return netHasPin(candidate, first.component, first.number);
        });
        for (int i = 0; i < result.pinGroups.size() && joined < 0 && net != nets.cend(); ++i) {
            const PinGroup &group = result.pinGroups.at(i);
            if (group.netClass == netClass
                && std::any_of(group.pins.cbegin(), group.pins.cend(), [&net](const PinRef &pin) {
                       return netHasPin(*net, pin.component, pin.number);
                   }))
                joined = i;
        }
    }
    for (PinGroup &group : result.pinGroups)
        group.pins.removeIf([&pins](const PinRef &pin) { return pins.contains(pin); });
    if (joined >= 0)
        result.pinGroups[joined].pins += pins;
    else if (!netClass.isEmpty() && !pins.isEmpty())
        result.pinGroups.append(PinGroup{netClass, pins});
    result.pinGroups.removeIf([](const PinGroup &group) { return group.pins.isEmpty(); });
    return result;
}

QList<QLineF> pinGroupPieces(const QList<Net> &nets, const Design &design, int sheet)
{
    QList<QLineF> pieces;
    const Schematic &schematic = design.schematic;
    if (sheet < 0 || sheet >= schematic.sheets.size())
        return pieces;
    const Sheet &on = schematic.sheets.at(sheet);
    const QList<SheetPin> pins = sheetPins(on, design.library);
    using Key = QPair<Coord, Coord>;
    const auto keyOf = [](const Point &at) { return Key(at.x, at.y); };
    for (const PinGroup &group : design.project.pinGroups) {
        for (const Net &net : nets) {
            QList<PinRef> held;
            for (const PinRef &pin : group.pins) {
                if (netHasPin(net, pin.component, pin.number))
                    held.append(pin);
            }
            const QSet<ObjectId> drawn = net.objects.value(sheet);
            if (held.size() < 2 || drawn.isEmpty())
                continue;
            // The points the pieces between the pins must reach: the pins
            // of the group on the sheet, and where the net leaves the sheet
            // when some of them are on others.
            QSet<Key> ends;
            int onSheet = 0;
            for (const SheetPin &pin : pins) {
                if (held.contains(PinRef{pin.owner, pin.number})) {
                    ends.insert(keyOf(pin.at));
                    ++onSheet;
                }
            }
            if (onSheet < held.size()) {
                // Only the names of the net that the sheets holding the
                // other pins of the group give it lead to them.
                QSet<QString> leading;
                for (int other = 0; other < schematic.sheets.size(); ++other) {
                    const Sheet &there = schematic.sheets.at(other);
                    const bool holds = other != sheet
                                       && std::any_of(there.components.cbegin(),
                                                      there.components.cend(),
                                                      [&held](const Component &component) {
                                                          return std::any_of(
                                                              held.cbegin(), held.cend(),
                                                              [&component](const PinRef &pin) {
                                                                  return pin.component
                                                                         == component.id;
                                                              });
                                                      });
                    if (!holds)
                        continue;
                    const QSet<ObjectId> drawnThere = net.objects.value(other);
                    for (const Label &label : there.labels) {
                        if (drawnThere.contains(label.id))
                            leading.insert(label.text);
                    }
                    for (const PowerSymbol &power : there.powerSymbols) {
                        if (drawnThere.contains(power.id))
                            leading.insert(power.name);
                    }
                }
                for (const Label &label : on.labels) {
                    if (drawn.contains(label.id) && leading.contains(label.text))
                        ends.insert(keyOf(label.at));
                }
                for (const PowerSymbol &power : on.powerSymbols) {
                    if (drawn.contains(power.id) && leading.contains(power.name))
                        ends.insert(keyOf(power.at));
                }
            }
            if (ends.size() < 2)
                continue;
            QList<const Wire *> wires;
            for (const Wire &wire : on.wires) {
                if (drawn.contains(wire.id))
                    wires.append(&wire);
            }
            // Where a segment is cut: the points of the wires, the pins and
            // the ends.
            QList<Point> cuts;
            for (const Wire *wire : std::as_const(wires))
                cuts += wire->points;
            for (const SheetPin &pin : pins)
                cuts.append(pin.at);
            for (const Key &end : std::as_const(ends))
                cuts.append(Point{end.first, end.second});
            // The graph of the pieces: their ends as nodes.
            QHash<Key, int> nodeOf;
            QList<Point> nodes;
            const auto node = [&](const Point &at) {
                const auto it = nodeOf.constFind(keyOf(at));
                if (it != nodeOf.constEnd())
                    return it.value();
                nodeOf.insert(keyOf(at), int(nodes.size()));
                nodes.append(at);
                return int(nodes.size()) - 1;
            };
            QList<QPair<int, int>> edges;
            for (const Wire *wire : std::as_const(wires)) {
                for (int i = 1; i < wire->points.size(); ++i) {
                    const Point a = wire->points.at(i - 1);
                    const Point b = wire->points.at(i);
                    if (a == b)
                        continue;
                    // The cuts inside the segment, in their order along it.
                    QList<QPair<double, Point>> inside;
                    const QPointF along = toMm(b) - toMm(a);
                    const double length = QPointF::dotProduct(along, along);
                    for (const Point &cut : std::as_const(cuts)) {
                        if (cut != a && cut != b && isOnWire(QList<Point>{a, b}, cut))
                            inside.append({QPointF::dotProduct(toMm(cut) - toMm(a), along)
                                               / length,
                                           cut});
                    }
                    std::sort(inside.begin(), inside.end(),
                              [](const auto &x, const auto &y) { return x.first < y.first; });
                    Point from = a;
                    for (const auto &cut : std::as_const(inside)) {
                        if (cut.second == from)
                            continue;
                        edges.append({node(from), node(cut.second)});
                        from = cut.second;
                    }
                    edges.append({node(from), node(b)});
                }
            }
            // The pieces that lead to no end are taken off, from the loose
            // ends in.
            QList<int> degree(nodes.size(), 0);
            QList<QList<int>> edgesAt(nodes.size());
            for (int e = 0; e < edges.size(); ++e) {
                ++degree[edges.at(e).first];
                ++degree[edges.at(e).second];
                edgesAt[edges.at(e).first].append(e);
                edgesAt[edges.at(e).second].append(e);
            }
            QList<bool> gone(edges.size(), false);
            const auto isEnd = [&](int n) { return ends.contains(keyOf(nodes.at(n))); };
            QList<int> loose;
            for (int n = 0; n < nodes.size(); ++n) {
                if (degree.at(n) == 1 && !isEnd(n))
                    loose.append(n);
            }
            while (!loose.isEmpty()) {
                const int n = loose.takeLast();
                for (const int e : edgesAt.at(n)) {
                    if (gone.at(e))
                        continue;
                    gone[e] = true;
                    const int other = edges.at(e).first == n ? edges.at(e).second
                                                             : edges.at(e).first;
                    --degree[n];
                    --degree[other];
                    if (degree.at(other) == 1 && !isEnd(other))
                        loose.append(other);
                }
            }
            // Only what joins two ends or more: a loop of wires with one end
            // or none on it joins nothing of the group.
            Joins joins;
            for (int n = 0; n < nodes.size(); ++n)
                joins.add();
            for (int e = 0; e < edges.size(); ++e) {
                if (!gone.at(e))
                    joins.join(edges.at(e).first, edges.at(e).second);
            }
            QHash<int, int> endsOf;
            for (int n = 0; n < nodes.size(); ++n) {
                if (isEnd(n) && degree.at(n) > 0)
                    ++endsOf[joins.root(n)];
            }
            for (int e = 0; e < edges.size(); ++e) {
                if (!gone.at(e) && endsOf.value(joins.root(edges.at(e).first)) >= 2)
                    pieces.append(QLineF(toMm(nodes.at(edges.at(e).first)),
                                         toMm(nodes.at(edges.at(e).second))));
            }
        }
    }
    return pieces;
}

Project withPinsOnPiecesGrouped(const Design &design)
{
    Project result = design.project;
    if (result.pinGroups.isEmpty())
        return result;
    const QList<Net> all = nets(design.schematic, design.library, design.project);
    QSet<ObjectId> components;
    for (const Sheet &sheet : design.schematic.sheets) {
        for (const Component &component : sheet.components)
            components.insert(component.id);
    }
    const auto isGrouped = [&result](const PinRef &pin) {
        return std::any_of(result.pinGroups.cbegin(), result.pinGroups.cend(),
                           [&pin](const PinGroup &group) { return group.pins.contains(pin); });
    };
    // A pin comes in between those of the group, so its pieces stay as they
    // are: once over the sheets is enough.
    for (int g = 0; g < result.pinGroups.size(); ++g) {
        const QList<PinRef> held = result.pinGroups.at(g).pins;
        Design alone = design;
        alone.project.pinGroups = {result.pinGroups.at(g)};
        for (int s = 0; s < design.schematic.sheets.size(); ++s) {
            const QList<QLineF> pieces = pinGroupPieces(all, alone, s);
            if (pieces.isEmpty())
                continue;
            for (const SheetPin &pin : sheetPins(design.schematic.sheets.at(s), design.library)) {
                const PinRef ref{pin.owner, pin.number};
                // The pieces are cut at the pins: one on them is at an end.
                const QPointF at = toMm(pin.at);
                const bool onPiece =
                    std::any_of(pieces.cbegin(), pieces.cend(), [&at](const QLineF &piece) {
                        return piece.p1() == at || piece.p2() == at;
                    });
                if (!onPiece || !components.contains(pin.owner) || isGrouped(ref))
                    continue;
                // A pin whose own line lies along the wire touches it, but
                // is not joined to it.
                const bool joined = std::any_of(all.cbegin(), all.cend(), [&](const Net &net) {
                    return netHasPin(net, ref.component, ref.number)
                           && std::any_of(held.cbegin(), held.cend(), [&net](const PinRef &other) {
                                  return netHasPin(net, other.component, other.number);
                              });
                });
                if (joined)
                    result.pinGroups[g].pins.append(ref);
            }
        }
    }
    return result;
}

} // namespace ppcb
