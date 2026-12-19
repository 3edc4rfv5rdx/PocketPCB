#include "ratsnest.h"

#include "joins.h"
#include "paint.h"
#include "trackedit.h"
#include "wiring.h"

#include <QHash>
#include <QLineF>

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <utility>

namespace ppcb {

Point placedPadPoint(const Placement &placement, const Point &padAt)
{
    return placedPoint(placement.at, placement.rotation, placement.side == BoardSide::Bottom,
                       padAt);
}

bool operator==(const RatsnestLine &a, const RatsnestLine &b)
{
    return a.from == b.from && a.to == b.to && a.net == b.net && a.area == b.area
           && a.netClass == b.netClass;
}

QList<NetPad> netPads(const Board &board, const Library &library)
{
    QList<NetPad> pads;
    for (const Placement &placement : board.placements) {
        const Footprint *footprint = library.findFootprint(placement.footprint);
        if (footprint == nullptr)
            continue;
        for (const Pad &pad : footprint->pads) {
            const auto net = placement.padNets.constFind(pad.number);
            if (pad.number.isEmpty() || net == placement.padNets.constEnd() || net->isEmpty())
                continue;
            const CopperSides sides = padCopperSides(pad.layers, placement.side);
            pads.append(NetPad{placedPadPoint(placement, pad.at), pad.sizeX, pad.sizeY, *net,
                               copperOn(sides, BoardSide::Top),
                               copperOn(sides, BoardSide::Bottom), placement.component,
                               pad.number});
        }
    }
    for (const MountingHole &hole : board.holes) {
        if (hole.ring > 0 && !hole.net.isEmpty())
            pads.append(NetPad{hole.at, holeOuterDiameter(hole), holeOuterDiameter(hole),
                               hole.net, holePadOn(board, hole, BoardSide::Top),
                               holePadOn(board, hole, BoardSide::Bottom), ObjectId(),
                               QString()});
    }
    for (const WireLink &link : board.links) {
        if (link.net.isEmpty())
            continue;
        for (const Point &end : {link.from, link.to})
            pads.append(NetPad{end, link.size, link.size, link.net,
                               copperOn(board.copper, BoardSide::Top),
                               copperOn(board.copper, BoardSide::Bottom), ObjectId(),
                               QString()});
    }
    return pads;
}

QString pinGroupClassAt(const Board &board, const Library &library, const PinGroups &groups,
                        const Point &at, const QString &net)
{
    if (groups.groups.isEmpty() || net.isEmpty())
        return QString();
    const QList<NetPad> pads = netPads(board, library);
    for (const PinGroup &group : groups.groups) {
        QList<int> members;
        for (int p = 0; p < pads.size(); ++p) {
            if (pads.at(p).net == net
                && group.pins.contains(PinRef{pads.at(p).component, pads.at(p).number}))
                members.append(p);
        }
        if (members.size() < 2)
            continue;
        if (std::any_of(members.cbegin(), members.cend(),
                        [&](int p) { return pads.at(p).at == at; }))
            return group.netClass;
        const NetClass *netClass = nullptr;
        for (const NetClass &candidate : groups.classes) {
            if (candidate.name == group.netClass)
                netClass = &candidate;
        }
        if (netClass == nullptr)
            continue;
        // Copper as wide as the class joined to a pad of the group.
        const Board wide =
            copperAsWide(board, library, netClass->trackWidth, netClass->viaSize);
        const QList<int> roots = copperRoots(wide, pads);
        QSet<int> ofGroup;
        for (const int p : std::as_const(members))
            ofGroup.insert(roots.at(p));
        for (int p = 0; p < pads.size(); ++p) {
            if (pads.at(p).at == at && pads.at(p).net == net && ofGroup.contains(roots.at(p)))
                return group.netClass;
        }
        const int padCount = int(pads.size());
        for (int t = 0; t < wide.tracks.size(); ++t) {
            const Track &track = wide.tracks.at(t);
            const double apart =
                QLineF(nearestOnPiece(toMm(track.from), toMm(track.to), toMm(at)), toMm(at))
                    .length();
            if (track.net == net && apart <= nmToMm(track.width) / 2
                && ofGroup.contains(roots.at(padCount + t)))
                return group.netClass;
        }
        for (int v = 0; v < wide.vias.size(); ++v) {
            if (wide.vias.at(v).at == at && wide.vias.at(v).net == net
                && ofGroup.contains(roots.at(padCount + int(wide.tracks.size()) + v)))
                return group.netClass;
        }
    }
    return QString();
}

QList<int> copperRoots(const Board &board, const QList<NetPad> &pads)
{
    // Union-find over the pads, then the tracks, then the vias.
    const int padCount = int(pads.size());
    const int trackCount = int(board.tracks.size());
    QList<int> parent(padCount + trackCount + int(board.vias.size()));
    for (int i = 0; i < parent.size(); ++i)
        parent[i] = i;
    const auto find = [&parent](int i) {
        while (parent.at(i) != i) {
            parent[i] = parent.at(parent.at(i));
            i = parent.at(i);
        }
        return i;
    };
    const auto join = [&parent, &find](int a, int b) { parent[find(a)] = find(b); };
    const auto onPad = [](const NetPad &pad, const Point &at) {
        return onPadSquare(pad.at, pad.sizeX, pad.sizeY, at);
    };
    // The distance from 'at' to the piece of 'track'.
    const auto toTrack = [](const Track &track, const Point &at) {
        return QLineF(nearestOnPiece(toMm(track.from), toMm(track.to), toMm(at)), toMm(at))
            .length();
    };
    // Copper on a side the board has none on joins nothing (offSideCopper()).
    const QSet<ObjectId> off = offSideCopper(board);
    for (int t = 0; t < trackCount; ++t) {
        const Track &track = board.tracks.at(t);
        if (off.contains(track.id))
            continue;
        for (const Point &end : {track.from, track.to}) {
            for (int p = 0; p < padCount; ++p) {
                const NetPad &pad = pads.at(p);
                if ((track.side == BoardSide::Top ? pad.top : pad.bottom) && onPad(pad, end))
                    join(padCount + t, p);
            }
            for (int o = 0; o < trackCount; ++o) {
                const Track &other = board.tracks.at(o);
                if (o != t && other.side == track.side && !off.contains(other.id)
                    && toTrack(other, end) <= nmToMm(other.width) / 2)
                    join(padCount + t, padCount + o);
            }
        }
    }
    // A via joins the tracks that pass through it, ending in it or not.
    for (int t = 0; t < trackCount; ++t) {
        const Track &track = board.tracks.at(t);
        if (off.contains(track.id))
            continue;
        for (int v = 0; v < board.vias.size(); ++v) {
            const Via &via = board.vias.at(v);
            if (!off.contains(via.id) && toTrack(track, via.at) <= nmToMm(via.size) / 2)
                join(padCount + t, padCount + trackCount + v);
        }
    }
    // A wire link joins the pads at its ends.
    for (const WireLink &link : board.links) {
        int from = -1;
        int to = -1;
        for (int p = 0; p < padCount; ++p) {
            if (pads.at(p).net != link.net)
                continue;
            if (from < 0 && pads.at(p).at == link.from)
                from = p;
            if (to < 0 && pads.at(p).at == link.to)
                to = p;
        }
        if (from >= 0 && to >= 0)
            join(from, to);
    }
    // A via on a pad joins it.
    for (int v = 0; v < board.vias.size(); ++v) {
        if (off.contains(board.vias.at(v).id))
            continue;
        for (int p = 0; p < padCount; ++p) {
            if (onPad(pads.at(p), board.vias.at(v).at))
                join(padCount + trackCount + v, p);
        }
    }
    QList<int> roots;
    for (int i = 0; i < parent.size(); ++i)
        roots.append(find(i));
    return roots;
}

QList<int> copperRoots(const Board &board, const QList<NetPad> &pads,
                       const QList<ZoneFill> &fills)
{
    QList<int> parent = copperRoots(board, pads);
    const int padCount = int(pads.size());
    const int trackCount = int(board.tracks.size());
    const auto find = [&parent](int i) {
        while (parent.at(i) != i) {
            parent[i] = parent.at(parent.at(i));
            i = parent.at(i);
        }
        return i;
    };
    for (const ZoneFill &fill : fills) {
        for (const FillPiece &piece : fill.pieces) {
            const int own = int(parent.size());
            parent.append(own);
            if (fill.net.isEmpty())
                continue;
            const auto take = [&](int node, const Point &at) {
                if (!piece.contains(toMm(at)))
                    return;
                // The first thing in it gives the piece its group.
                const int there = find(node);
                const int group = find(own);
                parent[group == own ? own : there] = group == own ? there : group;
            };
            for (int p = 0; p < padCount; ++p) {
                const NetPad &pad = pads.at(p);
                if (pad.net == fill.net && (fill.side == BoardSide::Top ? pad.top : pad.bottom))
                    take(p, pad.at);
            }
            for (int t = 0; t < trackCount; ++t) {
                const Track &track = board.tracks.at(t);
                if (track.net == fill.net && track.side == fill.side) {
                    take(padCount + t, track.from);
                    take(padCount + t, track.to);
                }
            }
            for (int v = 0; v < board.vias.size(); ++v) {
                if (board.vias.at(v).net == fill.net)
                    take(padCount + trackCount + v, board.vias.at(v).at);
            }
        }
    }
    QList<int> roots;
    for (int i = 0; i < parent.size(); ++i)
        roots.append(find(i));
    return roots;
}

QList<int> copperGroups(const Board &board, const QList<NetPad> &pads)
{
    return copperRoots(board, pads).mid(0, pads.size());
}

QSet<ObjectId> joinedCopper(const Board &board, const Library &library, const ObjectId &id)
{
    const QList<NetPad> pads = netPads(board, library);
    const QList<int> roots = copperRoots(board, pads);
    const int padCount = int(pads.size());
    const int trackCount = int(board.tracks.size());
    // The group of 'id'.
    int group = -1;
    for (int t = 0; t < trackCount; ++t) {
        if (board.tracks.at(t).id == id)
            group = roots.at(padCount + t);
    }
    for (int v = 0; v < board.vias.size(); ++v) {
        if (board.vias.at(v).id == id)
            group = roots.at(padCount + trackCount + v);
    }
    QSet<ObjectId> joined;
    if (group < 0)
        return joined;
    for (int t = 0; t < trackCount; ++t) {
        if (roots.at(padCount + t) == group)
            joined.insert(board.tracks.at(t).id);
    }
    for (int v = 0; v < board.vias.size(); ++v) {
        if (roots.at(padCount + trackCount + v) == group)
            joined.insert(board.vias.at(v).id);
    }
    return joined;
}

QList<int> ratsnestBends(const QList<RatsnestLine> &lines)
{
    // The lines at each point, by index.
    QHash<QPair<Coord, Coord>, QList<int>> at;
    for (int i = 0; i < lines.size(); ++i) {
        at[qMakePair(lines.at(i).from.x, lines.at(i).from.y)].append(i);
        at[qMakePair(lines.at(i).to.x, lines.at(i).to.y)].append(i);
    }
    QList<int> bends;
    for (int i = 0; i < lines.size(); ++i) {
        const RatsnestLine &line = lines.at(i);
        // At each end: the bend away from the nearest line in angle, and
        // that angle; no wish when none meets it there or it runs alike.
        int wish[2] = {0, 0};
        double nearest[2] = {std::numeric_limits<double>::max(),
                             std::numeric_limits<double>::max()};
        for (int end = 0; end < 2; ++end) {
            const Point here = end == 0 ? line.from : line.to;
            const Point there = end == 0 ? line.to : line.from;
            const QLineF own(toMm(here), toMm(there));
            for (const int j : at.value(qMakePair(here.x, here.y))) {
                if (j == i)
                    continue;
                const RatsnestLine &other = lines.at(j);
                const QLineF away(toMm(here), toMm(other.from == here ? other.to : other.from));
                const double angle = std::min(own.angleTo(away), away.angleTo(own));
                if (angle >= nearest[end])
                    continue;
                nearest[end] = angle;
                // Which side of this line's way the other lies on, seen
                // from this end; it bends to the other side. A bend of 1
                // seen from 'to' is to the right.
                const QPointF d = own.p2() - own.p1();
                const QPointF o = away.p2() - away.p1();
                const double side = d.x() * o.y() - d.y() * o.x();
                const int wanted = side > 0 ? 1 : side < 0 ? -1 : 0;
                wish[end] = end == 0 ? wanted : -wanted;
            }
        }
        int bend = 1;
        if (wish[0] != 0 && (wish[1] == 0 || nearest[0] <= nearest[1]))
            bend = wish[0];
        else if (wish[1] != 0)
            bend = wish[1];
        bends.append(bend);
    }
    return bends;
}

RoutingProgress routingProgress(const Board &board, const Library &library,
                                const QList<ZoneFill> &fills, const PinGroups &groups)
{
    Board withoutLinks = board;
    withoutLinks.links.clear();
    QHash<QString, int> padsOfNet;
    for (const NetPad &pad : netPads(withoutLinks, library))
        ++padsOfNet[pad.net];
    RoutingProgress progress;
    for (const int count : std::as_const(padsOfNet))
        progress.total += count - 1;
    progress.unrouted = int(ratsnest(board, library, fills, groups).size());
    return progress;
}

Board copperAsWide(const Board &board, const Library &library, Coord trackWidth, Coord viaSize)
{
    Board wide = board;
    wide.vias.removeIf([viaSize](const Via &via) { return via.size < viaSize; });
    // A neck narrower than the rest, kept when both its ends go on in wide
    // copper of its net and side: a wide track, a pad, a via or a neck kept.
    const QList<NetPad> pads = netPads(board, library);
    QList<bool> kept;
    for (const Track &track : board.tracks)
        kept.append(track.width >= trackWidth);
    const auto goesOn = [&](int t, const Point &end) {
        const Track &track = board.tracks.at(t);
        for (const NetPad &pad : pads) {
            if (pad.net == track.net && (track.side == BoardSide::Top ? pad.top : pad.bottom)
                && onPadSquare(pad.at, pad.sizeX, pad.sizeY, end))
                return true;
        }
        for (const Via &via : std::as_const(wide.vias)) {
            if (via.net == track.net && via.at == end)
                return true;
        }
        for (int o = 0; o < board.tracks.size(); ++o) {
            const Track &other = board.tracks.at(o);
            if (o != t && kept.at(o) && other.net == track.net && other.side == track.side
                && QLineF(nearestOnPiece(toMm(other.from), toMm(other.to), toMm(end)), toMm(end))
                           .length()
                       <= nmToMm(other.width) / 2)
                return true;
        }
        return false;
    };
    for (bool more = true; more;) {
        more = false;
        for (int t = 0; t < board.tracks.size(); ++t) {
            const Track &track = board.tracks.at(t);
            if (!kept.at(t) && track.necked && goesOn(t, track.from) && goesOn(t, track.to)) {
                kept[t] = true;
                more = true;
            }
        }
    }
    wide.tracks.clear();
    for (int t = 0; t < board.tracks.size(); ++t) {
        if (kept.at(t))
            wide.tracks.append(board.tracks.at(t));
    }
    return wide;
}

QList<RatsnestLine> ratsnest(const Board &board, const Library &library,
                             const QList<ZoneFill> &fills, const PinGroups &groups)
{
    // The centres of the pads of every net, in the order of the placements,
    // and the group of copper of each, by the pieces of the fills too, then of
    // each piece: of one joining none the corner the line goes to is kept.
    const QList<NetPad> all = netPads(board, library);
    const QList<int> roots = copperRoots(board, all, fills);
    const int padCount = int(all.size());
    struct AreaPoint
    {
        Point at;
        QString net;
        int group = 0;
    };
    QList<AreaPoint> areaPoints;
    // The pieces of the fills each pad lies in, by the index of the piece in
    // 'roots'.
    QList<QList<int>> piecesOfPad(padCount);
    int pieceNumber = padCount + int(board.tracks.size()) + int(board.vias.size()) - 1;
    for (const ZoneFill &fill : fills) {
        for (const FillPiece &piece : fill.pieces) {
            ++pieceNumber;
            if (fill.net.isEmpty())
                continue;
            for (int p = 0; p < padCount; ++p) {
                const NetPad &pad = all.at(p);
                if (pad.net == fill.net && (fill.side == BoardSide::Top ? pad.top : pad.bottom)
                    && piece.contains(toMm(pad.at)))
                    piecesOfPad[p].append(pieceNumber);
            }
            if (roots.at(pieceNumber) != pieceNumber)
                continue;
            // The corner nearest to a pad of the net; none without pads.
            double best = std::numeric_limits<double>::max();
            QPointF corner;
            for (const NetPad &pad : all) {
                if (pad.net != fill.net)
                    continue;
                for (const QPointF &point : piece.outer) {
                    const double apart = QLineF(point, toMm(pad.at)).length();
                    if (apart < best) {
                        best = apart;
                        corner = point;
                    }
                }
            }
            if (best == std::numeric_limits<double>::max())
                continue;
            areaPoints.append(AreaPoint{Point{mmToNm(corner.x()), mmToNm(corner.y())}, fill.net,
                                        pieceNumber});
        }
    }
    QHash<QString, QList<Point>> padsOfNet;
    QHash<QString, QList<int>> groupsOfNet;
    // Which of the points of each net are corners of fills.
    QHash<QString, QList<bool>> areaOfNet;
    // The pad of each point of each net, by its index in 'all'; -1 for a
    // corner of a fill.
    QHash<QString, QList<int>> padOfNet;
    QStringList netOrder;
    for (int i = 0; i < padCount; ++i) {
        const NetPad &pad = all.at(i);
        if (!padsOfNet.contains(pad.net))
            netOrder.append(pad.net);
        padsOfNet[pad.net].append(pad.at);
        groupsOfNet[pad.net].append(roots.at(i));
        areaOfNet[pad.net].append(false);
        padOfNet[pad.net].append(i);
    }
    for (const AreaPoint &point : std::as_const(areaPoints)) {
        padsOfNet[point.net].append(point.at);
        groupsOfNet[point.net].append(point.group);
        areaOfNet[point.net].append(true);
        padOfNet[point.net].append(-1);
    }
    const auto distance = [](const Point &a, const Point &b) {
        const double dx = double(a.x - b.x);
        const double dy = double(a.y - b.y);
        return dx * dx + dy * dy;
    };
    // The class of each group, and the groups of copper of the pads as
    // copper as wide as each class joins them (copperAsWide()), by class.
    QList<const NetClass *> classOfGroup;
    QHash<QString, QList<int>> wideRoots;
    for (const PinGroup &pinGroup : groups.groups) {
        const NetClass *netClass = nullptr;
        for (const NetClass &candidate : groups.classes) {
            if (candidate.name == pinGroup.netClass)
                netClass = &candidate;
        }
        classOfGroup.append(netClass);
        if (netClass != nullptr && !wideRoots.contains(netClass->name))
            wideRoots.insert(netClass->name,
                             copperRoots(copperAsWide(board, library, netClass->trackWidth,
                                                      netClass->viaSize),
                                         all));
    }
    QList<RatsnestLine> lines;
    for (const QString &net : std::as_const(netOrder)) {
        const QList<Point> &pads = padsOfNet.value(net);
        const QList<int> &group = groupsOfNet.value(net);
        const QList<bool> &area = areaOfNet.value(net);
        const QList<int> &padOf = padOfNet.value(net);
        const int count = int(pads.size());
        if (count < 2)
            continue;
        // What is joined already, by copper, then by the tree of a group of
        // pins too: as near as can be.
        Joins joined;
        QHash<int, int> firstOfGroup;
        for (int i = 0; i < count; ++i) {
            joined.add();
            const auto first = firstOfGroup.constFind(group.at(i));
            if (first == firstOfGroup.constEnd())
                firstOfGroup.insert(group.at(i), i);
            else
                joined.join(i, first.value());
        }
        // Prim over the points 'members': the tree grows from the first,
        // each time by the point nearest to it, its lines of 'netClass',
        // none between points 'by' holds joined.
        const auto tree = [&](const QList<int> &members, const QString &netClass, Joins &by) {
            const int size = int(members.size());
            const auto cost = [&](int a, int b) {
                const int pa = members.at(a);
                const int pb = members.at(b);
                return by.root(pa) == by.root(pb) ? 0.0 : distance(pads.at(pa), pads.at(pb));
            };
            QList<bool> inTree(size, false);
            QList<double> nearest(size, std::numeric_limits<double>::max());
            QList<int> from(size, 0);
            inTree[0] = true;
            for (int i = 1; i < size; ++i) {
                nearest[i] = cost(0, i);
                from[i] = 0;
            }
            for (int step = 1; step < size; ++step) {
                int next = -1;
                for (int i = 0; i < size; ++i) {
                    if (!inTree.at(i) && (next < 0 || nearest.at(i) < nearest.at(next)))
                        next = i;
                }
                inTree[next] = true;
                const int a = members.at(from.at(next));
                const int b = members.at(next);
                // Pads on one point, or joined already, need no line.
                if (pads.at(b) != pads.at(a) && by.root(b) != by.root(a)) {
                    // A corner of a fill goes to 'to'.
                    Point lineFrom = pads.at(a);
                    Point lineTo = pads.at(b);
                    if (area.at(a) && !area.at(b))
                        std::swap(lineFrom, lineTo);
                    lines.append(RatsnestLine{lineFrom, lineTo, net, area.at(a) || area.at(b),
                                              netClass});
                }
                for (int i = 0; i < size; ++i) {
                    const double d = cost(next, i);
                    if (!inTree.at(i) && d < nearest.at(i)) {
                        nearest[i] = d;
                        from[i] = next;
                    }
                }
            }
        };
        // The pads of each group of pins first, then joined as one.
        for (int g = 0; g < groups.groups.size(); ++g) {
            const PinGroup &pinGroup = groups.groups.at(g);
            const NetClass *netClass = classOfGroup.at(g);
            QList<int> members;
            for (int i = 0; i < count; ++i) {
                if (padOf.at(i) < 0)
                    continue;
                const NetPad &pad = all.at(padOf.at(i));
                if (pinGroup.pins.contains(PinRef{pad.component, pad.number}))
                    members.append(i);
            }
            if (members.size() < 2)
                continue;
            // Joined in the class: by copper as wide, or in one piece of a
            // fill; any copper, for a class the project has not.
            Joins inClass;
            for (int i = 0; i < count; ++i)
                inClass.add();
            if (netClass == nullptr) {
                for (int i = 0; i < count; ++i)
                    inClass.join(i, joined.root(i));
            } else {
                const QList<int> &wide = wideRoots.value(netClass->name);
                QHash<int, int> firstOfRoot;
                QHash<int, int> firstInPiece;
                for (const int i : std::as_const(members)) {
                    const int pad = padOf.at(i);
                    const auto root = firstOfRoot.constFind(wide.at(pad));
                    if (root == firstOfRoot.constEnd())
                        firstOfRoot.insert(wide.at(pad), i);
                    else
                        inClass.join(i, root.value());
                    for (const int piece : piecesOfPad.at(pad)) {
                        const auto first = firstInPiece.constFind(piece);
                        if (first == firstInPiece.constEnd())
                            firstInPiece.insert(piece, i);
                        else
                            inClass.join(i, first.value());
                    }
                }
            }
            tree(members, pinGroup.netClass, inClass);
            for (const int i : std::as_const(members))
                joined.join(i, members.first());
        }
        QList<int> everyPoint;
        for (int i = 0; i < count; ++i)
            everyPoint.append(i);
        tree(everyPoint, QString(), joined);
    }
    return lines;
}

} // namespace ppcb
