#include "trackedit.h"

#include "boardedit.h"
#include "ratsnest.h"

#include <QtTest>

#include <algorithm>
#include <cstdlib>

using namespace ppcb;

namespace {

const Coord MM = NM_PER_MM;

Point mm(Coord x, Coord y)
{
    return Point{x * MM, y * MM};
}

// A footprint "fp" with a pad "1" through the board at (-5, 0) and a pad
// "2" on the front only at (5, 0), both 2 mm across.
Library library()
{
    Footprint footprint;
    Pad pad;
    pad.number = QStringLiteral("1");
    pad.at = mm(-5, 0);
    pad.sizeX = 2 * MM;
    pad.sizeY = 2 * MM;
    pad.hole = MM;
    footprint.pads.append(pad);
    pad.number = QStringLiteral("2");
    pad.at = mm(5, 0);
    pad.hole = 0;
    pad.layers = PadLayers::Front;
    footprint.pads.append(pad);
    Library result;
    result.footprints.insert(QStringLiteral("fp"), footprint);
    return result;
}

Board boardWithPart()
{
    Placement placement;
    placement.id = newObjectId();
    placement.footprint = QStringLiteral("fp");
    placement.padNets = {{QStringLiteral("1"), QStringLiteral("A")},
                         {QStringLiteral("2"), QStringLiteral("B")}};
    Board board;
    board.placements = {placement};
    return board;
}

} // namespace

class TestTrackEdit : public QObject
{
    Q_OBJECT

private slots:
    void cornersFollowTheAnglesOfTheBoard()
    {
        // 10 across, 4 down: 6 straight and 4 slanted.
        QCOMPARE(trackCorners(mm(0, 0), mm(10, 4), false),
                 (QList<Point>{mm(0, 0), mm(6, 0), mm(10, 4)}));
        QCOMPARE(trackCorners(mm(0, 0), mm(10, 4), true),
                 (QList<Point>{mm(0, 0), mm(4, 4), mm(10, 4)}));
        // Upwards and to the left.
        QCOMPARE(trackCorners(mm(0, 0), mm(-3, -8), false),
                 (QList<Point>{mm(0, 0), mm(0, -5), mm(-3, -8)}));
        // One piece when they line up, none twice.
        QCOMPARE(trackCorners(mm(0, 0), mm(7, 0), true), (QList<Point>{mm(0, 0), mm(7, 0)}));
        QCOMPARE(trackCorners(mm(0, 0), mm(5, 5), false), (QList<Point>{mm(0, 0), mm(5, 5)}));
        QCOMPARE(trackCorners(mm(2, 2), mm(2, 2), false), (QList<Point>{mm(2, 2)}));
    }

    void padSidesFollowThePart()
    {
        QVERIFY(padCopperSides(PadLayers::Both, BoardSide::Bottom) == CopperSides::Both);
        QVERIFY(padCopperSides(PadLayers::Front, BoardSide::Top) == CopperSides::Top);
        QVERIFY(padCopperSides(PadLayers::Front, BoardSide::Bottom) == CopperSides::Bottom);
        QVERIFY(padCopperSides(PadLayers::Back, BoardSide::Top) == CopperSides::Bottom);
    }

    // A measurement takes the nearest point within reach: a pad's middle,
    // a hole, a via, a track's end, a corner of the outline; else nothing.
    void measurementsTakeNearbyPoints()
    {
        Board board = boardWithPart();
        MountingHole hole;
        hole.at = mm(0, 10);
        board.holes = {hole};
        Via via;
        via.at = mm(10, 10);
        board.vias = {via};
        Track track;
        track.from = mm(20, 0);
        track.to = mm(30, 0);
        board.tracks = {track};
        board.outline = {OutlineCorner{mm(-20, -20), 0}};
        const Library parts = library();
        const auto near = [&](double x, double y) {
            return measurePointNear(board, parts, QPointF(x, y), 1.0);
        };
        QVERIFY(near(-4.5, 0.5) == mm(-5, 0));
        QVERIFY(near(0.2, 10) == mm(0, 10));
        QVERIFY(near(10, 9.5) == mm(10, 10));
        QVERIFY(near(29.5, 0) == mm(30, 0));
        QVERIFY(near(-20, -19.5) == mm(-20, -20));
        QVERIFY(!near(15, 15));
        // The nearer of two within reach.
        board.vias.first().at = mm(0, 11);
        QVERIFY(measurePointNear(board, parts, QPointF(0, 10.8), 2.0) == mm(0, 11));
    }

    void copperIsFoundUnderTheCursor()
    {
        Board board = boardWithPart();
        // A pad through the board, found within its size and the reach.
        std::optional<CopperPoint> point = copperAt(board, library(), QPointF(-4.5, 0.8), 0);
        QVERIFY(point.has_value());
        QCOMPARE(point->at, mm(-5, 0));
        QCOMPARE(point->net, QStringLiteral("A"));
        QVERIFY(point->top && point->bottom);
        QVERIFY(!copperAt(board, library(), QPointF(-3.5, 0), 0.2).has_value());
        QVERIFY(copperAt(board, library(), QPointF(-3.5, 0), 0.6).has_value());
        // A pad on the front of a part on the top.
        point = copperAt(board, library(), QPointF(5, 0), 0);
        QVERIFY(point.has_value() && point->top && !point->bottom);
        // A board with copper on the bottom only has none of that pad.
        board.copper = CopperSides::Bottom;
        QVERIFY(!copperAt(board, library(), QPointF(5, 0), 0).has_value());
        board.copper = CopperSides::Both;

        // A track: its end, then a point along it.
        Track track;
        track.id = newObjectId();
        track.side = BoardSide::Bottom;
        track.net = QStringLiteral("C");
        track.width = MM;
        track.from = mm(0, 10);
        track.to = mm(20, 10);
        board.tracks.append(track);
        point = copperAt(board, library(), QPointF(19.8, 10.3), 0);
        QVERIFY(point.has_value());
        QCOMPARE(point->at, mm(20, 10));
        QVERIFY(!point->top && point->bottom);
        point = copperAt(board, library(), QPointF(7, 10.4), 0);
        QVERIFY(point.has_value());
        QCOMPARE(point->at, mm(7, 10));
        QCOMPARE(point->net, QStringLiteral("C"));
        QVERIFY(!copperAt(board, library(), QPointF(7, 12), 0.5).has_value());

        // A via, over the track.
        Via via;
        via.id = newObjectId();
        via.at = mm(7, 10);
        via.size = 2 * MM;
        via.drill = MM;
        via.net = QStringLiteral("C");
        board.vias.append(via);
        point = copperAt(board, library(), QPointF(7.5, 10), 0);
        QVERIFY(point.has_value() && point->top && point->bottom);
        QCOMPARE(point->at, mm(7, 10));
    }

    void tracksAreChosenAndEdited()
    {
        Board board;
        const auto track = [&board](BoardSide side, const Point &from, const Point &to) {
            Track result;
            result.id = newObjectId();
            result.side = side;
            result.width = MM;
            result.from = from;
            result.to = to;
            board.tracks.append(result);
            return result.id;
        };
        // A run from (0, 0) to (20, 0) on the top, through a via to the
        // bottom, and on to (20, 10); and a track apart.
        const ObjectId a = track(BoardSide::Top, mm(0, 0), mm(10, 0));
        const ObjectId b = track(BoardSide::Top, mm(10, 0), mm(20, 0));
        const ObjectId c = track(BoardSide::Bottom, mm(20, 0), mm(20, 10));
        const ObjectId apart = track(BoardSide::Bottom, mm(10, 0), mm(10, 10));
        Via via;
        via.id = newObjectId();
        via.at = mm(20, 0);
        via.size = 2 * MM;
        via.drill = MM;
        board.vias.append(via);

        // The bottom one first where both are, then the top.
        QCOMPARE(trackAt(board, QPointF(10, 0.2), 0, BoardSide::Bottom), apart);
        QCOMPARE(trackAt(board, QPointF(10.1, 0.2), 0, BoardSide::Top), b);
        QVERIFY(trackAt(board, QPointF(5, 3), 0.5, BoardSide::Top).isNull());
        QCOMPARE(viaAt(board, QPointF(20.5, 0), 0), via.id);

        // The run: end to end on one side, through the via, not to the
        // track of the other side that only touches it.
        QCOMPARE(trackRun(board, Library(), a), (QSet<ObjectId>{a, b, c, via.id}));
        QCOMPARE(trackRun(board, Library(), apart), QSet<ObjectId>{apart});
        QVERIFY(trackRun(board, Library(), ObjectId()).isEmpty());

        QCOMPARE(tracksInside(board, QRectF(-1, -1, 12, 2)), QSet<ObjectId>{a});
        QCOMPARE(tracksInside(board, QRectF(18.9, -1.1, 2.2, 2.2)), QSet<ObjectId>{via.id});

        const Board fewer = withoutTracks(board, {a, via.id});
        QCOMPARE(fewer.tracks.size(), 3);
        QVERIFY(fewer.vias.isEmpty());
        const Board wider = withTracksWidth(board, {b}, 2 * MM);
        QCOMPARE(wider.tracks.at(1).width, 2 * MM);
        QCOMPARE(wider.tracks.at(0).width, MM);
        QVERIFY(withTracksSide(board, {a}, BoardSide::Bottom).tracks.at(0).side
                == BoardSide::Bottom);

        // A pad of a part is found on its own.
        Board withPart = boardWithPart();
        QVERIFY(padAt(withPart, library(), QPointF(-5, 0), 0).has_value());
        QVERIFY(!padAt(withPart, library(), QPointF(0, 0), 0).has_value());
    }

    void runsStopAtPadsAndForks()
    {
        // The part's pad 1 at (-5, 0) and pad 2 at (5, 0), through and
        // front; a track from pad 1 left to (-15, 0), on to (-15, 10).
        Board board = boardWithPart();
        const auto track = [&board](const Point &from, const Point &to) {
            Track result;
            result.id = newObjectId();
            result.net = QStringLiteral("A");
            result.from = from;
            result.to = to;
            board.tracks.append(result);
            return result.id;
        };
        const ObjectId left = track(mm(-5, 0), mm(-15, 0));
        const ObjectId down = track(mm(-15, 0), mm(-15, 10));
        // Through pad 1 on to the right, and to pad 2.
        const ObjectId across = track(mm(-5, 0), mm(0, 0));
        const ObjectId toPad = track(mm(0, 0), mm(5, 0));
        QCOMPARE(trackRun(board, library(), left), (QSet<ObjectId>{left, down}));
        QCOMPARE(trackRun(board, library(), across), (QSet<ObjectId>{across, toPad}));

        // Three ends at (-15, 10): a fork.
        const ObjectId forkA = track(mm(-15, 10), mm(-25, 10));
        const ObjectId forkB = track(mm(-15, 10), mm(-15, 20));
        QCOMPARE(trackRun(board, library(), left), (QSet<ObjectId>{left, down}));
        QCOMPARE(trackRun(board, library(), forkA), QSet<ObjectId>{forkA});

        // A branch ending on the middle of 'forkB': the run of the branch
        // stops there, and one coming into 'forkB' stops before it.
        const ObjectId branch = track(mm(-15, 15), mm(-10, 15));
        QCOMPARE(trackRun(board, library(), branch), QSet<ObjectId>{branch});
        const ObjectId tail = track(mm(-15, 20), mm(-15, 30));
        QCOMPARE(trackRun(board, library(), tail), QSet<ObjectId>{tail});
        QCOMPARE(trackRun(board, library(), forkB), (QSet<ObjectId>{forkB, tail}));

        // A via with a track not in the run stays out of it.
        Via via;
        via.id = newObjectId();
        via.at = mm(-25, 10);
        board.vias.append(via);
        QCOMPARE(trackRun(board, library(), forkA), (QSet<ObjectId>{forkA, via.id}));
        Track other;
        other.id = newObjectId();
        other.side = BoardSide::Bottom;
        other.from = mm(-25, 10);
        other.to = mm(-35, 10);
        board.tracks.append(other);
        QCOMPARE(trackRun(board, library(), forkA), (QSet<ObjectId>{forkA, other.id, via.id}));
        board.tracks.last().to = mm(-25, 0);
        Track third = other;
        third.id = newObjectId();
        third.to = mm(-25, 20);
        board.tracks.append(third);
        QCOMPARE(trackRun(board, library(), forkA), QSet<ObjectId>{forkA});

        // The tracks of the part: those from its pads, up to the fork.
        const QSet<ObjectId> part{board.placements.at(0).id};
        QCOMPARE(tracksOfPads(board, library(), part),
                 (QSet<ObjectId>{left, down, across, toPad}));
        QVERIFY(tracksOfPads(board, library(), {}).isEmpty());
    }

    void tracksFollowTheirPads()
    {
        // A track on pad 1 (through, net A) and one on pad 2 (front, net B).
        Board board = boardWithPart();
        Track onThrough;
        onThrough.id = newObjectId();
        onThrough.net = QStringLiteral("A");
        onThrough.side = BoardSide::Bottom;
        onThrough.from = mm(-5, 0);
        onThrough.to = mm(-5, 10);
        Track onFront;
        onFront.id = newObjectId();
        onFront.net = QStringLiteral("B");
        onFront.from = mm(5, 10);
        onFront.to = mm(5, 0);
        board.tracks = {onThrough, onFront};
        const QSet<ObjectId> part{board.placements.at(0).id};

        // Moved across: the ends on the pads go with them, the others stay,
        // each track laid again from its far end, upright on as it went,
        // then at 45 degrees to the pad, the corner a new piece after it.
        const Board moved = withTracksFollowingPads(
            board, withPlacementsMoved(board, part, mm(2, 0)), library());
        QCOMPARE(moved.tracks.size(), 4);
        QCOMPARE(moved.tracks.at(0).id, onThrough.id);
        QCOMPARE(moved.tracks.at(0).from, mm(-5, 2));
        QCOMPARE(moved.tracks.at(0).to, mm(-5, 10));
        QCOMPARE(moved.tracks.at(1).from, mm(-3, 0));
        QCOMPARE(moved.tracks.at(1).to, mm(-5, 2));
        QCOMPARE(moved.tracks.at(1).side, onThrough.side);
        QCOMPARE(moved.tracks.at(1).net, onThrough.net);
        QVERIFY(moved.tracks.at(1).id != onThrough.id);
        QCOMPARE(moved.tracks.at(2).from, mm(5, 10));
        QCOMPARE(moved.tracks.at(2).to, mm(5, 2));
        QCOMPARE(moved.tracks.at(3).from, mm(5, 2));
        QCOMPARE(moved.tracks.at(3).to, mm(7, 0));

        // Turned about the part's point: a track ends where pad 1 is now.
        const Board rotated = withPlacementsRotated(board, part, Point());
        const Board turned = withTracksFollowingPads(board, rotated, library());
        const Point padNow = placedPadPoint(rotated.placements.at(0), mm(-5, 0));
        QVERIFY(padNow != mm(-5, 0));
        QVERIFY(std::any_of(turned.tracks.cbegin(), turned.tracks.cend(), [&](const Track &t) {
            return t.net == onThrough.net && (t.from == padNow || t.to == padNow);
        }));

        // A track of another net, or on a side the pad lacks, stays.
        Board others = board;
        others.tracks[0].net = QStringLiteral("B");
        others.tracks[1].side = BoardSide::Bottom;
        const Board kept = withTracksFollowingPads(
            others, withPlacementsMoved(others, part, mm(2, 0)), library());
        QCOMPARE(kept.tracks.at(0).from, mm(-5, 0));
        QCOMPARE(kept.tracks.at(1).to, mm(5, 0));

        // A piece whose pad lands on its other end goes.
        const Board shrunk = withTracksFollowingPads(
            board, withPlacementsMoved(board, part, mm(0, 10)), library());
        QVERIFY(shrunk.tracks.isEmpty());

        // A pad left where the moved one was holds the ends on it.
        Board twin = board;
        Placement still = board.placements.at(0);
        still.id = newObjectId();
        twin.placements.append(still);
        const Board held = withTracksFollowingPads(
            twin, withPlacementsMoved(twin, part, mm(2, 0)), library());
        QCOMPARE(held.tracks.at(0).from, mm(-5, 0));

        // A track carried whole with the part is not stretched again.
        const QSet<ObjectId> carried{onThrough.id};
        const Board along = withTracksFollowingPads(
            board,
            withTracksMoved(withPlacementsMoved(board, part, mm(2, 0)), carried, mm(2, 0)),
            library(), carried);
        QCOMPARE(along.tracks.at(0).from, mm(-3, 0));
        QCOMPARE(along.tracks.at(0).to, mm(-3, 10));
        QCOMPARE(along.tracks.last().to, mm(7, 0));
    }

    // A level track from pad 2 at (5, 0) to a via at (15, 0) (ADD/tofix7.md
    // finding 3): the part moved 1 across, the track is laid again at the
    // board's angles; drawn at an angle of its own it stretches; the part
    // moved along it, it stays one piece.
    void followingTracksKeepTheAnglesOfTheBoard()
    {
        Board board = boardWithPart();
        Track level;
        level.id = newObjectId();
        level.net = QStringLiteral("B");
        level.from = mm(5, 0);
        level.to = mm(15, 0);
        board.tracks = {level};
        const QSet<ObjectId> part{board.placements.at(0).id};
        const auto movedBy = [&](const Board &from, const Point &delta) {
            return withTracksFollowingPads(from, withPlacementsMoved(from, part, delta),
                                           library());
        };
        const auto atBoardAngle = [](const Track &t) {
            const Point d = t.to - t.from;
            return d.x == 0 || d.y == 0 || std::abs(d.x) == std::abs(d.y);
        };

        // Across: level on from the via as it went, then 45 degrees.
        const Board across = movedBy(board, mm(0, 1));
        QCOMPARE(across.tracks.size(), 2);
        QVERIFY(atBoardAngle(across.tracks.at(0)) && atBoardAngle(across.tracks.at(1)));
        QCOMPARE(across.tracks.at(0).id, level.id);
        QCOMPARE(across.tracks.at(0).to, mm(15, 0));
        QCOMPARE(across.tracks.at(1).from, mm(5, 1));
        QCOMPARE(across.tracks.at(0).from, across.tracks.at(1).to);

        // Moved across again: the level piece only shrinks and the bend
        // moves; no second bend.
        const Board again = movedBy(across, mm(0, 1));
        QCOMPARE(again.tracks.size(), 2);
        QCOMPARE(again.tracks.at(0).id, level.id);
        QCOMPARE(again.tracks.at(0).from, mm(7, 0));
        QCOMPARE(again.tracks.at(0).to, mm(15, 0));
        QCOMPARE(again.tracks.at(1).from, mm(5, 2));
        QCOMPARE(again.tracks.at(1).to, mm(7, 0));

        // A level last piece after a slanted one, the pad moved so far back
        // up that the way turns off the slanted piece: that piece ends where
        // it turns, and nothing lies doubled over it.
        Board bent = board;
        bent.tracks[0].from = mm(5, 0);
        bent.tracks[0].to = mm(8, 0);
        Track slant = level;
        slant.id = newObjectId();
        slant.from = mm(11, -3);
        slant.to = mm(8, 0);
        bent.tracks.append(slant);
        const Board back = movedBy(bent, mm(5, -4));
        QCOMPARE(back.tracks.size(), 2);
        QCOMPARE(back.tracks.at(0).id, slant.id);
        QCOMPARE(back.tracks.at(0).from, mm(11, -3));
        QCOMPARE(back.tracks.at(0).to, mm(10, -2));
        QCOMPARE(back.tracks.at(1).id, level.id);
        QCOMPARE(back.tracks.at(1).from, mm(10, -4));
        QCOMPARE(back.tracks.at(1).to, mm(10, -2));

        // At 30 degrees or so: it just stretches.
        Board slanted = board;
        slanted.tracks[0].to = mm(15, 6);
        const Board stretched = movedBy(slanted, mm(0, 1));
        QCOMPARE(stretched.tracks.size(), 1);
        QCOMPARE(stretched.tracks.at(0).from, mm(5, 1));
        QCOMPARE(stretched.tracks.at(0).to, mm(15, 6));

        // Along it: one piece, shorter.
        const Board along = movedBy(board, mm(2, 0));
        QCOMPARE(along.tracks.size(), 1);
        QCOMPARE(along.tracks.at(0).from, mm(7, 0));
        QCOMPARE(along.tracks.at(0).to, mm(15, 0));
    }

    void stretchedTracksDoNotShort()
    {
        // A track of net A from pad 1 at (-5, 0) down to (-5, 10), and an
        // upright track of net C at x = -10.
        Design design = newDesign(QStringLiteral("t"));
        design.library = library();
        Board board = boardWithPart();
        Track own;
        own.id = newObjectId();
        own.net = QStringLiteral("A");
        own.width = MM / 2;
        own.from = mm(-5, 0);
        own.to = mm(-5, 10);
        Track foreign = own;
        foreign.id = newObjectId();
        foreign.net = QStringLiteral("C");
        foreign.from = mm(-10, -5);
        foreign.to = mm(-10, 20);
        board.tracks = {own, foreign};
        const QSet<ObjectId> part{board.placements.at(0).id};
        const auto moved = [&](const Point &delta) {
            const Board after = withTracksFollowingPads(
                board, withPlacementsMoved(board, part, delta), design.library);
            return withoutShortingStretches(board, after, design);
        };

        // Moved up a little: stretched clear of the other net, it stays.
        QCOMPARE(moved(mm(0, -2)).tracks.size(), 2);
        // Moved left: stretched across the track of net C, it goes.
        const Board across = moved(mm(-10, 0));
        QCOMPARE(across.tracks.size(), 1);
        QCOMPARE(across.tracks.first().id, foreign.id);
        // A track moved whole is left alone.
        Board shifted = withTracksMoved(board, {own.id}, mm(-5, 0));
        QCOMPARE(withoutShortingStretches(board, shifted, design).tracks.size(), 2);

        // Moved a little to the left and down: the piece kept from the far
        // end stays clear, but the new one at 45 degrees comes across the
        // track of net C; the run goes (ADD/tofix7.md finding 3).
        const Board corner = moved(mm(-6, 3));
        QCOMPARE(corner.tracks.size(), 1);
        QCOMPARE(corner.tracks.first().id, foreign.id);
    }

    // A level track of net B from pad 2 at (5, 0) to (15, 0), the part
    // moved 4 down: laid again level to (9, 0), then at 45 degrees to the
    // pad. A track of net C across that slant: the bend turns the other way
    // round, at 45 degrees from (15, 0) then level, and the track stays
    // (ADD/tofix7.md finding 4). One across both ways: the run goes.
    void shortingBendsTurnTheOtherWay()
    {
        Design design = newDesign(QStringLiteral("t"));
        design.library = library();
        Board board = boardWithPart();
        Track level;
        level.id = newObjectId();
        level.net = QStringLiteral("B");
        level.width = MM / 2;
        level.from = mm(5, 0);
        level.to = mm(15, 0);
        Track foreign = level;
        foreign.id = newObjectId();
        foreign.net = QStringLiteral("C");
        foreign.from = mm(6, 2);
        foreign.to = mm(8, 2);
        board.tracks = {level, foreign};
        const QSet<ObjectId> part{board.placements.at(0).id};
        const auto moved = [&](const Board &from) {
            const Board after = withTracksFollowingPads(
                from, withPlacementsMoved(from, part, mm(0, 4)), design.library);
            return withoutShortingStretches(from, after, design);
        };

        const Board turned = moved(board);
        QCOMPARE(turned.tracks.size(), 3);
        const Track *kept = findById(turned.tracks, level.id);
        QVERIFY(kept != nullptr);
        QCOMPARE(kept->from, mm(11, 4));
        QCOMPARE(kept->to, mm(15, 0));
        QVERIFY(std::any_of(turned.tracks.cbegin(), turned.tracks.cend(), [&](const Track &t) {
            return t.net == level.net && t.from == mm(5, 4) && t.to == mm(11, 4);
        }));

        Board blocked = board;
        blocked.tracks[1].from = Point{7 * MM, 3 * MM / 2};
        blocked.tracks[1].to = mm(7, 5);
        const Board gone = moved(blocked);
        QCOMPARE(gone.tracks.size(), 1);
        QCOMPARE(gone.tracks.first().id, foreign.id);
    }

    // A dragged piece or corner stops at the last grid step clear of
    // other nets, as the release commits it (ADD/tofix7.md finding 5).
    void draggedTracksStopClearOfOtherNets()
    {
        Design design = newDesign(QStringLiteral("t"));
        design.library = library();
        // A free level piece of net A, half a millimetre wide, and one of
        // net C three steps above it: the clearance and the widths leave it
        // two steps.
        Track own;
        own.id = newObjectId();
        own.net = QStringLiteral("A");
        own.width = MM / 2;
        own.from = mm(0, 0);
        own.to = mm(10, 0);
        Track foreign = own;
        foreign.id = newObjectId();
        foreign.net = QStringLiteral("C");
        foreign.from = mm(0, -3);
        foreign.to = mm(10, -3);
        design.board.tracks = {own, foreign};
        TrackHold held = TrackHold::None;
        const Board stopped = withTrackPieceMovedClear(design, own.id, mm(0, -5), MM, &held);
        QVERIFY(held == TrackHold::Short);
        QCOMPARE(findById(stopped.tracks, own.id)->from, mm(0, -2));
        QCOMPARE(findById(stopped.tracks, own.id)->to, mm(10, -2));

        // Nothing in the way: all five steps.
        design.board.tracks = {own};
        const Board free = withTrackPieceMovedClear(design, own.id, mm(0, -5), MM, &held);
        QVERIFY(held == TrackHold::None);
        QCOMPARE(findById(free.tracks, own.id)->from, mm(0, -5));

        // A corner of net X at (12, 0) dragged onto pad 2 of net B at
        // (5, 0), 2 mm wide: it stops at (7, 0).
        design.board = boardWithPart();
        Track level = own;
        level.net = QStringLiteral("X");
        level.from = mm(20, 0);
        level.to = mm(12, 0);
        Track upright = level;
        upright.id = newObjectId();
        upright.from = mm(12, 0);
        upright.to = mm(12, 8);
        design.board.tracks = {level, upright};
        const Board cornered =
            withTrackCornerMovedClear(design, level.id, true, mm(5, 0), false, MM, &held);
        QVERIFY(held == TrackHold::Short);
        QVERIFY(std::any_of(cornered.tracks.cbegin(), cornered.tracks.cend(), [](const Track &t) {
            return t.from == mm(7, 0) || t.to == mm(7, 0);
        }));
        QVERIFY(shortingTracks(cornered, design, changedTracks(design.board, cornered)).isEmpty());

        // A branch from (5, -3) ending on the middle of the piece: the piece
        // goes up while the branch can still meet it, then is held back
        // (ADD/tofix7.md finding 6).
        Track branch = own;
        branch.id = newObjectId();
        branch.from = mm(5, -3);
        branch.to = mm(5, 0);
        design.board = Board();
        design.board.tracks = {own, branch};
        const Board branched = withTrackPieceMovedClear(design, own.id, mm(0, -5), MM, &held);
        QVERIFY(held == TrackHold::Blocked);
        QCOMPARE(findById(branched.tracks, own.id)->from, mm(0, -2));
        QVERIFY(std::any_of(branched.tracks.cbegin(), branched.tracks.cend(), [](const Track &t) {
            return t.from == mm(5, -3) && t.to == mm(5, -2);
        }));
    }

    // A piece dragged past what stops it stands where the mouse is, its
    // ends led round the copper of other nets to the rest of its track.
    void draggedPiecesGoRoundWhatIsInTheWay()
    {
        Design design = newDesign(QStringLiteral("t"));
        design.project.boardGridStep = MM;
        const auto track = [](const QString &net, const Point &from, const Point &to) {
            Track result;
            result.id = newObjectId();
            result.net = net;
            result.width = MM / 2;
            result.from = from;
            result.to = to;
            return result;
        };
        // An upright piece of net A between two level ones to the right.
        const QString a = QStringLiteral("A");
        const QString c = QStringLiteral("C");
        const Track piece = track(a, mm(0, 0), mm(0, 10));
        const Track upper = track(a, mm(20, 0), mm(0, 0));
        const Track lower = track(a, mm(0, 10), mm(20, 10));
        const QPointF mouse(-8, 5);
        const auto dragged = [&](const QList<Track> &foreign, const Point &delta,
                                 const QPointF &at) {
            design.board = Board();
            design.board.tracks = QList<Track>{upper, piece, lower} + foreign;
            return withTrackPieceMovedRound(design, piece.id, delta, at, MM);
        };
        // Upright at 'x', from its upper end, or above where the way comes
        // straight down to it, to its lower.
        const auto standsAt = [&](const Board &board, Coord x) {
            const Track *moved = findById(board.tracks, piece.id);
            return moved != nullptr && moved->from.x == x * MM && moved->to.x == x * MM
                   && std::min(moved->from.y, moved->to.y) <= 0
                   && std::max(moved->from.y, moved->to.y) == 10 * MM;
        };
        // The track of net A goes on in one line between its two ends.
        const auto whole = [&](const Board &board) {
            QList<Point> ends;
            for (const Track &t : board.tracks) {
                if (t.net == a)
                    ends << t.from << t.to;
            }
            return std::all_of(ends.cbegin(), ends.cend(), [&](const Point &end) {
                const bool last = end == mm(20, 0) || end == mm(20, 10);
                return ends.count(end) == (last ? 1 : 2);
            });
        };

        // Over a track between the two level ones: they only get longer.
        const Track between = track(c, mm(-4, 4), mm(-4, 6));
        const std::optional<Board> over = dragged({between}, mm(-8, 0), mouse);
        TrackHold held = TrackHold::None;
        withTrackPieceMovedClear(design, piece.id, mm(-8, 0), MM, &held);
        QVERIFY(held == TrackHold::Short);
        QVERIFY(over.has_value());
        QVERIFY(standsAt(*over, -8));
        QVERIFY(whole(*over));
        QCOMPARE(over->tracks.size(), 4);

        // One across the way of the upper: that goes round its upper end.
        const Track across = track(c, mm(-4, -3), mm(-4, 6));
        const std::optional<Board> round = dragged({across}, mm(-8, 0), mouse);
        QVERIFY(round.has_value());
        QVERIFY(standsAt(*round, -8));
        QVERIFY(whole(*round));
        QVERIFY(findById(round->tracks, across.id) != nullptr);
        QCOMPARE(*findById(round->tracks, across.id), across);
        QVERIFY(std::any_of(round->tracks.cbegin(), round->tracks.cend(), [&](const Track &t) {
            return t.net == a && std::min(t.from.y, t.to.y) < mm(0, -3).y;
        }));
        QVERIFY(shortingTracks(*round, design, changedTracks(design.board, *round)).isEmpty());

        // The same on the finest grid a file can hold: the grid of the ways
        // stays bounded.
        design.project.boardGridStep = 1;
        const std::optional<Board> onFine = dragged({across}, mm(-8, 0), mouse);
        design.project.boardGridStep = MM;
        QVERIFY(onFine.has_value());
        QVERIFY(whole(*onFine));
        QVERIFY(shortingTracks(*onFine, design, changedTracks(design.board, *onFine)).isEmpty());

        // From an end off the grid of the piece: on to it at the board's
        // angles (ADD/tofix24.md finding 6).
        const Point offGrid{MM / 5, -MM / 10};
        design.board = Board();
        design.board.tracks = {track(a, offGrid, mm(0, 0)), piece, lower};
        const std::optional<Board> fromOff =
            withTrackPieceMovedRound(design, piece.id, mm(-8, 0), mouse, MM);
        QVERIFY(fromOff.has_value());
        QVERIFY(std::any_of(
            fromOff->tracks.cbegin(), fromOff->tracks.cend(),
            [&](const Track &t) { return t.from == offGrid || t.to == offGrid; }));
        for (const Track &t : fromOff->tracks) {
            const Point d = t.to - t.from;
            QVERIFY(d.x == 0 || d.y == 0 || std::llabs(d.x) == std::llabs(d.y));
        }

        // Onto that track, along the piece, or where another net closes it
        // in: no way.
        QVERIFY(!dragged({across}, mm(-4, 0), QPointF(-4, 5)));
        QVERIFY(!dragged({across}, mm(0, 3), mouse));
        QVERIFY(!dragged({track(c, mm(-12, -4), mm(-4, -4)), track(c, mm(-4, -4), mm(-4, 14)),
                          track(c, mm(-4, 14), mm(-12, 14)), track(c, mm(-12, 14), mm(-12, -4))},
                         mm(-8, 0), mouse));
    }

    // A bend put into a straight track is dragged, or the part on one side
    // of it, or the part between two; the rest of the line stays.
    void bendsAreAddedToStraightTracks()
    {
        Track line;
        line.id = newObjectId();
        line.net = QStringLiteral("A");
        line.width = MM / 2;
        line.from = mm(0, 0);
        line.to = mm(20, 0);
        line.autorouted = true;
        Track upright = line;
        upright.id = newObjectId();
        upright.from = mm(0, 10);
        upright.to = mm(0, 0);
        Board board;
        board.tracks = {upright, line};
        const auto has = [](const Board &in, const Point &a, const Point &b) {
            return std::any_of(in.tracks.cbegin(), in.tracks.cend(), [&](const Track &t) {
                return (t.from == a && t.to == b) || (t.from == b && t.to == a);
            });
        };

        // On the grid nearest to the click, both parts the author's now.
        const std::optional<Board> bent =
            withTrackBend(board, library(), line.id, QPointF(5.3, 0.2), MM);
        QVERIFY(bent.has_value());
        QCOMPARE(bent->tracks.size(), 3);
        QCOMPARE(findById(bent->tracks, line.id)->to, mm(5, 0));
        const ObjectId right = cornerNeighbour(*bent, library(), line.id, true);
        QVERIFY(!right.isNull());
        QCOMPARE(findById(bent->tracks, right)->to, mm(20, 0));
        QVERIFY(!findById(bent->tracks, line.id)->autorouted);
        QVERIFY(!findById(bent->tracks, right)->autorouted);
        // It is marked while straight.
        QVERIFY(straightBends(board, library()).isEmpty());
        QCOMPARE(straightBends(*bent, library()), QList<Point>{mm(5, 0)});

        // The part to the right down by 2: the one to the left stays on its
        // line up to the slant, and the upright as it was.
        const Board half = withTrackPieceMoved(*bent, library(), right, mm(0, 2), MM);
        QCOMPARE(half.tracks.size(), 4);
        QVERIFY(straightBends(half, library()).isEmpty());
        QVERIFY(has(half, mm(0, 10), mm(0, 0)));
        QVERIFY(has(half, mm(0, 0), mm(3, 0)));
        QVERIFY(has(half, mm(3, 0), mm(5, 2)));
        QVERIFY(has(half, mm(5, 2), mm(20, 2)));

        // The bend itself: slants to it from both sides.
        const Board peak =
            withTrackCornerMoved(*bent, library(), line.id, true, mm(5, -2), false);
        QCOMPARE(peak.tracks.size(), 5);
        QVERIFY(has(peak, mm(0, 0), mm(3, 0)));
        QVERIFY(has(peak, mm(3, 0), mm(5, -2)));
        QVERIFY(has(peak, mm(5, -2), mm(7, 0)));
        QVERIFY(has(peak, mm(7, 0), mm(20, 0)));

        // The part between two bends.
        const std::optional<Board> twice =
            withTrackBend(*bent, library(), right, QPointF(15, 0), MM);
        QVERIFY(twice.has_value());
        const Board middle = withTrackPieceMoved(*twice, library(), right, mm(0, -2), MM);
        QCOMPARE(middle.tracks.size(), 6);
        QVERIFY(has(middle, mm(0, 0), mm(3, 0)));
        QVERIFY(has(middle, mm(5, -2), mm(15, -2)));
        QVERIFY(has(middle, mm(17, 0), mm(20, 0)));

        // A slanted track keeps to its line at both ends too.
        Track slant = line;
        slant.to = mm(10, 10);
        Board slanted;
        slanted.tracks = {slant};
        const std::optional<Board> slantBent =
            withTrackBend(slanted, library(), slant.id, QPointF(5.1, 4.9), MM);
        QVERIFY(slantBent.has_value());
        QCOMPARE(findById(slantBent->tracks, slant.id)->to, mm(5, 5));
        const Board off =
            withTrackCornerMoved(*slantBent, library(), slant.id, true, mm(7, 5), false);
        QCOMPARE(off.tracks.size(), 4);
        QVERIFY(has(off, mm(0, 0), mm(5, 5)));
        QVERIFY(has(off, mm(5, 5), mm(7, 5)));
        QVERIFY(has(off, mm(7, 5), mm(7, 7)));
        QVERIFY(has(off, mm(7, 7), mm(10, 10)));

        // Not on an end, nor where a track joins it, nor at another angle.
        QVERIFY(!withTrackBend(board, library(), line.id, QPointF(0.2, 0), MM));
        Board forked = board;
        Track branch = upright;
        branch.id = newObjectId();
        branch.from = mm(5, 0);
        branch.to = mm(5, 8);
        forked.tracks.append(branch);
        QVERIFY(!withTrackBend(forked, library(), line.id, QPointF(5, 0), MM));
        slanted.tracks[0].to = mm(10, 4);
        QVERIFY(!withTrackBend(slanted, library(), slant.id, QPointF(5, 2), MM));
    }

    // A track ending on the middle of another stays joined to it when it, or
    // a track elsewhere, is dragged (ADD/tofix24.md finding 1).
    void endsOnTheMiddleOfATrackStayJoined()
    {
        const auto track = [](const Point &from, const Point &to) {
            Track result;
            result.id = newObjectId();
            result.net = QStringLiteral("A");
            result.width = MM / 2;
            result.from = from;
            result.to = to;
            return result;
        };
        const auto joined = [](const Board &board, const Track &a, const Track &b) {
            return joinedCopper(board, library(), a.id).contains(b.id);
        };

        // On a slanted track: the end slides along it.
        const Track slant = track(mm(0, 0), mm(10, 10));
        const Track stem = track(mm(5, 5), mm(20, 5));
        Board board;
        board.tracks = {slant, stem};
        QVERIFY(joined(board, slant, stem));
        const Board slid = withTrackPieceMoved(board, library(), stem.id, mm(0, -1), MM);
        QCOMPARE(slid.tracks.size(), 2);
        QCOMPARE(findById(slid.tracks, stem.id)->from, mm(4, 4));
        QCOMPARE(findById(slid.tracks, stem.id)->to, mm(20, 4));
        QVERIFY(joined(slid, slant, stem));

        // Past the end of a level one: a piece goes on from that end, and the
        // two in one line are made one.
        const Track level = track(mm(0, 0), mm(10, 0));
        const Track upright = track(mm(5, 8), mm(5, 0));
        board.tracks = {level, upright};
        const Board along = withTrackPieceMoved(board, library(), upright.id, mm(3, 0), MM);
        QCOMPARE(along.tracks.size(), 2);
        QCOMPARE(findById(along.tracks, upright.id)->to, mm(8, 0));
        const Board past = withTrackPieceMoved(board, library(), upright.id, mm(8, 0), MM);
        QCOMPARE(past.tracks.size(), 2);
        QCOMPARE(findById(past.tracks, upright.id)->to, mm(13, 0));
        QVERIFY(joined(past, level, upright));

        // Also where a track not joined to it ends already.
        const Track island = track(mm(13, 0), mm(20, 0));
        board.tracks = {level, upright, island};
        const Board met = withTrackPieceMoved(board, library(), upright.id, mm(8, 0), MM);
        QVERIFY(joined(met, level, upright));

        // Two in one line meeting on the middle of a third are no corner, and
        // stay two, as their ends join them to it.
        const Track before = track(mm(5, -6), mm(5, 0));
        const Track far = track(mm(30, 0), mm(40, 0));
        board.tracks = {level, upright, before, far};
        QVERIFY(cornerNeighbour(board, library(), upright.id, true).isNull());
        QVERIFY(straightBends(board, library()).isEmpty());
        const Board elsewhere = withTrackPieceMoved(board, library(), far.id, mm(0, 2), MM);
        QCOMPARE(elsewhere.tracks.size(), 4);
        QVERIFY(joined(elsewhere, level, upright));
        QVERIFY(joined(elsewhere, level, before));

        // An end on pad 1 at (-5, 0) beside its middle gets a piece to where
        // it was.
        Board onPad = boardWithPart();
        const Track beside = track(mm(-5, 0) + Point{0, MM / 2}, mm(-15, 0) + Point{0, MM / 2});
        onPad.tracks = {beside};
        const Board off = withTrackPieceMoved(onPad, library(), beside.id, mm(0, 4), MM);
        QCOMPARE(off.tracks.size(), 2);
        QVERIFY(std::any_of(off.tracks.cbegin(), off.tracks.cend(), [&beside](const Track &t) {
            return t.from == beside.from || t.to == beside.from;
        }));
    }

    // What is joined to the pieces a drag changes is not left hanging
    // (ADD/tofix24.md finding 2).
    void dragsLeaveNothingHanging()
    {
        const auto track = [](const Point &from, const Point &to) {
            Track result;
            result.id = newObjectId();
            result.net = QStringLiteral("A");
            result.width = MM / 2;
            result.from = from;
            result.to = to;
            return result;
        };
        // A corner at (10, 0), a branch on the middle of its level piece:
        // led on to the slant that comes over it.
        const Track level = track(mm(0, 0), mm(10, 0));
        const Track upright = track(mm(10, 0), mm(10, 10));
        const Track branch = track(mm(5, 5), mm(5, 0));
        Design design = newDesign(QStringLiteral("t"));
        design.board.tracks = {level, upright, branch};
        const Board led =
            withTrackCornerMoved(design.board, library(), level.id, true, mm(8, -4), false);
        QCOMPARE(findById(led.tracks, branch.id)->from, mm(5, 5));
        QCOMPARE(findById(led.tracks, branch.id)->to, mm(5, -1));
        QVERIFY(joinedCopper(led, library(), branch.id).contains(level.id));

        // Down to (8, 8) the slant would reach where the branch begins: the
        // corner stops a step before.
        QCOMPARE(withTrackCornerMoved(design.board, library(), level.id, true, mm(8, 8), false),
                 design.board);
        TrackHold held = TrackHold::None;
        const Board stopped =
            withTrackCornerMovedClear(design, level.id, true, mm(8, 8), false, MM, &held);
        QVERIFY(held == TrackHold::Blocked);
        QCOMPARE(findById(stopped.tracks, branch.id)->to, mm(5, 4));
        QVERIFY(joinedCopper(stopped, library(), branch.id).contains(level.id));

        // A via on the middle of a piece holds it.
        Board board;
        board.tracks = {level};
        Via via;
        via.id = newObjectId();
        via.net = QStringLiteral("A");
        via.at = mm(5, 0);
        via.size = MM;
        board.vias = {via};
        QCOMPARE(withTrackPieceMoved(board, library(), level.id, mm(0, 2), MM), board);
        board.vias[0].net = QStringLiteral("B");
        QVERIFY(withTrackPieceMoved(board, library(), level.id, mm(0, 2), MM) != board);

        // A branch on the stem of the piece moved: the stem gets shorter as
        // far as the branch.
        const Track stem = track(mm(5, 10), mm(5, 0));
        const Track onStem = track(mm(9, 2), mm(5, 2));
        board = Board();
        board.tracks = {level, stem, onStem};
        const Board shorter = withTrackPieceMoved(board, library(), level.id, mm(0, 1), MM);
        QCOMPARE(findById(shorter.tracks, stem.id)->to, mm(5, 1));
        QCOMPARE(withTrackPieceMoved(board, library(), level.id, mm(0, 4), MM), board);
    }

    // A corner brought right to the middle of a pad of another net stops a
    // step before it, though that step is clear (ADD/tofix24.md finding 5).
    void cornersStopBeforePadsOfOtherNets()
    {
        Design design = newDesign(QStringLiteral("t"));
        design.library = library();
        const Coord grid = 3 * MM;
        // Two steps to the right of pad 2 of net B, on the grid at (6, 0).
        Track level;
        level.id = newObjectId();
        level.net = QStringLiteral("X");
        level.width = MM / 2;
        level.from = mm(20, 0);
        level.to = mm(12, 0);
        Track upright = level;
        upright.id = newObjectId();
        upright.from = mm(12, 0);
        upright.to = mm(12, 12);
        design.board = boardWithPart();
        design.board.placements[0].at = mm(1, 0);
        design.board.tracks = {level, upright};
        TrackHold held = TrackHold::None;
        const Board stopped =
            withTrackCornerMovedClear(design, level.id, true, mm(6, 0), false, grid, &held);
        QVERIFY(held == TrackHold::Short);
        QCOMPARE(findById(stopped.tracks, level.id)->to, mm(9, 0));

        // One that ends on that pad already is dragged by its other end.
        level.from = mm(6, 0);
        level.to = mm(12, 0);
        upright.from = mm(12, 0);
        upright.to = mm(12, 12);
        design.board.tracks = {level, upright};
        const Board other =
            withTrackCornerMovedClear(design, level.id, true, mm(15, 0), false, grid, &held);
        QVERIFY(held == TrackHold::None);
        QCOMPARE(findById(other.tracks, level.id)->to, mm(15, 0));
    }

    // Holes, the edge, slots and keep-out areas stop a drag as other nets do
    // (ADD/tofix24.md finding 4).
    void draggedTracksStopAtHolesEdgesAndAreas()
    {
        Design design = newDesign(QStringLiteral("t"));
        design.project.rules.clearance = MM / 5;
        design.project.rules.edgeClearance = MM / 5;
        Track own;
        own.id = newObjectId();
        own.net = QStringLiteral("A");
        own.width = MM / 2;
        own.from = mm(0, 0);
        own.to = mm(10, 0);
        // Where the piece dragged down by 'by' steps stops, and why.
        TrackHold held = TrackHold::None;
        const auto stopsAt = [&](Coord by) {
            design.board.tracks = {own};
            const Board moved = withTrackPieceMovedClear(design, own.id, mm(0, by), MM, &held);
            return findById(moved.tracks, own.id)->from.y / MM;
        };

        // A hole 2 mm across at (5, 5).
        MountingHole hole;
        hole.id = newObjectId();
        hole.at = mm(5, 5);
        hole.drill = 2 * MM;
        hole.ring = 0;
        design.board.holes = {hole};
        QCOMPARE(stopsAt(8), Coord(3));
        QVERIFY(held == TrackHold::Hole);

        // The edge at y = 6.
        design.board = Board();
        const auto corner = [](const Point &at) {
            OutlineCorner result;
            result.at = at;
            return result;
        };
        design.board.outline = {corner(mm(-5, -6)), corner(mm(15, -6)), corner(mm(15, 6)),
                                corner(mm(-5, 6))};
        QCOMPARE(stopsAt(20), Coord(5));
        QVERIFY(held == TrackHold::Edge);
        // Off the board already, it can be dragged back.
        own.from.y = own.to.y = 9 * MM;
        QCOMPARE(stopsAt(-5), Coord(4));
        QVERIFY(held == TrackHold::None);
        own.from.y = own.to.y = 0;

        // An area from y = 3 down, on the side of the track and on the other.
        design.board = Board();
        Zone zone;
        zone.id = newObjectId();
        zone.kind = ZoneKind::KeepOut;
        zone.points = {mm(2, 3), mm(8, 3), mm(8, 6), mm(2, 6)};
        zone.sides = own.side == BoardSide::Top ? CopperSides::Top : CopperSides::Bottom;
        design.board.zones = {zone};
        QCOMPARE(stopsAt(8), Coord(2));
        QVERIFY(held == TrackHold::Area);
        design.board.zones[0].sides =
            own.side == BoardSide::Top ? CopperSides::Bottom : CopperSides::Top;
        QCOMPARE(stopsAt(8), Coord(8));
        QVERIFY(held == TrackHold::None);
        // A slot there.
        design.board.outline = {corner(mm(-5, -20)), corner(mm(15, -20)), corner(mm(15, 20)),
                                corner(mm(-5, 20))};
        design.board.zones[0].kind = ZoneKind::Slot;
        QCOMPARE(stopsAt(8), Coord(2));
        QVERIFY(held == TrackHold::Edge);
    }

    // Pieces laid on in one line are one track (ADD/tofix24.md finding 8).
    void piecesLaidStraightOnAreOne()
    {
        const auto track = [](const Point &from, const Point &to) {
            Track result;
            result.id = newObjectId();
            result.net = QStringLiteral("A");
            result.width = MM / 2;
            result.from = from;
            result.to = to;
            return result;
        };
        const Track first = track(mm(0, 0), mm(5, 0));
        const Track next = track(mm(5, 0), mm(9, 0));
        Board board;
        board.tracks = {first};
        const Board on = withTrackLaid(board, library(), next);
        QCOMPARE(on.tracks.size(), 1);
        QCOMPARE(on.tracks.first().id, next.id);
        QCOMPARE(on.tracks.first().from, mm(0, 0));
        QCOMPARE(on.tracks.first().to, mm(9, 0));
        QVERIFY(straightBends(on, library()).isEmpty());
        // Between two, all three.
        board.tracks = {first, track(mm(9, 0), mm(12, 0))};
        const Board between = withTrackLaid(board, library(), next);
        QCOMPARE(between.tracks.size(), 1);
        QCOMPARE(between.tracks.first().to, mm(12, 0));

        // Not round a corner, of another width, kept apart, or at a via.
        board.tracks = {first};
        QCOMPARE(withTrackLaid(board, library(), track(mm(5, 0), mm(5, 5))).tracks.size(), 2);
        Track wide = next;
        wide.width = MM;
        QCOMPARE(withTrackLaid(board, library(), wide).tracks.size(), 2);
        QCOMPARE(withTrackLaid(board, library(), next, {first.id}).tracks.size(), 2);
        Via via;
        via.id = newObjectId();
        via.net = first.net;
        via.at = mm(5, 0);
        via.size = MM;
        board.vias = {via};
        QCOMPARE(withTrackLaid(board, library(), next).tracks.size(), 2);
    }

    // A track too near other copper already can be dragged away, and stops
    // no drag elsewhere (ADD/tofix24.md finding 3).
    void tracksTooNearAreDraggedAway()
    {
        Design design = newDesign(QStringLiteral("t"));
        design.library = library();
        design.project.rules.clearance = 2 * MM;
        for (NetClass &netClass : design.project.netClasses)
            netClass.clearance = 2 * MM;
        const auto track = [](const QString &net, const Point &from, const Point &to) {
            Track result;
            result.id = newObjectId();
            result.net = net;
            result.width = MM / 2;
            result.from = from;
            result.to = to;
            return result;
        };
        // A corner at (7, 0), 0.75 mm off pad 2 of net B; a step away from it
        // is too near still.
        const QString x = QStringLiteral("X");
        const Track level = track(x, mm(20, 0), mm(7, 0));
        const Track upright = track(x, mm(7, 0), mm(7, 8));
        design.board = boardWithPart();
        design.board.tracks = {level, upright};
        QVERIFY(!shortingTracks(design.board, design, {level.id}).isEmpty());
        TrackHold held = TrackHold::None;
        const Board away =
            withTrackCornerMovedClear(design, level.id, true, mm(9, 0), false, MM, &held);
        QVERIFY(held == TrackHold::None);
        QCOMPARE(findById(away.tracks, level.id)->to, mm(9, 0));
        // Nearer it does not go.
        const Board nearer =
            withTrackCornerMovedClear(design, level.id, true, mm(6, 0), false, MM, &held);
        QVERIFY(held == TrackHold::Short);
        QCOMPARE(nearer, design.board);

        // Two pieces in one line too near another net, made one by a drag of
        // a track far from them: that goes all the way.
        const Track dragged = track(x, mm(0, 40), mm(10, 40));
        const QString d = QStringLiteral("D");
        design.board = Board();
        design.board.tracks = {dragged, track(d, mm(30, 60), mm(35, 60)),
                               track(d, mm(35, 60), mm(40, 60)),
                               track(QStringLiteral("E"), mm(30, 61), mm(40, 61))};
        const Board far = withTrackPieceMovedClear(design, dragged.id, mm(0, 3), MM, &held);
        QVERIFY(held == TrackHold::None);
        QCOMPARE(findById(far.tracks, dragged.id)->from, mm(0, 43));
        QCOMPARE(far.tracks.size(), 3);
    }

    void tracksAreDraggedByPiecesAndCorners()
    {
        // From pad 1 at (-5, 0) down to (-5, 10), right to (5, 10), up to
        // (5, 20): pieces 'down', 'across', 'up'.
        Board board = boardWithPart();
        const auto track = [&board](const Point &from, const Point &to) {
            Track result;
            result.id = newObjectId();
            result.net = QStringLiteral("A");
            result.width = MM / 2;
            result.from = from;
            result.to = to;
            board.tracks.append(result);
            return result.id;
        };
        const ObjectId down = track(mm(-5, 0), mm(-5, 10));
        const ObjectId across = track(mm(-5, 10), mm(5, 10));
        const ObjectId up = track(mm(5, 10), mm(5, 20));

        // Corners: between two pieces only, not on the pad.
        QCOMPARE(cornerNeighbour(board, library(), down, true), across);
        QVERIFY(cornerNeighbour(board, library(), down, false).isNull());
        QVERIFY(cornerNeighbour(board, library(), up, true).isNull());

        // The middle piece moved down by 2 (sideways is not across it): the
        // pieces on either side reach it.
        const Board moved = withTrackPieceMoved(board, library(), across, mm(3, 2), MM);
        const Track *movedAcross = findById(moved.tracks, across);
        QCOMPARE(movedAcross->from, mm(-5, 12));
        QCOMPARE(movedAcross->to, mm(5, 12));
        QCOMPARE(findById(moved.tracks, down)->to, mm(-5, 12));
        QCOMPARE(findById(moved.tracks, up)->from, mm(5, 12));
        QCOMPARE(moved.tracks.size(), 3);

        // A neighbour at 45 degrees keeps its way: made longer to meet the
        // piece moved, no new corner.
        Board slant = board;
        for (Track &piece : slant.tracks) {
            if (piece.id == up)
                piece.to = mm(15, 20);
        }
        const Board along = withTrackPieceMoved(slant, library(), across, mm(0, 2), MM);
        QCOMPARE(along.tracks.size(), 3);
        QCOMPARE(findById(along.tracks, up)->from, mm(7, 12));
        QCOMPARE(findById(along.tracks, across)->to, mm(7, 12));

        // A level piece from (0, 10) to (-10, 10), coming from (1, 6) down
        // to (1, 9) and at 45 degrees to (0, 10), moved up by 2, past where
        // the slanted one begins: the two are laid again from (1, 6), down
        // to (1, 7) and at 45 degrees to the piece, not bent back to it.
        Board hooked;
        Track hookUp;
        hookUp.id = newObjectId();
        hookUp.net = QStringLiteral("A");
        hookUp.width = MM / 2;
        hookUp.from = mm(1, 6);
        hookUp.to = mm(1, 9);
        Track hookSlant = hookUp;
        hookSlant.id = newObjectId();
        hookSlant.from = mm(1, 9);
        hookSlant.to = mm(0, 10);
        Track hookLevel = hookUp;
        hookLevel.id = newObjectId();
        hookLevel.from = mm(0, 10);
        hookLevel.to = mm(-10, 10);
        hooked.tracks = {hookUp, hookSlant, hookLevel};
        const Board unhooked = withTrackPieceMoved(hooked, library(), hookLevel.id, mm(0, -2), MM);
        QCOMPARE(unhooked.tracks.size(), 3);
        QCOMPARE(findById(unhooked.tracks, hookUp.id)->from, mm(1, 6));
        QCOMPARE(findById(unhooked.tracks, hookUp.id)->to, mm(1, 7));
        QCOMPARE(findById(unhooked.tracks, hookSlant.id)->from, mm(1, 7));
        QCOMPARE(findById(unhooked.tracks, hookSlant.id)->to, mm(0, 8));
        QCOMPARE(findById(unhooked.tracks, hookLevel.id)->from, mm(0, 8));

        // A piece at 45 degrees from (0, 4) to (-3, 7) between an upright
        // one above and a level one beside it, whose lines meet at (0, 7):
        // moved by 1 it gets shorter; moved past (0, 7) it would turn round
        // between them, so it is not moved.
        Board corner;
        Track cornerUp = hookUp;
        cornerUp.from = mm(0, 0);
        cornerUp.to = mm(0, 4);
        Track cornerSlant = hookSlant;
        cornerSlant.from = mm(0, 4);
        cornerSlant.to = mm(-3, 7);
        Track cornerLevel = hookLevel;
        cornerLevel.from = mm(-3, 7);
        cornerLevel.to = mm(-10, 7);
        corner.tracks = {cornerUp, cornerSlant, cornerLevel};
        const Board shorter = withTrackPieceMoved(corner, library(), cornerSlant.id, mm(1, 1), MM);
        QCOMPARE(findById(shorter.tracks, cornerSlant.id)->from, mm(0, 6));
        QCOMPARE(findById(shorter.tracks, cornerSlant.id)->to, mm(-1, 7));
        QCOMPARE(withTrackPieceMoved(corner, library(), cornerSlant.id, mm(2, 2), MM), corner);

        // The first piece moved sideways: its end on the pad gets a piece
        // to it.
        const Board shifted = withTrackPieceMoved(board, library(), down, mm(-2, 0), MM);
        QCOMPARE(shifted.tracks.size(), 4);
        QCOMPARE(findById(shifted.tracks, down)->from, mm(-7, 0));
        bool toPad = false;
        for (const Track &piece : shifted.tracks)
            toPad = toPad || (piece.from == mm(-5, 0) && piece.to == mm(-7, 0));
        QVERIFY(toPad);

        // The corner at (-5, 10) moved to (-3, 12): straight and at 45
        // degrees from the pad, and on to (5, 10).
        const Board cornered = withTrackCornerMoved(board, library(), down, true, mm(-3, 12), false);
        for (const Track &piece : cornered.tracks) {
            const Point way = piece.to - piece.from;
            QVERIFY(way.x == 0 || way.y == 0 || std::llabs(way.x) == std::llabs(way.y));
        }
        QVERIFY(std::any_of(cornered.tracks.cbegin(), cornered.tracks.cend(),
                            [](const Track &piece) { return piece.to == mm(-3, 12); }));
        // At any angle: two pieces straight to it.
        const Board slanted = withTrackCornerMoved(board, library(), down, true, mm(-3, 12), true);
        QCOMPARE(slanted.tracks.size(), 3);
        QCOMPARE(findById(slanted.tracks, down)->to, mm(-3, 12));

        // A track ending on its middle, at 45 degrees from (6, 16): made
        // longer to meet the piece moved up by 2.
        Board teed = board;
        Track stem;
        stem.id = newObjectId();
        stem.net = QStringLiteral("A");
        stem.width = MM / 2;
        stem.from = mm(6, 16);
        stem.to = mm(0, 10);
        teed.tracks.append(stem);
        const Board teeMoved = withTrackPieceMoved(teed, library(), across, mm(0, -2), MM);
        QCOMPARE(findById(teeMoved.tracks, across)->from, mm(-5, 8));
        QCOMPARE(findById(teeMoved.tracks, stem.id)->from, mm(6, 16));
        QCOMPARE(findById(teeMoved.tracks, stem.id)->to, mm(-2, 8));
        // Moved down past where it starts, it would turn back: not moved.
        QCOMPARE(withTrackPieceMoved(teed, library(), across, mm(0, 7), MM), teed);

        // A track ending on the middle of 'down' at (-5, 6), from (-9, 6):
        // moved up by 6, 'across' would leave 'down' ending at (-5, 4) and
        // that track hanging; not moved. Up by 2 it still meets 'down'.
        Board branched = board;
        Track branch;
        branch.id = newObjectId();
        branch.net = QStringLiteral("A");
        branch.width = MM / 2;
        branch.from = mm(-9, 6);
        branch.to = mm(-5, 6);
        branched.tracks.append(branch);
        QCOMPARE(withTrackPieceMoved(branched, library(), across, mm(0, -6), MM), branched);
        QCOMPARE(findById(withTrackPieceMoved(branched, library(), across, mm(0, -2), MM).tracks,
                          down)->to,
                 mm(-5, 8));

        // Up by 9, past pad 2 of net B at (5, 0): it shorts.
        Design design = newDesign(QStringLiteral("t"));
        design.library = library();
        const Board onPad = withTrackPieceMoved(board, library(), across, mm(0, -9), MM);
        QCOMPARE(shortingTracks(onPad, design, {across}), QSet<ObjectId>{across});
        QVERIFY(shortingTracks(moved, design, {across}).isEmpty());
    }

    // A track of another net at 45 degrees, 1.45 mm from the middle of a
    // square pad 1.6 mm across, clears the round pad it holds by 0.4 mm
    // but the corner by 0.07 mm: nearer than the clearance of 0.3 mm.
    void tracksKeepOffTheCornersOfPads()
    {
        Footprint footprint;
        Pad pad;
        pad.number = QStringLiteral("1");
        pad.shape = PadShape::Rect;
        pad.sizeX = pad.sizeY = 1600000;
        pad.hole = 800000;
        footprint.pads = {pad};
        Design design = newDesign(QStringLiteral("t"));
        design.library.footprints.insert(QStringLiteral("square"), footprint);
        design.project.rules.clearance = 300000;
        for (NetClass &netClass : design.project.netClasses)
            netClass.clearance = 300000;
        Placement placement;
        placement.id = newObjectId();
        placement.footprint = QStringLiteral("square");
        placement.designator = QStringLiteral("U1");
        placement.at = mm(10, 10);
        placement.padNets = {{QStringLiteral("1"), QStringLiteral("A")}};
        Track track;
        track.id = newObjectId();
        track.net = QStringLiteral("B");
        track.width = MM / 2;
        track.from = Point{9611091, 12439518};
        track.to = Point{12439518, 9611091};
        design.board.placements = {placement};
        design.board.tracks = {track};
        QCOMPARE(shortingTracks(design.board, design, {track.id}), QSet<ObjectId>{track.id});
        design.library.footprints[QStringLiteral("square")].pads[0].shape = PadShape::Circle;
        QVERIFY(shortingTracks(design.board, design, {track.id}).isEmpty());
    }

    // Copper of two nets keeps the larger clearance of their classes: a
    // signal track 0.3 mm from a ground track is too near when the power
    // class asks 0.4 mm, though its own asks 0.2 mm.
    void twoNetsKeepTheLargerClearance()
    {
        Design design = newDesign(QStringLiteral("t"));
        for (NetClass &netClass : design.project.netClasses)
            netClass.clearance = netClass.name == design.project.powerClass ? 400000 : 200000;
        PowerSymbol ground;
        ground.id = newObjectId();
        ground.name = QStringLiteral("GND");
        design.schematic.sheets = {Sheet()};
        design.schematic.sheets[0].powerSymbols = {ground};
        const TrackClasses classes(design);
        QCOMPARE(classes.clearance(QStringLiteral("SIG")), Coord(200000));
        QCOMPARE(classes.clearance(QStringLiteral("GND")), Coord(400000));
        QCOMPARE(classes.clearanceBetween(QStringLiteral("SIG"), QStringLiteral("GND")),
                 Coord(400000));

        const auto track = [](const QString &net, Coord y) {
            Track result;
            result.id = newObjectId();
            result.net = net;
            result.width = MM / 2;
            result.from = Point{0, y};
            result.to = Point{10 * MM, y};
            return result;
        };
        const Track signal = track(QStringLiteral("SIG"), 0);
        design.board.tracks = {signal, track(QStringLiteral("GND"), 800000)};
        QCOMPARE(shortingTracks(design.board, design, {signal.id}), QSet<ObjectId>{signal.id});
        design.board.tracks[1] = track(QStringLiteral("GND"), 900000);
        QVERIFY(shortingTracks(design.board, design, {signal.id}).isEmpty());
    }

    void tracksAreSpreadToTheMiddleOfTheirRoom()
    {
        // From pad 1 down to (-5, 10), right to (5, 10), down to (5, 20);
        // a track of net C runs 1 mm below the middle piece.
        Board board = boardWithPart();
        const auto track = [&board](const Point &from, const Point &to, const QString &net) {
            Track result;
            result.id = newObjectId();
            result.net = net;
            result.width = MM / 2;
            result.from = from;
            result.to = to;
            board.tracks.append(result);
            return result.id;
        };
        const QString a = QStringLiteral("A");
        track(mm(-5, 0), mm(-5, 10), a);
        const ObjectId across = track(mm(-5, 10), mm(5, 10), a);
        track(mm(5, 10), mm(5, 20), a);
        track(mm(-3, 11), mm(3, 11), QStringLiteral("C"));
        Design design = newDesign(QStringLiteral("t"));
        design.library = library();

        const Board spread = withTracksSpread(board, design, MM);
        // Moved away from it, no piece added, nothing too near.
        QCOMPARE(spread.tracks.size(), 4);
        QVERIFY(findById(spread.tracks, across)->from.y < mm(0, 10).y);
        QVERIFY(shortingTracks(spread, design, {across}).isEmpty());
        // Only the pieces asked for move.
        QCOMPARE(withTracksSpread(board, design, MM, {newObjectId()}), board);
        // Nor onto copper of its own net it is not joined to: a track of A
        // across both upright pieces holds them.
        Board held = board;
        Track across9;
        across9.id = newObjectId();
        across9.net = a;
        across9.width = MM / 2;
        across9.from = mm(-6, 9);
        across9.to = mm(6, 9);
        held.tracks.append(across9);
        QCOMPARE(withTracksSpread(held, design, MM), held);
    }

    // Two pieces of A meet 0.3 mm off the middle of pad 1, with nothing else
    // on it: the spread away from a track of C does not take them off it.
    void theSpreadLeavesThePadsJoined()
    {
        Board board = boardWithPart();
        const auto track = [&board](const Point &from, const Point &to, const QString &net) {
            Track result;
            result.id = newObjectId();
            result.net = net;
            result.width = MM / 2;
            result.from = from;
            result.to = to;
            board.tracks.append(result);
        };
        const QString a = QStringLiteral("A");
        const Point corner{-4700000, 0};
        const Point bend{-4700000, 10 * MM};
        track(corner, bend, a);
        track(mm(-14, 0), corner, a);
        track(bend, mm(5, 10), a);
        track(Point{-3700000, 3 * MM}, Point{-3700000, 5 * MM}, QStringLiteral("C"));
        Design design = newDesign(QStringLiteral("t"));
        design.library = library();
        const QList<NetPad> pads = netPads(board, library());
        const int onA = pads.first().net == a ? 0 : 1;
        const auto joined = [&pads, onA](const Board &laid) {
            const QList<int> roots = copperRoots(laid, pads);
            return roots.at(onA) == roots.at(pads.size());
        };
        QVERIFY(joined(board));
        const Board spread = withTracksSpread(board, design, MM);
        QVERIFY(spread != board);
        QVERIFY(joined(spread));
    }

    // A piece is not spread where that changes one that is kept, and pieces
    // in one line that the spread does not touch stay apart; nor is one the
    // autorouter laid made one with one laid by hand.
    void theSpreadLeavesOtherTracksAsTheyAre()
    {
        Board board = boardWithPart();
        const auto track = [&board](const Point &from, const Point &to, const QString &net) {
            Track result;
            result.id = newObjectId();
            result.net = net;
            result.width = MM / 2;
            result.from = from;
            result.to = to;
            board.tracks.append(result);
            return result.id;
        };
        const QString a = QStringLiteral("A");
        const QString d = QStringLiteral("D");
        const ObjectId byHand = track(mm(-5, 0), mm(-5, 10), a);
        const ObjectId across = track(mm(-5, 10), mm(5, 10), a);
        const ObjectId down = track(mm(5, 10), mm(5, 20), a);
        track(mm(-3, 11), mm(3, 11), QStringLiteral("C"));
        const ObjectId first = track(mm(-20, 40), mm(0, 40), d);
        const ObjectId second = track(mm(0, 40), mm(20, 40), d);
        Design design = newDesign(QStringLiteral("t"));
        design.library = library();

        const Board spread = withTracksSpread(board, design, MM, {across});
        QVERIFY(!(*findById(spread.tracks, byHand) == *findById(board.tracks, byHand)));
        for (const ObjectId &id : {first, second}) {
            const Track *now = findById(spread.tracks, id);
            QVERIFY(now != nullptr);
            QCOMPARE(*now, *findById(board.tracks, id));
        }
        QCOMPARE(withTracksSpread(board, design, MM, {across, down}, {}, {byHand}), board);

        // A drag makes the two of D one, unless only one is the autorouter's.
        Board drawn = board;
        QCOMPARE(withTrackPieceMoved(drawn, library(), across, mm(0, -2), MM).tracks.size(), 5);
        for (Track &piece : drawn.tracks)
            piece.autorouted = piece.id == second;
        QCOMPARE(withTrackPieceMoved(drawn, library(), across, mm(0, -2), MM).tracks.size(), 6);
    }

    // A piece of A with a track of C 1 mm above it would have more room 2 mm
    // lower, but for a corner on the middle of pad 2, of net B, in one case
    // and a mounting hole in the other: it stays.
    void tracksAreNotSpreadOntoPadsOrHoles()
    {
        Board board = boardWithPart();
        const auto lay = [&board](const Point &from, const Point &to, const QString &net) {
            Track track;
            track.id = newObjectId();
            track.net = net;
            track.width = MM / 2;
            track.from = from;
            track.to = to;
            board.tracks.append(track);
        };
        const auto hook = [&lay](int left, int right, int y) {
            const QString a = QStringLiteral("A");
            lay(mm(left, y - 6), mm(left, y), a);
            lay(mm(left, y), mm(right, y), a);
            lay(mm(right, y), mm(right, y - 6), a);
            lay(mm(left + 2, y - 1), mm(right - 2, y - 1), QStringLiteral("C"));
        };
        Design design = newDesign(QStringLiteral("t"));
        design.library = library();
        hook(0, 5, -2);
        QCOMPARE(withTracksSpread(board, design, MM), board);

        board.tracks.clear();
        hook(0, 10, -22);
        MountingHole hole;
        hole.id = newObjectId();
        hole.at = mm(5, -19);
        hole.drill = 3 * MM;
        Board holed = board;
        holed.holes = {hole};
        QVERIFY(withTracksSpread(board, design, MM) != board);
        QCOMPARE(withTracksSpread(holed, design, MM), holed);
    }

    // Wire links without a designator are numbered on after the components
    // of the schematic with the links' prefix and the other links.
    void wireLinksAreNumberedWithTheSchematic()
    {
        Schematic schematic;
        Component part;
        part.id = ObjectId{1};
        part.designator = QStringLiteral("xx1");
        schematic.sheets = {Sheet()};
        schematic.sheets[0].components = {part};
        Board board;
        for (quint64 id : {2, 3, 4}) {
            WireLink link;
            link.id = ObjectId{id};
            board.links.append(link);
        }
        board.links[0].designator = QStringLiteral("xx2");
        const Board named = withLinkDesignators(board, schematic);
        QCOMPARE(named.links.at(0).designator, QStringLiteral("xx2"));
        QCOMPARE(named.links.at(1).designator, QStringLiteral("xx3"));
        QCOMPARE(named.links.at(2).designator, QStringLiteral("xx4"));
        QCOMPARE(linkDesignators(board), QStringList({QStringLiteral("xx2")}));
        QCOMPARE(withLinkDesignators(named, schematic), named);
    }

    // Flipped about its point, top to bottom as its pads lie level: the
    // track on pad 1, through the board, stays on it; the one on pad 2, now
    // on the bottom, goes.
    void aFlippedPartKeepsTheTracksOfItsPadsThroughTheBoard()
    {
        Board board = boardWithPart();
        Track onThrough;
        onThrough.id = newObjectId();
        onThrough.net = QStringLiteral("A");
        onThrough.side = BoardSide::Bottom;
        onThrough.from = mm(-5, 0);
        onThrough.to = mm(-5, 10);
        Track onFront;
        onFront.id = newObjectId();
        onFront.net = QStringLiteral("B");
        onFront.side = BoardSide::Top;
        onFront.from = mm(5, 10);
        onFront.to = mm(5, 0);
        board.tracks = {onThrough, onFront};
        const QSet<ObjectId> part{board.placements.at(0).id};

        const Board flipped = withPartsFlipped(board, library(), part, Point());
        QVERIFY(flipped.placements.at(0).side == BoardSide::Bottom);
        QCOMPARE(flipped.tracks.size(), 1);
        QCOMPARE(flipped.tracks.at(0).id, onThrough.id);
        QCOMPARE(flipped.tracks.at(0).from, mm(-5, 0));
        QCOMPARE(flipped.tracks.at(0).to, mm(-5, 10));
    }

    // On the part's pads 1 (-5, 0, through) and 2 (5, 0, top only), 2 mm
    // across: what joins nothing is a stub, what goes on to copper is not.
    void stubsAreTheTracksThatJoinNothing()
    {
        Board board = boardWithPart();
        const auto at = [](double x, double y) { return Point{mmToNm(x), mmToNm(y)}; };
        const auto track = [&board](BoardSide side, const Point &from, const Point &to) {
            Track result;
            result.id = newObjectId();
            result.side = side;
            result.width = MM / 5;
            result.from = from;
            result.to = to;
            board.tracks.append(result);
            return result.id;
        };
        // Pad to pad on the top.
        const ObjectId through = track(BoardSide::Top, mm(-5, 0), mm(5, 0));
        // Off pad 2 to nowhere, in two pieces.
        const ObjectId dangling = track(BoardSide::Top, mm(5, 0), mm(5, -8));
        const ObjectId hanging = track(BoardSide::Top, mm(5, -8), mm(9, -8));
        // Off pad 2 just over its edge.
        const ObjectId nearPad = track(BoardSide::Top, mm(5, 0), at(5, 1.3));
        // On the bottom: a piece wholly on pad 1 going on to a via, and a
        // piece wholly on pad 1 alone.
        const ObjectId corner = track(BoardSide::Bottom, mm(-5, 0), at(-5, 0.8));
        const ObjectId out = track(BoardSide::Bottom, at(-5, 0.8), mm(-5, 10));
        const ObjectId onPad = track(BoardSide::Bottom, at(-5.6, -0.5), at(-5.7, -0.6));
        Via via;
        via.id = newObjectId();
        via.at = mm(-5, 10);
        via.size = MM;
        board.vias.append(via);

        QCOMPARE(trackStubs(board, library()),
                 (QSet<ObjectId>{dangling, hanging, nearPad, onPad}));
        QCOMPARE(stubsOnPads(board, library(), 0), QSet<ObjectId>{onPad});
        QCOMPARE(stubsOnPads(board, library(), 0.5), (QSet<ObjectId>{onPad, nearPad}));
        Q_UNUSED(out);

        // All the tracks under a point, those of the side asked first.
        QCOMPARE(tracksAt(board, QPointF(-5, 0), 0, BoardSide::Bottom),
                 (QList<ObjectId>{corner, through}));
    }

    // The end of a track and a via in the fill of an area of their net are
    // joined: no stub, not trimmed. In that of another net they are loose.
    void endsInAFillAreJoined()
    {
        Board board = boardWithPart();
        Track track;
        track.id = newObjectId();
        track.side = BoardSide::Top;
        track.net = QStringLiteral("A");
        track.width = MM / 5;
        track.from = mm(-5, 0);
        track.to = mm(-5, 20);
        board.tracks = {track};
        // Down to the bottom by a via, into a fill there.
        Track toVia = track;
        toVia.id = newObjectId();
        toVia.to = mm(-20, 0);
        board.tracks.append(toVia);
        Via via;
        via.id = newObjectId();
        via.at = mm(-20, 0);
        via.net = QStringLiteral("A");
        via.size = MM;
        board.vias = {via};
        const QSet<ObjectId> ids{track.id, toVia.id, via.id};
        for (const QString &net : {QStringLiteral("A"), QStringLiteral("B")}) {
            const auto fill = [&net](BoardSide side, const QRectF &rect) {
                ZoneFill result;
                result.side = side;
                result.net = net;
                result.pieces = {FillPiece{QPolygonF(rect), {}}};
                return result;
            };
            const QList<ZoneFill> fills{fill(BoardSide::Top, QRectF(-10, 15, 10, 10)),
                                        fill(BoardSide::Bottom, QRectF(-25, -5, 10, 10))};
            const Board trimmed = withLooseEndsTrimmed(board, library(), ids, fills);
            if (net == QStringLiteral("A")) {
                QVERIFY(trackStubs(board, library(), fills).isEmpty());
                QCOMPARE(trimmed, board);
            } else {
                QCOMPARE(trackStubs(board, library(), fills), QSet<ObjectId>{track.id});
                QVERIFY(trimmed.tracks.isEmpty());
                QVERIFY(trimmed.vias.isEmpty());
            }
        }
    }

    // Loose ends cut back to a fork, or gone; a via with copper on one side
    // goes, and then what hung on it.
    void looseEndsAreTrimmed()
    {
        Board board = boardWithPart();
        const auto track = [&board](BoardSide side, const Point &from, const Point &to) {
            Track result;
            result.id = newObjectId();
            result.side = side;
            result.width = MM / 5;
            result.from = from;
            result.to = to;
            board.tracks.append(result);
            return result.id;
        };
        // Pad 1 to pad 2 down and across; a piece running on past the
        // corner, beyond where the one from pad 2 joins its middle.
        const ObjectId down = track(BoardSide::Top, mm(-5, 0), mm(-5, 6));
        const ObjectId across = track(BoardSide::Top, mm(-5, 4), mm(5, 4));
        const ObjectId up = track(BoardSide::Top, mm(5, 4), mm(5, 0));
        // A via with a track on the bottom only, the track from pad 1.
        const ObjectId toVia = track(BoardSide::Bottom, mm(-5, 0), mm(-12, 0));
        Via via;
        via.id = newObjectId();
        via.at = mm(-12, 0);
        via.size = MM;
        board.vias.append(via);
        // Not to be touched: a loose piece not among those given.
        const ObjectId kept = track(BoardSide::Top, mm(20, 0), mm(25, 0));

        const Board trimmed =
            withLooseEndsTrimmed(board, library(), {down, across, up, toVia, via.id});
        QVERIFY(trimmed.vias.isEmpty());
        QList<ObjectId> left;
        for (const Track &piece : trimmed.tracks)
            left.append(piece.id);
        QCOMPARE(left, (QList<ObjectId>{down, across, up, kept}));
        // Cut back to where the piece across joins it.
        QCOMPARE(trimmed.tracks.at(0).from, mm(-5, 0));
        QCOMPARE(trimmed.tracks.at(0).to, mm(-5, 4));
        QCOMPARE(trimmed.tracks.at(1).from, mm(-5, 4));
    }

    void wireLinksAreFoundByTheirWire()
    {
        Board board;
        WireLink link;
        link.id = newObjectId();
        link.from = mm(0, 0);
        link.to = mm(10, 0);
        link.size = 2 * MM;
        board.links.append(link);
        QCOMPARE(linkWireAt(board, QPointF(5, 0.2), 0), link.id);
        QVERIFY(linkWireAt(board, QPointF(5, 1), 0.2).isNull());
        QVERIFY(linkAt(board, QPointF(5, 0), 0).isNull());
    }

    // A via dragged takes its tracks along on both sides, and stops where the
    // rules hold it.
    void viasAreDraggedWithTheirTracks()
    {
        const auto track = [](const Point &from, const Point &to, BoardSide side) {
            Track result;
            result.id = newObjectId();
            result.net = QStringLiteral("B");
            result.width = MM / 2;
            result.side = side;
            result.from = from;
            result.to = to;
            return result;
        };
        const auto endsAt = [](const Board &board, BoardSide side, const Point &at) {
            return int(
                std::count_if(board.tracks.cbegin(), board.tracks.cend(), [&](const Track &t) {
                    return t.side == side && (t.from == at || t.to == at);
                }));
        };
        Via via;
        via.id = newObjectId();
        via.net = QStringLiteral("B");
        via.at = mm(20, 0);
        via.size = MM;
        via.drill = MM / 2;
        const Track top = track(mm(5, 0), mm(20, 0), BoardSide::Top);
        const Track bottom = track(mm(20, 0), mm(20, 10), BoardSide::Bottom);
        Design design = newDesign(QStringLiteral("t"));
        design.library = library();
        design.board = boardWithPart();
        design.board.vias = {via};
        design.board.tracks = {top, bottom};
        TrackHold held = TrackHold::Short;
        const Board moved = withViaMovedClear(design, via.id, mm(22, 3), MM, &held);
        QVERIFY(held == TrackHold::None);
        QCOMPARE(moved.vias.first().at, mm(22, 3));
        QCOMPARE(endsAt(moved, BoardSide::Top, mm(22, 3)), 1);
        QCOMPARE(endsAt(moved, BoardSide::Top, mm(5, 0)), 1);
        QCOMPARE(endsAt(moved, BoardSide::Bottom, mm(22, 3)), 1);
        QCOMPARE(endsAt(moved, BoardSide::Bottom, mm(20, 10)), 1);

        // A track going through it is led through it still.
        design.board.tracks = {track(mm(5, 0), mm(30, 0), BoardSide::Top), bottom};
        const Board through = withViaMovedClear(design, via.id, mm(20, -3), MM, &held);
        QVERIFY(held == TrackHold::None);
        QCOMPARE(endsAt(through, BoardSide::Top, mm(20, -3)), 2);
        QCOMPARE(endsAt(through, BoardSide::Top, mm(30, 0)), 1);

        // A branch on the middle of its track is led on to it.
        design.board.tracks = {track(mm(20, 0), mm(40, 0), BoardSide::Top),
                               track(mm(21, 10), mm(21, 0), BoardSide::Top)};
        const Board branched = withViaMovedClear(design, via.id, mm(20, 2), MM, &held);
        QCOMPARE(branched.vias.first().at, mm(20, 2));
        QVERIFY(std::all_of(branched.tracks.cbegin(), branched.tracks.cend(), [&](const Track &t) {
            return joinedCopper(branched, design.library, via.id).contains(t.id);
        }));

        // It stops short of a track of another net it would stand on, and
        // stands past it where there is room.
        Track foreign = track(mm(15, 5), mm(40, 5), BoardSide::Top);
        foreign.net = QStringLiteral("C");
        design.board.tracks = {bottom, foreign};
        const Board stopped = withViaMovedClear(design, via.id, mm(20, 5), MM, &held);
        QVERIFY(held == TrackHold::Short);
        QCOMPARE(stopped.vias.first().at.x, 20 * MM);
        QVERIFY(stopped.vias.first().at.y > 0 && stopped.vias.first().at.y < 5 * MM);
        const Board past = withViaMovedClear(design, via.id, mm(20, 8), MM, &held);
        QVERIFY(held == TrackHold::None);
        QCOMPARE(past.vias.first().at, mm(20, 8));

        // Pad 2 at (5, 0) is an SMD one of its own net, 2 mm wide.
        design.board.tracks = {top};
        const Board beside = withViaMovedClear(design, via.id, mm(5, 0), MM, &held);
        QVERIFY(held == TrackHold::SmdPad);
        QVERIFY(beside.vias.first().at.x > 6 * MM);
        QVERIFY(beside.vias.first().at.x < 9 * MM);

        // Its hole keeps off that of another via of its net.
        Via other = via;
        other.id = newObjectId();
        other.at = mm(23, 0);
        design.board.tracks = {};
        design.board.vias = {via, other};
        const Board apart = withViaMovedClear(design, via.id, mm(23, 0), MM, &held);
        QVERIFY(held == TrackHold::Hole);
        QCOMPARE(apart.vias.first().at, mm(22, 0));

        // On the middle of a pad it alone joins, it stays.
        via.at = mm(5, 0);
        design.board.vias = {via};
        design.board.tracks = {track(mm(5, 0), mm(5, 10), BoardSide::Bottom)};
        const Board kept = withViaMovedClear(design, via.id, mm(9, 0), MM, &held);
        QVERIFY(held == TrackHold::Blocked);
        QVERIFY(kept == design.board || kept.vias.first().at.x < 7 * MM);
    }

    void tracksTakeTheClassOfTheirNet()
    {
        Design design = newDesign(QStringLiteral("t"));
        const NetClass *netClass = trackClass(design, QString());
        QVERIFY(netClass != nullptr);
        QCOMPARE(netClass->name, design.project.defaultClass);
        // A net the schematic lacks takes the default class too.
        QCOMPARE(trackClass(design, QStringLiteral("nowhere"))->name, design.project.defaultClass);
    }
};

QTEST_APPLESS_MAIN(TestTrackEdit)
#include "test_trackedit.moc"
