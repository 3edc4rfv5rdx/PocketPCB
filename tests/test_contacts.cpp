#include "contacts.h"

#include "document.h"
#include "sheetedit.h"
#include "paint.h"
#include "wiring.h"

#include <QtTest>

using namespace ppcb;

namespace {

const Coord MM = NM_PER_MM;

Point mm(Coord x, Coord y)
{
    return Point{x * MM, y * MM};
}

Pin pinAt(const QString &number, const Point &at, PinSide side)
{
    Pin pin;
    pin.number = number;
    pin.at = at;
    pin.side = side;
    return pin;
}

Part partOf(const QString &symbol, const QStringList &footprints, bool connector)
{
    Part part;
    part.symbol = symbol;
    part.footprints = footprints;
    part.prefix = connector ? QStringLiteral("J") : QStringLiteral("R");
    part.prefixGost = connector ? QStringLiteral("X") : QStringLiteral("R");
    part.connector = connector;
    return part;
}

// The library a contact is taken from: the wire pad, its pin 2.54 mm left
// of its origin.
Library source()
{
    Symbol pad;
    pad.pins = {pinAt(QStringLiteral("1"), Point{-PIN_GRID, 0}, PinSide::Left)};
    pad.refAt = Point{0, -PIN_GRID};
    Footprint footprint;
    Library library;
    library.symbols.insert(QLatin1String(WIRE_PAD_PART), pad);
    library.footprints.insert(QLatin1String(WIRE_PAD_PART), footprint);
    library.parts.insert(QLatin1String(WIRE_PAD_PART),
                         partOf(QLatin1String(WIRE_PAD_PART), {QLatin1String(WIRE_PAD_PART)}, true));
    return library;
}

Component component(const QString &part, const QString &designator, const Point &at,
                    bool offBoard)
{
    Component result;
    result.id = newObjectId();
    result.part = part;
    result.designator = designator;
    result.at = at;
    result.offBoard = offBoard;
    result.footprint = offBoard ? QString() : QStringLiteral("small");
    return result;
}

// A jack off the board, its pin 1 at (-5, 0) going left to a resistor on
// the board, its pin 2 at (5, 0) on a switch also off it; a second jack,
// turned, whose pin 2 goes down to the resistor's other pin.
struct Amplifier
{
    Design design;
    ObjectId jack;
    ObjectId otherJack;
};

Amplifier amplifier()
{
    Amplifier result;
    Library &library = result.design.library;
    Symbol two;
    two.pins = {pinAt(QStringLiteral("1"), mm(-5, 0), PinSide::Left),
                pinAt(QStringLiteral("2"), mm(5, 0), PinSide::Right)};
    library.symbols.insert(QStringLiteral("two"), two);
    library.footprints.insert(QStringLiteral("small"), Footprint());
    library.parts.insert(QStringLiteral("jack"), partOf(QStringLiteral("two"), {}, false));
    library.parts.insert(QStringLiteral("resistor"),
                         partOf(QStringLiteral("two"), {QStringLiteral("small")}, false));
    Sheet sheet;
    const Component jack = component(QStringLiteral("jack"), QStringLiteral("XS1"), mm(0, 0), true);
    // Its pin 2 at (-10, 0), on the jack's pin 1; its pin 1 at (-20, 0).
    const Component resistor =
        component(QStringLiteral("resistor"), QStringLiteral("R1"), mm(-15, 0), false);
    // Its pin 1 at (5, 0), on the jack's pin 2.
    const Component toggle =
        component(QStringLiteral("jack"), QStringLiteral("SA1"), mm(10, 0), true);
    // Turned a quarter: its pin 2 at (-20, -5), above the resistor's pin 1,
    // pointing down to it.
    Component other = component(QStringLiteral("jack"), QStringLiteral("XS2"), mm(-20, -10), true);
    other.rotation = 90;
    sheet.components = {jack, resistor, toggle, other};
    Wire link;
    link.id = newObjectId();
    link.points = {mm(-5, 0), mm(-10, 0)};
    Wire down;
    down.id = newObjectId();
    down.points = {mm(-20, -5), mm(-20, 0)};
    sheet.wires = {link, down};
    result.design.schematic.sheets = {sheet};
    result.jack = jack.id;
    result.otherJack = other.id;
    return result;
}

const Component *placedContact(const Design &design, const PlacedContacts &placed,
                               const Point &pinPoint)
{
    for (const Component &each : design.schematic.sheets.first().components) {
        if (placed.placed.contains(each.id)
            && componentPoint(each, Point{-PIN_GRID, 0}) == pinPoint)
            return &each;
    }
    return nullptr;
}

} // namespace

class TestContacts : public QObject
{
    Q_OBJECT

private slots:
    // Every pin of an off-board part gets a wire pad, whatever it is joined
    // to: the two jacks and the switch, two pins each, but the jack's pin 2
    // and the switch's pin 1 meet at (5, 0) and share one.
    void everyPinOfAnOffBoardPartGetsAPad()
    {
        const Amplifier amp = amplifier();
        const PlacedContacts placed = withContactsPlaced(amp.design, source());
        QCOMPARE(placed.placed.size(), 5);
        int atMeeting = 0;
        for (const Component &each : placed.design.schematic.sheets.first().components) {
            if (placed.placed.contains(each.id)
                && componentPoint(each, Point{-PIN_GRID, 0}) == mm(5, 0))
                ++atMeeting;
        }
        QCOMPARE(atMeeting, 1);
        QVERIFY(placed.design.library.parts.contains(QLatin1String(WIRE_PAD_PART)));

        // On the jack's pin, its body further left, on the wire.
        const Component *left = placedContact(placed.design, placed, mm(-5, 0));
        QVERIFY(left != nullptr);
        QCOMPARE(left->rotation, 180);
        QCOMPARE(left->at, (mm(-5, 0) - Point{PIN_GRID, 0}));
        QVERIFY(!left->offBoard);
        QCOMPARE(left->footprint, QLatin1String(WIRE_PAD_PART));
        // Its designator turned with it: below, as the turn puts it.
        QCOMPARE(left->refAt, (Point{0, PIN_GRID}));

        // The turned jack's pin points down: so does its contact.
        const Component *down = placedContact(placed.design, placed, mm(-20, -5));
        QVERIFY(down != nullptr);
        QCOMPARE(down->rotation, 90);

        // Numbered on: J1 to J5.
        QSet<QString> designators;
        for (const Component &each : placed.design.schematic.sheets.first().components) {
            if (placed.placed.contains(each.id))
                designators.insert(each.designator);
        }
        QCOMPARE(designators, QSet<QString>({QStringLiteral("J1"), QStringLiteral("J2"),
                                             QStringLiteral("J3"), QStringLiteral("J4"),
                                             QStringLiteral("J5")}));
    }

    // A pin marked not connected gets none.
    void aPinMarkedNotConnectedGetsNone()
    {
        Amplifier amp = amplifier();
        NoConnect mark;
        mark.id = newObjectId();
        // The turned jack's pin 1, joined to nothing.
        mark.at = mm(-20, -15);
        amp.design.schematic.sheets[0].noConnects.append(mark);
        const PlacedContacts placed = withContactsPlaced(amp.design, source(), {amp.otherJack});
        QCOMPARE(placed.placed.size(), 1);
        QVERIFY(placedContact(placed.design, placed, mm(-20, -15)) == nullptr);
    }

    // The contacts standing on the pins of an off-board part go with it;
    // none for a part on the board or one with no contacts.
    void contactsGoWithTheirPart()
    {
        const Amplifier amp = amplifier();
        const PlacedContacts placed = withContactsPlaced(amp.design, source(), {amp.otherJack});
        const Sheet &sheet = placed.design.schematic.sheets.first();
        const Library &library = placed.design.library;
        QCOMPARE(contactsOnPinsOf(sheet, library, {amp.otherJack}), placed.placed);
        QVERIFY(contactsOnPinsOf(sheet, library, {amp.jack}).isEmpty());
        // A contact chosen with its part is no more.
        const ObjectId one = *placed.placed.cbegin();
        QCOMPARE(contactsOnPinsOf(sheet, library, {amp.otherJack, one}).size(), 1);
        // The pins moved off sideways: the contacts stay. (Along the turned
        // jack, by 10 mm, one pin would land on the other's contact.)
        const Sheet moved = movedObjects(sheet, {amp.otherJack}, mm(10, 0));
        QVERIFY(contactsOnPinsOf(moved, library, {amp.otherJack}).isEmpty());
    }

    // Deleting off-board parts takes the contacts on their pins, but not a
    // locked one, nor one another off-board part's pin still ends on.
    void contactsAreDeletedWithTheirPart()
    {
        Amplifier amp = amplifier();
        ObjectId toggle;
        for (const Component &each : amp.design.schematic.sheets.first().components) {
            if (each.designator == QStringLiteral("SA1"))
                toggle = each.id;
        }
        const PlacedContacts placed = withContactsPlaced(amp.design, source());
        Sheet sheet = placed.design.schematic.sheets.first();
        const Library &library = placed.design.library;
        QCOMPARE(contactsDeletedWith(sheet, library, {amp.otherJack}),
                 contactsOnPinsOf(sheet, library, {amp.otherJack}));
        QCOMPARE(contactsDeletedWith(sheet, library, {amp.otherJack}).size(), 2);
        // The jack's pin 2 meets the switch's pin 1: that pad stays with the
        // switch.
        QCOMPARE(contactsDeletedWith(sheet, library, {amp.jack}).size(), 1);
        QCOMPARE(contactsDeletedWith(sheet, library, {amp.jack, toggle}).size(), 3);
        const ObjectId one = *contactsOnPinsOf(sheet, library, {amp.otherJack}).cbegin();
        for (Component &each : sheet.components) {
            if (each.id == one)
                each.locked = true;
        }
        QCOMPARE(contactsDeletedWith(sheet, library, {amp.otherJack}).size(), 1);
        QVERIFY(!contactsDeletedWith(sheet, library, {amp.otherJack}).contains(one));
    }

    // A locked contact holds its off-board part where it is, as if the part
    // were locked; unlocked, it goes with the part.
    void aLockedContactHoldsItsPart()
    {
        const Amplifier amp = amplifier();
        const PlacedContacts placed = withContactsPlaced(amp.design, source(), {amp.otherJack});
        Sheet sheet = placed.design.schematic.sheets.first();
        const Library &library = placed.design.library;
        QVERIFY(heldByLockedContacts(sheet, library, {amp.otherJack}).isEmpty());
        const ObjectId one = *placed.placed.cbegin();
        for (Component &each : sheet.components) {
            if (each.id == one)
                each.locked = true;
        }
        QCOMPARE(heldByLockedContacts(sheet, library, {amp.otherJack, amp.jack}),
                 QSet<ObjectId>({amp.otherJack}));
        QCOMPARE(lockedContactsOnPinsOf(sheet, library, {amp.otherJack}), QSet<ObjectId>({one}));
    }

    // A pin with a wire pad on its end gets no other.
    void aPinWithAPadGetsNoMore()
    {
        const Amplifier amp = amplifier();
        const PlacedContacts once = withContactsPlaced(amp.design, source());
        const PlacedContacts twice = withContactsPlaced(once.design, source());
        QVERIFY(twice.placed.isEmpty());
        QCOMPARE(twice.design, once.design);
    }

    // Only the parts asked for: the turned jack's two pins.
    void onlyTheChosenOffBoardPartsGetContacts()
    {
        const Amplifier amp = amplifier();
        const PlacedContacts placed = withContactsPlaced(amp.design, source(), {amp.otherJack});
        QCOMPARE(placed.placed.size(), 2);
        QVERIFY(placedContact(placed.design, placed, mm(-20, -5)) != nullptr);
        QVERIFY(placedContact(placed.design, placed, mm(-20, -15)) != nullptr);
        // Then the first jack: its own two, the other's kept.
        const PlacedContacts then = withContactsPlaced(placed.design, source(), {amp.jack});
        QCOMPARE(then.placed.size(), 2);
    }

    // A wire pad on the board is labelled with the off-board pins of its
    // net, or the name given to the net when it has none; other parts are
    // not.
    void wirePadsAreLabelledWhereTheirWireGoes()
    {
        Amplifier amp = amplifier();
        const QList<Net> all = nets(amp.design.schematic, amp.design.library);
        QString jackNet;
        for (const Net &net : all) {
            const bool jack = std::any_of(net.pins.cbegin(), net.pins.cend(), [](const NetPin &p) {
                return p.designator == QStringLiteral("XS1") && p.number == QStringLiteral("1");
            });
            if (jack)
                jackNet = net.name;
        }
        QVERIFY(!jackNet.isEmpty());
        // A wire pad of the schematic on the board, and a potentiometer on
        // wire pads, whose wires are its own.
        const Library wirePads = source();
        amp.design.library.parts.insert(QLatin1String(WIRE_PAD_PART),
                                        wirePads.parts.value(QLatin1String(WIRE_PAD_PART)));
        amp.design.library.symbols.insert(QLatin1String(WIRE_PAD_PART),
                                          wirePads.symbols.value(QLatin1String(WIRE_PAD_PART)));
        amp.design.library.footprints.insert(QLatin1String(WIRE_PAD_PART), Footprint());
        amp.design.library.parts.insert(
            QStringLiteral("pot"),
            partOf(QStringLiteral("two"), {QLatin1String(WIRE_PAD_PART)}, false));
        Component padComponent =
            component(QLatin1String(WIRE_PAD_PART), QStringLiteral("X9"), mm(50, 50), false);
        padComponent.footprint = QLatin1String(WIRE_PAD_PART);
        Component potComponent =
            component(QStringLiteral("pot"), QStringLiteral("R9"), mm(60, 50), false);
        potComponent.footprint = QLatin1String(WIRE_PAD_PART);
        amp.design.schematic.sheets[0].components.append(padComponent);
        amp.design.schematic.sheets[0].components.append(potComponent);
        Placement pad;
        pad.id = newObjectId();
        pad.component = padComponent.id;
        pad.footprint = QLatin1String(WIRE_PAD_PART);
        pad.padNets.insert(QStringLiteral("1"), jackNet);
        QCOMPARE(wirePadLabel(pad, all, amp.design.schematic, amp.design.library),
                 QStringLiteral("XS1.1"));
        // A net with no off-board pin is told by the name it was given; a
        // name made up says nothing, as on a connector's contact.
        QList<Net> withGround = all;
        Net ground;
        ground.name = QStringLiteral("GND");
        ground.named = true;
        withGround.append(ground);
        Net temp;
        temp.name = QStringLiteral("Temp5");
        withGround.append(temp);
        Placement other = pad;
        other.padNets.insert(QStringLiteral("1"), QStringLiteral("GND"));
        QCOMPARE(wirePadLabel(other, withGround, amp.design.schematic, amp.design.library),
                 QStringLiteral("GND"));
        QCOMPARE(contactLabel(QStringLiteral("GND"), withGround, amp.design.schematic),
                 QStringLiteral("GND"));
        other.padNets.insert(QStringLiteral("1"), QStringLiteral("Temp5"));
        QVERIFY(wirePadLabel(other, withGround, amp.design.schematic, amp.design.library)
                    .isEmpty());
        QVERIFY(contactLabel(QStringLiteral("Temp5"), withGround, amp.design.schematic).isEmpty());
        // Standing apart on a net given a name: its off-board pins still
        // come first, as on a connector's contact.
        QList<Net> named = all;
        for (Net &net : named) {
            if (net.name == jackNet)
                net.named = true;
        }
        QCOMPARE(wirePadLabel(pad, named, amp.design.schematic, amp.design.library),
                 QStringLiteral("XS1.1"));
        QCOMPARE(contactLabel(jackNet, named, amp.design.schematic), QStringLiteral("XS1.1"));
        // A wire pad whose pin stands on an off-board pin is labelled with
        // that pin alone, whatever else its net holds.
        Component onToggle = padComponent;
        onToggle.id = newObjectId();
        onToggle.designator = QStringLiteral("X10");
        onToggle.at = mm(15, 0) + Point{PIN_GRID, 0};
        Design touched = amp.design;
        touched.schematic.sheets[0].components.append(onToggle);
        Placement onTogglePad = pad;
        onTogglePad.component = onToggle.id;
        QCOMPARE(wirePadLabel(onTogglePad, all, touched.schematic, touched.library),
                 QStringLiteral("SA1.2"));
        Placement resistor = pad;
        resistor.id = newObjectId();
        resistor.footprint = QStringLiteral("small");
        Placement pot = pad;
        pot.id = newObjectId();
        pot.component = potComponent.id;
        Placement hidden = pad;
        hidden.id = newObjectId();
        hidden.showLabel = false;
        QVERIFY(isWirePad(pad, amp.design));
        QVERIFY(!isWirePad(resistor, amp.design));
        QVERIFY(!isWirePad(pot, amp.design));

        // The document makes the labels, for wire pads that show them; they
        // are not part of what is saved or compared.
        amp.design.board.placements = {pad, resistor, pot, hidden};
        Document document;
        document.startNew();
        document.change(QStringLiteral("Board"), amp.design);
        const QList<Placement> &placements = document.design().board.placements;
        QCOMPARE(placements.at(0).padLabel, QStringLiteral("XS1.1"));
        QVERIFY(placements.at(1).padLabel.isEmpty());
        QVERIFY(placements.at(2).padLabel.isEmpty());
        QVERIFY(placements.at(3).padLabel.isEmpty());
        // A label alone is no change: no step is made for it.
        const int steps = document.undoStack()->count();
        Design unlabelled = document.design();
        unlabelled.board.placements[0].padLabel.clear();
        QVERIFY(unlabelled == document.design());
        document.change(QStringLiteral("Nothing"), unlabelled);
        QCOMPARE(document.undoStack()->count(), steps);

        // On the screen always, in place of the value; on the silkscreen
        // only while the value is shown.
        const Placement &labelled = placements.at(0);
        QCOMPARE(placementTextShown(labelled, ComponentText::Value), QStringLiteral("XS1.1"));
        QVERIFY(placementTextOnSilkscreen(labelled, ComponentText::Value).isEmpty());
        Placement onSilk = labelled;
        onSilk.showValue = true;
        QCOMPARE(placementTextOnSilkscreen(onSilk, ComponentText::Value), QStringLiteral("XS1.1"));
    }

    // The contacts of a connector on the board are labelled with the
    // off-board pins of their nets, else with a name given to the net; a
    // name made up says nothing.
    void connectorContactsAreLabelled()
    {
        Amplifier amp = amplifier();
        Footprint row;
        for (int i = 0; i < 2; ++i) {
            Pad pad;
            pad.number = QString::number(i + 1);
            pad.at = Point{(2 * i - 1) * 1270000, 0};
            pad.sizeX = 1700000;
            pad.sizeY = 1700000;
            row.pads.append(pad);
        }
        amp.design.library.footprints.insert(QStringLiteral("row"), row);
        amp.design.library.parts.insert(QStringLiteral("header"),
                                        partOf(QStringLiteral("two"), {QStringLiteral("row")}, true));
        // A header on the board whose pin 2 bears a label, and a lone
        // resistor whose net has a made-up name.
        Component header = component(QStringLiteral("header"), QStringLiteral("X1"), mm(0, 30), false);
        header.footprint = QStringLiteral("row");
        Component lone = component(QStringLiteral("resistor"), QStringLiteral("R5"), mm(40, 30), false);
        amp.design.schematic.sheets[0].components.append(header);
        amp.design.schematic.sheets[0].components.append(lone);
        Label in;
        in.id = newObjectId();
        in.text = QStringLiteral("IN");
        in.at = mm(5, 30);
        amp.design.schematic.sheets[0].labels.append(in);
        const QList<Net> all = nets(amp.design.schematic, amp.design.library);
        const auto netOf = [&all](const QString &designator, const QString &number) {
            for (const Net &net : all) {
                for (const NetPin &pin : net.pins) {
                    if (pin.designator == designator && pin.number == number)
                        return net.name;
                }
            }
            return QString();
        };
        const QString jackNet = netOf(QStringLiteral("XS1"), QStringLiteral("1"));
        QCOMPARE(contactLabel(jackNet, all, amp.design.schematic), QStringLiteral("XS1.1"));
        QCOMPARE(contactLabel(netOf(QStringLiteral("X1"), QStringLiteral("2")), all,
                              amp.design.schematic),
                 QStringLiteral("IN"));
        QVERIFY(contactLabel(netOf(QStringLiteral("R5"), QStringLiteral("1")), all,
                             amp.design.schematic)
                    .isEmpty());
        QVERIFY(contactLabel(QStringLiteral("absent"), all, amp.design.schematic).isEmpty());

        // Made for the header, not for the resistor.
        Placement onBoard;
        onBoard.id = newObjectId();
        onBoard.component = header.id;
        onBoard.footprint = QStringLiteral("row");
        onBoard.at = mm(10, 10);
        onBoard.padNets.insert(QStringLiteral("1"), jackNet);
        onBoard.padNets.insert(QStringLiteral("2"), netOf(QStringLiteral("X1"), QStringLiteral("2")));
        Placement resistor = onBoard;
        resistor.id = newObjectId();
        resistor.component = lone.id;
        amp.design.board.placements = {onBoard, resistor};
        QVERIFY(hasContactLabels(onBoard, amp.design));
        QVERIFY(!hasContactLabels(resistor, amp.design));
        const Board labelled = withPadLabels(amp.design);
        QCOMPARE(labelled.placements.at(0).contactLabels,
                 (QMap<QString, QString>{{QStringLiteral("1"), QStringLiteral("XS1.1")},
                                         {QStringLiteral("2"), QStringLiteral("IN")}}));
        QVERIFY(labelled.placements.at(1).contactLabels.isEmpty());

        // A single row across: each label above its pad, running up from
        // half a pad and a gap above its middle.
        const Placement &placed = labelled.placements.at(0);
        QList<ContactLabelPlace> places = contactLabelPlaces(placed, row);
        QCOMPARE(places.size(), 2);
        QCOMPARE(places.at(0).text, QStringLiteral("XS1.1"));
        QVERIFY(qAbs(places.at(0).at.x() - 8.73) < 1e-6);
        QVERIFY(qAbs(places.at(0).at.y() - 8.65) < 1e-6);
        QVERIFY(places.at(0).align == TextAlign::Left);
        QVERIFY(qAbs(places.at(0).turn.map(QPointF(1, 0)).y() + 1) < 1e-6);
        // Turned a quarter on the board: the labels go right, unturned.
        Placement turned = placed;
        turned.rotation = 90;
        places = contactLabelPlaces(turned, row);
        QVERIFY(qAbs(places.at(0).at.x() - 11.35) < 1e-6);
        QVERIFY(places.at(0).align == TextAlign::Left);
        QVERIFY(qAbs(places.at(0).turn.map(QPointF(1, 0)).x() - 1) < 1e-6);
    }

    void withoutTheWirePadNothingIsPlaced()
    {
        const Amplifier amp = amplifier();
        const PlacedContacts placed = withContactsPlaced(amp.design, Library());
        QVERIFY(placed.placed.isEmpty());
        QCOMPARE(placed.design, amp.design);
    }
};

QTEST_GUILESS_MAIN(TestContacts)
#include "test_contacts.moc"
