#include "erc.h"

#include <QtTest>

using namespace ppcb;

namespace {

const Coord MM = NM_PER_MM;

Point mm(Coord x, Coord y)
{
    return Point{x * MM, y * MM};
}

// A part with pins "1" at (-5, 0) and "2" at (5, 0) mm, and a value.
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
    Part plain = part;
    plain.noValue = true;
    library.parts.insert(QStringLiteral("plain"), plain);
    // Two units, both drawn with the same symbol.
    Part dual = part;
    dual.units = {QStringLiteral("two")};
    library.parts.insert(QStringLiteral("dual"), dual);
    // Its second unit holds the supply pins.
    Symbol supply = symbol;
    supply.supplyUnit = true;
    library.symbols.insert(QStringLiteral("supply"), supply);
    Part powered = part;
    powered.units = {QStringLiteral("supply")};
    library.parts.insert(QStringLiteral("powered"), powered);
    Part connector = plain;
    connector.connector = true;
    library.parts.insert(QStringLiteral("connector"), connector);
    // Chips of typed pins: "io" input 1, output 2; "fed" power input 1,
    // unused 2; "regulator" open collector 1, power output 2.
    const auto typed = [&](const char *name, PinType first, PinType second) {
        Symbol chip = symbol;
        chip.pins[0].type = first;
        chip.pins[1].type = second;
        library.symbols.insert(QLatin1String(name), chip);
        Part chipPart = plain;
        chipPart.symbol = QLatin1String(name);
        library.parts.insert(QLatin1String(name), chipPart);
    };
    typed("io", PinType::Input, PinType::Output);
    typed("fed", PinType::PowerInput, PinType::Unused);
    typed("regulator", PinType::OpenCollector, PinType::PowerOutput);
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

// A component of the part 'partName' with pins at (-5, 0) and (5, 0) mm
// from 'at'.
Component chip(const QString &partName, const QString &designator, const Point &at)
{
    Component component = part(designator, at);
    component.part = partName;
    return component;
}

PowerSymbol powerSymbol(const QString &name, const Point &at)
{
    PowerSymbol result;
    result.id = newObjectId();
    result.name = name;
    result.at = at;
    return result;
}

Wire wire(const QList<Point> &points)
{
    Wire result;
    result.id = newObjectId();
    result.points = points;
    return result;
}

Label label(const QString &text, const Point &at)
{
    Label result;
    result.id = newObjectId();
    result.text = text;
    result.at = at;
    return result;
}

NoConnect noConnect(const Point &at)
{
    NoConnect result;
    result.id = newObjectId();
    result.at = at;
    return result;
}

QList<ErcProblem> check(const Schematic &schematic, const Project &project = Project(),
                        const QStringList &links = {})
{
    const Library library = twoPinLibrary();
    return checkSchematic(schematic, library, project, nets(schematic, library, project), links);
}

// "UnconnectedPin R1.1": the kinds and subjects, one per line.
QStringList describe(const QList<ErcProblem> &problems)
{
    static const QStringList kinds = {
        QStringLiteral("EmptyValue"),       QStringLiteral("EmptyDesignator"),
        QStringLiteral("DuplicateDesignator"),
        QStringLiteral("LinkDesignator"),   QStringLiteral("MissingUnit"),
        QStringLiteral("MissingPowerUnit"),
        QStringLiteral("UnconnectedPin"),   QStringLiteral("UnlabelledBusWire"),
        QStringLiteral("OffBoardPinWithoutConnector"),
        QStringLiteral("MisplacedNoConnect"),
        QStringLiteral("LooseLabel"),       QStringLiteral("LooseWireEnd"),
        QStringLiteral("OverlappingWires"), QStringLiteral("WireAlongPin"),
        QStringLiteral("WireLoop"),
        QStringLiteral("ShortedComponent"), QStringLiteral("TwoNames"),         QStringLiteral("LostTableName"),
        QStringLiteral("NameOfAnotherNet"),
        QStringLiteral("JoinedOutputs"),    QStringLiteral("PowerPinOnOutput"),
        QStringLiteral("UnpoweredPowerPin"), QStringLiteral("UndrivenInputs"),
        QStringLiteral("ConnectedUnusedPin"), QStringLiteral("SplitPinGroup"),
    };
    QStringList lines;
    for (const ErcProblem &problem : problems)
        lines.append((kinds.at(int(problem.kind)) + QLatin1Char(' ') + problem.subject).trimmed());
    return lines;
}

// R1 at (0, 0) and R2 at (20, 0) joined by a wire from R1.2 to R2.1; the
// outer pins R1.1 at (-5, 0) and R2.2 at (25, 0) marked as free.
Sheet cleanSheet()
{
    Sheet sheet;
    sheet.components = {part(QStringLiteral("R1"), mm(0, 0)), part(QStringLiteral("R2"), mm(20, 0))};
    sheet.wires = {wire({mm(5, 0), mm(15, 0)})};
    sheet.noConnects = {noConnect(mm(-5, 0)), noConnect(mm(25, 0))};
    return sheet;
}

} // namespace

class TestErc : public QObject
{
    Q_OBJECT

private slots:
    void aCleanSchematicHasNoProblems()
    {
        Schematic schematic;
        schematic.sheets = {cleanSheet()};
        QCOMPARE(describe(check(schematic)), QStringList());
    }

    void aDesignatorOfAWireLink()
    {
        Schematic schematic;
        schematic.sheets = {cleanSheet()};
        const QList<ErcProblem> problems =
            check(schematic, Project(), {QStringLiteral("xx1"), QStringLiteral("R2")});
        QCOMPARE(describe(problems), QStringList({QStringLiteral("LinkDesignator R2")}));
        QCOMPARE(problems.at(0).sheet, 0);
        QVERIFY(problems.at(0).object == schematic.sheets.at(0).components.at(1).id);
    }

    // A component without a designator is an error, about its part.
    void anEmptyDesignator()
    {
        Schematic schematic;
        Sheet sheet = cleanSheet();
        sheet.components[0].designator.clear();
        schematic.sheets = {sheet};
        const QList<ErcProblem> problems = check(schematic);
        QCOMPARE(describe(problems), QStringList({QStringLiteral("EmptyDesignator two")}));
        QVERIFY(problems.at(0).object == sheet.components.at(0).id);
    }

    void valuesAndDesignators()
    {
        Schematic schematic;
        Sheet first = cleanSheet();
        first.components[0].value.clear();
        // A part with no value is not asked for one.
        first.components[1].part = QStringLiteral("plain");
        first.components[1].value.clear();
        Sheet second = cleanSheet();
        second.components[0].designator = QStringLiteral("R3");
        schematic.sheets = {first, second};
        const QList<ErcProblem> problems = check(schematic);
        QCOMPARE(describe(problems), QStringList({QStringLiteral("EmptyValue R1"),
                                                  QStringLiteral("DuplicateDesignator R2"),
                                                  QStringLiteral("DuplicateDesignator R2")}));
        QCOMPARE(problems.at(0).sheet, 0);
        QVERIFY(problems.at(0).object == first.components.at(0).id);
        QCOMPARE(problems.at(2).sheet, 1);
        QVERIFY(problems.at(2).object == second.components.at(1).id);
    }

    // The units of a part of several share their designator; a unit twice,
    // or another part, repeats it, and a unit not placed is missing.
    void unitsOfAPartOfSeveral()
    {
        const auto unit = [](const QString &designator, int number, const Point &at) {
            Component component = part(designator, at);
            component.part = QStringLiteral("dual");
            component.unit = number;
            return component;
        };
        Sheet sheet;
        sheet.components = {unit(QStringLiteral("U1"), 0, mm(0, 0)),
                            unit(QStringLiteral("U1"), 1, mm(0, 20)),
                            unit(QStringLiteral("U2"), 1, mm(0, 40)),
                            unit(QStringLiteral("U3"), 0, mm(0, 60)),
                            unit(QStringLiteral("U3"), 0, mm(0, 80)),
                            unit(QStringLiteral("U3"), 1, mm(0, 100)),
                            part(QStringLiteral("U4"), mm(0, 120)),
                            unit(QStringLiteral("U4"), 0, mm(0, 140)),
                            unit(QStringLiteral("U4"), 1, mm(0, 160))};
        Schematic schematic;
        schematic.sheets = {sheet};
        QStringList found;
        for (const QString &line : describe(check(schematic))) {
            if (!line.startsWith(QStringLiteral("UnconnectedPin")))
                found.append(line);
        }
        QCOMPARE(found, QStringList({QStringLiteral("DuplicateDesignator U3"),
                                     QStringLiteral("DuplicateDesignator U3"),
                                     QStringLiteral("DuplicateDesignator U3"),
                                     QStringLiteral("DuplicateDesignator U4"),
                                     QStringLiteral("DuplicateDesignator U4"),
                                     QStringLiteral("DuplicateDesignator U4"),
                                     QStringLiteral("MissingUnit U2A")}));
        Project gost;
        gost.designatorStyle = DesignatorStyle::Gost;
        bool missing = false;
        for (const QString &line : describe(check(schematic, gost)))
            missing = missing || line == QStringLiteral("MissingUnit U2.1");
        QVERIFY(missing);
        // A last unit drawn as the others is not a power unit.
        schematic.sheets[0].components[2].unit = 0;
        QVERIFY(describe(check(schematic)).contains(QStringLiteral("MissingUnit U2B")));
        // A unit of a supply symbol is.
        schematic.sheets[0].components[2].part = QStringLiteral("powered");
        const QStringList powered = describe(check(schematic));
        QVERIFY(powered.contains(QStringLiteral("MissingPowerUnit U2B")));
        QVERIFY(!powered.contains(QStringLiteral("MissingUnit U2B")));
    }

    void pinsJoinedToNothingAndPiecesOfWire()
    {
        Schematic schematic;
        Sheet sheet;
        sheet.components = {part(QStringLiteral("R1"), mm(0, 0))};
        // From R1.2 to nowhere.
        sheet.wires = {wire({mm(5, 0), mm(10, 0)})};
        schematic.sheets = {sheet};
        const QList<ErcProblem> problems = check(schematic);
        QCOMPARE(describe(problems),
                 QStringList({QStringLiteral("UnconnectedPin R1.1"),
                              QStringLiteral("UnconnectedPin R1.2"),
                              QStringLiteral("LooseWireEnd")}));
        QVERIFY(problems.at(0).at == mm(-5, 0));
        QVERIFY(problems.at(2).at == mm(10, 0));
        QVERIFY(problems.at(2).object == sheet.wires.first().id);

        // A label at the end names the wire: the end is held, and the pin is
        // on a named net.
        schematic.sheets[0].labels = {label(QStringLiteral("OUT"), mm(10, 0))};
        QCOMPARE(describe(check(schematic)), QStringList({QStringLiteral("UnconnectedPin R1.1")}));

        // A piece of wire on its own has two loose ends.
        Schematic piece;
        Sheet bare;
        bare.wires = {wire({mm(0, 30), mm(10, 30), mm(10, 40)})};
        piece.sheets = {bare};
        QCOMPARE(describe(check(piece)),
                 QStringList({QStringLiteral("LooseWireEnd"), QStringLiteral("LooseWireEnd")}));
        // A wire ending on the middle of another is held there.
        piece.sheets[0].wires.append(wire({mm(5, 30), mm(5, 20)}));
        QCOMPARE(describe(check(piece)),
                 QStringList({QStringLiteral("LooseWireEnd"), QStringLiteral("LooseWireEnd"),
                              QStringLiteral("LooseWireEnd")}));
    }

    // A bus joins nothing: a wire entering it wants a label.
    void wiresEnteringABusWithNoLabel()
    {
        Sheet sheet;
        sheet.components = {part(QStringLiteral("R1"), mm(0, 0)), part(QStringLiteral("R2"), mm(0, 20))};
        sheet.noConnects = {noConnect(mm(-5, 0)), noConnect(mm(-5, 20))};
        Bus bus;
        bus.id = newObjectId();
        bus.points = {mm(10, -10), mm(10, 40)};
        sheet.buses = {bus};
        // R1.2 and R2.2 each to the bus.
        sheet.wires = {wire({mm(5, 0), mm(8, 0), mm(10, 2)}),
                       wire({mm(5, 20), mm(8, 20), mm(10, 22)})};
        Schematic schematic;
        schematic.sheets = {sheet};
        const QList<ErcProblem> problems = check(schematic);
        // Told where the wire enters, not at the pin.
        QCOMPARE(describe(problems), QStringList({QStringLiteral("UnlabelledBusWire R1.2"),
                                                  QStringLiteral("UnlabelledBusWire R2.2")}));
        QVERIFY(problems.at(0).at == mm(10, 2));
        QVERIFY(problems.at(0).object == sheet.wires.at(0).id);

        // Labels of one name join the wires.
        schematic.sheets[0].labels = {label(QStringLiteral("A"), mm(8, 0)),
                                      label(QStringLiteral("A"), mm(8, 20))};
        QCOMPARE(describe(check(schematic)), QStringList());

        // A net of two pins is told of too: it goes nowhere past the bus.
        schematic.sheets[0].labels.clear();
        schematic.sheets[0].wires = {wire({mm(5, 0), mm(5, 20)}),
                                     wire({mm(5, 10), mm(8, 10), mm(10, 12)})};
        QCOMPARE(describe(check(schematic)),
                 QStringList({QStringLiteral("UnlabelledBusWire R1.2, R2.2")}));

        // A power symbol names it as a label does.
        schematic.sheets[0].powerSymbols = {powerSymbol(QStringLiteral("GND"), mm(8, 10))};
        const QStringList named = describe(check(schematic));
        QVERIFY(!named.contains(QStringLiteral("UnlabelledBusWire R1.2, R2.2")));
    }

    void wiresLyingOnWires()
    {
        Schematic schematic;
        Sheet sheet = cleanSheet();
        // A piece over the middle of the wire from R1.2 to R2.1, its ends on it.
        Wire piece = wire({mm(7, 0), mm(11, 0)});
        sheet.wires.append(piece);
        schematic.sheets = {sheet};
        QList<ErcProblem> problems = check(schematic);
        QCOMPARE(describe(problems), QStringList({QStringLiteral("OverlappingWires")}));
        QVERIFY(problems.first().at == mm(9, 0));
        QVERIFY(problems.first().object == piece.id);

        // One that only goes on from its end, or ends on its middle square
        // on, does not lie on it; labels of one name hold their far ends.
        // Going on from its end it runs into the line of R2.1, though.
        schematic.sheets[0].wires[1] = wire({mm(15, 0), mm(17, 0), mm(17, 10)});
        schematic.sheets[0].wires.append(wire({mm(10, 0), mm(10, -10)}));
        schematic.sheets[0].labels = {label(QStringLiteral("X"), mm(17, 10)),
                                      label(QStringLiteral("X"), mm(10, -10))};
        QCOMPARE(describe(check(schematic)), QStringList({QStringLiteral("WireAlongPin R2.1")}));

        // A wire going back over itself, at 45 degrees.
        Schematic back;
        Sheet slanted;
        slanted.wires = {wire({mm(0, 0), mm(4, 4), mm(2, 2)})};
        back.sheets = {slanted};
        problems = check(back);
        QCOMPARE(describe(problems), QStringList({QStringLiteral("LooseWireEnd"),
                                                  QStringLiteral("LooseWireEnd"),
                                                  QStringLiteral("OverlappingWires")}));
        QVERIFY(problems.last().at == mm(3, 3));
    }

    // What leaves the board wrong is an error, what may be meant a warning.
    void errorsAndWarnings()
    {
        QVERIFY(ercIsError(ErcKind::UnconnectedPin));
        QVERIFY(ercIsError(ErcKind::UnlabelledBusWire));
        QVERIFY(ercIsError(ErcKind::ShortedComponent));
        QVERIFY(ercIsError(ErcKind::DuplicateDesignator));
        QVERIFY(ercIsError(ErcKind::EmptyDesignator));
        QVERIFY(!ercIsError(ErcKind::EmptyValue));
        QVERIFY(!ercIsError(ErcKind::LooseWireEnd));
        QVERIFY(!ercIsError(ErcKind::WireLoop));
        QVERIFY(ercIsError(ErcKind::JoinedOutputs));
        QVERIFY(ercIsError(ErcKind::PowerPinOnOutput));
        QVERIFY(!ercIsError(ErcKind::UnpoweredPowerPin));
        QVERIFY(!ercIsError(ErcKind::UndrivenInputs));
        QVERIFY(!ercIsError(ErcKind::ConnectedUnusedPin));
    }

    // Two outputs on a net, or an output and an open collector, are an
    // error; open collectors share a net.
    void outputsJoined()
    {
        Schematic schematic;
        Sheet sheet;
        sheet.components = {chip(QStringLiteral("io"), QStringLiteral("U1"), mm(0, 0)),
                            chip(QStringLiteral("io"), QStringLiteral("U2"), mm(20, 0))};
        // U1.2 at (5, 0) to U2.2 at (25, 0); the inputs marked free.
        sheet.wires = {wire({mm(5, 0), mm(5, 5), mm(25, 5), mm(25, 0)})};
        sheet.noConnects = {noConnect(mm(-5, 0)), noConnect(mm(15, 0))};
        schematic.sheets = {sheet};
        const QList<ErcProblem> problems = check(schematic);
        QCOMPARE(describe(problems), QStringList({QStringLiteral("JoinedOutputs U1.2, U2.2")}));
        QVERIFY(problems.first().at == mm(5, 0));
        QVERIFY(problems.first().object == sheet.components.first().id);

        // U2 a regulator: its pin 2 a power output, as bad.
        schematic.sheets[0].components[1].part = QStringLiteral("regulator");
        QCOMPARE(describe(check(schematic)), QStringList({QStringLiteral("JoinedOutputs U1.2, U2.2")}));
        // An output and an open collector (U3.1 at (35, 0)).
        schematic.sheets[0].components[1].part = QStringLiteral("io");
        schematic.sheets[0].components.append(
            chip(QStringLiteral("regulator"), QStringLiteral("U3"), mm(40, 0)));
        schematic.sheets[0].wires = {wire({mm(5, 0), mm(5, 5), mm(35, 5), mm(35, 0)})};
        schematic.sheets[0].noConnects = {noConnect(mm(-5, 0)), noConnect(mm(15, 0)),
                                          noConnect(mm(25, 0)), noConnect(mm(45, 0))};
        QCOMPARE(describe(check(schematic)), QStringList({QStringLiteral("JoinedOutputs U1.2, U3.1")}));
        // Two open collectors: fine.
        schematic.sheets[0].components[0].part = QStringLiteral("regulator");
        schematic.sheets[0].wires = {wire({mm(-5, 0), mm(-5, 5), mm(35, 5), mm(35, 0)})};
        schematic.sheets[0].noConnects = {noConnect(mm(5, 0)), noConnect(mm(15, 0)),
                                          noConnect(mm(25, 0)), noConnect(mm(45, 0))};
        QCOMPARE(describe(check(schematic)), QStringList());
    }

    // A supply pin wants a power symbol or a power output on its net, and
    // never an output.
    void supplyPins()
    {
        Schematic schematic;
        Sheet sheet;
        // R1.2 at (5, 0) to U2.1 at (15, 0); U2.2 is unused.
        sheet.components = {part(QStringLiteral("R1"), mm(0, 0)),
                            chip(QStringLiteral("fed"), QStringLiteral("U2"), mm(20, 0))};
        sheet.wires = {wire({mm(5, 0), mm(15, 0)})};
        sheet.noConnects = {noConnect(mm(-5, 0))};
        schematic.sheets = {sheet};
        QList<ErcProblem> problems = check(schematic);
        QCOMPARE(describe(problems), QStringList({QStringLiteral("UnpoweredPowerPin U2.1")}));
        QVERIFY(problems.first().at == mm(15, 0));

        // A power symbol on the wire feeds it.
        schematic.sheets[0].powerSymbols = {powerSymbol(QStringLiteral("+5V"), mm(10, 0))};
        QCOMPARE(describe(check(schematic)), QStringList());
        // So does a regulator's power output, R1 replaced by it.
        schematic.sheets[0].powerSymbols.clear();
        schematic.sheets[0].components[0].part = QStringLiteral("regulator");
        QCOMPARE(describe(check(schematic)), QStringList());
        // A plain output is an error, said instead of the warning.
        schematic.sheets[0].components[0].part = QStringLiteral("io");
        QCOMPARE(describe(check(schematic)),
                 QStringList({QStringLiteral("PowerPinOnOutput R1.2, U2.1")}));
        // A supply pin joined to nothing is only UnconnectedPin.
        schematic.sheets[0].wires.clear();
        schematic.sheets[0].components[0].part = QStringLiteral("two");
        schematic.sheets[0].noConnects.append(noConnect(mm(5, 0)));
        QCOMPARE(describe(check(schematic)), QStringList({QStringLiteral("UnconnectedPin U2.1")}));
    }

    // Inputs joined only to each other are driven by nothing, unless a
    // power symbol ties them; a passive pin may drive them.
    void inputsDrivenByNothing()
    {
        Schematic schematic;
        Sheet sheet;
        sheet.components = {chip(QStringLiteral("io"), QStringLiteral("U1"), mm(0, 0)),
                            chip(QStringLiteral("io"), QStringLiteral("U2"), mm(20, 0))};
        // U1.1 at (-5, 0) to U2.1 at (15, 0); the outputs marked free.
        sheet.wires = {wire({mm(-5, 0), mm(-5, 5), mm(15, 5), mm(15, 0)})};
        sheet.noConnects = {noConnect(mm(5, 0)), noConnect(mm(25, 0))};
        schematic.sheets = {sheet};
        QCOMPARE(describe(check(schematic)), QStringList({QStringLiteral("UndrivenInputs U1.1, U2.1")}));

        Schematic tied = schematic;
        tied.sheets[0].powerSymbols = {powerSymbol(QStringLiteral("GND"), mm(5, 5))};
        QCOMPARE(describe(check(tied)), QStringList());

        // R3.2 at (5, 20) on the same wire, its other end free.
        Schematic pulled = schematic;
        pulled.sheets[0].components.append(part(QStringLiteral("R3"), mm(0, 20)));
        pulled.sheets[0].wires.append(wire({mm(5, 5), mm(5, 20)}));
        pulled.sheets[0].noConnects.append(noConnect(mm(-5, 20)));
        QCOMPARE(describe(check(pulled)), QStringList());
    }

    // An unused pin needs no wire and no mark; wired, it is warned of.
    void unusedPins()
    {
        Schematic schematic;
        Sheet sheet;
        // U1.1 (a supply pin) marked free, U1.2 unused and left alone.
        sheet.components = {chip(QStringLiteral("fed"), QStringLiteral("U1"), mm(0, 0))};
        sheet.noConnects = {noConnect(mm(-5, 0))};
        schematic.sheets = {sheet};
        QCOMPARE(describe(check(schematic)), QStringList());

        // U1.2 at (5, 0) wired to R2.1 at (15, 0).
        schematic.sheets[0].components.append(part(QStringLiteral("R2"), mm(20, 0)));
        schematic.sheets[0].wires = {wire({mm(5, 0), mm(15, 0)})};
        schematic.sheets[0].noConnects.append(noConnect(mm(25, 0)));
        const QList<ErcProblem> problems = check(schematic);
        QCOMPARE(describe(problems), QStringList({QStringLiteral("ConnectedUnusedPin U1.2")}));
        QVERIFY(problems.first().at == mm(5, 0));
    }

    void wiresAlongPins()
    {
        Schematic schematic;
        Sheet sheet = cleanSheet();
        // A piece from the end of R1.2 back along its line, its far end
        // held by a label: only the pin tells it.
        Wire piece = wire({mm(5, 0), mm(3, 0)});
        sheet.wires.append(piece);
        sheet.labels = {label(QStringLiteral("X"), mm(3, 0))};
        schematic.sheets = {sheet};
        const QList<ErcProblem> problems = check(schematic);
        QCOMPARE(describe(problems), QStringList({QStringLiteral("WireAlongPin R1.2")}));
        QVERIFY(problems.first().at == mm(4, 0));
        QVERIFY(problems.first().object == piece.id);

        // One only touching the pin's end, or crossing its line, does not.
        schematic.sheets[0].wires[1] = wire({mm(5, 0), mm(5, 10)});
        schematic.sheets[0].wires.append(wire({mm(4, -5), mm(4, 5)}));
        schematic.sheets[0].labels = {label(QStringLiteral("X"), mm(5, 10)),
                                      label(QStringLiteral("X"), mm(4, -5)),
                                      label(QStringLiteral("X"), mm(4, 5))};
        for (const QString &line : describe(check(schematic)))
            QVERIFY(!line.startsWith(QStringLiteral("WireAlongPin")));
    }

    void wiresClosingALoop()
    {
        Schematic schematic;
        Sheet sheet = cleanSheet();
        // A second way from R1.2 to R2.1, under the first.
        Wire around = wire({mm(5, 0), mm(5, 10), mm(15, 10), mm(15, 0)});
        sheet.wires.append(around);
        schematic.sheets = {sheet};
        QList<ErcProblem> problems = check(schematic);
        QCOMPARE(describe(problems), QStringList({QStringLiteral("WireLoop")}));
        QVERIFY(problems.first().at == mm(15, 5));
        QVERIFY(problems.first().object == around.id);

        // Ending on the middle of the first wire closes one as well.
        schematic.sheets[0].wires.last() = wire({mm(5, 0), mm(5, 10), mm(10, 10), mm(10, 0)});
        QCOMPARE(describe(check(schematic)), QStringList({QStringLiteral("WireLoop")}));
        // Crossing it does not.
        schematic.sheets[0].wires.last() = wire({mm(10, 10), mm(10, -10)});
        schematic.sheets[0].labels = {label(QStringLiteral("X"), mm(10, 10)),
                                      label(QStringLiteral("X"), mm(10, -10))};
        QCOMPARE(describe(check(schematic)), QStringList());
    }

    void aComponentWithBothPinsOnOneNet()
    {
        Schematic schematic;
        Sheet sheet;
        sheet.components = {part(QStringLiteral("R1"), mm(0, 0))};
        sheet.wires = {wire({mm(-5, 0), mm(-5, 5), mm(5, 5), mm(5, 0)})};
        schematic.sheets = {sheet};
        const QList<ErcProblem> problems = check(schematic);
        QCOMPARE(describe(problems), QStringList({QStringLiteral("ShortedComponent R1")}));
        QVERIFY(problems.first().object == sheet.components.first().id);
    }

    // An off-board pin on a net that reaches the board wants its wire to
    // lead to a connector on the board; a net of off-board parts alone
    // wants none.
    void offBoardPinsWantAConnector()
    {
        Schematic schematic;
        Sheet sheet = cleanSheet();
        sheet.components[1].designator = QStringLiteral("BA1");
        sheet.components[1].offBoard = true;
        schematic.sheets = {sheet};
        const QList<ErcProblem> problems = check(schematic);
        QCOMPARE(describe(problems),
                 QStringList({QStringLiteral("OffBoardPinWithoutConnector BA1.1")}));
        QCOMPARE(problems.first().at, mm(15, 0));
        QVERIFY(problems.first().object == sheet.components.at(1).id);

        // A connector on the board on the net.
        Component header = part(QStringLiteral("X1"), mm(20, 10));
        header.part = QStringLiteral("connector");
        Sheet joined = sheet;
        joined.components.append(header);
        joined.wires.append(wire({mm(15, 0), mm(15, 10)}));
        joined.noConnects.append(noConnect(mm(25, 10)));
        schematic.sheets = {joined};
        QCOMPARE(describe(check(schematic)), QStringList());

        // A wire that meets a pin on the board before the connector is
        // the board's, not the pin's own.
        Sheet branched = joined;
        branched.components.append(part(QStringLiteral("R3"), mm(20, 5)));
        branched.noConnects.append(noConnect(mm(25, 5)));
        schematic.sheets = {branched};
        QCOMPARE(describe(check(schematic)),
                 QStringList({QStringLiteral("OffBoardPinWithoutConnector BA1.1")}));

        // The same connector off the board takes no wire on the board.
        joined.components.last().offBoard = true;
        schematic.sheets = {joined};
        QCOMPARE(describe(check(schematic)),
                 QStringList({QStringLiteral("OffBoardPinWithoutConnector BA1.1"),
                              QStringLiteral("OffBoardPinWithoutConnector X1.1")}));

        // A label joins the net, not the wire to the connector.
        Sheet named = sheet;
        named.components.append(header);
        named.labels = {label(QStringLiteral("A"), mm(15, 0)), label(QStringLiteral("A"), mm(15, 10))};
        named.noConnects.append(noConnect(mm(25, 10)));
        schematic.sheets = {named};
        QCOMPARE(describe(check(schematic)),
                 QStringList({QStringLiteral("OffBoardPinWithoutConnector BA1.1")}));

        // Off-board parts alone.
        Sheet far = cleanSheet();
        far.components[0].offBoard = true;
        far.components[1].offBoard = true;
        schematic.sheets = {far};
        QCOMPARE(describe(check(schematic)), QStringList());
    }

    // Wires of several off-board pins may branch and meet at one
    // connector, as long as no pin on the board is on them first.
    void offBoardPinsShareAConnector()
    {
        Sheet sheet;
        Component header = part(QStringLiteral("X1"), mm(0, 10));
        header.part = QStringLiteral("connector");
        Component first = part(QStringLiteral("BA1"), mm(20, 20));
        first.offBoard = true;
        Component second = part(QStringLiteral("BA2"), mm(20, 30));
        second.offBoard = true;
        sheet.components = {part(QStringLiteral("R1"), mm(0, 0)), header, first, second};
        // R1.2 to X1.2; off the board X1.2 to BA2.1, with a branch to BA1.1.
        sheet.wires = {wire({mm(5, 0), mm(5, 10)}),
                       wire({mm(5, 10), mm(10, 10), mm(10, 30), mm(15, 30)}),
                       wire({mm(10, 20), mm(15, 20)})};
        sheet.noConnects = {noConnect(mm(-5, 0)), noConnect(mm(-5, 10)), noConnect(mm(25, 20)),
                            noConnect(mm(25, 30))};
        Schematic schematic;
        schematic.sheets = {sheet};
        QCOMPARE(describe(check(schematic)), QStringList());

        // A pin on the board on that wiring makes it the board's net.
        sheet.components.append(part(QStringLiteral("R3"), mm(15, 40)));
        sheet.wires.append(wire({mm(10, 30), mm(10, 40)}));
        sheet.noConnects.append(noConnect(mm(20, 40)));
        schematic.sheets = {sheet};
        QCOMPARE(describe(check(schematic)),
                 QStringList({QStringLiteral("OffBoardPinWithoutConnector BA1.1"),
                              QStringLiteral("OffBoardPinWithoutConnector BA2.1")}));
    }

    void noConnectMarksBelongOnFreePins()
    {
        Schematic schematic;
        Sheet sheet = cleanSheet();
        // On a joined pin, and on no pin at all.
        sheet.noConnects.append(noConnect(mm(5, 0)));
        sheet.noConnects.append(noConnect(mm(50, 50)));
        schematic.sheets = {sheet};
        const QList<ErcProblem> problems = check(schematic);
        QCOMPARE(describe(problems), QStringList({QStringLiteral("MisplacedNoConnect R1.2"),
                                                  QStringLiteral("MisplacedNoConnect")}));
        QVERIFY(problems.at(1).object == sheet.noConnects.last().id);
    }

    void looseLabels()
    {
        Schematic schematic;
        Sheet sheet = cleanSheet();
        sheet.labels = {label(QStringLiteral("A"), mm(10, 0)), label(QStringLiteral("B"), mm(10, 10))};
        schematic.sheets = {sheet};
        QCOMPARE(describe(check(schematic)), QStringList({QStringLiteral("LooseLabel B")}));
    }

    void aNetWithTwoNames()
    {
        Schematic schematic;
        Sheet sheet = cleanSheet();
        sheet.labels = {label(QStringLiteral("B"), mm(8, 0)), label(QStringLiteral("A"), mm(12, 0))};
        schematic.sheets = {sheet};
        const QList<ErcProblem> problems = check(schematic);
        QCOMPARE(describe(problems), QStringList({QStringLiteral("TwoNames A, B")}));
        QCOMPARE(problems.first().sheet, 0);
        QVERIFY(problems.first().object == sheet.labels.at(0).id);
    }

    // A group of pins given a class whose wires were cut apart.
    void aGroupOfPinsOnTwoNets()
    {
        Schematic schematic;
        Sheet sheet = cleanSheet();
        sheet.components.append(part(QStringLiteral("R3"), mm(0, 20)));
        sheet.components.append(part(QStringLiteral("R4"), mm(20, 20)));
        sheet.wires.append(wire({mm(5, 20), mm(15, 20)}));
        sheet.noConnects.append(noConnect(mm(-5, 20)));
        sheet.noConnects.append(noConnect(mm(25, 20)));
        schematic.sheets = {sheet};
        const PinRef r1{sheet.components.at(0).id, QStringLiteral("2")};
        const PinRef r2{sheet.components.at(1).id, QStringLiteral("1")};
        const PinRef r3{sheet.components.at(2).id, QStringLiteral("2")};
        Project project;
        project.pinGroups = {PinGroup{QStringLiteral("Power"), {r1, r2}}};
        QVERIFY(check(schematic, project).isEmpty());
        project.pinGroups.first().pins.append(r3);
        QCOMPARE(describe(check(schematic, project)),
                 QStringList({QStringLiteral("SplitPinGroup Power")}));
    }

    void namesOfTheTableOfNets()
    {
        Schematic schematic;
        Sheet sheet = cleanSheet();
        // R3 to R4: another net with no name.
        sheet.components.append(part(QStringLiteral("R3"), mm(0, 20)));
        sheet.components.append(part(QStringLiteral("R4"), mm(20, 20)));
        sheet.wires.append(wire({mm(5, 20), mm(15, 20)}));
        sheet.noConnects.append(noConnect(mm(-5, 20)));
        sheet.noConnects.append(noConnect(mm(25, 20)));
        schematic.sheets = {sheet};

        Project project;
        // NN1 is held by R1.2 and R2.1; NN2 by pins of a component gone.
        project.netsByPins = {
            NetByPins{QStringLiteral("NN1"), {PinRef{sheet.components.at(0).id, QStringLiteral("2")}}},
            NetByPins{QStringLiteral("NN2"), {PinRef{newObjectId(), QStringLiteral("1")}}},
        };
        // A name with no class names a net for the board only: lost, it loses nothing.
        QVERIFY(check(schematic, project).isEmpty());
        project.classOfNet.insert(QStringLiteral("NN2"), QStringLiteral("Power"));
        QCOMPARE(describe(check(schematic, project)), QStringList({QStringLiteral("LostTableName NN2")}));

        // A label naming the other net NN1.
        schematic.sheets[0].labels = {label(QStringLiteral("NN1"), mm(10, 20))};
        const QList<ErcProblem> problems = check(schematic, project);
        QCOMPARE(describe(problems), QStringList({QStringLiteral("NameOfAnotherNet NN1"),
                                                  QStringLiteral("LostTableName NN2")}));
        QCOMPARE(problems.first().sheet, 0);
        QCOMPARE(problems.last().sheet, -1);
    }
};

QTEST_GUILESS_MAIN(TestErc)
#include "test_erc.moc"
