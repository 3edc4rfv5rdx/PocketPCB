#include "bom.h"
#include "contacts.h"

#include <QtTest>

using namespace ppcb;

namespace {

Component component(quint64 id, const QString &designator, const QString &value,
                    int powerMw = 0, const QString &part = QStringLiteral("resistor"))
{
    Component result;
    result.id = ObjectId{id};
    result.part = part;
    result.footprint = QStringLiteral("resistor-10.16");
    result.designator = designator;
    result.value = value;
    result.powerMw = powerMw;
    return result;
}

} // namespace

class TestBom : public QObject
{
    Q_OBJECT

private slots:
    // R2 comes before R10, and C before R.
    void designatorsSortByTheirNumbers()
    {
        QVERIFY(designatorLess(QStringLiteral("R2"), QStringLiteral("R10")));
        QVERIFY(!designatorLess(QStringLiteral("R10"), QStringLiteral("R2")));
        QVERIFY(designatorLess(QStringLiteral("C9"), QStringLiteral("R1")));
    }

    // Three or more numbered one after another are a range; two, a gap,
    // another prefix or a letter after the number break it.
    void designatorsInARowAreARange()
    {
        const auto ranges = [](const char *list) {
            return designatorRanges(QString::fromLatin1(list).split(QLatin1Char(' ')));
        };
        QCOMPARE(ranges("J1 J2 J3 J4"), QStringLiteral("J1...J4"));
        QCOMPARE(ranges("R1 R2"), QStringLiteral("R1, R2"));
        QCOMPARE(ranges("R1 R2 R3 R5 R7 R8 R9"), QStringLiteral("R1...R3, R5, R7...R9"));
        QCOMPARE(ranges("C9 R10 R11"), QStringLiteral("C9, R10, R11"));
        QCOMPARE(ranges("VD3 VD3a VD4 VD5"), QStringLiteral("VD3, VD3a, VD4, VD5"));
        QCOMPARE(ranges("X1"), QStringLiteral("X1"));
        QCOMPARE(designatorRanges(QStringList()), QString());
    }

    // Parts alike on every sheet make one row; another value or power
    // makes another; rows go by their first designators.
    void alikePartsMakeOneRow()
    {
        Schematic schematic;
        Sheet first;
        first.components = {component(1, QStringLiteral("R10"), QStringLiteral("10k")),
                            component(2, QStringLiteral("R2"), QStringLiteral("10k")),
                            component(3, QStringLiteral("R3"), QStringLiteral("1k"))};
        Sheet second;
        second.components = {component(4, QStringLiteral("R1"), QStringLiteral("10k")),
                             component(5, QStringLiteral("R4"), QStringLiteral("10k"), 2000)};
        schematic.sheets = {first, second};
        const QList<BomRow> rows = bomRows(schematic, Library());
        QCOMPARE(rows.size(), 3);
        QCOMPARE(rows.at(0).designators,
                 QStringList({QStringLiteral("R1"), QStringLiteral("R2"), QStringLiteral("R10")}));
        QCOMPARE(rows.at(0).ids, QSet<ObjectId>({ObjectId{1}, ObjectId{2}, ObjectId{4}}));
        QCOMPARE(rows.at(1).designators, QStringList({QStringLiteral("R3")}));
        QCOMPARE(rows.at(2).designators, QStringList({QStringLiteral("R4")}));
        QCOMPARE(rows.at(2).powerMw, 2000);
    }

    // The units of a part of several are one part: their designator once,
    // all their components in the row.
    void unitsOfOnePartAreListedOnce()
    {
        Library library;
        Part dual;
        dual.symbol = QStringLiteral("a");
        dual.units = {QStringLiteral("b")};
        library.parts.insert(QStringLiteral("dual"), dual);
        Schematic schematic;
        Sheet sheet;
        sheet.components = {component(1, QStringLiteral("U1"), QStringLiteral("LM358"), 0,
                                      QStringLiteral("dual")),
                            component(2, QStringLiteral("U1"), QStringLiteral("LM358"), 0,
                                      QStringLiteral("dual")),
                            component(3, QStringLiteral("U2"), QStringLiteral("LM358"), 0,
                                      QStringLiteral("dual"))};
        sheet.components[1].unit = 1;
        schematic.sheets = {sheet};
        const QList<BomRow> rows = bomRows(schematic, library);
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.at(0).designators, QStringList({QStringLiteral("U1"), QStringLiteral("U2")}));
        QCOMPARE(rows.at(0).ids, QSet<ObjectId>({ObjectId{1}, ObjectId{2}, ObjectId{3}}));
    }

    void commonFootprintsAreThoseOfEveryPart()
    {
        Library library;
        library.parts[QStringLiteral("a")].footprints = {QStringLiteral("x"), QStringLiteral("y"),
                                                         QStringLiteral("z")};
        library.parts[QStringLiteral("b")].footprints = {QStringLiteral("z"), QStringLiteral("y")};
        BomRow a;
        a.part = QStringLiteral("a");
        BomRow b;
        b.part = QStringLiteral("b");
        BomRow link;
        link.link = true;
        BomRow missing;
        missing.part = QStringLiteral("none");
        QCOMPARE(commonFootprints({a, link}, library), library.parts.value(a.part).footprints);
        QCOMPARE(commonFootprints({a, b}, library),
                 QStringList({QStringLiteral("y"), QStringLiteral("z")}));
        QVERIFY(commonFootprints({a, missing}, library).isEmpty());
        QVERIFY(commonFootprints({}, library).isEmpty());
    }

    // A wire pad is a pad on the board, nothing to buy: it has no row. A
    // part that stands on wire pads for its own wires, being no connector,
    // has one.
    void wirePadsAreLeftOut()
    {
        Library library;
        Part pad;
        pad.connector = true;
        library.parts.insert(QLatin1String(WIRE_PAD_PART), pad);
        library.parts.insert(QStringLiteral("pot"), Part());
        Component wirePad = component(1, QStringLiteral("J1"), QString(), 0,
                                      QLatin1String(WIRE_PAD_PART));
        wirePad.footprint = QLatin1String(WIRE_PAD_PART);
        Component pot = component(2, QStringLiteral("R1"), QStringLiteral("10k"), 0,
                                  QStringLiteral("pot"));
        pot.footprint = QLatin1String(WIRE_PAD_PART);
        Schematic schematic;
        Sheet sheet;
        sheet.components = {wirePad, pot};
        schematic.sheets = {sheet};
        const QList<BomRow> rows = bomRows(schematic, library);
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.at(0).designators, QStringList({QStringLiteral("R1")}));
    }

    // The rows of a group stay together, the groups in the order of their
    // first designators, rows without a group last.
    void rowsGoByGroups()
    {
        Library library;
        Part resistor;
        resistor.group = QStringLiteral("resistors");
        Part capacitor;
        capacitor.group = QStringLiteral("capacitors");
        library.parts.insert(QStringLiteral("resistor"), resistor);
        library.parts.insert(QStringLiteral("trimmer"), resistor);
        library.parts.insert(QStringLiteral("capacitor"), capacitor);
        Schematic schematic;
        Sheet sheet;
        sheet.components = {
            component(1, QStringLiteral("RV1"), QStringLiteral("10k"), 0, QStringLiteral("trimmer")),
            component(2, QStringLiteral("R1"), QStringLiteral("1k")),
            component(3, QStringLiteral("C1"), QStringLiteral("1u"), 0, QStringLiteral("capacitor")),
            component(4, QStringLiteral("B1"), QString(), 0, QStringLiteral("unknown"))};
        schematic.sheets = {sheet};
        const QList<BomRow> rows = bomRows(schematic, library);
        QCOMPARE(rows.size(), 4);
        QCOMPARE(rows.at(0).designators, QStringList({QStringLiteral("C1")}));
        QCOMPARE(rows.at(1).designators, QStringList({QStringLiteral("R1")}));
        QCOMPARE(rows.at(2).designators, QStringList({QStringLiteral("RV1")}));
        QCOMPARE(rows.at(2).group, QStringLiteral("resistors"));
        QCOMPARE(rows.at(3).designators, QStringList({QStringLiteral("B1")}));
        QVERIFY(rows.at(3).group.isEmpty());
    }

    // A mating part makes a row of its own after the parts, one for each
    // component of a part naming it, the units of one part counted once;
    // the mating part's value goes with it.
    void matingPartsFollowTheParts()
    {
        Library library;
        Part header;
        header.group = QStringLiteral("connectors");
        header.mating = QStringLiteral("housing");
        Part dualHeader = header;
        dualHeader.units = {QStringLiteral("b")};
        Part housing;
        housing.value = QStringLiteral("XHP-2");
        library.parts.insert(QStringLiteral("header"), header);
        library.parts.insert(QStringLiteral("dual"), dualHeader);
        library.parts.insert(QStringLiteral("housing"), housing);
        Schematic schematic;
        Sheet sheet;
        sheet.components = {
            component(1, QStringLiteral("X2"), QString(), 0, QStringLiteral("header")),
            component(2, QStringLiteral("X1"), QString(), 0, QStringLiteral("header")),
            component(3, QStringLiteral("X3"), QString(), 0, QStringLiteral("dual")),
            component(4, QStringLiteral("X3"), QString(), 0, QStringLiteral("dual")),
            component(5, QStringLiteral("R1"), QStringLiteral("1k"))};
        sheet.components[3].unit = 1;
        schematic.sheets = {sheet};
        const QList<BomRow> rows = bomRows(schematic, library);
        QCOMPARE(rows.size(), 4);
        QVERIFY(!rows.at(0).mating && !rows.at(1).mating && !rows.at(2).mating);
        const BomRow &mating = rows.at(3);
        QVERIFY(mating.mating);
        QCOMPARE(mating.group, QLatin1String(MATING_GROUP));
        QCOMPARE(mating.part, QStringLiteral("housing"));
        QCOMPARE(mating.value, QStringLiteral("XHP-2"));
        QCOMPARE(mating.designators, QStringList({QStringLiteral("X1"), QStringLiteral("X2"),
                                                  QStringLiteral("X3")}));
        QCOMPARE(mating.ids, QSet<ObjectId>({ObjectId{1}, ObjectId{2}, ObjectId{3}, ObjectId{4}}));
        QVERIFY(mating.footprint.isEmpty());
    }

    // The power most components have, the lower one on a tie; none
    // without powers.
    void commonPowerCountsComponents()
    {
        Schematic schematic;
        Sheet first;
        first.components = {component(1, QStringLiteral("R1"), QString(), 500),
                            component(2, QStringLiteral("R2"), QString(), 250),
                            component(3, QStringLiteral("C1"), QString())};
        Sheet second;
        second.components = {component(4, QStringLiteral("R3"), QString(), 250),
                             component(5, QStringLiteral("C2"), QString()),
                             component(6, QStringLiteral("C3"), QString())};
        schematic.sheets = {first, second};
        // Every sheet counts.
        QCOMPARE(commonPowerMw(schematic), 250);
        // A tie: the lower.
        schematic.sheets[1].components.append(component(7, QStringLiteral("R4"), QString(), 500));
        QCOMPARE(commonPowerMw(schematic), 250);
        schematic.sheets[1].components.append(component(8, QStringLiteral("R5"), QString(), 500));
        QCOMPARE(commonPowerMw(schematic), 500);
        QCOMPARE(commonPowerMw(Schematic()), 0);
    }

    // A field with a comma or a quote is quoted, its quotes doubled.
    void csvQuotesWhatNeedsIt()
    {
        const QList<QStringList> table = {{QStringLiteral("A"), QStringLiteral("B")},
                                          {QStringLiteral("R1, R2"), QStringLiteral("say \"hi\"")}};
        QCOMPARE(csvOf(table),
                 QStringLiteral("A,B\r\n\"R1, R2\",\"say \"\"hi\"\"\"\r\n"));
    }

    // Columns as wide as their widest field, a rule under the heading.
    void plainTextLinesUpColumns()
    {
        const QList<QStringList> table = {{QStringLiteral("Ref"), QStringLiteral("Qty")},
                                          {QStringLiteral("R1, R2"), QStringLiteral("2")}};
        QCOMPARE(plainTextOf(table), QStringLiteral("Ref     Qty\n"
                                                    "-----------\n"
                                                    "R1, R2  2\n"));
    }

    // Wire links of one kind and length make one row: a bare one as long
    // as its holes are apart, an insulated one with room to go round and a
    // lead at each end, rounded up to 5 mm.
    void wireLinksMakeRowsByLength()
    {
        QCOMPARE(insulatedLinkLength(mmToNm(25)), mmToNm(40));
        QCOMPARE(insulatedLinkLength(mmToNm(30)), mmToNm(50));
        QCOMPARE(bareLinkLength(mmToNm(10.16)), mmToNm(21));
        QCOMPARE(bareLinkLength(mmToNm(5)), mmToNm(15));
        Board board;
        const auto add = [&board](quint64 id, const QString &designator, Point to, bool insulated) {
            WireLink link;
            link.id = ObjectId{id};
            link.designator = designator;
            link.to = to;
            link.insulated = insulated;
            board.links.append(link);
        };
        add(1, QStringLiteral("JP3"), Point{mmToNm(5.08), 0}, false);
        add(2, QStringLiteral("JP2"), Point{0, mmToNm(10.16)}, false);
        add(3, QStringLiteral("JP1"), Point{0, mmToNm(5.08)}, false);
        add(4, QStringLiteral("JP4"), Point{mmToNm(18), mmToNm(24)}, true);
        const QList<BomRow> rows = linkRows(board);
        QCOMPARE(rows.size(), 3);
        QCOMPARE(rows.at(0).designators,
                 QStringList({QStringLiteral("JP1"), QStringLiteral("JP3")}));
        QCOMPARE(rows.at(0).ids, QSet<ObjectId>({ObjectId{1}, ObjectId{3}}));
        QCOMPARE(rows.at(0).length, mmToNm(5.08));
        QVERIFY(rows.at(0).link && !rows.at(0).insulated);
        QCOMPARE(rows.at(0).group, QString::fromLatin1(LINK_GROUP));
        QCOMPARE(rows.at(1).designators, QStringList({QStringLiteral("JP2")}));
        QCOMPARE(rows.at(1).length, mmToNm(10.16));
        QVERIFY(rows.at(2).insulated);
        QCOMPARE(rows.at(2).length, mmToNm(50));
    }

    // A group heading is not measured, starts with "=== " and gets an empty
    // line before it unless it follows the rule.
    void plainTextSetsGroupHeadingsApart()
    {
        const QList<QStringList> table = {{QStringLiteral("Ref"), QStringLiteral("Qty")},
                                          {QStringLiteral("Capacitors")},
                                          {QStringLiteral("C1"), QStringLiteral("1")},
                                          {QStringLiteral("Resistors")},
                                          {QStringLiteral("R1"), QStringLiteral("1")}};
        QCOMPARE(plainTextOf(table), QStringLiteral("Ref  Qty\n"
                                                    "--------\n"
                                                    "=== Capacitors\n"
                                                    "C1   1\n"
                                                    "\n"
                                                    "=== Resistors\n"
                                                    "R1   1\n"));
    }
};

QTEST_GUILESS_MAIN(TestBom)
#include "test_bom.moc"
