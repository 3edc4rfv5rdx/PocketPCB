#include "trackedit.h"

#include "boardcopper.h"
#include "boardedit.h"
#include "bom.h"
#include "grid.h"
#include "netlist.h"
#include "paint.h"
#include "ratsnest.h"
#include "sheetedit.h"
#include "trackdetour.h"

#include <QLineF>
#include <QPainterPath>
#include <QPair>
#include <QPolygonF>
#include <QRectF>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <numeric>
#include <optional>
#include <utility>

namespace ppcb {

namespace {

Coord sign(Coord value)
{
    return value > 0 ? 1 : (value < 0 ? -1 : 0);
}

// The sides 'sides' has, as the copper of 'board' allows.
void setSides(CopperPoint &point, const Board &board, CopperSides sides)
{
    point.top = copperOn(sides, BoardSide::Top) && copperOn(board.copper, BoardSide::Top);
    point.bottom =
        copperOn(sides, BoardSide::Bottom) && copperOn(board.copper, BoardSide::Bottom);
}

} // namespace

QPointF nearestOnPiece(const QPointF &from, const QPointF &to, const QPointF &at)
{
    const QPointF along = to - from;
    const double length = QPointF::dotProduct(along, along);
    if (length == 0)
        return from;
    const double t = std::clamp(QPointF::dotProduct(at - from, along) / length, 0.0, 1.0);
    return from + along * t;
}

bool trackInKeepOut(const Board &board, const Track &track)
{
    return std::any_of(board.zones.cbegin(), board.zones.cend(), [&track](const Zone &zone) {
        return zone.kind == ZoneKind::KeepOut && copperOn(zone.sides, track.side)
               && copperInArea(toPolygon(zone.points),
                               CopperShape::line(toMm(track.from), toMm(track.to),
                                                 nmToMm(track.width) / 2));
    });
}

double piecesApart(const QPointF &a, const QPointF &b, const QPointF &c, const QPointF &d)
{
    const auto cross = [](const QPointF &o, const QPointF &p, const QPointF &q) {
        return (p.x() - o.x()) * (q.y() - o.y()) - (p.y() - o.y()) * (q.x() - o.x());
    };
    const double abc = cross(a, b, c);
    const double abd = cross(a, b, d);
    const double cda = cross(c, d, a);
    const double cdb = cross(c, d, b);
    if (((abc > 0 && abd < 0) || (abc < 0 && abd > 0))
        && ((cda > 0 && cdb < 0) || (cda < 0 && cdb > 0)))
        return 0;
    const auto apart = [](const QPointF &from, const QPointF &to, const QPointF &at) {
        return QLineF(nearestOnPiece(from, to, at), at).length();
    };
    return std::min({apart(a, b, c), apart(a, b, d), apart(c, d, a), apart(c, d, b)});
}

QList<Point> trackCorners(const Point &from, const Point &to, bool diagonalFirst)
{
    const Coord dx = to.x - from.x;
    const Coord dy = to.y - from.y;
    const Coord slant = std::min(std::abs(dx), std::abs(dy));
    const Point corner =
        diagonalFirst ? Point{from.x + sign(dx) * slant, from.y + sign(dy) * slant}
                      : Point{from.x + sign(dx) * (std::abs(dx) - slant),
                              from.y + sign(dy) * (std::abs(dy) - slant)};
    QList<Point> points = {from};
    for (const Point &point : {corner, to}) {
        if (point != points.last())
            points.append(point);
    }
    return points;
}

std::optional<CopperPoint> padAt(const Board &board, const Library &library, const QPointF &at,
                                 double reach)
{
    // Within the square of their larger size.
    for (auto it = board.placements.crbegin(); it != board.placements.crend(); ++it) {
        const Footprint *footprint = library.findFootprint(it->footprint);
        if (footprint == nullptr)
            continue;
        for (auto pad = footprint->pads.crbegin(); pad != footprint->pads.crend(); ++pad) {
            const QPointF middle = toMm(placedPadPoint(*it, pad->at));
            const double half = nmToMm(std::max(pad->sizeX, pad->sizeY)) / 2 + reach;
            if (std::abs(at.x() - middle.x()) > half || std::abs(at.y() - middle.y()) > half)
                continue;
            CopperPoint point;
            point.at = placedPadPoint(*it, pad->at);
            point.net = it->padNets.value(pad->number);
            setSides(point, board, padCopperSides(pad->layers, it->side));
            if (point.top || point.bottom)
                return point;
        }
    }
    return std::nullopt;
}

std::optional<CopperPoint> copperAt(const Board &board, const Library &library, const QPointF &at,
                                    double reach)
{
    if (const std::optional<CopperPoint> pad = padAt(board, library, at, reach))
        return pad;
    // Pads of mounting holes.
    for (auto it = board.holes.crbegin(); it != board.holes.crend(); ++it) {
        const double radius = nmToMm(holeOuterDiameter(*it)) / 2 + reach;
        if (it->ring == 0 || QLineF(toMm(it->at), at).length() > radius)
            continue;
        CopperPoint point;
        point.at = it->at;
        point.net = it->net;
        point.top = holePadOn(board, *it, BoardSide::Top);
        point.bottom = holePadOn(board, *it, BoardSide::Bottom);
        if (point.top || point.bottom)
            return point;
    }
    for (auto it = board.vias.crbegin(); it != board.vias.crend(); ++it) {
        if (QLineF(toMm(it->at), at).length() > nmToMm(it->size) / 2 + reach)
            continue;
        CopperPoint point;
        point.at = it->at;
        point.net = it->net;
        setSides(point, board, CopperSides::Both);
        return point;
    }
    // The pads of wire links.
    for (auto it = board.links.crbegin(); it != board.links.crend(); ++it) {
        for (const Point &end : {it->to, it->from}) {
            if (QLineF(toMm(end), at).length() > nmToMm(it->size) / 2 + reach)
                continue;
            CopperPoint point;
            point.at = end;
            point.net = it->net;
            setSides(point, board, CopperSides::Both);
            return point;
        }
    }
    // The ends of tracks, then any point of them.
    const auto trackPoint = [&board](const Track &track, const Point &where) {
        CopperPoint point;
        point.at = where;
        point.net = track.net;
        setSides(point, board,
                 track.side == BoardSide::Top ? CopperSides::Top : CopperSides::Bottom);
        return point;
    };
    for (auto it = board.tracks.crbegin(); it != board.tracks.crend(); ++it) {
        const double radius = nmToMm(it->width) / 2 + reach;
        for (const Point &end : {it->to, it->from}) {
            if (QLineF(toMm(end), at).length() <= radius)
                return trackPoint(*it, end);
        }
    }
    for (auto it = board.tracks.crbegin(); it != board.tracks.crend(); ++it) {
        const QPointF nearest = nearestOnPiece(toMm(it->from), toMm(it->to), at);
        if (QLineF(nearest, at).length() <= nmToMm(it->width) / 2 + reach)
            return trackPoint(*it, Point{mmToNm(nearest.x()), mmToNm(nearest.y())});
    }
    return std::nullopt;
}

ObjectId trackAt(const Board &board, const QPointF &at, double reach, BoardSide first)
{
    return tracksAt(board, at, reach, first).value(0);
}

QList<ObjectId> tracksAt(const Board &board, const QPointF &at, double reach, BoardSide first)
{
    QList<ObjectId> tracks;
    for (const BoardSide side : {first, first == BoardSide::Top ? BoardSide::Bottom
                                                                 : BoardSide::Top}) {
        for (auto it = board.tracks.crbegin(); it != board.tracks.crend(); ++it) {
            if (it->side != side)
                continue;
            const QPointF nearest = nearestOnPiece(toMm(it->from), toMm(it->to), at);
            if (QLineF(nearest, at).length() <= nmToMm(it->width) / 2 + reach)
                tracks.append(it->id);
        }
    }
    return tracks;
}

ObjectId viaAt(const Board &board, const QPointF &at, double reach)
{
    for (auto it = board.vias.crbegin(); it != board.vias.crend(); ++it) {
        if (QLineF(toMm(it->at), at).length() <= nmToMm(it->size) / 2 + reach)
            return it->id;
    }
    return ObjectId();
}

ObjectId linkAt(const Board &board, const QPointF &at, double reach)
{
    for (auto it = board.links.crbegin(); it != board.links.crend(); ++it) {
        for (const Point &end : {it->to, it->from}) {
            if (QLineF(toMm(end), at).length() <= nmToMm(it->size) / 2 + reach)
                return it->id;
        }
    }
    return ObjectId();
}

ObjectId linkWireAt(const Board &board, const QPointF &at, double reach)
{
    for (auto it = board.links.crbegin(); it != board.links.crend(); ++it) {
        const QPointF nearest = nearestOnPiece(toMm(it->from), toMm(it->to), at);
        if (QLineF(nearest, at).length() <= nmToMm(WIRE_LINK_WIRE) / 2 + reach)
            return it->id;
    }
    return ObjectId();
}

namespace {

// How far 'at' is from the copper of 'pad' (millimetres), 0 on it.
double offPad(const PadPoint &pad, const Point &at)
{
    return std::max(0.0, coreDistance(pad.copper, toMm(at)) - pad.copper.radius);
}

// Whether 'at' joins 'pad' as copperRoots() has it: within the square of
// the pad's larger size.
bool joinsPad(const PadPoint &pad, const Point &at)
{
    const QRectF core = pad.copper.core.boundingRect();
    const Coord size =
        mmToNm(std::max(core.width(), core.height()) + 2 * pad.copper.radius);
    return onPadSquare(pad.at, size, size, at);
}

// Whether the end 'at' of 'track' lies on other copper of its side than the
// pads: a via of 'vias', or another track of 'tracks', at its end or on its
// middle.
bool endOnTrackCopper(const QList<Via> &vias, const QList<Track> &tracks, const Track &track,
                      const Point &at)
{
    for (const Via &via : vias) {
        if (QLineF(toMm(via.at), toMm(at)).length() <= nmToMm(via.size) / 2)
            return true;
    }
    for (const Track &other : tracks) {
        if (other.id == track.id || other.side != track.side)
            continue;
        const QPointF nearest = nearestOnPiece(toMm(other.from), toMm(other.to), toMm(at));
        if (QLineF(nearest, toMm(at)).length() <= nmToMm(other.width) / 2)
            return true;
    }
    return false;
}

// The pad of 'pads' on the side of 'track' holding both its ends on its
// copper or within 'reach' millimetres of it, or nullptr.
const PadPoint *padHolding(const QList<PadPoint> &pads, const Track &track, double reach)
{
    for (const PadPoint &pad : pads) {
        if (pad.on(track.side) && offPad(pad, track.from) <= reach
            && offPad(pad, track.to) <= reach)
            return &pad;
    }
    return nullptr;
}

} // namespace

QSet<ObjectId> trackStubs(const Board &board, const Library &library,
                          const QList<ZoneFill> &fills)
{
    const QList<PadPoint> pads = padPoints(board, library);
    // Copper on a side the board has none on is not judged, nor joins.
    const QSet<ObjectId> off = offSideCopper(board);
    QList<Via> vias = board.vias;
    vias.removeIf([&off](const Via &via) { return off.contains(via.id); });
    QList<Track> left = board.tracks;
    left.removeIf([&off](const Track &track) { return off.contains(track.id); });
    const auto onPad = [&pads](const Track &track, const Point &at) {
        return std::any_of(pads.cbegin(), pads.cend(), [&](const PadPoint &pad) {
            return pad.on(track.side) && joinsPad(pad, at);
        });
    };
    QSet<ObjectId> stubs;
    // A piece with nothing on an end goes, and then what hung on it.
    for (bool more = true; more;) {
        more = false;
        for (const Track &track : left) {
            for (const Point &end : {track.from, track.to}) {
                if (!onPad(track, end) && !endOnTrackCopper(vias, left, track, end)
                    && !joinedByFill(fills, track.net, track.side, end)) {
                    stubs.insert(track.id);
                    more = true;
                    break;
                }
            }
        }
        left.removeIf([&stubs](const Track &track) { return stubs.contains(track.id); });
    }
    for (const Track &track : left) {
        if (padHolding(pads, track, 0) != nullptr
            && !endOnTrackCopper(vias, left, track, track.from)
            && !endOnTrackCopper(vias, left, track, track.to)
            && !joinedByFill(fills, track.net, track.side, track.from)
            && !joinedByFill(fills, track.net, track.side, track.to))
            stubs.insert(track.id);
    }
    return stubs;
}

QSet<ObjectId> stubsOnPads(const Board &board, const Library &library, double reach)
{
    const QList<PadPoint> pads = padPoints(board, library);
    QSet<ObjectId> onPads;
    for (const ObjectId &id : trackStubs(board, library)) {
        const Track *track = findById(board.tracks, id);
        if (track != nullptr && padHolding(pads, *track, reach) != nullptr)
            onPads.insert(id);
    }
    return onPads;
}

QSet<ObjectId> tracksInside(const Board &board, const QRectF &rect)
{
    QSet<ObjectId> inside;
    for (const Track &track : board.tracks) {
        const double half = nmToMm(track.width) / 2;
        const QRectF covered = QRectF(toMm(track.from), toMm(track.to))
                                   .normalized()
                                   .adjusted(-half, -half, half, half);
        if (rect.contains(covered))
            inside.insert(track.id);
    }
    for (const Via &via : board.vias) {
        const double half = nmToMm(via.size) / 2;
        const QPointF middle = toMm(via.at);
        if (rect.contains(QRectF(middle - QPointF(half, half), middle + QPointF(half, half))))
            inside.insert(via.id);
    }
    for (const WireLink &link : board.links) {
        const double half = nmToMm(link.size) / 2;
        const QRectF covered = QRectF(toMm(link.from), toMm(link.to))
                                   .normalized()
                                   .adjusted(-half, -half, half, half);
        if (rect.contains(covered))
            inside.insert(link.id);
    }
    return inside;
}

bool insidePiece(const Track &track, const Point &at)
{
    if (at == track.from || at == track.to)
        return false;
    const Point along = track.to - track.from;
    const Point to = at - track.from;
    if (along.x * to.y - along.y * to.x != 0)
        return false;
    return std::min(track.from.x, track.to.x) <= at.x && at.x <= std::max(track.from.x, track.to.x)
           && std::min(track.from.y, track.to.y) <= at.y
           && at.y <= std::max(track.from.y, track.to.y);
}

namespace {

QSet<ObjectId> runOf(const Board &board, const QList<PadPoint> &pads, const ObjectId &id)
{
    QSet<ObjectId> run;
    if (findById(board.tracks, id) == nullptr)
        return run;
    const auto viaAtPoint = [&board](const Point &at) {
        return std::any_of(board.vias.cbegin(), board.vias.cend(),
                           [&at](const Via &via) { return via.at == at; });
    };
    // A piece another track ends on the middle of is a fork.
    const auto forked = [&board, &viaAtPoint](const Track &piece) {
        return std::any_of(board.tracks.cbegin(), board.tracks.cend(), [&](const Track &other) {
            if (other.id == piece.id)
                return false;
            for (const Point &end : {other.from, other.to}) {
                if ((other.side == piece.side || viaAtPoint(end)) && insidePiece(piece, end))
                    return true;
            }
            return false;
        });
    };
    QList<ObjectId> open = {id};
    run.insert(id);
    while (!open.isEmpty()) {
        const Track &track = *findById(board.tracks, open.takeLast());
        for (const Point &end : {track.from, track.to}) {
            // A pad ends the run.
            if (std::any_of(pads.cbegin(), pads.cend(), [&](const PadPoint &pad) {
                    return pad.at == end && pad.on(track.side);
                }))
                continue;
            // What goes on from here: on its side, or through a via on both.
            const bool via = viaAtPoint(end);
            QList<const Track *> next;
            for (const Track &other : board.tracks) {
                if (other.id != track.id && (other.side == track.side || via)
                    && (other.from == end || other.to == end))
                    next.append(&other);
            }
            // At a fork, or into a piece with a fork on it, the run stops.
            if (next.size() != 1 || forked(*next.first()))
                continue;
            if (!run.contains(next.first()->id)) {
                run.insert(next.first()->id);
                open.append(next.first()->id);
            }
        }
    }
    // The vias all of whose tracks are in it.
    for (const Via &via : board.vias) {
        bool touched = false;
        bool whole = true;
        for (const Track &track : board.tracks) {
            if (track.from != via.at && track.to != via.at)
                continue;
            touched = touched || run.contains(track.id);
            whole = whole && run.contains(track.id);
        }
        if (touched && whole)
            run.insert(via.id);
    }
    return run;
}

} // namespace

Board withLooseEndsTrimmed(const Board &board, const Library &library,
                           const QSet<ObjectId> &ids, const QList<ZoneFill> &fills)
{
    Board result = board;
    const QList<PadPoint> pads = padPoints(board, library);
    const QSet<ObjectId> off = offSideCopper(board);
    const auto onPad = [&pads](BoardSide side, const Point &at) {
        return std::any_of(pads.cbegin(), pads.cend(), [&](const PadPoint &pad) {
            return pad.on(side) && joinsPad(pad, at);
        });
    };
    // One thing gone or cut at a time, then looked at again: what hung on
    // it may hang loose now.
    for (bool more = true; more;) {
        more = false;
        // A via with copper on one side only, on no pad.
        for (int v = 0; v < result.vias.size() && !more; ++v) {
            const Via &via = result.vias.at(v);
            if (!ids.contains(via.id) || off.contains(via.id) || onPad(BoardSide::Top, via.at)
                || onPad(BoardSide::Bottom, via.at))
                continue;
            bool top = joinedByFill(fills, via.net, BoardSide::Top, via.at);
            bool bottom = joinedByFill(fills, via.net, BoardSide::Bottom, via.at);
            for (const Track &track : result.tracks) {
                const QPointF at = toMm(via.at);
                if (QLineF(nearestOnPiece(toMm(track.from), toMm(track.to), at), at).length()
                    <= nmToMm(via.size) / 2)
                    (track.side == BoardSide::Top ? top : bottom) = true;
            }
            if (!top || !bottom) {
                result.vias.removeAt(v);
                more = true;
            }
        }
        // A piece with an end on nothing: cut back to the last point where
        // copper of its side joins it, or gone when there is none.
        for (int t = 0; t < result.tracks.size() && !more; ++t) {
            const Track track = result.tracks.at(t);
            if (!ids.contains(track.id) || off.contains(track.id))
                continue;
            for (const bool fromEnd : {true, false}) {
                const Point end = fromEnd ? track.from : track.to;
                if (onPad(track.side, end) || endOnTrackCopper(result.vias, result.tracks, track, end)
                    || joinedByFill(fills, track.net, track.side, end))
                    continue;
                // The joins inside the piece: ends of tracks of its side, vias.
                std::optional<Point> nearest;
                const auto consider = [&](const Point &at) {
                    if (!insidePiece(track, at))
                        return;
                    if (!nearest
                        || QLineF(toMm(at), toMm(end)).length()
                               < QLineF(toMm(*nearest), toMm(end)).length())
                        nearest = at;
                };
                for (const Track &other : result.tracks) {
                    if (other.id != track.id && other.side == track.side) {
                        consider(other.from);
                        consider(other.to);
                    }
                }
                for (const Via &via : result.vias)
                    consider(via.at);
                if (nearest)
                    (fromEnd ? result.tracks[t].from : result.tracks[t].to) = *nearest;
                else
                    result.tracks.removeAt(t);
                more = true;
                break;
            }
        }
    }
    return result;
}

QList<PadPoint> padPoints(const Board &board, const Library &library)
{
    QList<PadPoint> points;
    for (const Placement &placement : board.placements) {
        const Footprint *footprint = library.findFootprint(placement.footprint);
        if (footprint == nullptr)
            continue;
        for (const Pad &pad : footprint->pads) {
            const CopperSides sides = padCopperSides(pad.layers, placement.side);
            points.append(PadPoint{placedPadPoint(placement, pad.at),
                                   copperOn(sides, BoardSide::Top),
                                   copperOn(sides, BoardSide::Bottom), placement.id,
                                   placement.padNets.value(pad.number),
                                   placedPadCopper(placement, pad)});
        }
    }
    for (const MountingHole &hole : board.holes) {
        if (hole.ring > 0)
            points.append(PadPoint{hole.at, holePadOn(board, hole, BoardSide::Top),
                                   holePadOn(board, hole, BoardSide::Bottom), hole.id, hole.net,
                                   CopperShape::round(hole.at, holeOuterDiameter(hole))});
    }
    // The pads at the ends of wire links, through the board.
    for (const WireLink &link : board.links) {
        for (const Point &end : {link.from, link.to})
            points.append(PadPoint{end, copperOn(board.copper, BoardSide::Top),
                                   copperOn(board.copper, BoardSide::Bottom), link.id, link.net,
                                   CopperShape::round(end, link.size)});
    }
    return points;
}

std::optional<Point> measurePointNear(const Board &board, const Library &library,
                                      const QPointF &at, double reach)
{
    QList<Point> points;
    for (const PadPoint &pad : padPoints(board, library))
        points.append(pad.at);
    for (const MountingHole &hole : board.holes)
        points.append(hole.at);
    for (const Via &via : board.vias)
        points.append(via.at);
    for (const Track &track : board.tracks)
        points.append({track.from, track.to});
    for (const OutlineCorner &corner : board.outline)
        points.append(corner.at);
    std::optional<Point> nearest;
    double best = reach;
    for (const Point &point : points) {
        const double distance = QLineF(at, QPointF(nmToMm(point.x), nmToMm(point.y))).length();
        if (distance <= best) {
            best = distance;
            nearest = point;
        }
    }
    return nearest;
}

bool onPadSquare(const Point &middle, Coord sizeX, Coord sizeY, const Point &at)
{
    const Coord half = std::max(sizeX, sizeY) / 2;
    return std::abs(at.x - middle.x) <= half && std::abs(at.y - middle.y) <= half;
}

QSet<ObjectId> trackRun(const Board &board, const Library &library, const ObjectId &id)
{
    return runOf(board, padPoints(board, library), id);
}

QSet<ObjectId> tracksOfPads(const Board &board, const Library &library,
                            const QSet<ObjectId> &ids)
{
    const QList<PadPoint> pads = padPoints(board, library);
    QSet<ObjectId> tracks;
    for (const Track &track : board.tracks) {
        if (tracks.contains(track.id))
            continue;
        const bool onPad = std::any_of(pads.cbegin(), pads.cend(), [&](const PadPoint &pad) {
            return ids.contains(pad.owner) && pad.on(track.side)
                   && (pad.at == track.from || pad.at == track.to);
        });
        if (onPad)
            tracks.unite(runOf(board, pads, track.id));
    }
    return tracks;
}

QSet<ObjectId> offSideCopper(const Board &board)
{
    QSet<ObjectId> off;
    for (const Track &track : board.tracks) {
        if (!copperOn(board.copper, track.side))
            off.insert(track.id);
    }
    if (board.copper != CopperSides::Both) {
        for (const Via &via : board.vias)
            off.insert(via.id);
    }
    return off;
}

Board withoutTracks(const Board &board, const QSet<ObjectId> &ids)
{
    Board result = board;
    result.tracks.removeIf([&ids](const Track &track) { return ids.contains(track.id); });
    result.vias.removeIf([&ids](const Via &via) { return ids.contains(via.id); });
    result.links.removeIf([&ids](const WireLink &link) { return ids.contains(link.id); });
    return result;
}

Board withoutAnyTracks(const Board &board)
{
    Board result = board;
    result.tracks.clear();
    result.vias.clear();
    result.links.clear();
    return result;
}

namespace {

// True when the way 'd' goes is one of the board's: level, upright or at 45
// degrees.
bool atBoardAngle(const Point &d)
{
    return d.x == 0 || d.y == 0 || std::abs(d.x) == std::abs(d.y);
}

// True when the tracks of 'net' on 'side' of 'board' meet at 'point' only in
// a bend: two track ends, no pad of 'pads' nor via there, and no track going
// on through it.
bool isBareBend(const Board &board, const QList<NetPad> &pads, const Point &point,
                BoardSide side, const QString &net)
{
    const QList<Track> &all = board.tracks;
    const auto ends = std::count_if(all.cbegin(), all.cend(), [&](const Track &t) {
        return t.net == net && t.side == side && t.from != t.to
               && (t.from == point || t.to == point);
    });
    if (ends != 2)
        return false;
    const bool onPad = std::any_of(pads.cbegin(), pads.cend(), [&](const NetPad &pad) {
        return pad.at == point && (side == BoardSide::Top ? pad.top : pad.bottom);
    });
    const bool through = std::any_of(all.cbegin(), all.cend(), [&](const Track &t) {
        const Point d = t.to - t.from;
        const Point p = point - t.from;
        return t.side == side && point != t.from && point != t.to
               && qint64(d.x) * p.y == qint64(d.y) * p.x
               && qMin(t.from.x, t.to.x) <= point.x && point.x <= qMax(t.from.x, t.to.x)
               && qMin(t.from.y, t.to.y) <= point.y && point.y <= qMax(t.from.y, t.to.y);
    });
    const bool onVia = std::any_of(board.vias.cbegin(), board.vias.cend(),
                                   [&point](const Via &via) { return via.at == point; });
    return !onPad && !through && !onVia;
}

// True when the first piece of 'points' goes the way 'went' does.
bool goesOn(const QList<Point> &points, const Point &went)
{
    const Point leg = points.at(1) - points.first();
    return sign(leg.x) == sign(went.x) && sign(leg.y) == sign(went.y);
}

// A piece of 'track', from 'a' to 'b', with the id 'id', facing as the
// track did when 'along' (its 'from' nearer the far end).
Track pieceOf(const Track &track, const ObjectId &id, const Point &a, const Point &b, bool along)
{
    Track result = track;
    result.id = id;
    result.from = along ? a : b;
    result.to = along ? b : a;
    return result;
}

// A track laid again (relaid()): its pieces, and whether the piece before
// it was laid again with it, the first of them.
struct Relaid
{
    QList<Track> pieces;
    bool withPrior = false;
};

// 'track', at the board's angles, with its end 'from' ('fromMoved') or
// 'to' gone to 'near', laid again at the board's angles (trackCorners())
// from its other end; 'prior' is the piece before it at that end, at the
// board's angles and staying, where the two alone meet in a bend, or null.
// With 'prior', both are laid again from where it begins when the way
// there goes on as it went: it only grows or shrinks and the bend moves,
// so that bends do not pile up from one move to the next. Else, of the two
// ways from the far end, the one going on as the track went, else the one
// leaving 'near' straight; a first piece going back over 'prior' shortens
// it instead of lying doubled on it. The piece from the far end keeps the
// track's id, the others are new.
Relaid relaid(const Track &track, bool fromMoved, const Point &near, const Track *prior)
{
    const Point far = fromMoved ? track.to : track.from;
    const Point start = prior == nullptr ? far : (prior->from == far ? prior->to : prior->from);
    // The piece before from 'start' to the second point of 'way', then the
    // track laid along 'way' from there.
    const auto withPrior = [&](const QList<Point> &way) {
        Relaid result{{}, true};
        result.pieces.append(pieceOf(*prior, prior->id, start, way.at(1), prior->from == start));
        for (int i = 2; i < way.size(); ++i)
            result.pieces.append(pieceOf(track, i == 2 ? track.id : newObjectId(), way.at(i - 1),
                                         way.at(i), !fromMoved));
        return result;
    };
    if (prior != nullptr) {
        for (const bool diagonalFirst : {false, true}) {
            const QList<Point> way = trackCorners(start, near, diagonalFirst);
            if (way.size() >= 2 && goesOn(way, far - start))
                return withPrior(way);
        }
    }
    const Point went = (fromMoved ? track.from : track.to) - far;
    QList<Point> way = trackCorners(far, near, true);
    const QList<Point> straightFirst = trackCorners(far, near, false);
    if (way.size() >= 2 && straightFirst.size() >= 2 && !goesOn(way, went)
        && goesOn(straightFirst, went))
        way = straightFirst;
    if (prior != nullptr && way.size() >= 2 && goesOn(way, start - far))
        return withPrior(way);
    Relaid result;
    for (int i = 1; i < way.size(); ++i)
        result.pieces.append(pieceOf(track, i == 1 ? track.id : newObjectId(), way.at(i - 1),
                                     way.at(i), !fromMoved));
    return result;
}

// 'after' with the tracks that ended on the pads 'was' laid on to where those
// are 'now', the same pads in the same order; see withTracksFollowingPads().
Board withTracksFollowing(const QList<NetPad> &was, const QList<NetPad> &now, const Board &after,
                          const QSet<ObjectId> &carried)
{
    const auto followed = [&was, &now](const Track &track, const Point &end) {
        std::optional<Point> moved;
        for (int i = 0; i < was.size(); ++i) {
            const NetPad &pad = was.at(i);
            const bool onSide = track.side == BoardSide::Top ? pad.top : pad.bottom;
            if (pad.at != end || pad.net != track.net || !onSide || now.at(i).net != pad.net)
                continue;
            if (now.at(i).at == pad.at)
                return end;
            if (!moved)
                moved = now.at(i).at;
        }
        return moved.value_or(end);
    };
    const QList<Track> &all = after.tracks;
    // Each track's pieces, by its index in 'all'; those laid again with the
    // one before them leave that one none.
    QHash<int, QList<Track>> pieces;
    QSet<int> taken;
    for (int t = 0; t < all.size(); ++t) {
        Track track = all.at(t);
        if (carried.contains(track.id) || taken.contains(t)) {
            if (!taken.contains(t))
                pieces.insert(t, {track});
            continue;
        }
        const Point from = followed(track, track.from);
        const Point to = followed(track, track.to);
        const bool fromMoved = from != track.from;
        const bool toMoved = to != track.to;
        // Moved whole or not at all, both ends gone their own ways, or drawn
        // at an angle of its own: it stretches.
        if (fromMoved == toMoved || !atBoardAngle(track.to - track.from)) {
            track.from = from;
            track.to = to;
            pieces.insert(t, {track});
            continue;
        }
        const Point far = fromMoved ? track.to : track.from;
        const Point near = fromMoved ? from : to;
        // The piece before it, when its far end is a bend held by nothing
        // else and that piece is at the board's angles and stays.
        int before = -1;
        if (isBareBend(after, now, far, track.side, track.net)) {
            for (int b = 0; b < all.size(); ++b) {
                const Track &other = all.at(b);
                if (b != t && other.net == track.net && other.side == track.side
                    && other.from != other.to && (other.from == far || other.to == far))
                    before = b;
            }
            if (before >= 0) {
                const Track &other = all.at(before);
                if (taken.contains(before) || carried.contains(other.id)
                    || !atBoardAngle(other.to - other.from)
                    || followed(other, other.from) != other.from
                    || followed(other, other.to) != other.to)
                    before = -1;
            }
        }
        const Track *prior = before >= 0 ? &all.at(before) : nullptr;
        const Relaid laid = relaid(track, fromMoved, near, prior);
        if (laid.withPrior) {
            taken.insert(before);
            pieces.insert(before, {});
        }
        pieces.insert(t, laid.pieces);
    }
    Board result = after;
    result.tracks.clear();
    for (int t = 0; t < all.size(); ++t)
        result.tracks.append(pieces.value(t));
    result.tracks.removeIf([](const Track &track) { return track.from == track.to; });
    return result;
}

} // namespace

Board withTracksFollowingPads(const Board &before, const Board &after, const Library &library,
                              const QSet<ObjectId> &carried)
{
    // The same pads in the same order, as only their places changed.
    const QList<NetPad> was = netPads(before, library);
    const QList<NetPad> now = netPads(after, library);
    return was.size() == now.size() ? withTracksFollowing(was, now, after, carried) : after;
}

Board withPartsFlipped(const Board &board, const Library &library, const QSet<ObjectId> &ids,
                       const Point &center)
{
    const Board flipped = withPlacementsFlipped(board, library, ids, center);
    // The same pads in the same order, as only the placements changed.
    const QList<PadPoint> was = padPoints(board, library);
    const QList<PadPoint> now = padPoints(flipped, library);
    QSet<ObjectId> left;
    if (was.size() == now.size()) {
        for (const Track &track : board.tracks) {
            for (int i = 0; i < was.size(); ++i) {
                const PadPoint &pad = was.at(i);
                if (pad.on(track.side) && !now.at(i).on(track.side)
                    && (pad.at == track.from || pad.at == track.to))
                    left.unite(runOf(board, was, track.id));
            }
        }
    }
    return withoutTracks(withTracksFollowingPads(board, flipped, library), left);
}

Board withTracksOnNewFootprints(const Board &before, const Board &after, const Library &library,
                                const QSet<ObjectId> &ids)
{
    const QList<PadPoint> pads = padPoints(before, library);
    // Where the ends on the old pads go, and the runs from pads gone.
    QList<std::pair<Point, Point>> moves;
    QSet<ObjectId> gone;
    for (const Placement &old : before.placements) {
        const Placement *now = findById(after.placements, old.id);
        if (!ids.contains(old.id) || now == nullptr)
            continue;
        const Footprint *was = library.findFootprint(old.footprint);
        const Footprint *is = library.findFootprint(now->footprint);
        if (was == nullptr || is == nullptr)
            continue;
        for (const Pad &pad : was->pads) {
            const Point from = placedPadPoint(old, pad.at);
            const auto same = std::find_if(is->pads.cbegin(), is->pads.cend(), [&pad](const Pad &p) {
                return !pad.number.isEmpty() && p.number == pad.number;
            });
            if (same == is->pads.cend()) {
                for (const Track &track : before.tracks) {
                    if (track.from == from || track.to == from)
                        gone.unite(runOf(before, pads, track.id));
                }
                continue;
            }
            const Point to = placedPadPoint(*now, same->at);
            if (to != from)
                moves.append({from, to});
        }
    }
    Board result = withoutTracks(after, gone);
    const auto moved = [&moves](const Point &end) {
        for (const auto &[from, to] : moves) {
            if (end == from)
                return to;
        }
        return end;
    };
    for (Track &track : result.tracks) {
        track.from = moved(track.from);
        track.to = moved(track.to);
    }
    result.tracks.removeIf([](const Track &track) { return track.from == track.to; });
    return result;
}

QSet<ObjectId> shortingTracks(const Board &board, const Design &design, const QSet<ObjectId> &ids)
{
    const QList<PadPoint> pads = padPoints(board, design.library);
    const TrackClasses classes(design);
    QSet<ObjectId> shorting;
    for (const Track &track : board.tracks) {
        if (!ids.contains(track.id))
            continue;
        // The clearance between it and copper of 'net'.
        const auto clearance = [&classes, &track](const QString &net) {
            return nmToMm(classes.clearanceBetween(track.net, net));
        };
        const double half = nmToMm(track.width) / 2;
        const QPointF a = toMm(track.from);
        const QPointF b = toMm(track.to);
        // Too near the copper of another net on its side.
        bool shorts = false;
        for (const Track &other : board.tracks) {
            shorts = shorts
                     || (other.side == track.side && other.net != track.net
                         && piecesApart(a, b, toMm(other.from), toMm(other.to))
                                < half + nmToMm(other.width) / 2 + clearance(other.net));
        }
        for (const Via &via : board.vias) {
            shorts = shorts
                     || (via.net != track.net
                         && QLineF(nearestOnPiece(a, b, toMm(via.at)), toMm(via.at)).length()
                                < half + nmToMm(via.size) / 2 + clearance(via.net));
        }
        // The pads it ends on are its own, whatever their nets.
        for (const PadPoint &pad : pads) {
            shorts = shorts
                     || (pad.on(track.side) && pad.net != track.net && pad.at != track.from
                         && pad.at != track.to
                         && copperApart(CopperShape::line(a, b, half), pad.copper)
                                < clearance(pad.net));
        }
        if (shorts)
            shorting.insert(track.id);
    }
    return shorting;
}

Board withoutShortingStretches(const Board &before, const Board &after, const Design &design)
{
    // The tracks whose shape changed, and those laid new: not those moved
    // whole.
    QSet<ObjectId> stretched;
    for (const Track &track : after.tracks) {
        const Track *was = findById(before.tracks, track.id);
        if (was == nullptr || track.to - track.from != was->to - was->from)
            stretched.insert(track.id);
    }
    // A shorting piece in a bend of two pieces both changed, one straight
    // and one at 45 degrees, has the bend turned the other way round
    // (trackCorners()) when that shorts nothing.
    Board result = after;
    const QList<NetPad> netPadList = netPads(after, design.library);
    // In the order of the tracks, so that the same board gives the same
    // result.
    const QSet<ObjectId> shorting = shortingTracks(after, design, stretched);
    for (const Track &each : after.tracks) {
        const ObjectId id = each.id;
        if (!shorting.contains(id))
            continue;
        const Track *track = findById(result.tracks, id);
        if (track == nullptr || shortingTracks(result, design, {id}).isEmpty())
            continue;
        for (const Point &bend : {track->from, track->to}) {
            if (!isBareBend(result, netPadList, bend, track->side, track->net))
                continue;
            const auto other = std::find_if(
                result.tracks.cbegin(), result.tracks.cend(), [&](const Track &t) {
                    return t.id != id && t.net == track->net && t.side == track->side
                           && (t.from == bend || t.to == bend);
                });
            if (other == result.tracks.cend() || !stretched.contains(other->id))
                continue;
            const Point a = track->to - track->from;
            const Point b = other->to - other->from;
            const bool straightA = a.x == 0 || a.y == 0;
            const bool straightB = b.x == 0 || b.y == 0;
            if (!atBoardAngle(a) || !atBoardAngle(b) || straightA == straightB)
                continue;
            const Point start = track->from == bend ? track->to : track->from;
            const Point end = other->from == bend ? other->to : other->from;
            // The way with the other corner: diagonal first when the piece
            // from 'start' is straight now.
            const QList<Point> way = trackCorners(start, end, straightA);
            if (way.size() != 3 || way.at(1) == bend)
                continue;
            Board trial = result;
            for (Track &t : trial.tracks) {
                if (t.id == id) {
                    (t.from == start ? t.to : t.from) = way.at(1);
                } else if (t.id == other->id) {
                    (t.from == end ? t.to : t.from) = way.at(1);
                }
            }
            if (shortingTracks(trial, design, {id, other->id}).isEmpty()) {
                result = trial;
                break;
            }
        }
    }
    const QList<PadPoint> pads = padPoints(result, design.library);
    QSet<ObjectId> gone;
    for (const ObjectId &id : shortingTracks(result, design, stretched)) {
        if (!gone.contains(id))
            gone.unite(runOf(result, pads, id));
    }
    return withoutTracks(result, gone);
}

namespace {

// The way of a track from 'from' to 'to': straight, or straight and at 45
// degrees (trackCorners()).
QList<Point> trackWay(const Point &from, const Point &to, bool anyAngle,
                      bool diagonalFirst = false)
{
    return anyAngle ? QList<Point>{from, to} : trackCorners(from, to, diagonalFirst);
}

// The pieces of the way 'points', each like 'like', the first with its id
// and the others with new ones.
QList<Track> piecesAlong(const QList<Point> &points, const Track &like)
{
    QList<Track> pieces;
    for (int i = 1; i < points.size(); ++i) {
        if (points.at(i - 1) == points.at(i))
            continue;
        Track piece = like;
        piece.id = pieces.isEmpty() ? like.id : newObjectId();
        piece.from = points.at(i - 1);
        piece.to = points.at(i);
        pieces.append(piece);
    }
    return pieces;
}

// 'board' with the track 'id' in place of 'pieces', those of 'gone' taken
// off, and 'added' put after them; no piece of no length.
Board withPiecesReplaced(const Board &board, const ObjectId &id, const QList<Track> &pieces,
                         const QSet<ObjectId> &gone, const QList<Track> &added)
{
    Board result = board;
    result.tracks.clear();
    for (const Track &track : board.tracks) {
        if (track.id == id)
            result.tracks.append(pieces);
        else if (!gone.contains(track.id))
            result.tracks.append(track);
    }
    result.tracks.append(added);
    result.tracks.removeIf([](const Track &track) { return track.from == track.to; });
    return result;
}

// The pieces of 'board' on 'side' ending at 'at', but for 'id'.
QList<const Track *> piecesAt(const Board &board, BoardSide side, const Point &at,
                              const ObjectId &id)
{
    QList<const Track *> pieces;
    for (const Track &track : board.tracks) {
        if (track.id != id && track.side == side && (track.from == at || track.to == at))
            pieces.append(&track);
    }
    return pieces;
}

// Whether a via of 'board' or one of its pads 'pads' (padPoints()) on
// 'side' is at 'at'.
bool padOrViaAt(const Board &board, const QList<PadPoint> &pads, BoardSide side, const Point &at)
{
    return std::any_of(board.vias.cbegin(), board.vias.cend(),
                       [&at](const Via &via) { return via.at == at; })
           || std::any_of(pads.cbegin(), pads.cend(), [&](const PadPoint &pad) {
                  return pad.at == at && pad.on(side);
              });
}

} // namespace

bool joinedBeside(const Board &board, const Library &library, const Track &track, const Point &at)
{
    const QList<PadPoint> pads = padPoints(board, library);
    if (std::any_of(pads.cbegin(), pads.cend(), [&](const PadPoint &pad) {
            return pad.on(track.side) && pad.net == track.net && joinsPad(pad, at);
        }))
        return true;
    QList<Via> vias = board.vias;
    vias.removeIf([&track](const Via &via) { return via.net != track.net; });
    QList<Track> tracks = board.tracks;
    tracks.removeIf([&track](const Track &other) {
        return other.net != track.net || other.from == track.from || other.from == track.to
               || other.to == track.from || other.to == track.to;
    });
    return endOnTrackCopper(vias, tracks, track, at);
}

namespace {

// How far off the middle line of a track, in millimetres, a point rounded to
// whole nanometres may be and still lie on it.
const double ON_LINE_MM = 1e-5;

// Whether 'at' lies on the middle line of 'track', its ends too.
bool onLine(const Track &track, const Point &at)
{
    return QLineF(nearestOnPiece(toMm(track.from), toMm(track.to), toMm(at)), toMm(at)).length()
           <= ON_LINE_MM;
}

// The same, but not at its ends.
bool onMiddle(const Track &track, const Point &at)
{
    return at != track.from && at != track.to && onLine(track, at);
}

// The track of 'board' on 'side' and of 'net' that goes on through 'at',
// its ends elsewhere, but for 'id': what ends there is joined to it. Null
// when there is none.
const Track *trackThrough(const Board &board, BoardSide side, const QString &net, const Point &at,
                          const ObjectId &id = ObjectId())
{
    for (const Track &track : board.tracks) {
        if (track.id != id && track.side == side && track.net == net && onMiddle(track, at))
            return &track;
    }
    return nullptr;
}

Coord dot(const Point &a, const Point &b)
{
    return a.x * b.x + a.y * b.y;
}

Coord cross(const Point &a, const Point &b)
{
    return a.x * b.y - a.y * b.x;
}

// Where the line through 'a' along 'alongA' meets the one through 'b' along
// 'alongB'; nothing when they run alike.
std::optional<Point> linesMeet(const Point &a, const Point &alongA, const Point &b,
                               const Point &alongB)
{
    const double turn = double(cross(alongA, alongB));
    if (turn == 0)
        return std::nullopt;
    const double part = double(cross(b - a, alongB)) / turn;
    return Point{a.x + Coord(std::llround(part * double(alongA.x))),
                 a.y + Coord(std::llround(part * double(alongA.y)))};
}

// Whether what was joined to the tracks of 'before' that are laid otherwise
// in 'after', or gone, is joined to a track there still: the tracks ending
// on the middle of one, the vias on one, and the pads of its net one ended
// on, beside their middle too.
bool keepsJoined(const Board &before, const Board &after, const Library &library)
{
    const QList<PadPoint> pads = padPoints(before, library);
    for (const Track &was : before.tracks) {
        const Track *now = findById(after.tracks, was.id);
        if (now != nullptr && now->from == was.from && now->to == was.to)
            continue;
        const auto alike = [&was](const Track &track) {
            return track.side == was.side && track.net == was.net;
        };
        for (const Track &stem : after.tracks) {
            if (stem.id == was.id || !alike(stem))
                continue;
            for (const Point &end : {stem.from, stem.to}) {
                // An end the move has brought there was not joined to it.
                if (!onMiddle(was, end)
                    || piecesAt(before, was.side, end, was.id).isEmpty())
                    continue;
                if (std::none_of(after.tracks.cbegin(), after.tracks.cend(),
                                 [&](const Track &track) {
                                     return track.id != stem.id && alike(track)
                                            && onLine(track, end);
                                 }))
                    return false;
            }
        }
        for (const Via &via : before.vias) {
            const auto onVia = [&via](const Track &track) {
                return QLineF(nearestOnPiece(toMm(track.from), toMm(track.to), toMm(via.at)),
                              toMm(via.at))
                           .length()
                       <= nmToMm(via.size) / 2;
            };
            if (via.net == was.net && onVia(was)
                && std::none_of(after.tracks.cbegin(), after.tracks.cend(),
                                [&](const Track &track) {
                                    return track.net == was.net && onVia(track);
                                }))
                return false;
        }
        for (const PadPoint &pad : pads) {
            const auto joins = [&pad](const Track &track) {
                return track.net == pad.net && pad.on(track.side)
                       && (joinsPad(pad, track.from) || joinsPad(pad, track.to));
            };
            if (!pad.net.isEmpty() && joins(was)
                && std::none_of(after.tracks.cbegin(), after.tracks.cend(), joins)
                && std::none_of(after.vias.cbegin(), after.vias.cend(), [&pad](const Via &via) {
                       return via.net == pad.net && joinsPad(pad, via.at);
                   }))
                return false;
        }
    }
    return true;
}

// 'stem' with its end 'atTo', else its start, led along its way to the
// nearest of 'pieces' it meets; nothing when it meets none, or would shrink
// to nothing or turn back.
std::optional<Track> ledOnto(const Track &stem, bool atTo, const QList<Track> &pieces)
{
    const Point end = atTo ? stem.to : stem.from;
    const Point far = atTo ? stem.from : stem.to;
    std::optional<Point> nearest;
    for (const Track &piece : pieces) {
        const std::optional<Point> meet =
            linesMeet(far, end - far, piece.from, piece.to - piece.from);
        if (!meet || dot(*meet - far, end - far) <= 0 || !onLine(piece, *meet))
            continue;
        if (!nearest
            || QLineF(toMm(*meet), toMm(end)).length()
                   < QLineF(toMm(*nearest), toMm(end)).length())
            nearest = meet;
    }
    if (!nearest)
        return std::nullopt;
    Track led = stem;
    (atTo ? led.to : led.from) = *nearest;
    return led;
}

// 'b' goes on straight from 'a' at 'at', an end of both, as one track: the
// same net and width, in one line.
bool goesOnStraight(const Track &a, const Track &b, const Point &at)
{
    const Point wayA = (a.from == at ? a.to : a.from) - at;
    const Point wayB = (b.from == at ? b.to : b.from) - at;
    return a.width == b.width && a.net == b.net && cross(wayA, wayB) == 0 && dot(wayA, wayB) < 0;
}

// 'board' with no piece twice, and with every two pieces of one track that
// go on straight from each other, alone at their point with no pad, no via
// and no track going through there, made one. A piece the autorouter laid
// and one laid by hand stay two, as it may take up its own alone; of two in
// one place the one laid by hand is kept. 'may', when set, says which two
// pieces may be made one at all.
Board withPiecesMerged(const Board &board, const Library &library,
                       const std::function<bool(const Track &, const Track &)> &may = {})
{
    Board result = board;
    // Only tracks change here, so the pads stay as they are.
    const QList<PadPoint> pads = padPoints(board, library);
    QList<Track> &tracks = result.tracks;
    for (int i = 0; i < tracks.size(); ++i) {
        for (int j = int(tracks.size()) - 1; j > i; --j) {
            const Track &a = tracks.at(i);
            const Track &b = tracks.at(j);
            if (a.side == b.side && a.net == b.net
                && ((a.from == b.from && a.to == b.to) || (a.from == b.to && a.to == b.from))
                && (!may || may(a, b))) {
                if (a.autorouted && !b.autorouted)
                    tracks[i] = b;
                tracks.removeAt(j);
            }
        }
    }
    for (bool merged = true; merged;) {
        merged = false;
        for (int i = 0; i < tracks.size() && !merged; ++i) {
            for (const bool atTo : {false, true}) {
                const Track &track = tracks.at(i);
                const Point end = atTo ? track.to : track.from;
                const QList<const Track *> others = piecesAt(result, track.side, end, track.id);
                if (others.size() != 1 || padOrViaAt(result, pads, track.side, end))
                    continue;
                const Track &other = *others.first();
                const Point far = atTo ? track.from : track.to;
                const Point otherFar = other.from == end ? other.to : other.from;
                if (!goesOnStraight(track, other, end) || track.autorouted != other.autorouted
                    || (may && !may(track, other))
                    || trackThrough(result, track.side, track.net, end) != nullptr)
                    continue;
                const ObjectId otherId = other.id;
                tracks[i].from = far;
                tracks[i].to = otherFar;
                tracks.removeIf([&otherId](const Track &piece) { return piece.id == otherId; });
                merged = true;
                break;
            }
        }
    }
    return result;
}

} // namespace

ObjectId cornerNeighbour(const Board &board, const Library &library, const ObjectId &id,
                         bool atTo)
{
    const Track *track = findById(board.tracks, id);
    if (track == nullptr)
        return ObjectId();
    const Point at = atTo ? track->to : track->from;
    const QList<const Track *> others = piecesAt(board, track->side, at, id);
    if (others.size() != 1 || trackThrough(board, track->side, track->net, at) != nullptr
        || padOrViaAt(board, padPoints(board, library), track->side, at))
        return ObjectId();
    return others.first()->id;
}

Board withTrackLaid(const Board &board, const Library &library, const Track &track,
                    const QSet<ObjectId> &apart)
{
    Board result = board;
    Track laid = track;
    result.tracks.append(laid);
    for (const bool atTo : {false, true}) {
        const ObjectId otherId = cornerNeighbour(result, library, laid.id, atTo);
        if (otherId.isNull() || apart.contains(otherId))
            continue;
        const Track other = *findById(result.tracks, otherId);
        Point &end = atTo ? laid.to : laid.from;
        if (other.necked || !goesOnStraight(laid, other, end))
            continue;
        end = other.from == end ? other.to : other.from;
        result.tracks.removeIf([&](const Track &piece) {
            return piece.id == otherId || piece.id == laid.id;
        });
        result.tracks.append(laid);
    }
    return result;
}

Board withTrackCornerMoved(const Board &board, const Library &library, const ObjectId &id,
                           bool atTo, const Point &to, bool anyAngle)
{
    const ObjectId otherId = cornerNeighbour(board, library, id, atTo);
    if (otherId.isNull())
        return board;
    const Track &track = *findById(board.tracks, id);
    const Track &other = *findById(board.tracks, otherId);
    const Point corner = atTo ? track.to : track.from;
    const Point far = atTo ? track.from : track.to;
    const Point otherFar = other.from == corner ? other.to : other.from;
    // From the far end of the one through the corner to that of the other;
    // off a bend in a straight track (withTrackBend()) both keep to its line
    // at their far ends.
    const Point way = corner - far;
    const bool straight = cross(way, otherFar - corner) == 0;
    const bool slanted = way.x != 0 && way.y != 0;
    const QList<Track> first =
        piecesAlong(trackWay(far, to, anyAngle, straight && slanted), track);
    QList<Track> added =
        piecesAlong(trackWay(to, otherFar, anyAngle, straight && !slanted), other);
    const QList<Track> pieces = first + added;
    QSet<ObjectId> gone = {otherId};
    // A piece ending on the middle of either keeps its way, made longer or
    // shorter to meet them again; when it cannot, the corner is not moved.
    for (const Track &stem : board.tracks) {
        if (stem.id == id || stem.id == otherId || stem.side != track.side
            || stem.net != track.net)
            continue;
        Track led = stem;
        for (const bool stemTo : {false, true}) {
            const Point end = stemTo ? stem.to : stem.from;
            if ((!onMiddle(track, end) && !onMiddle(other, end))
                || std::any_of(pieces.cbegin(), pieces.cend(),
                               [&end](const Track &piece) { return onLine(piece, end); }))
                continue;
            const std::optional<Track> onto = ledOnto(led, stemTo, pieces);
            if (!onto)
                return board;
            led = *onto;
        }
        if (led.from != stem.from || led.to != stem.to) {
            gone.insert(stem.id);
            added.append(led);
        }
    }
    const Board laid = withPiecesReplaced(board, id, first, gone, added);
    return keepsJoined(board, laid, library) ? withPiecesMerged(laid, library) : board;
}

std::optional<Board> withTrackBend(const Board &board, const Library &library, const ObjectId &id,
                                   const QPointF &at, Coord gridStep)
{
    const Track *track = findById(board.tracks, id);
    if (track == nullptr || !atBoardAngle(track->to - track->from))
        return std::nullopt;
    const QPointF nearest = nearestOnPiece(toMm(track->from), toMm(track->to), at);
    const Point way = track->to - track->from;
    Point bend = track->from;
    if (way.x == 0) {
        bend.y = snapToGrid(mmToNm(nearest.y()), gridStep);
    } else {
        bend.x = snapToGrid(mmToNm(nearest.x()), gridStep);
        bend.y += sign(way.x) * sign(way.y) * (bend.x - track->from.x);
    }
    if (!insidePiece(*track, bend))
        return std::nullopt;
    const Board bent = withPiecesReplaced(
        board, id, piecesAlong({track->from, bend, track->to}, *track), {}, {});
    // Held by a pad, a via or another track there, it is no bend to drag.
    const ObjectId other = cornerNeighbour(bent, library, id, true);
    if (other.isNull())
        return std::nullopt;
    return withTracksByHand(bent, {id, other});
}

QList<Point> straightBends(const Board &board, const Library &library)
{
    // The pieces ending at each point of each side.
    QHash<QPair<Coord, Coord>, QList<const Track *>> ends[2];
    for (const Track &track : board.tracks) {
        for (const Point &end : {track.from, track.to})
            ends[track.side == BoardSide::Top ? 0 : 1][{end.x, end.y}].append(&track);
    }
    QList<Point> bends;
    // Looked up only once a bend is found, as few boards have one.
    std::optional<QList<PadPoint>> pads;
    for (const auto &side : ends) {
        for (auto it = side.cbegin(); it != side.cend(); ++it) {
            const Point at{it.key().first, it.key().second};
            const QList<const Track *> &pieces = it.value();
            if (pieces.size() != 2 || !goesOnStraight(*pieces.at(0), *pieces.at(1), at))
                continue;
            if (!pads)
                pads = padPoints(board, library);
            if (!padOrViaAt(board, *pads, pieces.at(0)->side, at)
                && trackThrough(board, pieces.at(0)->side, pieces.at(0)->net, at) == nullptr)
                bends.append(at);
        }
    }
    return bends;
}

namespace {

// The move 'delta' across the piece 'track': a level or upright one by the
// other coordinate, a slanted one by whole cells of 'gridStep' across it,
// another as it is.
Point pieceAcross(const Track &track, const Point &delta, Coord gridStep)
{
    const Point way = track.to - track.from;
    if (way.x == 0)
        return Point{delta.x, 0};
    if (way.y == 0)
        return Point{0, delta.y};
    if (std::llabs(way.x) == std::llabs(way.y)) {
        const bool falling = (way.x > 0) == (way.y > 0);
        const Coord step =
            snapToGrid(falling ? (delta.x - delta.y) / 2 : (delta.x + delta.y) / 2, gridStep);
        return falling ? Point{step, -step} : Point{step, step};
    }
    return delta;
}

// withTrackPieceMoved() with the pieces that go on straight from each other
// not made one yet.
Board pieceMoved(const Board &board, const Library &library, const ObjectId &id,
                 const Point &delta, Coord gridStep)
{
    const Track *found = findById(board.tracks, id);
    if (found == nullptr)
        return board;
    const Track track = *found;
    const Point way = track.to - track.from;
    const Point across = pieceAcross(track, delta, gridStep);
    if (across == Point())
        return board;
    // Each end: the piece going on from it keeps its way, made longer or
    // shorter to meet the piece moved; when it cannot (it runs along the
    // piece, or would turn back), it is laid again to the end moved at the
    // board's angles, with the piece before it (relaid()), when both are at
    // them; else, and at an end on a pad, a via or a fork, a piece straight
    // across joins the old end to the new; an end on the middle of another
    // track slides along that one's line; a free end moves.
    Track moved = track;
    moved.from = track.from + across;
    moved.to = track.to + across;
    QSet<ObjectId> gone;
    QList<Track> added;
    // The tracks an end slides along.
    QSet<ObjectId> bases;
    for (const bool atTo : {false, true}) {
        const Point end = atTo ? track.to : track.from;
        Point &movedEnd = atTo ? moved.to : moved.from;
        const ObjectId otherId = cornerNeighbour(board, library, id, atTo);
        if (!otherId.isNull()) {
            const Track &other = *findById(board.tracks, otherId);
            const Point far = other.from == end ? other.to : other.from;
            const std::optional<Point> meet = linesMeet(far, end - far, movedEnd, way);
            if (meet && dot(*meet - far, end - far) >= 0) {
                Track longer = other;
                (other.from == end ? longer.from : longer.to) = *meet;
                gone.insert(otherId);
                added.append(longer);
                movedEnd = *meet;
                continue;
            }
            if (!gone.contains(otherId) && atBoardAngle(other.to - other.from)) {
                const bool otherFromAtEnd = other.from == end;
                const ObjectId priorId =
                    cornerNeighbour(board, library, otherId, otherFromAtEnd);
                const Track *prior = priorId.isNull() ? nullptr : findById(board.tracks, priorId);
                // Past a bend in a straight track (withTrackBend()) only the
                // rest of that line is laid again.
                if (prior != nullptr
                    && (priorId == id || gone.contains(priorId)
                        || cross(other.to - other.from, way) == 0
                        || !atBoardAngle(prior->to - prior->from)))
                    prior = nullptr;
                Relaid laid = relaid(other, otherFromAtEnd, movedEnd, prior);
                laid.pieces.removeIf([](const Track &t) { return t.from == t.to; });
                gone.insert(otherId);
                added.append(laid.pieces);
                if (laid.withPrior)
                    gone.insert(priorId);
                continue;
            }
        } else if (!padOrViaAt(board, padPoints(board, library), track.side, end)
                   && piecesAt(board, track.side, end, id).isEmpty()) {
            const Track *base = trackThrough(board, track.side, track.net, end, id);
            if (base != nullptr && atBoardAngle(way) && atBoardAngle(base->to - base->from)) {
                const std::optional<Point> meet =
                    linesMeet(base->from, base->to - base->from, movedEnd, way);
                if (meet) {
                    movedEnd = *meet;
                    bases.insert(base->id);
                    // Past the end of that track a piece goes on from it.
                    const QPointF nearest =
                        nearestOnPiece(toMm(base->from), toMm(base->to), toMm(*meet));
                    if (QLineF(nearest, toMm(*meet)).length() > ON_LINE_MM) {
                        const bool pastTo =
                            dot(*meet - base->from, base->to - base->from) > 0;
                        Track onward = *base;
                        onward.id = newObjectId();
                        onward.from = pastTo ? base->to : base->from;
                        onward.to = *meet;
                        added.append(onward);
                    }
                    continue;
                }
            }
            if (base == nullptr && !joinedBeside(board, library, track, end))
                continue;
        }
        Track joiner = track;
        joiner.id = newObjectId();
        joiner.from = end;
        joiner.to = movedEnd;
        added.append(joiner);
    }
    // Moved past where the pieces on either side meet, it would shrink to
    // nothing or turn round between them: not moved.
    if (dot(moved.to - moved.from, way) <= 0)
        return board;
    // A piece ending on it between its ends keeps its way too, made longer
    // or shorter to meet it again; when it cannot (it runs along the piece,
    // would shrink to nothing or turn back, or would miss the piece moved),
    // the piece is not moved.
    for (const Track &stem : board.tracks) {
        if (stem.side != track.side)
            continue;
        for (const bool atTo : {false, true}) {
            const Point end = atTo ? stem.to : stem.from;
            if (stem.id == id || !onMiddle(track, end))
                continue;
            // One laid again already, in a loop back to the piece, neither.
            const std::optional<Track> led = ledOnto(stem, atTo, {moved});
            if (!led || gone.contains(stem.id))
                return board;
            gone.insert(stem.id);
            added.append(*led);
        }
    }
    // Nor is it when a track an end slides along is itself laid again.
    if (bases.intersects(gone))
        return board;
    // What is joined to a piece made shorter, or is a via on the piece moved,
    // must still be; else the piece is not moved, as that would be left
    // hanging.
    const Board laid = withPiecesReplaced(board, id, {moved}, gone, added);
    return keepsJoined(board, laid, library) ? laid : board;
}

} // namespace

Board withTrackPieceMoved(const Board &board, const Library &library, const ObjectId &id,
                          const Point &delta, Coord gridStep)
{
    const Board laid = pieceMoved(board, library, id, delta, gridStep);
    return laid == board ? board : withPiecesMerged(laid, library);
}

// Two gaps this much apart, in millimetres, are the same one measured twice.
const double SAME_GAP_MM = 1e-6;

QSet<ObjectId> changedTracks(const Board &before, const Board &after)
{
    QSet<ObjectId> changed;
    for (const Track &track : after.tracks) {
        const Track *was = findById(before.tracks, track.id);
        if (was == nullptr || was->from != track.from || was->to != track.to)
            changed.insert(track.id);
    }
    return changed;
}

namespace {

// moveHold() for the vias of 'after' that stood elsewhere in 'before'.
TrackHold viasHold(const Board &before, const Board &after, const Design &design)
{
    const Rules &rules = design.project.rules;
    for (const Via &via : after.vias) {
        const Via *was = findById(before.vias, via.id);
        if (was == nullptr || was->at == via.at)
            continue;
        const CopperShape shape = CopperShape::round(via.at, via.size);
        const CopperShape wasShape = CopperShape::round(was->at, was->size);
        // Nearer to 'copper' than 'wanted' millimetres, and than it was.
        const auto tooNear = [&](const CopperShape &copper, double wanted) {
            const double apart = copperApart(shape, copper);
            return apart < wanted && copperApart(wasShape, copper) > apart + SAME_GAP_MM;
        };
        const TrackClasses classes(design);
        const auto shorts = [&](const CopperShape &copper, const QString &net) {
            return net != via.net
                   && tooNear(copper, nmToMm(classes.clearanceBetween(via.net, net)));
        };
        for (const Track &track : after.tracks) {
            if (shorts(CopperShape::line(toMm(track.from), toMm(track.to),
                                         nmToMm(track.width) / 2),
                       track.net))
                return TrackHold::Short;
        }
        for (const Via &other : after.vias) {
            if (shorts(CopperShape::round(other.at, other.size), other.net))
                return TrackHold::Short;
        }
        for (const PadPoint &pad : padPoints(after, design.library)) {
            if (shorts(pad.copper, pad.net))
                return TrackHold::Short;
            // Copper on one side only, as the autorouter tells an SMD pad.
            if (pad.net == via.net && pad.top != pad.bottom && tooNear(pad.copper, SAME_GAP_MM))
                return TrackHold::SmdPad;
        }
        for (const MountingHole &hole : after.holes) {
            const bool ringed = hole.ring > 0 && holePadOn(after, hole, BoardSide::Top)
                                && holePadOn(after, hole, BoardSide::Bottom);
            if (!ringed
                && tooNear(CopperShape::round(hole.at, drilledDiameter(hole.drill, rules)),
                           nmToMm(rules.clearance)))
                return TrackHold::Hole;
        }
        // Its hole into another, of its own net too.
        Board others = after;
        others.vias.removeIf([&via](const Via &other) { return other.id == via.id; });
        const Coord drill = drilledDiameter(via.drill, rules);
        for (const DrillHole &hole : drillHoles(others, design.library, rules)) {
            if (holesMeet(DrillHole{via.at, drill, true}, hole)
                && !holesMeet(DrillHole{was->at, drill, true}, hole))
                return TrackHold::Hole;
        }
        const QPainterPath outline = boardEdgePath(after);
        for (const QPolygonF &edge : boardEdgeLines(after)) {
            // Off the board, less than any distance, as for a track.
            const auto toEdge = [&](const CopperShape &round, const Point &at) {
                if (!outline.contains(toMm(at)))
                    return std::numeric_limits<double>::lowest();
                double apart = std::numeric_limits<double>::max();
                for (int i = 0; i + 1 < edge.size(); ++i)
                    apart = std::min(apart, copperApart(round, CopperShape::line(
                                                                   edge.at(i), edge.at(i + 1), 0)));
                return apart;
            };
            const double apart = toEdge(shape, via.at);
            if (apart < nmToMm(rules.edgeClearance)
                && toEdge(wasShape, was->at) > apart + SAME_GAP_MM)
                return TrackHold::Edge;
        }
        const auto inArea = [&after](const CopperShape &round) {
            return std::any_of(after.zones.cbegin(), after.zones.cend(), [&](const Zone &zone) {
                return zone.kind == ZoneKind::KeepOut
                       && copperInArea(toPolygon(zone.points), round).has_value();
            });
        };
        if (inArea(shape) && !inArea(wasShape))
            return TrackHold::Area;
    }
    return TrackHold::None;
}

} // namespace

TrackHold moveHold(const Board &before, const Board &after, const Design &design)
{
    const TrackHold ofVias = viasHold(before, after, design);
    if (ofVias != TrackHold::None)
        return ofVias;
    // The tracks of 'before' laid otherwise in 'after', or gone.
    QList<Track> were;
    for (const Track &track : before.tracks) {
        const Track *now = findById(after.tracks, track.id);
        if (now == nullptr || now->from != track.from || now->to != track.to)
            were.append(track);
    }
    const auto shapeOf = [](const Track &track) {
        return CopperShape::line(toMm(track.from), toMm(track.to), nmToMm(track.width) / 2);
    };
    const Rules &rules = design.project.rules;
    const QList<PadPoint> pads = padPoints(after, design.library);
    const TrackClasses classes(design);
    const QPainterPath outline = boardEdgePath(after);
    const QList<QPolygonF> edgeLines = boardEdgeLines(after);
    // How far a track is from 'edge': off the board, less than any distance,
    // so that it can be dragged back over the edge.
    const auto toEdge = [&](const Track &track, const QPolygonF &edge) {
        if (!outline.contains(toMm(track.from)) || !outline.contains(toMm(track.to)))
            return std::numeric_limits<double>::lowest();
        const CopperShape shape = shapeOf(track);
        double apart = std::numeric_limits<double>::max();
        for (int i = 0; i + 1 < edge.size(); ++i)
            apart = std::min(apart, copperApart(shape, CopperShape::line(edge.at(i),
                                                                         edge.at(i + 1), 0)));
        return apart;
    };
    const QSet<ObjectId> changed = changedTracks(before, after);
    for (const Track &track : after.tracks) {
        if (!changed.contains(track.id))
            continue;
        const CopperShape shape = shapeOf(track);
        // Whether 'test' holds for one of the tracks there before.
        const auto held = [&](const auto &test) {
            return std::any_of(were.cbegin(), were.cend(), [&](const Track &was) {
                return was.side == track.side && was.net == track.net && test(was);
            });
        };
        // Whether it is nearer to 'copper' than 'clearance', and nearer than
        // the tracks there before were.
        const auto tooNear = [&](const CopperShape &copper, Coord clearance) {
            const double apart = copperApart(shape, copper);
            return apart < nmToMm(clearance) && !held([&](const Track &was) {
                return copperApart(shapeOf(was), copper) <= apart + SAME_GAP_MM;
            });
        };
        const auto shorts = [&](const CopperShape &copper, const QString &net) {
            return net != track.net
                   && tooNear(copper, classes.clearanceBetween(track.net, net));
        };
        for (const Track &other : after.tracks) {
            if (other.side == track.side && shorts(shapeOf(other), other.net))
                return TrackHold::Short;
        }
        for (const Via &via : after.vias) {
            if (shorts(CopperShape::round(via.at, via.size), via.net))
                return TrackHold::Short;
        }
        // Also the pads it ends on now: one of another net it ended on
        // before was as near then.
        for (const PadPoint &pad : pads) {
            if (pad.on(track.side) && shorts(pad.copper, pad.net))
                return TrackHold::Short;
        }
        for (const MountingHole &hole : after.holes) {
            if (!(hole.ring > 0 && holePadOn(after, hole, track.side))
                && tooNear(CopperShape::round(hole.at, drilledDiameter(hole.drill, rules)),
                           rules.clearance))
                return TrackHold::Hole;
        }
        for (const QPolygonF &edge : edgeLines) {
            const double apart = toEdge(track, edge);
            if (apart < nmToMm(rules.edgeClearance) && !held([&](const Track &was) {
                    return toEdge(was, edge) <= apart + SAME_GAP_MM;
                }))
                return TrackHold::Edge;
        }
        const auto inArea = [&after](const Track &piece) { return trackInKeepOut(after, piece); };
        if (inArea(track) && !held(inArea))
            return TrackHold::Area;
    }
    return TrackHold::None;
}

namespace {

// The last of the boards 'step' makes for 1 to 'count' that changes the
// board of 'design' and that nothing holds back (moveHold()), up to the
// first that is not so.
Board lastClearStep(const Design &design, int count, const std::function<Board(int)> &step,
                    TrackHold *held)
{
    Board last = design.board;
    TrackHold hold = TrackHold::None;
    for (int k = 1; k <= count; ++k) {
        const Board next = step(k);
        if (next == design.board) {
            hold = TrackHold::Blocked;
            break;
        }
        hold = moveHold(design.board, next, design);
        if (hold != TrackHold::None)
            break;
        last = next;
    }
    if (held != nullptr)
        *held = hold;
    return last;
}

// The number of grid steps 'gridStep' in the longer coordinate of 'd',
// rounded up.
int gridSteps(const Point &d, Coord gridStep)
{
    const Coord longer = std::max(std::llabs(d.x), std::llabs(d.y));
    if (gridStep <= 0)
        return longer > 0 ? 1 : 0;
    return int((longer + gridStep - 1) / gridStep);
}

// 'd' * k / 'count' on the grid 'gridStep', the last exactly 'd'.
Point gridPart(const Point &d, int k, int count, Coord gridStep)
{
    if (k >= count || gridStep <= 0)
        return d;
    return Point{snapToGrid(Coord(qint64(d.x) * k / count), gridStep),
                 snapToGrid(Coord(qint64(d.y) * k / count), gridStep)};
}

} // namespace

Board withTrackPieceMovedClear(const Design &design, const ObjectId &id, const Point &delta,
                               Coord gridStep, TrackHold *held)
{
    const Track *track = findById(design.board.tracks, id);
    if (held != nullptr)
        *held = TrackHold::None;
    if (track == nullptr)
        return design.board;
    // The move across the piece, as withTrackPieceMoved() takes it, in
    // steps of the grid.
    const Point across = pieceAcross(*track, delta, gridStep);
    const int count = gridSteps(across, gridStep);
    return lastClearStep(
        design, count,
        [&](int k) {
            return withTrackPieceMoved(design.board, design.library, id,
                                       gridPart(across, k, count, gridStep), gridStep);
        },
        held);
}

std::optional<Board> withTrackPieceMovedRound(const Design &design, const ObjectId &id,
                                              const Point &delta, const QPointF &at,
                                              Coord gridStep)
{
    const Track *track = findById(design.board.tracks, id);
    if (track == nullptr)
        return std::nullopt;
    const Point across = pieceAcross(*track, delta, gridStep);
    if (across == Point())
        return std::nullopt;
    Track moved = *track;
    moved.from = track->from + across;
    moved.to = track->to + across;
    const std::optional<Board> joined = withPieceJoinedRound(design, moved, at);
    if (!joined || !keepsJoined(design.board, *joined, design.library))
        return std::nullopt;
    const Board merged = withPiecesMerged(*joined, design.library);
    if (moveHold(design.board, merged, design) != TrackHold::None)
        return std::nullopt;
    return merged;
}

Board withTrackCornerMovedClear(const Design &design, const ObjectId &id, bool atTo,
                                const Point &to, bool anyAngle, Coord gridStep,
                                TrackHold *held)
{
    const Track *track = findById(design.board.tracks, id);
    if (held != nullptr)
        *held = TrackHold::None;
    if (track == nullptr)
        return design.board;
    const Point corner = atTo ? track->to : track->from;
    const Point d = to - corner;
    const int count = gridSteps(d, gridStep);
    return lastClearStep(
        design, count,
        [&](int k) {
            return withTrackCornerMoved(design.board, design.library, id, atTo,
                                        corner + gridPart(d, k, count, gridStep), anyAngle);
        },
        held);
}

namespace {

// Whether the pads, tracks and vias of 'net' joined to each other in 'before'
// still are in 'after', where only tracks and vias differ; those gone from it
// do not count.
bool keepsNetJoined(const Board &before, const Board &after, const Library &library,
                    const QString &net)
{
    QList<NetPad> pads = netPads(before, library);
    pads.removeIf([&net](const NetPad &pad) { return pad.net != net; });
    // What each pad, by its index, and each track and via is joined in.
    const auto groups = [&pads, &net](Board board) {
        board.tracks.removeIf([&net](const Track &track) { return track.net != net; });
        board.vias.removeIf([&net](const Via &via) { return via.net != net; });
        board.links.removeIf([&net](const WireLink &link) { return link.net != net; });
        const QList<int> roots = copperRoots(board, pads);
        QHash<ObjectId, int> ofCopper;
        int i = int(pads.size());
        for (const Track &track : std::as_const(board.tracks))
            ofCopper.insert(track.id, roots.at(i++));
        for (const Via &via : std::as_const(board.vias))
            ofCopper.insert(via.id, roots.at(i++));
        return std::make_pair(roots.mid(0, pads.size()), ofCopper);
    };
    const auto was = groups(before);
    const auto now = groups(after);
    // The group in 'after' of each group of 'before'.
    QHash<int, int> became;
    const auto together = [&became](int group, int there) {
        const auto it = became.constFind(group);
        if (it != became.cend())
            return it.value() == there;
        became.insert(group, there);
        return true;
    };
    for (int p = 0; p < pads.size(); ++p) {
        if (!together(was.first.at(p), now.first.at(p)))
            return false;
    }
    for (auto it = was.second.cbegin(); it != was.second.cend(); ++it) {
        const auto there = now.second.constFind(it.key());
        if (there != now.second.cend() && !together(it.value(), there.value()))
            return false;
    }
    return true;
}

} // namespace

Board withViaMoved(const Board &board, const Library &library, const ObjectId &id, const Point &to)
{
    const Via *via = findById(board.vias, id);
    if (via == nullptr || via->at == to)
        return board;
    const Point from = via->at;
    const QString net = via->net;
    // A track going through it is cut in two there, for both to follow.
    Board cut = board;
    for (int t = 0; t < board.tracks.size(); ++t) {
        const Track &track = board.tracks.at(t);
        if (track.net != net || !onMiddle(track, from))
            continue;
        Track rest = track;
        rest.id = newObjectId();
        rest.from = from;
        cut.tracks[t].to = from;
        cut.tracks.append(rest);
    }
    Board moved = cut;
    for (Via &each : moved.vias) {
        if (each.id == id)
            each.at = to;
    }
    // The via as one more pad of the board, the only one to move.
    QList<NetPad> was = netPads(board, library);
    NetPad pad;
    pad.at = from;
    pad.sizeX = pad.sizeY = via->size;
    pad.net = net;
    was.append(pad);
    QList<NetPad> now = was;
    now.last().at = to;
    Board laid = withTracksFollowing(was, now, moved, {});

    // The pieces that ended on the middle of what is laid otherwise now.
    const QSet<ObjectId> changed = changedTracks(cut, laid);
    for (int t = 0; t < laid.tracks.size(); ++t) {
        const Track stem = laid.tracks.at(t);
        if (stem.net != net || changed.contains(stem.id))
            continue;
        const auto alike = [&stem](const Track &track) {
            return track.id != stem.id && track.side == stem.side && track.net == stem.net;
        };
        QList<Track> pieces;
        for (const Track &piece : std::as_const(laid.tracks)) {
            if (alike(piece) && changed.contains(piece.id))
                pieces.append(piece);
        }
        Track led = stem;
        for (const bool stemTo : {false, true}) {
            const Point end = stemTo ? stem.to : stem.from;
            const bool wasOn = std::any_of(
                cut.tracks.cbegin(), cut.tracks.cend(), [&](const Track &track) {
                    return alike(track) && onMiddle(track, end);
                });
            const bool isOn = std::any_of(
                laid.tracks.cbegin(), laid.tracks.cend(), [&](const Track &track) {
                    return alike(track) && onLine(track, end);
                });
            if (!wasOn || isOn)
                continue;
            const std::optional<Track> onto = ledOnto(led, stemTo, pieces);
            if (!onto)
                return board;
            led = *onto;
        }
        laid.tracks[t] = led;
    }
    const Board merged = withPiecesMerged(laid, library);
    return keepsNetJoined(cut, merged, library, net) ? merged : board;
}

Board withViaMovedClear(const Design &design, const ObjectId &id, const Point &to,
                        Coord gridStep, TrackHold *held)
{
    const Via *via = findById(design.board.vias, id);
    if (held != nullptr)
        *held = TrackHold::None;
    if (via == nullptr || via->at == to)
        return design.board;
    const Board there = withViaMoved(design.board, design.library, id, to);
    if (there != design.board && moveHold(design.board, there, design) == TrackHold::None)
        return there;
    const Point from = via->at;
    const Point d = to - from;
    const int count = gridSteps(d, gridStep);
    return lastClearStep(
        design, count,
        [&](int k) {
            return withViaMoved(design.board, design.library, id,
                                from + gridPart(d, k, count, gridStep));
        },
        held);
}

namespace {

// How far a piece is moved to spread the tracks, in cells, and how many
// times the tracks are gone over.
const int SPREAD_CELLS = 2;
const int SPREAD_PASSES = 4;
// The least more room, in millimetres, a move is made for.
const double SPREAD_GAIN_MM = 0.01;

// The room of 'track' of 'board': to the nearest copper of another net on
// its side (the pads it ends on are its own), and to the edge of the board
// 'edgeLines' (boardEdgeLines()), held by 'outline' (none when empty), in
// millimetres.
struct Room
{
    double copper = std::numeric_limits<double>::max();
    double edge = std::numeric_limits<double>::max();
};
Room roomOf(const Board &board, const QList<PadPoint> &pads, const QPainterPath &outline,
            const QList<QPolygonF> &edgeLines, const Track &track)
{
    Room room;
    const double half = nmToMm(track.width) / 2;
    const QPointF a = toMm(track.from);
    const QPointF b = toMm(track.to);
    for (const Track &other : board.tracks) {
        if (other.side == track.side && other.net != track.net)
            room.copper = std::min(room.copper, piecesApart(a, b, toMm(other.from), toMm(other.to))
                                                    - half - nmToMm(other.width) / 2);
    }
    for (const Via &via : board.vias) {
        if (via.net != track.net)
            room.copper = std::min(room.copper,
                                   QLineF(nearestOnPiece(a, b, toMm(via.at)), toMm(via.at)).length()
                                       - half - nmToMm(via.size) / 2);
    }
    for (const PadPoint &pad : pads) {
        if (pad.on(track.side) && pad.net != track.net && pad.at != track.from
            && pad.at != track.to)
            room.copper =
                std::min(room.copper, copperApart(CopperShape::line(a, b, half), pad.copper));
    }
    if (!outline.isEmpty()) {
        if (!outline.contains(a) || !outline.contains(b))
            room.edge = -1;
        for (const QPolygonF &edge : edgeLines) {
            for (int i = 0; i + 1 < edge.size(); ++i)
                room.edge =
                    std::min(room.edge, piecesApart(a, b, edge.at(i), edge.at(i + 1)) - half);
        }
    }
    return room;
}

// 'track' touches or crosses a piece of its own net on its side that shares
// no end with it: a move put it onto copper it is not joined to as laid.
bool touchesOwnNet(const Board &board, const Track &track)
{
    const QPointF a = toMm(track.from);
    const QPointF b = toMm(track.to);
    return std::any_of(board.tracks.cbegin(), board.tracks.cend(), [&](const Track &other) {
        return other.id != track.id && other.side == track.side && other.net == track.net
               && other.from != track.from && other.from != track.to && other.to != track.from
               && other.to != track.to
               && piecesApart(a, b, toMm(other.from), toMm(other.to))
                      < nmToMm(track.width + other.width) / 2;
    });
}

} // namespace

Board withTracksSpread(const Board &board, const Design &design, Coord gridStep,
                       const QSet<ObjectId> &ids, const std::function<bool()> &keepGoing,
                       const QSet<ObjectId> &kept)
{
    const Library &library = design.library;
    const QList<PadPoint> pads = padPoints(board, library);
    const QPainterPath outline = boardEdgePath(board);
    const QList<QPolygonF> edgeLines = boardEdgeLines(board);
    const double edgeClearance = nmToMm(design.project.rules.edgeClearance);
    // The least room of the pieces of 'after' that are not as in 'before';
    // nothing when one of them comes too near the edge.
    const auto leastRoom = [&](const Board &before, const Board &after) -> std::optional<double> {
        double least = std::numeric_limits<double>::max();
        for (const Track &track : after.tracks) {
            const Track *was = findById(before.tracks, track.id);
            if (was != nullptr && was->from == track.from && was->to == track.to)
                continue;
            const Room room = roomOf(after, pads, outline, edgeLines, track);
            if (room.edge < edgeClearance || touchesOwnNet(after, track)
                || trackInKeepOut(after, track))
                return std::nullopt;
            least = std::min({least, room.copper, room.edge});
        }
        return least;
    };
    // 'piece' moved by 'delta' on 'before', made one with the pieces it and
    // those beside it go on straight to now, and no others; 'before' when a
    // piece of 'kept' would change.
    const auto movedBy = [&](const Board &before, const ObjectId &piece, const Point &delta) {
        const Board laid = pieceMoved(before, library, piece, delta, gridStep);
        for (const Track &track : before.tracks) {
            if (!kept.contains(track.id))
                continue;
            const Track *now = findById(laid.tracks, track.id);
            if (now == nullptr || !(*now == track))
                return before;
        }
        const QSet<ObjectId> changed = changedTracks(before, laid);
        return withPiecesMerged(laid, library, [&](const Track &a, const Track &b) {
            return !kept.contains(a.id) && !kept.contains(b.id)
                   && (changed.contains(a.id) || changed.contains(b.id));
        });
    };
    Board result = board;
    for (int pass = 0; pass < SPREAD_PASSES; ++pass) {
        bool moved = false;
        QList<ObjectId> pieces;
        for (const Track &track : result.tracks) {
            if (ids.isEmpty() || ids.contains(track.id))
                pieces.append(track.id);
        }
        for (const ObjectId &id : std::as_const(pieces)) {
            if (keepGoing && !keepGoing())
                return result;
            const Track *track = findById(result.tracks, id);
            if (track == nullptr || cornerNeighbour(result, library, id, false).isNull()
                || cornerNeighbour(result, library, id, true).isNull())
                continue;
            // A cell across it; a piece at another angle stays.
            const Point way = track->to - track->from;
            Point cell;
            if (way.x == 0)
                cell = Point{gridStep, 0};
            else if (way.y == 0)
                cell = Point{0, gridStep};
            else if (std::llabs(way.x) == std::llabs(way.y))
                cell = (way.x > 0) == (way.y > 0) ? Point{gridStep, -gridStep}
                                                  : Point{gridStep, gridStep};
            else
                continue;
            // The room it and the pieces beside it have now, and the best
            // a move gives.
            const QSet<ObjectId> beside{id, cornerNeighbour(result, library, id, false),
                                        cornerNeighbour(result, library, id, true)};
            double best = std::numeric_limits<double>::max();
            for (const Track &piece : result.tracks) {
                if (!beside.contains(piece.id))
                    continue;
                const Room room = roomOf(result, pads, outline, edgeLines, piece);
                best = std::min({best, room.copper, room.edge});
            }
            std::optional<Board> better;
            for (const int sign : {1, -1}) {
                for (int cells = 1; cells <= SPREAD_CELLS; ++cells) {
                    const Coord by = sign * cells;
                    const Board candidate =
                        movedBy(result, id, Point{cell.x * by, cell.y * by});
                    // Held back by a hole too, and by a pad of another net it
                    // would end on, which shortingTracks() takes for its own.
                    if (changedTracks(result, candidate).isEmpty()
                        || moveHold(result, candidate, design) != TrackHold::None)
                        continue;
                    const std::optional<double> room = leastRoom(result, candidate);
                    if (room && *room > best + SPREAD_GAIN_MM) {
                        best = *room;
                        better = candidate;
                    }
                }
            }
            if (better) {
                result = *better;
                moved = true;
            }
        }
        if (!moved)
            break;
    }
    return result;
}

Board withTracksMoved(const Board &board, const QSet<ObjectId> &ids, const Point &delta)
{
    Board result = board;
    for (Track &track : result.tracks) {
        if (ids.contains(track.id)) {
            track.from = track.from + delta;
            track.to = track.to + delta;
        }
    }
    for (Via &via : result.vias) {
        if (ids.contains(via.id))
            via.at = via.at + delta;
    }
    for (WireLink &link : result.links) {
        if (ids.contains(link.id)) {
            link.from = link.from + delta;
            link.to = link.to + delta;
        }
    }
    return result;
}

Board withTracksByHand(const Board &board, const QSet<ObjectId> &ids)
{
    Board result = board;
    for (Track &track : result.tracks) {
        if (ids.contains(track.id))
            track.autorouted = false;
    }
    for (Via &via : result.vias) {
        if (ids.contains(via.id))
            via.autorouted = false;
    }
    for (WireLink &link : result.links) {
        if (ids.contains(link.id))
            link.autorouted = false;
    }
    return result;
}

QStringList linkDesignators(const Board &board)
{
    QStringList designators;
    for (const WireLink &link : board.links) {
        if (!link.designator.isEmpty())
            designators.append(link.designator);
    }
    return designators;
}

Board withLinkDesignators(const Board &board, const Schematic &schematic)
{
    Board result = board;
    QStringList taken = linkDesignators(board);
    for (WireLink &link : result.links) {
        if (!link.designator.isEmpty())
            continue;
        link.designator = nextDesignator(schematic, linkPrefix(), taken);
        taken.append(link.designator);
    }
    return result;
}

QList<QRectF> narrowPlaces(const QList<Track> &tracks)
{
    QList<Track> narrow;
    for (const Track &track : tracks) {
        if (track.necked)
            narrow.append(track);
    }
    // Each track a run of its own at first, joined with those it meets.
    QList<int> root(narrow.size());
    std::iota(root.begin(), root.end(), 0);
    const auto rootOf = [&root](int i) {
        while (root.at(i) != i)
            i = root.at(i);
        return i;
    };
    for (int i = 0; i < narrow.size(); ++i) {
        for (int j = i + 1; j < narrow.size(); ++j) {
            const Track &a = narrow.at(i);
            const Track &b = narrow.at(j);
            const bool meet = a.side == b.side
                              && (a.from == b.from || a.from == b.to || a.to == b.from
                                  || a.to == b.to);
            if (meet && rootOf(i) != rootOf(j))
                root[rootOf(i)] = rootOf(j);
        }
    }
    QHash<int, QRectF> runs;
    for (int i = 0; i < narrow.size(); ++i) {
        const Track &track = narrow.at(i);
        const double half = nmToMm(track.width) / 2;
        const QRectF copper = QRectF(toMm(track.from), toMm(track.to))
                                  .normalized()
                                  .adjusted(-half, -half, half, half);
        QRectF &run = runs[rootOf(i)];
        run = run.isNull() ? copper : run.united(copper);
    }
    return runs.values();
}

Board withTracksWidth(const Board &board, const QSet<ObjectId> &ids, Coord width)
{
    Board result = board;
    for (Track &track : result.tracks) {
        if (ids.contains(track.id)) {
            track.width = width;
            track.necked = false;
        }
    }
    return result;
}

Board withTracksSide(const Board &board, const QSet<ObjectId> &ids, BoardSide side)
{
    Board result = board;
    for (Track &track : result.tracks) {
        if (ids.contains(track.id))
            track.side = side;
    }
    return result;
}

const NetClass *trackClass(const Design &design, const QString &net)
{
    return TrackClasses(design).of(net);
}

const NetClass *trackClass(const Design &design, const QString &net, const QString &groupClass)
{
    for (const NetClass &netClass : design.project.netClasses) {
        if (!groupClass.isEmpty() && netClass.name == groupClass)
            return &netClass;
    }
    return trackClass(design, net);
}

TrackClasses::TrackClasses(const Design &design)
    : m_design(design)
{
    for (const Net &found : nets(design.schematic, design.library, design.project)) {
        // The first of two nets of one name decides, as a search would.
        if (!m_names.contains(found.name))
            m_names.insert(found.name, netClassOf(found, design.project, design.schematic));
    }
}

const NetClass *TrackClasses::of(const QString &net) const
{
    const Project &project = m_design.project;
    const QString name =
        net.isEmpty() ? project.defaultClass : m_names.value(net, project.defaultClass);
    for (const NetClass &netClass : project.netClasses) {
        if (netClass.name == name)
            return &netClass;
    }
    return project.netClasses.isEmpty() ? nullptr : &project.netClasses.first();
}

Coord TrackClasses::clearance(const QString &net) const
{
    const NetClass *netClass = of(net);
    return netClass != nullptr ? netClass->clearance : m_design.project.rules.clearance;
}

Coord TrackClasses::clearanceBetween(const QString &a, const QString &b) const
{
    return std::max(clearance(a), clearance(b));
}

} // namespace ppcb
