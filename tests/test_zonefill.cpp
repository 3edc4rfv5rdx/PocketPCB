#include "outline.h"
#include "paint.h"
#include "zonefill.h"

#include <QtTest>

using namespace ppcb;

namespace {

constexpr Coord MM = 1000000;

// A board 20 by 20 mm with an area all over it on the top, of 'net'; edge
// clearance and clearance of 0.5 mm.
Design boardWithArea(const QString &net)
{
    Design design;
    design.project.rules.clearance = MM / 2;
    design.project.rules.edgeClearance = MM / 2;
    design.project.rules.defaultTrackWidth = MM / 2;
    design.board.copper = CopperSides::Both;
    design.board.outline = rectangleOutline(Point(), 20 * MM, 20 * MM);
    Zone zone;
    zone.id = newObjectId();
    zone.net = net;
    zone.clearance = MM / 2;
    zone.points = {Point{-5 * MM, -5 * MM}, Point{25 * MM, -5 * MM}, Point{25 * MM, 25 * MM},
                   Point{-5 * MM, 25 * MM}};
    design.board.zones.append(zone);
    return design;
}

Track track(const QString &net, const Point &from, const Point &to)
{
    Track piece;
    piece.id = newObjectId();
    piece.net = net;
    piece.width = MM / 2;
    piece.from = from;
    piece.to = to;
    return piece;
}

} // namespace

class TestZoneFill : public QObject
{
    Q_OBJECT

private slots:
    // A row of points at once is told as each alone, on edges and corners too.
    void aRowIsToldAsItsPoints()
    {
        const FillPiece piece{
            QPolygonF({QPointF(0, 0), QPointF(10, 0), QPointF(10, 8), QPointF(5, 3), QPointF(0, 8),
                       QPointF(0, 0)}),
            {QPolygonF({QPointF(2, 1), QPointF(4, 1), QPointF(4, 2), QPointF(2, 2)}),
             QPolygonF({QPointF(7, 2), QPointF(8, 3), QPointF(7, 4), QPointF(6, 3)})}};
        std::vector<double> xs;
        for (int i = -2; i <= 22; ++i)
            xs.push_back(i * 0.5);
        for (int row = -2; row <= 18; ++row) {
            const double y = row * 0.5;
            const std::vector<char> inside = piece.containsRow(y, xs);
            for (std::size_t i = 0; i < xs.size(); ++i)
                QCOMPARE(inside[i] != 0, piece.contains(QPointF(xs[i], y)));
        }
    }

    // Cut to the outline less the edge clearance.
    void areaKeepsOffTheEdge()
    {
        const QList<ZoneFill> fills = zoneFills(boardWithArea(QString()));
        QCOMPARE(fills.size(), 1);
        const QPainterPath &copper = fills.first().copper;
        QVERIFY(copper.contains(QPointF(10, 10)));
        QVERIFY(copper.contains(QPointF(0.6, 10)));
        QVERIFY(!copper.contains(QPointF(0.4, 10)));
        QVERIFY(!copper.contains(QPointF(21, 10)));
    }

    // A track of another net keeps its clearance; one on the other side
    // does not count.
    void otherNetKeepsClearance()
    {
        Design design = boardWithArea(QString());
        design.board.tracks.append(track(QStringLiteral("A"), Point{2 * MM, 10 * MM},
                                         Point{18 * MM, 10 * MM}));
        Track under = track(QStringLiteral("B"), Point{10 * MM, 2 * MM}, Point{10 * MM, 8 * MM});
        under.side = BoardSide::Bottom;
        design.board.tracks.append(under);
        const QPainterPath copper = zoneFills(design).first().copper;
        // Half the width and the clearance: 0.75 mm from the middle line.
        QVERIFY(!copper.contains(QPointF(10, 10.7)));
        QVERIFY(copper.contains(QPointF(10, 10.8)));
        QVERIFY(copper.contains(QPointF(10, 5)));
    }

    // Of two areas of other nets that overlap, the one drawn later keeps
    // the clearance off the fill of the other; of one net, they join.
    void laterAreaGivesWay()
    {
        Design design = boardWithArea(QStringLiteral("A"));
        design.board.zones[0].points = {Point{-5 * MM, -5 * MM}, Point{12 * MM, -5 * MM},
                                        Point{12 * MM, 25 * MM}, Point{-5 * MM, 25 * MM}};
        Zone later = design.board.zones.at(0);
        later.id = newObjectId();
        later.net = QStringLiteral("B");
        later.points = {Point{8 * MM, -5 * MM}, Point{25 * MM, -5 * MM}, Point{25 * MM, 25 * MM},
                        Point{8 * MM, 25 * MM}};
        design.board.zones.append(later);
        QList<ZoneFill> fills = zoneFills(design);
        QCOMPARE(fills.size(), 2);
        QVERIFY(fills.at(0).copper.contains(QPointF(10, 10)));
        QVERIFY(!fills.at(1).copper.contains(QPointF(10, 10)));
        QVERIFY(!fills.at(1).copper.contains(QPointF(12.4, 10)));
        QVERIFY(fills.at(1).copper.contains(QPointF(12.6, 10)));
        QVERIFY(fills.at(0).copper.intersected(fills.at(1).copper).isEmpty());

        // Areas of no net are each of their own.
        design.board.zones[0].net.clear();
        design.board.zones[1].net.clear();
        fills = zoneFills(design);
        QVERIFY(!fills.at(1).copper.contains(QPointF(10, 10)));

        design.board.zones[1].net = QStringLiteral("A");
        design.board.zones[0].net = QStringLiteral("A");
        fills = zoneFills(design);
        QVERIFY(fills.at(1).copper.contains(QPointF(10, 10)));
    }

    // Of an area cut in two by a track of another net, only the piece its
    // own net reaches stays.
    void islandsAreLeftOut()
    {
        Design design = boardWithArea(QStringLiteral("GND"));
        design.board.tracks.append(track(QStringLiteral("A"), Point{-MM, 10 * MM},
                                         Point{21 * MM, 10 * MM}));
        design.board.tracks.append(track(QStringLiteral("GND"), Point{5 * MM, 3 * MM},
                                         Point{15 * MM, 3 * MM}));
        const QList<ZoneFill> fills = zoneFills(design);
        QCOMPARE(fills.size(), 1);
        QVERIFY(fills.first().copper.contains(QPointF(10, 5)));
        QVERIFY(!fills.first().copper.contains(QPointF(10, 15)));
    }

    // A keep-out on its side is left out of the fill; one on the other
    // side is not.
    void keepOutIsLeftOut()
    {
        Design design = boardWithArea(QString());
        Zone keepOut;
        keepOut.id = newObjectId();
        keepOut.kind = ZoneKind::KeepOut;
        keepOut.sides = CopperSides::Top;
        keepOut.points = {Point{5 * MM, 5 * MM}, Point{10 * MM, 5 * MM},
                          Point{10 * MM, 10 * MM}, Point{5 * MM, 10 * MM}};
        design.board.zones.append(keepOut);
        Zone under = keepOut;
        under.id = newObjectId();
        under.sides = CopperSides::Bottom;
        for (Point &point : under.points)
            point.x += 7 * MM;
        design.board.zones.append(under);
        const QList<ZoneFill> fills = zoneFills(design);
        QCOMPARE(fills.size(), 1);
        QVERIFY(!fills.first().copper.contains(QPointF(7.5, 7.5)));
        QVERIFY(fills.first().copper.contains(QPointF(4.5, 7.5)));
        QVERIFY(fills.first().copper.contains(QPointF(14.5, 7.5)));
    }

    // A slot is left out, the edge clearance round it too, on both sides.
    void slotIsLeftOut()
    {
        Design design = boardWithArea(QString());
        Zone slot;
        slot.id = newObjectId();
        slot.kind = ZoneKind::Slot;
        slot.sides = CopperSides::Both;
        slot.points = {Point{5 * MM, 9 * MM}, Point{15 * MM, 9 * MM}, Point{15 * MM, 11 * MM},
                       Point{5 * MM, 11 * MM}};
        design.board.zones.append(slot);
        const QList<ZoneFill> fills = zoneFills(design);
        QCOMPARE(fills.size(), 1);
        const QPainterPath &copper = fills.first().copper;
        QVERIFY(!copper.contains(QPointF(10, 10)));
        QVERIFY(!copper.contains(QPointF(10, 8.6)));
        QVERIFY(copper.contains(QPointF(10, 8.4)));
        QVERIFY(copper.contains(QPointF(10, 2)));
    }

    // Two slots across each other are milled as one: their overlap is not
    // board, and no copper fills it.
    void overlappingSlotsAreOne()
    {
        Design design = boardWithArea(QString());
        Zone slot;
        slot.id = newObjectId();
        slot.kind = ZoneKind::Slot;
        slot.sides = CopperSides::Both;
        slot.points = {Point{5 * MM, 9 * MM}, Point{15 * MM, 9 * MM}, Point{15 * MM, 11 * MM},
                       Point{5 * MM, 11 * MM}};
        Zone across = slot;
        across.id = newObjectId();
        across.points = {Point{9 * MM, 5 * MM}, Point{11 * MM, 5 * MM}, Point{11 * MM, 15 * MM},
                         Point{9 * MM, 15 * MM}};
        design.board.zones.append(slot);
        design.board.zones.append(across);
        const QPainterPath edge = boardEdgePath(design.board);
        QVERIFY(!edge.contains(QPointF(10, 10)));
        QVERIFY(!edge.contains(QPointF(6, 10)));
        QVERIFY(!edge.contains(QPointF(10, 6)));
        QVERIFY(edge.contains(QPointF(2, 2)));
        QCOMPARE(boardEdgeLines(design.board).size(), 2);
        const QList<ZoneFill> fills = zoneFills(design);
        QCOMPARE(fills.size(), 1);
        QVERIFY(!fills.first().copper.contains(QPointF(10, 10)));
        QVERIFY(fills.first().copper.contains(QPointF(2, 2)));
    }

    // Nothing reaches the net yet: all of it stays, to be joined.
    void areaNotJoinedYetIsFilled()
    {
        const QList<ZoneFill> fills = zoneFills(boardWithArea(QStringLiteral("GND")));
        QCOMPARE(fills.size(), 1);
        QVERIFY(fills.first().copper.contains(QPointF(10, 10)));
    }
};

QTEST_APPLESS_MAIN(TestZoneFill)
#include "test_zonefill.moc"
