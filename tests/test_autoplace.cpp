#include "autoplace.h"

#include "boardedit.h"
#include "channels.h"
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

// No part of 'board' lies over another.
bool partsApart(const Board &board, const Library &library)
{
    for (const Placement &a : board.placements) {
        for (const Placement &b : board.placements) {
            if (a.id != b.id
                && placementBodyRect(a, library).intersects(placementBodyRect(b, library)))
                return false;
        }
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
                QVERIFY(!a.adjusted(-0.59, -0.59, 0.59, 0.59).intersects(b));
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

    // A locked part over the edge of the board, its pad on it, draws the
    // parts joined to it.
    void joinedToAPartOverTheEdgeNear()
    {
        Design design = emptyBoard();
        addPart(design, QStringLiteral("X1"), QStringLiteral("res"), mm(0, 5.08), QString(),
                QStringLiteral("A"));
        design.board.placements.last().locked = true;
        const ObjectId id = addPart(design, QStringLiteral("R1"), QStringLiteral("res"),
                                    mm(60.96, 5.08), QStringLiteral("A"), QStringLiteral("B"));
        const AutoplaceResult result = autoplaced(design, {});
        QCOMPARE(result.placed, 1);
        // Its pad 1 from the pad of X1 on the board.
        const QPointF pad = toMm(placementGridPoint(placementOf(result.board, id), design.library));
        const double length = QLineF(pad, QPointF(2.54, 5.08)).length();
        QVERIFY2(length < 10, qPrintable(QString::number(length)));
    }

    // Parts of one footprint joined in a chain are turned alike, and each
    // stands in line with another.
    void partsStandInRows()
    {
        Design design = emptyBoard();
        for (int i = 0; i < 6; ++i)
            addPart(design, QStringLiteral("R%1").arg(i + 1), QStringLiteral("res"),
                    mm(60.96, 5.08 * i), QStringLiteral("N%1").arg(i), QStringLiteral("N%1").arg(i + 1));
        const AutoplaceResult result = autoplaced(design, {});
        QCOMPARE(result.placed, 6);
        const QList<Placement> &parts = result.board.placements;
        for (const Placement &part : parts) {
            QCOMPARE(part.rotation % 180, parts.first().rotation % 180);
            const QPointF middle = placementBodyRect(part, design.library).center();
            QVERIFY(std::any_of(parts.cbegin(), parts.cend(), [&](const Placement &other) {
                const QPointF at = placementBodyRect(other, design.library).center();
                return other.id != part.id
                       && (std::abs(at.x() - middle.x()) < 0.1
                           || std::abs(at.y() - middle.y()) < 0.1);
            }));
        }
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

    // The connectors drawn at the left of the sheet stand at the left edge,
    // those at the right at the right one, neighbours side by side, though
    // their net would have them all together.
    void connectorsStandAsOnTheSheet()
    {
        Design design = emptyBoard();
        const QList<Point> drawn{mm(0, 0), mm(0, 10), mm(100, 0), mm(100, 10)};
        QList<ObjectId> ids;
        for (int i = 0; i < drawn.size(); ++i) {
            ids.append(addPart(design, QStringLiteral("J%1").arg(i + 1), QStringLiteral("conn"),
                               mm(100, 10 * i), QStringLiteral("A"), QString()));
            design.schematic.sheets[0].components.last().at = drawn[i];
        }
        const AutoplaceResult result = autoplaced(design, {});
        QCOMPARE(result.placed, 4);
        const auto rect = [&](int i) {
            return placementBodyRect(placementOf(result.board, ids[i]), design.library);
        };
        QVERIFY(rect(0).center().x() < 12 && rect(1).center().x() < 12);
        QVERIFY(rect(2).center().x() > 28 && rect(3).center().x() > 28);
        QVERIFY(rect(0).adjusted(-4, -4, 4, 4).intersects(rect(1)));
        QVERIFY(rect(2).adjusted(-4, -4, 4, 4).intersects(rect(3)));
    }

    // The two connectors of the supply stand side by side, however far
    // apart they are drawn, though their parts are at the ends of the board.
    void supplyConnectorsStandTogether()
    {
        Design design = emptyBoard();
        QList<ObjectId> ids;
        for (const bool ground : {false, true}) {
            const QString net = ground ? QStringLiteral("GND") : QStringLiteral("+5V");
            PowerSymbol power;
            power.id = newObjectId();
            power.name = net;
            design.schematic.sheets[0].powerSymbols.append(power);
            addPart(design, ground ? QStringLiteral("R2") : QStringLiteral("R1"),
                    QStringLiteral("res"), mm(20, ground ? 26 : 4), net, net);
            design.board.placements.last().locked = true;
            ids.append(addPart(design, ground ? QStringLiteral("J2") : QStringLiteral("J1"),
                               QStringLiteral("conn"), mm(100, ground ? 10 : 0), net, QString()));
            design.schematic.sheets[0].components.last().at = mm(0, ground ? 150 : 0);
        }
        const AutoplaceResult result = autoplaced(design, {});
        QCOMPARE(result.placed, 2);
        const auto rect = [&](int i) {
            return placementBodyRect(placementOf(result.board, ids[i]), design.library);
        };
        QVERIFY(rect(0).adjusted(-4, -4, 4, 4).intersects(rect(1)));
    }

    // The designators of the parts placed come apart, off one another and
    // off the other parts, though each stands on its neighbour at first.
    void designatorsOfPlacedAreClear()
    {
        Design design = emptyBoard();
        QSet<ObjectId> ids;
        for (int i = 0; i < 6; ++i) {
            ids.insert(addPart(design, QStringLiteral("R%1").arg(i + 1), QStringLiteral("res"),
                               mm(100, 10 * i), QStringLiteral("A"), QStringLiteral("B")));
            design.board.placements.last().refAt = mm(0, 2.54);
        }
        const AutoplaceResult result = autoplaced(design, {});
        QCOMPARE(result.placed, 6);
        for (const Placement &one : result.board.placements) {
            const QRectF text = placementTextRect(one, ComponentText::Designator);
            QVERIFY(boardRect().contains(text));
            for (const Placement &other : result.board.placements) {
                if (other.id == one.id)
                    continue;
                QVERIFY(!text.intersects(placementTextRect(other, ComponentText::Designator)));
                QVERIFY(!text.intersects(placementBodyRect(other, design.library)));
            }
        }
    }

    // The channels of a repeated circuit are laid out alike: each part stands
    // to the first of its channel as its like in the other channel, and goes
    // as one that stays does.
    void channelsAreLaidOutAlike()
    {
        for (const bool staying : {false, true}) {
            Design design = emptyBoard();
            for (const QString &name : {QStringLiteral("a"), QStringLiteral("b")}) {
                // Three parts in a chain from the ground.
                const QString kinds[] = {QStringLiteral("res"), QStringLiteral("one"),
                                         QStringLiteral("two")};
                for (int i = 0; i < 3; ++i) {
                    addPart(design, kinds[i] + name, kinds[i], mm(100, 10 * i),
                            i == 0 ? QStringLiteral("GND") : name + QString::number(i),
                            name + QString::number(i + 1));
                    // The first channel stands already.
                    if (staying && name == QStringLiteral("a")) {
                        design.board.placements.last().at = mm(7.62 + 7.62 * i, 5.08 + 2.54 * i);
                        design.board.placements.last().locked = true;
                    }
                }
            }
            const QList<Channels> found = repeatedChannels(design);
            QCOMPARE(found.size(), 1);
            const AutoplaceResult result = autoplaced(design, {});
            QCOMPARE(result.placed, staying ? 3 : 6);
            const QList<QList<ObjectId>> &channels = found.first().channels;
            const auto partOf = [&](int channel, int part) {
                return placementOf(result.board, channels.at(channel).at(part));
            };
            for (int part = 0; part < 3; ++part) {
                QCOMPARE(partOf(1, part).rotation, partOf(0, part).rotation);
                QCOMPARE(partOf(1, part).at - partOf(1, 0).at,
                         partOf(0, part).at - partOf(0, 0).at);
            }
        }
    }

    // A locked channel beside the board is no model for the others: they are
    // placed as without it.
    void aChannelBesideTheBoardIsNoModel()
    {
        Design design = emptyBoard();
        const auto addChannel = [&design](const QString &name, double x, double dx, double dy) {
            const QString kinds[] = {QStringLiteral("res"), QStringLiteral("one"),
                                     QStringLiteral("two")};
            for (int i = 0; i < 3; ++i)
                addPart(design, kinds[i] + name, kinds[i], mm(x + dx * i, dy * i),
                        i == 0 ? QStringLiteral("GND") : name + QString::number(i),
                        name + QString::number(i + 1));
        };
        addChannel(QStringLiteral("a"), 100, 0, 10);
        addChannel(QStringLiteral("b"), 120, 0, 10);
        const Design without = design;
        addChannel(QStringLiteral("c"), 150, 7.62, 7.62);
        for (int i = 6; i < 9; ++i)
            design.board.placements[i].locked = true;
        const QList<Channels> found = repeatedChannels(design);
        QCOMPARE(found.size(), 1);
        QCOMPARE(found.first().channels.size(), 3);
        // With no trials: those see the locked parts too.
        const TrialWork none{0, 0};
        const AutoplaceResult result = autoplaced(design, {}, {}, none);
        const AutoplaceResult expected = autoplaced(without, {}, {}, none);
        QCOMPARE(result.placed, 6);
        for (int i = 0; i < 6; ++i) {
            QCOMPARE(result.board.placements.at(i).at, expected.board.placements.at(i).at);
            QCOMPARE(result.board.placements.at(i).rotation,
                     expected.board.placements.at(i).rotation);
        }
        for (int i = 6; i < 9; ++i)
            QCOMPARE(result.board.placements.at(i).at, design.board.placements.at(i).at);
    }

    // On a board not much bigger, a large part tied to nothing finds
    // room beside the small ones joined to each other, whether it stood on
    // the board or not, and nothing lies over it.
    void aLargePartFindsRoom()
    {
        Design design = emptyBoard();
        design.board.outline = rectangleOutline(Point(), mmToNm(32), mmToNm(19));
        Footprint large = design.library.footprints.value(QStringLiteral("fp"));
        large.pads[0].at = mm(-7, -7);
        large.pads[1].at = mm(7, 7);
        design.library.footprints.insert(QStringLiteral("large"), large);
        QSet<ObjectId> chosen;
        for (int i = 0; i < 4; ++i)
            chosen.insert(addPart(design, QStringLiteral("R%1").arg(i + 1), QStringLiteral("res"),
                                  mm(60.96, 5.08 * i), QStringLiteral("N%1").arg(i),
                                  QStringLiteral("N%1").arg(i + 1)));
        chosen.insert(addPart(design, QStringLiteral("U1"), QStringLiteral("res"), mm(16, 9.5),
                              QStringLiteral("X"), QStringLiteral("Y")));
        design.board.placements.last().footprint = QStringLiteral("large");
        for (const bool onBoard : {true, false}) {
            if (!onBoard)
                design.board.placements.last().at = mm(60.96, 40.64);
            const AutoplaceResult result = autoplaced(design, chosen);
            QCOMPARE(result.placed, 5);
            QCOMPARE(result.left, 0);
            for (const Placement &a : result.board.placements) {
                for (const Placement &b : result.board.placements)
                    QVERIFY(a.id == b.id
                            || !placementBodyRect(a, design.library)
                                    .intersects(placementBodyRect(b, design.library)));
            }
        }
    }

    // A part that fits nowhere on the grid keeps its place, and the parts
    // placed keep off it, though that leaves them beside the board.
    void nothingGoesOverAPartThatStays()
    {
        Design design = emptyBoard();
        design.board.outline = rectangleOutline(Point(), mmToNm(26), mmToNm(17));
        Footprint large = design.library.footprints.value(QStringLiteral("fp"));
        large.pads[0].at = mm(-7, -7);
        large.pads[1].at = mm(7, 7);
        design.library.footprints.insert(QStringLiteral("large"), large);
        QSet<ObjectId> chosen{addPart(design, QStringLiteral("U1"), QStringLiteral("res"),
                                      mm(13, 8.5), QStringLiteral("X"), QStringLiteral("Y"))};
        design.board.placements.last().footprint = QStringLiteral("large");
        for (int i = 0; i < 4; ++i)
            chosen.insert(addPart(design, QStringLiteral("R%1").arg(i + 1), QStringLiteral("res"),
                                  mm(60.96, 5.08 * i), QStringLiteral("N%1").arg(i),
                                  QStringLiteral("N%1").arg(i + 1)));
        const AutoplaceResult result = autoplaced(design, chosen);
        const Placement &stays = result.board.placements.first();
        QCOMPARE(stays, design.board.placements.first());
        for (const Placement &other : result.board.placements)
            QVERIFY(other.id == stays.id
                    || !placementBodyRect(stays, design.library)
                            .intersects(placementBodyRect(other, design.library)));
    }

    // Two parts stand where the rules leave room for one, between them: both
    // keep their places rather than have one over the other, and a third
    // from beside the board finds no room. The same wherever it is stopped.
    void noPartIsPutOverOneThatStays()
    {
        for (const bool third : {false, true}) {
            Design design = emptyBoard();
            design.board.outline = rectangleOutline(Point(), mmToNm(10), mmToNm(4.4));
            QSet<ObjectId> chosen;
            for (int i = 0; i < 2; ++i)
                chosen.insert(addPart(design, QStringLiteral("R%1").arg(i + 1),
                                      QStringLiteral("res"), mm(5.08, i == 0 ? 1.2 : 3.2),
                                      QStringLiteral("A"), QStringLiteral("B")));
            if (third)
                addPart(design, QStringLiteral("R3"), QStringLiteral("res"), mm(60.96, 5.08),
                        QStringLiteral("A"), QStringLiteral("B"));
            const AutoplaceResult result = autoplaced(design, chosen);
            QVERIFY(partsApart(result.board, design.library));
            QCOMPARE(result.placed, 0);
            QCOMPARE(result.left, third ? 1 : 0);
            for (const ObjectId &id : std::as_const(chosen))
                QCOMPARE(placementOf(result.board, id), placementOf(design.board, id));
            for (int most = 1; most <= 60; ++most) {
                int asked = 0;
                const AutoplaceResult stopped = autoplaced(
                    design, chosen, [&asked, most](int, int) { return ++asked < most; });
                QVERIFY2(partsApart(stopped.board, design.library),
                         qPrintable(QString::number(most)));
            }
        }
    }

    // Wherever it is stopped, the parts chosen on the board are on it, one
    // whose place another has taken too, and none is over another.
    void aStopTakesNoChosenPartOffTheBoard()
    {
        Design design = emptyBoard();
        design.board.outline = rectangleOutline(Point(), mmToNm(20), mmToNm(15));
        QSet<ObjectId> chosen;
        for (int i = 0; i < 5; ++i)
            chosen.insert(addPart(design, QStringLiteral("R%1").arg(i + 1), QStringLiteral("res"),
                                  mm(10.16, 2.54 + 2.54 * i), QStringLiteral("N%1").arg(i),
                                  QStringLiteral("N%1").arg(i + 1)));
        for (int most = 1; most <= 80; ++most) {
            int asked = 0;
            const AutoplaceResult result = autoplaced(
                design, chosen, [&asked, most](int, int) { return ++asked < most; });
            QVERIFY(result.stopped);
            QCOMPARE(result.left, 0);
            for (const ObjectId &id : std::as_const(chosen))
                QVERIFY(QRectF(0, 0, 20, 15).contains(
                    placementBodyRect(placementOf(result.board, id), design.library)));
            QVERIFY2(partsApart(result.board, design.library), qPrintable(QString::number(most)));
        }
    }

    // A part that keeps its place keeps its tracks, all of them when nothing
    // moves; when others are placed, those too near one of them go.
    void tracksOfKeptStay()
    {
        Design design = emptyBoard();
        design.board.outline = rectangleOutline(Point(), mmToNm(40), mmToNm(17));
        Footprint large = design.library.footprints.value(QStringLiteral("fp"));
        large.pads[0].at = mm(-7, -7);
        large.pads[1].at = mm(7, 7);
        design.library.footprints.insert(QStringLiteral("large"), large);
        const QSet<ObjectId> chosen{addPart(design, QStringLiteral("U1"), QStringLiteral("res"),
                                            mm(8.5, 8.5), QStringLiteral("X"),
                                            QStringLiteral("Y"))};
        design.board.placements.last().footprint = QStringLiteral("large");
        // One under the part, one across the rest of the board.
        const auto addTrack = [&design](const QString &net, const Point &from, const Point &to) {
            Track track;
            track.id = newObjectId();
            track.net = net;
            track.width = mmToNm(0.5);
            track.from = from;
            track.to = to;
            design.board.tracks.append(track);
            return track.id;
        };
        const ObjectId under = addTrack(QStringLiteral("X"), mm(1.5, 1.5), mm(5, 1.5));
        addTrack(QStringLiteral("Y"), mm(15.5, 15.5), mm(38, 8.5));
        QCOMPARE(autoplaced(design, chosen).board, design.board);
        QCOMPARE(autoplaced(design, chosen, [](int, int) { return false; }).board, design.board);

        for (int i = 0; i < 4; ++i)
            addPart(design, QStringLiteral("R%1").arg(i + 1), QStringLiteral("res"),
                    mm(60.96, 5.08 * i), QStringLiteral("N%1").arg(i),
                    QStringLiteral("N%1").arg(i + 1));
        // Off, the check of the project does not say what is too near.
        design.project.rules.clearanceLevel = CheckLevel::Off;
        Design placed = design;
        const AutoplaceResult result = autoplaced(design, chosen);
        placed.board = result.board;
        placed.project.rules.clearanceLevel = CheckLevel::Error;
        QCOMPARE(result.placed, 4);
        QVERIFY(std::any_of(placed.board.tracks.cbegin(), placed.board.tracks.cend(),
                            [&under](const Track &track) { return track.id == under; }));
        for (const DrcProblem &problem : drcProblems(placed))
            QVERIFY(problem.kind != DrcKind::Short && problem.kind != DrcKind::Clearance);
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

    // A long pad of a part that stays keeps the others off by its own shape,
    // as it is turned: beside one 2 by 14 mm down the left of a board 12 by
    // 16 mm there is room for a part, though not 7 mm from its middle.
    void fitsBesideALongPad()
    {
        for (const bool turned : {false, true}) {
            Design design = emptyBoard();
            design.board.outline = rectangleOutline(Point(), mmToNm(12), mmToNm(16));
            Footprint strip;
            Pad pad;
            pad.number = QStringLiteral("1");
            pad.shape = PadShape::Rect;
            pad.sizeX = mmToNm(turned ? 14 : 2);
            pad.sizeY = mmToNm(turned ? 2 : 14);
            pad.layers = PadLayers::Front;
            strip.pads.append(pad);
            design.library.footprints.insert(QStringLiteral("strip"), strip);
            addPart(design, QStringLiteral("X1"), QStringLiteral("res"), mm(3, 8),
                    QStringLiteral("A"), QString());
            design.board.placements.last().footprint = QStringLiteral("strip");
            design.board.placements.last().rotation = turned ? 90 : 0;
            design.board.placements.last().locked = true;
            addPart(design, QStringLiteral("R1"), QStringLiteral("res"), mm(60.96, 5.08),
                    QStringLiteral("B"), QStringLiteral("C"));
            const AutoplaceResult result = autoplaced(design, {});
            QCOMPARE(result.placed, 1);
            QVERIFY(partsApart(result.board, design.library));
            Design placed = design;
            placed.board = result.board;
            for (const DrcProblem &problem : drcProblems(placed))
                QVERIFY(problem.kind != DrcKind::Clearance && problem.kind != DrcKind::Short);
        }
    }

    // On a very fine grid the search of a place stays bounded: a part too
    // large for the board soon goes beside it, the other onto the grid.
    void aVeryFineGridIsNoTrouble()
    {
        Design design = emptyBoard();
        design.board.outline = rectangleOutline(Point(), mmToNm(100), mmToNm(80));
        design.project.boardGridStep = mmToNm(0.01);
        Footprint large = design.library.footprints.value(QStringLiteral("fp"));
        large.pads[0].at = mm(-60, 0);
        large.pads[1].at = mm(60, 0);
        design.library.footprints.insert(QStringLiteral("large"), large);
        const ObjectId id = addPart(design, QStringLiteral("R1"), QStringLiteral("res"),
                                    mm(150, 5), QStringLiteral("A"), QStringLiteral("B"));
        addPart(design, QStringLiteral("R2"), QStringLiteral("res"), mm(200, 25),
                QStringLiteral("C"), QStringLiteral("D"));
        design.board.placements.last().footprint = QStringLiteral("large");
        const AutoplaceResult result = autoplaced(design, {});
        QCOMPARE(result.placed, 1);
        QCOMPARE(result.left, 1);
        QVERIFY(QRectF(0, 0, 100, 80)
                    .contains(placementBodyRect(placementOf(result.board, id), design.library)));
        QVERIFY(padsOnGrid(result.board, design.library, {id}, design.project.boardGridStep));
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

    // A stop while the channels are tried in a row is heeded there: the
    // first channel stands, and of the other nothing.
    void aStopIsHeededWhileARowIsTried()
    {
        Design design = emptyBoard();
        for (const QString &name : {QStringLiteral("a"), QStringLiteral("b")}) {
            const QString kinds[] = {QStringLiteral("res"), QStringLiteral("one"),
                                     QStringLiteral("two")};
            for (int i = 0; i < 3; ++i)
                addPart(design, kinds[i] + name, kinds[i], mm(100, 10 * i),
                        i == 0 ? QStringLiteral("GND") : name + QString::number(i),
                        name + QString::number(i + 1));
        }
        QCOMPARE(repeatedChannels(design).size(), 1);
        // The questions asked with none, one and two parts put down: with
        // two the third is sought a place, then all are tried in a row.
        QList<int> told;
        QList<int> questions;
        autoplaced(design, {}, [&](int done, int) {
            if (told.isEmpty() || told.last() != done) {
                told.append(done);
                questions.append(0);
            }
            ++questions.last();
            return told.size() < 4;
        });
        QCOMPARE(int(told.size()), 4);
        QVERIFY(questions.at(2) > questions.at(1) + 1);

        const int stopAt = questions.at(0) + questions.at(1) + questions.at(1) + 2;
        int asked = 0;
        const AutoplaceResult result =
            autoplaced(design, {}, [&](int, int) { return ++asked < stopAt; });
        QVERIFY(result.stopped);
        QCOMPARE(asked, stopAt);
        QCOMPARE(result.placed, 3);
        QCOMPARE(result.left, 3);
        for (int first : {0, 3}) {
            const bool stands =
                onBoard(result.board, design.library, design.board.placements.at(first).id);
            for (int i = first; i < first + 3; ++i)
                QCOMPARE(onBoard(result.board, design.library, design.board.placements.at(i).id),
                         stands);
        }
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

    // Of two placings the one with fewer parts without room wins, then the
    // one with fewer connections unrouted, whatever the rest comes to.
    void theBetterPlacing()
    {
        const PlacingScore placing{1, 2, 5000};
        QVERIFY(betterPlacing({0, 9, 1e9}, placing));
        QVERIFY(!betterPlacing(placing, {0, 9, 1e9}));
        QVERIFY(betterPlacing({1, 1, 1e9}, placing));
        QVERIFY(!betterPlacing(placing, {1, 1, 1e9}));
        QVERIFY(betterPlacing({1, 2, 4999}, placing));
        QVERIFY(!betterPlacing(placing, placing));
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
