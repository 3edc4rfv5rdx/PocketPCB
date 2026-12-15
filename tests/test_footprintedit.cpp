#include "coppershape.h"
#include "footprintedit.h"

#include <QtTest>

using namespace ppcb;

namespace {

const Coord MM = NM_PER_MM;

Point mm(Coord x, Coord y)
{
    return Point{x * MM, y * MM};
}

Pad pad(const QString &number, const Point &at)
{
    Pad result;
    result.number = number;
    result.at = at;
    result.sizeX = 2 * MM;
    result.sizeY = 2 * MM;
    result.hole = MM;
    return result;
}

QStringList numbers(const QList<Pad> &pads)
{
    QStringList result;
    for (const Pad &p : pads)
        result.append(p.number);
    return result;
}

QList<Point> places(const QList<Pad> &pads)
{
    QList<Point> result;
    for (const Pad &p : pads)
        result.append(p.at);
    return result;
}

} // namespace

class TestFootprintEdit : public QObject
{
    Q_OBJECT

private slots:
    // Pasted pads are moved; a number taken gets one free after the paste,
    // the same for pads sharing it; one free stays, one empty stays empty.
    void pastedPadsAreNumberedOn()
    {
        Footprint footprint;
        footprint.pads = {pad(QStringLiteral("1"), mm(0, 0)), pad(QStringLiteral("2"), mm(1, 0))};
        const QList<Pad> pasted = {pad(QStringLiteral("1"), mm(0, 0)),
                                   pad(QStringLiteral("1"), mm(1, 0)),
                                   pad(QStringLiteral("3"), mm(2, 0)), pad(QString(), mm(3, 0))};
        const Footprint result = withPadsPasted(footprint, pasted, mm(10, 5));
        QCOMPARE(numbers(result.pads),
                 QStringList({QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("4"),
                              QStringLiteral("4"), QStringLiteral("3"), QString()}));
        QCOMPARE(result.pads.at(2).at, mm(10, 5));
        QCOMPARE(result.pads.at(5).at, mm(13, 5));
    }

    void theNextNumberFillsAGap()
    {
        Footprint footprint;
        QCOMPARE(nextPadNumber(footprint), QStringLiteral("1"));
        footprint.pads = {pad(QStringLiteral("1"), mm(0, 0)), pad(QStringLiteral("3"), mm(5, 0)),
                          pad(QStringLiteral("A"), mm(10, 0)), pad(QStringLiteral("02"), mm(15, 0))};
        // "02" and "A" are no numbers 1 counts by.
        QCOMPARE(nextPadNumber(footprint), QStringLiteral("2"));
        footprint.pads.append(pad(QStringLiteral("2"), mm(20, 0)));
        QCOMPARE(nextPadNumber(footprint), QStringLiteral("4"));
    }

    void padsAreFoundAtAPointAndInsideARectangle()
    {
        Footprint footprint;
        footprint.pads = {pad(QStringLiteral("1"), mm(0, 0)), pad(QStringLiteral("2"), mm(0, 0)),
                          pad(QStringLiteral("3"), mm(10, 0))};
        // The one drawn last of two.
        QCOMPARE(padAtPoint(footprint, QPointF(0.5, 0.5)), 1);
        QCOMPARE(padAtPoint(footprint, QPointF(10, 0)), 2);
        QCOMPARE(padAtPoint(footprint, QPointF(5, 0)), -1);
        QCOMPARE(padAtPoint(footprint, QPointF(1.5, 0), 0.6), 1);
        QCOMPARE(padsInside(footprint, QRectF(-2, -2, 4, 4)), QSet<int>({0, 1}));
        QCOMPARE(padsInside(footprint, QRectF(-0.5, -2, 20, 4)), QSet<int>({2}));
        QCOMPARE(padsBounds(footprint, {0, 2}), QRectF(-1, -1, 12, 2));
        QVERIFY(padsBounds(footprint, {}).isNull());
    }

    void padsAreMovedTurnedReplacedAndDeleted()
    {
        Footprint footprint;
        footprint.pads = {pad(QStringLiteral("1"), mm(0, 0)), pad(QStringLiteral("2"), mm(4, 0))};
        footprint.pads[1].sizeX = 3 * MM;

        const Footprint moved = withPadsMoved(footprint, {1}, mm(1, 2));
        QCOMPARE(places(moved.pads), QList<Point>({mm(0, 0), mm(5, 2)}));

        // A quarter clockwise on screen: right of the centre goes below it.
        const Footprint turned = withPadsRotated(footprint, {1}, mm(0, 0));
        QCOMPARE(turned.pads.at(1).at, mm(0, 4));
        QCOMPARE(turned.pads.at(1).sizeX, 2 * MM);
        QCOMPARE(turned.pads.at(1).sizeY, 3 * MM);
        QCOMPARE(turned.pads.at(0), footprint.pads.at(0));
        // Pad 1, round and on the centre, stays as it is.
        QCOMPARE(padsRotated(footprint.pads, mm(0, 0)), turned.pads);

        QCOMPARE(numbers(withoutPads(footprint, {0}).pads), QStringList({QStringLiteral("2")}));
        QCOMPARE(numbers(withPadsAdded(footprint, {pad(QStringLiteral("9"), mm(8, 0))}).pads),
                 QStringList({QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("9")}));

        Pad changed = footprint.pads.at(0);
        changed.number = QStringLiteral("7");
        // An index out of range is passed over.
        QCOMPARE(numbers(withPadsReplaced(footprint, {0, 5}, {changed, changed}).pads),
                 QStringList({QStringLiteral("7"), QStringLiteral("2")}));
    }

    // As thick as it is drawn: a lying cylinder across its axis, whichever
    // way it lies, sized or by the silkscreen; another by its height.
    void aPieceIsAsThickAsItIsDrawn()
    {
        Footprint footprint;
        Body end;
        end.shape = BodyShape::Lying;
        end.sizeX = 1500000;
        end.sizeY = 2500000;
        end.height = 2500000;
        QCOMPARE(bodyThickness(footprint, end), 1.5);
        end.across = true;
        QCOMPARE(bodyThickness(footprint, end), 2.5);
        Body unsized;
        unsized.shape = BodyShape::Lying;
        unsized.height = 0;
        Graphic outline;
        outline.kind = GraphicKind::Rect;
        outline.a = mm(0, 0);
        outline.b = mm(8, 3);
        outline.width = 0;
        footprint.graphics = {outline};
        QCOMPARE(bodyThickness(footprint, unsized), 3.0);
        Body box;
        box.sizeX = 1500000;
        box.sizeY = 2500000;
        box.height = 4000000;
        QCOMPARE(bodyThickness(footprint, box), 4.0);
    }

    void theOriginMovesEverythingAndTheMiddleIsTheBody()
    {
        Footprint footprint;
        footprint.pads = {pad(QStringLiteral("1"), mm(0, 0)), pad(QStringLiteral("2"), mm(4, 0))};
        // No body: the middle of the pads.
        QCOMPARE(footprintMiddle(footprint), mm(2, 0));
        Graphic body;
        body.kind = GraphicKind::Rect;
        body.a = mm(-2, -6);
        body.b = mm(6, 2);
        body.width = 0;
        footprint.graphics = {body};
        footprint.refAt = mm(0, -8);
        footprint.valueAt = mm(0, 4);
        QCOMPARE(footprintMiddle(footprint), mm(2, -2));
        QCOMPARE(footprintMiddle(Footprint()), Point{});

        const Footprint moved = withOriginAt(footprint, mm(2, -2));
        QCOMPARE(places(moved.pads), QList<Point>({mm(-2, 2), mm(2, 2)}));
        QCOMPARE(moved.graphics.at(0).a, mm(-4, -4));
        QCOMPARE(moved.graphics.at(0).b, mm(4, 4));
        QCOMPARE(moved.refAt, mm(-2, -6));
        QCOMPARE(moved.valueAt, mm(-2, 6));
        QCOMPARE(footprintMiddle(moved), Point{});
    }

    void padsTooNearAreFound()
    {
        Footprint footprint;
        // Round pads 2 mm across, 2.3 mm apart: 0.3 mm of gap.
        footprint.pads = {pad(QStringLiteral("1"), mm(0, 0)), pad(QStringLiteral("2"), Point{2300000, 0})};
        QVERIFY(padsTooNear(footprint, 300000).isEmpty());
        const QList<PadGap> gaps = padsTooNear(footprint, 400000);
        QCOMPARE(gaps.size(), 1);
        QCOMPARE(gaps.first().first, 0);
        QCOMPARE(gaps.first().second, 1);
        QCOMPARE(gaps.first().gap, 300000);
        QCOMPARE(padsApart(footprint.pads.at(0), footprint.pads.at(1)), 300000);
        // Touching: none.
        QCOMPARE(padsApart(footprint.pads.at(0), footprint.pads.at(0)), 0);
        QCOMPARE(gaps.first().at, (Point{1150000, 0}));
        // One number is one pin.
        footprint.pads[1].number = QStringLiteral("1");
        QVERIFY(padsTooNear(footprint, 400000).isEmpty());
        // Pads on two sides apart.
        footprint.pads[1].number = QStringLiteral("2");
        footprint.pads[0].hole = 0;
        footprint.pads[0].layers = PadLayers::Front;
        footprint.pads[1].hole = 0;
        footprint.pads[1].layers = PadLayers::Back;
        QVERIFY(padsTooNear(footprint, 400000).isEmpty());
        // A long pad is measured along its length.
        Pad oval;
        oval.shape = PadShape::Oval;
        oval.sizeX = 4 * MM;
        oval.sizeY = 2 * MM;
        const CopperShape stroke = padCopper(oval);
        QCOMPARE(stroke.core, QPolygonF({QPointF(-1, 0), QPointF(1, 0)}));
        QCOMPARE(stroke.radius, 1.0);
        // A rectangle by its corners: a round pad 2 mm across, 2.3 mm along
        // a diagonal from another round one, keeps 0.3 mm off it, but
        // overlaps the corner of a square pad 2 mm across in its place.
        Pad square = pad(QStringLiteral("1"), mm(0, 0));
        square.shape = PadShape::Rect;
        const Pad diagonal = pad(QStringLiteral("2"), Point{1626346, 1626346});
        QCOMPARE(padCopper(square).core.size(), 4);
        QCOMPARE(padCopper(square).radius, 0.0);
        QVERIFY(qAbs(padsApart(pad(QStringLiteral("1"), mm(0, 0)), diagonal) - 300000) <= 1);
        QCOMPARE(padsApart(square, diagonal), 0);
    }

    void theBodyStandsWhereItsOffsetPutsIt()
    {
        Footprint footprint;
        footprint.pads = {pad(QStringLiteral("1"), mm(0, 0)), pad(QStringLiteral("2"), mm(10, 0))};
        QVERIFY(bodiesPlan(footprint).isNull());
        QVERIFY(!bodyMiddle(footprint, 0));
        Body body;
        body.sizeX = 6 * MM;
        body.sizeY = 2 * MM;
        body.height = 2 * MM;
        // A size: about the origin, moved by its offset.
        QCOMPARE(bodyPlan(footprint, body), QRectF(-3, -1, 6, 2));
        body.offset = mm(5, 0);
        QCOMPARE(bodyPlan(footprint, body), QRectF(2, -1, 6, 2));
        body.shape = BodyShape::Upright;
        QCOMPARE(bodyPlan(footprint, body), QRectF(4, -1, 2, 2));
        // Cones and domes are round too.
        body.shape = BodyShape::Cone;
        QCOMPARE(bodyPlan(footprint, body), QRectF(4, -1, 2, 2));
        body.shape = BodyShape::Dome;
        QCOMPARE(bodyPlan(footprint, body), QRectF(4, -1, 2, 2));
        body.offset = mm(6, -2);
        QCOMPARE(bodyPlan(footprint, body), QRectF(5, -3, 2, 2));
        // The silkscreen, a text far off included, does not move it.
        Graphic far;
        far.kind = GraphicKind::Text;
        far.a = mm(-20, 0);
        far.text = QStringLiteral("+");
        far.height = 1500000;
        footprint.graphics = {far};
        QCOMPARE(bodyPlan(footprint, body), QRectF(5, -3, 2, 2));
        // No size: the drawing of the silkscreen, moved by its offset.
        body.shape = BodyShape::Box;
        body.offset = Point{};
        body.sizeX = 0;
        body.sizeY = 0;
        footprint.graphics.clear();
        QVERIFY(bodyPlan(footprint, body).isNull());
        Graphic outline;
        outline.kind = GraphicKind::Rect;
        outline.a = mm(1, -2);
        outline.b = mm(9, 2);
        outline.width = 0;
        footprint.graphics = {outline};
        QCOMPARE(bodyPlan(footprint, body), QRectF(1, -2, 8, 4));

        // Two pieces: their plans together, each moved by its middle.
        Body tab = body;
        tab.sizeX = 2 * MM;
        tab.sizeY = 2 * MM;
        tab.offset = mm(11, 0);
        footprint.bodies = {body, tab};
        QCOMPARE(bodiesPlan(footprint), QRectF(1, -2, 11, 4));
        QCOMPARE(*bodyMiddle(footprint, 1), mm(11, 0));
        const Footprint moved = withBodyMovedTo(footprint, 1, mm(5, 3));
        QCOMPARE(moved.bodies.at(1).offset, mm(5, 3));
        QCOMPARE(*bodyMiddle(moved, 1), mm(5, 3));
        QCOMPARE(moved.bodies.at(0), footprint.bodies.at(0));
        QVERIFY(!bodyMiddle(footprint, 2));
        QVERIFY(withBodyMovedTo(footprint, 2, mm(0, 0)) == footprint);
        // A new origin takes both pieces along.
        const Footprint shifted = withOriginAt(footprint, mm(1, 1));
        QCOMPARE(*bodyMiddle(shifted, 0), *bodyMiddle(footprint, 0) - mm(1, 1));
        QCOMPARE(*bodyMiddle(shifted, 1), mm(10, -1));

        // The whole body raised: every piece by the same, the lowest to the given height.
        footprint.bodies[1].raised = 9 * MM;
        QCOMPARE(bodiesRaised(footprint.bodies), Coord(0));
        const QList<Body> raised = bodiesRaisedTo(footprint.bodies, 5 * MM);
        QCOMPARE(bodiesRaised(raised), Coord(5 * MM));
        QCOMPARE(raised.at(0).raised, Coord(5 * MM));
        QCOMPARE(raised.at(1).raised, Coord(14 * MM));
        QCOMPARE(bodiesRaised({}), Coord(0));
    }

    void partsFollowARenamedFootprint()
    {
        Library library;
        Part resistor;
        resistor.footprints = {QStringLiteral("old"), QStringLiteral("new")};
        Part other;
        other.footprints = {QStringLiteral("else")};
        library.parts.insert(QStringLiteral("resistor"), resistor);
        library.parts.insert(QStringLiteral("other"), other);
        QCOMPARE(partsUsingFootprint(library, QStringLiteral("old")),
                 QStringList({QStringLiteral("resistor")}));
        QVERIFY(partsUsingFootprint(library, QStringLiteral("none")).isEmpty());
        // The new name listed already: once.
        QCOMPARE(withFootprintRenamed(resistor, QStringLiteral("old"), QStringLiteral("new")).footprints,
                 QStringList({QStringLiteral("new")}));
        QCOMPARE(withFootprintRenamed(other, QStringLiteral("old"), QStringLiteral("x")).footprints,
                 other.footprints);
    }

    // An oval hole makes a round pad oval, with the same copper round it.
    void aPadGrowsAlongItsOvalHole()
    {
        Pad round = pad(QStringLiteral("1"), mm(0, 0));
        round.shape = PadShape::Circle;
        round.sizeX = round.sizeY = 2 * MM;
        round.hole = MM;
        const Pad oval = withHoleLength(round, 3 * MM);
        QCOMPARE(oval.shape, PadShape::Oval);
        QCOMPARE(oval.holeLength, 3 * MM);
        QCOMPARE(oval.sizeX, 4 * MM);
        QCOMPARE(oval.sizeY, 2 * MM);
        QVERIFY(padProblem(oval).isEmpty());
        // Shorter: the pad stays; as short as wide: round again.
        QCOMPARE(withHoleLength(oval, 2 * MM).sizeX, 4 * MM);
        QCOMPARE(withHoleLength(oval, MM).holeLength, Coord(0));
        // Along the longer side, down the page here.
        Pad tall = oval;
        std::swap(tall.sizeX, tall.sizeY);
        tall = withHoleLength(tall, 5 * MM);
        QCOMPARE(tall.sizeX, 2 * MM);
        QCOMPARE(tall.sizeY, 6 * MM);
        Pad bad = oval;
        bad.holeLength = 4 * MM;
        QVERIFY(!padProblem(bad).isEmpty());
    }

    void aPadIsCheckedAsTheFileReaderChecksIt()
    {
        Pad good = pad(QStringLiteral("1"), mm(0, 0));
        QVERIFY(padProblem(good).isEmpty());
        Pad bad = good;
        bad.sizeX = 3 * MM;
        QVERIFY(!padProblem(bad).isEmpty());
        bad.shape = PadShape::Oval;
        QVERIFY(padProblem(bad).isEmpty());
        bad.hole = 2 * MM;
        QVERIFY(!padProblem(bad).isEmpty());
        bad.hole = 0;
        QVERIFY(!padProblem(bad).isEmpty());
        bad.layers = PadLayers::Front;
        QVERIFY(padProblem(bad).isEmpty());
        bad.sizeY = 0;
        QVERIFY(!padProblem(bad).isEmpty());
    }

    void rowsOfPadsGoDownFromPadOne()
    {
        const Pad like = pad(QString(), mm(9, 9));
        PadRow row;
        row.count = 3;
        const QList<Pad> single = padRow(row, like);
        QCOMPARE(numbers(single),
                 QStringList({QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("3")}));
        QCOMPARE(places(single), QList<Point>({Point{0, 0}, Point{0, 2540000}, Point{0, 5080000}}));
        QCOMPARE(single.at(0).shape, PadShape::Rect);
        QCOMPARE(single.at(1).shape, PadShape::Circle);

        row.kind = PadRowKind::Double;
        row.count = 4;
        row.spacing = 2540000;
        row.firstNumber = 5;
        row.firstSquare = false;
        const QList<Pad> two = padRow(row, like);
        QCOMPARE(numbers(two), QStringList({QStringLiteral("5"), QStringLiteral("6"),
                                            QStringLiteral("7"), QStringLiteral("8")}));
        QCOMPARE(places(two), QList<Point>({Point{0, 0}, Point{2540000, 0}, Point{0, 2540000},
                                            Point{2540000, 2540000}}));
        QCOMPARE(two.at(0).shape, PadShape::Circle);

        row.kind = PadRowKind::Dip;
        row.firstNumber = 1;
        row.spacing = 7620000;
        const QList<Pad> dip = padRow(row, like);
        // Down the left column, up the right one.
        QCOMPARE(places(dip), QList<Point>({Point{0, 0}, Point{0, 2540000},
                                            Point{7620000, 2540000}, Point{7620000, 0}}));

        row.count = 3;
        QVERIFY(padRow(row, like).isEmpty());
        row.kind = PadRowKind::Single;
        row.count = 0;
        QVERIFY(padRow(row, like).isEmpty());
    }
};

QTEST_APPLESS_MAIN(TestFootprintEdit)
#include "test_footprintedit.moc"
