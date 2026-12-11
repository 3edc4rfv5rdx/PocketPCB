#include "gateswap.h"
#include "boardupdate.h"
#include "ratsnest.h"
#include "wiring.h"

#include <QtTest>

using namespace ppcb;

namespace {

Pin pin(const QString &number, Coord y)
{
    Pin result;
    result.number = number;
    result.at = Point{0, y};
    return result;
}

// A part "g" of two gates drawn alike (pins 1, 2 and 3, 4) and a power unit
// (pins 5, 6) drawn otherwise; two chips of it, U1 and U2, with gate A of U1
// and gate B of U2 on the sheet, and the power of U1; U1 on the board.
Design design()
{
    Design result = newDesign(QStringLiteral("t"));
    Symbol gate;
    gate.pins = {pin(QStringLiteral("1"), 0), pin(QStringLiteral("2"), 2540000)};
    result.library.symbols.insert(QStringLiteral("ga"), gate);
    gate.pins = {pin(QStringLiteral("3"), 0), pin(QStringLiteral("4"), 2540000)};
    result.library.symbols.insert(QStringLiteral("gb"), gate);
    gate.pins = {pin(QStringLiteral("5"), 0), pin(QStringLiteral("6"), 5080000)};
    result.library.symbols.insert(QStringLiteral("gp"), gate);
    Part part;
    part.symbol = QStringLiteral("ga");
    part.units = {QStringLiteral("gb"), QStringLiteral("gp")};
    result.library.parts.insert(QStringLiteral("g"), part);
    Sheet sheet;
    const auto add = [&sheet](quint64 id, const QString &designator, int unit) {
        Component component;
        component.id = ObjectId{id};
        component.part = QStringLiteral("g");
        component.designator = designator;
        component.unit = unit;
        component.footprint = QStringLiteral("dip");
        sheet.components.append(component);
    };
    add(1, QStringLiteral("U1"), 0);
    add(2, QStringLiteral("U2"), 1);
    add(3, QStringLiteral("U1"), 2);
    result.schematic.sheets = {sheet};
    Placement placement;
    placement.id = ObjectId{10};
    placement.component = ObjectId{1};
    placement.designator = QStringLiteral("U1");
    result.board.placements = {placement};
    return result;
}

} // namespace

class TestGateSwap : public QObject
{
    Q_OBJECT

private slots:
    // Gates drawn alike swap, of one chip or of two; the power unit does not.
    void whichGatesSwap()
    {
        const Design d = design();
        QCOMPARE(gateSwapProblem(d, ObjectId{1}, ObjectId{2}), GateSwapProblem::None);
        QCOMPARE(gateSwapProblem(d, ObjectId{1}, ObjectId{3}), GateSwapProblem::OtherShape);
        QCOMPARE(gateSwapProblem(d, ObjectId{1}, ObjectId{1}), GateSwapProblem::Same);
        Design other = d;
        other.schematic.sheets[0].components[1].value = QStringLiteral("x");
        QCOMPARE(gateSwapProblem(other, ObjectId{1}, ObjectId{2}), GateSwapProblem::NotAlike);
    }

    // The designators and units change places; the placement of U1 is tied
    // to the component that is U1 now.
    void swapKeepsThePlacements()
    {
        const Design swapped = withGatesSwapped(design(), ObjectId{1}, ObjectId{2}, false);
        const QList<Component> &components = swapped.schematic.sheets.first().components;
        QCOMPARE(components.at(0).designator, QStringLiteral("U2"));
        QCOMPARE(components.at(0).unit, 1);
        QCOMPARE(components.at(1).designator, QStringLiteral("U1"));
        QCOMPARE(components.at(1).unit, 0);
        QCOMPARE(swapped.board.placements.first().component, ObjectId{2});
    }

    // A part of two pads turned over: the pads change places, the texts
    // stay.
    void turningOverSwapsThePads()
    {
        Library library;
        Footprint footprint;
        Pad pad;
        pad.number = QStringLiteral("1");
        pad.at = Point{0, 0};
        footprint.pads.append(pad);
        pad.number = QStringLiteral("2");
        pad.at = Point{10160000, 0};
        footprint.pads.append(pad);
        library.footprints.insert(QStringLiteral("r"), footprint);
        Placement placement;
        placement.footprint = QStringLiteral("r");
        placement.at = Point{20000000, 5000000};
        placement.rotation = 90;
        placement.refAt = Point{1000000, 0};
        const Placement turned = turnedOver(placement, library);
        QCOMPARE(turned.rotation, 270);
        QCOMPARE(placedPadPoint(turned, footprint.pads.at(0).at),
                 placedPadPoint(placement, footprint.pads.at(1).at));
        QCOMPARE(placedPadPoint(turned, footprint.pads.at(1).at),
                 placedPadPoint(placement, footprint.pads.at(0).at));
        QCOMPARE(turned.at + turned.refAt, placement.at + placement.refAt);
    }

    // A footprint the library lacks is only said by the update: the board
    // is in line all the same, until something else is to change.
    void missingFootprintKeepsTheBoardInLine()
    {
        Design d = newDesign(QStringLiteral("t"));
        Symbol symbol;
        symbol.pins = {pin(QStringLiteral("1"), 0), pin(QStringLiteral("2"), 2540000)};
        d.library.symbols.insert(QStringLiteral("rs"), symbol);
        Part part;
        part.symbol = QStringLiteral("rs");
        d.library.parts.insert(QStringLiteral("res"), part);
        Footprint footprint;
        Pad pad;
        pad.number = QStringLiteral("1");
        footprint.pads.append(pad);
        pad.number = QStringLiteral("2");
        pad.at = Point{7620000, 0};
        footprint.pads.append(pad);
        d.library.footprints.insert(QStringLiteral("r"), footprint);
        Sheet sheet;
        const auto add = [&sheet](quint64 id, const QString &designator, const QString &foot) {
            Component component;
            component.id = ObjectId{id};
            component.part = QStringLiteral("res");
            component.designator = designator;
            component.footprint = foot;
            component.at = Point{Coord(id) * 10160000, 0};
            sheet.components.append(component);
        };
        add(1, QStringLiteral("R1"), QStringLiteral("r"));
        add(2, QStringLiteral("R2"), QStringLiteral("none"));
        d.schematic.sheets = {sheet};
        const BoardUpdate update = boardUpdatedFromSchematic(d);
        d.board = update.board;
        d.project = update.project;
        QVERIFY(!boardUpdatedFromSchematic(d).changes.isEmpty());
        QVERIFY(boardInLine(d));
        d.schematic.sheets[0].components[0].value = QStringLiteral("1k");
        QVERIFY(!boardInLine(d));
    }

    // The inputs of a gate take each other's numbers; the wires stay.
    void inputsSwap()
    {
        Design d = newDesign(QStringLiteral("t"));
        Symbol gate;
        gate.pins = {pin(QStringLiteral("1"), 0), pin(QStringLiteral("2"), 2540000),
                     pin(QStringLiteral("3"), 5080000)};
        gate.swappablePins = {{QStringLiteral("1"), QStringLiteral("2")}};
        d.library.symbols.insert(QStringLiteral("nand"), gate);
        Part part;
        part.symbol = QStringLiteral("nand");
        d.library.parts.insert(QStringLiteral("n"), part);
        Component component;
        component.id = ObjectId{1};
        component.part = QStringLiteral("n");
        component.designator = QStringLiteral("D1");
        Sheet sheet;
        sheet.components = {component};
        d.schematic.sheets = {sheet};
        QVERIFY((swappableInputs(d, ObjectId{1}) == QList<QList<int>>{QList<int>{0, 1}}));

        const Design swapped = withInputsTurnedRound(d, ObjectId{1}, false);
        const Component &done = swapped.schematic.sheets.first().components.first();
        QCOMPARE(done.pinOrder, QList<int>({1, 0, 2}));
        QCOMPARE(componentPinNumber(done, gate, 0), QStringLiteral("2"));
        QCOMPARE(componentSymbol(done, gate).pins.at(1).number, QStringLiteral("1"));
        // The pin at the top is number 2 now.
        const QList<SheetPin> pins = sheetPins(swapped.schematic.sheets.first(), d.library);
        QCOMPARE(pins.first().at, Point());
        QCOMPARE(pins.first().number, QStringLiteral("2"));
        // Swapped back, there is no order to write.
        QVERIFY(withInputsSwapped(swapped, ObjectId{1}, 0, 1, false)
                    .schematic.sheets.first()
                    .components.first()
                    .pinOrder.isEmpty());

        // An order that moves the output does not fit and counts for nothing.
        QVERIFY(!pinOrderFits({2, 1, 0}, gate));
        Component wrong = component;
        wrong.pinOrder = {2, 1, 0};
        QCOMPARE(componentPinNumber(wrong, gate, 0), QStringLiteral("1"));

        // The two ends of a resistor are no inputs.
        d.library.symbols[QStringLiteral("nand")].pins.removeLast();
        QVERIFY(swappableInputs(d, ObjectId{1}).isEmpty());
    }
};

QTEST_APPLESS_MAIN(TestGateSwap)
#include "test_gateswap.moc"
