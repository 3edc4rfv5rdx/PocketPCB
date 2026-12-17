#include "graphicedit.h"
#include "sheetedit.h"
#include "wiring.h"

#include <QtTest>

#include <cmath>
#include <cstdlib>

using namespace ppcb;

namespace {

const Coord MM = NM_PER_MM;

Point mm(Coord x, Coord y)
{
    return Point{x * MM, y * MM};
}

// A symbol with pins at (-5, 0) and (5, 0) mm, wired from the left and from the right.
Library twoPinLibrary()
{
    Symbol symbol;
    Pin left;
    left.number = QStringLiteral("1");
    left.at = mm(-5, 0);
    left.side = PinSide::Left;
    Pin right = left;
    right.number = QStringLiteral("2");
    right.side = PinSide::Right;
    right.at = mm(5, 0);
    symbol.pins = {left, right};
    Library library;
    library.symbols.insert(QStringLiteral("two"), symbol);
    Part part;
    part.symbol = QStringLiteral("two");
    library.parts.insert(QStringLiteral("two"), part);
    return library;
}

Component twoPin(const Point &at, int rotation = 0, bool mirrored = false)
{
    Component component;
    component.id = newObjectId();
    component.part = QStringLiteral("two");
    component.at = at;
    component.rotation = rotation;
    component.mirrored = mirrored;
    return component;
}

Wire wire(const QList<Point> &points)
{
    Wire result;
    result.id = newObjectId();
    result.points = points;
    return result;
}

// The grid wires are laid on: half the pin grid.
const Coord H = PIN_GRID / 2;

Point h(Coord x, Coord y)
{
    return Point{x * H, y * H};
}

// A symbol on that grid: pins at (-4, 0) and (4, 0) steps, each two steps
// long, wired from the left and from the right, and a body 4 by 2 steps.
Library gridLibrary()
{
    Symbol symbol;
    Pin left;
    left.number = QStringLiteral("1");
    left.at = h(-4, 0);
    left.length = 2 * H;
    left.side = PinSide::Left;
    Pin right = left;
    right.number = QStringLiteral("2");
    right.side = PinSide::Right;
    right.at = h(4, 0);
    symbol.pins = {left, right};
    Graphic body;
    body.kind = GraphicKind::Rect;
    body.a = h(-2, -1);
    body.b = h(2, 1);
    symbol.graphics = {body};
    Library library;
    library.symbols.insert(QStringLiteral("grid"), symbol);
    Part part;
    part.symbol = QStringLiteral("grid");
    library.parts.insert(QStringLiteral("grid"), part);
    return library;
}

Component gridPart(const Point &at)
{
    Component component = twoPin(at);
    component.part = QStringLiteral("grid");
    return component;
}

// True when a point of the grid inside the rectangle from 'a' to 'b', edges
// left out, lies on the wire 'points'.
bool passesInside(const QList<Point> &points, const Point &a, const Point &b)
{
    for (Coord x = a.x + H; x < b.x; x += H) {
        for (Coord y = a.y + H; y < b.y; y += H) {
            if (isOnWire(points, Point{x, y}))
                return true;
        }
    }
    return false;
}

// The wires 'wires', each from its lesser end (by x, then y), in order:
// the same lines give the same list, whichever way and order they were
// drawn.
QList<QList<Point>> shapesOf(const QList<QList<Point>> &wires)
{
    const auto less = [](const Point &a, const Point &b) {
        return a.x != b.x ? a.x < b.x : a.y < b.y;
    };
    QList<QList<Point>> shapes;
    for (QList<Point> points : wires) {
        if (!points.isEmpty() && less(points.last(), points.first()))
            std::reverse(points.begin(), points.end());
        shapes.append(points);
    }
    std::sort(shapes.begin(), shapes.end(), [&less](const QList<Point> &a, const QList<Point> &b) {
        return std::lexicographical_compare(a.cbegin(), a.cend(), b.cbegin(), b.cend(), less);
    });
    return shapes;
}

// The wires of 'sheet' as runs (withWiresAsRuns()), as shapesOf() gives
// them: what the sheet shows, however its wires are cut.
QList<QList<Point>> runShapes(const Sheet &sheet, const Library &library)
{
    QList<QList<Point>> wires;
    for (const Wire &w : withWiresAsRuns(sheet, library).wires)
        wires.append(w.points);
    return shapesOf(wires);
}

} // namespace

class TestWiring : public QObject
{
    Q_OBJECT

private slots:
    void aClickChoosesTheWireUpToPinsAndJoints()
    {
        // A wire from (0, 0) up to (0, -40) and left to (-10, -40); the left
        // pin of a part at (5, -20) lies on it at (0, -20), and another wire
        // ends on it at (0, -30).
        Sheet sheet;
        sheet.components = {twoPin(mm(5, -20))};
        const Wire long_ = wire({mm(0, 0), mm(0, -40), mm(-10, -40)});
        sheet.wires = {long_, wire({mm(0, -30), mm(-10, -30)})};
        const Library library = twoPinLibrary();

        // Below the pin: from the end up to the pin.
        WirePiece piece = wirePieceAt(sheet, library, long_.id, 0, QPointF(0, -5));
        QCOMPARE(piece.index, 0);
        QCOMPARE(linePoints(piece.sheet, long_.id),
                 (QList<Point>{mm(0, 0), mm(0, -20), mm(0, -40), mm(-10, -40)}));
        // Between the pin and the joint.
        piece = wirePieceAt(sheet, library, long_.id, 0, QPointF(0, -25));
        QCOMPARE(piece.index, 1);
        QCOMPARE(linePoints(piece.sheet, long_.id).mid(1, 2),
                 (QList<Point>{mm(0, -20), mm(0, -30)}));
        // Deleting it leaves the end on the pin and the wire on from the joint.
        const Sheet cut = withoutSegment(piece.sheet, long_.id, piece.index);
        QCOMPARE(linePoints(cut, long_.id), (QList<Point>{mm(0, 0), mm(0, -20)}));
        // A segment with nothing inside stays as it is.
        piece = wirePieceAt(sheet, library, long_.id, 1, QPointF(-5, -40));
        QCOMPARE(piece.index, 1);
        QCOMPARE(linePoints(piece.sheet, long_.id), long_.points);
    }

    // Shift chooses the drawn lines joined end to end or onto each other,
    // of the style of the one taken; nothing for what is no line.
    void joinedLinesAreOfOneStyle()
    {
        const auto line = [](quint64 id, Point a, Point b, LineStyle style) {
            SheetGraphic item;
            item.id = ObjectId{id};
            item.graphic = lineBetween(a, b);
            item.style = style;
            return item;
        };
        const Coord mm = NM_PER_MM;
        Sheet sheet;
        sheet.graphics = {line(1, {0, 0}, {10 * mm, 0}, LineStyle::DashDot),
                          line(2, {10 * mm, 0}, {10 * mm, 10 * mm}, LineStyle::DashDot),
                          // Onto the middle of the first.
                          line(3, {5 * mm, 0}, {5 * mm, -5 * mm}, LineStyle::DashDot),
                          // Joined, but solid.
                          line(4, {0, 0}, {0, 10 * mm}, LineStyle::Solid),
                          // Of the style, apart.
                          line(5, {20 * mm, 0}, {30 * mm, 0}, LineStyle::DashDot)};
        QCOMPARE(joinedLines(sheet, ObjectId{2}),
                 QSet<ObjectId>({ObjectId{1}, ObjectId{2}, ObjectId{3}}));
        QCOMPARE(joinedLines(sheet, ObjectId{4}), QSet<ObjectId>({ObjectId{4}}));
        QVERIFY(joinedLines(sheet, ObjectId{99}).isEmpty());
        SheetGraphic text;
        text.id = ObjectId{6};
        text.graphic.kind = GraphicKind::Text;
        sheet.graphics.append(text);
        QVERIFY(joinedLines(sheet, ObjectId{6}).isEmpty());
    }

    // A drawn line dragged takes the ends of the lines of its style on it
    // along; the far ends, and lines of another style, stay.
    void linesFollowALineMoved()
    {
        const Coord mm = NM_PER_MM;
        const auto line = [](quint64 id, Point a, Point b, LineStyle style) {
            SheetGraphic item;
            item.id = ObjectId{id};
            item.graphic = lineBetween(a, b);
            item.style = style;
            return item;
        };
        Sheet before;
        before.graphics = {line(1, {0, 0}, {10 * mm, 0}, LineStyle::Dashed),
                           line(2, {10 * mm, 0}, {10 * mm, 10 * mm}, LineStyle::Dashed),
                           line(3, {5 * mm, 0}, {5 * mm, 5 * mm}, LineStyle::Dashed),
                           line(4, {0, 0}, {0, 10 * mm}, LineStyle::Solid)};
        const Point delta{0, -2 * mm};
        const Sheet moved = movedObjects(before, {ObjectId{1}}, delta);
        const Sheet followed = withLinesFollowing(before, moved, {ObjectId{1}});
        QCOMPARE(followed.graphics.at(0).graphic.a, (Point{0, -2 * mm}));
        QCOMPARE(followed.graphics.at(1).graphic.a, (Point{10 * mm, -2 * mm}));
        QCOMPARE(followed.graphics.at(1).graphic.b, (Point{10 * mm, 10 * mm}));
        QCOMPARE(followed.graphics.at(2).graphic.a, (Point{5 * mm, -2 * mm}));
        QCOMPARE(followed.graphics.at(3).graphic.a, Point());
        QVERIFY(withLinesFollowing(before, before, {}) == before);
    }

    void pinsAreWhereTheComponentPutsThem()
    {
        const Point p = mm(3, 1);
        QCOMPARE(componentPoint(twoPin(mm(10, 10)), p), mm(13, 11));
        // A quarter turn clockwise on screen: right goes down.
        QCOMPARE(componentPoint(twoPin(mm(10, 10), 90), p), mm(9, 13));
        QCOMPARE(componentPoint(twoPin(mm(10, 10), 180), p), mm(7, 9));
        QCOMPARE(componentPoint(twoPin(mm(10, 10), 270), p), mm(11, 7));
        // Mirrored first, then turned.
        QCOMPARE(componentPoint(twoPin(mm(10, 10), 0, true), p), mm(7, 11));
        QCOMPARE(componentPoint(twoPin(mm(10, 10), 90, true), p), mm(9, 7));

        Sheet sheet;
        sheet.components = {twoPin(mm(10, 10), 90)};
        Component missing = twoPin(mm(50, 50));
        missing.part = QStringLiteral("absent");
        sheet.components.append(missing);
        QCOMPARE(pinPoints(sheet, twoPinLibrary()), QList<Point>({mm(10, 5), mm(10, 15)}));
    }

    // A power symbol is a pin of its own: wires end on its point, keep off
    // its pin's line and follow it when it goes.
    void powerSymbolsArePins()
    {
        Library library = twoPinLibrary();
        // A bar on a stem: the pin is wired from below, its line goes up.
        Symbol bar;
        Pin stem;
        stem.number = QStringLiteral("1");
        stem.side = PinSide::Down;
        stem.length = 2540000;
        bar.pins = {stem};
        bar.power = QStringLiteral("+5V");
        library.symbols.insert(QStringLiteral("bar"), bar);

        PowerSymbol power;
        power.id = newObjectId();
        power.at = mm(20, 0);
        power.name = QStringLiteral("+5V");
        power.symbol = QStringLiteral("bar");
        Sheet sheet;
        sheet.components = {twoPin(mm(0, 0))};
        sheet.powerSymbols = {power};
        sheet.wires = {wire({mm(5, 0), mm(20, 0)})};

        QList<SheetPin> pins = sheetPins(sheet, library);
        QCOMPARE(pins.size(), 3);
        QCOMPARE(pins.last().owner, power.id);
        QCOMPARE(pins.last().at, mm(20, 0));
        QCOMPARE(pins.last().bodyEnd, mm(20, 0) - Point({0, stem.length}));
        // Turned, the line turns with it.
        Sheet turned = sheet;
        turned.powerSymbols[0].rotation = 90;
        QCOMPARE(sheetPins(turned, library).last().bodyEnd, mm(20, 0) + Point({stem.length, 0}));
        // Without its symbol it still holds wires, with no line to keep off.
        Sheet lacking = sheet;
        lacking.powerSymbols[0].symbol = QStringLiteral("absent");
        pins = sheetPins(lacking, library);
        QCOMPARE(pins.last().at, mm(20, 0));
        QCOMPARE(pins.last().bodyEnd, mm(20, 0));

        QVERIFY(isConnectionPoint(sheet, library, mm(20, 0)));
        // A second wire on the symbol's point makes a dot with the first.
        Sheet joined = sheet;
        joined.wires.append(wire({mm(20, 0), mm(20, 10)}));
        QCOMPARE(junctions(joined, library), QList<Point>({mm(20, 0)}));

        // Moved, the symbol takes the wire end along.
        const QSet<ObjectId> symbol = {sheet.powerSymbols.first().id};
        Sheet moved = withWiresFollowing(sheet, movedObjects(sheet, symbol, mm(3, 0)), symbol,
                                         library);
        QCOMPARE(moved.wires.first().points, QList<Point>({mm(5, 0), mm(23, 0)}));

        // The wire moved alone keeps its end on the symbol left in place.
        const QSet<ObjectId> line = {sheet.wires.first().id};
        moved = withWiresFollowing(sheet, movedObjects(sheet, line, mm(0, 5)), line, library);
        QCOMPARE(moved.wires.first().points.first(), mm(5, 0));
        QCOMPARE(moved.wires.first().points.last(), mm(20, 0));
    }

    // Labels left in place go with the pin or the wire they lie on.
    void labelsGoWithWhatTheyLieOn()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        // A part at the origin with a wire from its left pin, a free wire,
        // and labels on the pin, on each wire and on nothing.
        sheet.components = {twoPin(mm(0, 0))};
        sheet.wires = {wire({mm(-20, 0), mm(-5, 0)}), wire({mm(0, 30), mm(10, 30)})};
        const auto label = [](const Point &at) {
            Label result;
            result.id = newObjectId();
            result.at = at;
            result.text = QStringLiteral("N");
            return result;
        };
        sheet.labels = {label(mm(5, 0)), label(mm(-10, 0)), label(mm(5, 30)), label(mm(50, 50))};
        // A no-connect mark on the free pin too, and one on nothing.
        NoConnect mark;
        mark.id = newObjectId();
        mark.at = mm(5, 0);
        NoConnect stray = mark;
        stray.id = newObjectId();
        stray.at = mm(40, 40);
        sheet.noConnects = {mark, stray};
        const QSet<ObjectId> part = {sheet.components.first().id};

        // The part goes along its wire: the label on its pin goes too, the
        // one on the wire stays as far from the wire's far end.
        Sheet moved = withWiresFollowing(sheet, movedObjects(sheet, part, mm(3, 0)), part, library);
        QCOMPARE(moved.labels.at(0).at, mm(8, 0));
        QCOMPARE(moved.labels.at(1).at, mm(-10, 0));
        QCOMPARE(moved.labels.at(3).at, mm(50, 50));
        QCOMPARE(moved.noConnects.at(0).at, mm(8, 0));
        QCOMPARE(moved.noConnects.at(1).at, mm(40, 40));
        QCOMPARE(partPinPoints(sheet, library), QList<Point>({mm(-5, 0), mm(5, 0)}));
        // Across: the wire steps over, and the label stays on it.
        moved = withWiresFollowing(sheet, movedObjects(sheet, part, mm(0, 5)), part, library);
        QCOMPARE(moved.labels.at(0).at, mm(5, 5));
        QVERIFY(isOnWire(moved.wires.first(), moved.labels.at(1).at));

        // The free wire moved: its label comes along.
        const QSet<ObjectId> free = {sheet.wires.at(1).id};
        moved = withWiresFollowing(sheet, movedObjects(sheet, free, mm(2, 3)), free, library);
        QCOMPARE(moved.labels.at(2).at, mm(7, 33));
        // A label moved with it is not moved twice.
        const QSet<ObjectId> both = {sheet.wires.at(1).id, sheet.labels.at(2).id};
        moved = withWiresFollowing(sheet, movedObjects(sheet, both, mm(2, 3)), both, library);
        QCOMPARE(moved.labels.at(2).at, mm(7, 33));

        // Its segment dragged down, and its end dragged further.
        moved = withSegmentMoved(sheet, library, sheet.wires.at(1).id, 0, mm(0, 4));
        QCOMPARE(moved.labels.at(2).at, mm(5, 34));
        moved = withWireEndAt(sheet, library, sheet.wires.at(1).id, true, mm(20, 30));
        QCOMPARE(moved.labels.at(2).at, mm(5, 30));
    }

    void wiresEndOnBuses()
    {
        Sheet sheet;
        Bus bus;
        bus.points = {mm(0, 0), mm(20, 0), mm(20, 20)};
        sheet.buses = {bus};
        QVERIFY(isOnBus(sheet, mm(10, 0)));
        QVERIFY(isOnBus(sheet, mm(20, 15)));
        QVERIFY(!isOnBus(sheet, mm(10, 1)));
        // A bus is no connection point: only its labels join anything.
        QVERIFY(!isConnectionPoint(sheet, Library(), mm(10, 0)));

        // Entering it: the last step turns into a slant to the right of an
        // upright wire, down from a level one, the other way at its end.
        const Coord step = MM;
        QCOMPARE(withBusEntry({mm(10, 10), mm(10, 0)}, sheet, step),
                 QList<Point>({mm(10, 10), mm(10, 1), mm(11, 0)}));
        QCOMPARE(withBusEntry({mm(10, -10), mm(10, 0)}, sheet, step),
                 QList<Point>({mm(10, -10), mm(10, -1), mm(11, 0)}));
        QCOMPARE(withBusEntry({mm(30, 5), mm(20, 5)}, sheet, step),
                 QList<Point>({mm(30, 5), mm(21, 5), mm(20, 6)}));
        QCOMPARE(withBusEntry({mm(30, 20), mm(20, 20)}, sheet, step),
                 QList<Point>({mm(30, 20), mm(21, 20), mm(20, 19)}));
        QCOMPARE(withBusEntry({mm(5, 5), mm(5, 2), mm(8, 2), mm(8, 0)}, sheet, step),
                 QList<Point>({mm(5, 5), mm(5, 2), mm(8, 2), mm(8, 1), mm(9, 0)}));
        // On the line of the bus into its end: a step aside, then a slant.
        QCOMPARE(withBusEntry({mm(-10, 0), mm(0, 0)}, sheet, step),
                 QList<Point>({mm(-10, 0), mm(-10, 1), mm(-1, 1), mm(0, 0)}));
        QCOMPARE(withBusEntry({mm(-10, 5), mm(-10, 0), mm(0, 0)}, sheet, step),
                 QList<Point>({mm(-10, 5), mm(-10, 1), mm(-1, 1), mm(0, 0)}));
        QCOMPARE(withBusEntry({mm(20, 30), mm(20, 20)}, sheet, step),
                 QList<Point>({mm(20, 30), mm(21, 30), mm(21, 21), mm(20, 20)}));
        // Into its corner on the line of one segment: across the other one.
        QCOMPARE(withBusEntry({mm(30, 0), mm(20, 0)}, sheet, step),
                 QList<Point>({mm(30, 0), mm(21, 0), mm(20, 1)}));
        // Left as they are: along the bus, slanted already, too short, off it.
        for (const QList<Point> &points :
             {QList<Point>({mm(-5, 0), mm(5, 0)}), QList<Point>({mm(5, 5), mm(10, 0)}),
              QList<Point>({Point{10 * MM, MM / 2}, mm(10, 0)}),
              QList<Point>({mm(10, 10), mm(10, 1)})}) {
            QCOMPARE(withBusEntry(points, sheet, step), points);
        }
    }

    // A wire begun on a bus leaves it at 45 degrees too; an end that joins a
    // pin or a wire there is left as it is.
    void wiresBegunOnBusesLeaveThemSlanted()
    {
        Sheet sheet;
        Bus bus;
        bus.points = {mm(0, 0), mm(20, 0)};
        sheet.buses = {bus};
        const Library library;
        QCOMPARE(withBusEntries({mm(10, 0), mm(10, 10)}, sheet, library, MM),
                 QList<Point>({mm(11, 0), mm(10, 1), mm(10, 10)}));
        QCOMPARE(withBusEntries({mm(5, 0), mm(5, 10), mm(15, 10), mm(15, 0)}, sheet, library, MM),
                 QList<Point>({mm(6, 0), mm(5, 1), mm(5, 10), mm(15, 10), mm(15, 1), mm(16, 0)}));
        sheet.wires = {wire({mm(10, 0), mm(10, -10)})};
        QCOMPARE(withBusEntries({mm(10, 0), mm(10, 10)}, sheet, library, MM),
                 QList<Point>({mm(10, 0), mm(10, 10)}));
    }

    // A bus is dragged by its segments, its ends or whole, as a wire is,
    // and the wires that enter it go along, entering it at 45 degrees.
    void busesAreDraggedWithTheirEntries()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        Bus bus;
        bus.id = newObjectId();
        bus.points = {mm(0, 0), mm(20, 0)};
        bus.name = QStringLiteral("BUS1");
        sheet.buses = {bus};
        sheet.wires = {wire({mm(10, 10), mm(10, 1), mm(11, 0)})};
        const auto entersBusAt = [](const Sheet &s, Coord y) {
            const Wire &entry = s.wires.first();
            const Point way = entry.points.last() - entry.points.at(entry.points.size() - 2);
            return entry.points.first() == mm(10, 10) && entry.points.last().y == y
                   && isOnBus(s, entry.points.last()) && way.x != 0
                   && std::llabs(way.x) == std::llabs(way.y);
        };

        // Its segment up: the bus goes, the wire's end with it.
        Sheet moved = withBusSegmentMoved(sheet, library, bus.id, 0, mm(0, -5));
        QCOMPARE(moved.buses.first().points, QList<Point>({mm(0, -5), mm(20, -5)}));
        QCOMPARE(moved.buses.first().name, bus.name);
        QVERIFY(moved.wires.size() == 1 && moved.buses.size() == 1);
        QVERIFY(entersBusAt(moved, -5 * MM));

        // Its end further: the wire stays as it is.
        moved = withBusEndAt(sheet, library, bus.id, true, mm(30, 0));
        QCOMPARE(moved.buses.first().points, QList<Point>({mm(0, 0), mm(30, 0)}));
        QCOMPARE(moved.wires.first().points, sheet.wires.first().points);

        // The whole bus up: the same as its segment.
        const QSet<ObjectId> whole = {bus.id};
        moved = withWiresFollowing(sheet, movedObjects(sheet, whole, mm(0, -5)), whole, library);
        QCOMPARE(moved.buses.first().points, QList<Point>({mm(0, -5), mm(20, -5)}));
        QVERIFY(entersBusAt(moved, -5 * MM));
    }

    // A wire entering a bus slides along it: its slanted entry dragged goes
    // only along the bus, staying on it at 45 degrees; dragged by a segment
    // further back, the end on the bus slides with it, not stepping aside.
    void wiresSlideAlongTheBusTheyEnter()
    {
        const Library library;
        Sheet sheet;
        Bus bus;
        bus.id = newObjectId();
        bus.points = {mm(0, 0), mm(40, 0)};
        sheet.buses = {bus};
        sheet.wires = {wire({mm(10, -10), mm(10, -1), mm(11, 0)})};
        bool refused = true;
        const Sheet entry =
            withSegmentMoved(sheet, library, sheet.wires.first().id, 1, mm(-5, 3), &refused);
        QVERIFY(!refused);
        QCOMPARE(entry.wires.size(), 1);
        const QList<Point> &p = entry.wires.first().points;
        QCOMPARE(p.first(), mm(10, -10));
        QCOMPARE(p.last(), mm(6, 0));
        QCOMPARE(p.at(p.size() - 2), mm(5, -1));

        Sheet square = sheet;
        square.wires = {wire({mm(0, -10), mm(10, -10), mm(12, -8), mm(12, 0)})};
        const Sheet slid =
            withSegmentMoved(square, library, square.wires.first().id, 1, mm(-2, 0), &refused);
        QVERIFY(!refused);
        QCOMPARE(slid.wires.size(), 1);
        QCOMPARE(slid.wires.first().points,
                 QList<Point>({mm(0, -10), mm(8, -10), mm(10, -8), mm(10, 0)}));
    }

    // A bus made shorter stops at the last wire or branch that enters it,
    // which stays where it is, instead of leaving it hanging.
    void aBusShortenedStopsAtItsLastEntry()
    {
        const Library library;
        const auto bus = [](const QList<Point> &points) {
            Bus result;
            result.id = newObjectId();
            result.points = points;
            result.name = QStringLiteral("BUS1");
            return result;
        };
        Sheet sheet;
        sheet.buses = {bus({mm(0, 0), mm(40, 0)}), bus({mm(15, 0), mm(15, 20)})};
        sheet.wires = {wire({mm(10, -10), mm(10, -1), mm(11, 0)}),
                       wire({mm(29, -10), mm(29, -1), mm(30, 0)})};
        const ObjectId main = sheet.buses.first().id;
        bool refused = true;
        // Short of the entry it goes as far as it is drawn.
        Sheet moved = withBusEndAt(sheet, library, main, true, mm(35, 0), &refused);
        QVERIFY(!refused);
        QCOMPARE(moved.buses.first().points, QList<Point>({mm(0, 0), mm(35, 0)}));
        // Past it, it stops there; from the other end too.
        moved = withBusEndAt(sheet, library, main, true, mm(20, 0), &refused);
        QVERIFY(!refused);
        QCOMPARE(moved.buses.first().points, QList<Point>({mm(0, 0), mm(30, 0)}));
        QCOMPARE(moved.wires, sheet.wires);
        moved = withBusEndAt(sheet, library, main, false, mm(38, 0), &refused);
        QVERIFY(!refused);
        QCOMPARE(moved.buses.first().points, QList<Point>({mm(11, 0), mm(40, 0)}));
        // A branch holds it as a wire does.
        Sheet branched = sheet;
        branched.wires.clear();
        moved = withBusEndAt(branched, library, main, true, mm(5, 0), &refused);
        QVERIFY(!refused);
        QCOMPARE(moved.buses.first().points, QList<Point>({mm(0, 0), mm(15, 0)}));
        QCOMPARE(moved.buses.at(1).points, branched.buses.at(1).points);

        // The end of a cornered bus drawn aside: the segment the wire enters
        // stays, and a leg leads on.
        Sheet cornered;
        cornered.buses = {bus({mm(20, 0), mm(0, 0), mm(0, 20)})};
        cornered.wires = {wire({mm(-10, 11), mm(-1, 11), mm(0, 12)})};
        moved = withBusEndAt(cornered, library, cornered.buses.first().id, true, mm(5, 8),
                             &refused);
        QVERIFY(!refused);
        QCOMPARE(moved.buses.first().points,
                 QList<Point>({mm(20, 0), mm(0, 0), mm(0, 12), mm(5, 12)}));
        QCOMPARE(moved.wires, cornered.wires);

        // A segment moved shortens the one beside it as far as the entry.
        cornered.buses = {bus({mm(0, 0), mm(0, 20), mm(20, 20)})};
        moved = withBusSegmentMoved(cornered, library, cornered.buses.first().id, 1, mm(0, -15),
                                    &refused);
        QVERIFY(!refused);
        QCOMPARE(moved.buses.first().points, QList<Point>({mm(0, 0), mm(0, 12), mm(20, 12)}));
        QCOMPARE(moved.wires, cornered.wires);
    }

    // A bus drawn on to another is its branch: they are joined, a dot of the
    // bus colour marks the T, and the branch goes with the bus it branches
    // off.
    void busesBranchOffBuses()
    {
        const Library library;
        Sheet sheet;
        const auto bus = [](const QList<Point> &points) {
            Bus result;
            result.id = newObjectId();
            result.points = points;
            result.name = QStringLiteral("D[0..7]");
            return result;
        };
        sheet.buses = {bus({mm(0, 0), mm(40, 0)}), bus({mm(20, 0), mm(20, 20)}),
                       bus({mm(0, 30), mm(40, 30)})};
        const ObjectId main = sheet.buses.at(0).id;
        const ObjectId branch = sheet.buses.at(1).id;
        QCOMPARE(joinedBuses(sheet, main), QSet<ObjectId>({main, branch}));
        QCOMPARE(busJunctions(sheet), QList<Point>({mm(20, 0)}));

        // The bus goes up: the branch's end goes with it.
        Sheet moved = withBusSegmentMoved(sheet, library, main, 0, mm(0, -5));
        QCOMPARE(moved.buses.size(), 3);
        QCOMPARE(moved.buses.at(0).points, QList<Point>({mm(0, -5), mm(40, -5)}));
        QCOMPARE(moved.buses.at(1).points.first(), mm(20, -5));
        QCOMPARE(moved.buses.at(1).points.last(), mm(20, 20));
        QCOMPARE(moved.buses.at(1).name, sheet.buses.at(1).name);
        const QSet<ObjectId> whole = {main};
        moved = withWiresFollowing(sheet, movedObjects(sheet, whole, mm(0, -5)), whole, library);
        QCOMPARE(moved.buses.at(0).points, QList<Point>({mm(0, -5), mm(40, -5)}));
        QCOMPARE(moved.buses.at(1).points.first(), mm(20, -5));
    }

    // The end of a wire that enters a bus stays on it, sliding along it with
    // the wire, and the entry stays at 45 degrees however the wire is laid
    // again.
    void busesHoldTheirEntries()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        sheet.components = {twoPin(mm(0, 0))};
        Bus bus;
        bus.id = newObjectId();
        bus.points = {mm(-20, -10), mm(20, -10)};
        bus.name = QStringLiteral("BUS1");
        sheet.buses = {bus};
        // From the right pin up, into the bus over the last millimetre.
        sheet.wires = {wire({mm(5, 0), mm(5, -9), mm(6, -10)})};
        const auto entersSlanted = [](const Wire &w) {
            const Point way = w.points.last() - w.points.at(w.points.size() - 2);
            return way.x != 0 && std::llabs(way.x) == std::llabs(way.y);
        };

        // The part goes along the bus: the wire goes whole with its pin, its
        // entry sliding along the bus.
        const QSet<ObjectId> part = {sheet.components.first().id};
        Sheet moved = withWiresFollowing(sheet, movedObjects(sheet, part, mm(3, 0)), part, library);
        QCOMPARE(moved.wires.first().points.first(), mm(8, 0));
        QCOMPARE(moved.wires.first().points.last(), mm(9, -10));
        QVERIFY(entersSlanted(moved.wires.first()));

        // Its upright segment goes sideways: the pin end stays, and the wire
        // enters the bus where it now comes to it, not along it.
        moved = withSegmentMoved(sheet, library, sheet.wires.first().id, 0, mm(2, 0));
        QCOMPARE(moved.wires.first().points,
                 QList<Point>({mm(5, 0), mm(7, 0), mm(7, -9), mm(8, -10)}));

        // The wire itself goes along the bus: its end on the pin is led back,
        // and its entry slides along the bus with it.
        const QSet<ObjectId> line = {sheet.wires.first().id};
        moved = withWiresFollowing(sheet, movedObjects(sheet, line, mm(2, 0)), line, library);
        QCOMPARE(moved.wires.first().points,
                 QList<Point>({mm(5, 0), mm(7, 0), mm(7, -9), mm(8, -10)}));
    }

    // A segment of one net dragged onto a wire of another (as in a drawing
    // where a riser was moved onto the line of the next wire): it would
    // join the two nets, so the drag is not done.
    void aSegmentDroppedOnAnotherNetIsNotMoved()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        sheet.components = {twoPin(mm(0, 0)), twoPin(mm(0, 20))};
        sheet.wires = {wire({mm(5, 0), mm(30, 0)}),
                       wire({mm(5, 20), mm(10, 20), mm(10, 10), mm(30, 10), mm(30, 30)})};
        bool refused = false;
        const Sheet moved =
            withSegmentMoved(sheet, library, sheet.wires.at(1).id, 2, mm(0, -10),
                             &refused);
        QVERIFY(refused);
        QCOMPARE(moved.wires, sheet.wires);
        // Short of the other wire it goes, the wire on both sides following.
        const Sheet near =
            withSegmentMoved(sheet, library, sheet.wires.at(1).id, 2, mm(0, -5),
                             &refused);
        QVERIFY(!refused);
        QCOMPARE(near.wires.at(0).points, sheet.wires.at(0).points);
        QCOMPARE(runShapes(near, library),
                 QList<QList<Point>>({{mm(5, 0), mm(30, 0)},
                                      {mm(5, 20), mm(10, 20), mm(10, 5), mm(30, 5), mm(30, 30)}}));
    }

    // A part put down onto a wire it was apart from, its body over the wire
    // and its pins along it: the wire is laid round it, between its ends.
    void aWireAPartIsPutOntoGoesRoundIt()
    {
        const Library library = gridLibrary();
        Sheet sheet;
        sheet.components = {gridPart(h(0, 10))};
        sheet.wires = {wire({h(-20, 0), h(20, 0)})};
        const QSet<ObjectId> part = {sheet.components.first().id};
        bool refused = true;
        const Sheet moved = withWiresFollowing(sheet, movedObjects(sheet, part, h(0, -10)), part,
                                               library, &refused);
        QVERIFY(!refused);
        QCOMPARE(moved.wires.size(), 1);
        const QList<Point> &round = moved.wires.first().points;
        QCOMPARE(round.first(), h(-20, 0));
        QCOMPARE(round.last(), h(20, 0));
        QVERIFY(!passesInside(round, h(-2, -1), h(2, 1)));
        for (Coord x = -4; x <= 4; ++x)
            QVERIFY(!isOnWire(round, h(x, 0)));
    }

    // Wire pads, a ring round a pin of no length, one above another. The
    // last segment of a wire into the upper one is dragged down past the
    // lower one: the wire before it follows the corner, the segment's end
    // goes back round the lower pad into the upper one, and no stub is left
    // where the corner was.
    void aSegmentIntoAWirePadGoesRoundTheNextOne()
    {
        Symbol symbol;
        Pin pin;
        pin.number = QStringLiteral("1");
        pin.side = PinSide::Left;
        symbol.pins = {pin};
        Graphic ring;
        ring.kind = GraphicKind::Rect;
        ring.a = Point{-1016000, -1016000};
        ring.b = Point{1016000, 1016000};
        symbol.graphics = {ring};
        Library library;
        library.symbols.insert(QStringLiteral("pad"), symbol);
        Part part;
        part.symbol = QStringLiteral("pad");
        library.parts.insert(QStringLiteral("pad"), part);
        Component upper = twoPin(h(0, 0));
        upper.part = QStringLiteral("pad");
        Component lower = twoPin(h(0, 2));
        lower.part = QStringLiteral("pad");
        Sheet sheet;
        sheet.components = {upper, lower};
        sheet.wires = {wire({h(-58, 2), h(-34, 2), h(-34, 0), h(0, 0)})};
        bool refused = true;
        const Sheet moved =
            withSegmentMoved(sheet, library, sheet.wires.first().id, 2, h(0, 4), &refused);
        QVERIFY(!refused);
        QVERIFY(std::any_of(moved.wires.cbegin(), moved.wires.cend(), [](const Wire &w) {
            return w.points.first() == h(0, 0) || w.points.last() == h(0, 0);
        }));
        for (const Wire &w : moved.wires) {
            QVERIFY(!isOnWire(w, h(-34, 1)));
            QVERIFY(!isOnWire(w, h(0, 2)));
        }
    }

    // A wire ending on a corner of the segment moved goes on to where the
    // corner went, though another wire of its net lies nearer: it does not
    // jump across to that one.
    void aWireOnTheMovedCornerFollowsIt()
    {
        const Library library;
        Sheet sheet;
        sheet.wires = {wire({h(0, 2), h(0, 0), h(26, 0), h(26, 2), h(40, 2), h(40, 22)}),
                       wire({h(26, 16), h(26, 2)})};
        const ObjectId branch = sheet.wires.at(1).id;
        const Sheet moved =
            withSegmentMoved(sheet, library, sheet.wires.first().id, 3, h(0, -2));
        QCOMPARE(moved.wires.size(), 2);
        QCOMPARE(moved.wires.first().points,
                 QList<Point>({h(0, 2), h(0, 0), h(40, 0), h(40, 22)}));
        const Wire *followed = findById(moved.wires, branch);
        QVERIFY(followed != nullptr);
        QCOMPARE(followed->points, QList<Point>({h(26, 16), h(26, 0)}));

        // Ending where the moved segment ends, where the wire goes on
        // straight, it goes along with that end, and so does the rest of
        // the wire, its corner going across with it.
        Sheet stepped;
        stepped.wires = {wire({h(0, 2), h(14, 2), h(40, 2), h(40, 22)}),
                         wire({h(14, 10), h(14, 2)})};
        const Sheet up =
            withSegmentMoved(stepped, library, stepped.wires.first().id, 0, h(0, -2));
        QCOMPARE(up.wires.size(), 2);
        QCOMPARE(up.wires.first().points, QList<Point>({h(0, 0), h(40, 0), h(40, 22)}));
        QCOMPARE(up.wires.at(1).points, QList<Point>({h(14, 10), h(14, 0)}));
    }

    // A segment carries a wire whose both ends lie on it, whole; a wire
    // ending on the middle of that one goes along and stays joined, one only
    // crossing it does not become joined.
    void wiresOnACarriedWireStayJoined()
    {
        const Library library;
        Sheet sheet;
        sheet.wires = {wire({mm(0, 0), mm(20, 0)}),
                       wire({mm(5, 0), mm(5, 10), mm(15, 10), mm(15, 0)}),
                       wire({mm(10, 10), mm(10, 20)})};
        const ObjectId carried = sheet.wires.at(1).id;
        const ObjectId onIt = sheet.wires.at(2).id;
        QVERIFY(joinedWires(sheet, onIt).contains(carried));
        const Sheet moved =
            withSegmentMoved(sheet, library, sheet.wires.first().id, 0, mm(0, 15));
        const Wire *was = findById(moved.wires, carried);
        QVERIFY(was != nullptr);
        QCOMPARE(was->points, QList<Point>({mm(5, 15), mm(5, 25), mm(15, 25), mm(15, 15)}));
        QVERIFY(joinedWires(moved, onIt).contains(carried));

        // Crossing it, not ending on it: nothing joins them.
        Sheet crossing = sheet;
        crossing.wires[2].points = {mm(10, 5), mm(10, 20)};
        QVERIFY(!joinedWires(crossing, onIt).contains(carried));
        const Sheet apart =
            withSegmentMoved(crossing, library, crossing.wires.first().id, 0, mm(0, 15));
        QVERIFY(!joinedWires(apart, onIt).contains(carried));
    }

    void pointsOnWires()
    {
        const Wire w = wire({mm(0, 0), mm(10, 0), mm(15, 5)});
        QVERIFY(isOnWire(w, mm(0, 0)));
        QVERIFY(isOnWire(w, mm(4, 0)));
        QVERIFY(isOnWire(w, mm(12, 2)));
        QVERIFY(isOnWire(w, mm(15, 5)));
        QVERIFY(!isOnWire(w, mm(16, 6)));
        QVERIFY(!isOnWire(w, mm(-1, 0)));
        QVERIFY(!isOnWire(w, Point{4 * MM, 1}));

        Sheet sheet;
        sheet.components = {twoPin(mm(20, 20))};
        sheet.wires = {w};
        const Library library = twoPinLibrary();
        QVERIFY(isConnectionPoint(sheet, library, mm(15, 20)));
        QVERIFY(isConnectionPoint(sheet, library, mm(5, 0)));
        QVERIFY(!isConnectionPoint(sheet, library, mm(20, 20)));
    }

    void dotsWhereThreeMeet()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        // A wire from a pin: two things on the point, no dot.
        sheet.components = {twoPin(mm(20, 0))};
        sheet.wires = {wire({mm(0, 0), mm(15, 0)})};
        QVERIFY(junctions(sheet, library).isEmpty());

        // A wire ending on the middle of another: a dot there.
        sheet.wires.append(wire({mm(5, 10), mm(5, 0)}));
        QCOMPARE(junctions(sheet, library), QList<Point>({mm(5, 0)}));

        // Crossing is not connecting.
        sheet.wires.append(wire({mm(8, -5), mm(8, 5)}));
        QCOMPARE(junctions(sheet, library), QList<Point>({mm(5, 0)}));

        // Three ends on one point, and a second wire on the pin.
        sheet.wires.append(wire({mm(30, 0), mm(30, 10)}));
        sheet.wires.append(wire({mm(30, 10), mm(40, 10)}));
        sheet.wires.append(wire({mm(30, 10), mm(30, 20)}));
        sheet.wires.append(wire({mm(15, 0), mm(15, 8)}));
        const QList<Point> dots = junctions(sheet, library);
        QCOMPARE(dots.size(), 3);
        QVERIFY(dots.contains(mm(5, 0)));
        QVERIFY(dots.contains(mm(30, 10)));
        QVERIFY(dots.contains(mm(15, 0)));

        // A corner of a single wire is no junction.
        Sheet bent;
        bent.wires = {wire({mm(0, 0), mm(10, 0), mm(10, 10)})};
        QVERIFY(junctions(bent, library).isEmpty());
    }

    void routesTurnOnce()
    {
        const Point from = mm(0, 0);
        QCOMPARE(wireRoute(from, mm(10, 4), false, false), QList<Point>({mm(10, 0), mm(10, 4)}));
        QCOMPARE(wireRoute(from, mm(10, 4), true, false), QList<Point>({mm(0, 4), mm(10, 4)}));
        // Straight on: no corner.
        QCOMPARE(wireRoute(from, mm(10, 0), false, false), QList<Point>({mm(10, 0)}));
        QCOMPARE(wireRoute(from, mm(0, -7), false, false), QList<Point>({mm(0, -7)}));
        QVERIFY(wireRoute(from, from, false, false).isEmpty());
        // With a slant: straight then slanted, or slanted then straight.
        QCOMPARE(wireRoute(from, mm(10, 4), false, true), QList<Point>({mm(6, 0), mm(10, 4)}));
        QCOMPARE(wireRoute(from, mm(10, 4), true, true), QList<Point>({mm(4, 4), mm(10, 4)}));
        QCOMPARE(wireRoute(from, mm(-3, -9), false, true), QList<Point>({mm(0, -6), mm(-3, -9)}));
        QCOMPARE(wireRoute(from, mm(5, 5), false, true), QList<Point>({mm(5, 5)}));
    }

    void wiresAreSimplified()
    {
        QCOMPARE(simplifiedWire({mm(0, 0), mm(0, 0), mm(5, 0), mm(10, 0), mm(10, 5), mm(10, 5)}),
                 QList<Point>({mm(0, 0), mm(10, 0), mm(10, 5)}));
        // Going back is kept.
        QCOMPARE(simplifiedWire({mm(0, 0), mm(10, 0), mm(5, 0)}),
                 QList<Point>({mm(0, 0), mm(10, 0), mm(5, 0)}));
    }

    // A wire drawn back over itself is laid as wires covering each stretch
    // once: one going back short of where it came from goes on from there;
    // one going back past it takes the stretch over from the corner.
    void wiresTurningBackAreCut()
    {
        using Pieces = QList<QList<Point>>;
        QCOMPARE(wiresNotTurningBack({mm(0, 0), mm(10, 0), mm(10, 5)}),
                 Pieces({{mm(0, 0), mm(10, 0), mm(10, 5)}}));
        QCOMPARE(wiresNotTurningBack({mm(0, 0), mm(10, 0), mm(5, 0)}),
                 Pieces({{mm(0, 0), mm(10, 0)}}));
        QCOMPARE(wiresNotTurningBack({mm(0, 5), mm(0, 0), mm(10, 0), mm(5, 0), mm(5, 5)}),
                 Pieces({{mm(0, 5), mm(0, 0), mm(10, 0)}, {mm(5, 0), mm(5, 5)}}));
        QCOMPARE(wiresNotTurningBack({mm(0, 5), mm(0, 0), mm(10, 0), mm(-5, 0)}),
                 Pieces({{mm(0, 5), mm(0, 0)}, {mm(10, 0), mm(-5, 0)}}));
        QCOMPARE(wiresNotTurningBack({mm(0, 0), mm(10, 0), mm(-5, 0), mm(-5, 5)}),
                 Pieces({{mm(10, 0), mm(-5, 0), mm(-5, 5)}}));
        // Wires that would go back along each other are not merged: the
        // doubled piece is cut off, and the first wire cut where the second
        // now ends on it.
        Sheet sheet;
        sheet.wires = {wire({mm(0, 0), mm(10, 0)}), wire({mm(10, 0), mm(5, 0), mm(5, 5)})};
        QCOMPARE(withWiresAsRuns(sheet, Library()).wires.size(), 3);
    }

    // A wire from (-20, 0) to the left pin of a part at the origin.
    void wiresFollowAMovedPart()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        sheet.components = {twoPin(mm(0, 0))};
        sheet.wires = {wire({mm(-20, 0), mm(-5, 0)})};
        const QSet<ObjectId> part = {sheet.components.first().id};
        const auto dragged = [&](const Point &delta) {
            return withWiresFollowing(sheet, movedObjects(sheet, part, delta), part, library)
                .wires;
        };

        // Across the wire: a step over halfway, on the pin grid, so that it
        // still comes into the pin along its line.
        QCOMPARE(dragged(mm(0, 5)).first().points,
                 QList<Point>({mm(-20, 0), Point{-12700000, 0}, Point{-12700000, 5 * MM},
                               mm(-5, 5)}));
        // Along it: longer or shorter, still straight.
        QCOMPARE(dragged(mm(3, 0)).first().points, QList<Point>({mm(-20, 0), mm(-2, 0)}));
        QCOMPARE(dragged(mm(-3, 0)).first().points, QList<Point>({mm(-20, 0), mm(-8, 0)}));
        // Both ways: the step is halfway to where the pin went.
        QCOMPARE(dragged(mm(4, 6)).first().points,
                 QList<Point>({mm(-20, 0), Point{-10160000, 0}, Point{-10160000, 6 * MM},
                               mm(-1, 6)}));
        // Past the other end: the wire turns round, and, as it would run
        // along the pin, steps aside round it.
        QCOMPARE(dragged(mm(-20, 0)).first().points,
                 QList<Point>({mm(-20, 0), Point{-20 * MM, 1270000}, Point{-25 * MM, 1270000},
                               mm(-25, 0)}));
        // Onto the other end: no length left, so no wire.
        QVERIFY(dragged(mm(-15, 0)).isEmpty());
    }

    void wiresFollowOnlyWhatLiesOnTheMovedObjects()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        // Two parts joined pin to pin by a bent wire, and a wire hanging free.
        sheet.components = {twoPin(mm(0, 0)), twoPin(mm(20, 10))};
        sheet.wires = {wire({mm(5, 0), mm(15, 0), mm(15, 10)}), wire({mm(30, 30), mm(40, 30)})};
        QSet<ObjectId> both = {sheet.components.at(0).id, sheet.components.at(1).id};
        Sheet moved = withWiresFollowing(sheet, movedObjects(sheet, both, mm(2, 3)), both, library);
        // Both ends went the same way: the whole wire goes along.
        QCOMPARE(moved.wires.at(0).points, QList<Point>({mm(7, 3), mm(17, 3), mm(17, 13)}));
        QCOMPARE(moved.wires.at(1).points, sheet.wires.at(1).points);

        // The wire is moved itself: the parts stay, and the wire stays where
        // it was put, a leg from each end going across and along to its pin.
        const QSet<ObjectId> line = {sheet.wires.at(0).id};
        moved = withWiresFollowing(sheet, movedObjects(sheet, line, mm(2, 3)), line, library);
        QCOMPARE(moved.wires.at(0).points,
                 QList<Point>({mm(5, 0), mm(7, 0), mm(7, 3), mm(17, 3), mm(17, 13), mm(15, 13),
                               mm(15, 10)}));
        QCOMPARE(moved.components, sheet.components);
    }

    // Two parts joined pin to pin by a wire, with another wire going down
    // from its middle. Both parts go up: the wire between them goes whole,
    // and the end of the other one goes with it.
    void aWireOnAWireThatGoesWholeFollowsIt()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        sheet.components = {twoPin(mm(0, 0)), twoPin(mm(20, 0))};
        sheet.wires = {wire({mm(10, 0), mm(10, 10)}), wire({mm(5, 0), mm(15, 0)})};
        const QSet<ObjectId> both = {sheet.components.at(0).id, sheet.components.at(1).id};
        const Sheet moved =
            withWiresFollowing(sheet, movedObjects(sheet, both, mm(0, -4)), both, library);
        QCOMPARE(moved.wires.at(0).points, QList<Point>({mm(10, -4), mm(10, 10)}));
        QCOMPARE(moved.wires.at(1).points, QList<Point>({mm(5, -4), mm(15, -4)}));
    }

    // One wire from the right pin of a part at the origin through the left
    // pin of a part at (15, 10), at (10, 10), to the right pin of a part at
    // (0, 20). The two outer parts go left together: the wire is not shifted
    // whole off the pin left in place but stays joined to it.
    void aPinLeftInPlaceHoldsAWireWhoseEndsGoTogether()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        sheet.components = {twoPin(mm(0, 0)), twoPin(mm(0, 20)), twoPin(mm(15, 10))};
        sheet.wires = {wire({mm(5, 0), mm(10, 0), mm(10, 20), mm(5, 20)})};
        const QSet<ObjectId> outer = {sheet.components.at(0).id, sheet.components.at(1).id};
        const Sheet moved = withWiresFollowing(
            sheet, movedObjects(sheet, outer, mm(-4, 0)), outer, library);
        // The pin left in place and the two moved pins are on one net.
        ObjectId held;
        for (const Wire &w : moved.wires) {
            if (isOnWire(w, mm(10, 10)))
                held = w.id;
        }
        QVERIFY(!held.isNull());
        const QSet<ObjectId> net = joinedWires(moved, held);
        for (const Point &pin : {mm(1, 0), mm(1, 20)}) {
            QVERIFY(std::any_of(moved.wires.cbegin(), moved.wires.cend(), [&](const Wire &w) {
                return net.contains(w.id) && isOnWire(w, pin);
            }));
        }
    }

    // Two wires end on the right pin of a part at the origin, one going
    // right and one going down. The part goes up: the junction goes with
    // the pin, the second wire growing up to it and the first stepping
    // over halfway.
    void wiresEndingTogetherKeepTheirJunction()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        sheet.components = {twoPin(mm(0, 0))};
        sheet.wires = {wire({mm(5, 0), mm(20, 0)}), wire({mm(5, 0), mm(5, 20)})};
        const QSet<ObjectId> part = {sheet.components.first().id};
        const Sheet moved =
            withWiresFollowing(sheet, movedObjects(sheet, part, mm(0, -4)), part, library);
        QCOMPARE(moved.wires.at(0).points,
                 QList<Point>({mm(5, -4), Point{12700000, -4 * MM}, Point{12700000, 0},
                               mm(20, 0)}));
        QCOMPARE(moved.wires.at(1).points, QList<Point>({mm(5, -4), mm(5, 20)}));
        QVERIFY(junctions(moved, library).contains(mm(5, -4)));
    }

    // Two wires end on the right pin of a part at the origin, one going
    // right and one going down. The part goes right: the first grows short,
    // and the second steps over halfway, so that it still comes in from
    // below.
    void aWireGoingAcrossStepsOverHalfway()
    {
        Library library = twoPinLibrary();
        // Pins of no length, so that no wire runs along one.
        for (Pin &pin : library.symbols[QStringLiteral("two")].pins)
            pin.length = 0;
        Sheet sheet;
        sheet.components = {twoPin(mm(0, 0))};
        sheet.wires = {wire({mm(5, 0), mm(20, 0)}), wire({mm(5, 0), mm(5, 20)})};
        const QSet<ObjectId> part = {sheet.components.first().id};
        const Sheet moved =
            withWiresFollowing(sheet, movedObjects(sheet, part, mm(3, 0)), part, library);
        QCOMPARE(moved.wires.at(0).points, QList<Point>({mm(8, 0), mm(20, 0)}));
        QCOMPARE(moved.wires.at(1).points,
                 QList<Point>({mm(8, 0), Point{8 * MM, 10160000}, Point{5 * MM, 10160000},
                               mm(5, 20)}));
    }

    // Two wires end on the right pin of a part at the origin, one going
    // right and one going down. The part and the first wire go up together:
    // that wire just goes, with no bend back to where the second one was,
    // and the second follows the pin.
    void aWireMovedWithItsPinIsNotLedBack()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        sheet.components = {twoPin(mm(0, 0))};
        sheet.wires = {wire({mm(5, 0), mm(20, 0)}), wire({mm(5, 0), mm(5, 20)})};
        const QSet<ObjectId> both = {sheet.components.first().id, sheet.wires.first().id};
        const Sheet moved =
            withWiresFollowing(sheet, movedObjects(sheet, both, mm(0, -4)), both, library);
        QCOMPARE(moved.wires.at(0).points, QList<Point>({mm(5, -4), mm(20, -4)}));
        QCOMPARE(moved.wires.at(1).points, QList<Point>({mm(5, -4), mm(5, 20)}));
    }

    // Two wires end on the right pin of a part at the origin, one going up
    // and one going down. The part goes down, along the second: the first
    // grows after the pin and the second grows short, instead of staying
    // whole under the first.
    void wiresInOneLineThroughAPinDoNotOverlap()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        sheet.components = {twoPin(mm(0, 0))};
        sheet.wires = {wire({mm(5, 0), mm(5, -10)}), wire({mm(5, 0), mm(5, 10)})};
        const QSet<ObjectId> part = {sheet.components.first().id};
        const Sheet moved =
            withWiresFollowing(sheet, movedObjects(sheet, part, mm(0, 3)), part, library);
        QCOMPARE(moved.wires.at(0).points, QList<Point>({mm(5, 3), mm(5, -10)}));
        QCOMPARE(moved.wires.at(1).points, QList<Point>({mm(5, 3), mm(5, 10)}));
    }

    // A part between two wires that go round it to its pins, one over it
    // and one under it. Turned a quarter, each pin lands on the wire of the
    // other one: the wires are laid again clear of the pins they do not
    // end on, instead of passing through them.
    void wiresKeepOffThePinsTheyDoNotEndOn()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        // Turned half round: the left pin is at (15, 0), the right at (5, 0).
        sheet.components = {twoPin(mm(10, 0), 180)};
        sheet.wires = {wire({mm(0, 10), mm(0, -5), mm(15, -5), mm(15, 0)}),
                       wire({mm(15, 5), mm(5, 5), mm(5, 0)})};
        const QSet<ObjectId> part = {sheet.components.first().id};
        const Sheet moved =
            withWiresFollowing(sheet, rotatedObjects(sheet, part, mm(10, 0)), part, library);
        // The left pin has gone to (10, 5), the right one to (10, -5).
        QCOMPARE(moved.wires.at(0).points, QList<Point>({mm(0, 10), mm(0, 5), mm(10, 5)}));
        QCOMPARE(moved.wires.at(1).points, QList<Point>({mm(15, 5), mm(15, -5), mm(10, -5)}));
    }

    void aWireEndOnAPinLeftInPlaceStays()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        // The right pin of the first part lies on the left pin of the second.
        sheet.components = {twoPin(mm(0, 0)), twoPin(mm(10, 0))};
        sheet.wires = {wire({mm(5, 0), mm(5, 10)})};
        const QSet<ObjectId> first = {sheet.components.first().id};
        const Sheet moved =
            withWiresFollowing(sheet, movedObjects(sheet, first, mm(0, -5)), first, library);
        QCOMPARE(moved.wires.first().points, sheet.wires.first().points);
        // The pins that touched are joined by a new wire.
        QCOMPARE(moved.wires.size(), 2);
        QCOMPARE(moved.wires.at(1).points, QList<Point>({mm(5, 0), mm(5, -5)}));
    }

    // Part A at the origin and part B touch pin to pin at (5, 0), where a
    // wire goes up from. B goes up and right: its new wire joins that wire
    // straight across instead of going back to the pins.
    void aNewWireJoinsAWireAtThePinsItLeft()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        sheet.components = {twoPin(mm(0, 0)), twoPin(mm(10, 0))};
        sheet.wires = {wire({mm(5, 0), mm(5, -10)})};
        const QSet<ObjectId> b = {sheet.components.at(1).id};
        const Sheet moved =
            withWiresFollowing(sheet, movedObjects(sheet, b, mm(5, -6)), b, library);
        QCOMPARE(moved.wires.size(), 2);
        QCOMPARE(moved.wires.at(0).points, sheet.wires.at(0).points);
        QCOMPARE(moved.wires.at(1).points, QList<Point>({mm(5, -6), mm(10, -6)}));
        QVERIFY(junctions(moved, library).contains(mm(5, -6)));
    }

    // The same, with B going straight up: its pin lands on the middle of the
    // wire, which is cut there, so that two of its ends meet the pin.
    void aPinLandingOnAWireCutsIt()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        sheet.components = {twoPin(mm(0, 0)), twoPin(mm(10, 0))};
        sheet.wires = {wire({mm(5, 0), mm(5, -10)})};
        const QSet<ObjectId> b = {sheet.components.at(1).id};
        const Sheet moved =
            withWiresFollowing(sheet, movedObjects(sheet, b, mm(0, -6)), b, library);
        QCOMPARE(moved.wires.size(), 2);
        QVERIFY(moved.wires.at(0).id == sheet.wires.at(0).id);
        QCOMPARE(moved.wires.at(0).points, QList<Point>({mm(5, 0), mm(5, -6)}));
        QCOMPARE(moved.wires.at(1).points, QList<Point>({mm(5, -6), mm(5, -10)}));
    }

    // A wire passes through the right pin of a part at the origin without
    // ending there. The part goes up: the pin slides along the wire, which
    // stays as it is, and is still joined to it.
    void aWirePassingThroughAPinSlidesAlongIt()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        sheet.components = {twoPin(mm(0, 0))};
        sheet.wires = {wire({mm(5, -10), mm(5, 10)})};
        const QSet<ObjectId> part = {sheet.components.first().id};
        const Sheet moved =
            withWiresFollowing(sheet, movedObjects(sheet, part, mm(0, -4)), part, library);
        QCOMPARE(moved.wires, sheet.wires);
        QVERIFY(pinJoinsWire(mm(5, -4), Point{2460000, -4 * MM}, moved.wires.first().points));

        // A part that does not move leaves the wire whole.
        QCOMPARE(withWiresFollowing(sheet, sheet, part, library), sheet);
    }

    // Part A at the origin and part B touch pin to pin at (5, 0). B goes
    // up, and its pin lands on a wire that has nothing to do with A, along
    // its line: the pins still get their wire, and that wire is laid round
    // the pin, keeping its ends.
    void aPinLandingOnAnotherWireKeepsThePinItTouched()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        sheet.components = {twoPin(mm(0, 0)), twoPin(mm(10, 0))};
        sheet.wires = {wire({mm(0, -6), mm(8, -6)})};
        const QSet<ObjectId> b = {sheet.components.at(1).id};
        const Sheet moved =
            withWiresFollowing(sheet, movedObjects(sheet, b, mm(0, -6)), b, library);
        QCOMPARE(moved.wires.size(), 2);
        const QList<Point> &round = moved.wires.at(0).points;
        QCOMPARE(round.first(), mm(0, -6));
        QCOMPARE(round.last(), mm(8, -6));
        QVERIFY(!isOnWire(round, mm(5, -6)));
        QVERIFY(!isOnWire(round, mm(6, -6)));
        QCOMPARE(moved.wires.at(1).points, QList<Point>({mm(5, 0), mm(5, -6)}));
    }

    void pinsThatTouchedAreJoinedByANewWire()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        sheet.components = {twoPin(mm(0, 0)), twoPin(mm(10, 0))};
        const QSet<ObjectId> second = {sheet.components.at(1).id};
        const auto dragged = [&](const Point &delta) {
            return withWiresFollowing(sheet, movedObjects(sheet, second, delta), second, library)
                .wires;
        };
        QCOMPARE(dragged(mm(0, 5)).size(), 1);
        QCOMPARE(dragged(mm(0, 5)).first().points, QList<Point>({mm(5, 0), mm(5, 5)}));
        QCOMPARE(dragged(mm(10, 0)).first().points, QList<Point>({mm(5, 0), mm(15, 0)}));
        // Both moved together: nothing to join.
        const QSet<ObjectId> both = {sheet.components.at(0).id, sheet.components.at(1).id};
        QVERIFY(withWiresFollowing(sheet, movedObjects(sheet, both, mm(0, 5)), both, library)
                    .wires.isEmpty());
    }

    // A part standing upright, its top pin ending at (0, -5) and wired from
    // the left: a wire never comes into the pin along the pin.
    void wiresComeIntoAPinClearOfIt()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        sheet.components = {twoPin(mm(0, 0), 90)};
        sheet.wires = {wire({mm(-20, -5), mm(0, -5)})};
        const QSet<ObjectId> part = {sheet.components.first().id};
        const auto dragged = [&](const Point &delta) {
            return withWiresFollowing(sheet, movedObjects(sheet, part, delta), part, library)
                .wires.first()
                .points;
        };
        // Down: the wire comes into the pin from above, the way it points.
        QCOMPARE(dragged(mm(0, 5)), QList<Point>({mm(-20, -5), mm(0, -5), mm(0, 0)}));
        // Up: from above the old end it would run along the pin, so the bend
        // starts earlier and the wire comes in from the side.
        QCOMPARE(dragged(mm(0, -5)), QList<Point>({mm(-20, -5), mm(-20, -10), mm(0, -10)}));
    }

    // A wire from (-20, 0) to the left pin of part A at the origin; parts B
    // and C, with bodies 4 by 2 mm, stand at (-5, 5), across the way down
    // from that pin, and at (-12.7, 7), across the step halfway.
    void wiresGoRoundTheBodiesOfParts()
    {
        Library library = twoPinLibrary();
        Graphic body;
        body.kind = GraphicKind::Rect;
        body.a = mm(-2, -1);
        body.b = mm(2, 1);
        library.symbols[QStringLiteral("two")].graphics.append(body);
        Sheet sheet;
        sheet.components = {twoPin(mm(0, 0)), twoPin(mm(-5, 5)), twoPin(Point{-12700000, 7 * MM})};
        sheet.wires = {wire({mm(-20, 0), mm(-5, 0)})};
        const QSet<ObjectId> a = {sheet.components.first().id};
        const Sheet moved =
            withWiresFollowing(sheet, movedObjects(sheet, a, mm(0, 10)), a, library);
        // The step would cross C, down from the old end B: the wire is laid
        // again with its bend the other way.
        QCOMPARE(moved.wires.first().points, QList<Point>({mm(-20, 0), mm(-20, 10), mm(-5, 10)}));
    }

    // Part A stays at the origin; part B, touching it pin to pin at (5, 0),
    // goes up and to the left, so that one bend would run along a pin or
    // through a body either way round: the new wire takes two.
    void aNewWireTakesTwoBendsToKeepClear()
    {
        Library library = twoPinLibrary();
        Graphic body;
        body.kind = GraphicKind::Rect;
        body.a = mm(-2, -1);
        body.b = mm(2, 1);
        library.symbols[QStringLiteral("two")].graphics.append(body);
        Sheet sheet;
        sheet.components = {twoPin(mm(0, 0)), twoPin(mm(10, 0))};
        const QSet<ObjectId> b = {sheet.components.at(1).id};
        const Sheet moved =
            withWiresFollowing(sheet, movedObjects(sheet, b, mm(-5, -10)), b, library);
        QCOMPARE(moved.wires.size(), 1);
        // Halfway is on the half grid: -5.08 mm.
        const Coord halfway = -5080000;
        QCOMPARE(moved.wires.first().points,
                 QList<Point>({mm(5, 0), Point{5 * MM, halfway}, Point{0, halfway}, mm(0, -10)}));
    }

    // Part A stands upright, its bottom pin wired from the left by a wire
    // that runs along y = 0 first. A is dragged down onto that run: the wire
    // is laid again from its far end, round the body instead of through it.
    void aWireIsLaidAgainAsFarBackAsNeeded()
    {
        Library library = twoPinLibrary();
        Graphic body;
        body.kind = GraphicKind::Rect;
        body.a = mm(-2, -1);
        body.b = mm(2, 1);
        library.symbols[QStringLiteral("two")].graphics.append(body);
        Sheet sheet;
        sheet.components = {twoPin(mm(0, -10), 90)};
        sheet.wires = {wire({mm(20, 0), mm(-10, 0), mm(-10, -5), mm(0, -5)})};
        const QSet<ObjectId> a = {sheet.components.first().id};
        const Sheet moved =
            withWiresFollowing(sheet, movedObjects(sheet, a, mm(0, 10)), a, library);
        QCOMPARE(moved.wires.first().points, QList<Point>({mm(20, 0), mm(20, 5), mm(0, 5)}));
    }

    // The same, with a wire from below ending on the run at (10, 0): the
    // wire is laid again from there, and that wire stays joined.
    void aWireIsLaidAgainFromWhereAnotherJoinsIt()
    {
        Library library = twoPinLibrary();
        Graphic body;
        body.kind = GraphicKind::Rect;
        body.a = mm(-2, -1);
        body.b = mm(2, 1);
        library.symbols[QStringLiteral("two")].graphics.append(body);
        Sheet sheet;
        sheet.components = {twoPin(mm(0, -10), 90)};
        sheet.wires = {wire({mm(30, 0), mm(-10, 0), mm(-10, -5), mm(0, -5)}),
                       wire({mm(10, 10), mm(10, 0)})};
        const QSet<ObjectId> a = {sheet.components.first().id};
        const Sheet moved =
            withWiresFollowing(sheet, movedObjects(sheet, a, mm(0, 10)), a, library);
        // Not down over the wire from below: round it. The wire is cut
        // where that one joins it, as runs are.
        QCOMPARE(moved.wires.size(), 3);
        QCOMPARE(moved.wires.at(0).points, QList<Point>({mm(30, 0), mm(10, 0)}));
        QCOMPARE(moved.wires.at(1).points,
                 QList<Point>({mm(10, 0), Point{5080000, 0}, Point{5080000, 5 * MM}, mm(0, 5)}));
        QCOMPARE(moved.wires.at(2).points, sheet.wires.at(1).points);
    }

    // A wire coming down at x = -20 and turning right into the left pin of
    // a part at the origin.
    void theLastSegmentSlidesWithThePin()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        sheet.components = {twoPin(mm(0, 0))};
        sheet.wires = {wire({mm(-20, 10), mm(-20, 0), mm(-5, 0)})};
        const QSet<ObjectId> part = {sheet.components.first().id};
        const auto dragged = [&](const Sheet &from, const Point &delta) {
            return withWiresFollowing(from, movedObjects(from, part, delta), part, library).wires;
        };
        // No bend is added: the corner goes along.
        QCOMPARE(dragged(sheet, mm(0, 5)).first().points,
                 QList<Point>({mm(-20, 10), mm(-20, 5), mm(-5, 5)}));
        QCOMPARE(dragged(sheet, mm(3, -15)).first().points,
                 QList<Point>({mm(-20, 10), mm(-20, -15), mm(-2, -15)}));

        // A wire ends on the corner: the wire is cut there, as runs are, the
        // corner stays, and the run to the pin steps over halfway.
        Sheet joined = sheet;
        joined.wires.append(wire({mm(-30, 0), mm(-20, 0)}));
        const QList<Wire> wires = dragged(joined, mm(0, 5));
        QCOMPARE(wires.size(), 3);
        QCOMPARE(wires.at(0).points, QList<Point>({mm(-20, 10), mm(-20, 0)}));
        QCOMPARE(wires.at(1).points,
                 QList<Point>({mm(-20, 0), Point{-12700000, 0}, Point{-12700000, 5 * MM},
                               mm(-5, 5)}));
        QCOMPARE(wires.at(2).points, joined.wires.at(1).points);
    }

    void wiresEndingOnAMovedWireFollowIt()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        // A wire ending in the middle of another one, and one ending on its corner.
        sheet.wires = {wire({mm(0, 0), mm(10, 0), mm(10, 10)}), wire({mm(4, 0), mm(4, -6)}),
                       wire({mm(10, 0), mm(20, 0)})};
        const QSet<ObjectId> line = {sheet.wires.first().id};
        // Turned a quarter about (10, 0): (0, 0) goes to (10, -10).
        const Sheet turned = rotatedObjects(sheet, line, mm(10, 0));
        QCOMPARE(turned.wires.first().points, QList<Point>({mm(10, -10), mm(10, 0), mm(0, 0)}));
        const Sheet moved = withWiresFollowing(sheet, turned, line, library);
        // (4, 0), 4 mm along the first segment, goes 4 mm along it turned:
        // to (10, -6), where the bend from (4, 0) is cut back to a straight wire.
        QCOMPARE(moved.wires.at(1).points, QList<Point>({mm(10, -6), mm(4, -6)}));
        // On the corner, which stays where it was.
        QCOMPARE(moved.wires.at(2).points, sheet.wires.at(2).points);
    }

    void joinedWiresAreFoundOneThroughAnother()
    {
        Sheet sheet;
        // A runs right; B ends on its middle; C shares B's other end; D only
        // crosses A; E stands apart.
        sheet.wires = {wire({mm(0, 0), mm(20, 0)}), wire({mm(10, 0), mm(10, 10)}),
                       wire({mm(10, 10), mm(30, 10)}), wire({mm(15, -5), mm(15, 5)}),
                       wire({mm(40, 0), mm(50, 0)})};
        const QList<Wire> &w = sheet.wires;
        QCOMPARE(joinedWires(sheet, w.at(2).id), QSet<ObjectId>({w.at(0).id, w.at(1).id, w.at(2).id}));
        QCOMPARE(joinedWires(sheet, w.at(3).id), QSet<ObjectId>({w.at(3).id}));
        QVERIFY(joinedWires(sheet, newObjectId()).isEmpty());
    }

    // Two wires where just their ends meet become one, the first keeping
    // its id; at a fork, a bus or a pin they stay, and a wire passing where
    // others end is cut there.
    void wiresAreRunsFromNodeToNode()
    {
        Sheet sheet;
        // A and B meet end to end, B drawn backwards and going on straight;
        // C, D, E meet at one point; F and G meet where H passes; K and L
        // meet on a bus; I and J meet on a pin.
        sheet.wires = {wire({mm(0, 0), mm(10, 0)}), wire({mm(10, 10), mm(10, 5), mm(10, 0)}),
                       wire({mm(0, 20), mm(10, 20)}), wire({mm(10, 20), mm(20, 20)}),
                       wire({mm(10, 20), mm(10, 30)}), wire({mm(0, 40), mm(10, 40)}),
                       wire({mm(10, 40), mm(20, 40)}), wire({mm(10, 35), mm(10, 45)}),
                       wire({mm(70, 0), mm(75, 0)}), wire({mm(75, 0), mm(80, 0)}),
                       wire({mm(50, 0), mm(55, 0)}), wire({mm(55, 0), mm(55, 10)})};
        sheet.components = {twoPin(mm(60, 0))};
        Bus bus;
        bus.id = newObjectId();
        bus.points = {mm(75, -10), mm(75, 10)};
        sheet.buses = {bus};
        const ObjectId a = sheet.wires.at(0).id;

        const Library library = twoPinLibrary();
        const Sheet runs = withWiresAsRuns(sheet, library);
        // A and B one wire, H cut in two.
        QCOMPARE(int(runs.wires.size()), int(sheet.wires.size()));
        QVERIFY(runs.wires.at(0).id == a);
        QCOMPARE(runs.wires.at(0).points, QList<Point>({mm(0, 0), mm(10, 0), mm(10, 10)}));
        for (int i = 2; i < 7; ++i)
            QVERIFY(runs.wires.at(i - 1) == sheet.wires.at(i));
        QVERIFY(runs.wires.at(6).id == sheet.wires.at(7).id);
        QCOMPARE(runs.wires.at(6).points, QList<Point>({mm(10, 35), mm(10, 40)}));
        QCOMPARE(runs.wires.at(7).points, QList<Point>({mm(10, 40), mm(10, 45)}));
        // (55, 0) is the left pin of the part at (60, 0): I and J stay two.
        for (int i = 8; i < 12; ++i)
            QVERIFY(runs.wires.at(i) == sheet.wires.at(i));
        // Done again, nothing changes.
        QVERIFY(withWiresAsRuns(runs, library) == runs);
        // A wire passing through a pin is cut there.
        Sheet throughPin;
        throughPin.components = {twoPin(mm(60, 0))};
        throughPin.wires = {wire({mm(50, 0), mm(55, 0), mm(55, 10)})};
        const Sheet cut = withWiresAsRuns(throughPin, library);
        QCOMPARE(int(cut.wires.size()), 2);
        QCOMPARE(cut.wires.at(0).points, QList<Point>({mm(50, 0), mm(55, 0)}));
        QCOMPARE(cut.wires.at(1).points, QList<Point>({mm(55, 0), mm(55, 10)}));
        // Wires that only cross stay whole.
        Sheet crossing;
        crossing.wires = {wire({mm(0, 0), mm(20, 0)}), wire({mm(10, -10), mm(10, 10)})};
        QVERIFY(withWiresAsRuns(crossing, library) == crossing);
        // A chain of three is one wire, the straight joints gone.
        Sheet line;
        line.wires = {wire({mm(0, 0), mm(5, 0)}), wire({mm(10, 0), mm(15, 0)}),
                      wire({mm(5, 0), mm(10, 0)})};
        const Sheet one = withWiresAsRuns(line, library);
        QCOMPARE(int(one.wires.size()), 1);
        QCOMPARE(one.wires.at(0).points, QList<Point>({mm(0, 0), mm(15, 0)}));
    }

    // A wire ending on another and running along it for a piece, as a
    // segment dragged onto the line of a wire leaves it: the doubled piece
    // is cut off, and the two are then one wire. A wire lying wholly on
    // another is dropped.
    void aWireEndRunningAlongAnotherIsCut()
    {
        Sheet doubled;
        doubled.wires = {wire({mm(0, 0), mm(15, 0)}), wire({mm(13, 0), mm(20, 0), mm(20, 5)})};
        const Sheet one = withWiresAsRuns(doubled, Library());
        QCOMPARE(int(one.wires.size()), 1);
        QCOMPARE(one.wires.at(0).points, QList<Point>({mm(0, 0), mm(20, 0), mm(20, 5)}));

        Sheet inside;
        inside.wires = {wire({mm(0, 0), mm(10, 0)}), wire({mm(2, 0), mm(5, 0)})};
        const Sheet kept = withWiresAsRuns(inside, Library());
        QCOMPARE(int(kept.wires.size()), 1);
        QCOMPARE(kept.wires.at(0).points, QList<Point>({mm(0, 0), mm(10, 0)}));
    }

    // A wire that passes (5, 0) and later turns there, crossed there by
    // another: joining them cuts the first at its pass, and its part after
    // the cut keeps the corner it turns at there.
    void aWireCutWhereItTurnsLaterKeepsThatCorner()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        sheet.wires = {
            wire({mm(0, 0), mm(10, 0), mm(10, 5), mm(5, 5), mm(5, 0), mm(10, -5)}),
            wire({mm(2, -3), mm(8, 3)})};
        const Sheet joined = withWiresJoinedAt(sheet, library, mm(5, 0));
        QCOMPARE(joined.wires.size(), 3);
        QCOMPARE(joined.wires.at(0).points, QList<Point>({mm(0, 0), mm(5, 0)}));
        QCOMPARE(joined.wires.at(1).points,
                 QList<Point>({mm(5, 0), mm(10, 0), mm(10, 5), mm(5, 5), mm(5, 0), mm(10, -5)}));
    }

    void crossingWiresAreJoinedAndSeparated()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        // A level and an upright wire crossing at (10, 0), not joined.
        sheet.wires = {wire({mm(0, 0), mm(20, 0)}), wire({mm(10, -10), mm(10, 10)})};
        const Point at = mm(10, 0);
        QVERIFY(canJoinWiresAt(sheet, library, at));
        QVERIFY(!canSeparateWiresAt(sheet, library, at));
        QVERIFY(!canJoinWiresAt(sheet, library, mm(5, 0)));

        // Joined: one of them cut there, so the point has its dot.
        const Sheet joined = withWiresJoinedAt(sheet, library, at);
        QCOMPARE(int(joined.wires.size()), 3);
        QCOMPARE(junctions(joined, library), QList<Point>({at}));
        QVERIFY(!canJoinWiresAt(joined, library, at));
        QVERIFY(canSeparateWiresAt(joined, library, at));
        // The document keeps wires as runs after every step: the cut stays,
        // and the other wire is cut there too.
        QCOMPARE(int(withWiresAsRuns(joined, library).wires.size()), 4);

        // Separated: the two halves one wire again, crossing with no dot.
        const Sheet separated = withWiresSeparatedAt(joined, library, at);
        QCOMPARE(int(separated.wires.size()), 2);
        QVERIFY(junctions(separated, library).isEmpty());
        QVERIFY(canJoinWiresAt(separated, library, at));

        // Four wires ending at one point are two crossing lines.
        Sheet cross;
        cross.wires = {wire({mm(0, 0), mm(10, 0)}), wire({mm(10, 0), mm(10, 10)}),
                       wire({mm(20, 0), mm(10, 0)}), wire({mm(10, -10), mm(10, 0)})};
        const Sheet two = withWiresSeparatedAt(cross, library, at);
        QCOMPARE(int(two.wires.size()), 2);
        QVERIFY(junctions(two, library).isEmpty());

        // A T has nothing to cross: it stays joined.
        Sheet tee;
        tee.wires = {wire({mm(0, 0), mm(20, 0)}), wire({mm(10, 0), mm(10, 10)})};
        QVERIFY(!canSeparateWiresAt(tee, library, at));
        QVERIFY(withWiresSeparatedAt(tee, library, at) == tee);
        // Nor is a crossing on a pin taken apart or joined again.
        Sheet onPin = joined;
        onPin.components = {twoPin(mm(15, 0))};
        QVERIFY(!canSeparateWiresAt(onPin, library, at));
    }

    void aWireEndIsDraggedAlone()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        // A wire from (0, 0) to (10, 0), another one going on down from its
        // last end.
        sheet.wires = {wire({mm(0, 0), mm(10, 0)}), wire({mm(10, 0), mm(10, 5)})};
        const ObjectId id = sheet.wires.first().id;
        const auto ended = [&](bool last, const Point &to) {
            return withWireEndAt(sheet, library, id, last, to).wires;
        };
        // Along it, it only goes further; across, a corner leads to the end.
        QCOMPARE(ended(false, mm(-5, 0)).first().points, QList<Point>({mm(-5, 0), mm(10, 0)}));
        QCOMPARE(ended(false, mm(0, 5)).first().points,
                 QList<Point>({mm(0, 5), mm(0, 0), mm(10, 0)}));
        // The other wire stays as it was.
        QCOMPARE(ended(false, mm(0, 5)).at(1).points, sheet.wires.at(1).points);
        // Onto the other end: no length left, so no wire.
        QCOMPARE(ended(false, mm(10, 0)).size(), 1);
        QVERIFY(ended(false, mm(10, 0)).first().id == sheet.wires.at(1).id);
        // A wire it does not have: the sheet as it is.
        QCOMPARE(withWireEndAt(sheet, library, newObjectId(), true, mm(3, 3)).wires.size(), 2);
    }

    // A wire from the right pin of a part at the origin, (4, 0), through the
    // lower pin of an upright part at (12, 0), to (20, 0) and down to
    // (20, 20). Its end dragged back to (8, 20) leaves the pin behind the
    // corner, which keeps it joined by a wire of its own. A wire carried by
    // a dragged segment keeps the pin on its middle the same way.
    void aDraggedWireKeepsThePinsItPassedThrough()
    {
        const Library library = gridLibrary();
        const auto joined = [](const Sheet &sheet, const Point &a, const Point &b) {
            for (const Wire &w : sheet.wires) {
                if (!isOnWire(w, a))
                    continue;
                const QSet<ObjectId> net = joinedWires(sheet, w.id);
                for (const Wire &other : sheet.wires) {
                    if (net.contains(other.id) && isOnWire(other, b))
                        return true;
                }
            }
            return false;
        };
        Sheet sheet;
        Component upright = gridPart(h(12, -4));
        upright.rotation = 90;
        sheet.components = {gridPart(h(0, 0)), upright};
        sheet.wires = {wire({h(4, 0), h(20, 0), h(20, 20)})};
        const Sheet ended =
            withWireEndAt(sheet, library, sheet.wires.first().id, true, h(8, 20));
        QVERIFY(joined(ended, h(4, 0), h(12, 0)));
        QVERIFY(joined(ended, h(4, 0), h(8, 20)));

        // A wire from the right pin of a part at (0, 24) through the
        // lower pin of an upright part at (20, 24) onto an upright wire
        // at x = 60, which is dragged left by 50.
        Sheet carried;
        Component lower = gridPart(h(20, 20));
        lower.rotation = 90;
        carried.components = {gridPart(h(0, 24)), lower};
        carried.wires = {wire({h(4, 24), h(60, 24)}), wire({h(60, 8), h(60, 40)})};
        const Sheet moved = withSegmentMoved(carried, library, carried.wires.at(1).id, 0,
                                             h(-50, 0));
        QVERIFY(joined(moved, h(4, 24), h(20, 24)));
    }

    // A wire from the right pin of a part at the origin, (5, 0), right to
    // (15, 0), down to (15, 10) and right to a free end at (25, 10); another
    // wire ends on its middle segment at (15, 5).
    void aSegmentIsMovedAcrossItself()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        sheet.components = {twoPin(mm(0, 0))};
        sheet.wires = {wire({mm(5, 0), mm(15, 0), mm(15, 10), mm(25, 10)}),
                       wire({mm(30, 5), mm(15, 5)})};
        const ObjectId id = sheet.wires.first().id;
        const auto moved = [&](int index, const Point &delta) {
            return withSegmentMoved(sheet, library, id, index, delta).wires;
        };
        // The upright middle one goes sideways only; the others stretch, and
        // the wire ending on it goes along.
        QList<Wire> wires = moved(1, mm(3, 4));
        QCOMPARE(wires.at(0).points, QList<Point>({mm(5, 0), mm(18, 0), mm(18, 10), mm(25, 10)}));
        QCOMPARE(wires.at(1).points, QList<Point>({mm(30, 5), mm(18, 5)}));
        // The first one ends on a pin: a bend leads back to it. The joint on
        // the middle one stays, as what lies past it does not go.
        Sheet after = sheet;
        after.wires = moved(0, mm(0, -3));
        QCOMPARE(runShapes(after, library),
                 QList<QList<Point>>({{mm(5, 0), mm(5, -3), mm(15, -3), mm(15, 5)},
                                      {mm(15, 5), mm(15, 10), mm(25, 10)},
                                      {mm(15, 5), mm(30, 5)}}));
        // The last one ends free: it just goes.
        after.wires = moved(2, mm(0, 2));
        QCOMPARE(runShapes(after, library),
                 QList<QList<Point>>({{mm(5, 0), mm(15, 0), mm(15, 5)},
                                      {mm(15, 5), mm(15, 12), mm(25, 12)},
                                      {mm(15, 5), mm(30, 5)}}));
        // Along itself: nothing.
        QCOMPARE(moved(2, mm(4, 0)), sheet.wires);
    }

    // An upright segment with a level one after it, and a wire ending on
    // the upright one near the corner. The level one goes up past that end:
    // the end goes to the corner instead of being left behind.
    void aWireOnASegmentThatShrinksStaysJoined()
    {
        const Library library;
        Sheet sheet;
        sheet.wires = {wire({mm(0, 0), mm(0, 10), mm(10, 10)}), wire({mm(-5, 8), mm(0, 8)})};
        const QList<Wire> wires =
            withSegmentMoved(sheet, library, sheet.wires.first().id, 1, mm(0, -5)).wires;
        QCOMPARE(wires.at(0).points, QList<Point>({mm(0, 0), mm(0, 5), mm(10, 5)}));
        QCOMPARE(wires.at(1).points.first(), mm(-5, 8));
        QCOMPARE(wires.at(1).points.last(), mm(0, 5));
    }

    // A wire across from one rail to another, its ends on their middles.
    void aSegmentSlidesAlongTheWiresItsEndsLieOn()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        sheet.wires = {wire({mm(0, 0), mm(20, 0)}), wire({mm(0, 10), mm(20, 10)}),
                       wire({mm(10, 0), mm(10, 10)})};
        const ObjectId id = sheet.wires.at(2).id;
        // Along the rails: the ends, and the junctions, go along.
        QCOMPARE(withSegmentMoved(sheet, library, id, 0, mm(3, 0)).wires.at(2).points,
                 QList<Point>({mm(13, 0), mm(13, 10)}));
        // The rails stay as they are.
        QCOMPARE(withSegmentMoved(sheet, library, id, 0, mm(3, 0)).wires.at(0).points,
                 sheet.wires.at(0).points);
    }

    // An upright wire with its top end on the middle of a level rail,
    // moved sideways past the end of the rail: its end slides to the end
    // of the rail and a bend leads on, instead of a bend back along the rail.
    void aSegmentSlidesAsFarAsTheWireReaches()
    {
        const Library library;
        Sheet sheet;
        sheet.wires = {wire({mm(0, 0), mm(20, 0)}), wire({mm(10, 0), mm(10, 10)})};
        const ObjectId id = sheet.wires.at(1).id;
        const QList<Wire> wires = withSegmentMoved(sheet, library, id, 0, mm(15, 0)).wires;
        QCOMPARE(wires.at(1).points, QList<Point>({mm(20, 0), mm(25, 0), mm(25, 10)}));
        QCOMPARE(wires.at(0).points, sheet.wires.at(0).points);
    }

    // A level wire from the right pin of a part at the origin, with an
    // upright wire going down from the same pin: moved down, the level one
    // slides down the upright one instead of leaving a bend over it.
    void aSegmentSlidesOffAPinAlongAWireThere()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        sheet.components = {twoPin(mm(0, 0))};
        sheet.wires = {wire({mm(5, 0), mm(5, 20)}), wire({mm(5, 0), mm(20, 0)})};
        const ObjectId id = sheet.wires.at(1).id;
        QCOMPARE(withSegmentMoved(sheet, library, id, 0, mm(0, 4)).wires.at(1).points,
                 QList<Point>({mm(5, 4), mm(20, 4)}));
        // The upright one stays as it is.
        QCOMPARE(withSegmentMoved(sheet, library, id, 0, mm(0, 4)).wires.at(0).points,
                 sheet.wires.at(0).points);
    }

    // An upright part whose lower pin joins a level line of two wires, with
    // a third wire hanging from the right one: moved along the line past
    // it, the pin slides along the line, which stays as it is, instead of
    // one wire going round the other.
    void aPinSlidesAlongTheLineOfItsTwoWires()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        sheet.components = {twoPin(mm(0, 0), 90)};
        sheet.wires = {wire({mm(-20, 5), mm(0, 5)}), wire({mm(0, 5), mm(20, 5)}),
                       wire({mm(3, 5), mm(3, 15)})};
        const QSet<ObjectId> part = {sheet.components.first().id};
        // The sheet each time as runs show it: where the line is cut does
        // not matter.
        const auto dragged = [&](const Sheet &from, const Point &delta) {
            return runShapes(withWiresFollowing(from, movedObjects(from, part, delta), part,
                                                library),
                             library);
        };
        // The line keeps its joint with the third wire, and the pin joins it
        // where it lands.
        QCOMPARE(dragged(sheet, mm(6, 0)),
                 shapesOf({{mm(-20, 5), mm(3, 5)}, {mm(3, 5), mm(6, 5)}, {mm(6, 5), mm(20, 5)},
                           {mm(3, 5), mm(3, 15)}}));
        // Moved off the line as well: the line stays as it is, and a new
        // wire joins the pin to it straight across.
        QCOMPARE(dragged(sheet, mm(6, -3)),
                 shapesOf({{mm(-20, 5), mm(3, 5)}, {mm(3, 5), mm(6, 5)}, {mm(6, 5), mm(20, 5)},
                           {mm(3, 5), mm(3, 15)}, {mm(6, 2), mm(6, 5)}}));
        // Moved along past the end of the right wire onto a wire going on
        // from it: it lands on its net, and that wire is cut at it, with no
        // new wire round to it.
        Sheet longer = sheet;
        longer.wires[2] = wire({mm(20, 5), mm(40, 5)});
        QCOMPARE(dragged(longer, mm(26, 0)),
                 shapesOf({{mm(-20, 5), mm(26, 5)}, {mm(26, 5), mm(40, 5)}}));
    }

    // A part over a level line, joined to it by a short wire down from its
    // pin, with a second branch going down from the line further on: moved
    // past that branch, the wire slides along the line with the pin and
    // stays straight, as far as the line goes; the line stays as it is.
    void aBranchSlidesAlongItsLinePastAnotherBranch()
    {
        const Library library = gridLibrary();
        Sheet sheet;
        Component part = gridPart(h(0, 0));
        part.rotation = 90;
        sheet.components = {part};
        sheet.wires = {wire({h(0, 4), h(0, 8)}), wire({h(-10, 8), h(0, 8)}),
                       wire({h(0, 8), h(8, 8)}), wire({h(8, 8), h(20, 8)}),
                       wire({h(8, 8), h(8, 20)})};
        const QSet<ObjectId> ids = {part.id};
        const auto dragged = [&](const Point &delta) {
            bool refused = true;
            const Sheet moved = withWiresFollowing(sheet, movedObjects(sheet, ids, delta), ids,
                                                   library, &refused);
            return refused ? QList<QList<Point>>() : runShapes(moved, library);
        };
        // Short of the other branch, past it, and to the end of the line.
        QCOMPARE(dragged(h(4, -2)),
                 shapesOf({{h(4, 2), h(4, 8)}, {h(-10, 8), h(4, 8)}, {h(4, 8), h(8, 8)},
                           {h(8, 8), h(20, 8)}, {h(8, 8), h(8, 20)}}));
        QCOMPARE(dragged(h(14, -2)),
                 shapesOf({{h(14, 2), h(14, 8)}, {h(-10, 8), h(8, 8)}, {h(8, 8), h(14, 8)},
                           {h(14, 8), h(20, 8)}, {h(8, 8), h(8, 20)}}));
        QCOMPARE(dragged(h(20, -2)),
                 shapesOf({{h(-10, 8), h(8, 8)}, {h(8, 8), h(20, 8), h(20, 2)},
                           {h(8, 8), h(8, 20)}}));
    }

    // The same with the far end of the line on a pin of another part, moved
    // too, so that the line grows over a pin of a third one: it is laid
    // round that pin, and the branch slid along it stays on it.
    void aLineLaidRoundAPinKeepsTheBranchSlidAlongIt()
    {
        const Library library = gridLibrary();
        Sheet sheet;
        Component part = gridPart(h(0, 0));
        part.rotation = 90;
        Component third = gridPart(h(30, 12));
        third.rotation = 90;
        sheet.components = {part, gridPart(h(24, 8)), third};
        sheet.wires = {wire({h(0, 4), h(0, 8)}), wire({h(-10, 8), h(0, 8)}),
                       wire({h(0, 8), h(8, 8)}), wire({h(8, 8), h(20, 8)}),
                       wire({h(8, 8), h(8, 20)})};
        const QSet<ObjectId> ids = {sheet.components.at(0).id, sheet.components.at(1).id};
        bool refused = true;
        const Sheet moved = withWiresFollowing(sheet, movedObjects(sheet, ids, h(14, 0)), ids,
                                               library, &refused);
        QVERIFY(!refused);
        QCOMPARE(moved.wires.size(), sheet.wires.size());
        const Wire &branch = moved.wires.at(0);
        QCOMPARE(branch.points, QList<Point>({h(14, 4), h(14, 8)}));
        const Wire &line = moved.wires.at(3);
        QVERIFY(isOnWire(line, h(14, 8)));
        QVERIFY(line.points.contains(h(34, 8)));
        QVERIFY(!isOnWire(line, h(30, 8)));
    }

    // A wire moved together with a part, its end sliding off a pin along a
    // line whose far side the part comes onto: the line is laid round the
    // part, and the end stays on it.
    void aLineLaidRoundAMovedPartKeepsTheMovedWireOnIt()
    {
        const Library library = gridLibrary();
        Sheet sheet;
        Component still = gridPart(h(10, -4));
        still.rotation = 90;
        sheet.components = {gridPart(h(28, 10)), still};
        sheet.wires = {wire({h(0, 0), h(10, 0)}), wire({h(10, 0), h(40, 0), h(40, 20)}),
                       wire({h(10, 0), h(10, 10)})};
        const QSet<ObjectId> ids = {sheet.components.first().id, sheet.wires.at(2).id};
        bool refused = true;
        const Sheet moved = withWiresFollowing(sheet, movedObjects(sheet, ids, h(12, 0)), ids,
                                               library, &refused);
        QVERIFY(!refused);
        QCOMPARE(moved.wires.size(), sheet.wires.size());
        QCOMPARE(moved.wires.at(2).points, QList<Point>({h(22, 0), h(22, 10)}));
        const Wire &line = moved.wires.at(1);
        QCOMPARE(line.points.first(), h(10, 0));
        QCOMPARE(line.points.last(), h(40, 20));
        QVERIFY(isOnWire(line, h(22, 0)));
        QVERIFY(!passesInside(line.points, h(38, 9), h(42, 11)));
    }

    // A cross on a level line, a part hanging on it by a short wire and
    // another wire coming down to it: the part moved sideways, its wire
    // slides along the line alone and stays straight, the rest stays.
    void aBranchSlidesOffACross()
    {
        const Library library = gridLibrary();
        Sheet sheet;
        Component part = gridPart(h(0, 8));
        part.rotation = 90;
        sheet.components = {part};
        // The upright two first: the line the branch is on is not the first
        // straight one found.
        sheet.wires = {wire({h(0, -8), h(0, 0)}), wire({h(0, 4), h(0, 0)}),
                       wire({h(-10, 0), h(0, 0)}), wire({h(0, 0), h(10, 0)})};
        const QSet<ObjectId> ids = {part.id};
        const auto dragged = [&](const Point &delta) {
            bool refused = true;
            const Sheet moved = withWiresFollowing(sheet, movedObjects(sheet, ids, delta), ids,
                                                   library, &refused);
            return refused ? QList<QList<Point>>() : runShapes(moved, library);
        };
        for (const Coord dy : {0, 2}) {
            QCOMPARE(dragged(h(2, dy)),
                     shapesOf({{h(0, -8), h(0, 0)}, {h(-10, 0), h(0, 0)}, {h(0, 0), h(2, 0)},
                               {h(2, 0), h(10, 0)}, {h(2, 0), h(2, 4 + dy)}}));
        }
        // Moved only away from the line: the cross stays.
        QCOMPARE(dragged(h(0, 2)),
                 shapesOf({{h(0, -8), h(0, 0)}, {h(-10, 0), h(0, 0)}, {h(0, 0), h(10, 0)},
                           {h(0, 0), h(0, 6)}}));
    }

    // A part between two others in one line, its upper pin on the line: the
    // others moved up without it leave the line a step down to the pin, and
    // the part moved up after them takes the step away, no loop left round
    // its body and no new wire.
    void aStepDownToAPinGoesWhenThePinComesBack()
    {
        const Library library = gridLibrary();
        Sheet sheet;
        Component hanging = gridPart(h(0, 4));
        hanging.rotation = 90;
        sheet.components = {gridPart(h(-10, 0)), hanging, gridPart(h(14, 0))};
        sheet.wires = {wire({h(-6, 0), h(0, 0)}), wire({h(0, 0), h(10, 0)})};
        const QSet<ObjectId> others = {sheet.components.at(0).id, sheet.components.at(2).id};
        const QSet<ObjectId> part = {hanging.id};
        bool refused = true;
        const Sheet stepped = withWiresFollowing(sheet, movedObjects(sheet, others, h(0, -6)),
                                                 others, library, &refused);
        QVERIFY(!refused);
        for (const Wire &w : stepped.wires)
            QCOMPARE(w.points.size(), 4);
        const auto back = [&](const Point &delta) {
            return withWiresFollowing(stepped, movedObjects(stepped, part, delta), part, library,
                                      &refused);
        };
        const Sheet whole = back(h(0, -6));
        QVERIFY(!refused);
        QCOMPARE(runShapes(whole, library),
                 shapesOf({{h(-6, -6), h(0, -6)}, {h(0, -6), h(10, -6)}}));
        // Part of the way: the step is as much less deep.
        const Sheet less = back(h(0, -2));
        QVERIFY(!refused);
        QCOMPARE(less.wires.size(), 2);
        for (const Wire &w : less.wires) {
            QCOMPARE(w.points.size(), 4);
            QVERIFY(isOnWire(w, h(0, -2)));
        }
    }

    // An upright wire between two level rails, moved whole: its ends slide
    // along the rails, as those of its segment do, instead of staying with
    // bends back to them.
    void aWholeWireSlidesAlongTheWiresItsEndsLieOn()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        sheet.wires = {wire({mm(0, 0), mm(20, 0)}), wire({mm(0, 10), mm(20, 10)}),
                       wire({mm(10, 0), mm(10, 10)})};
        const QSet<ObjectId> line = {sheet.wires.at(2).id};
        Sheet moved =
            withWiresFollowing(sheet, movedObjects(sheet, line, mm(3, 0)), line, library);
        QCOMPARE(moved.wires.at(2).points, QList<Point>({mm(13, 0), mm(13, 10)}));
        QCOMPARE(moved.wires.at(0).points, sheet.wires.at(0).points);
        QCOMPARE(moved.wires.at(1).points, sheet.wires.at(1).points);
        // Moved aslant: its ends slide as far as straight across from where
        // they went.
        moved = withWiresFollowing(sheet, movedObjects(sheet, line, mm(3, 2)), line, library);
        QCOMPARE(moved.wires.at(2).points.first(), mm(13, 0));
        QCOMPARE(moved.wires.at(2).points.last(), mm(13, 10));
    }

    // The same wire with its top end on a rail it is moved past the end of:
    // its end slides to the end of the rail and a bend leads on.
    void aWholeWireSlidesAsFarAsTheWireReaches()
    {
        const Library library;
        Sheet sheet;
        sheet.wires = {wire({mm(0, 0), mm(20, 0)}), wire({mm(10, 0), mm(10, 10)})};
        const QSet<ObjectId> line = {sheet.wires.at(1).id};
        const QList<Wire> wires =
            withWiresFollowing(sheet, movedObjects(sheet, line, mm(15, 0)), line, library).wires;
        QCOMPARE(wires.at(1).points, QList<Point>({mm(20, 0), mm(25, 0), mm(25, 10)}));
        QCOMPARE(wires.at(0).points, sheet.wires.at(0).points);
    }

    // A level wire from the right pin of a part at the origin, with an
    // upright wire going down from the same pin, moved down whole: it
    // slides down the upright one, as its segment does.
    void aWholeWireSlidesOffAPinAlongAWireThere()
    {
        const Library library = twoPinLibrary();
        Sheet sheet;
        sheet.components = {twoPin(mm(0, 0))};
        sheet.wires = {wire({mm(5, 0), mm(5, 20)}), wire({mm(5, 0), mm(20, 0)})};
        const QSet<ObjectId> line = {sheet.wires.at(1).id};
        const Sheet moved =
            withWiresFollowing(sheet, movedObjects(sheet, line, mm(0, 4)), line, library);
        QCOMPARE(moved.wires.at(1).points, QList<Point>({mm(5, 4), mm(20, 4)}));
        QCOMPARE(moved.wires.at(0).points, sheet.wires.at(0).points);
    }

    // On the grid a wire end dragged past a part goes round it, through
    // neither its body nor its pins. Laid again from its free end it takes
    // two bends, cheaper than the four of a detour off its run.
    void gridWiresGoRoundParts()
    {
        const Library library = gridLibrary();
        Sheet sheet;
        sheet.components = {gridPart(h(10, 0))};
        sheet.wires = {wire({h(0, 0), h(2, 0)})};
        const QList<Point> points =
            withWireEndAt(sheet, library, sheet.wires.first().id, true, h(20, 0))
                .wires.first()
                .points;
        QCOMPARE(points.first(), h(0, 0));
        QCOMPARE(points.last(), h(20, 0));
        QCOMPARE(points.size(), 4);
        // The body with its edges, and the lines of both pins.
        QVERIFY(!passesInside(points, h(7, -2), h(13, 2)));
        QVERIFY(!isOnWire(points, h(6, 0)));
        QVERIFY(!isOnWire(points, h(14, 0)));
    }

    // A pin dragged aside: the last segment slides with it, as it does by
    // hand, rather than a step being added at the end.
    void gridWiresSlideTheLastSegment()
    {
        Sheet sheet;
        sheet.wires = {wire({h(0, 0), h(10, 0), h(10, 10)})};
        const QList<Point> points =
            withWireEndAt(sheet, Library(), sheet.wires.first().id, true, h(12, 10))
                .wires.first()
                .points;
        QCOMPARE(points, QList<Point>({h(0, 0), h(12, 0), h(12, 10)}));
    }

    // A level segment moved up with two wires ending on it at one point, one
    // from a pin above, one from a pin below: both ends go with it, the one
    // below too, though the wire above still lay there when it was laid.
    void gridWiresFromBothSidesFollowAMovedSegment()
    {
        const Library library = gridLibrary();
        Sheet sheet;
        sheet.components = {gridPart(h(0, -8)), gridPart(h(0, 8))};
        sheet.components[0].rotation = 90;
        sheet.components[1].rotation = 90;
        sheet.wires = {wire({h(-10, 0), h(10, 0)}), wire({h(0, -4), h(0, 0)}),
                       wire({h(0, 0), h(0, 4)})};
        const QList<Wire> wires = withSegmentMoved(sheet, library, sheet.wires.first().id, 0,
                                                   h(0, -2))
                                      .wires;
        QCOMPARE(wires.size(), 3);
        QCOMPARE(wires.at(0).points, QList<Point>({h(-10, -2), h(10, -2)}));
        QCOMPARE(wires.at(1).points, QList<Point>({h(0, -4), h(0, -2)}));
        QCOMPARE(wires.at(2).points, QList<Point>({h(0, -2), h(0, 4)}));
    }

    // A block moved up with a wire of it whose end lay on the middle of a
    // wire laid again, its other end going with a part: the end slides
    // along that wire and the wire still passes through it, no loop back to
    // where the end was.
    void aMovedWireEndSlidesAlongAWireLaidAgain()
    {
        const Library library = gridLibrary();
        Sheet sheet;
        sheet.components = {gridPart(h(12, 0)), gridPart(h(16, 10))};
        sheet.wires = {wire({h(0, -20), h(0, 10), h(12, 10)}), wire({h(0, 0), h(8, 0)})};
        const QSet<ObjectId> block = {sheet.components.at(0).id, sheet.components.at(1).id,
                                      sheet.wires.at(1).id};
        const QList<Wire> wires = withWiresFollowing(sheet, movedObjects(sheet, block, h(0, -4)),
                                                     block, library)
                                      .wires;
        const auto byId = [&wires](const ObjectId &id) {
            return *std::find_if(wires.cbegin(), wires.cend(),
                                 [&id](const Wire &w) { return w.id == id; });
        };
        QCOMPARE(byId(sheet.wires.at(1).id).points, QList<Point>({h(0, -4), h(8, -4)}));
        QVERIFY(isOnWire(byId(sheet.wires.at(0).id), h(0, -4)));
    }

    // A segment dragged away from a pin the wire passed through, at its
    // corner or along it: the pin keeps a wire of its own to the moved one.
    void aPinOnAMovedSegmentStaysJoined()
    {
        const Library library = gridLibrary();
        // At the corner: the left pin of a part at (14, 0).
        Sheet corner;
        corner.components = {gridPart(h(14, 0))};
        corner.wires = {wire({h(0, 0), h(10, 0), h(10, 10)})};
        QList<Wire> wires =
            withSegmentMoved(corner, library, corner.wires.first().id, 1, h(-4, 0))
                .wires;
        QCOMPARE(wires.size(), 2);
        Sheet after = corner;
        after.wires = wires;
        QCOMPARE(runShapes(after, library),
                 QList<QList<Point>>(
                     {{h(0, 0), h(6, 0)}, {h(6, 0), h(6, 10)}, {h(6, 0), h(10, 0)}}));
        // Along it: the upper pin of an upright part under it.
        Sheet along;
        along.components = {gridPart(h(10, 4))};
        along.components[0].rotation = 90;
        along.wires = {wire({h(0, 0), h(20, 0)})};
        wires = withSegmentMoved(along, library, along.wires.first().id, 0, h(0, -2))
                    .wires;
        QCOMPARE(wires.size(), 2);
        QCOMPARE(wires.at(0).points, QList<Point>({h(0, -2), h(20, -2)}));
        QCOMPARE(wires.at(1).points, QList<Point>({h(10, -2), h(10, 0)}));
        // Moved onto the line of the pin: done or not, the pin stays
        // joined to the wire.
        bool refused = false;
        const Sheet onPin = withSegmentMoved(corner, library, corner.wires.first().id, 1,
                                             h(2, 0), &refused);
        const SheetPin pin = sheetPins(onPin, library).first();
        QVERIFY(std::any_of(onPin.wires.cbegin(), onPin.wires.cend(), [&pin](const Wire &w) {
            return isOnWire(w, pin.at) && pinJoinsWire(pin, w.points);
        }));
    }

    // A joint slides along the wire through it, round its corner too; the
    // wires ending there follow from their far ends, which stay.
    void aJointSlidesAlongItsWire()
    {
        Sheet sheet;
        sheet.wires = {wire({h(0, 0), h(20, 0), h(20, 10)}), wire({h(10, 10), h(10, 0)}),
                       wire({h(10, -10), h(10, 0)})};
        QCOMPARE(jointWire(sheet, Library(), h(10, 0)), sheet.wires.at(0).id);
        for (const auto &[to, at] : {qMakePair(h(14, 1), h(14, 0)),
                                     qMakePair(h(25, 5), h(20, 5))}) {
            const QList<Wire> wires = withJointMoved(sheet, Library(), h(10, 0), to).wires;
            QCOMPARE(wires.size(), 3);
            QCOMPARE(wires.at(0).points, sheet.wires.at(0).points);
            QCOMPARE(wires.at(1).points.first(), h(10, 10));
            QCOMPARE(wires.at(1).points.last(), at);
            QCOMPARE(wires.at(2).points.first(), h(10, -10));
            QCOMPARE(wires.at(2).points.last(), at);
        }
        // Onto where it is: nothing changes.
        QCOMPARE(withJointMoved(sheet, Library(), h(10, 0), h(10, 3)).wires,
                 sheet.wires);
    }

    // A joint of a line of two wires slid to where a wire of another net
    // crosses the line: not done, and the sheet is just as it was, the two
    // wires not made one.
    void aJointNotSlidLeavesTheSheetAsItWas()
    {
        Sheet sheet;
        sheet.wires = {wire({h(0, 0), h(10, 0)}), wire({h(10, 0), h(20, 0)}),
                       wire({h(10, 0), h(10, 10)}), wire({h(14, -6), h(14, 6)})};
        const auto label = [](const Point &at, const char *text) {
            Label result;
            result.id = newObjectId();
            result.at = at;
            result.text = QLatin1String(text);
            return result;
        };
        sheet.labels = {label(h(2, 0), "A"), label(h(14, -4), "B")};
        bool refused = false;
        const Sheet moved = withJointMoved(sheet, Library(), h(10, 0), h(14, 0), &refused);
        QVERIFY(refused);
        QVERIFY(moved == sheet);
    }

    // A joint where two lines cross slides along the one it is dragged
    // along, not the first in the list, which steps aside near it: that one
    // would take the joint to its step and the other line after it.
    void aJointAtACrossSlidesTheWayItIsDragged()
    {
        Sheet sheet;
        sheet.wires = {wire({h(10, -10), h(10, -2), h(0, -2), h(0, 0)}),
                       wire({h(0, 0), h(0, 8)}), wire({h(-10, 0), h(0, 0)}),
                       wire({h(0, 0), h(20, 0)})};
        // Along the level line, a little off it too.
        for (const Point &to : {h(4, 0), h(4, -1), h(4, -2)}) {
            const Sheet moved = withJointMoved(sheet, Library(), h(0, 0), to);
            QCOMPARE(runShapes(moved, Library()),
                     shapesOf({{h(-10, 0), h(4, 0)}, {h(4, 0), h(20, 0)},
                               {h(10, -10), h(10, -2), h(4, -2), h(4, 0)},
                               {h(0, 8), h(0, 4), h(4, 4), h(4, 0)}}));
        }
        // Along the upright one: it stays, the level ones follow.
        const Sheet moved = withJointMoved(sheet, Library(), h(0, 0), h(1, 4));
        QCOMPARE(moved.wires.size(), 3);
        QCOMPARE(moved.wires.at(0).points,
                 QList<Point>({h(10, -10), h(10, -2), h(0, -2), h(0, 8)}));
        QCOMPARE(moved.wires.at(1).points.last(), h(0, 4));
        QCOMPARE(moved.wires.at(2).points.first(), h(0, 4));
    }

    // No joint where no wire passes through, nothing ends, or a pin is.
    void aJointNeedsAWireThroughAndAnEnd()
    {
        Sheet sheet;
        sheet.wires = {wire({h(0, 0), h(20, 0)}), wire({h(10, 10), h(10, 0)})};
        QVERIFY(jointWire(sheet, Library(), h(5, 0)).isNull());
        QVERIFY(jointWire(sheet, Library(), h(0, 0)).isNull());
        const Library library = gridLibrary();
        sheet.components = {gridPart(h(14, 0))};
        sheet.wires = {wire({h(0, 0), h(20, 0)}), wire({h(10, 10), h(10, 0)})};
        QVERIFY(jointWire(sheet, library, h(10, 0)).isNull());
        QCOMPARE(withJointMoved(sheet, library, h(10, 0), h(4, 0)).wires, sheet.wires);
    }

    // A part dragged down: its wire steps down halfway, on the pin grid,
    // and comes into the pin along its line.
    void gridWiresFollowAMovedPart()
    {
        const Library library = gridLibrary();
        Sheet sheet;
        sheet.components = {gridPart(h(0, 0))};
        sheet.wires = {wire({h(-20, 0), h(-4, 0)})};
        const QSet<ObjectId> part = {sheet.components.first().id};
        const Sheet moved = withWiresFollowing(sheet, movedObjects(sheet, part, h(0, 10)), part,
                                               library);
        QCOMPARE(moved.wires.first().points,
                 QList<Point>({h(-20, 0), h(-12, 0), h(-12, 10), h(-4, 10)}));
    }

    // A wire from the right pin of a part at (8, 20) to a part at (60, 20),
    // with a wire going down from (14, 20). The part goes right by 8, along
    // its wire past that joint: the wire keeps reaching it, the pin landing
    // on it, whatever way wires are laid.
    void aPinMovedAlongItsWirePastAJointKeepsTheJoint()
    {
        const Library library = gridLibrary();
        Sheet sheet;
        sheet.components = {gridPart(h(8, 20)), gridPart(h(60, 20))};
        sheet.wires = {wire({h(12, 20), h(56, 20)}), wire({h(14, 20), h(14, 36)})};
        const QSet<ObjectId> part = {sheet.components.first().id};
        const Sheet moved = withWiresFollowing(sheet, movedObjects(sheet, part, h(8, 0)),
                                               part, library);
        const QSet<ObjectId> net = joinedWires(moved, moved.wires.last().id);
        for (const Point &point : {h(20, 20), h(56, 20)}) {
            QVERIFY(std::any_of(moved.wires.cbegin(), moved.wires.cend(), [&](const Wire &w) {
                return net.contains(w.id) && isOnWire(w, point);
            }));
        }
    }

    // A part whose wire crosses the body of another part, and a part on the
    // middle of a wire across its own pins, moved by nothing: no wire is
    // laid again, whatever way wires are laid.
    void aMoveByNothingLeavesTheWires()
    {
        const Library library = gridLibrary();
        Sheet sheet;
        sheet.components = {gridPart(h(0, 0)), gridPart(h(20, 0)), gridPart(h(34, 10))};
        sheet.wires = {wire({h(4, 0), h(4, -10), h(20, -10), h(20, 10), h(30, 10)}),
                       wire({h(-12, 20), h(-4, 20)})};
        Component across = gridPart(h(-8, 20));
        sheet.components.append(across);
        for (const ObjectId &id : {sheet.components.first().id, across.id}) {
            const QSet<ObjectId> part = {id};
            QVERIFY(withWiresFollowing(sheet, movedObjects(sheet, part, Point()), part, library)
                    == sheet);
        }
    }

    // Another wire is crossed where that is cheapest, but neither run along
    // nor passed through at its end, which would join them.
    void gridWiresCrossOtherWiresOnly()
    {
        Sheet sheet;
        sheet.wires = {wire({h(0, 0), h(2, 0)}), wire({h(5, -5), h(5, 5)})};
        const auto dragged = [&sheet] {
            return withWireEndAt(sheet, Library(), sheet.wires.first().id, true, h(10, 0))
                .wires.first()
                .points;
        };
        QCOMPARE(dragged(), QList<Point>({h(0, 0), h(10, 0)}));
        sheet.wires[1].points = {h(5, 0), h(5, 5)};
        const QList<Point> round = dragged();
        QCOMPARE(round.last(), h(10, 0));
        QVERIFY(!isOnWire(round, h(5, 0)));
        for (Coord y = 1; y <= 5; ++y)
            QVERIFY(!isOnWire(round, h(5, y)));
    }

    // A wire dragged onto a bus from below its end comes to it square,
    // not up along it.
    void gridWiresKeepOffTheLineOfABus()
    {
        Sheet sheet;
        sheet.wires = {wire({h(5, 8), h(5, 7)})};
        Bus bus;
        bus.id = newObjectId();
        bus.points = {h(5, -5), h(5, 5)};
        sheet.buses = {bus};
        const QList<Point> points =
            withWireEndAt(sheet, Library(), sheet.wires.first().id, true, h(5, -3))
                .wires.first()
                .points;
        QCOMPARE(points.first(), h(5, 8));
        QCOMPARE(points.last(), h(5, -3));
        for (Coord y = -2; y <= 5; ++y)
            QVERIFY(!isOnWire(points, h(5, y)));
    }

    // An upright part whose body is a little wider than the grid, moved up
    // one pin step, the wire from its top pin going off level from where the
    // pin was: the wire goes round the pin's line, and bends a clear gap off
    // the body, not right at its corner.
    void gridWiresBendClearOfBodies()
    {
        Library library = gridLibrary();
        Symbol &symbol = library.symbols[QStringLiteral("grid")];
        symbol.graphics.first().a = Point{-2 * H, -3 * H / 2};
        symbol.graphics.first().b = Point{2 * H, 3 * H / 2};
        Sheet sheet;
        sheet.components = {gridPart(h(0, 0))};
        sheet.components.first().rotation = 90;
        sheet.wires = {wire({h(0, -4), h(20, -4)})};
        const QSet<ObjectId> part = {sheet.components.first().id};
        const Sheet moved = withWiresFollowing(sheet, movedObjects(sheet, part, h(0, -2)), part,
                                               library);
        QCOMPARE(moved.wires.size(), 1);
        const QList<Point> &points = moved.wires.first().points;
        QCOMPARE(points.first(), h(0, -6));
        // The body, turned and moved: x within 1.5 steps, y from -4 to 0.
        for (const Point &point : points.mid(1)) {
            const Coord dx = qMax<Coord>(0, std::llabs(point.x) - 3 * H / 2);
            const Coord dy = qMax<Coord>(0, qMax<Coord>(-4 * H - point.y, point.y));
            QVERIFY2(std::hypot(double(dx), double(dy)) >= H,
                     qPrintable(QStringLiteral("%1 %2").arg(point.x).arg(point.y)));
        }
    }

    // A junction at the origin: one wire from the left, one going up, and
    // a third down and right to a part's left pin. The part dragged up: the
    // third wire stays on the junction, laid again clear of the wire going
    // up; dragged onto that wire, the wire is cut where the pin lands on it
    // and the third is gone.
    void gridWiresStayOnTheirJunction()
    {
        const Library library = gridLibrary();
        Sheet sheet;
        sheet.components = {gridPart(h(14, 5))};
        sheet.wires = {wire({h(-10, 0), h(0, 0)}), wire({h(0, 0), h(0, -10)}),
                       wire({h(0, 0), h(0, 5), h(10, 5)})};
        const ObjectId third = sheet.wires.at(2).id;
        const QSet<ObjectId> part = {sheet.components.first().id};
        const auto dragged = [&](const Point &delta) {
            return withWiresFollowing(sheet, movedObjects(sheet, part, delta), part, library);
        };
        Sheet moved = dragged(h(0, -10));
        QCOMPARE(moved.wires.size(), 3);
        QCOMPARE(moved.wires.at(0).points, sheet.wires.at(0).points);
        QCOMPARE(moved.wires.at(1).points, sheet.wires.at(1).points);
        QCOMPARE(moved.wires.at(2).points, QList<Point>({h(0, 0), h(10, 0), h(10, -5)}));

        moved = dragged(h(-10, -10));
        QVERIFY(std::none_of(moved.wires.cbegin(), moved.wires.cend(),
                             [&third](const Wire &w) { return w.id == third; }));
        QCOMPARE(moved.wires.size(), 3);
        QVERIFY(std::any_of(moved.wires.cbegin(), moved.wires.cend(),
                            [](const Wire &w) { return w.points.last() == h(0, -5); }));
    }

    // A pin moved on along the last segment of its wire: the wire keeps
    // its steps and grows, instead of being laid again from elsewhere on
    // its net.
    void aWireKeepsItsStepsWhenItsPinGoesOn()
    {
        const Library library = gridLibrary();
        Sheet sheet;
        // The pin on the left holds the junction once the wire leaves it.
        sheet.components = {gridPart(h(14, 0)), gridPart(h(-4, 0))};
        sheet.wires = {wire({h(0, 0), h(2, 0), h(2, -10)}),
                       wire({h(0, 0), h(0, 2), h(6, 2), h(6, 0), h(10, 0)})};
        const QSet<ObjectId> part = {sheet.components.first().id};
        const Sheet moved = withWiresFollowing(sheet, movedObjects(sheet, part, h(2, 0)), part,
                                               library);
        QCOMPARE(moved.wires.size(), 2);
        QCOMPARE(moved.wires.at(0).points, sheet.wires.at(0).points);
        QCOMPARE(moved.wires.at(1).points,
                 QList<Point>({h(0, 0), h(0, 2), h(6, 2), h(6, 0), h(12, 0)}));
    }

    // A wire held only by the end of another one keeps that end: leaving it
    // for a nearer point of the net would leave the other wire hanging.
    void gridWiresLeaveNoWireHanging()
    {
        const Library library = gridLibrary();
        Sheet sheet;
        sheet.components = {gridPart(h(14, 0))};
        sheet.wires = {wire({h(-10, 10), h(20, 10)}), wire({h(0, 10), h(0, 2)}),
                       wire({h(0, 2), h(0, 0), h(10, 0)})};
        const QSet<ObjectId> part = {sheet.components.first().id};
        const Sheet moved = withWiresFollowing(sheet, movedObjects(sheet, part, h(0, 4)), part,
                                               library);
        QCOMPARE(moved.wires.size(), 3);
        QCOMPARE(moved.wires.at(1).points, sheet.wires.at(1).points);
        QCOMPARE(moved.wires.at(2).points.first(), h(0, 2));
        QCOMPARE(moved.wires.at(2).points.last(), h(10, 4));
    }

    // A pin moved back past a wire joined to its wire lands on that wire:
    // the wire keeps going as far as the joint, cut at the pin, with no
    // hook back to it.
    void gridWiresPassThroughAPinComeOntoThem()
    {
        const Library library = gridLibrary();
        Sheet sheet;
        // Upright: a pin's end at (10, 0), its line going down.
        Component upright = gridPart(h(10, 4));
        upright.rotation = 90;
        sheet.components = {upright};
        sheet.wires = {wire({h(-10, 0), h(10, 0)}), wire({h(6, 0), h(6, -6), h(16, -6)})};
        const QSet<ObjectId> part = {upright.id};
        const Sheet moved = withWiresFollowing(sheet, movedObjects(sheet, part, h(-6, 0)), part,
                                               library);
        // Cut at the pin, as a pin on the middle of a wire always is.
        QCOMPARE(moved.wires.size(), 3);
        QCOMPARE(moved.wires.at(0).points, QList<Point>({h(-10, 0), h(4, 0)}));
        QCOMPARE(moved.wires.at(1).points, QList<Point>({h(4, 0), h(6, 0)}));
        QCOMPARE(moved.wires.at(2).points, sheet.wires.at(1).points);
    }

    // The same when the pin lands on another wire joined at the joint: the
    // wire to the pin ends at the joint and the pin cuts the other one,
    // instead of the wire going round to the pin.
    void gridWiresStopWhereAPinLandsOnTheirNet()
    {
        const Library library = gridLibrary();
        Sheet sheet;
        Component upright = gridPart(h(10, 4));
        upright.rotation = 90;
        sheet.components = {upright};
        sheet.wires = {wire({h(-10, 0), h(6, 0)}),
                       wire({h(16, -6), h(6, -6), h(6, 0), h(10, 0)})};
        const QSet<ObjectId> part = {upright.id};
        const Sheet moved = withWiresFollowing(sheet, movedObjects(sheet, part, h(-6, 0)), part,
                                               library);
        QCOMPARE(moved.wires.size(), 3);
        QCOMPARE(moved.wires.at(0).points, QList<Point>({h(-10, 0), h(4, 0)}));
        QCOMPARE(moved.wires.at(1).points, QList<Point>({h(4, 0), h(6, 0)}));
        QCOMPARE(moved.wires.at(2).points, QList<Point>({h(16, -6), h(6, -6), h(6, 0)}));
    }

    // A pin left in place on the middle of a wire is joined to it: the wire
    // keeps it when its end goes back past it.
    void gridWiresKeepThePinsOnTheirMiddle()
    {
        const Library library = gridLibrary();
        Sheet sheet;
        Component moving = gridPart(h(10, 4));
        moving.rotation = 90;
        // Its upper pin's end on the middle of the wire, at (6, 8).
        Component still = gridPart(h(6, 12));
        still.rotation = 90;
        sheet.components = {moving, still};
        sheet.wires = {wire({h(-10, 8), h(10, 8)})};
        const QSet<ObjectId> part = {moving.id};
        const Sheet moved = withWiresFollowing(sheet, movedObjects(sheet, part, h(-6, 0)), part,
                                               library);
        QVERIFY(std::any_of(moved.wires.cbegin(), moved.wires.cend(),
                            [](const Wire &w) { return isOnWire(w.points, h(6, 8)); }));
        QVERIFY(std::any_of(moved.wires.cbegin(), moved.wires.cend(),
                            [](const Wire &w) { return isOnWire(w.points, h(4, 8)); }));
    }

    // An upright part whose top pin a wire comes to down an upright, with
    // another wire branching off that upright. The part goes up and right,
    // so that the run from the branch would run along the pin, and it has
    // no other way out of the joint, hemmed in by the wires, the pin and the
    // body: the run goes, and a new wire goes to the pin straight from the
    // upright.
    void gridWiresBranchOffTheNetWhenHemmedIn()
    {
        const Library library = gridLibrary();
        Sheet sheet;
        Component upright = gridPart(h(17, 21));
        upright.rotation = 90;
        sheet.components = {upright};
        sheet.wires = {wire({h(20, 12), h(20, 17), h(17, 17)}), wire({h(20, 16), h(10, 16)})};
        const QSet<ObjectId> part = {upright.id};
        const Sheet moved = withWiresFollowing(sheet, movedObjects(sheet, part, h(4, -2)), part,
                                               library);
        QCOMPARE(moved.wires.size(), 3);
        QCOMPARE(moved.wires.at(0).points, QList<Point>({h(20, 12), h(20, 16)}));
        QCOMPARE(moved.wires.at(1).points, sheet.wires.at(1).points);
        QCOMPARE(moved.wires.at(2).points, QList<Point>({h(20, 15), h(21, 15)}));
    }

    // Off the grid the end still goes where it is dragged.
    void wireEndsOffTheGridAreReached()
    {
        Sheet sheet;
        sheet.wires = {wire({h(0, 0), h(10, 0)})};
        const Point to = h(12, 3) + Point{H / 3, 0};
        const ObjectId id = sheet.wires.first().id;
        const Sheet dragged = withWireEndAt(sheet, Library(), id, true, to);
        QCOMPARE(dragged.wires.size(), 1);
        QCOMPARE(dragged.wires.first().points.first(), h(0, 0));
        QCOMPARE(dragged.wires.first().points.last(), to);
    }

    void segmentsAreFoundCutAndCopied()
    {
        Sheet sheet;
        sheet.wires = {wire({mm(0, 0), mm(10, 0), mm(10, 10), mm(20, 10)})};
        const Wire &line = sheet.wires.first();
        QCOMPARE(segmentAt(line, QPointF(5, 1)), 0);
        QCOMPARE(segmentAt(line, QPointF(11, 6)), 1);
        QCOMPARE(segmentAt(line, QPointF(30, 10)), 2);
        QCOMPARE(segmentAt(wire({mm(1, 1)}), QPointF(1, 1)), -1);

        // The middle one cut away: two wires, the first keeps the id.
        Sheet cut = withoutSegment(sheet, line.id, 1);
        QCOMPARE(cut.wires.size(), 2);
        QVERIFY(cut.wires.at(0).id == line.id);
        QCOMPARE(cut.wires.at(0).points, QList<Point>({mm(0, 0), mm(10, 0)}));
        QCOMPARE(cut.wires.at(1).points, QList<Point>({mm(10, 10), mm(20, 10)}));
        QVERIFY(cut.wires.at(1).id != line.id);
        // An end one: the rest stays one wire.
        cut = withoutSegment(sheet, line.id, 0);
        QCOMPARE(cut.wires.size(), 1);
        QCOMPARE(cut.wires.at(0).points, QList<Point>({mm(10, 0), mm(10, 10), mm(20, 10)}));
        // The only one: the wire goes.
        Sheet single;
        single.wires = {wire({mm(0, 0), mm(5, 0)})};
        QVERIFY(withoutSegment(single, single.wires.first().id, 0).wires.isEmpty());

        const Sheet piece = segmentOf(sheet, line.id, 2);
        QCOMPARE(piece.wires.size(), 1);
        QCOMPARE(piece.wires.first().points, QList<Point>({mm(10, 10), mm(20, 10)}));
        QVERIFY(segmentOf(sheet, line.id, 3).wires.isEmpty());
    }

    // A part moved with the short wire from its pin to a line, and the part
    // the line ends on moved too: the wire is led back onto the line, and
    // the line is led on to its pin from where the wire now ends, not from
    // where it was moved to, so nothing is left hanging and no new wires
    // are drawn round.
    void aMovedWireLedBackIsNoBranchWhereItWas()
    {
        const Library library = gridLibrary();
        Component end = gridPart(h(0, 30));
        end.rotation = 90;
        const Component side = gridPart(h(8, 20));
        const Wire line = wire({h(0, 0), h(0, 26)});
        const Wire branch = wire({h(4, 20), h(0, 20)});
        Sheet sheet;
        sheet.components = {end, side};
        sheet.wires = {line, branch};
        const QSet<ObjectId> ids = {end.id, side.id, branch.id};
        bool refused = true;
        const Sheet moved = withWiresFollowing(sheet, movedObjects(sheet, ids, h(-2, -4)), ids,
                                               library, &refused);
        QVERIFY(!refused);
        QCOMPARE(findById(moved.wires, branch.id)->points, QList<Point>({h(2, 16), h(0, 16)}));
        // The line slides its joint down with the wire, and steps over into
        // the pin along its line.
        QCOMPARE(runShapes(moved, library),
                 shapesOf({{h(0, 0), h(0, 16)}, {h(0, 16), h(0, 21), h(-2, 21), h(-2, 22)},
                           {h(0, 16), h(2, 16)}}));
    }

};

QTEST_GUILESS_MAIN(TestWiring)
#include "test_wiring.moc"
