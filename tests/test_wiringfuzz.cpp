#include "sheetedit.h"
#include "wiring.h"

#include <QRandomGenerator>
#include <QtTest>

#include <algorithm>
#include <cstdlib>

using namespace ppcb;

// Random sheets of two-pin parts and wires, each moved, turned and dragged
// by a segment at random under both ways of laying wires: every wire keeps
// the shape rules, pins joined before stay joined, and no pins of two nets
// are joined but by where the user put what he moved.

namespace {

const Coord G = PIN_GRID;

// A part "two" with pins two pin steps left and right of its origin.
Library twoPinLibrary()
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

// A sheet worth checking: no two segments along each other, no closed
// wire, no wire along the line of a pin.
bool isPlain(const Sheet &sheet, const Library &library)
{
    QList<QPair<Point, Point>> segments;
    for (const Wire &wire : sheet.wires) {
        if (wire.points.size() < 2 || wire.points.first() == wire.points.last())
            return false;
        for (int i = 1; i < wire.points.size(); ++i)
            segments.append({wire.points.at(i - 1), wire.points.at(i)});
    }
    for (const SheetPin &pin : sheetPins(sheet, library)) {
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
// them: pins on one point, a pin anywhere on a wire, a wire end on a wire.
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
            if (isOnWire(wire, pins.at(i).at))
                join(wireBase + w, i);
        }
        for (int v = 0; v < sheet.wires.size(); ++v) {
            const Wire &other = sheet.wires.at(v);
            if (v != w && !wire.points.isEmpty()
                && (isOnWire(other, wire.points.first()) || isOnWire(other, wire.points.last())))
                join(wireBase + w, wireBase + v);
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

// True when 'point' lies on a pin of 'sheet' not of 'owner', or on one of
// its wires: what a moved pin put there joins.
bool onPinOrWire(const Sheet &sheet, const Library &library, const Point &point,
                 const ObjectId &owner)
{
    for (const SheetPin &pin : sheetPins(sheet, library)) {
        if (pin.owner != owner && pin.at == point)
            return true;
    }
    return std::any_of(sheet.wires.cbegin(), sheet.wires.cend(),
                       [&point](const Wire &wire) { return isOnWire(wire, point); });
}

// True when the component 'owner', as it is in 'edited', has a pin on a pin
// or a wire of 'before' (onPinOrWire()): joins it makes there are the
// user's.
bool pinsPutOnSomething(const Sheet &before, const Sheet &edited, const Library &library,
                        const ObjectId &owner)
{
    for (const SheetPin &pin : sheetPins(edited, library)) {
        if (pin.owner == owner && onPinOrWire(before, library, pin.at, owner))
            return true;
    }
    return false;
}

// True when the segment 'index' of 'wire', moved by 'delta' across itself
// as withSegmentMoved() moves it, comes onto a pin or the end of another
// wire of 'sheet', or its ends onto another wire: joins it makes there are
// the user's.
bool segmentPutOnSomething(const Sheet &sheet, const Library &library, const Wire &wire,
                           int index, const Point &delta)
{
    const Point a = wire.points.at(index);
    const Point b = wire.points.at(index + 1);
    const Point across = a.y == b.y ? Point{0, delta.y} : a.x == b.x ? Point{delta.x, 0} : delta;
    const QList<Point> moved = {a + across, b + across};
    for (const SheetPin &pin : sheetPins(sheet, library)) {
        if (isOnWire(moved, pin.at))
            return true;
    }
    for (const Wire &other : sheet.wires) {
        if (other.id == wire.id || other.points.size() < 2)
            continue;
        if (isOnWire(moved, other.points.first()) || isOnWire(moved, other.points.last())
            || isOnWire(other, moved.first()) || isOnWire(other, moved.last()))
            return true;
    }
    return false;
}

} // namespace

class TestWiringFuzz : public QObject
{
    Q_OBJECT

private slots:
    void randomEditsKeepJoinsAndShapes()
    {
        const Library library = twoPinLibrary();
        QRandomGenerator random(1);
        const auto between = [&random](int low, int high) {
            return int(random.bounded(low, high + 1));
        };
        int sheets = 0;
        int badShapes = 0;
        QHash<WireRouting, int> lost;
        QHash<WireRouting, int> made;
        for (int run = 0; run < 6000; ++run) {
            Sheet sheet;
            const int parts = between(2, 5);
            while (sheet.components.size() < parts) {
                Component component;
                component.id = newObjectId();
                component.part = QStringLiteral("two");
                component.at = Point{between(0, 5) * 6 * G, between(0, 5) * 6 * G};
                component.rotation = between(0, 1) * 90;
                const bool taken = std::any_of(
                    sheet.components.cbegin(), sheet.components.cend(),
                    [&component](const Component &other) { return other.at == component.at; });
                if (!taken)
                    sheet.components.append(component);
            }
            const QList<Point> pins = pinPoints(sheet, library);
            const int wires = between(1, 5);
            for (int i = 0; i < wires; ++i) {
                const Point from = pins.at(between(0, int(pins.size()) - 1));
                Point to = pins.at(between(0, int(pins.size()) - 1));
                if (between(0, 2) == 0 && !sheet.wires.isEmpty())
                    to = sheet.wires.at(between(0, int(sheet.wires.size()) - 1)).points.first();
                if (between(0, 3) == 0)
                    to = Point{between(-2, 18) * G, between(-2, 18) * G};
                Wire wire;
                wire.id = newObjectId();
                wire.points = plainWire(
                    from, wireRoute(from, to, between(0, 1) == 1, between(0, 4) == 0));
                if (wire.points.size() >= 2)
                    sheet.wires.append(wire);
            }
            sheet = withWiresMerged(sheet);
            if (sheet.wires.isEmpty() || !keepsTheShapeRules(sheet) || !isPlain(sheet, library))
                continue;
            ++sheets;
            const auto netsBefore = pinNets(sheet, library);
            const Component &part = sheet.components.at(between(0, int(parts) - 1));
            const QSet<ObjectId> ids = {part.id};
            const Point delta{between(-4, 4) * G, between(-4, 4) * G};
            const Wire &dragged = sheet.wires.at(between(0, int(sheet.wires.size()) - 1));
            const int segment = between(0, int(dragged.points.size()) - 2);
            const Point segmentDelta{between(-4, 4) * G, between(-4, 4) * G};
            // Where the user put what he moved: joins made there are his.
            const Sheet shifted = movedObjects(sheet, ids, delta);
            const Sheet turned = rotatedObjects(sheet, ids, part.at);
            const QList<bool> usersJoins = {
                pinsPutOnSomething(sheet, shifted, library, part.id),
                pinsPutOnSomething(sheet, turned, library, part.id),
                segmentPutOnSomething(sheet, library, dragged, segment, segmentDelta)};
            for (const WireRouting routing : {WireRouting::Hand, WireRouting::Grid}) {
                const QList<Sheet> edited = {
                    withWiresFollowing(sheet, shifted, ids, library, routing),
                    withWiresFollowing(sheet, turned, ids, library, routing),
                    withSegmentMoved(sheet, library, dragged.id, segment, segmentDelta, routing)};
                for (int e = 0; e < edited.size(); ++e) {
                    const Sheet &after = edited.at(e);
                    if (!keepsTheShapeRules(after))
                        ++badShapes;
                    const auto netsAfter = pinNets(after, library);
                    lost[routing] += lostJoins(netsBefore, netsAfter);
                    if (!usersJoins.at(e))
                        made[routing] += newJoins(netsBefore, netsAfter);
                }
            }
        }
        QVERIFY2(sheets > 1000, qPrintable(QString::number(sheets)));
        QCOMPARE(badShapes, 0);
        QCOMPARE(lost.value(WireRouting::Hand), 0);
        QCOMPARE(lost.value(WireRouting::Grid), 0);
        QCOMPARE(made.value(WireRouting::Hand), 0);
        QCOMPARE(made.value(WireRouting::Grid), 0);
    }

    // Cases the edits above found, in half pin steps, a segment dragged under
    // both ways of laying wires: the segment beside it, laid again, runs
    // through the other pin of a part; a wire between two points on one line
    // runs through a pin on that line; the wire to a pin a wire left ends
    // where that wire crosses another net. None joins another net.
    void draggedSegmentsJoinNoOtherNet()
    {
        const Library library = twoPinLibrary();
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
        for (const Case &item : std::as_const(cases)) {
            const auto netsBefore = pinNets(item.sheet, library);
            const Wire &dragged = item.sheet.wires.at(item.wire);
            QVERIFY(!segmentPutOnSomething(item.sheet, library, dragged, item.segment, item.delta));
            for (const WireRouting routing : {WireRouting::Hand, WireRouting::Grid}) {
                const Sheet after = withSegmentMoved(item.sheet, library, dragged.id, item.segment,
                                                     item.delta, routing);
                const auto netsAfter = pinNets(after, library);
                QVERIFY(keepsTheShapeRules(after));
                QCOMPARE(lostJoins(netsBefore, netsAfter), 0);
                QCOMPARE(newJoins(netsBefore, netsAfter), 0);
            }
        }
    }

    // A pin put on a wire of another net joins it, and that is the user's
    // join; a wire laid through a pin of another net is a join no one made.
    void newJoinsAreToldFromTheUsers()
    {
        const Library library = twoPinLibrary();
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
        QVERIFY(pinsPutOnSomething(sheet, put, library, right.id));
        QVERIFY(newJoins(netsBefore, pinNets(put, library)) > 0);
        QVERIFY(!pinsPutOnSomething(sheet, movedObjects(sheet, ids, Point{0, 4 * G}), library,
                                    right.id));

        // A wire drawn by hand through the right part's left pin: a join
        // nothing the user moved made.
        Sheet shorted = sheet;
        Wire through;
        through.id = newObjectId();
        through.points = {Point{2 * G, 6 * G}, Point{10 * G, 6 * G}, Point{10 * G, -2 * G}};
        shorted.wires.append(through);
        QVERIFY(newJoins(netsBefore, pinNets(shorted, library)) > 0);
        QVERIFY(segmentPutOnSomething(sheet, library, wire, 0, Point{8 * G, 0}));
        QVERIFY(!segmentPutOnSomething(sheet, library, wire, 0, Point{4 * G, 0}));
    }

    // One case the edits above found, in half pin steps: a wire from the
    // left pin of a part at (0, 60) up and right to the upper pin of an
    // upright part at (48, 12), on to the lower pin of an upright part at
    // (48, 0) and on down to (10, 26). The first part goes by (-8, 2) on the
    // grid: the wire is cut at the pin it leaves, its first part is led to
    // the pin, and the rest, keeping the pin left in place, is joined to it
    // where the two cross, at (10, 10).
    void aWireCutAtAMovedPinStaysJoinedOnTheGrid()
    {
        const Library library = twoPinLibrary();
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
                                               moved, library, WireRouting::Grid);
        QCOMPARE(lostJoins(netsBefore, pinNets(after, library)), 0);
        QVERIFY(junctions(after, library).contains(at(10, 10)));
    }
};

QTEST_APPLESS_MAIN(TestWiringFuzz)
#include "test_wiringfuzz.moc"
