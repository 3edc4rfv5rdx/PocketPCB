#include "gateswap.h"
#include "boardupdate.h"
#include "netlist.h"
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

// A NAND D1 whose inputs may swap, its first input wired to R1, its second
// to R2; the board in line.
Design inputsDesign()
{
    Design d = newDesign(QStringLiteral("t"));
    Symbol gate;
    gate.pins = {pin(QStringLiteral("1"), 0), pin(QStringLiteral("2"), 2540000),
                 pin(QStringLiteral("3"), 5080000)};
    gate.swappablePins = {{QStringLiteral("1"), QStringLiteral("2")}};
    d.library.symbols.insert(QStringLiteral("nand"), gate);
    Symbol res;
    res.pins = {pin(QStringLiteral("1"), 0), pin(QStringLiteral("2"), 2540000)};
    d.library.symbols.insert(QStringLiteral("rs"), res);
    Part part;
    part.symbol = QStringLiteral("nand");
    d.library.parts.insert(QStringLiteral("n"), part);
    part.symbol = QStringLiteral("rs");
    d.library.parts.insert(QStringLiteral("res"), part);
    Footprint footprint;
    Pad pad;
    for (const QString &number : {QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("3")}) {
        pad.number = number;
        pad.at = Point{0, Coord(footprint.pads.size()) * 2540000};
        footprint.pads.append(pad);
    }
    d.library.footprints.insert(QStringLiteral("dip"), footprint);
    footprint.pads.removeLast();
    d.library.footprints.insert(QStringLiteral("r"), footprint);
    Sheet sheet;
    const auto add = [&sheet](quint64 id, const QString &partName, const QString &designator,
                              const QString &foot, const Point &at) {
        Component component;
        component.id = ObjectId{id};
        component.part = partName;
        component.designator = designator;
        component.footprint = foot;
        component.at = at;
        sheet.components.append(component);
    };
    add(1, QStringLiteral("n"), QStringLiteral("D1"), QStringLiteral("dip"), Point{0, 0});
    add(2, QStringLiteral("res"), QStringLiteral("R1"), QStringLiteral("r"),
        Point{10160000, 0});
    add(3, QStringLiteral("res"), QStringLiteral("R2"), QStringLiteral("r"),
        Point{-10160000, 2540000});
    // Each wire comes to its pins from the left, away from their lines.
    sheet.wires = {Wire{ObjectId{11},
                        {Point{0, 0}, Point{-2540000, 0}, Point{-2540000, -2540000},
                         Point{7620000, -2540000}, Point{7620000, 0}, Point{10160000, 0}}},
                   Wire{ObjectId{12},
                        {Point{0, 2540000}, Point{-5080000, 2540000}, Point{-5080000, 7620000},
                         Point{-12700000, 7620000}, Point{-12700000, 2540000},
                         Point{-10160000, 2540000}}}};
    d.schematic.sheets = {sheet};
    const BoardUpdate update = boardUpdatedFromSchematic(d);
    d.board = update.board;
    d.project = update.project;
    return d;
}

// The net of the pad 'number' of the placement 'designator'.
QString padNet(const Design &design, const QString &designator, const QString &number)
{
    for (const Placement &placement : design.board.placements) {
        if (placement.designator == designator)
            return placement.padNets.value(number);
    }
    return QString();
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

    // Units whose inputs change places otherwise are not alike: an order
    // of swapped inputs would mean another thing on the other.
    void inputsMarkedOtherwiseAreNotAlike()
    {
        Design d = design();
        d.library.symbols[QStringLiteral("ga")].swappablePins = {
            {QStringLiteral("1"), QStringLiteral("2")}};
        QCOMPARE(gateSwapProblem(d, ObjectId{1}, ObjectId{2}), GateSwapProblem::OtherShape);
        d.library.symbols[QStringLiteral("gb")].swappablePins = {
            {QStringLiteral("4"), QStringLiteral("3")}};
        QCOMPARE(gateSwapProblem(d, ObjectId{1}, ObjectId{2}), GateSwapProblem::None);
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

    // Swapped inputs keep the nets on their wires by name: R1's net stays
    // N-whatever it was, though the pin on it is number 2 now.
    void netNamesStayWithTheWiresOfInputs()
    {
        const Design d = inputsDesign();
        const QString r1 = padNet(d, QStringLiteral("R1"), QStringLiteral("1"));
        const QString r2 = padNet(d, QStringLiteral("R2"), QStringLiteral("1"));
        QVERIFY(!r1.isEmpty() && !r2.isEmpty() && r1 != r2);
        QCOMPARE(padNet(d, QStringLiteral("D1"), QStringLiteral("1")), r1);

        const Design swapped = withInputsSwapped(d, ObjectId{1}, 0, 1, true);
        QCOMPARE(padNet(swapped, QStringLiteral("R1"), QStringLiteral("1")), r1);
        QCOMPARE(padNet(swapped, QStringLiteral("R2"), QStringLiteral("1")), r2);
        QCOMPARE(padNet(swapped, QStringLiteral("D1"), QStringLiteral("2")), r1);
        QCOMPARE(padNet(swapped, QStringLiteral("D1"), QStringLiteral("1")), r2);
    }

    // A swap with the board in line takes back to the ratsnest the tracks
    // on the pads whose net it changed, and only those.
    void tracksOnRenettedPadsGo()
    {
        Design d = inputsDesign();
        const Placement *gate = nullptr;
        for (const Placement &placement : d.board.placements) {
            if (placement.designator == QStringLiteral("D1"))
                gate = &placement;
        }
        QVERIFY(gate != nullptr);
        const Footprint &dip = d.library.footprints.value(QStringLiteral("dip"));
        const auto track = [&](quint64 id, int pad) {
            Track result;
            result.id = ObjectId{id};
            result.width = 500000;
            result.net = gate->padNets.value(dip.pads.at(pad).number);
            result.from = placedPadPoint(*gate, dip.pads.at(pad).at);
            result.to = result.from + Point{-5080000, 0};
            return result;
        };
        d.board.tracks = {track(21, 0), track(23, 2)};
        QVERIFY(boardInLine(d));
        const Design swapped = withInputsSwapped(d, ObjectId{1}, 0, 1, true);
        QCOMPARE(swapped.board.tracks.size(), 1);
        QCOMPARE(swapped.board.tracks.first().id, ObjectId{23});
        // Not in line: the board is not touched.
        QCOMPARE(withInputsSwapped(d, ObjectId{1}, 0, 1, false).board.tracks.size(), 2);
    }

    // Lock keeps a part's place, not its pins: Shorten connections swaps
    // the inputs of a locked gate, and turns no locked part over.
    void lockedPartsKeepTheirPlaceNotTheirPins()
    {
        Design d = inputsDesign();
        // R1 beside the second input, R2 beside the first: crossed.
        for (Placement &placement : d.board.placements) {
            placement.locked = true;
            if (placement.designator == QStringLiteral("D1"))
                placement.at = Point{0, 0};
            else if (placement.designator == QStringLiteral("R1"))
                placement.at = Point{-5080000, 2540000};
            else if (placement.designator == QStringLiteral("R2"))
                placement.at = Point{-5080000, 0};
        }
        const Shortened done = connectionsShortened(d);
        QCOMPARE(done.inputs, 1);
        QCOMPARE(done.turns, 0);
        QVERIFY(done.lengthAfter < done.lengthBefore);
        // Said as it was before the change.
        QCOMPARE(done.steps.size(), 1);
        QCOMPARE(done.steps.first().kind, ShortenStep::Kind::Inputs);
        QCOMPARE(done.steps.first().part, QStringLiteral("D1"));
        QCOMPARE(done.steps.first().pinA, QStringLiteral("1"));
        QCOMPARE(done.steps.first().pinB, QStringLiteral("2"));
    }

    // An upright part is not turned over: its body would land on the other
    // hole. The same part lying is.
    void uprightPartsAreNotTurnedOver()
    {
        Design d = newDesign(QStringLiteral("t"));
        Symbol res;
        res.pins = {pin(QStringLiteral("1"), 0), pin(QStringLiteral("2"), 2540000)};
        res.swappablePins = {{QStringLiteral("1"), QStringLiteral("2")}};
        d.library.symbols.insert(QStringLiteral("rs"), res);
        Part part;
        part.symbol = QStringLiteral("rs");
        d.library.parts.insert(QStringLiteral("res"), part);
        Footprint footprint;
        for (const QString &number : {QStringLiteral("1"), QStringLiteral("2")}) {
            Pad pad;
            pad.number = number;
            pad.at = Point{Coord(footprint.pads.size()) * 2540000, 0};
            pad.sizeX = 1600000;
            pad.sizeY = 1600000;
            footprint.pads.append(pad);
        }
        d.library.footprints.insert(QStringLiteral("lying"), footprint);
        Graphic body;
        body.kind = GraphicKind::Circle;
        body.radius = 1250000;
        footprint.graphics = {body};
        d.library.footprints.insert(QStringLiteral("upright"), footprint);
        Sheet sheet;
        for (quint64 id : {1, 2}) {
            Component component;
            component.id = ObjectId{id};
            component.part = QStringLiteral("res");
            component.designator = QStringLiteral("R%1").arg(id);
            component.footprint = QStringLiteral("upright");
            component.at = Point{Coord(id - 1) * 10160000, 0};
            sheet.components.append(component);
        }
        // From the left to both pins, away from their lines.
        sheet.wires = {Wire{ObjectId{11},
                            {Point{0, 0}, Point{-2540000, 0}, Point{-2540000, -2540000},
                             Point{7620000, -2540000}, Point{7620000, 0},
                             Point{10160000, 0}}}};
        d.schematic.sheets = {sheet};
        const BoardUpdate update = boardUpdatedFromSchematic(d);
        d.board = update.board;
        d.project = update.project;
        // R1's first pad away from R2, R2 locked.
        for (Placement &placement : d.board.placements) {
            placement.at = Point{placement.designator == QStringLiteral("R1") ? 0 : 10160000, 0};
            placement.locked = placement.designator == QStringLiteral("R2");
        }
        QCOMPARE(connectionsShortened(d).turns, 0);
        for (Placement &placement : d.board.placements)
            placement.footprint = QStringLiteral("lying");
        const Shortened turned = connectionsShortened(d);
        QCOMPARE(turned.turns, 1);
        QCOMPARE(turned.steps.size(), 1);
        QCOMPARE(turned.steps.first().kind, ShortenStep::Kind::Turn);
        QCOMPARE(turned.steps.first().part, QStringLiteral("R1"));
    }

    // A net running only between two gates keeps its name when they swap.
    void netNamesStayWithTheWiresOfGates()
    {
        Design d = design();
        QList<Component> &components = d.schematic.sheets[0].components;
        components[1].at = Point{10160000, 0};
        components[2].at = Point{30480000, 0};
        // The first pin of U1's gate to the second of U2's, from the left
        // to both, away from their lines.
        d.schematic.sheets[0].wires = {
            Wire{ObjectId{11},
                 {Point{0, 0}, Point{-2540000, 0}, Point{-2540000, -2540000},
                  Point{7620000, -2540000}, Point{7620000, 2540000},
                  Point{10160000, 2540000}}}};
        d.project = withNetsNamedByPins(d.project, nets(d.schematic, d.library, d.project));
        const auto nameOf = [](const Design &design) {
            for (const Net &net : nets(design.schematic, design.library, design.project)) {
                if (net.pins.size() == 2 && net.pins.first().component != net.pins.last().component)
                    return net.name;
            }
            return QString();
        };
        const QString name = nameOf(d);
        QVERIFY(!name.isEmpty());
        const Design swapped = withGatesSwapped(d, ObjectId{1}, ObjectId{2}, false);
        QCOMPARE(nameOf(swapped), name);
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
