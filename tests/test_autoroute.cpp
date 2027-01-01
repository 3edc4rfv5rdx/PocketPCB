#include "autoroute.h"

#include "boardcopper.h"
#include "coppershape.h"
#include "drc.h"
#include "outline.h"
#include "paint.h"
#include "ratsnest.h"
#include "trackedit.h"

#include <QtTest>

#include <algorithm>

using namespace ppcb;

namespace {

Point mm(double x, double y)
{
    return Point{mmToNm(x), mmToNm(y)};
}

// A footprint "fp" with pads "1" at (-2.54, 0) and "2" at (2.54, 0) mm,
// 1.6 mm round, through the board.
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
    return result;
}

Placement placement(const Point &at, const QString &net1, const QString &net2)
{
    Placement result;
    result.id = newObjectId();
    result.footprint = QStringLiteral("fp");
    result.at = at;
    result.padNets = {{QStringLiteral("1"), net1}, {QStringLiteral("2"), net2}};
    return result;
}

// A board 40 by 30 mm with two parts on a row: pad 1 of the left one at
// (7.62, 15.24) joined by net A to pad 1 of the right one at (27.94, 15.24);
// pad 2 of the left one, on net X, lies between them.
Design twoParts()
{
    Design design = newDesign(QStringLiteral("t"));
    design.library = library();
    design.board.outline = rectangleOutline(Point(), mmToNm(40), mmToNm(30));
    design.board.placements = {placement(mm(10.16, 15.24), QStringLiteral("A"), QStringLiteral("X")),
                               placement(mm(30.48, 15.24), QStringLiteral("A"), QStringLiteral("Y"))};
    return design;
}

Track wall(BoardSide side)
{
    Track track;
    track.id = newObjectId();
    track.side = side;
    track.net = QStringLiteral("W");
    track.width = mmToNm(0.5);
    track.from = mm(20, 0);
    track.to = mm(20, 30);
    return track;
}

// The tracks of 'board' not in 'before'.
QList<Track> newTracks(const Board &before, const Board &board)
{
    QList<Track> tracks;
    for (const Track &track : board.tracks) {
        if (findById(before.tracks, track.id) == nullptr)
            tracks.append(track);
    }
    return tracks;
}

// A ring of tracks of net B the autorouter laid on 'side' round the pad of
// twoParts() at 'x' of its row, shutting it in: 'reach' to the left and to
// the right of it.
QList<Track> ringOfB(BoardSide side, double x, double reach = 1.62)
{
    const QList<Point> ring = {mm(x - reach, 13.64), mm(x + reach, 13.64),
                               mm(x + reach, 16.84), mm(x - reach, 16.84)};
    QList<Track> tracks;
    for (int i = 0; i < ring.size(); ++i) {
        Track piece;
        piece.id = newObjectId();
        piece.side = side;
        piece.net = QStringLiteral("B");
        piece.width = mmToNm(0.25);
        piece.from = ring.at(i);
        piece.to = ring.at((i + 1) % ring.size());
        piece.autorouted = true;
        tracks.append(piece);
    }
    return tracks;
}

// The board of twoParts() with copper on the top only, a wall of net W laid
// by hand across it (wall()), and pad 1 of net A shut in by a ring of
// tracks of net B the autorouter laid.
Design shutInByARing()
{
    Design design = twoParts();
    design.board.copper = CopperSides::Top;
    design.board.tracks = {wall(BoardSide::Top)};
    design.board.tracks.append(ringOfB(BoardSide::Top, 7.62));
    return design;
}

// Every end of the new tracks of 'board' lies on copper of its net: a pad,
// the pad of a wire link, a via or another track.
bool newTracksJoined(const Board &before, const Board &board, const Library &library)
{
    const QList<NetPad> pads = netPads(board, library);
    for (const Track &track : newTracks(before, board)) {
        for (const Point &end : {track.from, track.to}) {
            const QPointF at = toMm(end);
            bool joined = false;
            for (const NetPad &pad : pads) {
                joined = joined
                         || (pad.net == track.net
                             && QLineF(toMm(pad.at), at).length()
                                    <= nmToMm(std::max(pad.sizeX, pad.sizeY)) / 2);
            }
            for (const Via &via : board.vias)
                joined = joined || (via.net == track.net && via.at == end);
            for (const Track &other : board.tracks) {
                joined = joined
                         || (other.id != track.id && other.net == track.net
                             && QLineF(nearestOnPiece(toMm(other.from), toMm(other.to), at), at)
                                    .length()
                                    <= nmToMm(other.width) / 2);
            }
            if (!joined)
                return false;
        }
    }
    return true;
}

// What DRC finds wrong with the gaps of a track of 'board' laid on the board
// of 'design': empty when every one keeps its clearance.
QString newTrackTooNear(const Design &design, const Board &board)
{
    Design after = design;
    after.board = board;
    for (const DrcProblem &problem : drcProblems(after)) {
        if (problem.kind != DrcKind::Short && problem.kind != DrcKind::Clearance)
            continue;
        for (const DrcItem &item : problem.items) {
            if (item.kind == DrcItem::Kind::Track
                && findById(design.board.tracks, item.id) == nullptr)
                return QStringLiteral("gap %1 of %2 mm at %3, %4")
                    .arg(nmToMm(problem.actual))
                    .arg(nmToMm(problem.required))
                    .arg(nmToMm(problem.at.x))
                    .arg(nmToMm(problem.at.y));
        }
    }
    return QString();
}

} // namespace

class TestAutoroute : public QObject
{
    Q_OBJECT

private slots:
    // Pad 1 of the left part and of the right one are a group of pins of
    // the power class; a third pad of A, nearer the right part, joins the
    // left one by a thin track laid by hand. The group's connection is laid
    // in its class, from the left pad itself: not from the third pad, which
    // only the thin track joins.
    void aGroupOfPinsIsLaidInItsClassFromItsOwnCopper()
    {
        Design design = newDesign(QStringLiteral("t"));
        design.library = library();
        design.board.outline = rectangleOutline(Point(), mmToNm(60), mmToNm(30));
        design.board.placements = {
            placement(mm(10.16, 15.24), QStringLiteral("A"), QStringLiteral("X")),
            placement(mm(40.64, 15.24), QStringLiteral("A"), QStringLiteral("Y")),
            placement(mm(20.32, 22.86), QStringLiteral("A"), QStringLiteral("Z"))};
        for (Placement &placement : design.board.placements)
            placement.component = newObjectId();
        const Point third = mm(17.78, 22.86);
        Track thin;
        thin.id = newObjectId();
        thin.side = BoardSide::Bottom;
        thin.net = QStringLiteral("A");
        thin.width = mmToNm(0.5);
        thin.from = mm(7.62, 15.24);
        thin.to = third;
        design.board.tracks = {thin};
        const QString power = design.project.powerClass;
        design.project.pinGroups = {
            PinGroup{power,
                     {PinRef{design.board.placements.at(0).component, QStringLiteral("1")},
                      PinRef{design.board.placements.at(1).component, QStringLiteral("1")}}}};
        const NetClass *powerClass = nullptr;
        for (const NetClass &netClass : design.project.netClasses) {
            if (netClass.name == power)
                powerClass = &netClass;
        }
        QVERIFY(powerClass != nullptr);
        const AutorouteResult result = autorouted(design, {QStringLiteral("A")});
        QCOMPARE(result.unrouted, 0);
        const QList<Track> laid = newTracks(design.board, result.board);
        QVERIFY(!laid.isEmpty());
        for (const Track &track : laid) {
            QCOMPARE(track.width, powerClass->trackWidth);
            QVERIFY(track.from != third && track.to != third);
        }
    }

    void aConnectionIsLaidOnOneSideAroundAPad()
    {
        const Design design = twoParts();
        const AutorouteResult result = autorouted(design);
        QCOMPARE(result.total, 1);
        QCOMPARE(result.routed, 1);
        QCOMPARE(result.unrouted, 0);
        QCOMPARE(result.vias, 0);
        QVERIFY(!result.stopped);
        QVERIFY(ratsnest(result.board, design.library).isEmpty());
        QVERIFY(result.board.vias.isEmpty());

        // Clear of pad 2 of the left part, of net X, by the clearance.
        const QPointF pad(12.7, 15.24);
        const double clearance = nmToMm(design.project.rules.clearance);
        for (const Track &track : newTracks(design.board, result.board)) {
            QCOMPARE(track.net, QStringLiteral("A"));
            QVERIFY(track.autorouted);
            const double apart =
                QLineF(nearestOnPiece(toMm(track.from), toMm(track.to), pad), pad).length();
            QVERIFY(apart >= 0.8 + nmToMm(track.width) / 2 + clearance - 1e-6);
        }
    }

    void aTrackKeepsAwayFromAnotherNetWhenThereIsRoom()
    {
        // Pad 2 of the left part and pad 1 of the right one on net A, at
        // (12.7, 15.24) and (27.94, 15.24); a track of net W runs along
        // above the straight way, 1.27 mm off it.
        Design design = twoParts();
        design.board.placements[0].padNets = {{QStringLiteral("1"), QStringLiteral("X")},
                                              {QStringLiteral("2"), QStringLiteral("A")}};
        Track near = wall(BoardSide::Top);
        near.width = mmToNm(0.25);
        near.from = mm(15, 13.97);
        near.to = mm(25, 13.97);
        design.board.tracks = {near};
        design.board.copper = CopperSides::Top;
        const AutorouteResult result = autorouted(design);
        QCOMPARE(result.unrouted, 0);
        // It goes round below, not straight along the other track.
        bool below = false;
        for (const Track &track : newTracks(design.board, result.board))
            below = below || track.from.y > mm(0, 15.24).y || track.to.y > mm(0, 15.24).y;
        QVERIFY(below);
    }

    // The way of A along y = 15.24 passes the round ends of two tracks of W
    // 0.74 mm above and below it, half way between two nodes of the grid
    // (17.78 and 18.415): at the nodes it is 0.805 mm off them, enough, but
    // between them only 0.74, where the clearance asks 0.8.
    void aTrackKeepsItsClearanceBetweenTheNodes()
    {
        Design design = newDesign(QStringLiteral("t"));
        design.library = library();
        design.board.outline = rectangleOutline(Point(), mmToNm(40), mmToNm(30));
        const QString a = QStringLiteral("A");
        design.board.placements = {placement(mm(5.08, 15.24), QString(), a),
                                   placement(mm(30.48, 15.24), a, QString())};
        Track above = wall(BoardSide::Top);
        above.from = mm(18.0975, 15.98);
        above.to = mm(18.0975, 17);
        Track below = wall(BoardSide::Top);
        below.from = mm(18.0975, 14.5);
        below.to = mm(18.0975, 13.5);
        Track aboveBottom = above;
        aboveBottom.id = newObjectId();
        aboveBottom.side = BoardSide::Bottom;
        Track belowBottom = below;
        belowBottom.id = newObjectId();
        belowBottom.side = BoardSide::Bottom;
        design.board.tracks = {above, below, aboveBottom, belowBottom};
        const AutorouteResult result = autorouted(design);
        QCOMPARE(result.unrouted, 0);
        const QString near = newTrackTooNear(design, result.board);
        QVERIFY2(near.isEmpty(), qPrintable(near));
    }

    // Pad 1 of the left part has tracks of W 0.35 mm over it on both sides;
    // a track 2 mm wide, wider than the pad, would come within 0.15 mm of
    // them at its middle: it starts there narrower.
    void aTrackWiderThanItsPadKeepsItsClearanceThere()
    {
        Design design = twoParts();
        for (NetClass &netClass : design.project.netClasses)
            netClass.trackWidth = mmToNm(2);
        design.project.rules.trackWidths = {mmToNm(0.5), mmToNm(2)};
        design.project.powerClass = design.project.defaultClass;
        Track above = wall(BoardSide::Top);
        above.from = mm(6, 13.84);
        above.to = mm(9.2, 13.84);
        Track aboveBottom = above;
        aboveBottom.id = newObjectId();
        aboveBottom.side = BoardSide::Bottom;
        design.board.tracks = {above, aboveBottom};
        const AutorouteResult result = autorouted(design);
        QCOMPARE(result.unrouted, 0);
        const QString near = newTrackTooNear(design, result.board);
        QVERIFY2(near.isEmpty(), qPrintable(near));
    }

    // A wall of W on the bottom and another on the top 4 mm before it. A via
    // of 1 mm has room between them, but not a track 3 mm wide on either
    // side of it: the connection is left, not laid too near.
    void aTrackWiderThanItsViaNeedsItsOwnRoomThere()
    {
        Design design = twoParts();
        for (NetClass &netClass : design.project.netClasses) {
            netClass.trackWidth = mmToNm(3);
            netClass.viaSize = mmToNm(1);
            netClass.viaDrill = mmToNm(0.5);
        }
        design.project.rules.trackWidths = {mmToNm(3)};
        Track top = wall(BoardSide::Top);
        top.from.x = top.to.x = mm(16, 0).x;
        design.board.tracks = {top, wall(BoardSide::Bottom)};
        const AutorouteResult result = autorouted(design);
        QCOMPARE(result.unrouted, 1);
        QCOMPARE(result.board, design.board);
    }

    void aConnectionGoesOnFromATrackInsteadOfBesideIt()
    {
        // A third pad of net A below between the two: its connection goes
        // on from the copper laid, no piece over another.
        Design design = twoParts();
        design.board.placements.append(
            placement(mm(20.32, 25.4), QStringLiteral("A"), QStringLiteral("Z")));
        const AutorouteResult result = autorouted(design);
        QCOMPARE(result.unrouted, 0);
        const QList<Track> laid = newTracks(design.board, result.board);
        for (int i = 0; i < laid.size(); ++i) {
            for (int j = i + 1; j < laid.size(); ++j) {
                const Track &a = laid.at(i);
                const Track &b = laid.at(j);
                if (a.side != b.side)
                    continue;
                // On one line and sharing more than a point.
                const QLineF one(toMm(a.from), toMm(a.to));
                const QLineF other(toMm(b.from), toMm(b.to));
                const bool inLine =
                    QLineF(one.p1(), other.p1()).length() + QLineF(one.p2(), other.p1()).length()
                            - one.length()
                        < 1e-6;
                const bool inLine2 =
                    QLineF(one.p1(), other.p2()).length() + QLineF(one.p2(), other.p2()).length()
                            - one.length()
                        < 1e-6;
                QVERIFY2(!(inLine && inLine2), "a piece lies over another");
            }
        }
    }

    void aWallOnTheTopIsPassedBelowWithoutVias()
    {
        Design design = twoParts();
        design.board.tracks = {wall(BoardSide::Top)};
        const AutorouteResult result = autorouted(design);
        QCOMPARE(result.unrouted, 0);
        QVERIFY(result.board.vias.isEmpty());
        for (const Track &track : newTracks(design.board, result.board))
            QVERIFY(track.side == BoardSide::Bottom);
    }

    // Walls on both sides, with no copper on the bottom to the left of them
    // nor on the top to the right: a link leaps them and the way changes
    // sides at its pad, with no via drilled into that.
    void aWayChangesSidesAtThePadOfALink()
    {
        Design design = twoParts();
        design.board.tracks = {wall(BoardSide::Top), wall(BoardSide::Bottom)};
        Zone left;
        left.id = newObjectId();
        left.kind = ZoneKind::KeepOut;
        left.sides = CopperSides::Bottom;
        left.points = {mm(-1, -1), mm(16, -1), mm(16, 31), mm(-1, 31)};
        Zone right = left;
        right.id = newObjectId();
        right.sides = CopperSides::Top;
        right.points = {mm(24, -1), mm(41, -1), mm(41, 31), mm(24, 31)};
        design.board.zones = {left, right};
        const AutorouteResult result = autorouted(design, {}, {}, WireLinks::Any);
        QCOMPARE(result.unrouted, 0);
        QCOMPARE(result.links, 1);
        QCOMPARE(result.vias, 0);
        QVERIFY(ratsnest(result.board, design.library).isEmpty());
        const QList<DrillHole> holes =
            drillHoles(result.board, design.library, design.project.rules);
        for (int i = 0; i < holes.size(); ++i) {
            for (int j = 0; j < i; ++j)
                QVERIFY(!holesMeet(holes.at(i), holes.at(j)));
        }
    }

    // After two runs what counts is on the last board and was not on the
    // first: not a via the first run laid and the second took up.
    void whatTwoRunsLaidIsCountedOnce()
    {
        const auto via = [](double x) {
            Via result;
            result.id = newObjectId();
            result.at = mm(x, 5);
            return result;
        };
        const auto narrow = [](double x) {
            Track result = wall(BoardSide::Top);
            result.necked = true;
            result.from = mm(x, 10);
            result.to = mm(x, 12);
            return result;
        };
        Board first;
        first.vias = {via(1)};
        first.tracks = {narrow(1)};
        Board middle = first;
        middle.vias.append(via(5));
        middle.tracks.append(narrow(5));
        AutorouteResult result;
        result.board = first;
        result.board.vias.append(via(9));
        result.board.tracks.append(narrow(9));
        WireLink link;
        link.id = newObjectId();
        result.board.links = {link};
        // As the first run counted.
        AutorouteResult one;
        one.board = middle;
        countLaid(one, first);
        QCOMPARE(one.vias, 1);
        QCOMPARE(one.links, 0);
        QCOMPARE(one.narrowPlaces, 1);
        countLaid(result, first);
        QCOMPARE(result.vias, 1);
        QCOMPARE(result.links, 1);
        QCOMPARE(result.narrowPlaces, 1);
    }

    // A hole of 2.2 mm is drilled with 3.0 of the LUT's drills: a link lands
    // as far from it as that asks, not from the hole as drawn.
    void aLinkKeepsOffAHoleAsItIsDrilled()
    {
        Design design = twoParts();
        design.project.rules = lutRules();
        design.project.netClasses.clear();
        MountingHole hole;
        hole.id = newObjectId();
        hole.at = mm(24.765, 15.24);
        hole.drill = mmToNm(2.2);
        QCOMPARE(holeExtent(hole, design.project.rules), mmToNm(3));
        MountingHole ringed = hole;
        ringed.ring = mmToNm(1);
        QCOMPARE(holeExtent(ringed, design.project.rules), holeOuterDiameter(ringed));
        design.board.holes = {hole};
        design.board.copper = CopperSides::Top;
        design.board.tracks = {wall(BoardSide::Top)};
        const AutorouteResult result = autorouted(design);
        QCOMPARE(result.unrouted, 0);
        QCOMPARE(result.links, 1);
        for (const WireLink &link : result.board.links) {
            for (const Point &end : {link.from, link.to})
                QVERIFY(QLineF(toMm(end), toMm(hole.at)).length() + 1e-6
                        >= 1.5 + nmToMm(link.size) / 2 + nmToMm(design.project.rules.clearance));
        }
    }

    // A link between two pads of G that an area of G joins too is taken away,
    // and nothing is laid for it.
    void aLinkInAnAreaOfItsNetIsTakenAway()
    {
        Design design = newDesign(QStringLiteral("t"));
        design.library = library();
        design.board.outline = rectangleOutline(Point(), mmToNm(40), mmToNm(30));
        design.board.copper = CopperSides::Bottom;
        const QString g = QStringLiteral("G");
        design.board.placements = {placement(mm(7.62, 15.24), g, QString()),
                                   placement(mm(33.02, 15.24), QString(), g)};
        WireLink link;
        link.id = newObjectId();
        link.net = g;
        link.from = mm(5.08, 20.32);
        link.to = mm(35.56, 20.32);
        link.drill = design.project.rules.linkDrill;
        link.size = design.project.rules.linkSize;
        design.board.links = {link};
        Track left = wall(BoardSide::Bottom);
        left.net = g;
        left.from = mm(5.08, 15.24);
        left.to = link.from;
        Track right = left;
        right.id = newObjectId();
        right.from = mm(35.56, 15.24);
        right.to = link.to;
        design.board.tracks = {left, right};
        Zone zone;
        zone.id = newObjectId();
        zone.sides = CopperSides::Bottom;
        zone.net = g;
        zone.clearance = design.project.rules.clearance;
        zone.points = {mm(2, 2), mm(38, 2), mm(38, 28), mm(2, 28)};
        design.board.zones.append(zone);
        const std::optional<Board> board = withLinksAsTracks(design, {link.id});
        QVERIFY(board.has_value());
        QVERIFY(board->links.isEmpty());
        QCOMPARE(board->tracks, design.board.tracks);

        // With no area, and the copper between them shut off by a wall, the
        // link stays.
        design.board.zones.clear();
        design.board.tracks.append(wall(BoardSide::Bottom));
        QVERIFY(!withLinksAsTracks(design, {link.id}).has_value());
    }

    void aWallOnBothSidesIsNotCrossed()
    {
        Design design = twoParts();
        design.board.tracks = {wall(BoardSide::Top), wall(BoardSide::Bottom)};
        const AutorouteResult result = autorouted(design);
        QCOMPARE(result.routed, 0);
        QCOMPARE(result.unrouted, 1);
        QCOMPARE(result.unroutedNets, QSet<QString>{QStringLiteral("A")});
        QCOMPARE(result.board.tracks.size(), 2);
        QCOMPARE(result.links, 0);

        // Asked for links on any board, one leaps both walls, its pads clear
        // of them on both sides.
        const AutorouteResult across =
            autorouted(design, result.unroutedNets, {}, WireLinks::Any);
        QCOMPARE(across.unrouted, 0);
        QVERIFY(across.unroutedNets.isEmpty());
        QCOMPARE(across.links, 1);
        const WireLink &over = across.board.links.first();
        QVERIFY((over.from.x < mmToNm(20)) != (over.to.x < mmToNm(20)));
        QVERIFY(ratsnest(across.board, design.library).isEmpty());

        // On the only side of a board of one, a wire link leaps it.
        design.board.copper = CopperSides::Top;
        design.board.tracks = {wall(BoardSide::Top)};
        const AutorouteResult leapt = autorouted(design);
        QCOMPARE(leapt.unrouted, 0);
        QCOMPARE(leapt.links, 1);
        const WireLink &link = leapt.board.links.first();
        QVERIFY(link.autorouted);
        QCOMPARE(link.designator, QStringLiteral("xx1"));
        QCOMPARE(link.net, QStringLiteral("A"));
        QVERIFY(link.from.y == link.to.y || link.from.x == link.to.x);
        const Coord length = std::max(std::llabs(link.to.x - link.from.x),
                                      std::llabs(link.to.y - link.from.y));
        QCOMPARE(length % mmToNm(2.54), 0);
        QVERIFY(length >= mmToNm(5.08) && length <= mmToNm(30.48));
        // Its ends on either side of the wall, outside the parts; its wire
        // clear of every pad.
        QVERIFY((link.from.x < mmToNm(20)) != (link.to.x < mmToNm(20)));
        const QLineF wireLine(toMm(link.from), toMm(link.to));
        for (const Placement &placement : leapt.board.placements) {
            const QRectF body = placementRect(placement, design.library);
            QVERIFY(!body.contains(wireLine.p1()) && !body.contains(wireLine.p2()));
            for (const NetPad &pad : netPads(leapt.board, design.library)) {
                if (pad.at == link.from || pad.at == link.to)
                    continue;
                const QPointF at = toMm(pad.at);
                QVERIFY(QLineF(nearestOnPiece(wireLine.p1(), wireLine.p2(), at), at).length()
                        >= 0.8 + nmToMm(WIRE_LINK_WIRE) / 2);
            }
        }
        QVERIFY(ratsnest(leapt.board, design.library).isEmpty());
        // Asked for no links, it does not leap.
        const AutorouteResult kept = autorouted(design, {}, {}, WireLinks::None);
        QCOMPARE(kept.links, 0);
        QCOMPARE(kept.unrouted, 1);
    }

    // A track that would go far round a wall is laid as a wire link across
    // it; one going round a little stays a track. The board is 70 mm tall,
    // the wall open at the bottom.
    void aWireLinkInPlaceOfAFarWayRound()
    {
        Design design = twoParts();
        design.board.copper = CopperSides::Top;
        design.board.outline = rectangleOutline(Point(), mmToNm(40), mmToNm(70));
        Track far = wall(BoardSide::Top);
        far.to = mm(20, 60);
        design.board.tracks = {far};
        const AutorouteResult leapt = autorouted(design);
        QCOMPARE(leapt.unrouted, 0);
        QCOMPARE(leapt.links, 1);

        Track near = wall(BoardSide::Top);
        near.to = mm(20, 20);
        design.board.tracks = {near};
        const AutorouteResult round = autorouted(design);
        QCOMPARE(round.unrouted, 0);
        QCOMPARE(round.links, 0);
    }

    // A way round a wall of about 20 mm more is a track on the board grid
    // of 1.27 and of 0.635 alike: a link is as dear in millimetres on both.
    void aWayRoundCostsTheSameOnAFinerGrid()
    {
        Design design = twoParts();
        design.board.copper = CopperSides::Top;
        Track wall24 = wall(BoardSide::Top);
        wall24.to = mm(20, 24);
        design.board.tracks = {wall24};
        for (const double step : {1.27, 0.635}) {
            design.project.boardGridStep = mmToNm(step);
            const AutorouteResult result = autorouted(design);
            QCOMPARE(result.unrouted, 0);
            QCOMPARE(result.links, 0);
        }
    }

    // On a very fine grid of the board, down to the finest a file can hold,
    // the grid of the tracks stays bounded, and the connection is laid.
    void aVeryFineGridIsNoTrouble()
    {
        Design design = twoParts();
        for (const Coord step : {mmToNm(0.01), Coord(1)}) {
            design.project.boardGridStep = step;
            const AutorouteResult result = autorouted(design);
            QCOMPARE(result.unrouted, 0);
            QVERIFY(newTracksJoined(design.board, result.board, design.library));
            QCOMPARE(newTrackTooNear(design, result.board), QString());
        }
    }

    // A bare link keeps from under a part when a short way round finds one
    // clear of it: a part with pads 6 mm apart stands across the wall on
    // the straight way.
    void aWireLinkKeepsFromUnderAPart()
    {
        Design design = twoParts();
        design.board.copper = CopperSides::Top;
        design.board.tracks = {wall(BoardSide::Top)};
        Footprint upright;
        Pad pad;
        pad.number = QStringLiteral("1");
        pad.at = mm(0, -3);
        pad.sizeX = pad.sizeY = mmToNm(1.6);
        pad.hole = mmToNm(0.8);
        upright.pads.append(pad);
        pad.number = QStringLiteral("2");
        pad.at = mm(0, 3);
        upright.pads.append(pad);
        design.library.footprints.insert(QStringLiteral("upright"), upright);
        Placement raised;
        raised.id = newObjectId();
        raised.footprint = QStringLiteral("upright");
        raised.at = mm(20, 15.24);
        design.board.placements.append(raised);
        const AutorouteResult result = autorouted(design);
        QCOMPARE(result.unrouted, 0);
        QCOMPARE(result.links, 1);
        const WireLink &link = result.board.links.first();
        const QRectF body = placementRect(raised, design.library);
        const double half = nmToMm(WIRE_LINK_WIRE) / 2;
        const QRectF wire =
            QRectF(toMm(link.from), toMm(link.to)).normalized().adjusted(-half, -half, half, half);
        QVERIFY(!body.intersects(wire));
    }

    // Pad 1 of the right part, of net A, stands on an island of the top,
    // the only side with copper, between two walls of W. With a clearance
    // of 1.5 mm in every class, a link's pad on the island would come
    // nearer than that to a wall, so no link lands there.
    void aWireLinkKeepsTheClearanceOfTheClasses()
    {
        Design design = twoParts();
        design.board.copper = CopperSides::Top;
        for (NetClass &netClass : design.project.netClasses)
            netClass.clearance = mmToNm(1.5);
        design.board.placements[1].at = mm(24.84, 15.24);
        Track left = wall(BoardSide::Top);
        Track right = wall(BoardSide::Top);
        right.from = mm(24.6, 0);
        right.to = mm(24.6, 30);
        design.board.tracks = {left, right};
        const AutorouteResult result = autorouted(design);
        Design after = design;
        after.board = result.board;
        for (const DrcProblem &problem : drcProblems(after)) {
            if (problem.kind != DrcKind::Short && problem.kind != DrcKind::Clearance)
                continue;
            for (const DrcItem &item : problem.items)
                QVERIFY(item.kind != DrcItem::Kind::LinkPad);
        }
    }

    // The same island between a wall of W and a keep-out area: a link's pad
    // on it would reach into the area, so no link lands there.
    void aWireLinkKeepsOutOfAKeepOut()
    {
        Design design = twoParts();
        design.board.copper = CopperSides::Top;
        design.board.placements[1].at = mm(26.09, 15.24);
        Track left = wall(BoardSide::Top);
        left.from = mm(22.5, 0);
        left.to = mm(22.5, 30);
        design.board.tracks = {left};
        Zone keepOut;
        keepOut.id = newObjectId();
        keepOut.kind = ZoneKind::KeepOut;
        keepOut.sides = CopperSides::Both;
        keepOut.points = {mm(24.6, 0), mm(26, 0), mm(26, 30), mm(24.6, 30)};
        design.board.zones.append(keepOut);
        const AutorouteResult result = autorouted(design);
        Design after = design;
        after.board = result.board;
        for (const DrcProblem &problem : drcProblems(after)) {
            if (problem.kind != DrcKind::KeepOut)
                continue;
            for (const DrcItem &item : problem.items)
                QVERIFY(item.kind != DrcItem::Kind::LinkPad);
        }
    }

    void anInsulatedLinkCrossesWhatABareOneCannot()
    {
        // A board of one side 80 mm wide; pad 1 of net A at (7.62, 15.24) and
        // at (68.58, 15.24); between them a band of tracks of net W 35 mm
        // wide, too wide for a bare link.
        Design design = twoParts();
        design.board.copper = CopperSides::Top;
        design.board.outline = rectangleOutline(Point(), mmToNm(80), mmToNm(30));
        design.board.placements[1].at = mm(71.12, 15.24);
        for (int x = 15; x <= 50; ++x) {
            Track band = wall(BoardSide::Top);
            band.from = mm(x, 0);
            band.to = mm(x, 30);
            design.board.tracks.append(band);
        }
        const AutorouteResult result = autorouted(design);
        QCOMPARE(result.unrouted, 0);
        QCOMPARE(result.links, 1);
        const WireLink &link = result.board.links.first();
        QVERIFY(link.insulated);
        QVERIFY(QLineF(toMm(link.from), toMm(link.to)).length() <= 150);
        QVERIFY(std::min(link.from.x, link.to.x) < mmToNm(15)
                && std::max(link.from.x, link.to.x) > mmToNm(50));
    }

    // Pad 1 of net A shut in by a ring the autorouter laid for net B, and a
    // wall of net W laid by hand across a board of one side: A is laid by
    // taking the ring up and leaping the wall by a wire link, which the
    // board keeps wherever the routing stops.
    void aWayFoundByTakingUpKeepsItsWireLinks()
    {
        const Design design = shutInByARing();
        const AutorouteResult result = autorouted(design);
        QCOMPARE(result.unrouted, 0);
        QVERIFY(result.links >= 1);
        QVERIFY(ratsnest(result.board, design.library).isEmpty());
        QVERIFY(findById(result.board.tracks, design.board.tracks.first().id) != nullptr);
        QVERIFY(newTracksJoined(design.board, result.board, design.library));

        // Stopped at any point, what is laid is joined: no track ends where
        // a link was to be.
        for (int stopAt = 1;; ++stopAt) {
            QVERIFY(stopAt < 10000);
            int asked = 0;
            const AutorouteResult stopped =
                autorouted(design, {}, [&asked, stopAt](int, int) { return ++asked < stopAt; });
            QVERIFY2(newTracksJoined(design.board, stopped.board, design.library),
                     qPrintable(QString::number(stopAt)));
            if (!stopped.stopped)
                break;
        }
    }

    // Every track there was before is there after as it was: one of A laid by
    // hand from its pad to a free end, which the way goes on from, and two
    // pieces of D in one line away from it.
    void tracksThereBeforeStayAsTheyWere()
    {
        Design design = twoParts();
        Track piece = wall(BoardSide::Top);
        piece.net = QStringLiteral("A");
        piece.from = mm(7.62, 15.24);
        piece.to = mm(7.62, 20.32);
        Track left = wall(BoardSide::Top);
        left.net = QStringLiteral("D");
        left.from = mm(5.08, 27.94);
        left.to = mm(12.7, 27.94);
        Track right = left;
        right.id = newObjectId();
        right.from = left.to;
        right.to = mm(25.4, 27.94);
        Track near = wall(BoardSide::Top);
        near.from = mm(10.16, 22.86);
        near.to = mm(22.86, 22.86);
        design.board.tracks = {piece, left, right, near};
        design.board.copper = CopperSides::Top;
        const AutorouteResult result = autorouted(design);
        QCOMPARE(result.unrouted, 0);
        for (const Track &track : std::as_const(design.board.tracks)) {
            const Track *now = findById(result.board.tracks, track.id);
            QVERIFY(now != nullptr);
            QCOMPARE(*now, track);
        }
    }

    // A pad of A 0.34 mm from the next one, of N, where the clearance is 0.5,
    // both shut in by a ring of B: its track is as near to N as the pad is,
    // and is laid by taking up the ring.
    void aWayFromAPadNearAnotherIsLaidByTakingUp()
    {
        Design design = newDesign(QStringLiteral("t"));
        design.project.netClasses.clear();
        design.project.rules.clearance = mmToNm(0.5);
        design.project.rules.defaultTrackWidth = mmToNm(2);
        design.project.rules.trackWidths.clear();
        design.library = library();
        Footprint close = design.library.footprints.value(QStringLiteral("fp"));
        close.pads[0].at = mm(-1.27, 0);
        close.pads[1].at = mm(1.27, 0);
        for (Pad &pad : close.pads)
            pad.sizeX = pad.sizeY = mmToNm(2.2);
        design.library.footprints.insert(QStringLiteral("close"), close);
        design.board.outline = rectangleOutline(Point(), mmToNm(40), mmToNm(30));
        design.board.copper = CopperSides::Top;
        const QString a = QStringLiteral("A");
        Placement left = placement(mm(11.43, 15.24), a, QStringLiteral("N"));
        left.footprint = QStringLiteral("close");
        design.board.placements = {left, placement(mm(30.48, 15.24), a, QString())};
        design.board.tracks = ringOfB(BoardSide::Top, 11.43, 3.27);
        const AutorouteResult result = autorouted(design, {}, {}, WireLinks::None);
        QCOMPARE(result.unrouted, 0);
        QVERIFY(ratsnest(result.board, design.library).isEmpty());
    }

    // Tracks of C the autorouter laid too near the pad of Y are in nobody's
    // way: taking up the ring of B round a pad of A leaves them.
    void tracksTooNearSomethingElseAreNotTakenUp()
    {
        Design design = twoParts();
        design.board.copper = CopperSides::Bottom;
        design.board.tracks = ringOfB(BoardSide::Bottom, 27.94);
        QList<Track> ringOfC = ringOfB(BoardSide::Bottom, 33.57);
        QSet<ObjectId> ids;
        for (Track &track : ringOfC) {
            track.net = QStringLiteral("C");
            ids.insert(track.id);
        }
        design.board.tracks.append(ringOfC);
        QVERIFY(!shortingTracks(design.board, design, ids).isEmpty());
        const AutorouteResult result = autorouted(design, {}, {}, WireLinks::None);
        QCOMPARE(result.unrouted, 0);
        for (const Track &track : std::as_const(ringOfC)) {
            const Track *kept = findById(result.board.tracks, track.id);
            QVERIFY(kept != nullptr);
            QCOMPARE(*kept, track);
        }
    }

    // Two tracks of B the autorouter laid leave 2 mm between them. A passes
    // there by the clearance of its own class, though not by the widest of
    // the project, which the grid keeps: it is laid, and B stays.
    void aWayInNobodysWayIsLaid()
    {
        Design design = newDesign(QStringLiteral("t"));
        design.library = library();
        design.board.outline = rectangleOutline(Point(), mmToNm(40), mmToNm(30));
        design.board.copper = CopperSides::Top;
        const QString a = QStringLiteral("A");
        design.board.placements = {placement(mm(5.08, 15.24), QString(), a),
                                   placement(mm(30.48, 15.24), a, QString())};
        NetClass wide = design.project.netClasses.first();
        wide.name = QStringLiteral("wide");
        wide.clearance = mmToNm(1);
        design.project.netClasses.append(wide);
        Track above = wall(BoardSide::Top);
        above.net = QStringLiteral("B");
        above.autorouted = true;
        above.to = mm(20, 13.99);
        Track below = above;
        below.id = newObjectId();
        below.from = mm(20, 16.49);
        below.to = mm(20, 30);
        design.board.tracks = {above, below};
        const AutorouteResult result = autorouted(design, {}, {}, WireLinks::None);
        QCOMPARE(result.unrouted, 0);
        for (const Track &track : {above, below}) {
            const Track *kept = findById(result.board.tracks, track.id);
            QVERIFY(kept != nullptr);
            QCOMPARE(*kept, track);
        }
        QCOMPARE(newTrackTooNear(design, result.board), QString());
    }

    // Routing A alone leaves the ring of B that shuts it in, and says A is
    // unrouted, wherever it stops.
    // A has one place to change sides, between walls of W, and a via of B
    // the autorouter laid stands 1.3 mm from it, with a track of B in A's
    // way further on: taking B up, the via of B goes too.
    void aViaOfTheWayTakesUpAViaInItsWay()
    {
        Design design = twoParts();
        const auto piece = [](BoardSide side, const Point &from, const Point &to) {
            Track track = wall(side);
            track.from = from;
            track.to = to;
            return track;
        };
        // The one place, (15.875, 15.24), 1.27 mm from the walls on the
        // grid of 0.635.
        design.board.tracks = {piece(BoardSide::Bottom, mm(14.605, 0), mm(14.605, 30)),
                               piece(BoardSide::Top, mm(17.145, 0), mm(17.145, 30)),
                               piece(BoardSide::Top, mm(15.875, 0), mm(15.875, 13.5)),
                               piece(BoardSide::Top, mm(15.875, 17), mm(15.875, 30))};
        Track b = piece(BoardSide::Bottom, mm(22, 0), mm(22, 30));
        b.net = QStringLiteral("B");
        b.autorouted = true;
        design.board.tracks.append(b);
        Via via;
        via.id = newObjectId();
        via.at = mm(15.875, 16.54);
        via.net = QStringLiteral("B");
        via.drill = design.project.rules.viaDrill;
        via.size = design.project.rules.viaSize;
        via.autorouted = true;
        design.board.vias = {via};
        const AutorouteResult result = autorouted(design);
        QCOMPARE(result.unrouted, 0);
        // The via of B taken up does not count against the via of A.
        QVERIFY(findById(result.board.vias, via.id) == nullptr);
        const auto laid = std::count_if(result.board.vias.cbegin(), result.board.vias.cend(),
                                        [&design](const Via &each) {
                                            return findById(design.board.vias, each.id) == nullptr;
                                        });
        QVERIFY(laid >= 1);
        QCOMPARE(result.vias, int(laid));
        Design after = design;
        after.board = result.board;
        for (const DrcProblem &problem : drcProblems(after)) {
            if ((problem.kind == DrcKind::Short || problem.kind == DrcKind::Clearance)
                && !problem.items.isEmpty())
                QVERIFY(!std::all_of(problem.items.cbegin(), problem.items.cend(),
                                     [](const DrcItem &item) {
                                         return item.kind == DrcItem::Kind::Via;
                                     }));
        }
    }

    void noneButTheNetsAskedForAreTakenUp()
    {
        const Design design = shutInByARing();
        for (int stopAt = 1;; ++stopAt) {
            QVERIFY(stopAt < 10000);
            int asked = 0;
            const AutorouteResult result = autorouted(
                design, {QStringLiteral("A")}, [&asked, stopAt](int, int) { return ++asked < stopAt; });
            QCOMPARE(result.board.tracks, design.board.tracks);
            QCOMPARE(result.board.links, design.board.links);
            QCOMPARE(result.unrouted, 1);
            if (!result.stopped)
                break;
        }
    }

    // A keep-out across the way on both sides is gone round.
    void aKeepOutIsGoneRound()
    {
        Design design = twoParts();
        Zone keepOut;
        keepOut.id = newObjectId();
        keepOut.kind = ZoneKind::KeepOut;
        keepOut.sides = CopperSides::Both;
        keepOut.points = {mm(17, 8), mm(21, 8), mm(21, 22), mm(17, 22)};
        design.board.zones.append(keepOut);
        const AutorouteResult result = autorouted(design);
        QCOMPARE(result.unrouted, 0);
        Design after = design;
        after.board = result.board;
        for (const DrcProblem &problem : drcProblems(after))
            QVERIFY(problem.kind != DrcKind::KeepOut);
    }

    // A wall of W on the bottom and one on the top 3.2 mm apart, on a grid
    // of 0.635 with vias of 2 mm: A has to change sides between them, where
    // no via keeps its clearance, so none is laid.
    void aViaKeepsItsClearance()
    {
        Design design = twoParts();
        design.project.rules = lutRules();
        design.project.netClasses.clear();
        design.project.boardGridStep = mmToNm(0.635);
        Track bottom = wall(BoardSide::Bottom);
        bottom.from = mm(15, 0);
        bottom.to = mm(15, 30);
        Track top = wall(BoardSide::Top);
        top.from = mm(18.2, 0);
        top.to = mm(18.2, 30);
        design.board.tracks = {bottom, top};
        const AutorouteResult result = autorouted(design);
        Design after = design;
        after.board = result.board;
        for (const DrcProblem &problem : drcProblems(after)) {
            if (problem.kind != DrcKind::Short && problem.kind != DrcKind::Clearance
                && problem.kind != DrcKind::EdgeClearance && problem.kind != DrcKind::KeepOut)
                continue;
            for (const DrcItem &item : problem.items)
                QVERIFY(item.kind != DrcItem::Kind::Via);
        }
    }

    // With SMD pads on the top and a wall there, A goes below by two vias:
    // neither touches a pad.
    void viasKeepOffSmdPads()
    {
        Design design = twoParts();
        for (Pad &pad : design.library.footprints[QStringLiteral("fp")].pads) {
            pad.hole = 0;
            pad.layers = PadLayers::Front;
            pad.shape = PadShape::Rect;
        }
        design.board.tracks = {wall(BoardSide::Top)};
        const AutorouteResult result = autorouted(design);
        QCOMPARE(result.unrouted, 0);
        QCOMPARE(int(result.board.vias.size()), 2);
        for (const Via &via : result.board.vias) {
            for (const PadPoint &pad : padPoints(result.board, design.library))
                QVERIFY(copperApart(CopperShape::round(via.at, via.size), pad.copper) > 0);
        }
    }

    // A copper area of net Y joined to nothing gets a track from the pad
    // of Y into it.
    void aTrackIsLaidIntoACopperAreaJoinedToNothing()
    {
        Design design = twoParts();
        Zone zone;
        zone.id = newObjectId();
        zone.sides = CopperSides::Bottom;
        zone.net = QStringLiteral("Y");
        zone.clearance = design.project.rules.clearance;
        zone.points = {mm(2, 2), mm(10, 2), mm(10, 8), mm(2, 8)};
        design.board.zones.append(zone);
        QCOMPARE(ratsnest(design.board, design.library, zoneFills(design)).size(), 2);
        const AutorouteResult result = autorouted(design);
        QCOMPARE(result.unrouted, 0);
        Design after = design;
        after.board = result.board;
        QVERIFY(ratsnest(after.board, design.library, zoneFills(after)).isEmpty());
    }

    // An SMD pad of G on the top, over an area of G on the bottom: a via
    // beside it into the area, not a track to the through pad of G the area
    // joins 61 mm away; the same when the area joins nothing yet.
    void anSmdPadGoesByAViaIntoTheAreaUnderIt_data()
    {
        QTest::addColumn<bool>("joined");
        QTest::newRow("area of a far pad") << true;
        QTest::newRow("area joined to nothing") << false;
    }
    void anSmdPadGoesByAViaIntoTheAreaUnderIt()
    {
        QFETCH(bool, joined);
        Design design = newDesign(QStringLiteral("t"));
        design.library = library();
        Footprint smd = design.library.footprints.value(QStringLiteral("fp"));
        for (Pad &pad : smd.pads) {
            pad.hole = 0;
            pad.layers = PadLayers::Front;
            pad.shape = PadShape::Rect;
        }
        design.library.footprints.insert(QStringLiteral("smd"), smd);
        design.board.outline = rectangleOutline(Point(), mmToNm(80), mmToNm(30));
        const QString g = QStringLiteral("G");
        Placement chip = placement(mm(10.16, 15.24), g, QString());
        chip.footprint = QStringLiteral("smd");
        design.board.placements = {chip};
        if (joined)
            design.board.placements.append(placement(mm(71.12, 15.24), g, QString()));
        Zone zone;
        zone.id = newObjectId();
        zone.sides = CopperSides::Bottom;
        zone.net = g;
        zone.clearance = design.project.rules.clearance;
        zone.points = {mm(2, 2), mm(78, 2), mm(78, 28), mm(2, 28)};
        design.board.zones.append(zone);
        QCOMPARE(ratsnest(design.board, design.library, zoneFills(design)).size(), 1);
        const AutorouteResult result = autorouted(design, {}, {}, WireLinks::None);
        QCOMPARE(result.unrouted, 0);
        QCOMPARE(int(result.board.vias.size()), 1);
        double length = 0;
        for (const Track &track : result.board.tracks)
            length += QLineF(toMm(track.from), toMm(track.to)).length();
        QVERIFY2(length < 5, qPrintable(QString::number(length)));
    }

    // An area of Y, its pad shut in by a ring of B: taking the ring up,
    // the track that ends in the area stays, joined by its fill.
    void aTrackIntoAnAreaIsLaidByTakingUp()
    {
        Design design = twoParts();
        design.board.copper = CopperSides::Bottom;
        design.board.tracks = ringOfB(BoardSide::Bottom, 33.02);
        Zone zone;
        zone.id = newObjectId();
        zone.sides = CopperSides::Bottom;
        zone.net = QStringLiteral("Y");
        zone.clearance = design.project.rules.clearance;
        zone.points = {mm(2, 2), mm(10, 2), mm(10, 8), mm(2, 8)};
        design.board.zones.append(zone);
        const AutorouteResult result = autorouted(design, {}, {}, WireLinks::None);
        QCOMPARE(result.unrouted, 0);
        Design after = design;
        after.board = result.board;
        QVERIFY(ratsnest(after.board, design.library, zoneFills(after)).isEmpty());
    }

    // A track the autorouter laid into an area before stays when tracks of
    // another net are taken up, though nothing but the fill is at its end.
    void aTrackInAnAreaStaysWhenOthersAreTakenUp()
    {
        Design design = twoParts();
        design.board.copper = CopperSides::Bottom;
        design.board.tracks = ringOfB(BoardSide::Bottom, 27.94);
        Track intoArea = design.board.tracks.first();
        intoArea.id = newObjectId();
        intoArea.net = QStringLiteral("X");
        intoArea.width = mmToNm(0.5);
        intoArea.from = mm(12.7, 15.24);
        intoArea.to = mm(12.7, 5.08);
        design.board.tracks.append(intoArea);
        Zone zone;
        zone.id = newObjectId();
        zone.sides = CopperSides::Bottom;
        zone.net = QStringLiteral("X");
        zone.clearance = design.project.rules.clearance;
        zone.points = {mm(2, 2), mm(16, 2), mm(16, 8), mm(2, 8)};
        design.board.zones.append(zone);
        QCOMPARE(ratsnest(design.board, design.library, zoneFills(design)).size(), 1);
        const AutorouteResult result = autorouted(design, {}, {}, WireLinks::None);
        QCOMPARE(result.unrouted, 0);
        const Track *kept = findById(result.board.tracks, intoArea.id);
        QVERIFY(kept != nullptr);
        QCOMPARE(*kept, intoArea);
    }

    // The pad of Y, shut in by a ring laid by hand, finds no way to its area.
    // The track of S then cuts off the corner that line went to: there is
    // another line now, not one more.
    void aLineToACornerCutOffIsCountedOnce()
    {
        Design design = newDesign(QStringLiteral("t"));
        design.library = library();
        design.board.outline = rectangleOutline(Point(), mmToNm(40), mmToNm(30));
        design.board.copper = CopperSides::Bottom;
        const QString y = QStringLiteral("Y");
        const QString s = QStringLiteral("S");
        design.board.placements = {placement(mm(22.86, 15.24), y, QString()),
                                   placement(mm(26.67, 2.54), QString(), s),
                                   placement(mm(26.67, 17.78), QString(), s)};
        design.board.tracks = ringOfB(BoardSide::Bottom, 20.32);
        for (Track &track : design.board.tracks)
            track.autorouted = false;
        Zone zone;
        zone.id = newObjectId();
        zone.sides = CopperSides::Bottom;
        zone.net = y;
        zone.clearance = design.project.rules.clearance;
        zone.points = {mm(10, 4), mm(29.5, 4), mm(29.5, 8), mm(10, 8)};
        design.board.zones.append(zone);
        const QList<RatsnestLine> before =
            ratsnest(design.board, design.library, zoneFills(design));
        QCOMPARE(before.size(), 2);
        int most = 0;
        const AutorouteResult result = autorouted(
            design, {},
            [&most](int done, int) {
                most = std::max(most, done);
                return true;
            },
            WireLinks::None);
        QCOMPARE(result.total, 2);
        QCOMPARE(result.unrouted, 1);
        Design after = design;
        after.board = result.board;
        const QList<RatsnestLine> left = ratsnest(after.board, design.library, zoneFills(after));
        QCOMPARE(left.size(), 1);
        QVERIFY(!before.contains(left.first()));
        QCOMPARE(most, 1);
    }

    // Two halves of an area of G joined by a neck, and S led round the end of
    // a wall of W beside the neck: putting S in the middle of its room does
    // not close the neck.
    void theSpreadDoesNotCutAnArea()
    {
        Design design = newDesign(QStringLiteral("t"));
        design.library = library();
        design.board.outline = rectangleOutline(Point(), mmToNm(40), mmToNm(30));
        design.board.copper = CopperSides::Bottom;
        const QString g = QStringLiteral("G");
        const QString s = QStringLiteral("S");
        design.board.placements = {placement(mm(7.62, 2.54), QString(), s),
                                   placement(mm(30.48, 2.54), s, QString()),
                                   placement(mm(7.62, 20.32), g, QString()),
                                   placement(mm(33.02, 20.32), QString(), g)};
        Track tip = wall(BoardSide::Bottom);
        tip.to = mm(20, 5.7);
        design.board.tracks = {tip};
        Zone zone;
        zone.id = newObjectId();
        zone.sides = CopperSides::Bottom;
        zone.net = g;
        zone.clearance = design.project.rules.clearance;
        zone.points = {mm(2, 8), mm(38, 8), mm(38, 26), mm(26, 26), mm(26, 9.6), mm(14, 9.6),
                       mm(14, 26), mm(2, 26)};
        design.board.zones.append(zone);
        QCOMPARE(ratsnest(design.board, design.library, zoneFills(design)).size(), 1);
        const AutorouteResult result = autorouted(design, {}, {}, WireLinks::None);
        QCOMPARE(result.unrouted, 0);
    }

    // Pads of G joined by the fill of a G area alone, and a connection of S
    // across the area on a board with copper on the bottom: its track cuts
    // the fill in two, and what is left unrouted is counted as the board
    // has it then.
    void aTrackCuttingAnAreaLeavesWhatItCutToBeLaid()
    {
        Design design = newDesign(QStringLiteral("t"));
        design.library = library();
        design.board.outline = rectangleOutline(Point(), mmToNm(40), mmToNm(30));
        design.board.copper = CopperSides::Bottom;
        const QString g = QStringLiteral("G");
        const QString s = QStringLiteral("S");
        design.board.placements = {placement(mm(7.62, 15.24), g, QString()),
                                   placement(mm(33.02, 15.24), QString(), g),
                                   placement(mm(20.32, 2), s, QString()),
                                   placement(mm(20.32, 28), s, QString())};
        Zone zone;
        zone.id = newObjectId();
        zone.sides = CopperSides::Bottom;
        zone.net = g;
        zone.clearance = design.project.rules.clearance;
        zone.points = {mm(2, 5), mm(38, 5), mm(38, 25), mm(2, 25)};
        design.board.zones.append(zone);
        // Only S waits at first: the fill joins G.
        QCOMPARE(ratsnest(design.board, design.library, zoneFills(design)).size(), 1);
        const AutorouteResult result = autorouted(design);
        Design after = design;
        after.board = result.board;
        const QList<RatsnestLine> left = ratsnest(after.board, design.library, zoneFills(after));
        QCOMPARE(result.unrouted, int(left.size()));
        // G found its way over S by a wire link.
        QCOMPARE(result.unrouted, 0);
    }

    // An area of G that reaches no copper of G yet, cut in two by a track
    // of W, on a board with copper on the bottom: its pieces are nearer to
    // each other than to the pad of G, so one ratsnest line runs from piece
    // to piece, and it is laid as well as the one from the pad.
    void aTrackIsLaidFromPieceToPieceOfAnArea()
    {
        Design design = newDesign(QStringLiteral("t"));
        design.library = library();
        design.board.outline = rectangleOutline(Point(), mmToNm(40), mmToNm(30));
        design.board.copper = CopperSides::Bottom;
        const QString g = QStringLiteral("G");
        design.board.placements = {placement(mm(5.08, 25), g, QString())};
        Track cut = wall(BoardSide::Bottom);
        cut.from = mm(28, 2);
        cut.to = mm(28, 15);
        design.board.tracks = {cut};
        Zone zone;
        zone.id = newObjectId();
        zone.sides = CopperSides::Bottom;
        zone.net = g;
        zone.clearance = design.project.rules.clearance;
        zone.points = {mm(20, 5), mm(36, 5), mm(36, 12), mm(20, 12)};
        design.board.zones.append(zone);
        const QList<RatsnestLine> before =
            ratsnest(design.board, design.library, zoneFills(design));
        QCOMPARE(before.size(), 2);
        QVERIFY(std::any_of(before.cbegin(), before.cend(), [](const RatsnestLine &line) {
            return line.area && line.from != mm(2.54, 25);
        }));
        const AutorouteResult result = autorouted(design);
        QCOMPARE(result.unrouted, 0);
    }

    void onlyTheNetsAskedForAreLaid()
    {
        const Design design = twoParts();
        const AutorouteResult result = autorouted(design, {QStringLiteral("Z")});
        QCOMPARE(result.routed, 0);
        QCOMPARE(result.unrouted, 0);
        QCOMPARE(result.board, design.board);
    }

    void routingStopsWhenAsked()
    {
        const Design design = twoParts();
        int asked = 0;
        const AutorouteResult result = autorouted(design, {}, [&asked](int done, int total) {
            ++asked;
            return done < 0 || total < 0;
        });
        QCOMPARE(asked, 1);
        QVERIFY(result.stopped);
        QCOMPARE(result.routed, 0);
        QCOMPARE(result.unrouted, 1);
        QCOMPARE(result.board, design.board);
    }

    // Stop asked while a connection is being searched: it is left as it was,
    // and nothing else is tried.
    void routingStopsInTheMiddleOfASearch()
    {
        const Design design = twoParts();
        int asked = 0;
        const AutorouteResult result = autorouted(design, {}, [&asked](int, int) {
            ++asked;
            return asked < 2;
        });
        QCOMPARE(asked, 2);
        QVERIFY(result.stopped);
        QCOMPARE(result.routed, 0);
        QCOMPARE(result.unrouted, 1);
        QCOMPARE(result.board, design.board);
    }
};

QTEST_APPLESS_MAIN(TestAutoroute)
#include "test_autoroute.moc"
