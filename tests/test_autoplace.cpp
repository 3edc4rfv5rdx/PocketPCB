#include "autoplace.h"

#include "boardedit.h"
#include "drc.h"
#include "outline.h"
#include "paint.h"
#include "ratsnest.h"

#include <QtTest>

using namespace ppcb;

namespace {

Point mm(double x, double y)
{
    return Point{mmToNm(x), mmToNm(y)};
}

// A footprint "fp" with pads "1" at (-2.54, 0) and "2" at (2.54, 0) mm,
// 1.6 mm round, through the board; a part "conn" on it that is a
// connector, and a part "res" that is not.
Library library()
{
    Footprint footprint;
    Pad pad;
    pad.number = QStringLiteral("1");
    pad.at = mm(-2.54, 0);
    pad.sizeX = mmToNm(1.6);
    pad.sizeY = mmToNm(1.6);
    pad.hole = mmToNm(0.8);
    footprint.pads.append(pad);
    pad.number = QStringLiteral("2");
    pad.at = mm(2.54, 0);
    footprint.pads.append(pad);
    Library result;
    result.footprints.insert(QStringLiteral("fp"), footprint);
    Part connector;
    connector.connector = true;
    connector.footprints = {QStringLiteral("fp")};
    result.parts.insert(QStringLiteral("conn"), connector);
    Part resistor;
    resistor.footprints = {QStringLiteral("fp")};
    result.parts.insert(QStringLiteral("res"), resistor);
    return result;
}

// A board 40 by 30 mm with its top left corner at the origin.
Design emptyBoard()
{
    Design design = newDesign(QStringLiteral("t"));
    design.library = library();
    design.board.outline = rectangleOutline(Point(), mmToNm(40), mmToNm(30));
    return design;
}

// A placement of 'part' at 'at' with pads on 'net1' and 'net2', and its
// component on the first sheet.
ObjectId addPart(Design &design, const QString &designator, const QString &part, const Point &at,
                 const QString &net1, const QString &net2)
{
    Component component;
    component.id = newObjectId();
    component.part = part;
    component.footprint = QStringLiteral("fp");
    component.designator = designator;
    design.schematic.sheets[0].components.append(component);
    Placement placement;
    placement.id = newObjectId();
    placement.component = component.id;
    placement.footprint = QStringLiteral("fp");
    placement.designator = designator;
    placement.at = at;
    placement.padNets = {{QStringLiteral("1"), net1}, {QStringLiteral("2"), net2}};
    design.board.placements.append(placement);
    return placement.id;
}

const Placement &placementOf(const Board &board, const ObjectId &id)
{
    for (const Placement &placement : board.placements) {
        if (placement.id == id)
            return placement;
    }
    static const Placement none;
    return none;
}

QRectF boardRect()
{
    return QRectF(0, 0, 40, 30);
}

bool onBoard(const Board &board, const Library &library, const ObjectId &id)
{
    return boardRect().contains(placementBodyRect(placementOf(board, id), library));
}

// The board's grid holds every pad 1 of the parts 'ids'.
bool padsOnGrid(const Board &board, const Library &library, const QSet<ObjectId> &ids, Coord step)
{
    for (const ObjectId &id : ids) {
        const Point pad = placementGridPoint(placementOf(board, id), library);
        if (pad.x % step != 0 || pad.y % step != 0)
            return false;
    }
    return true;
}

} // namespace

class TestAutoplace : public QObject
{
    Q_OBJECT

private slots:
    // Without a choice, the parts beside the board are placed and those on
    // it stay; a locked one stays wherever it is.
    void partsToPlaceOutside()
    {
        Design design = emptyBoard();
        const ObjectId inside = addPart(design, QStringLiteral("R1"), QStringLiteral("res"),
                                        mm(20.32, 15.24), QStringLiteral("A"), QStringLiteral("B"));
        const ObjectId outside = addPart(design, QStringLiteral("R2"), QStringLiteral("res"),
                                         mm(60.96, 15.24), QStringLiteral("A"), QStringLiteral("B"));
        const ObjectId across = addPart(design, QStringLiteral("R3"), QStringLiteral("res"),
                                        mm(40.64, 15.24), QStringLiteral("A"), QStringLiteral("B"));
        const ObjectId locked = addPart(design, QStringLiteral("R4"), QStringLiteral("res"),
                                        mm(60.96, 25.4), QStringLiteral("A"), QStringLiteral("B"));
        design.board.placements.last().locked = true;
        const QSet<ObjectId> parts = partsToPlace(design, {});
        QCOMPARE(parts, (QSet<ObjectId>{outside, across}));
        Q_UNUSED(inside);
        Q_UNUSED(locked);
    }

    // With a choice, the parts chosen are placed, on the board or not,
    // except a locked one, and the parts beside the board with them.
    void partsToPlaceChosen()
    {
        Design design = emptyBoard();
        const ObjectId inside = addPart(design, QStringLiteral("R1"), QStringLiteral("res"),
                                        mm(20.32, 15.24), QStringLiteral("A"), QStringLiteral("B"));
        const ObjectId outside = addPart(design, QStringLiteral("R2"), QStringLiteral("res"),
                                         mm(60.96, 15.24), QStringLiteral("A"), QStringLiteral("B"));
        addPart(design, QStringLiteral("R4"), QStringLiteral("res"), mm(30.48, 15.24),
                QStringLiteral("A"), QStringLiteral("B"));
        const ObjectId locked = addPart(design, QStringLiteral("R3"), QStringLiteral("res"),
                                        mm(10.16, 7.62), QStringLiteral("A"), QStringLiteral("B"));
        design.board.placements.last().locked = true;
        QCOMPARE(partsToPlace(design, {inside, locked}), (QSet<ObjectId>{inside, outside}));
    }

    // A board without an outline is left as it is.
    void noOutline()
    {
        Design design = emptyBoard();
        design.board.outline.clear();
        addPart(design, QStringLiteral("R1"), QStringLiteral("res"), mm(60.96, 15.24),
                QStringLiteral("A"), QStringLiteral("B"));
        const AutoplaceResult result = autoplaced(design, {});
        QCOMPARE(result.board, design.board);
        QCOMPARE(result.placed, 0);
    }

    // Parts beside the board land inside it, clear of one another, their
    // pads 1 on the grid; the part that was on the board stays.
    void placesInside()
    {
        Design design = emptyBoard();
        const ObjectId fixed = addPart(design, QStringLiteral("R1"), QStringLiteral("res"),
                                       mm(20.32, 15.24), QStringLiteral("A"), QStringLiteral("B"));
        QSet<ObjectId> placed;
        for (int i = 0; i < 4; ++i)
            placed.insert(addPart(design, QStringLiteral("R%1").arg(i + 2), QStringLiteral("res"),
                                  mm(60.96, 5.08 * i), QStringLiteral("N%1").arg(i),
                                  i % 2 == 0 ? QStringLiteral("A") : QStringLiteral("B")));
        const AutoplaceResult result = autoplaced(design, {});
        QCOMPARE(result.placed, 4);
        QCOMPARE(result.left, 0);
        QVERIFY(!result.stopped);
        QCOMPARE(placementOf(result.board, fixed), placementOf(design.board, fixed));
        QSet<ObjectId> all = placed;
        all.insert(fixed);
        for (const ObjectId &id : std::as_const(all)) {
            QVERIFY(onBoard(result.board, design.library, id));
            for (const ObjectId &other : std::as_const(all)) {
                if (other == id)
                    continue;
                const QRectF a = placementBodyRect(placementOf(result.board, id), design.library);
                const QRectF b = placementBodyRect(placementOf(result.board, other), design.library);
                QVERIFY(!a.adjusted(-1.2, -1.2, 1.2, 1.2).intersects(b));
            }
        }
        QVERIFY(padsOnGrid(result.board, design.library, placed, design.project.boardGridStep));
    }

    // Two parts joined by two nets end up side by side, nearer than the
    // board is wide.
    void joinedPartsNear()
    {
        Design design = emptyBoard();
        const ObjectId a = addPart(design, QStringLiteral("R1"), QStringLiteral("res"),
                                   mm(60.96, 5.08), QStringLiteral("A"), QStringLiteral("B"));
        const ObjectId b = addPart(design, QStringLiteral("R2"), QStringLiteral("res"),
                                   mm(60.96, 15.24), QStringLiteral("A"), QStringLiteral("B"));
        const AutoplaceResult result = autoplaced(design, {});
        QCOMPARE(result.placed, 2);
        double length = 0;
        for (const RatsnestLine &line : ratsnest(result.board, design.library))
            length += QLineF(toMm(line.from), toMm(line.to)).length();
        QVERIFY2(length < 10, qPrintable(QString::number(length)));
        Q_UNUSED(a);
        Q_UNUSED(b);
    }

    // A connector goes to the edge of the board.
    void connectorAtEdge()
    {
        Design design = emptyBoard();
        addPart(design, QStringLiteral("R1"), QStringLiteral("res"), mm(60.96, 5.08),
                QStringLiteral("A"), QStringLiteral("B"));
        const ObjectId connector = addPart(design, QStringLiteral("X1"), QStringLiteral("conn"),
                                           mm(60.96, 15.24), QStringLiteral("A"),
                                           QStringLiteral("C"));
        const AutoplaceResult result = autoplaced(design, {});
        QCOMPARE(result.placed, 2);
        const QRectF rect = placementBodyRect(placementOf(result.board, connector), design.library);
        const double edge = std::min({rect.left(), rect.top(), 40 - rect.right(),
                                      30 - rect.bottom()});
        QVERIFY2(edge < 2.6, qPrintable(QString::number(edge)));
    }

    // The board follows the sheet: what is left of another there is left
    // of it here, and so up and down.
    void followsTheSheet()
    {
        Design design = emptyBoard();
        const ObjectId left = addPart(design, QStringLiteral("R1"), QStringLiteral("res"),
                                      mm(60.96, 5.08), QStringLiteral("A"), QStringLiteral("B"));
        const ObjectId right = addPart(design, QStringLiteral("R2"), QStringLiteral("res"),
                                       mm(60.96, 15.24), QStringLiteral("C"), QStringLiteral("D"));
        const ObjectId low = addPart(design, QStringLiteral("R3"), QStringLiteral("res"),
                                     mm(60.96, 25.4), QStringLiteral("E"), QStringLiteral("F"));
        QList<Component> &components = design.schematic.sheets[0].components;
        components[0].at = mm(0, 0);
        components[1].at = mm(100, 0);
        components[2].at = mm(50, 80);
        const AutoplaceResult result = autoplaced(design, {});
        QCOMPARE(result.placed, 3);
        const auto middle = [&](const ObjectId &id) {
            return placementBodyRect(placementOf(result.board, id), design.library).center();
        };
        QVERIFY(middle(left).x() < middle(right).x());
        QVERIFY(middle(left).y() < middle(low).y());
        QVERIFY(middle(right).y() < middle(low).y());
    }

    // What has no room is packed beside the board again.
    void leftWithoutRoom()
    {
        Design design = emptyBoard();
        design.board.outline = rectangleOutline(Point(), mmToNm(12), mmToNm(6));
        QSet<ObjectId> parts;
        for (int i = 0; i < 6; ++i)
            parts.insert(addPart(design, QStringLiteral("R%1").arg(i + 1), QStringLiteral("res"),
                                 mm(60.96, 5.08 * i), QStringLiteral("A"), QStringLiteral("B")));
        const AutoplaceResult result = autoplaced(design, {});
        QVERIFY(result.placed >= 1);
        QVERIFY(result.left >= 1);
        QCOMPARE(result.placed + result.left, 6);
        int outside = 0;
        for (const ObjectId &id : std::as_const(parts)) {
            const QRectF rect = placementBodyRect(placementOf(result.board, id), design.library);
            outside += rect.left() >= 12 ? 1 : 0;
        }
        QCOMPARE(outside, result.left);
    }

    // A part chosen on a board too small for it with the edge clearance
    // round it keeps the place it had instead of going beside the board.
    void chosenWithoutRoomStays()
    {
        Design design = emptyBoard();
        design.board.outline = rectangleOutline(Point(), mmToNm(7), mmToNm(2));
        const ObjectId id = addPart(design, QStringLiteral("R1"), QStringLiteral("res"),
                                    mm(3.5, 1), QStringLiteral("A"), QStringLiteral("B"));
        const AutoplaceResult result = autoplaced(design, {id});
        QCOMPARE(result.placed, 0);
        QCOMPARE(result.left, 0);
        QCOMPARE(placementOf(result.board, id), placementOf(design.board, id));
    }

    // Stopped before its turn, a part chosen on the board keeps its place.
    void chosenStaysWhenStopped()
    {
        Design design = emptyBoard();
        const ObjectId id = addPart(design, QStringLiteral("R1"), QStringLiteral("res"),
                                    mm(20.32, 15.24), QStringLiteral("A"), QStringLiteral("B"));
        const AutoplaceResult result =
            autoplaced(design, {id}, [](int, int) { return false; });
        QVERIFY(result.stopped);
        QCOMPARE(result.left, 0);
        QCOMPARE(placementOf(result.board, id), placementOf(design.board, id));
    }

    // A part keeps the clearance of the classes from a track that stays,
    // not only the rules' smaller one.
    void keepsTheClearanceOfTheClasses()
    {
        Design design = emptyBoard();
        design.project.rules.clearance = mmToNm(0.3);
        for (NetClass &netClass : design.project.netClasses)
            netClass.clearance = mmToNm(2);
        Track track;
        track.id = newObjectId();
        track.net = QStringLiteral("X");
        track.width = mmToNm(0.5);
        track.from = mm(0, 15.24);
        track.to = mm(40, 15.24);
        design.board.tracks.append(track);
        const ObjectId id = addPart(design, QStringLiteral("R1"), QStringLiteral("res"),
                                    mm(60.96, 5.08), QStringLiteral("A"), QStringLiteral("B"));
        Design placed = design;
        placed.board = autoplaced(design, {}).board;
        QVERIFY(onBoard(placed.board, design.library, id));
        for (const DrcProblem &problem : drcProblems(placed))
            QVERIFY2(problem.kind != DrcKind::Clearance, "too near the track");
    }

    // On a board big enough for the first search to step over every other
    // grid point, a part fits only at one it stepped over: it is placed
    // there, not left beside the board.
    void fitsBetweenTheCoarsePoints()
    {
        Design design = emptyBoard();
        design.board.outline = rectangleOutline(Point(), mmToNm(80), mmToNm(80));
        // Keep-outs above and below leave a strip 2 mm high, where pad 1
        // fits only at y 77.47, 61 steps of 1.27 down.
        const auto keepOut = [&design](double top, double bottom) {
            Zone zone;
            zone.id = newObjectId();
            zone.kind = ZoneKind::KeepOut;
            zone.sides = CopperSides::Both;
            zone.points = {mm(0, top), mm(80, top), mm(80, bottom), mm(0, bottom)};
            design.board.zones.append(zone);
        };
        keepOut(0, 76.47);
        keepOut(78.47, 80);
        const ObjectId id = addPart(design, QStringLiteral("R1"), QStringLiteral("res"),
                                    mm(101.6, 5.08), QStringLiteral("A"), QStringLiteral("B"));
        const AutoplaceResult result = autoplaced(design, {});
        QCOMPARE(result.placed, 1);
        QCOMPARE(result.left, 0);
        QCOMPARE(placementGridPoint(placementOf(result.board, id), design.library).y,
                 mmToNm(77.47));
    }

    // Each pad keeps the clearance of its own net's class: a part with one
    // pad on a net of a wide clearance may stand with its other pad nearer
    // a track. On a board 10 by 5 mm with a track down its right side,
    // only so does it fit.
    void eachPadKeepsTheClearanceOfItsOwnClass()
    {
        Design design = emptyBoard();
        design.board.outline = rectangleOutline(Point(), mmToNm(10), mmToNm(5));
        Project &project = design.project;
        QVERIFY(project.powerClass != project.defaultClass);
        project.rules.clearance = mmToNm(0.3);
        for (NetClass &netClass : project.netClasses)
            netClass.clearance = mmToNm(netClass.name == project.powerClass ? 3 : 0.3);
        project.classOfNet.insert(QStringLiteral("HV"), project.powerClass);
        // A symbol for the part, so that the schematic names the net of pad 1.
        Symbol symbol;
        Pin pin;
        pin.number = QStringLiteral("1");
        pin.at = mm(-5, 0);
        pin.side = PinSide::Left;
        symbol.pins.append(pin);
        pin.number = QStringLiteral("2");
        pin.at = mm(5, 0);
        pin.side = PinSide::Right;
        symbol.pins.append(pin);
        design.library.symbols.insert(QStringLiteral("two"), symbol);
        design.library.parts[QStringLiteral("res")].symbol = QStringLiteral("two");
        const ObjectId id = addPart(design, QStringLiteral("R1"), QStringLiteral("res"),
                                    mm(30.48, 20.32), QStringLiteral("HV"), QStringLiteral("LO"));
        Label label;
        label.id = newObjectId();
        label.text = QStringLiteral("HV");
        label.at = mm(-5, 0);
        design.schematic.sheets[0].labels.append(label);
        Track track;
        track.id = newObjectId();
        track.net = QStringLiteral("X");
        track.width = mmToNm(0.5);
        track.from = mm(9.5, 0);
        track.to = mm(9.5, 5);
        design.board.tracks.append(track);
        const AutoplaceResult result = autoplaced(design, {});
        QCOMPARE(result.placed, 1);
        Design placed = design;
        placed.board = result.board;
        QVERIFY(QRectF(0, 0, 10, 5).contains(
            placementBodyRect(placementOf(placed.board, id), design.library)));
        for (const DrcProblem &problem : drcProblems(placed))
            QVERIFY2(problem.kind != DrcKind::Clearance, "too near the track");
    }

    // A stop while the first part looks for its place is heeded there.
    void aStopIsHeededWhileAPlaceIsSought()
    {
        Design design = emptyBoard();
        addPart(design, QStringLiteral("R1"), QStringLiteral("res"), mm(60.96, 5.08),
                QStringLiteral("A"), QStringLiteral("B"));
        int asked = 0;
        const AutoplaceResult result =
            autoplaced(design, {}, [&asked](int, int) { return ++asked < 2; });
        QVERIFY(result.stopped);
        QCOMPARE(result.placed, 0);
    }

    // The tracks of a part placed again go; the other part keeps its place.
    void tracksOfPlacedGo()
    {
        Design design = emptyBoard();
        const ObjectId moved = addPart(design, QStringLiteral("R1"), QStringLiteral("res"),
                                       mm(10.16, 15.24), QStringLiteral("A"), QStringLiteral("B"));
        const ObjectId stays = addPart(design, QStringLiteral("R2"), QStringLiteral("res"),
                                       mm(30.48, 15.24), QStringLiteral("A"), QStringLiteral("C"));
        Track track;
        track.id = newObjectId();
        track.net = QStringLiteral("A");
        track.width = mmToNm(0.5);
        track.from = mm(7.62, 15.24);
        track.to = mm(27.94, 15.24);
        design.board.tracks.append(track);
        const AutoplaceResult result = autoplaced(design, {moved});
        QCOMPARE(result.placed, 1);
        QVERIFY(result.board.tracks.isEmpty());
        QCOMPARE(placementOf(result.board, stays), placementOf(design.board, stays));
    }

    // The same design gives the same board.
    void sameEveryTime()
    {
        Design design = emptyBoard();
        for (int i = 0; i < 5; ++i)
            addPart(design, QStringLiteral("R%1").arg(i + 1), QStringLiteral("res"),
                    mm(60.96, 5.08 * i), QStringLiteral("N%1").arg(i), QStringLiteral("N%1").arg(i + 1));
        QCOMPARE(autoplaced(design, {}).board, autoplaced(design, {}).board);
    }

    // The trials are limited by work, not time: the same board whether the
    // first trial is always cut off or none is (ADD/tofix7.md finding 7).
    void sameWhateverTheWork()
    {
        Design design = emptyBoard();
        for (int i = 0; i < 5; ++i)
            addPart(design, QStringLiteral("R%1").arg(i + 1), QStringLiteral("res"),
                    mm(60.96, 5.08 * i), QStringLiteral("N%1").arg(i), QStringLiteral("N%1").arg(i + 1));
        const TrialWork tiny{1, 1};
        const AutoplaceResult cut = autoplaced(design, {}, {}, tiny);
        const AutoplaceResult cutAgain = autoplaced(design, {}, {}, tiny);
        QCOMPARE(cut.board, cutAgain.board);
        QCOMPARE(cut.placed, cutAgain.placed);
        const TrialWork huge{qint64(1) << 40, qint64(1) << 40};
        QCOMPARE(autoplaced(design, {}, {}, huge).board, autoplaced(design, {}, {}, huge).board);
    }

    // Stopped at once, nothing is placed and every part stays beside the
    // board.
    void stopped()
    {
        Design design = emptyBoard();
        const ObjectId id = addPart(design, QStringLiteral("R1"), QStringLiteral("res"),
                                    mm(60.96, 5.08), QStringLiteral("A"), QStringLiteral("B"));
        const AutoplaceResult result =
            autoplaced(design, {}, [](int, int) { return false; });
        QVERIFY(result.stopped);
        QCOMPARE(result.placed, 0);
        QCOMPARE(result.left, 1);
        QVERIFY(!onBoard(result.board, design.library, id));
    }
};

QTEST_APPLESS_MAIN(TestAutoplace)
#include "test_autoplace.moc"
