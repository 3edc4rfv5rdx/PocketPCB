#include "drc.h"

#include <QtTest>

using namespace ppcb;

namespace {

const Coord MM = NM_PER_MM;

Point mm(double x, double y)
{
    return Point{mmToNm(x), mmToNm(y)};
}

// A design with a 40 x 40 mm board, copper on both sides, and rules of
// round numbers: clearance 0.3 mm, edge 0.5 mm, ring 0.2 mm, tracks from
// 0.3 mm, the default class asking for 0.5 mm tracks.
Design design()
{
    Design result = newDesign(QStringLiteral("t"));
    Rules &rules = result.project.rules;
    rules.clearance = mmToNm(0.3);
    rules.edgeClearance = mmToNm(0.5);
    rules.annularRing = mmToNm(0.2);
    rules.trackWidths = {mmToNm(0.3), mmToNm(0.5)};
    rules.drills = {mmToNm(0.8)};
    rules.drillsOnly = false;
    for (NetClass &netClass : result.project.netClasses) {
        netClass.clearance = mmToNm(0.3);
        netClass.trackWidth = mmToNm(0.5);
    }
    result.board.copper = CopperSides::Both;
    result.board.outline = {OutlineCorner{mm(0, 0), 0}, OutlineCorner{mm(40, 0), 0},
                            OutlineCorner{mm(40, 40), 0}, OutlineCorner{mm(0, 40), 0}};
    return result;
}

Track track(quint64 id, const QString &net, Point from, Point to, double width = 0.5,
            BoardSide side = BoardSide::Top)
{
    Track result;
    result.id = ObjectId{id};
    result.net = net;
    result.from = from;
    result.to = to;
    result.width = mmToNm(width);
    result.side = side;
    return result;
}

QList<DrcProblem> ofKind(const QList<DrcProblem> &problems, DrcKind kind)
{
    QList<DrcProblem> found;
    for (const DrcProblem &problem : problems) {
        if (problem.kind == kind)
            found.append(problem);
    }
    return found;
}

} // namespace

class TestDrc : public QObject
{
    Q_OBJECT

private slots:
    // Nothing on the board breaks nothing.
    void anEmptyBoardIsClean()
    {
        QVERIFY(drcProblems(design()).isEmpty());
    }

    // Two tracks of two nets: crossing is a short, near is a clearance
    // problem at the place between them, apart is fine; on two sides they
    // do not meet; of one net they may touch.
    void tracksOfTwoNetsKeepApart()
    {
        Design d = design();
        d.board.tracks = {track(1, QStringLiteral("A"), mm(5, 10), mm(30, 10)),
                          track(2, QStringLiteral("B"), mm(10, 5), mm(10, 20))};
        QList<DrcProblem> problems = drcProblems(d);
        QCOMPARE(ofKind(problems, DrcKind::Short).size(), 1);
        QCOMPARE(problems.first().kind, DrcKind::Short);
        QVERIFY(problems.first().error);
        QCOMPARE(problems.first().at, mm(10, 10));

        // 0.2 mm of room between their edges, 0.3 mm asked.
        d.board.tracks[1] = track(2, QStringLiteral("B"), mm(5, 10.7), mm(30, 10.7));
        problems = drcProblems(d);
        QCOMPARE(problems.size(), 1);
        QCOMPARE(problems.first().kind, DrcKind::Clearance);
        QCOMPARE(problems.first().actual, mmToNm(0.2));
        QCOMPARE(problems.first().required, mmToNm(0.3));
        QCOMPARE(problems.first().items.size(), 2);

        d.board.tracks[1] = track(2, QStringLiteral("B"), mm(5, 11), mm(30, 11));
        QVERIFY(drcProblems(d).isEmpty());
        d.board.tracks[1] =
            track(2, QStringLiteral("B"), mm(10, 5), mm(10, 20), 0.5, BoardSide::Bottom);
        QVERIFY(drcProblems(d).isEmpty());
        d.board.tracks[1] = track(2, QStringLiteral("A"), mm(10, 5), mm(10, 20));
        QVERIFY(drcProblems(d).isEmpty());

        // A check set off finds nothing, but a short is always found.
        d.board.tracks[1] = track(2, QStringLiteral("B"), mm(5, 10.7), mm(30, 10.7));
        d.project.rules.clearanceLevel = CheckLevel::Off;
        QVERIFY(drcProblems(d).isEmpty());
        d.board.tracks[1] = track(2, QStringLiteral("B"), mm(10, 5), mm(10, 20));
        QCOMPARE(ofKind(drcProblems(d), DrcKind::Short).size(), 1);
    }

    // A group of pins of a narrower class than its net's: its tracks are
    // held to the group's class, and a thin track from it to a pad of the
    // net outside it to the net's.
    void aGroupOfANarrowerClassIsHeldToIt()
    {
        // Net A, of no net of the schematic, is of the default class, here
        // 1 mm; the group's class is 0.5 mm.
        Design d = design();
        const QString narrower = d.project.powerClass;
        for (NetClass &netClass : d.project.netClasses) {
            if (netClass.name == d.project.defaultClass)
                netClass.trackWidth = MM;
        }
        Pad pad;
        pad.number = QStringLiteral("1");
        pad.sizeX = pad.sizeY = mmToNm(1.5);
        pad.hole = mmToNm(0.8);
        Footprint footprint;
        footprint.pads = {pad};
        d.library.footprints.insert(QStringLiteral("one"), footprint);
        const QList<Point> at = {mm(5, 10), mm(25, 10), mm(25, 30)};
        for (int i = 0; i < at.size(); ++i) {
            Placement placement;
            placement.id = ObjectId{quint64(10 + i)};
            placement.component = ObjectId{quint64(20 + i)};
            placement.footprint = QStringLiteral("one");
            placement.designator = QStringLiteral("U%1").arg(i + 1);
            placement.at = at.at(i);
            placement.padNets = {{QStringLiteral("1"), QStringLiteral("A")}};
            d.board.placements.append(placement);
        }
        d.project.pinGroups = {PinGroup{narrower,
                                        {PinRef{ObjectId{20}, QStringLiteral("1")},
                                         PinRef{ObjectId{21}, QStringLiteral("1")}}}};
        d.board.tracks = {track(1, QStringLiteral("A"), at.at(0), at.at(1)),
                          track(2, QStringLiteral("A"), at.at(1), at.at(2))};
        const QList<DrcProblem> widths = ofKind(drcProblems(d), DrcKind::ClassWidth);
        QCOMPARE(widths.size(), 1);
        QCOMPARE(widths.first().items.first().id, ObjectId{2});
        QCOMPARE(widths.first().required, MM);
    }

    // Copper near the edge or out of it; a hole without a pad keeps copper
    // off but shorts nothing.
    void edgeAndHolesKeepCopperOff()
    {
        Design d = design();
        d.board.tracks = {track(1, QStringLiteral("A"), mm(0.5, 5), mm(0.5, 20))};
        QList<DrcProblem> problems = drcProblems(d);
        QCOMPARE(problems.size(), 1);
        QCOMPARE(problems.first().kind, DrcKind::EdgeClearance);
        QVERIFY(!problems.first().error);
        QCOMPARE(problems.first().actual, mmToNm(0.25));
        d.board.tracks = {track(1, QStringLiteral("A"), mm(50, 5), mm(60, 5))};
        QCOMPARE(ofKind(drcProblems(d), DrcKind::EdgeClearance).first().actual, 0);

        d.board.tracks = {track(1, QStringLiteral("A"), mm(5, 20), mm(30, 20))};
        MountingHole hole;
        hole.id = ObjectId{9};
        hole.at = mm(20, 21.5);
        hole.drill = mmToNm(2);
        d.board.holes = {hole};
        problems = drcProblems(d);
        QCOMPARE(problems.size(), 1);
        QCOMPARE(problems.first().kind, DrcKind::Clearance);
        QCOMPARE(problems.first().items.at(1).kind, DrcItem::Kind::Hole);
        d.board.holes[0].at = mm(20, 20);
        QCOMPARE(ofKind(drcProblems(d), DrcKind::Short).size(), 0);
    }

    // Rings, widths and drills.
    void ringsWidthsAndDrills()
    {
        Design d = design();
        Via via;
        via.id = ObjectId{3};
        via.at = mm(20, 20);
        via.net = QStringLiteral("A");
        via.drill = mmToNm(0.8);
        via.size = mmToNm(1.0);
        d.board.vias = {via};
        d.board.tracks = {track(1, QStringLiteral("A"), mm(5, 5), mm(15, 5), 0.2),
                          track(2, QStringLiteral("A"), mm(5, 30), mm(15, 30), 0.4)};
        QList<DrcProblem> problems = drcProblems(d);
        const QList<DrcProblem> rings = ofKind(problems, DrcKind::AnnularRing);
        QCOMPARE(rings.size(), 1);
        QCOMPARE(rings.first().actual, mmToNm(0.1));
        QCOMPARE(ofKind(problems, DrcKind::MinimumWidth).size(), 1);
        QCOMPARE(ofKind(problems, DrcKind::MinimumWidth).first().items.first().id, ObjectId{1});
        QCOMPARE(ofKind(problems, DrcKind::ClassWidth).size(), 1);
        QCOMPARE(ofKind(problems, DrcKind::ClassWidth).first().items.first().id, ObjectId{2});
        // Errors come first.
        QCOMPARE(problems.first().kind, DrcKind::MinimumWidth);
        QVERIFY(ofKind(problems, DrcKind::DrillNotInSet).isEmpty());

        d.board.vias[0].drill = mmToNm(0.6);
        d.project.rules.drillsOnly = true;
        const QList<DrcProblem> drills = ofKind(drcProblems(d), DrcKind::DrillNotInSet);
        QCOMPARE(drills.size(), 1);
        QCOMPARE(drills.first().actual, mmToNm(0.6));
        QCOMPARE(drills.first().count, 1);
    }

    // With only the drills of the set, a ring is measured round the hole as
    // it is drilled: a pad 1.5 mm across with a hole of 0.85 mm, drilled
    // 1.0 mm, keeps a ring of 0.25 mm, not 0.325 mm; and a hole without a
    // ring keeps copper off as drilled.
    void ringsAreMeasuredAsDrilled()
    {
        Design d = design();
        d.project.rules.annularRing = mmToNm(0.3);
        d.project.rules.drills = {mmToNm(0.8), mmToNm(1.0)};
        Pad pad;
        pad.number = QStringLiteral("1");
        pad.sizeX = pad.sizeY = mmToNm(1.5);
        pad.hole = mmToNm(0.85);
        Footprint footprint;
        footprint.pads = {pad};
        d.library.footprints.insert(QStringLiteral("one"), footprint);
        Placement placement;
        placement.id = ObjectId{10};
        placement.footprint = QStringLiteral("one");
        placement.designator = QStringLiteral("U1");
        placement.at = mm(10, 10);
        d.board.placements = {placement};
        QVERIFY(ofKind(drcProblems(d), DrcKind::AnnularRing).isEmpty());
        d.project.rules.drillsOnly = true;
        const QList<DrcProblem> rings = ofKind(drcProblems(d), DrcKind::AnnularRing);
        QCOMPARE(rings.size(), 1);
        QCOMPARE(rings.first().actual, mmToNm(0.25));
        // At the ends of an oval hole, where the copper is thinner there.
        Pad &oval = d.library.footprints[QStringLiteral("one")].pads[0];
        oval.shape = PadShape::Oval;
        oval.sizeX = mmToNm(3.4);
        oval.sizeY = mmToNm(2);
        oval.hole = mmToNm(1);
        oval.holeLength = mmToNm(3);
        const QList<DrcProblem> ends = ofKind(drcProblems(d), DrcKind::AnnularRing);
        QCOMPARE(ends.size(), 1);
        QCOMPARE(ends.first().actual, mmToNm(0.2));

        // A hole of 0.85 mm drilled 1.0 mm: a track 0.5 mm wide 1 mm from its
        // middle clears it by 0.325 mm as drawn, 0.25 mm as drilled.
        d.board.placements.clear();
        MountingHole hole;
        hole.id = ObjectId{11};
        hole.at = mm(20, 20);
        hole.drill = mmToNm(0.85);
        d.board.holes = {hole};
        d.board.tracks = {track(1, QStringLiteral("A"), mm(15, 21), mm(25, 21))};
        QCOMPARE(ofKind(drcProblems(d), DrcKind::Clearance).size(), 1);
        d.project.rules.drillsOnly = false;
        QVERIFY(ofKind(drcProblems(d), DrcKind::Clearance).isEmpty());
    }

    // The pads of one part are not checked against each other, those of
    // two are; a part wholly off the outline is one warning and nothing
    // else.
    void padsOfPartsAndPartsOffTheBoard()
    {
        Design d = design();
        Pad pad;
        pad.number = QStringLiteral("1");
        pad.sizeX = pad.sizeY = mmToNm(1.6);
        pad.hole = mmToNm(0.8);
        Pad near = pad;
        near.number = QStringLiteral("2");
        near.at = mm(1.5, 0);
        Footprint footprint;
        footprint.pads = {pad, near};
        d.library.footprints.insert(QStringLiteral("close"), footprint);
        Placement placement;
        placement.id = ObjectId{10};
        placement.footprint = QStringLiteral("close");
        placement.designator = QStringLiteral("U1");
        placement.at = mm(10, 10);
        placement.padNets = {{QStringLiteral("1"), QStringLiteral("A")},
                             {QStringLiteral("2"), QStringLiteral("B")}};
        d.board.placements = {placement};
        QVERIFY(drcProblems(d).isEmpty());

        Placement other = placement;
        other.id = ObjectId{11};
        other.designator = QStringLiteral("U2");
        other.at = mm(10, 11);
        other.padNets = {{QStringLiteral("1"), QStringLiteral("C")},
                         {QStringLiteral("2"), QStringLiteral("D")}};
        d.board.placements.append(other);
        const QList<DrcProblem> shorts = ofKind(drcProblems(d), DrcKind::Short);
        QVERIFY(!shorts.isEmpty());
        QCOMPARE(shorts.first().items.first().name, QStringLiteral("U1.1"));

        d.board.placements[1].at = mm(60, 10);
        const QList<DrcProblem> problems = drcProblems(d);
        QCOMPARE(problems.size(), 1);
        QCOMPARE(problems.first().kind, DrcKind::OffBoard);
        QCOMPARE(problems.first().name, QStringLiteral("U2"));
    }

    // A rectangular pad is checked by its corners, not as the round pad it
    // holds: a track at 45 degrees square to its diagonal, 1.2 mm from its
    // middle, clears a round pad 1.6 mm across by 0.15 mm but lies over the
    // corner of a square one; 1.45 mm off, it clears the round pad by 0.4 mm
    // and the corner by 0.07 mm only.
    void rectangularPadsAreCheckedByTheirCorners()
    {
        Design d = design();
        Pad pad;
        pad.number = QStringLiteral("1");
        pad.shape = PadShape::Rect;
        pad.sizeX = pad.sizeY = mmToNm(1.6);
        pad.hole = mmToNm(0.8);
        Footprint footprint;
        footprint.pads = {pad};
        d.library.footprints.insert(QStringLiteral("square"), footprint);
        Placement placement;
        placement.id = ObjectId{10};
        placement.footprint = QStringLiteral("square");
        placement.designator = QStringLiteral("U1");
        placement.at = mm(10, 10);
        placement.padNets = {{QStringLiteral("1"), QStringLiteral("A")}};
        d.board.placements = {placement};

        d.board.tracks = {track(1, QStringLiteral("B"), mm(9.434314, 12.262742),
                                mm(12.262742, 9.434314))};
        QCOMPARE(ofKind(drcProblems(d), DrcKind::Short).size(), 1);
        d.library.footprints[QStringLiteral("square")].pads[0].shape = PadShape::Circle;
        QVERIFY(ofKind(drcProblems(d), DrcKind::Short).isEmpty());
        QCOMPARE(ofKind(drcProblems(d), DrcKind::Clearance).size(), 1);

        d.board.tracks = {track(1, QStringLiteral("B"), mm(9.611091, 12.439518),
                                mm(12.439518, 9.611091))};
        QVERIFY(drcProblems(d).isEmpty());
        d.library.footprints[QStringLiteral("square")].pads[0].shape = PadShape::Rect;
        const QList<DrcProblem> near = ofKind(drcProblems(d), DrcKind::Clearance);
        QCOMPARE(near.size(), 1);
        QVERIFY(qAbs(near.first().actual - mmToNm(0.0686)) < mmToNm(0.001));
    }

    // A connection still to lay is a warning about its net.
    void unroutedConnectionsAreWarned()
    {
        Design d = design();
        WireLink link;
        link.id = ObjectId{4};
        link.from = mm(5, 5);
        link.to = mm(15, 5);
        link.net = QStringLiteral("A");
        link.drill = mmToNm(0.8);
        link.size = mmToNm(1.8);
        d.board.links = {link};
        // A link's two pads are one net and joined: nothing to report.
        QVERIFY(drcProblems(d).isEmpty());
        // A second link of the net, apart: one connection still to lay.
        link.id = ObjectId{5};
        link.from = mm(5, 25);
        link.to = mm(15, 25);
        d.board.links.append(link);
        const QList<DrcProblem> unrouted = ofKind(drcProblems(d), DrcKind::Unrouted);
        QCOMPARE(unrouted.size(), 1);
        QVERIFY(!unrouted.first().error);
        QCOMPARE(unrouted.first().name, QStringLiteral("A"));
    }

    // A track in a keep-out on its side, or over its edge, is an error;
    // one beside it, or on the other side, is not.
    void copperInAKeepOutIsAnError()
    {
        Design d = design();
        Zone keepOut;
        keepOut.id = ObjectId{9};
        keepOut.kind = ZoneKind::KeepOut;
        keepOut.sides = CopperSides::Top;
        keepOut.points = {mm(10, 10), mm(20, 10), mm(20, 20), mm(10, 20)};
        d.board.zones = {keepOut};
        d.board.tracks = {track(1, QStringLiteral("A"), mm(5, 15), mm(15, 15)),
                          track(2, QStringLiteral("A"), mm(5, 9.9), mm(15, 9.9)),
                          track(3, QStringLiteral("A"), mm(5, 5), mm(15, 5)),
                          track(4, QStringLiteral("A"), mm(12, 12), mm(12, 18), 0.5,
                                BoardSide::Bottom)};
        const QList<DrcProblem> found = ofKind(drcProblems(d), DrcKind::KeepOut);
        QCOMPARE(found.size(), 2);
        for (const DrcProblem &problem : found) {
            QVERIFY(problem.error);
            QCOMPARE(problem.items.size(), 2);
            QCOMPARE(problem.items.at(1).id, ObjectId{9});
            QVERIFY(problem.items.first().id == ObjectId{1}
                    || problem.items.first().id == ObjectId{2});
        }
    }

    // Copper areas of two nets that overlap on one side are an error about
    // both; of one net, or on two sides, they are not.
    void overlappingAreasOfTwoNetsAreAnError()
    {
        Design d = design();
        Zone first;
        first.id = ObjectId{8};
        first.net = QStringLiteral("A");
        first.points = {mm(5, 5), mm(20, 5), mm(20, 20), mm(5, 20)};
        Zone second = first;
        second.id = ObjectId{9};
        second.net = QStringLiteral("B");
        second.points = {mm(15, 5), mm(30, 5), mm(30, 20), mm(15, 20)};
        d.board.zones = {first, second};
        const QList<DrcProblem> found = drcProblems(d);
        QCOMPARE(found.size(), 1);
        QCOMPARE(found.first().kind, DrcKind::AreasOverlap);
        QVERIFY(found.first().error);
        QCOMPARE(found.first().items.size(), 2);
        QCOMPARE(found.first().items.at(0).id, ObjectId{8});
        QCOMPARE(found.first().items.at(1).id, ObjectId{9});
        QCOMPARE(found.first().at, mm(17.5, 12.5));

        d.board.zones[1].net = QStringLiteral("A");
        QVERIFY(drcProblems(d).isEmpty());
        d.board.zones[1].net = QStringLiteral("B");
        d.board.zones[1].sides = CopperSides::Bottom;
        QVERIFY(drcProblems(d).isEmpty());
    }

    // A slot is the board's edge too: copper keeps the edge clearance off
    // it and is off the board inside it; a slot narrower than a mill, or
    // not wholly inside the outline, is told.
    void slotsAreEdgesOfTheBoard()
    {
        Design d = design();
        Zone slot;
        slot.id = ObjectId{9};
        slot.kind = ZoneKind::Slot;
        slot.sides = CopperSides::Both;
        slot.points = {mm(10, 10), mm(30, 10), mm(30, 12), mm(10, 12)};
        d.board.zones = {slot};
        QVERIFY(drcProblems(d).isEmpty());

        // 0.25 mm from the slot's edge, then across it.
        d.board.tracks = {track(1, QStringLiteral("A"), mm(5, 9.5), mm(35, 9.5))};
        QList<DrcProblem> problems = drcProblems(d);
        QCOMPARE(problems.size(), 1);
        QCOMPARE(problems.first().kind, DrcKind::EdgeClearance);
        QCOMPARE(problems.first().actual, mmToNm(0.25));
        d.board.tracks = {track(1, QStringLiteral("A"), mm(20, 5), mm(20, 20))};
        QCOMPARE(ofKind(drcProblems(d), DrcKind::EdgeClearance).first().actual, 0);
        d.board.tracks.clear();

        // 0.8 mm wide: narrower than a mill.
        d.board.zones[0].points = {mm(10, 10), mm(30, 10), mm(30, 10.8), mm(10, 10.8)};
        problems = drcProblems(d);
        QCOMPARE(problems.size(), 1);
        QCOMPARE(problems.first().kind, DrcKind::SlotWidth);
        QVERIFY(!problems.first().error);
        QCOMPARE(problems.first().actual, mmToNm(0.8));
        QCOMPARE(problems.first().required, SLOT_MIN_WIDTH);
        QCOMPARE(problems.first().items.first().id, ObjectId{9});

        // A step of 0.5 mm in its edge is no narrow place.
        d.board.zones[0].points = {mm(10, 10), mm(20, 10), mm(20, 10.5),
                                   mm(30, 10.5), mm(30, 14), mm(10, 14)};
        QVERIFY(drcProblems(d).isEmpty());

        // Over the outline, then off the board.
        d.board.zones[0].points = {mm(30, 10), mm(45, 10), mm(45, 12), mm(30, 12)};
        problems = drcProblems(d);
        QCOMPARE(problems.size(), 1);
        QCOMPARE(problems.first().kind, DrcKind::SlotOutside);
        QVERIFY(problems.first().error);
        d.board.zones[0].points = {mm(50, 10), mm(60, 10), mm(60, 12), mm(50, 12)};
        QCOMPARE(ofKind(drcProblems(d), DrcKind::SlotOutside).size(), 1);
    }
};

QTEST_GUILESS_MAIN(TestDrc)
#include "test_drc.moc"
