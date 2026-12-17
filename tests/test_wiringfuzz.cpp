#include "netlist.h"
#include "sheetedit.h"
#include "wiring.h"
#include "wiringdetail.h"

#include <QRandomGenerator>
#include <QtTest>

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <numeric>

using namespace ppcb;

// Random sheets of two- and four-pin parts, wires, a bus with wires entering
// it and labels on wires, edited at random in every way a drag edits them:
// every wire keeps the shape rules, pins
// joined before stay joined, no pins of two nets are joined but by where
// the user put what he moved, and every label stays on a wire or a pin.

namespace {

const Coord G = PIN_GRID;

// A part "two" with pins two pin steps left and right of its origin, and
// a part "four" with two such pins a pin step above it and two below.
Library partLibrary()
{
    Symbol symbol;
    Pin left;
    left.number = QStringLiteral("1");
    left.at = Point{-2 * G, 0};
    left.side = PinSide::Left;
    Pin right = left;
    right.number = QStringLiteral("2");
    right.side = PinSide::Right;
    right.at = Point{2 * G, 0};
    symbol.pins = {left, right};
    Library library;
    library.symbols.insert(QStringLiteral("two"), symbol);
    Part part;
    part.symbol = QStringLiteral("two");
    library.parts.insert(QStringLiteral("two"), part);
    Symbol four;
    for (int i = 0; i < 4; ++i) {
        Pin pin = i < 2 ? left : right;
        pin.number = QString::number(i + 1);
        pin.at = Point{i < 2 ? -2 * G : 2 * G, i % 2 == 0 ? -G : G};
        four.pins.append(pin);
    }
    library.symbols.insert(QStringLiteral("four"), four);
    part.symbol = QStringLiteral("four");
    library.parts.insert(QStringLiteral("four"), part);
    return library;
}

qint64 cross(const Point &a, const Point &b)
{
    return qint64(a.x) * b.y - qint64(a.y) * b.x;
}

// True when the segments a-b and c-d lie on one line and share a length.
bool overlap(const Point &a, const Point &b, const Point &c, const Point &d)
{
    const Point u = b - a;
    if (u == Point() || cross(u, d - c) != 0 || cross(u, c - a) != 0)
        return false;
    const auto along = [&](const Point &p) {
        return qint64(p.x - a.x) * u.x + qint64(p.y - a.y) * u.y;
    };
    const qint64 length = along(b);
    return qMin(length, qMax(along(c), along(d))) - qMax<qint64>(0, qMin(along(c), along(d))) > 0;
}

// The wire from 'from' along 'route', or nothing when it turns straight
// back or goes on straight at a corner.
QList<Point> plainWire(const Point &from, const QList<Point> &route)
{
    QList<Point> result = {from};
    for (const Point &point : route) {
        if (result.last() == point)
            continue;
        if (result.size() >= 2
            && cross(result.last() - result.at(result.size() - 2), point - result.last()) == 0)
            return {};
        result.append(point);
    }
    return result;
}

// A sheet worth checking: no two segments of wires, buses and pins along
// each other, no closed wire, no pin on a bus.
bool isPlain(const Sheet &sheet, const Library &library)
{
    QList<QPair<Point, Point>> segments;
    const auto addLine = [&segments](const QList<Point> &points) {
        if (points.size() < 2 || points.first() == points.last())
            return false;
        for (int i = 1; i < points.size(); ++i)
            segments.append({points.at(i - 1), points.at(i)});
        return true;
    };
    for (const Wire &wire : sheet.wires) {
        if (!addLine(wire.points))
            return false;
    }
    for (const Bus &bus : sheet.buses) {
        if (!addLine(bus.points))
            return false;
    }
    for (const SheetPin &pin : sheetPins(sheet, library)) {
        if (isOnBus(sheet, pin.at))
            return false;
        if (pin.at != pin.bodyEnd)
            segments.append({pin.at, pin.bodyEnd});
    }
    for (int i = 0; i < segments.size(); ++i) {
        for (int j = i + 1; j < segments.size(); ++j) {
            if (overlap(segments.at(i).first, segments.at(i).second, segments.at(j).first,
                        segments.at(j).second))
                return false;
        }
    }
    return true;
}

// The net of each pin, by its owner and number, joined as nets() joins
// them: pins on one point, a pin anywhere on a wire not running along its
// line (pinJoinsWire()), a wire end on a wire, and the pins and wires at a
// label's point.
QHash<QPair<quint64, QString>, int> pinNets(const Sheet &sheet, const Library &library)
{
    const QList<SheetPin> pins = sheetPins(sheet, library);
    QList<int> parent(pins.size() + sheet.wires.size());
    std::iota(parent.begin(), parent.end(), 0);
    const auto root = [&parent](int i) {
        while (parent.at(i) != i)
            i = parent.at(i);
        return i;
    };
    const auto join = [&](int a, int b) { parent[root(a)] = root(b); };
    const int wireBase = int(pins.size());
    for (int i = 0; i < pins.size(); ++i) {
        for (int j = i + 1; j < pins.size(); ++j) {
            if (pins.at(i).at == pins.at(j).at)
                join(i, j);
        }
    }
    for (int w = 0; w < sheet.wires.size(); ++w) {
        const Wire &wire = sheet.wires.at(w);
        for (int i = 0; i < pins.size(); ++i) {
            if (pinJoinsWire(pins.at(i), wire.points))
                join(wireBase + w, i);
        }
        for (int v = 0; v < sheet.wires.size(); ++v) {
            const Wire &other = sheet.wires.at(v);
            if (v != w && !wire.points.isEmpty()
                && (isOnWire(other, wire.points.first()) || isOnWire(other, wire.points.last())))
                join(wireBase + w, wireBase + v);
        }
    }
    // A label joins whatever lies at its point, as nets() has it: two wires
    // crossing there too.
    for (const Label &label : sheet.labels) {
        int first = -1;
        for (int w = 0; w < sheet.wires.size(); ++w) {
            if (!isOnWire(sheet.wires.at(w), label.at))
                continue;
            if (first >= 0)
                join(wireBase + w, first);
            first = wireBase + w;
        }
        for (int i = 0; i < pins.size() && first >= 0; ++i) {
            if (pins.at(i).at == label.at)
                join(i, first);
        }
    }
    QHash<QPair<quint64, QString>, int> nets;
    for (int i = 0; i < pins.size(); ++i)
        nets.insert(qMakePair(pins.at(i).owner.value, pins.at(i).number), root(i));
    return nets;
}

// True when every wire has two points or more, no step of nothing, and
// every segment level, upright or at 45 degrees.
bool keepsTheShapeRules(const Sheet &sheet)
{
    for (const Wire &wire : sheet.wires) {
        if (wire.points.size() < 2)
            return false;
        for (int i = 1; i < wire.points.size(); ++i) {
            const Point step = wire.points.at(i) - wire.points.at(i - 1);
            if (step == Point()
                || (step.x != 0 && step.y != 0 && std::llabs(step.x) != std::llabs(step.y)))
                return false;
        }
    }
    return true;
}

// The pairs of pins joined in 'before' and not in 'after'.
int lostJoins(const QHash<QPair<quint64, QString>, int> &before,
              const QHash<QPair<quint64, QString>, int> &after)
{
    int lost = 0;
    const auto keys = before.keys();
    for (int i = 0; i < keys.size(); ++i) {
        for (int j = i + 1; j < keys.size(); ++j) {
            if (before.value(keys.at(i)) == before.value(keys.at(j))
                && after.value(keys.at(i)) != after.value(keys.at(j)))
                ++lost;
        }
    }
    return lost;
}

// The pairs of pins on two nets in 'before' and on one in 'after'.
int newJoins(const QHash<QPair<quint64, QString>, int> &before,
             const QHash<QPair<quint64, QString>, int> &after)
{
    int made = 0;
    const auto keys = before.keys();
    for (int i = 0; i < keys.size(); ++i) {
        for (int j = i + 1; j < keys.size(); ++j) {
            if (before.value(keys.at(i)) != before.value(keys.at(j))
                && after.value(keys.at(i)) == after.value(keys.at(j)))
                ++made;
        }
    }
    return made;
}

// True when the line 'points', put where it is by the user, joins a pin or
// a wire of 'sheet' not among 'ids' (nor the line 'except'): passes
// through the pin, has an end on the wire, the wire an end on it, or it
// passes a label lying on the wire.
bool lineOnSomething(const Sheet &sheet, const Library &library, const QList<Point> &points,
                     const QSet<ObjectId> &ids, const ObjectId &except = ObjectId())
{
    for (const SheetPin &pin : sheetPins(sheet, library)) {
        if (!ids.contains(pin.owner) && isOnWire(points, pin.at))
            return true;
    }
    // A label lying on a wire joins what else lies on its point.
    for (const Label &label : sheet.labels) {
        if (!ids.contains(label.id) && isOnWire(points, label.at)
            && std::any_of(sheet.wires.cbegin(), sheet.wires.cend(), [&](const Wire &other) {
                   return !ids.contains(other.id) && other.id != except
                          && isOnWire(other, label.at);
               }))
            return true;
    }
    for (const Wire &other : sheet.wires) {
        if (ids.contains(other.id) || other.id == except || other.points.size() < 2)
            continue;
        if (isOnWire(points, other.points.first()) || isOnWire(points, other.points.last())
            || isOnWire(other, points.first()) || isOnWire(other, points.last()))
            return true;
    }
    return false;
}

// True when a pin or the end of a wire of 'sheet', not among 'ids', lies on
// the wire 'wire' away from its ends, or a label on it lies on something
// else too: moving the wire whole takes it off them, the label with it, as
// the user moved it.
bool passesOver(const Sheet &sheet, const Library &library, const Wire &wire,
                const QSet<ObjectId> &ids)
{
    const auto inside = [&wire](const Point &point) {
        return point != wire.points.first() && point != wire.points.last()
               && isOnWire(wire, point);
    };
    for (const Label &label : sheet.labels) {
        if (isOnWire(wire, label.at) && lineOnSomething(sheet, library, {label.at}, ids, wire.id))
            return true;
    }
    for (const SheetPin &pin : sheetPins(sheet, library)) {
        if (!ids.contains(pin.owner) && inside(pin.at))
            return true;
    }
    return std::any_of(sheet.wires.cbegin(), sheet.wires.cend(), [&](const Wire &other) {
        return !ids.contains(other.id) && other.id != wire.id
               && (inside(other.points.first()) || inside(other.points.last()));
    });
}

// True when one of the objects 'ids', as it is in 'edited', lies where it
// joins something of 'before' not among them: a pin on a pin or a wire, a
// wire as lineOnSomething() says, a label a moved wire carries
// (withMarksCarried()) on a pin or a wire. Joins made there are the user's.
bool putOnSomething(const Sheet &before, const Sheet &edited, const Library &library,
                    const QSet<ObjectId> &ids)
{
    const Sheet carried = wiring::withMarksCarried(before, edited, ids, library);
    for (const Label &label : carried.labels) {
        const Label *was = findById(before.labels, label.id);
        if (was != nullptr && was->at != label.at
            && lineOnSomething(before, library, {label.at}, ids))
            return true;
    }
    for (const SheetPin &pin : sheetPins(edited, library)) {
        if (ids.contains(pin.owner) && lineOnSomething(before, library, {pin.at}, ids))
            return true;
    }
    for (const Wire &wire : edited.wires) {
        if (ids.contains(wire.id) && lineOnSomething(before, library, wire.points, ids))
            return true;
    }
    return false;
}

// True when the segment 'index' of the line 'points' (a wire's or a bus's,
// 'id'), moved by 'delta' across itself as withSegmentMoved() moves it,
// comes onto something of 'sheet' (lineOnSomething()): joins it makes there
// are the user's.
bool segmentPutOnSomething(const Sheet &sheet, const Library &library,
                           const QList<Point> &points, const ObjectId &id, int index,
                           const Point &delta)
{
    const Point a = points.at(index);
    const Point b = points.at(index + 1);
    const Point across = a.y == b.y ? Point{0, delta.y} : a.x == b.x ? Point{delta.x, 0} : delta;
    return lineOnSomething(sheet, library, {a + across, b + across}, {}, id);
}

// The labels of 'sheet' lying on no wire and no pin.
int labelsOff(const Sheet &sheet, const Library &library)
{
    const QList<Point> pins = pinPoints(sheet, library);
    return int(std::count_if(sheet.labels.cbegin(), sheet.labels.cend(), [&](const Label &label) {
        return !pins.contains(label.at)
               && std::none_of(sheet.wires.cbegin(), sheet.wires.cend(),
                               [&label](const Wire &wire) { return isOnWire(wire, label.at); });
    }));
}

} // namespace

class TestWiringFuzz : public QObject
{
    Q_OBJECT

private slots:
    void randomEditsKeepJoinsAndShapes()
    {
        const Library library = partLibrary();
        QRandomGenerator random(1);
        const auto between = [&random](int low, int high) {
            return int(random.bounded(low, high + 1));
        };
        const auto pick = [&between](qsizetype count) { return between(0, int(count) - 1); };
        const auto step = [&between] {
            const int x = between(-4, 4);
            return Point{x * G, between(-4, 4) * G};
        };
        int sheets = 0;
        // Each failure by what failed and the edit.
        QMap<QString, int> failures;
        // How often each edit changed the sheet: each must, or it tests nothing.
        QMap<QString, int> changed;
        for (int run = 0; run < 8000; ++run) {
            Sheet sheet;
            const int parts = between(2, 5);
            while (sheet.components.size() < parts) {
                Component component;
                component.id = newObjectId();
                component.part = between(0, 3) == 0 ? QStringLiteral("four") : QStringLiteral("two");
                const int x = between(0, 5);
                component.at = Point{x * 6 * G, between(0, 5) * 6 * G};
                component.rotation = between(0, 1) * 90;
                const bool taken = std::any_of(
                    sheet.components.cbegin(), sheet.components.cend(),
                    [&component](const Component &other) { return other.at == component.at; });
                if (!taken)
                    sheet.components.append(component);
            }
            const QList<Point> pins = pinPoints(sheet, library);
            // A bus between the rows and columns of parts, level and maybe
            // turning down, with a wire or two from pins entering it.
            QList<Wire> entries;
            if (between(0, 2) == 0) {
                Bus bus;
                bus.id = newObjectId();
                bus.name = QStringLiteral("D[0..1]");
                const int x = between(0, 2);
                const Point start{x * 6 * G + 3 * G, between(0, 5) * 6 * G + 3 * G};
                const Point end = start + Point{between(1, 3) * 6 * G, 0};
                bus.points = {start, end};
                if (between(0, 1) == 1)
                    bus.points.append(end + Point{0, between(1, 2) * 6 * G});
                sheet.buses.append(bus);
                const int count = between(1, 2);
                for (int i = 0; i < count; ++i) {
                    const Point from = pins.at(pick(pins.size()));
                    const Point to = start + Point{between(0, int((end.x - start.x) / G)) * G, 0};
                    Wire wire;
                    wire.id = newObjectId();
                    wire.points = plainWire(from, wireRoute(from, to, between(0, 1) == 1, false));
                    if (wire.points.size() >= 2)
                        entries.append(wire);
                }
            }
            const int wires = between(1, 5);
            for (int i = 0; i < wires; ++i) {
                const Point from = pins.at(pick(pins.size()));
                Point to = pins.at(pick(pins.size()));
                if (between(0, 2) == 0 && !sheet.wires.isEmpty())
                    to = sheet.wires.at(pick(sheet.wires.size())).points.first();
                if (between(0, 3) == 0) {
                    const int x = between(-2, 18);
                    to = Point{x * G, between(-2, 18) * G};
                }
                // A point inside a segment of a wire: a joint.
                if (between(0, 2) == 0 && !sheet.wires.isEmpty()) {
                    const Wire &on = sheet.wires.at(pick(sheet.wires.size()));
                    const int index = pick(on.points.size() - 1);
                    const Point a = on.points.at(index);
                    const Point along = on.points.at(index + 1) - a;
                    const int steps = int(qMax(std::llabs(along.x), std::llabs(along.y)) / G);
                    if (steps >= 2) {
                        const int k = between(1, steps - 1);
                        to = a + Point{along.x / steps * k, along.y / steps * k};
                    }
                }
                Wire wire;
                wire.id = newObjectId();
                const bool swapped = between(0, 1) == 1;
                wire.points = plainWire(from, wireRoute(from, to, swapped, between(0, 4) == 0));
                if (wire.points.size() >= 2)
                    sheet.wires.append(wire);
            }
            sheet.wires.append(entries);
            const auto netsDrawn = pinNets(sheet, library);
            sheet = withWiresAsRuns(sheet, library);
            const auto netsOfRuns = pinNets(sheet, library);
            if (const int lost = lostJoins(netsDrawn, netsOfRuns))
                failures[QStringLiteral("lost runs")] += lost;
            if (const int made = newJoins(netsDrawn, netsOfRuns))
                failures[QStringLiteral("made runs")] += made;
            if (sheet.wires.isEmpty() || !keepsTheShapeRules(sheet) || !isPlain(sheet, library))
                continue;
            // A label or two, each with a name of its own, on a point of a
            // wire on the half pin grid.
            const int labels = between(0, 2);
            for (int i = 0; i < labels; ++i) {
                const Wire &wire = sheet.wires.at(pick(sheet.wires.size()));
                const int index = pick(wire.points.size() - 1);
                const Point a = wire.points.at(index);
                const Point along = wire.points.at(index + 1) - a;
                const Coord length = qMax(std::llabs(along.x), std::llabs(along.y));
                const int steps = int(length / (G / 2));
                Label label;
                label.id = newObjectId();
                label.text = QStringLiteral("N%1").arg(i);
                const int k = between(0, steps);
                label.at = steps == 0 ? a
                                      : a + Point{along.x / steps * k, along.y / steps * k};
                sheet.labels.append(label);
            }
            ++sheets;
            const auto netsBefore = pinNets(sheet, library);

            // The edits: what each is called, whether the user put what he
            // moved where it joins something, and how it is done.
            struct Edit
            {
                QString name;
                bool usersJoins = false;
                std::function<Sheet()> done;
                // The user took off what he moved from where it joined.
                bool usersParting = false;
            };
            QList<Edit> edits;
            const auto following = [&](const QString &name, const Sheet &transformed,
                                       const QSet<ObjectId> &ids) {
                edits.append({name, putOnSomething(sheet, transformed, library, ids),
                              [&sheet, &library, transformed, ids]() {
                                  return withWiresFollowing(sheet, transformed, ids, library);
                              }});
            };
            const Component part = sheet.components.at(pick(sheet.components.size()));
            const QSet<ObjectId> ids = {part.id};
            following(QStringLiteral("move"), movedObjects(sheet, ids, step()), ids);
            following(QStringLiteral("turn"), rotatedObjects(sheet, ids, part.at), ids);
            following(QStringLiteral("mirror"), mirroredObjects(sheet, ids, part.at), ids);

            const Component other = sheet.components.at(pick(sheet.components.size()));
            if (other.id != part.id) {
                const QSet<ObjectId> both = {part.id, other.id};
                following(QStringLiteral("two parts"), movedObjects(sheet, both, step()), both);
            }
            // A wire with an end on a pin of the part, chosen with it.
            for (const SheetPin &pin : sheetPins(sheet, library)) {
                const auto wire = std::find_if(
                    sheet.wires.cbegin(), sheet.wires.cend(), [&pin](const Wire &candidate) {
                        return candidate.points.first() == pin.at
                               || candidate.points.last() == pin.at;
                    });
                if (pin.owner == part.id && wire != sheet.wires.cend()) {
                    const QSet<ObjectId> chosen = {part.id, wire->id};
                    following(QStringLiteral("part and wire"),
                              movedObjects(sheet, chosen, step()), chosen);
                    edits.last().usersParting = passesOver(sheet, library, *wire, chosen);
                    break;
                }
            }

            const Wire dragged = sheet.wires.at(pick(sheet.wires.size()));
            const int segment = pick(dragged.points.size() - 1);
            const Point segmentDelta = step();
            edits.append({QStringLiteral("segment"),
                          segmentPutOnSomething(sheet, library, dragged.points, dragged.id,
                                                segment, segmentDelta),
                          [&]() {
                              return withSegmentMoved(sheet, library, dragged.id, segment,
                                                      segmentDelta);
                          }});

            const Wire ended = sheet.wires.at(pick(sheet.wires.size()));
            const bool last = between(0, 1) == 1;
            const Point endTo = (last ? ended.points.last() : ended.points.first()) + step();
            const Point endFrom = last ? ended.points.last() : ended.points.first();
            edits.append({QStringLiteral("wire end"),
                          lineOnSomething(sheet, library, {endTo}, {}, ended.id),
                          [&]() {
                              return withWireEndAt(sheet, library, ended.id, last, endTo);
                          },
                          lineOnSomething(sheet, library, {endFrom}, {}, ended.id)});

            // A joint only slides along the wire it is on: it joins nothing.
            QList<Point> joints;
            for (const Wire &wire : std::as_const(sheet.wires)) {
                for (const Point &end : {wire.points.first(), wire.points.last()}) {
                    if (!jointWire(sheet, library, end).isNull() && !joints.contains(end))
                        joints.append(end);
                }
            }
            if (!joints.isEmpty()) {
                const Point from = joints.at(pick(joints.size()));
                const Point to = from + step();
                edits.append({QStringLiteral("joint"), false, [&, from, to]() {
                                  return withJointMoved(sheet, library, from, to);
                              }});
            }

            if (!sheet.buses.isEmpty()) {
                const Bus bus = sheet.buses.first();
                const bool busLast = between(0, 1) == 1;
                const Point busTo = (busLast ? bus.points.last() : bus.points.first()) + step();
                edits.append({QStringLiteral("bus end"),
                              lineOnSomething(sheet, library, {busTo}, {}),
                              [&, bus, busLast, busTo]() {
                                  return withBusEndAt(sheet, library, bus.id, busLast, busTo);
                              }});
                const int busSegment = pick(bus.points.size() - 1);
                const Point busDelta = step();
                edits.append({QStringLiteral("bus segment"),
                              segmentPutOnSomething(sheet, library, bus.points, bus.id,
                                                    busSegment, busDelta),
                              [&, bus, busSegment, busDelta]() {
                                  return withBusSegmentMoved(sheet, library, bus.id, busSegment,
                                                             busDelta);
                              }});
                const QSet<ObjectId> busAndPart = {bus.id, part.id};
                following(QStringLiteral("bus and part"),
                          movedObjects(sheet, busAndPart, step()), busAndPart);
            }

            for (const Edit &edit : std::as_const(edits)) {
                const Sheet after = edit.done();
                if (!(after == sheet))
                    ++changed[edit.name];
                const QString where = QLatin1Char(' ') + edit.name;
                if (!keepsTheShapeRules(after))
                    ++failures[QStringLiteral("shape") + where];
                const auto netsAfter = pinNets(after, library);
                if (const int lost = lostJoins(netsBefore, netsAfter); lost && !edit.usersParting)
                    failures[QStringLiteral("lost") + where] += lost;
                if (const int made = newJoins(netsBefore, netsAfter); made && !edit.usersJoins)
                    failures[QStringLiteral("made") + where] += made;
                if (const int off = labelsOff(after, library))
                    failures[QStringLiteral("label") + where] += off;
            }
        }
        QStringList report;
        for (auto it = failures.cbegin(); it != failures.cend(); ++it)
            report.append(QStringLiteral("%1: %2").arg(it.key()).arg(it.value()));
        QVERIFY2(failures.isEmpty(), qPrintable(report.join(QStringLiteral("; "))));
        QVERIFY2(sheets > 1000, qPrintable(QString::number(sheets)));
        for (const char *name : {"move", "turn", "mirror", "two parts", "part and wire", "segment",
                                 "wire end", "joint", "bus end", "bus segment", "bus and part"})
            QVERIFY2(changed.value(QLatin1String(name)) > 100, name);
    }

    // Cases the edits above found, in half pin steps, a segment dragged: the
    // segment beside it, laid again, runs
    // through the other pin of a part; a wire between two points on one line
    // runs through a pin on that line; the wire to a pin a wire left ends
    // where that wire crosses another net. Two more from a real schematic:
    // the segment beside the moved one would run along a wire of its own net
    // ending at its corner, and stepping aside it was cut off that corner.
    // None joins another net or loses a join.
    void draggedSegmentsJoinNoOtherNet()
    {
        const Library library = partLibrary();
        const Coord u = G / 2;
        const auto at = [u](Coord x, Coord y) { return Point{x * u, y * u}; };
        const auto part = [&](Coord x, Coord y, int rotation) {
            Component component;
            component.id = newObjectId();
            component.part = QStringLiteral("two");
            component.at = at(x, y);
            component.rotation = rotation;
            return component;
        };
        const auto wire = [](const QList<Point> &points) {
            Wire result;
            result.id = newObjectId();
            result.points = points;
            return result;
        };
        struct Case
        {
            Sheet sheet;
            int wire = 0;
            int segment = 0;
            Point delta;
            // The segment is put onto a pin or a wire end of its own net.
            bool putOnItsNet = false;
        };
        QList<Case> cases;
        Case beside;
        beside.sheet.components = {part(48, 36, 0), part(12, 48, 0)};
        beside.sheet.wires = {wire({at(52, 36), at(40, 48), at(16, 48)})};
        beside.segment = 1;
        beside.delta = at(8, -4);
        cases.append(beside);
        Case inLine;
        inLine.sheet.components = {part(12, 24, 0), part(12, 12, 0), part(24, 12, 0)};
        inLine.sheet.wires = {wire({at(16, 24), at(16, 12)})};
        inLine.delta = at(6, 6);
        cases.append(inLine);
        Case crossing;
        crossing.sheet.components = {part(60, 60, 0), part(48, 48, 90), part(0, 24, 0)};
        crossing.sheet.wires = {
            wire({at(2, 26), at(4, 24), at(4, 44), at(48, 44)}),
            wire({at(8, 8), at(-4, 8), at(-4, 24), at(24, 52), at(48, 52)})};
        crossing.delta = at(-4, 8);
        cases.append(crossing);
        // A wire from a pin up, right and down, with a short wire from a pin
        // to its upper right corner and one ending at its upper left corner;
        // its upright segment goes right onto the pin of the short wire.
        Case ownAtCorner;
        ownAtCorner.sheet.components = {part(66, 84, 90), part(82, 78, 0), part(88, 106, 0),
                                        part(66, 66, 90)};
        ownAtCorner.sheet.wires = {wire({at(66, 80), at(66, 78), at(76, 78), at(76, 106), at(84, 106)}),
                                   wire({at(78, 78), at(76, 78)}), wire({at(66, 78), at(66, 70)})};
        ownAtCorner.segment = 2;
        ownAtCorner.delta = at(2, 0);
        ownAtCorner.putOnItsNet = true;
        cases.append(ownAtCorner);
        // A wire with a level segment between two upright ones, two wires
        // from pins below ending on it in line with those; it goes down.
        Case ownInLine;
        ownInLine.sheet.components = {part(66, 46, 90), part(106, 66, 90), part(80, 52, 90),
                                      part(92, 60, 90)};
        ownInLine.sheet.wires = {wire({at(66, 42), at(66, 40), at(80, 40), at(80, 42), at(92, 42),
                                       at(92, 40), at(106, 40), at(106, 62)}),
                                 wire({at(80, 48), at(80, 42)}), wire({at(92, 56), at(92, 42)})};
        ownInLine.segment = 3;
        ownInLine.delta = at(0, 4);
        ownInLine.putOnItsNet = true;
        cases.append(ownInLine);
        for (const Case &item : std::as_const(cases)) {
            const auto netsBefore = pinNets(item.sheet, library);
            const Wire &dragged = item.sheet.wires.at(item.wire);
            QCOMPARE(segmentPutOnSomething(item.sheet, library, dragged.points, dragged.id,
                                           item.segment, item.delta),
                     item.putOnItsNet);
            const Sheet after = withSegmentMoved(item.sheet, library, dragged.id, item.segment,
                                                 item.delta);
            const auto netsAfter = pinNets(after, library);
            QVERIFY(keepsTheShapeRules(after));
            QCOMPARE(lostJoins(netsBefore, netsAfter), 0);
            QCOMPARE(newJoins(netsBefore, netsAfter), 0);
        }
    }

    // Cases where the wires were laid so as to lose or make joins
    // (ADD/tofix8.md findings 1, 6 and 10), in half pin steps: a bus segment
    // dragged, its entering wire laid again off the pins it passed; two
    // parts moved, the wire between them shifted onto a pin left in place;
    // a part mirrored, a wire between two of its pins cut short. Whatever the
    // check does, the plain way or giving the sheet back, no join is lost
    // and none is made.
    void checkedEditsKeepTheNets()
    {
        const Library library = partLibrary();
        const Coord u = G / 2;
        const auto at = [u](Coord x, Coord y) { return Point{x * u, y * u}; };
        const auto part = [&](const char *name, Coord x, Coord y, int rotation) {
            Component component;
            component.id = newObjectId();
            component.part = QLatin1String(name);
            component.at = at(x, y);
            component.rotation = rotation;
            return component;
        };
        const auto wire = [](const QList<Point> &points) {
            Wire result;
            result.id = newObjectId();
            result.points = points;
            return result;
        };
        const auto keepsNets = [&](const Sheet &before, const Sheet &after) {
            const auto netsBefore = pinNets(before, library);
            const auto netsAfter = pinNets(after, library);
            return lostJoins(netsBefore, netsAfter) == 0 && newJoins(netsBefore, netsAfter) == 0;
        };
        Sheet bus;
        bus.components = {part("four", 60, 24, 0), part("two", 48, 0, 90)};
        bus.wires = {wire({at(64, 26), at(64, -4), at(44, -4), at(44, 18)})};
        Bus line;
        line.id = newObjectId();
        line.points = {at(18, 18), at(54, 18), at(54, 42)};
        bus.buses = {line};
        // The wire laid again keeps the pins it passed: the drag is done,
        // not refused.
        bool refused = true;
        const Sheet busMoved =
            withBusSegmentMoved(bus, library, line.id, 0, at(0, 6), &refused);
        QVERIFY(!refused);
        QVERIFY(!(busMoved == bus));
        QVERIFY(keepsNets(bus, busMoved));

        Sheet two;
        two.components = {part("four", 36, 12, 90), part("two", 0, 60, 90),
                          part("two", 36, 60, 90), part("two", 12, 24, 0)};
        two.wires = {wire({at(0, 56), at(0, 8), at(34, 8)})};
        const QSet<ObjectId> both = {two.components.at(0).id, two.components.at(1).id};
        QVERIFY(keepsNets(two, withWiresFollowing(two, movedObjects(two, both, at(8, -6)),
                                                  both, library)));

        Sheet mirror;
        mirror.components = {part("four", 36, 24, 0), part("four", 60, 48, 90)};
        mirror.wires = {wire({at(58, 44), at(62, 44)}),
                        wire({at(40, 22), at(60, 22), at(60, 44)})};
        const QSet<ObjectId> one = {mirror.components.at(1).id};
        QVERIFY(keepsNets(mirror,
                          withWiresFollowing(mirror,
                                             mirroredObjects(mirror, one,
                                                             mirror.components.at(1).at),
                                             one, library)));
    }

    // A pin put on a wire of another net joins it, and that is the user's
    // join; a wire laid through a pin of another net is a join no one made.
    // Ways that would pass through the end of a wire of another net
    // (ADD/tofix8.md finding 2), in half pin steps: a slanted segment
    // dragged next to the end of another wire; a segment dragged so that the
    // next one, laid again, would run over the end of another wire; a part
    // turned so that a wire of another net, laid again, would run over the
    // free end of its own wire. Each is laid round, not refused and not
    // given the plain way (which keeps the dragged segment where it was).
    void waysKeepOffTheEndsOfOtherNets()
    {
        const Library library = partLibrary();
        const Coord u = G / 2;
        const auto at = [u](Coord x, Coord y) { return Point{x * u, y * u}; };
        const auto part = [&](const char *name, Coord x, Coord y, int rotation) {
            Component component;
            component.id = newObjectId();
            component.part = QLatin1String(name);
            component.at = at(x, y);
            component.rotation = rotation;
            return component;
        };
        const auto wire = [&](const QList<QPair<int, int>> &points) {
            Wire result;
            result.id = newObjectId();
            for (const auto &[x, y] : points)
                result.points.append(at(x, y));
            return result;
        };
        const auto keepsNets = [&](const Sheet &before, const Sheet &after) {
            const auto netsBefore = pinNets(before, library);
            const auto netsAfter = pinNets(after, library);
            return lostJoins(netsBefore, netsAfter) == 0 && newJoins(netsBefore, netsAfter) == 0;
        };
        // True when the wire 'id' of 'sheet' still has the segment a-b.
        const auto hasSegment = [](const Sheet &sheet, const ObjectId &id, const Point &a,
                                   const Point &b) {
            const Wire *found = findById(sheet.wires, id);
            return found != nullptr && isOnWire(*found, a) && isOnWire(*found, b)
                   && isOnWire(*found, Point{(a.x + b.x) / 2, (a.y + b.y) / 2});
        };
        const auto segmentDragged = [&](const Sheet &sheet, const Point &delta) {
            bool refused = true;
            const Wire &dragged = sheet.wires.at(0);
            const Sheet after = withSegmentMoved(sheet, library, dragged.id, 0, delta,
                                                 &refused);
            QVERIFY(!refused);
            QVERIFY(keepsNets(sheet, after));
            QVERIFY(!hasSegment(after, dragged.id, dragged.points.at(0), dragged.points.at(1)));
        };

        Sheet slanted;
        slanted.components = {part("two", 24, 24, 0), part("four", 12, 60, 90)};
        slanted.wires = {wire({{28, 24}, {6, 2}}), wire({{10, 64}, {24, 64}, {24, 30}})};
        segmentDragged(slanted, at(-8, 6));

        Sheet next;
        next.components = {part("two", 36, 48, 90), part("two", 24, 36, 0),
                           part("four", 60, 0, 90)};
        next.wires = {wire({{36, 44}, {36, 26}, {58, 4}}), wire({{28, 36}, {28, 6}, {30, 6}})};
        segmentDragged(next, at(-6, 0));

        Sheet turned;
        turned.components = {part("four", 12, 0, 0), part("two", 24, 12, 90)};
        turned.wires = {wire({{16, 2}, {12, -2}, {12, -4}}), wire({{8, -2}, {0, -2}})};
        const QSet<ObjectId> one = {turned.components.at(0).id};
        bool refused = true;
        const Sheet after =
            withWiresFollowing(turned, rotatedObjects(turned, one, turned.components.at(0).at), one,
                               library, &refused);
        QVERIFY(!refused);
        QVERIFY(keepsNets(turned, after));
    }

    // A wire passing two pins of its own net, its free end dragged a step
    // further along (ADD/tofix8.md finding 3), in half pin steps: it keeps
    // its way through its own pins, not a way through a pin of another part
    // with wires added back to the pins it left.
    void aDraggedEndKeepsTheWiresOwnPins()
    {
        const Library library = partLibrary();
        const Coord u = G / 2;
        const auto at = [u](Coord x, Coord y) { return Point{x * u, y * u}; };
        const auto part = [&](const char *name, Coord x, Coord y, int rotation) {
            Component component;
            component.id = newObjectId();
            component.part = QLatin1String(name);
            component.at = at(x, y);
            component.rotation = rotation;
            return component;
        };
        Sheet sheet;
        sheet.components = {part("four", 24, 48, 0), part("four", 24, 60, 0),
                            part("two", 60, 24, 90), part("two", 36, 36, 0)};
        Wire wire;
        wire.id = newObjectId();
        wire.points = {at(28, 58), at(28, 28), at(-2, 28)};
        sheet.wires = {wire};
        bool refused = true;
        const Sheet after =
            withWireEndAt(sheet, library, wire.id, true, at(-4, 28), &refused);
        QVERIFY(!refused);
        // As runs, cut at the pins it passes.
        Sheet expected = sheet;
        expected.wires.first().points = {at(28, 58), at(28, 28), at(-4, 28)};
        const auto shapes = [&library](const Sheet &each) {
            QList<QList<Point>> result;
            for (const Wire &w : withWiresAsRuns(each, library).wires)
                result.append(w.points);
            return result;
        };
        QCOMPARE(shapes(after), shapes(expected));
    }

    // A wire a drag leaves no length or cuts short on the grid
    // (ADD/tofix8.md finding 4), in half pin steps: a segment dragged so
    // that a wire passing three pins is laid onto its net and gone; a part
    // moved or mirrored, so that the rest of a wire cut at its pin, whose
    // end lay on another wire, goes. What the gone wire held on to is joined
    // again: the drag is done, not refused or done the plain way, and no
    // join is lost.
    void wiresGoneKeepWhatTheyJoined()
    {
        const Library library = partLibrary();
        const Coord u = G / 2;
        const auto at = [u](Coord x, Coord y) { return Point{x * u, y * u}; };
        const auto part = [&](const char *name, Coord x, Coord y, int rotation) {
            Component component;
            component.id = newObjectId();
            component.part = QLatin1String(name);
            component.at = at(x, y);
            component.rotation = rotation;
            return component;
        };
        const auto wire = [&](const QList<QPair<int, int>> &points) {
            Wire result;
            result.id = newObjectId();
            for (const auto &[x, y] : points)
                result.points.append(at(x, y));
            return result;
        };
        const auto keepsNets = [&](const Sheet &before, const Sheet &after) {
            const auto netsBefore = pinNets(before, library);
            const auto netsAfter = pinNets(after, library);
            return lostJoins(netsBefore, netsAfter) == 0 && newJoins(netsBefore, netsAfter) == 0;
        };

        Sheet segment;
        segment.components = {part("four", 12, 36, 0), part("two", 36, 0, 90)};
        segment.wires = {wire({{8, 38}, {8, 4}, {36, 4}}), wire({{36, 4}, {34, 6}, {34, 28}}),
                         wire({{36, 4}, {36, 38}, {16, 38}, {16, 16}, {36, -4}, {34, -4}, {34, 6}})};
        Bus bus;
        bus.id = newObjectId();
        bus.points = {at(30, 6), at(42, 6), at(42, 30)};
        segment.buses = {bus};
        bool refused = true;
        const Wire &dragged = segment.wires.at(1);
        const Sheet segmentAfter =
            withSegmentMoved(segment, library, dragged.id, 1, at(-8, 0), &refused);
        QVERIFY(!refused);
        QVERIFY(keepsNets(segment, segmentAfter));
        // Not the plain way, which keeps the dragged segment where it was.
        const Wire *draggedAfter = findById(segmentAfter.wires, dragged.id);
        QVERIFY(draggedAfter != nullptr);
        QVERIFY(!isOnWire(*draggedAfter, at(34, 18)));

        Sheet cut;
        cut.components = {part("four", 60, 12, 90), part("two", 12, 0, 0), part("two", 0, 36, 0)};
        cut.wires = {wire({{-4, 36}, {-4, 18}, {10, 4}}),
                     wire({{62, 8}, {58, 8}, {58, 0}, {16, 0}, {16, 12}, {2, 12}}),
                     wire({{58, 16}, {8, 16}, {8, 0}})};
        const QSet<ObjectId> one = {cut.components.at(1).id};
        for (const Sheet &edited : {movedObjects(cut, one, at(-8, 2)),
                                    mirroredObjects(cut, one, cut.components.at(1).at)}) {
            refused = true;
            const Sheet after =
                withWiresFollowing(cut, edited, one, library, &refused);
            QVERIFY(!refused);
            QVERIFY(keepsNets(cut, after));
        }
    }

    // Two wires entering one bus (ADD/tofix8.md finding 5), in half pin
    // steps: the bus dragged, alone or with a part, is laid as a wire for
    // the time of the drag, but its entries are not of one net through it:
    // none is laid onto another, each still enters the bus, and the drag is
    // done, not refused.
    void busEntriesStayApart()
    {
        const Library library = partLibrary();
        const Coord u = G / 2;
        const auto at = [u](Coord x, Coord y) { return Point{x * u, y * u}; };
        const auto part = [&](const char *name, Coord x, Coord y, int rotation) {
            Component component;
            component.id = newObjectId();
            component.part = QLatin1String(name);
            component.at = at(x, y);
            component.rotation = rotation;
            return component;
        };
        const auto wire = [&](const QList<QPair<int, int>> &points) {
            Wire result;
            result.id = newObjectId();
            for (const auto &[x, y] : points)
                result.points.append(at(x, y));
            return result;
        };
        Sheet sheet;
        sheet.components = {part("two", 48, 36, 90), part("four", 36, 48, 0),
                            part("two", 48, 0, 0), part("four", 0, 48, 0)};
        sheet.wires = {wire({{4, 46}, {14, 46}, {14, 18}}), wire({{48, 32}, {12, 32}, {12, 18}})};
        Bus bus;
        bus.id = newObjectId();
        bus.points = {at(6, 18), at(18, 18)};
        sheet.buses = {bus};
        const auto entersTheBus = [&](const Sheet &after) {
            if (after.buses.size() != 1 || after.wires.size() != 2)
                return false;
            return std::all_of(after.wires.cbegin(), after.wires.cend(), [&](const Wire &entry) {
                return isOnWire(after.buses.first().points, entry.points.last());
            });
        };
        const QSet<ObjectId> both = {bus.id, sheet.components.at(0).id};
        bool refused = true;
        const Sheet dragged =
            withBusSegmentMoved(sheet, library, bus.id, 0, at(0, -2), &refused);
        QVERIFY(!refused);
        QCOMPARE(newJoins(pinNets(sheet, library), pinNets(dragged, library)), 0);
        QVERIFY(entersTheBus(dragged));
        refused = true;
        const Sheet moved = withWiresFollowing(sheet, movedObjects(sheet, both, at(0, -2)),
                                               both, library, &refused);
        QVERIFY(!refused);
        QCOMPARE(newJoins(pinNets(sheet, library), pinNets(moved, library)), 0);
        QVERIFY(entersTheBus(moved));
    }

    // A wire between two parts moved together (ADD/tofix8.md finding 6), in
    // half pin steps: shifted whole it would pass the pin of a part left in
    // place, so it is laid again instead; the move is done, not refused and
    // not the plain way, and no join is made or lost.
    void aWireShiftedWholeComesOntoNothing()
    {
        const Library library = partLibrary();
        const Coord u = G / 2;
        const auto at = [u](Coord x, Coord y) { return Point{x * u, y * u}; };
        const auto part = [&](const char *name, Coord x, Coord y, int rotation) {
            Component component;
            component.id = newObjectId();
            component.part = QLatin1String(name);
            component.at = at(x, y);
            component.rotation = rotation;
            return component;
        };
        Sheet sheet;
        sheet.components = {part("four", 36, 12, 90), part("two", 0, 60, 90),
                            part("two", 36, 60, 90), part("two", 12, 24, 0)};
        Wire wire;
        wire.id = newObjectId();
        wire.points = {at(0, 56), at(0, 8), at(34, 8)};
        sheet.wires = {wire};
        const QSet<ObjectId> both = {sheet.components.at(0).id, sheet.components.at(1).id};
        bool refused = true;
        const Sheet after = withWiresFollowing(sheet, movedObjects(sheet, both, at(8, -6)),
                                               both, library, &refused);
        QVERIFY(!refused);
        const auto netsBefore = pinNets(sheet, library);
        const auto netsAfter = pinNets(after, library);
        QCOMPARE(newJoins(netsBefore, netsAfter), 0);
        QCOMPARE(lostJoins(netsBefore, netsAfter), 0);
        // Laid again as one wire, not the plain way, which leaves it and
        // adds a wire from each pin that went.
        QCOMPARE(int(after.wires.size()), 1);
    }

    // A part moved with its wire, which is led back to its end held by a
    // pin left in place (ADD/tofix8.md finding 7), in half pin steps: once
    // the moved part's pin lands on the held pin itself, and the wire, come
    // to one point, is gone; once the wire passes the held pin already,
    // and the moved part's second pin stays joined. Shapes are kept and no
    // join is lost or made.
    void aWireLedBackKeepsItsPins()
    {
        const Library library = partLibrary();
        const Coord u = G / 2;
        const auto at = [u](Coord x, Coord y) { return Point{x * u, y * u}; };
        const auto part = [&](const char *name, Coord x, Coord y, int rotation) {
            Component component;
            component.id = newObjectId();
            component.part = QLatin1String(name);
            component.at = at(x, y);
            component.rotation = rotation;
            return component;
        };
        const auto wire = [&](const QList<QPair<int, int>> &points) {
            Wire result;
            result.id = newObjectId();
            for (const auto &[x, y] : points)
                result.points.append(at(x, y));
            return result;
        };
        Sheet onePoint;
        onePoint.components = {part("two", 36, 48, 90), part("two", 24, 48, 0)};
        onePoint.wires = {wire({{36, 52}, {28, 52}, {28, 48}})};
        Sheet cutShort;
        cutShort.components = {part("four", 24, 24, 90), part("four", 24, 12, 0)};
        cutShort.wires = {wire({{22, 20}, {28, 20}, {28, 14}})};
        QSet<ObjectId> chosen = {onePoint.components.at(1).id, onePoint.wires.at(0).id};
        bool refused = true;
        Sheet after = withWiresFollowing(onePoint, movedObjects(onePoint, chosen, at(8, 4)),
                                         chosen, library, &refused);
        QVERIFY(!refused);
        QVERIFY(keepsTheShapeRules(after));
        QVERIFY(after.wires.isEmpty());
        QCOMPARE(lostJoins(pinNets(onePoint, library), pinNets(after, library)), 0);

        chosen = {cutShort.components.at(0).id, cutShort.wires.at(0).id};
        refused = true;
        after = withWiresFollowing(cutShort, movedObjects(cutShort, chosen, at(4, -6)), chosen,
                                   library, &refused);
        QVERIFY(!refused);
        QVERIFY(keepsTheShapeRules(after));
        QCOMPARE(lostJoins(pinNets(cutShort, library), pinNets(after, library)), 0);
        QCOMPARE(newJoins(pinNets(cutShort, library), pinNets(after, library)), 0);
    }

    // A label on a wire a drag removes (ADD/tofix8.md finding 8), in half
    // pin steps: a wire end dragged onto its other end, a bus segment
    // dragged onto the pin its entering wire came from. The label goes with
    // the wire, lying on nothing; a label on a wire laid again follows it.
    void labelsGoWithTheirWire()
    {
        const Library library = partLibrary();
        const Coord u = G / 2;
        const auto at = [u](Coord x, Coord y) { return Point{x * u, y * u}; };
        const auto part = [&](const char *name, Coord x, Coord y) {
            Component component;
            component.id = newObjectId();
            component.part = QLatin1String(name);
            component.at = at(x, y);
            return component;
        };
        const auto label = [&](Coord x, Coord y) {
            Label result;
            result.id = newObjectId();
            result.text = QStringLiteral("N0");
            result.at = at(x, y);
            return result;
        };
        Sheet end;
        end.components = {part("two", 0, 0)};
        Wire wire;
        wire.id = newObjectId();
        wire.points = {at(-4, 0), at(-4, -4)};
        end.wires = {wire};
        end.labels = {label(-4, -3)};
        Sheet bus = end;
        bus.components = {part("two", 24, 48)};
        bus.wires.first().points = {at(20, 48), at(20, 54)};
        bus.labels = {label(20, 51)};
        Bus line;
        line.id = newObjectId();
        line.points = {at(18, 54), at(42, 54), at(42, 78)};
        bus.buses = {line};
        const Sheet shrunk = withWireEndAt(end, library, wire.id, true, at(-4, 0));
        QVERIFY(shrunk.wires.isEmpty());
        QCOMPARE(labelsOff(shrunk, library), 0);
        const Sheet dragged = withBusSegmentMoved(bus, library, line.id, 0, at(0, -6));
        QVERIFY(dragged.wires.isEmpty());
        QCOMPARE(labelsOff(dragged, library), 0);
        // Laid again, not removed: the label stays on it.
        const Sheet longer = withWireEndAt(end, library, wire.id, true, at(-4, -8));
        QCOMPARE(int(longer.labels.size()), 1);
        QVERIFY(isOnWire(longer.wires.first(), longer.labels.first().at));
    }

    // A level part laid on a level wire (ADD/tofix8.md finding 9), in half
    // pin steps: the wire runs along the lines of both its pins, through the
    // part, and joins neither; the pins stay on two nets, with no dot, and
    // moving the part there lays the wire round it, between its ends. A wire
    // coming to a pin square on joins it, with a dot where it goes on
    // through.
    void aWireAlongAPinDoesNotJoinIt()
    {
        const Library library = partLibrary();
        const Coord u = G / 2;
        const auto at = [u](Coord x, Coord y) { return Point{x * u, y * u}; };
        Component part;
        part.id = newObjectId();
        part.part = QStringLiteral("two");
        part.at = at(0, 6);
        Wire wire;
        wire.id = newObjectId();
        wire.points = {at(-10, 0), at(10, 0)};
        Sheet sheet;
        sheet.components = {part};
        sheet.wires = {wire};
        const auto apart = [&](const Sheet &on) {
            Schematic schematic;
            schematic.sheets = {on};
            const QList<Net> found = nets(schematic, library);
            return std::none_of(found.cbegin(), found.cend(), [&](const Net &net) {
                return netHasPin(net, part.id, QStringLiteral("1"))
                       && netHasPin(net, part.id, QStringLiteral("2"));
            });
        };
        bool refused = true;
        const Sheet after = withWiresFollowing(sheet, movedObjects(sheet, {part.id}, at(0, -6)),
                                               {part.id}, library, &refused);
        QVERIFY(!refused);
        QCOMPARE(int(after.wires.size()), 1);
        const Wire &round = after.wires.first();
        QCOMPARE(round.points.first(), wire.points.first());
        QCOMPARE(round.points.last(), wire.points.last());
        for (const SheetPin &pin : sheetPins(after, library))
            QVERIFY(!isOnWire(round, pin.at));
        QVERIFY(apart(after));
        QVERIFY(junctions(after, library).isEmpty());
        // Square on: the upright wire through the first pin joins it.
        Sheet square = sheet;
        square.components.first().at = at(0, 0);
        square.wires.first().points = {at(-4, -6), at(-4, 6)};
        Schematic schematic;
        schematic.sheets = {square};
        const QList<Net> found = nets(schematic, library);
        QVERIFY(std::any_of(found.cbegin(), found.cend(), [&](const Net &net) {
            return netHasPin(net, part.id, QStringLiteral("1"))
                   && net.objects.value(0).contains(wire.id);
        }));
        QCOMPARE(junctions(square, library), QList<Point>({at(-4, 0)}));
    }

    // A part mirrored with a wire between two of its pins, another wire
    // ending on its middle (ADD/tofix8.md finding 10), in half pin steps:
    // the two pins only change places, so both wires stay as they were,
    // neither laid again nor given the plain way; no join is lost.
    void aWireBetweenSwappedPinsStays()
    {
        const Library library = partLibrary();
        const Coord u = G / 2;
        const auto at = [u](Coord x, Coord y) { return Point{x * u, y * u}; };
        const auto part = [&](Coord x, Coord y, int rotation) {
            Component component;
            component.id = newObjectId();
            component.part = QStringLiteral("four");
            component.at = at(x, y);
            component.rotation = rotation;
            return component;
        };
        const auto wire = [](const QList<Point> &points) {
            Wire result;
            result.id = newObjectId();
            result.points = points;
            return result;
        };
        Sheet sheet;
        sheet.components = {part(36, 24, 0), part(60, 48, 90)};
        sheet.wires = {wire({at(58, 44), at(62, 44)}), wire({at(40, 22), at(60, 22), at(60, 44)})};
        const QSet<ObjectId> one = {sheet.components.at(1).id};
        bool refused = true;
        const Sheet after =
            withWiresFollowing(sheet, mirroredObjects(sheet, one, sheet.components.at(1).at),
                               one, library, &refused);
        QVERIFY(!refused);
        QCOMPARE(after.wires, sheet.wires);
        QCOMPARE(lostJoins(pinNets(sheet, library), pinNets(after, library)), 0);
    }

    // An upright part moved up one pin step, its top pin's wire going off
    // level from where the pin was: the wire cannot come straight down the
    // pin's line, and goes round it on the grid of the pins, which has room,
    // not on half of it.
    void aGridWireBendsOnThePinGrid()
    {
        const Library library = partLibrary();
        Component part;
        part.id = newObjectId();
        part.part = QStringLiteral("two");
        part.rotation = 90;
        Wire wire;
        wire.id = newObjectId();
        wire.points = {Point{0, -2 * G}, Point{20 * G, -2 * G}};
        Sheet sheet;
        sheet.components = {part};
        sheet.wires = {wire};
        bool refused = true;
        const Sheet after =
            withWiresFollowing(sheet, movedObjects(sheet, {part.id}, Point{0, -G}), {part.id},
                               library, &refused);
        QVERIFY(!refused);
        QCOMPARE(lostJoins(pinNets(sheet, library), pinNets(after, library)), 0);
        for (const Wire &laid : after.wires) {
            for (const Point &point : laid.points)
                QVERIFY2(point.x % G == 0 && point.y % G == 0,
                         qPrintable(QStringLiteral("%1 %2").arg(point.x).arg(point.y)));
        }
    }

    // A part moved together with a bus, its pin landing on a branch of that
    // bus, left to follow (ADD/tofix23.md finding 1): the branch stays one
    // bus, and the pin keeps its own wire into it and the label there.
    void aPinPutOnABranchOfAMovedBusCutsNothing()
    {
        const auto at = [](Coord x, Coord y) { return Point{x * G, y * G}; };
        const Library library = partLibrary();
        Component part;
        part.id = newObjectId();
        part.part = QStringLiteral("two");
        part.at = at(48, 40);
        Bus bus;
        bus.id = newObjectId();
        bus.points = {at(0, 0), at(60, 0)};
        Bus branch;
        branch.id = newObjectId();
        branch.points = {at(40, 0), at(40, 20), at(60, 20), at(60, 60)};
        Wire wire;
        wire.id = newObjectId();
        wire.points = {at(50, 40), at(58, 40), at(60, 42)};
        Label label;
        label.id = newObjectId();
        label.text = QStringLiteral("D0");
        label.at = at(54, 40);
        Sheet sheet;
        sheet.components = {part};
        sheet.buses = {bus, branch};
        sheet.wires = {wire};
        sheet.labels = {label};
        const QSet<ObjectId> moved = {bus.id, part.id};
        bool refused = true;
        const Sheet after = withWiresFollowing(sheet, movedObjects(sheet, moved, at(10, 0)), moved,
                                               library, &refused);
        QVERIFY(!refused);
        QCOMPARE(int(after.buses.size()), 2);
        const Bus *laid = findById(after.buses, branch.id);
        QVERIFY(laid != nullptr);
        QCOMPARE(laid->points.first(), at(50, 0));
        QCOMPARE(laid->points.last(), at(60, 60));
        QCOMPARE(int(after.wires.size()), 1);
        QCOMPARE(after.wires.first().id, wire.id);
        QCOMPARE(int(after.labels.size()), 1);
        QVERIFY(isOnWire(after.wires.first(), after.labels.first().at));
    }

    // A label and the end of a branch that would go to where a wire of
    // another net crosses their own stop beside it (ADD/tofix23.md
    // finding 2): the drag is done, not given the plain way.
    void whatFollowsKeepsOffCrossings()
    {
        const auto at = [](Coord x, Coord y) { return Point{x * G, y * G}; };
        const auto part = [&](Coord x, Coord y) {
            Component component;
            component.id = newObjectId();
            component.part = QStringLiteral("two");
            component.at = at(x, y);
            return component;
        };
        const auto wire = [](const QList<Point> &points) {
            Wire result;
            result.id = newObjectId();
            result.points = points;
            return result;
        };
        const Library library = partLibrary();
        const auto drag = [&](const Sheet &sheet, const Point &delta, Sheet &after) {
            const QSet<ObjectId> moved = {sheet.components.first().id};
            bool refused = true;
            after = withWiresFollowing(sheet, movedObjects(sheet, moved, delta), moved, library,
                                       &refused);
            const auto before = pinNets(sheet, library);
            return !refused && lostJoins(before, pinNets(after, library)) == 0
                   && newJoins(before, pinNets(after, library)) == 0;
        };
        // A label five steps from the pin, on the first segment.
        Sheet labelled;
        labelled.components = {part(2, 0), part(16, 10), part(9, -6), part(9, 6)};
        labelled.wires = {wire({at(4, 0), at(14, 0), at(14, 10)}), wire({at(7, -6), at(7, 6)})};
        Label label;
        label.id = newObjectId();
        label.text = QStringLiteral("N");
        label.at = at(9, 0);
        labelled.labels = {label};
        Sheet after;
        QVERIFY(drag(labelled, at(-2, 2), after));
        QCOMPARE(int(after.wires.size()), 2);
        const Wire *led = findById(after.wires, labelled.wires.first().id);
        QVERIFY(led != nullptr);
        QCOMPARE(led->points, QList<Point>({at(2, 2), at(14, 2), at(14, 10)}));
        QVERIFY(isOnWire(*led, after.labels.first().at));
        QCOMPARE(after.labels.first().at.y, 2 * G);
        QVERIFY(after.labels.first().at != at(7, 2));

        // A branch down to a pin, its other end sliding along the line of
        // two wires onto the upright wire at x = 13.
        Sheet branched;
        branched.components = {part(12, 6), part(-2, 0), part(22, 0), part(15, -6), part(15, 2)};
        branched.wires = {wire({at(0, 0), at(10, 0)}), wire({at(10, 0), at(20, 0)}),
                          wire({at(10, 0), at(10, 6)}), wire({at(13, -6), at(13, 2)})};
        QVERIFY(drag(branched, at(3, 0), after));
        QCOMPARE(int(after.wires.size()), 4);
        const Wire *branch = findById(after.wires, branched.wires.at(2).id);
        QVERIFY(branch != nullptr);
        QCOMPARE(branch->points.last(), at(13, 6));
        QCOMPARE(branch->points.first().y, Coord(0));
        QVERIFY(branch->points.first().x < 13 * G);
    }

    // Two wires through one part along its pins, each from the other pin on
    // past the first: they join neither pin, nor do the runs made of them.
    void wiresAlongThePinsOfAPartJoinNoneAsRuns()
    {
        const auto at = [](Coord x, Coord y) { return Point{x * G, y * G}; };
        const Library library = partLibrary();
        Component part;
        part.id = newObjectId();
        part.part = QStringLiteral("two");
        Component right = part;
        right.id = newObjectId();
        right.at = at(12, 0);
        Wire one;
        one.id = newObjectId();
        one.points = {at(-2, 0), at(10, 0)};
        Wire other;
        other.id = newObjectId();
        other.points = {at(2, 0), at(-8, 0)};
        Sheet sheet;
        sheet.components = {part, right};
        sheet.wires = {one, other};
        const auto before = pinNets(sheet, library);
        const auto after = pinNets(withWiresAsRuns(sheet, library), library);
        QCOMPARE(newJoins(before, after), 0);
        QCOMPARE(lostJoins(before, after), 0);
    }

    // A wire to a point inside a body has no way on the grid; to one
    // beyond the body or on its edge it has.
    void aPointInsideABodyHasNoWayOnTheGrid()
    {
        const auto at = [](Coord x, Coord y) { return Point{x * G, y * G}; };
        wiring::Obstacles obstacles;
        obstacles.bodies.append(QRectF(QPointF(8.0 * G, -4.0 * G), QPointF(16.0 * G, 4.0 * G)));
        QVERIFY(wiring::gridLaidOn({at(0, 0)}, at(12, 0), obstacles).isEmpty());
        const QList<Point> beside = wiring::gridLaidOn({at(0, 0)}, at(18, 0), obstacles);
        QVERIFY(beside.size() > 2);
        QCOMPARE(beside.last(), at(18, 0));
        QCOMPARE(wiring::gridLaidOn({at(0, 0)}, at(8, 0), obstacles),
                 QList<Point>({at(0, 0), at(8, 0)}));
    }

    // The plain way of a drag leads what enters a moved bus on to it
    // (ADD/tofix23.md finding 3): a wire and a branch left in place.
    void thePlainWayKeepsTheEntriesOfAMovedBus()
    {
        const auto at = [](Coord x, Coord y) { return Point{x * G, y * G}; };
        const Library library = partLibrary();
        Component part;
        part.id = newObjectId();
        part.part = QStringLiteral("two");
        part.at = at(-2, -10);
        Bus bus;
        bus.id = newObjectId();
        bus.points = {at(0, 0), at(40, 0)};
        Bus branch;
        branch.id = newObjectId();
        branch.points = {at(30, 0), at(30, 20)};
        Wire wire;
        wire.id = newObjectId();
        wire.points = {at(0, -10), at(8, -10), at(8, -2), at(10, 0)};
        Sheet sheet;
        sheet.components = {part};
        sheet.buses = {bus, branch};
        sheet.wires = {wire};
        const Sheet after = wiring::plainlyFollowing(
            sheet, movedObjects(sheet, {bus.id}, at(0, 4)), {bus.id}, library);
        const Bus *movedBus = findById(after.buses, bus.id);
        const Bus *movedBranch = findById(after.buses, branch.id);
        QVERIFY(movedBus != nullptr && movedBranch != nullptr);
        QCOMPARE(movedBus->points.first(), at(0, 4));
        QCOMPARE(movedBranch->points.first(), at(30, 4));
        QCOMPARE(movedBranch->points.last(), at(30, 20));
        QCOMPARE(int(after.wires.size()), 2);
        QCOMPARE(after.wires.last().points.first(), at(10, 0));
        QCOMPARE(after.wires.last().points.last(), at(10, 4));
    }

    // The label of a wire that goes in a drag stays on the net that lives on
    // (ADD/tofix23.md finding 4): two pins put together, the other sheet
    // still joined by the name; a pin put on the rail its wire came from.
    // The name already on the
    // net, or the wire drawn back to nothing by its end, the label goes.
    void aLabelStaysOnTheNetItsWireLeaves()
    {
        const auto at = [](Coord x, Coord y) { return Point{x * G, y * G}; };
        const Library library = partLibrary();
        const auto part = [&](Coord x, Coord y, int rotation) {
            Component component;
            component.id = newObjectId();
            component.part = QStringLiteral("two");
            component.at = at(x, y);
            component.rotation = rotation;
            return component;
        };
        const auto wire = [](const QList<Point> &points) {
            Wire result;
            result.id = newObjectId();
            result.points = points;
            return result;
        };
        const auto label = [](const Point &point) {
            Label result;
            result.id = newObjectId();
            result.text = QStringLiteral("SDA");
            result.at = point;
            return result;
        };
        const auto joined = [&](const QList<Sheet> &sheets, const Component &a, const char *pinA,
                                const Component &b, const char *pinB) {
            Schematic schematic;
            schematic.sheets = sheets;
            const QList<Net> found = nets(schematic, library);
            return std::any_of(found.cbegin(), found.cend(), [&](const Net &net) {
                return netHasPin(net, a.id, QLatin1String(pinA))
                       && netHasPin(net, b.id, QLatin1String(pinB));
            });
        };
        const auto drag = [&](const Sheet &sheet, const Point &delta, bool &refused) {
            const QSet<ObjectId> moved = {sheet.components.first().id};
            return withWiresFollowing(sheet, movedObjects(sheet, moved, delta), moved, library,
                                      &refused);
        };

        Sheet second;
        second.components = {part(0, 0, 0)};
        second.labels = {label(at(2, 0))};
        const Component &far = second.components.first();

        Sheet pins;
        pins.components = {part(2, 0, 0), part(12, 0, 0)};
        pins.wires = {wire({at(4, 0), at(10, 0)})};
        pins.labels = {label(at(7, 0))};
        QVERIFY(joined({pins, second}, pins.components.first(), "2", far, "2"));
        bool refused = true;
        Sheet after = drag(pins, at(6, 0), refused);
        QVERIFY(!refused);
        QVERIFY(after.wires.isEmpty());
        QCOMPARE(int(after.labels.size()), 1);
        QCOMPARE(after.labels.first().at, at(10, 0));
        QVERIFY(joined({after, second}, pins.components.first(), "2", far, "2"));
        QVERIFY(joined({after, second}, pins.components.at(1), "1", far, "2"));

        // The name on the net already, on a wire from the other pin.
        Sheet named = pins;
        named.wires.append(wire({at(10, 0), at(10, 6)}));
        named.labels.append(label(at(10, 4)));
        after = drag(named, at(6, 0), refused);
        QVERIFY(!refused);
        QCOMPARE(int(after.labels.size()), 1);
        QCOMPARE(after.labels.first().id, named.labels.at(1).id);

        Sheet rail;
        rail.components = {part(10, 0, 90)};
        rail.wires = {wire({at(0, 10), at(20, 10)}), wire({at(10, 2), at(10, 10)})};
        rail.labels = {label(at(10, 5))};
        const char *lower =
            joined({rail, second}, rail.components.first(), "2", far, "2") ? "2" : "1";
        after = drag(rail, at(0, 8), refused);
        QVERIFY(!refused);
        QCOMPARE(int(after.labels.size()), 1);
        QCOMPARE(after.labels.first().at, at(10, 10));
        QVERIFY(joined({after, second}, rail.components.first(), lower, far, "2"));
        // The label where the upper pin comes: that one joins nothing.
        Sheet under = rail;
        under.labels.first().at = at(10, 6);
        after = drag(under, at(0, 8), refused);
        QVERIFY(!refused);
        QCOMPARE(int(after.labels.size()), 1);
        QCOMPARE(after.labels.first().at, at(10, 10));
        QVERIFY(joined({after, second}, under.components.first(), lower, far, "2"));
        QVERIFY(!joined({after}, under.components.first(), "1", under.components.first(), "2"));

        // The pin has another wire: a net still, but the user's own doing.
        Sheet drawn;
        drawn.components = {part(2, 0, 0)};
        drawn.wires = {wire({at(4, 0), at(4, -6)}), wire({at(4, 0), at(10, 0)})};
        drawn.labels = {label(at(4, -3))};
        after = withWireEndAt(drawn, library, drawn.wires.first().id, true, at(4, 0), &refused);
        QVERIFY(!refused);
        QCOMPARE(int(after.wires.size()), 1);
        QVERIFY(after.labels.isEmpty());
    }

    // A wire from a pin along another wire, which runs through the part on
    // the pin's own line and so does not join it (ADD/tofix23.md
    // finding 5): made runs, the pin stays on the net, no wire lies on
    // another, and runs made again are the same.
    void aPinJoinedByADoubledEndStaysOnItsNet()
    {
        const auto at = [](Coord x, Coord y) { return Point{x * G, y * G}; };
        const Library library = partLibrary();
        const auto part = [&](Coord x, Coord y) {
            Component component;
            component.id = newObjectId();
            component.part = QStringLiteral("two");
            component.at = at(x, y);
            return component;
        };
        const auto wire = [](const QList<Point> &points) {
            Wire result;
            result.id = newObjectId();
            result.points = points;
            return result;
        };
        Sheet sheet;
        sheet.components = {part(10, 0), part(22, 0), part(18, 8)};
        sheet.wires = {wire({at(0, 0), at(20, 0)}), wire({at(12, 0), at(16, 0), at(16, 8)})};
        const auto before = pinNets(sheet, library);
        const auto pin = [](const Component &component, const char *number) {
            return qMakePair(component.id.value, QString::fromLatin1(number));
        };
        QCOMPARE(before.value(pin(sheet.components.at(0), "2")),
                 before.value(pin(sheet.components.at(1), "1")));
        const Sheet runs = withWiresAsRuns(sheet, library);
        const auto after = pinNets(runs, library);
        QCOMPARE(lostJoins(before, after), 0);
        QCOMPARE(newJoins(before, after), 0);
        for (int i = 0; i < runs.wires.size(); ++i) {
            for (int j = i + 1; j < runs.wires.size(); ++j) {
                for (int a = 1; a < runs.wires.at(i).points.size(); ++a) {
                    for (int b = 1; b < runs.wires.at(j).points.size(); ++b)
                        QVERIFY(!overlap(runs.wires.at(i).points.at(a - 1),
                                         runs.wires.at(i).points.at(a),
                                         runs.wires.at(j).points.at(b - 1),
                                         runs.wires.at(j).points.at(b)));
                }
            }
        }
        QVERIFY(withWiresAsRuns(runs, library) == runs);
    }

    // A part moved so that its free pin lands on a wire of another net:
    // netsJoined() finds that one point, naming the pin and the wire; moved
    // clear of it, nothing.
    void netsJoinedAreFound()
    {
        const Library library = partLibrary();
        Component part;
        part.id = newObjectId();
        part.part = QStringLiteral("two");
        part.rotation = 90;
        Wire own;
        own.id = newObjectId();
        own.points = {Point{0, -2 * G}, Point{0, -6 * G}};
        Wire other;
        other.id = newObjectId();
        other.points = {Point{-4 * G, 3 * G}, Point{4 * G, 3 * G}};
        Sheet sheet;
        sheet.components = {part};
        sheet.wires = {own, other};
        const Sheet onto = withWiresFollowing(sheet, movedObjects(sheet, {part.id}, Point{0, G}),
                                              {part.id}, library);
        const QList<NetsJoined> joins = netsJoined(sheet, onto, library);
        QCOMPARE(int(joins.size()), 1);
        QCOMPARE(joins.first().at, (Point{0, 3 * G}));
        const QList<NetMember> members = {joins.first().a, joins.first().b};
        QVERIFY(std::any_of(members.cbegin(), members.cend(), [&](const NetMember &m) {
            return m.id == part.id && m.number == QStringLiteral("2");
        }));
        QVERIFY(std::any_of(members.cbegin(), members.cend(),
                            [&](const NetMember &m) { return m.id == other.id; }));
        const Sheet clear = withWiresFollowing(sheet, movedObjects(sheet, {part.id}, Point{G, 0}),
                                               {part.id}, library);
        QVERIFY(netsJoined(sheet, clear, library).isEmpty());
    }

    // A text whose leader points to a pin: moved alone, its leader stays
    // on the pin; the part moved, the leader goes with the pin. Pointing to
    // nothing, the leader goes with the text.
    void leadersStayOnTheirPoint()
    {
        const Library library = partLibrary();
        Component part;
        part.id = newObjectId();
        part.part = QStringLiteral("two");
        SheetGraphic note = newSheetText(Point{5 * G, -5 * G}, QStringLiteral("-8.5V"), G);
        note.leader = Point{2 * G, 0};
        Sheet sheet;
        sheet.components = {part};
        sheet.graphics = {note};
        const auto leaderAfter = [&](const Sheet &from, const ObjectId &id, const Point &delta) {
            const Sheet moved = withWiresFollowing(from, movedObjects(from, {id}, delta), {id},
                                                   library);
            return moved.graphics.first().leader;
        };
        QCOMPARE(leaderAfter(sheet, note.id, Point{G, -G}), std::optional<Point>(Point{2 * G, 0}));
        QCOMPARE(leaderAfter(sheet, part.id, Point{0, 2 * G}),
                 std::optional<Point>(Point{2 * G, 2 * G}));
        Sheet free = sheet;
        free.graphics.first().leader = Point{8 * G, 0};
        QCOMPARE(leaderAfter(free, note.id, Point{G, -G}), std::optional<Point>(Point{9 * G, -G}));
    }

    void newJoinsAreToldFromTheUsers()
    {
        const Library library = partLibrary();
        Sheet sheet;
        Component left;
        left.id = newObjectId();
        left.part = QStringLiteral("two");
        left.at = Point{0, 0};
        Component right = left;
        right.id = newObjectId();
        right.at = Point{12 * G, 0};
        sheet.components = {left, right};
        Wire wire;
        wire.id = newObjectId();
        wire.points = {Point{2 * G, 0}, Point{2 * G, 6 * G}};
        sheet.wires = {wire};
        const auto netsBefore = pinNets(sheet, library);
        QCOMPARE(newJoins(netsBefore, netsBefore), 0);

        // The right part's left pin, at (10, 0), put on the wire at (2, 4).
        const QSet<ObjectId> ids = {right.id};
        const Sheet put = movedObjects(sheet, ids, Point{-8 * G, 4 * G});
        QVERIFY(putOnSomething(sheet, put, library, ids));
        QVERIFY(newJoins(netsBefore, pinNets(put, library)) > 0);
        QVERIFY(!putOnSomething(sheet, movedObjects(sheet, ids, Point{0, 4 * G}), library, ids));

        // A wire drawn by hand through the right part's left pin: a join
        // nothing the user moved made.
        Sheet shorted = sheet;
        Wire through;
        through.id = newObjectId();
        through.points = {Point{2 * G, 6 * G}, Point{10 * G, 6 * G}, Point{10 * G, -2 * G}};
        shorted.wires.append(through);
        QVERIFY(newJoins(netsBefore, pinNets(shorted, library)) > 0);
        QVERIFY(segmentPutOnSomething(sheet, library, wire.points, wire.id, 0, Point{8 * G, 0}));
        QVERIFY(!segmentPutOnSomething(sheet, library, wire.points, wire.id, 0, Point{4 * G, 0}));
    }

    // One case the edits above found, in half pin steps: a wire from the
    // left pin of a part at (0, 60) up and right to the upper pin of an
    // upright part at (48, 12), on to the lower pin of an upright part at
    // (48, 0) and on down to (10, 26). The first part goes by (-8, 2) on the
    // grid: the wire is cut at the pin it leaves, each part follows the pin,
    // and no join is lost or made.
    void aWireCutAtAMovedPinStaysJoinedOnTheGrid()
    {
        const Library library = partLibrary();
        const Coord u = G / 2;
        const auto at = [u](Coord x, Coord y) { return Point{x * u, y * u}; };
        const auto part = [&](Coord x, Coord y, int rotation) {
            Component component;
            component.id = newObjectId();
            component.part = QStringLiteral("two");
            component.at = at(x, y);
            component.rotation = rotation;
            return component;
        };
        Sheet sheet;
        sheet.components = {part(48, 12, 90), part(36, 12, 0), part(0, 60, 0), part(48, 0, 90)};
        Wire wire;
        wire.id = newObjectId();
        wire.points = {at(-4, 60), at(-4, 8), at(48, 8), at(48, 4), at(10, 4), at(10, 26)};
        sheet.wires = {wire};
        const QSet<ObjectId> moved = {sheet.components.first().id};
        const auto netsBefore = pinNets(sheet, library);
        const Sheet after = withWiresFollowing(sheet, movedObjects(sheet, moved, at(-8, 2)),
                                               moved, library);
        QCOMPARE(lostJoins(netsBefore, pinNets(after, library)), 0);
        QCOMPARE(newJoins(netsBefore, pinNets(after, library)), 0);
        QVERIFY(keepsTheShapeRules(after));
    }
};

QTEST_APPLESS_MAIN(TestWiringFuzz)
#include "test_wiringfuzz.moc"
