#include "textplace.h"

#include "outline.h"
#include "paint.h"
#include "project.h"

#include <QtTest>

using namespace ppcb;

namespace {

Point mm(double x, double y)
{
    return Point{mmToNm(x), mmToNm(y)};
}

// A footprint "fp" with pads at (-2.54, 0) and (2.54, 0) mm, 1.6 mm round.
Library library()
{
    Footprint footprint;
    for (const int way : {-1, 1}) {
        Pad pad;
        pad.number = way < 0 ? QStringLiteral("1") : QStringLiteral("2");
        pad.at = mm(2.54 * way, 0);
        pad.sizeX = mmToNm(1.6);
        pad.sizeY = mmToNm(1.6);
        pad.hole = mmToNm(0.8);
        footprint.pads.append(pad);
    }
    Library result;
    result.footprints.insert(QStringLiteral("fp"), footprint);
    return result;
}

// A board 40 by 30 mm with its top left corner at the origin.
Board emptyBoard()
{
    Board board;
    board.outline = rectangleOutline(Point(), mmToNm(40), mmToNm(30));
    return board;
}

ObjectId addPart(Board &board, const QString &designator, const Point &at, const Point &refAt)
{
    Placement placement;
    placement.id = newObjectId();
    placement.component = newObjectId();
    placement.footprint = QStringLiteral("fp");
    placement.designator = designator;
    placement.at = at;
    placement.refAt = refAt;
    board.placements.append(placement);
    return placement.id;
}

QRectF textOf(const Board &board, int index, ComponentText text = ComponentText::Designator)
{
    return placementTextInk(board.placements.at(index), text);
}

} // namespace

class TestTextPlace : public QObject
{
    Q_OBJECT

private slots:
    // A designator that covers nothing stays where the user put it.
    void aClearTextStays()
    {
        Board board = emptyBoard();
        const ObjectId r1 = addPart(board, QStringLiteral("R1"), mm(20, 15), mm(3, -4));
        const ObjectId r2 = addPart(board, QStringLiteral("R2"), mm(20, 25), mm(0, -2));
        QCOMPARE(withTextsClear(board, library(), {r1, r2}), board);
    }

    // One that covers nothing stays also where another part is nearer than
    // its own, unless it is asked to go to its part.
    void aClearTextNearerToAnotherPart()
    {
        Board board = emptyBoard();
        const ObjectId r1 = addPart(board, QStringLiteral("R1"), mm(10, 15), mm(8.5, 0));
        const ObjectId r2 = addPart(board, QStringLiteral("R2"), mm(25, 15), mm(0, -2));
        QCOMPARE(withTextsClear(board, library(), {r1, r2}), board);
        const Board back =
            withTextsClear(board, library(), {r1, r2}, ClearTexts::ToTheirParts);
        QVERIFY(textOf(back, 0).intersects(
            placementBodyRect(back.placements.at(0), library()).adjusted(-1, -1, 1, 1)));
        QCOMPARE(back.placements.at(1), board.placements.at(1));
    }

    // A text moved stands close by its part, as near as its letters go.
    void aTextMovedStandsCloseBy()
    {
        Board board = emptyBoard();
        const ObjectId r1 = addPart(board, QStringLiteral("R1"), mm(20, 15), mm(2.54, 0));
        const Board clear = withTextsClear(board, library(), {r1});
        const QRectF body = placementBodyRect(clear.placements.at(0), library());
        QVERIFY(!textOf(clear, 0).intersects(body));
        QVERIFY(textOf(clear, 0).intersects(body.adjusted(-0.27, -0.27, 0.27, 0.27)));
    }

    // Between two parts a text goes where it is plain whose it is: 0.3 mm
    // from its own and 0.5 mm from the other is not.
    void aTextBetweenTwoPartsGoesToItsOwn()
    {
        Board board = emptyBoard();
        const ObjectId r1 = addPart(board, QStringLiteral("R1"), mm(8, 15), Point());
        const double width = textOf(board, 0).width();
        const double edge = placementBodyRect(board.placements.at(0), library()).right();
        board.placements[0].refAt = mm(edge + 0.3 + width / 2 - 8, 0);
        const double half = edge - 8;
        addPart(board, QStringLiteral("R2"), mm(edge + 0.3 + width + 0.5 + half, 15), mm(0, -2));
        const Board clear = withTextsClear(board, library(), {r1}, ClearTexts::ToTheirParts);
        QVERIFY(!textOf(clear, 0).intersects(
            placementBodyRect(clear.placements.at(1), library()).adjusted(-0.7, -0.7, 0.7, 0.7)));
        QVERIFY(textOf(clear, 0).intersects(
            placementBodyRect(clear.placements.at(0), library()).adjusted(-0.3, -0.3, 0.3, 0.3)));
    }

    // Of two designators one over the other, one moves; both are clear.
    void textsComeApart()
    {
        Board board = emptyBoard();
        const ObjectId r1 = addPart(board, QStringLiteral("R1"), mm(20, 12), mm(0, 2));
        const ObjectId r2 = addPart(board, QStringLiteral("R2"), mm(20, 16), mm(0, -2));
        const Board clear = withTextsClear(board, library(), {r1, r2});
        QVERIFY(!textOf(clear, 0).intersects(textOf(clear, 1)));
        for (int i = 0; i < 2; ++i)
            QVERIFY(!textOf(clear, i).intersects(
                placementBodyRect(clear.placements.at(1 - i), library())));
    }

    // Off a pad of its own part, and back from over the edge of the board.
    void offThePadsAndOnTheBoard()
    {
        Board board = emptyBoard();
        const ObjectId r1 = addPart(board, QStringLiteral("R1"), mm(20, 15), mm(2.54, 0));
        const ObjectId r2 = addPart(board, QStringLiteral("R2"), mm(5, 2), mm(0, -2.5));
        const Board clear = withTextsClear(board, library(), {r1, r2});
        QVERIFY(!textOf(clear, 0).intersects(QRectF(21.74, 14.2, 1.6, 1.6)));
        QVERIFY(QRectF(0, 0, 40, 30).contains(textOf(clear, 1)));
    }

    // Only the texts of the parts asked for move; they keep off the others.
    void othersStay()
    {
        Board board = emptyBoard();
        addPart(board, QStringLiteral("R1"), mm(20, 12), mm(0, 2));
        const ObjectId r2 = addPart(board, QStringLiteral("R2"), mm(20, 16), mm(0, -2));
        const Board clear = withTextsClear(board, library(), {r2});
        QCOMPARE(clear.placements.at(0), board.placements.at(0));
        QCOMPARE(clear.placements.at(1).at, board.placements.at(1).at);
        QVERIFY(!textOf(clear, 0).intersects(textOf(clear, 1)));
    }

    // The value shown moves too, off the designator of its own part.
    void theValueMovesToo()
    {
        Board board = emptyBoard();
        const ObjectId r1 = addPart(board, QStringLiteral("R1"), mm(20, 15), mm(0, -2));
        Placement &placement = board.placements.last();
        placement.value = QStringLiteral("10k");
        placement.showValue = true;
        placement.valueAt = placement.refAt;
        const Board clear = withTextsClear(board, library(), {r1});
        QVERIFY(!textOf(clear, 0).intersects(textOf(clear, 0, ComponentText::Value)));
    }

    // A label of a wire pad on the screen only takes no place from the
    // designator: it goes where there is room beside it.
    void aLabelOfTheScreenGivesWay()
    {
        Board board = emptyBoard();
        const ObjectId r1 = addPart(board, QStringLiteral("R1"), mm(20, 15), mm(0, -2));
        Board labelled = board;
        labelled.placements[0].padLabel = QStringLiteral("NN17");
        labelled.placements[0].valueAt = mm(0, -2);
        const Board stays = withTextsClear(labelled, library(), {r1});
        QCOMPARE(stays.placements.at(0).refAt, mm(0, -2));
        QVERIFY(!textOf(stays, 0).intersects(textOf(stays, 0, ComponentText::Value)));

        // One to be moved goes where it would without the label.
        board.placements[0].refAt = mm(2.54, 0);
        labelled.placements[0].refAt = mm(2.54, 0);
        const Board moved = withTextsClear(labelled, library(), {r1});
        QCOMPARE(moved.placements.at(0).refAt,
                 withTextsClear(board, library(), {r1}).placements.at(0).refAt);
        QVERIFY(!textOf(moved, 0).intersects(textOf(moved, 0, ComponentText::Value)));
    }

    // Where there is no room for all, it still ends, the same every time.
    void crowdedEndsAlike()
    {
        Board board = emptyBoard();
        QSet<ObjectId> ids;
        for (int i = 0; i < 30; ++i)
            ids.insert(addPart(board, QStringLiteral("R%1").arg(100 + i),
                               mm(5 + 7 * (i % 5), 3 + 1.9 * (i / 5)), Point()));
        const Board clear = withTextsClear(board, library(), ids);
        QCOMPARE(withTextsClear(board, library(), ids), clear);
    }

    // The search asks on the way, which changes nothing, and heeds a stop:
    // on a board too small for any text it goes on to its end.
    void aStopIsHeeded()
    {
        Board board = emptyBoard();
        board.outline = rectangleOutline(Point(), mmToNm(1), mmToNm(1));
        const ObjectId r1 = addPart(board, QStringLiteral("R1"), mm(0.5, 0.5), mm(0, -2));
        int asked = 0;
        const auto ask = [&asked](bool goOn) {
            return [&asked, goOn] {
                ++asked;
                return goOn;
            };
        };
        QCOMPARE(withTextsClear(board, library(), {r1}, ClearTexts::Stay, ask(true)),
                 withTextsClear(board, library(), {r1}));
        QVERIFY(asked > 1);
        asked = 0;
        withTextsClear(board, library(), {r1}, ClearTexts::Stay, ask(false));
        QCOMPARE(asked, 1);
    }
};

QTEST_APPLESS_MAIN(TestTextPlace)
#include "test_textplace.moc"
