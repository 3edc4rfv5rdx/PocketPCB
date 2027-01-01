#include "boardedit.h"
#include "outline.h"
#include "ratsnest.h"
#include "trackedit.h"

#include <QtTest>

using namespace ppcb;

namespace {

const Coord MM = NM_PER_MM;

Point mm(Coord x, Coord y)
{
    return Point{x * MM, y * MM};
}

// A footprint "fp" with pads at (-5, 0) and (5, 0) mm, 2 mm wide.
Library library()
{
    Footprint footprint;
    Pad pad;
    pad.number = QStringLiteral("1");
    pad.at = mm(-5, 0);
    pad.sizeX = 2 * MM;
    pad.sizeY = 2 * MM;
    pad.hole = MM;
    footprint.pads.append(pad);
    pad.number = QStringLiteral("2");
    pad.at = mm(5, 0);
    footprint.pads.append(pad);
    Library result;
    result.footprints.insert(QStringLiteral("fp"), footprint);
    return result;
}

Placement placement(const QString &designator, const Point &at)
{
    Placement result;
    result.id = newObjectId();
    result.component = newObjectId();
    result.footprint = QStringLiteral("fp");
    result.designator = designator;
    result.value = QStringLiteral("1k");
    result.at = at;
    result.refAt = mm(0, -3);
    result.valueAt = mm(0, 3);
    return result;
}

// R1 at (0, 0) and R2 at (20, 10).
Board twoPlacements()
{
    Board board;
    board.placements = {placement(QStringLiteral("R1"), mm(0, 0)),
                        placement(QStringLiteral("R2"), mm(20, 10))};
    return board;
}

} // namespace

class TestBoardEdit : public QObject
{
    Q_OBJECT

private slots:
    void placementsAreFoundAtAPointAndInsideARectangle()
    {
        const Board board = twoPlacements();
        const ObjectId r1 = board.placements.at(0).id;
        const ObjectId r2 = board.placements.at(1).id;
        QCOMPARE(placementAt(board, library(), QPointF(5, 0)), r1);
        QCOMPARE(placementAt(board, library(), QPointF(22, 10)), r2);
        QVERIFY(placementAt(board, library(), QPointF(10, 5)).isNull());
        QCOMPARE(placementsInside(board, library(), QRectF(-10, -5, 20, 10)), QSet<ObjectId>{r1});
        // Only what lies wholly inside.
        QCOMPARE(placementsInside(board, library(), QRectF(0, -5, 40, 20)), QSet<ObjectId>{r2});
        const QRectF bounds = placementsBounds(board, library(), {r1, r2});
        QVERIFY(bounds.contains(QPointF(-6, 0)) && bounds.contains(QPointF(26, 10)));
        QVERIFY(placementsBounds(board, library(), {}).isNull());
    }

    // On a board of one side, leads go through from the side away from the
    // copper, surface pads sit on it.
    void partsOnTheWrongSideOfAOneSidedBoardAreTold()
    {
        Board board = twoPlacements();
        const ObjectId r1 = board.placements.at(0).id;
        const ObjectId r2 = board.placements.at(1).id;
        board.placements[1].side = BoardSide::Bottom;
        QVERIFY(partsOnWrongSide(board, library(), {r1, r2}).isEmpty());
        board.copper = CopperSides::Bottom;
        QCOMPARE(partsOnWrongSide(board, library(), {r1, r2}), QStringList({QStringLiteral("R2")}));
        QVERIFY(partsOnWrongSide(board, library(), {r1}).isEmpty());
        // Surface pads only: the other way round.
        Library surface = library();
        for (Pad &pad : surface.footprints[QStringLiteral("fp")].pads) {
            pad.hole = 0;
            pad.layers = PadLayers::Front;
        }
        QCOMPARE(partsOnWrongSide(board, surface, {r1, r2}), QStringList({QStringLiteral("R1")}));
    }

    // A dragged part lands on the grid by its pad 1, wherever its own point is.
    void aPartIsPutOnTheGridByItsPadOne()
    {
        Placement r1 = placement(QStringLiteral("R1"), mm(20, 10));
        QCOMPARE(placementGridPoint(r1, library()), mm(15, 10));
        // Pad 1 listed second.
        Library swapped = library();
        Footprint &footprint = swapped.footprints[QStringLiteral("fp")];
        std::swap(footprint.pads[0], footprint.pads[1]);
        QCOMPARE(placementGridPoint(r1, swapped), mm(15, 10));
        // None numbered 1: the first pad.
        footprint.pads[1].number = QStringLiteral("A");
        QCOMPARE(placementGridPoint(r1, swapped), mm(25, 10));
        // No footprint: its own point.
        r1.footprint = QStringLiteral("none");
        QCOMPARE(placementGridPoint(r1, library()), mm(20, 10));
    }

    void theDesignatorAndTheValueAreFoundWhereTheyAreShown()
    {
        Board board = twoPlacements();
        const ObjectId r1 = board.placements.at(0).id;
        const PlacementText designator{r1, ComponentText::Designator};
        QCOMPARE(placementTextAt(board, QPointF(0, -3)), designator);
        // The value is not shown, so it is not found.
        QVERIFY(placementTextAt(board, QPointF(0, 3)).isNull());
        board.placements[0].showValue = true;
        QCOMPARE(placementTextAt(board, QPointF(0, 3)),
                 (PlacementText{r1, ComponentText::Value}));
        QCOMPARE(placementTextPoint(board, designator), mm(0, -3));
    }

    // A wire link's designator is found over the parts, moved alone, and
    // goes along with its link.
    void aWireLinkDesignatorIsFoundAndMoved()
    {
        Board board = twoPlacements();
        WireLink link;
        link.id = ObjectId{0x77};
        link.from = mm(-5, -3);
        link.to = mm(5, -3);
        link.size = mmToNm(1.8);
        link.designator = QStringLiteral("JP1");
        board.links = {link};
        const PlacementText text{link.id, ComponentText::Designator};
        const Point at = placementTextPoint(board, text);
        QCOMPARE(at.x, 0);
        QVERIFY(at.y < mmToNm(-3));
        QCOMPARE(placementTextAt(board, toMm(at)), text);
        const Board moved = withPlacementTextMoved(board, text, mm(1, -1));
        QCOMPARE(moved.links.at(0).textAt, mm(1, -1));
        QCOMPARE(moved.links.at(0).from, link.from);
        QCOMPARE(placementTextPoint(moved, text), at + mm(1, -1));
        // The link moved, its designator with it.
        const Board carried = withTracksMoved(moved, {link.id}, mm(0, 10));
        QCOMPARE(placementTextPoint(carried, text), at + mm(1, 9));
        // None without a designator.
        board.links[0].designator.clear();
        QCOMPARE(placementTextAt(board, toMm(at)), PlacementText());
    }

    void bothTextsOfAPlacementMoveTogether()
    {
        const Board board = twoPlacements();
        const Placement &r1 = board.placements.at(0);
        const Board moved = withPlacementTextMoved(
            board, PlacementText{r1.id, ComponentText::Value, true}, mm(2, -1));
        QCOMPARE(moved.placements.at(0).refAt, r1.refAt + mm(2, -1));
        QCOMPARE(moved.placements.at(0).valueAt, r1.valueAt + mm(2, -1));
        QCOMPARE(moved.placements.at(0).at, r1.at);

        // Ctrl and a click: the other one added, one of both taken away,
        // the last one taken away.
        const PlacementText ref{r1.id, ComponentText::Designator};
        const PlacementText value{r1.id, ComponentText::Value};
        const PlacementText both = textToggled(ref, value);
        QCOMPARE(both, (PlacementText{r1.id, ComponentText::Value, true}));
        QCOMPARE(textToggled(both, value), ref);
        QCOMPARE(textToggled(both, ref), value);
        QVERIFY(textToggled(ref, ref).isNull());
    }

    void placementsAreMovedAndTurnedWithTheirTexts()
    {
        const Board board = twoPlacements();
        const ObjectId r2 = board.placements.at(1).id;
        const Board moved = withPlacementsMoved(board, {r2}, mm(5, -5));
        QCOMPARE(moved.placements.at(0), board.placements.at(0));
        QCOMPARE(moved.placements.at(1).at, mm(25, 5));
        QCOMPARE(moved.placements.at(1).refAt, mm(0, -3));

        // A quarter turn clockwise about R1's point: R2, right of and
        // below it, goes below and left; the text above goes to the right.
        const Board turned = withPlacementsRotated(board, {r2}, mm(0, 0));
        QCOMPARE(turned.placements.at(1).at, mm(-10, 20));
        QCOMPARE(turned.placements.at(1).rotation, 90);
        QCOMPARE(turned.placements.at(1).refAt, mm(3, 0));
        QCOMPARE(turned.placements.at(1).valueAt, mm(-3, 0));
        Board round = board;
        for (int i = 0; i < 4; ++i)
            round = withPlacementsRotated(round, {r2}, mm(7, 3));
        QCOMPARE(round, board);
    }

    // Flipped about R1's point: R2 goes to the left of it, on the bottom.
    // Upright, mirrored left to right keeps its pads: turned the other way,
    // its texts mirrored so. Level, mirrored top to bottom keeps them: turned
    // half round the other way, its texts mirrored so. Twice gives the board
    // back; a locked one stays.
    void placementsAreFlippedToTheOtherSide()
    {
        Board board = twoPlacements();
        const ObjectId r2 = board.placements.at(1).id;
        board.placements[1].rotation = 90;
        board.placements[1].refAt = mm(2, -3);
        const Board flipped = withPlacementsFlipped(board, library(), {r2}, mm(0, 0));
        QCOMPARE(flipped.placements.at(0), board.placements.at(0));
        QCOMPARE(flipped.placements.at(1).at, mm(-20, 10));
        QVERIFY(flipped.placements.at(1).side == BoardSide::Bottom);
        QCOMPARE(flipped.placements.at(1).rotation, 270);
        QCOMPARE(flipped.placements.at(1).refAt, mm(-2, -3));
        QCOMPARE(withPlacementsFlipped(flipped, library(), {r2}, mm(0, 0)), board);

        Board level = board;
        level.placements[1].rotation = 0;
        const Board upside = withPlacementsFlipped(level, library(), {r2}, mm(20, 10));
        QCOMPARE(upside.placements.at(1).at, mm(20, 10));
        QCOMPARE(upside.placements.at(1).rotation, 180);
        QCOMPARE(upside.placements.at(1).refAt, mm(2, 3));
        for (const Pad &pad : library().findFootprint(QStringLiteral("fp"))->pads)
            QCOMPARE(placedPadPoint(upside.placements.at(1), pad.at),
                     placedPadPoint(level.placements.at(1), pad.at));
        QCOMPARE(withPlacementsFlipped(upside, library(), {r2}, mm(20, 10)), level);

        board.placements[1].locked = true;
        QCOMPARE(withPlacementsFlipped(board, library(), {r2}, mm(0, 0)), board);
    }

    // The body of a part lying beside its pads goes to their other side, its
    // screw hole and its texts with it, the pins where they were, however
    // it is turned and on either side; twice gives the board back. A locked
    // part stays, and one over its pads, in two rows or of surface pads.
    void aLyingBodyIsMirroredOverItsPads()
    {
        Library lying = library();
        Footprint &footprint = lying.footprints[QStringLiteral("fp")];
        for (Pad &pad : footprint.pads)
            pad.at.y = 2 * MM;
        Pad screw = footprint.pads.first();
        screw.number.clear();
        screw.at = mm(0, 10);
        footprint.pads.append(screw);
        Graphic body;
        body.kind = GraphicKind::Rect;
        body.a = mm(-5, 4);
        body.b = mm(5, 14);
        Graphic plus;
        plus.kind = GraphicKind::Text;
        plus.text = QStringLiteral("+");
        plus.height = MM;
        plus.a = mm(-7, 2);
        footprint.graphics = {body, plus};
        QVERIFY(canBodyBeMirrored(footprint));

        Board board = twoPlacements();
        const ObjectId r2 = board.placements.at(1).id;
        for (const BoardSide side : {BoardSide::Top, BoardSide::Bottom}) {
            for (const int rotation : {0, 90, 180, 270}) {
                board.placements[1].side = side;
                board.placements[1].rotation = rotation;
                const Board mirrored = withBodiesMirrored(board, lying, {r2});
                const Placement &was = board.placements.at(1);
                const Placement &now = mirrored.placements.at(1);
                QVERIFY(now.bodyMirrored);
                QCOMPARE(mirrored.placements.at(0), board.placements.at(0));
                for (int i = 0; i < 2; ++i)
                    QCOMPARE(placedPadPoint(now, footprint.pads.at(i).at),
                             placedPadPoint(was, footprint.pads.at(i).at));
                // The screw hole as far off the row on its other side.
                QCOMPARE(placedPadPoint(now, screw.at), placedPadPoint(was, mm(0, -6)));
                // The value, 3 mm below the point on the board, mirrored too.
                const bool level = rotation % 180 == 0;
                const Point row = placedPadPoint(was, mm(0, 2));
                const Point text = was.at + was.valueAt;
                QCOMPARE(now.at + now.valueAt, level ? Point({text.x, 2 * row.y - text.y})
                                                     : Point({2 * row.x - text.x, text.y}));
                QCOMPARE(withBodiesMirrored(mirrored, lying, {r2}), board);
            }
        }
        board.placements[1].locked = true;
        QCOMPARE(withBodiesMirrored(board, lying, {r2}), board);
        board.placements[1].locked = false;

        Footprint standing = footprint;
        standing.graphics[0].a = mm(-5, 1);
        QVERIFY(!canBodyBeMirrored(standing));
        Footprint twoRows = footprint;
        twoRows.pads[2].number = QStringLiteral("3");
        QVERIFY(!canBodyBeMirrored(twoRows));
        Footprint surface = footprint;
        surface.pads[0].hole = 0;
        QVERIFY(!canBodyBeMirrored(surface));
        lying.footprints[QStringLiteral("fp")] = standing;
        QCOMPARE(withBodiesMirrored(board, lying, {r2}), board);
        QVERIFY(!canBodiesBeMirrored(board, lying, {r2}));
    }

    // R1's designator, at (0, -3), moved up to (0, -8): with its line, the
    // silkscreen joins the bottom of the text to the part's point.
    void aTextWithItsLineIsJoinedToThePart()
    {
        Placement r1 = twoPlacements().placements.at(0);
        r1.refAt = mm(0, -8);
        QVERIFY(leaderLine(r1, ComponentText::Designator).isNull());
        r1.refLine = true;
        const QLineF line = leaderLine(r1, ComponentText::Designator);
        QVERIFY(!line.isNull());
        QCOMPARE(line.p2(), QPointF(0, 0));
        QCOMPARE(line.p1(), QPointF(0, placementTextRect(r1, ComponentText::Designator).bottom()));
        // On the part, or hidden: no line.
        r1.refAt = mm(0, 0);
        QVERIFY(leaderLine(r1, ComponentText::Designator).isNull());
        r1.refAt = mm(0, -8);
        r1.showRef = false;
        QVERIFY(leaderLine(r1, ComponentText::Designator).isNull());
    }

    void aLockedPlacementStaysButItsTextMoves()
    {
        const Board board = twoPlacements();
        const ObjectId r1 = board.placements.at(0).id;
        const ObjectId r2 = board.placements.at(1).id;
        QVERIFY(!arePlacementsLocked(board, {r1}));
        const Board locked = withPlacementsLocked(board, {r1}, true);
        QVERIFY(arePlacementsLocked(locked, {r1}));
        QVERIFY(!arePlacementsLocked(locked, {r1, r2}));
        QVERIFY(!arePlacementsLocked(locked, {}));
        const QSet<ObjectId> both = {r1, r2};
        const Board moved = withPlacementsMoved(locked, both, mm(1, 1));
        QCOMPARE(moved.placements.at(0).at, mm(0, 0));
        QCOMPARE(moved.placements.at(1).at, mm(21, 11));
        const Board turned = withPlacementsRotated(locked, both, mm(0, 0));
        QCOMPARE(turned.placements.at(0), locked.placements.at(0));
        const Board text =
            withPlacementTextMoved(locked, PlacementText{r1, ComponentText::Designator}, mm(2, 0));
        QCOMPARE(text.placements.at(0).refAt, mm(2, -3));
        QCOMPARE(text.placements.at(0).at, mm(0, 0));
        QCOMPARE(withPlacementsLocked(locked, {r1}, false), board);
    }

    // Packed to the right of the outline and of the rest, from the top of
    // the outline down, on the grid; packing them again leaves them there.
    void placementsArePackedOffTheBoard()
    {
        Board board = twoPlacements();
        board.outline = {OutlineCorner{mm(-10, -10), 0}, OutlineCorner{mm(30, -10), 0},
                         OutlineCorner{mm(30, 20), 0}, OutlineCorner{mm(-10, 20), 0}};
        const ObjectId r1 = board.placements.at(0).id;
        const Coord grid = 1270000;
        const Board packed = withPlacementsPacked(board, library(), {r1}, grid);
        QCOMPARE(packed.placements.at(1), board.placements.at(1));
        const QRectF moved = placementRect(packed.placements.at(0), library());
        QVERIFY(moved.left() >= 30 + nmToMm(NEW_PLACEMENT_GAP) - nmToMm(grid));
        QVERIFY(moved.top() >= -10 - nmToMm(grid));
        QCOMPARE(packed.placements.at(0).at.x % grid, Coord(0));
        QCOMPARE(packed.placements.at(0).at.y % grid, Coord(0));
        QCOMPARE(withPlacementsPacked(packed, library(), {r1}, grid), packed);
        // Nothing to pack, nothing moves.
        QCOMPARE(withPlacementsPacked(board, library(), {}, grid), board);
    }

    void holesAreFoundAtAPointAndInsideARectangle()
    {
        Board board;
        board.holes = {newHole(mm(0, 0), 3 * MM), newHole(mm(20, 0), MM / 2)};
        // Plated, the first takes its ring too: 3 + 2 * 1 mm across.
        board = withHolesPlated(board, {board.holes.at(0).id}, true);
        const ObjectId big = board.holes.at(0).id;
        const ObjectId small = board.holes.at(1).id;
        QCOMPARE(holeAt(board, QPointF(2.4, 0), 0.1), big);
        QVERIFY(holeAt(board, QPointF(2.6, 0), 0.1).isNull());
        // A small hole is found within the reach of its middle.
        QCOMPARE(holeAt(board, QPointF(20.8, 0), 1.0), small);
        QVERIFY(holeAt(board, QPointF(20.8, 0), 0.1).isNull());
        // The one placed last of two on one place.
        board.holes.append(newHole(mm(0, 0), MM));
        QCOMPARE(holeAt(board, QPointF(0, 0), 0.1), board.holes.at(2).id);
        // Only what lies wholly inside, ring included.
        QCOMPARE(holesInside(board, QRectF(-2.6, -2.6, 5.2, 5.2)),
                 QSet<ObjectId>({big, board.holes.at(2).id}));
        QCOMPARE(holesInside(board, QRectF(-2.4, -2.4, 4.8, 4.8)),
                 QSet<ObjectId>{board.holes.at(2).id});
    }

    void holesAreEdited()
    {
        Board board;
        board.holes = {newHole(mm(0, 0), 3 * MM), newHole(mm(10, 0), 3 * MM)};
        const ObjectId first = board.holes.at(0).id;
        const ObjectId second = board.holes.at(1).id;
        QVERIFY(first != second);
        QCOMPARE(board.holes.at(0).plated, false);
        QCOMPARE(board.holes.at(0).ring, Coord(0));

        const Board moved = withHolesMoved(board, {first}, mm(1, 2));
        QCOMPARE(moved.holes.at(0).at, mm(1, 2));
        QCOMPARE(moved.holes.at(1).at, mm(10, 0));

        const Board drilled = withHolesDrill(board, {second}, 4 * MM);
        QCOMPARE(drilled.holes.at(0).drill, 3 * MM);
        QCOMPARE(drilled.holes.at(1).drill, 4 * MM);

        // Plating gives a ring to a hole without one and keeps one already set.
        Board plated = withHolesPlated(board, {first}, true);
        QCOMPARE(plated.holes.at(0).ring, DEFAULT_HOLE_RING);
        QVERIFY(areHolesPlated(plated, {first}));
        QVERIFY(!areHolesPlated(plated, {first, second}));
        QVERIFY(!areHolesPlated(plated, {}));
        // A ring goes on any hole, plated or not.
        plated = withHolesRing(plated, {first, second}, MM / 2);
        QCOMPARE(plated.holes.at(0).ring, MM / 2);
        QCOMPARE(plated.holes.at(1).ring, MM / 2);
        QCOMPARE(withHolesPlated(plated, {first}, true).holes.at(0).ring, MM / 2);
        // Plating taken off takes the ring and its net with it.
        plated.holes[0].net = QStringLiteral("GND");
        const Board unplated = withHolesPlated(plated, {first}, false);
        QVERIFY(!unplated.holes.at(0).plated);
        QCOMPARE(unplated.holes.at(0).ring, Coord(0));
        QVERIFY(unplated.holes.at(0).net.isEmpty());
        // A ring of 0 goes off a hole without plating, with its net, and
        // stays on a plated one.
        Board ringless = withHolesRing(unplated, {first, second}, 0);
        QCOMPARE(ringless, board);
        ringless = withHolesRing(plated, {first, second}, 0);
        QCOMPARE(ringless.holes.at(0), plated.holes.at(0));
        QCOMPARE(ringless.holes.at(1).ring, Coord(0));
        // Any width fits, a thin one too; none fits only a hole without plating.
        QVERIFY(takesRing(plated.holes.at(1), 1));
        QVERIFY(takesRing(plated.holes.at(1), 0));
        QVERIFY(!takesRing(plated.holes.at(0), 0));
        QCOMPARE(withHolesRing(plated, {second}, MM).holes.at(1).ring, MM);

        const Board fewer = withoutHoles(board, {first});
        QCOMPARE(fewer.holes.size(), 1);
        QCOMPARE(fewer.holes.at(0).id, second);
    }

    void padSidesAndNets()
    {
        Board board;
        board.holes = {newHole(mm(0, 0), 3 * MM), newHole(mm(10, 0), 3 * MM)};
        const ObjectId first = board.holes.at(0).id;
        const ObjectId second = board.holes.at(1).id;
        const QSet<ObjectId> both = {first, second};
        // Only a hole with a pad takes a net.
        board = withHolesRing(board, {first}, MM);
        Board netted = withHolesNet(board, both, QStringLiteral("GND"));
        QCOMPARE(netted.holes.at(0).net, QStringLiteral("GND"));
        QCOMPARE(netted.holes.at(1).net, QString());
        // The side goes on a hole without plating; plating puts it back on both.
        Board sided = withHolesPadSides(netted, both, CopperSides::Bottom);
        QVERIFY(sided.holes.at(0).padSides == CopperSides::Bottom);
        sided = withHolesPlated(sided, {first}, true);
        QVERIFY(sided.holes.at(0).padSides == CopperSides::Both);
        QCOMPARE(withHolesPadSides(sided, {first}, CopperSides::Top), sided);
        // A locked hole keeps them.
        const Board locked = withHolesLocked(netted, {first}, true);
        QCOMPARE(withHolesNet(locked, both, QString()), locked);
        QCOMPARE(withHolesPadSides(locked, {first}, CopperSides::Top), locked);
    }

    void lockedHolesStay()
    {
        Board board;
        board.holes = {newHole(mm(0, 0), 3 * MM), newHole(mm(10, 0), 3 * MM)};
        const ObjectId first = board.holes.at(0).id;
        const ObjectId second = board.holes.at(1).id;
        const QSet<ObjectId> both = {first, second};
        QVERIFY(!areHolesLocked(board, both));
        const Board locked = withHolesLocked(board, {first}, true);
        QVERIFY(areHolesLocked(locked, {first}));
        QVERIFY(!areHolesLocked(locked, both));
        QVERIFY(!areHolesLocked(locked, {}));

        // Every change passes the locked one by and reaches the other.
        const Board moved = withHolesMoved(locked, both, mm(1, 1));
        QCOMPARE(moved.holes.at(0), locked.holes.at(0));
        QCOMPARE(moved.holes.at(1).at, mm(11, 1));
        const Board drilled = withHolesDrill(locked, both, 4 * MM);
        QCOMPARE(drilled.holes.at(0), locked.holes.at(0));
        QCOMPARE(drilled.holes.at(1).drill, 4 * MM);
        const Board plated = withHolesRing(withHolesPlated(locked, both, true), both, MM / 2);
        QCOMPARE(plated.holes.at(0), locked.holes.at(0));
        QCOMPARE(plated.holes.at(1).ring, MM / 2);
        const Board fewer = withoutHoles(locked, both);
        QCOMPARE(fewer.holes.size(), 1);
        QCOMPARE(fewer.holes.at(0).id, first);
        QCOMPARE(withHolesLocked(locked, {first}, false), board);
    }

    // A locked area is not moved, reshaped or taken off; the other one is.
    void lockedZonesStay()
    {
        Board board;
        board.zones = {newSlot({mm(0, 0), mm(5, 0), mm(5, 2)}),
                       newKeepOut({mm(10, 0), mm(15, 0), mm(15, 2)})};
        const ObjectId first = board.zones.at(0).id;
        const ObjectId second = board.zones.at(1).id;
        const QSet<ObjectId> both = {first, second};
        QVERIFY(!areZonesLocked(board, both));
        const Board locked = withZonesLocked(board, {first}, true);
        QVERIFY(areZonesLocked(locked, {first}));
        QVERIFY(!areZonesLocked(locked, both));
        QVERIFY(!areZonesLocked(locked, {}));

        const Board moved = withZonesMoved(locked, both, mm(1, 1));
        QCOMPARE(moved.zones.at(0), locked.zones.at(0));
        QCOMPARE(moved.zones.at(1).points.first(), mm(11, 1));
        const QList<OutlineCorner> corners = sharpOutline({mm(0, 0), mm(6, 0), mm(6, 2)});
        QCOMPARE(withZoneCorners(locked, first, corners), locked);
        const Board fewer = withoutZones(locked, both);
        QCOMPARE(fewer.zones.size(), 1);
        QCOMPARE(fewer.zones.at(0).id, first);
        QCOMPARE(withZonesLocked(locked, {first}, false), board);
    }

    void boardTexts()
    {
        Board board;
        board.graphics.append(newBoardText(mm(10, 0), QStringLiteral("WIDE TEXT"), MM * 254 / 100,
                                           BoardSide::Top));
        // A drawing of another kind is left alone.
        BoardGraphic line;
        line.id = newObjectId();
        line.graphic = Graphic();
        line.graphic.b = mm(5, 0);
        board.graphics.append(line);
        const ObjectId text = board.graphics.at(0).id;
        const QSet<ObjectId> both = {text, line.id};
        QCOMPARE(boardTextsOf(board, both), QSet<ObjectId>{text});

        const BoardLayerSet all = BoardLayerSet::all();
        const QRectF rect = boardGraphicRect(board.graphics.at(0));
        QVERIFY(rect.width() > rect.height());
        // Across the end of the text, which is wider than high.
        const QPointF nearEnd(rect.right() - 0.2, rect.center().y());
        QCOMPARE(boardTextAt(board, nearEnd, 0, all), text);
        QCOMPARE(boardTextAt(board, nearEnd, 0, BoardLayerSet()), ObjectId());
        QCOMPARE(boardTextsInside(board, rect.adjusted(-1, -1, 1, 1), all), QSet<ObjectId>{text});

        // Turned about its anchor it stands upright: its end now below.
        const Board turned = withBoardTextsRotated(board, both, mm(10, 0));
        QCOMPARE(turned.graphics.at(0).rotation, 90);
        QCOMPARE(turned.graphics.at(0).graphic.a, mm(10, 0));
        QCOMPARE(turned.graphics.at(1), board.graphics.at(1));
        QCOMPARE(boardTextAt(turned, nearEnd, 0, all), ObjectId());
        const QRectF upright = boardGraphicRect(turned.graphics.at(0));
        QVERIFY(upright.height() > upright.width());
        QCOMPARE(boardTextAt(turned, QPointF(upright.center().x(), upright.bottom() - 0.2), 0, all),
                 text);
        Board round = turned;
        for (int i = 0; i < 3; ++i)
            round = withBoardTextsRotated(round, {text}, mm(10, 0));
        QCOMPARE(round, board);
        // About another point the anchor goes round it.
        QCOMPARE(withBoardTextsRotated(board, {text}, mm(0, 0)).graphics.at(0).graphic.a,
                 mm(0, 10));

        // Flipped: on the bottom, mirrored about the line through the centre,
        // its turn the other way; twice gives it back.
        const Board flipped = withBoardTextsFlipped(turned, {text}, mm(0, 0));
        QCOMPARE(flipped.graphics.at(0).side, BoardSide::Bottom);
        QCOMPARE(flipped.graphics.at(0).graphic.a, mm(-10, 0));
        QCOMPARE(flipped.graphics.at(0).rotation, 270);
        QCOMPARE(withBoardTextsFlipped(flipped, {text}, mm(0, 0)), turned);
        // Put on a side, it stays where it is; on its own side nothing changes.
        const Board bottom = withBoardTextsSide(turned, {text}, BoardSide::Bottom);
        QCOMPARE(bottom.graphics.at(0).side, BoardSide::Bottom);
        QCOMPARE(bottom.graphics.at(0).graphic.a, mm(10, 0));
        QCOMPARE(withBoardTextsSide(turned, {text}, BoardSide::Top), turned);

        QCOMPARE(withBoardTextsMoved(board, both, mm(1, 2)).graphics.at(0).graphic.a, mm(11, 2));
        QCOMPARE(withBoardTextsHeight(board, both, MM).graphics.at(0).graphic.height, MM);
        QCOMPARE(withBoardText(board, text, QStringLiteral("B")).graphics.at(0).graphic.text,
                 QStringLiteral("B"));
        const Board fewer = withoutBoardTexts(board, both);
        QCOMPARE(fewer.graphics.size(), 1);
        QCOMPARE(fewer.graphics.at(0).id, line.id);
    }

    void piecesCopied()
    {
        Board board = twoPlacements();
        MountingHole hole = newHole(mm(10, 10), 3 * MM);
        hole.locked = true;
        hole.ring = MM;
        hole.net = QStringLiteral("GND");
        board.holes.append(hole);
        board.graphics.append(
            newBoardText(mm(20, 10), QStringLiteral("T"), 2 * MM, BoardSide::Bottom));
        const ObjectId text = board.graphics.at(0).id;
        // Placements are left out; the locked hole is copied about the centre,
        // its copy unlocked and on no net.
        const Board piece = boardPiece(
            board, {hole.id, text, board.placements.at(0).id}, mm(15, 10));
        QVERIFY(piece.placements.isEmpty());
        QCOMPARE(piece.holes.size(), 1);
        QCOMPARE(piece.holes.at(0).at, mm(-5, 0));
        QVERIFY(!piece.holes.at(0).locked);
        QCOMPARE(piece.holes.at(0).net, QString());
        QCOMPARE(piece.holes.at(0).ring, MM);
        QCOMPARE(piece.graphics.at(0).graphic.a, mm(5, 0));
        QCOMPARE(pieceIds(piece), (QSet<ObjectId>{hole.id, text}));
        QVERIFY(boardPieceBounds(piece).contains(QPointF(-5, 0)));
        QVERIFY(boardPieceBounds(Board()).isNull());

        // Put somewhere, with new ids, beside what the board has.
        const Board placed = placedPiece(piece, mm(1, 1));
        QCOMPARE(placed.holes.at(0).at, mm(-4, 1));
        QCOMPARE(placed.graphics.at(0).graphic.a, mm(6, 1));
        QCOMPARE(placed.graphics.at(0).side, BoardSide::Bottom);
        QVERIFY(!pieceIds(placed).intersects(pieceIds(piece)));
        const Board more = withPiece(board, placed);
        QCOMPARE(more.holes.size(), 2);
        QCOMPARE(more.graphics.size(), 2);
        QCOMPARE(more.placements, board.placements);
    }

    void offeredText()
    {
        TitleBlock block;
        QCOMPARE(offeredBoardText(block), QString());
        block.title = QStringLiteral(" Amplifier ");
        block.date = QStringLiteral("2026-11-29");
        QCOMPARE(offeredBoardText(block), QStringLiteral("Amplifier-20261129"));
        block.revision = QStringLiteral("B");
        QCOMPARE(offeredBoardText(block), QStringLiteral("Amplifier-rev.B-20261129"));
        block.title.clear();
        QCOMPARE(offeredBoardText(block), QStringLiteral("rev.B-20261129"));
    }
};

QTEST_APPLESS_MAIN(TestBoardEdit)
#include "test_boardedit.moc"
