#include "versiondiff.h"

#include <QtTest>

using namespace ppcb;

namespace {

const Coord MM = NM_PER_MM;

Point mm(Coord x, Coord y)
{
    return Point{x * MM, y * MM};
}

// A part with pins "1" at (-5, 0) and "2" at (5, 0) mm.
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

Component part(const QString &designator, const Point &at)
{
    Component component;
    component.id = newObjectId();
    component.part = QStringLiteral("two");
    component.designator = designator;
    component.value = QStringLiteral("1k");
    component.at = at;
    return component;
}

Wire wire(const Point &from, const Point &to)
{
    Wire result;
    result.id = newObjectId();
    result.points = {from, to};
    return result;
}

Track track(const Point &from, const Point &to)
{
    Track result;
    result.id = newObjectId();
    result.from = from;
    result.to = to;
    result.width = MM / 2;
    return result;
}

// R1 at (0, 0), R2 at (20, 0), R3 at (0, 20), R4 at (20, 20); a wire from
// R1.2 to R2.1; R1 placed on the board, with one track.
Design design()
{
    Design result = newDesign(QStringLiteral("t"));
    result.library = twoPinLibrary();
    Sheet &sheet = result.schematic.sheets.first();
    sheet.components = {part(QStringLiteral("R1"), mm(0, 0)), part(QStringLiteral("R2"), mm(20, 0)),
                        part(QStringLiteral("R3"), mm(0, 20)),
                        part(QStringLiteral("R4"), mm(20, 20))};
    sheet.wires = {wire(mm(5, 0), mm(15, 0))};
    Placement placement;
    placement.id = newObjectId();
    placement.component = sheet.components.first().id;
    placement.designator = QStringLiteral("R1");
    result.board.placements = {placement};
    result.board.tracks = {track(mm(0, 0), mm(10, 0))};
    return result;
}

// The kinds as numbers, which a failed comparison can print.
QList<int> kinds(const QList<DesignDifference> &differences)
{
    QList<int> result;
    for (const DesignDifference &difference : differences)
        result.append(int(difference.kind));
    return result;
}

QList<int> kinds(std::initializer_list<DifferenceKind> list)
{
    QList<int> result;
    for (const DifferenceKind kind : list)
        result.append(int(kind));
    return result;
}

} // namespace

class TestVersionDiff : public QObject
{
    Q_OBJECT

private slots:
    void sameDesignHasNone()
    {
        const Design before = design();
        QVERIFY(designDifferences(before, before).isEmpty());
    }

    void partsByTheirComponents()
    {
        const Design before = design();
        Design after = before;
        QList<Component> &components = after.schematic.sheets.first().components;
        components[0].value = QStringLiteral("2k2");
        // Renumbered, not removed and added.
        components[1].designator = QStringLiteral("R7");
        components.removeAt(3);
        components.append(part(QStringLiteral("R5"), mm(40, 40)));
        const QList<DesignDifference> found = designDifferences(before, after);
        QCOMPARE(kinds(found), kinds({DifferenceKind::PartValue,
                                      DifferenceKind::PartRemoved,
                                      DifferenceKind::PartAdded,
                                      DifferenceKind::PartRenamed}));
        QCOMPARE(found.at(0).before, QStringLiteral("1k"));
        QCOMPARE(found.at(0).after, QStringLiteral("2k2"));
        QCOMPARE(found.at(1).name, QStringLiteral("R4"));
        QVERIFY(found.at(1).objects.isEmpty());
        QCOMPARE(found.at(2).name, QStringLiteral("R5"));
        QCOMPARE(found.at(2).objects, QSet<ObjectId>{components.last().id});
        QCOMPARE(found.at(3).before, QStringLiteral("R2"));
        QCOMPARE(found.at(3).after, QStringLiteral("R7"));
    }

    // The units of a part are one part.
    void unitsAreOnePart()
    {
        Design before = design();
        before.library.parts[QStringLiteral("two")].units = {QStringLiteral("two")};
        Component second = part(QStringLiteral("R1"), mm(60, 0));
        second.unit = 1;
        before.schematic.sheets.first().components.append(second);
        Design after = before;
        for (Component &component : after.schematic.sheets.first().components) {
            if (component.designator == QStringLiteral("R1"))
                component.designator = QStringLiteral("R9");
        }
        const QList<DesignDifference> found = designDifferences(before, after);
        QCOMPARE(kinds(found), kinds({DifferenceKind::PartRenamed}));
        QCOMPARE(found.first().objects.size(), 2);
    }

    // Two parts given one designator stay two, as in the bill of materials:
    // a value changed on the second is told.
    void partsOfOneDesignatorAreTwo()
    {
        Design before = design();
        before.library.parts.insert(QStringLiteral("other"),
                                    before.library.parts.value(QStringLiteral("two")));
        Component other = part(QStringLiteral("R1"), mm(60, 0));
        other.part = QStringLiteral("other");
        other.unit = 1;
        before.schematic.sheets.first().components.append(other);
        Design after = before;
        after.schematic.sheets.first().components.last().value = QStringLiteral("4k7");
        const QList<DesignDifference> found = designDifferences(before, after);
        QCOMPARE(kinds(found), kinds({DifferenceKind::PartValue}));
        QCOMPARE(found.first().name, QStringLiteral("R1"));
        QCOMPARE(found.first().after, QStringLiteral("4k7"));
        QCOMPARE(found.first().objects, QSet<ObjectId>{other.id});
    }

    // R1.2 to R2.1 becomes R1.2 to R3.2: the net is the same one, R2.1 left
    // it and R3.2 joined it.
    void pinsMoveBetweenNets()
    {
        const Design before = design();
        Design after = before;
        after.schematic.sheets.first().wires = {wire(mm(5, 0), mm(5, 20))};
        const QList<DesignDifference> found = designDifferences(before, after);
        QCOMPARE(kinds(found), kinds({DifferenceKind::PinMoved, DifferenceKind::PinMoved}));
        QCOMPARE(found.at(0).name, QStringLiteral("R2.1"));
        QVERIFY(found.at(0).after.isEmpty());
        QCOMPARE(found.at(1).name, QStringLiteral("R3.2"));
        QVERIFY(found.at(1).before.isEmpty());
        QVERIFY(!found.at(1).after.isEmpty());
    }

    // A net of its own: told as a net, not as its pins.
    void netAddedAndRemoved()
    {
        const Design before = design();
        Design after = before;
        after.schematic.sheets.first().wires = {wire(mm(5, 20), mm(15, 20))};
        const QList<DesignDifference> found = designDifferences(before, after);
        QCOMPARE(kinds(found), kinds({DifferenceKind::NetRemoved, DifferenceKind::NetAdded}));
        QCOMPARE(found.at(0).pins, QStringLiteral("R1.2, R2.1"));
        QCOMPARE(found.at(1).pins, QStringLiteral("R3.2, R4.1"));
    }

    void namedNetRenamed()
    {
        Design before = design();
        Label label;
        label.id = newObjectId();
        label.text = QStringLiteral("IN");
        label.at = mm(10, 0);
        before.schematic.sheets.first().labels = {label};
        Design after = before;
        after.schematic.sheets.first().labels.first().text = QStringLiteral("OUT");
        const QList<DesignDifference> found = designDifferences(before, after);
        QCOMPARE(kinds(found), kinds({DifferenceKind::NetRenamed}));
        QCOMPARE(found.first().before, QStringLiteral("IN"));
        QCOMPARE(found.first().after, QStringLiteral("OUT"));
    }

    void boardByPlaceAndShape()
    {
        const Design before = design();
        Design after = before;
        Placement &placement = after.board.placements.first();
        placement.at = mm(3, 0);
        placement.side = BoardSide::Bottom;
        // The same track drawn the other way, with another id: no change.
        after.board.tracks = {track(mm(10, 0), mm(0, 0)), track(mm(0, 5), mm(10, 5))};
        after.board.outline = {OutlineCorner{mm(0, 0), 0}};
        const QList<DesignDifference> found = designDifferences(before, after);
        QCOMPARE(kinds(found), kinds({DifferenceKind::PlacementMoved,
                                      DifferenceKind::PlacementFlipped,
                                      DifferenceKind::TracksAdded,
                                      DifferenceKind::OutlineChanged}));
        QCOMPARE(found.at(1).side, BoardSide::Bottom);
        QCOMPARE(found.at(2).count, 1);
        QCOMPARE(found.at(2).objects, QSet<ObjectId>{after.board.tracks.at(1).id});

        const QList<DesignDifference> back = designDifferences(after, before);
        QCOMPARE(back.at(2).kind, DifferenceKind::TracksRemoved);
        QCOMPARE(back.at(2).count, 1);
        QVERIFY(back.at(2).objects.isEmpty());
    }

    // By their ids, each kind of area apart; being locked is no change.
    void holesAndAreasById()
    {
        Design before = design();
        Zone slot;
        slot.id = newObjectId();
        slot.kind = ZoneKind::Slot;
        slot.sides = CopperSides::Both;
        slot.points = {mm(0, 0), mm(2, 0), mm(2, 10)};
        Zone keepOut = slot;
        keepOut.id = newObjectId();
        keepOut.kind = ZoneKind::KeepOut;
        before.board.zones = {slot, keepOut};
        MountingHole hole;
        hole.id = newObjectId();
        hole.at = mm(30, 30);
        hole.drill = 3 * MM;
        before.board.holes = {hole};
        Design after = before;
        after.board.holes.first().locked = true;
        MountingHole added = hole;
        added.id = newObjectId();
        after.board.holes.append(added);
        after.board.zones = {slot};
        after.board.zones.first().points.append(mm(0, 10));
        const QList<DesignDifference> found = designDifferences(before, after);
        QCOMPARE(kinds(found), kinds({DifferenceKind::HolesAdded, DifferenceKind::ZonesRemoved,
                                      DifferenceKind::ZonesChanged}));
        QCOMPARE(found.at(0).objects, QSet<ObjectId>{added.id});
        QCOMPARE(found.at(1).zone, ZoneKind::KeepOut);
        QCOMPARE(found.at(1).count, 1);
        QCOMPARE(found.at(2).zone, ZoneKind::Slot);
        QCOMPARE(found.at(2).objects, QSet<ObjectId>{slot.id});
    }
};

QTEST_GUILESS_MAIN(TestVersionDiff)
#include "test_versiondiff.moc"
