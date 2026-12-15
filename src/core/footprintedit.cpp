#include "footprintedit.h"

#include "graphicedit.h"
#include "jsonio.h"
#include "paint.h"
#include "trackedit.h"

#include <QHash>
#include <QSet>

#include <algorithm>

namespace ppcb {

namespace {

Pad padTurned(Pad pad, const Point &center)
{
    pad.at = turnedQuarter(pad.at, center);
    std::swap(pad.sizeX, pad.sizeY);
    return pad;
}

} // namespace

QString nextPadNumber(const Footprint &footprint)
{
    QSet<int> taken;
    for (const Pad &pad : footprint.pads) {
        bool ok = false;
        const int number = pad.number.toInt(&ok);
        if (ok && number > 0 && pad.number == QString::number(number))
            taken.insert(number);
    }
    int number = 1;
    while (taken.contains(number))
        ++number;
    return QString::number(number);
}

int padAtPoint(const Footprint &footprint, const QPointF &at, double reach)
{
    for (int i = int(footprint.pads.size()) - 1; i >= 0; --i) {
        if (padRect(footprint.pads.at(i)).adjusted(-reach, -reach, reach, reach).contains(at))
            return i;
    }
    return -1;
}

QSet<int> padsInside(const Footprint &footprint, const QRectF &rect)
{
    QSet<int> inside;
    for (int i = 0; i < footprint.pads.size(); ++i) {
        if (rect.contains(padRect(footprint.pads.at(i))))
            inside.insert(i);
    }
    return inside;
}

QRectF padsBounds(const Footprint &footprint, const QSet<int> &pads)
{
    QRectF bounds;
    for (int i = 0; i < footprint.pads.size(); ++i) {
        if (pads.contains(i))
            bounds = bounds.isNull() ? padRect(footprint.pads.at(i))
                                     : bounds.united(padRect(footprint.pads.at(i)));
    }
    return bounds;
}

Footprint withPadsAdded(const Footprint &footprint, const QList<Pad> &pads)
{
    Footprint result = footprint;
    result.pads.append(pads);
    return result;
}

Footprint withPadsPasted(const Footprint &footprint, const QList<Pad> &pads, const Point &at)
{
    QSet<QString> taken;
    for (const Pad &pad : footprint.pads)
        taken.insert(pad.number);
    // Numbers in use after the paste: none given anew may be one of them.
    QSet<QString> used = taken;
    for (const Pad &pad : pads)
        used.insert(pad.number);
    Footprint result = footprint;
    // The number each one taken is given, so that pads sharing it share
    // the new one.
    QHash<QString, QString> renumbered;
    int next = 1;
    for (Pad pad : pads) {
        pad.at = pad.at + at;
        if (!pad.number.isEmpty() && taken.contains(pad.number)) {
            if (!renumbered.contains(pad.number)) {
                while (used.contains(QString::number(next)))
                    ++next;
                renumbered.insert(pad.number, QString::number(next));
                used.insert(QString::number(next));
            }
            pad.number = renumbered.value(pad.number);
        }
        result.pads.append(pad);
    }
    return result;
}

Footprint withPadsMoved(const Footprint &footprint, const QSet<int> &pads, const Point &delta)
{
    Footprint result = footprint;
    for (int i = 0; i < result.pads.size(); ++i) {
        if (pads.contains(i))
            result.pads[i].at = result.pads.at(i).at + delta;
    }
    return result;
}

Footprint withPadsRotated(const Footprint &footprint, const QSet<int> &pads, const Point &center)
{
    Footprint result = footprint;
    for (int i = 0; i < result.pads.size(); ++i) {
        if (pads.contains(i))
            result.pads[i] = padTurned(result.pads.at(i), center);
    }
    return result;
}

QList<Pad> padsRotated(const QList<Pad> &pads, const Point &center)
{
    QList<Pad> result;
    for (const Pad &pad : pads)
        result.append(padTurned(pad, center));
    return result;
}

Footprint withoutPads(const Footprint &footprint, const QSet<int> &pads)
{
    Footprint result = footprint;
    result.pads.clear();
    for (int i = 0; i < footprint.pads.size(); ++i) {
        if (!pads.contains(i))
            result.pads.append(footprint.pads.at(i));
    }
    return result;
}

Footprint withPadsReplaced(const Footprint &footprint, const QList<int> &pads,
                           const QList<Pad> &changed)
{
    Footprint result = footprint;
    for (int k = 0; k < pads.size() && k < changed.size(); ++k) {
        const int i = pads.at(k);
        if (i >= 0 && i < result.pads.size())
            result.pads[i] = changed.at(k);
    }
    return result;
}

Footprint withOriginAt(const Footprint &footprint, const Point &at)
{
    const Point delta = Point{} - at;
    Footprint result = footprint;
    for (Pad &pad : result.pads)
        pad.at = pad.at + delta;
    for (Graphic &graphic : result.graphics)
        graphic = graphicMoved(graphic, delta);
    result.refAt = result.refAt + delta;
    result.valueAt = result.valueAt + delta;
    // A piece with a size stands from the origin; one without goes with the
    // silkscreen already.
    for (Body &body : result.bodies) {
        if (hasOwnSize(body))
            body.offset = body.offset + delta;
    }
    return result;
}

Point footprintMiddle(const Footprint &footprint)
{
    QRectF bounds = footprintBodyBounds(footprint);
    if (bounds.isNull()) {
        QSet<int> all;
        for (int i = 0; i < footprint.pads.size(); ++i)
            all.insert(i);
        bounds = padsBounds(footprint, all);
    }
    if (bounds.isNull())
        return Point{};
    return Point{mmToNm(bounds.center().x()), mmToNm(bounds.center().y())};
}

Coord padsApart(const Pad &a, const Pad &b)
{
    return std::max<Coord>(0, mmToNm(copperApart(padCopper(a), padCopper(b))));
}

bool operator==(const PadGap &a, const PadGap &b)
{
    return a.first == b.first && a.second == b.second && a.gap == b.gap && a.at == b.at;
}

QList<PadGap> padsTooNear(const Footprint &footprint, Coord clearance)
{
    // A side of the part, or the other one, each pad is on.
    const auto front = [](const Pad &pad) { return pad.layers != PadLayers::Back; };
    const auto back = [](const Pad &pad) { return pad.layers != PadLayers::Front; };
    QList<PadGap> gaps;
    for (int i = 0; i < footprint.pads.size(); ++i) {
        const Pad &a = footprint.pads.at(i);
        for (int j = i + 1; j < footprint.pads.size(); ++j) {
            const Pad &b = footprint.pads.at(j);
            if (!((front(a) && front(b)) || (back(a) && back(b))))
                continue;
            if (!a.number.isEmpty() && a.number == b.number)
                continue;
            const Coord gap = padsApart(a, b);
            if (gap >= clearance)
                continue;
            const Point at{(a.at.x + b.at.x) / 2, (a.at.y + b.at.y) / 2};
            gaps.append(PadGap{i, j, gap, at});
        }
    }
    return gaps;
}

QRectF bodyPlan(const Footprint &footprint, const Body &body)
{
    QRectF plan;
    if (hasOwnSize(body)) {
        // About the origin: the silkscreen does not move it.
        const QSizeF size(nmToMm(body.sizeX), nmToMm(body.sizeY));
        plan = QRectF(QPointF(-size.width() / 2, -size.height() / 2), size);
    } else {
        plan = footprintBodyBounds(footprint);
    }
    if (plan.isNull())
        return plan;
    plan.translate(toMm(body.offset));
    if (!isRoundBody(body.shape))
        return plan;
    const double across = std::min(plan.width(), plan.height());
    return QRectF(plan.center() - QPointF(across / 2, across / 2), QSizeF(across, across));
}

bool lyingAlongX(const QRectF &plan, bool across)
{
    return (plan.width() >= plan.height()) != across;
}

double lyingThickness(const QRectF &plan, bool across)
{
    return lyingAlongX(plan, across) ? plan.height() : plan.width();
}

double bodyThickness(const Footprint &footprint, const Body &body)
{
    if (body.shape == BodyShape::Lying)
        return lyingThickness(bodyPlan(footprint, body), body.across);
    return nmToMm(body.height);
}

QRectF bodiesPlan(const Footprint &footprint)
{
    QRectF all;
    for (const Body &body : footprint.bodies) {
        const QRectF plan = bodyPlan(footprint, body);
        if (!plan.isNull())
            all = all.isNull() ? plan : all.united(plan);
    }
    return all;
}

std::optional<Point> bodyMiddle(const Footprint &footprint, int index)
{
    if (index < 0 || index >= footprint.bodies.size())
        return std::nullopt;
    const QRectF plan = bodyPlan(footprint, footprint.bodies.at(index));
    if (plan.isNull())
        return std::nullopt;
    return Point{mmToNm(plan.center().x()), mmToNm(plan.center().y())};
}

Footprint withBodyMovedTo(const Footprint &footprint, int index, const Point &to)
{
    const std::optional<Point> middle = bodyMiddle(footprint, index);
    if (!middle)
        return footprint;
    Footprint result = footprint;
    Body &body = result.bodies[index];
    body.offset = body.offset + (to - *middle);
    return result;
}

Coord bodiesRaised(const QList<Body> &bodies)
{
    if (bodies.isEmpty())
        return 0;
    Coord lowest = bodies.first().raised;
    for (const Body &body : bodies)
        lowest = std::min(lowest, body.raised);
    return lowest;
}

QList<Body> bodiesRaisedTo(const QList<Body> &bodies, Coord raised)
{
    const Coord by = raised - bodiesRaised(bodies);
    QList<Body> result = bodies;
    for (Body &body : result)
        body.raised += by;
    return result;
}

QStringList partsUsingFootprint(const Library &library, const QString &name)
{
    QStringList using_;
    for (auto it = library.parts.constBegin(); it != library.parts.constEnd(); ++it) {
        if (it.value().footprints.contains(name))
            using_.append(it.key());
    }
    return using_;
}

Part withFootprintRenamed(const Part &part, const QString &from, const QString &to)
{
    Part result = part;
    for (QString &footprint : result.footprints) {
        if (footprint == from)
            footprint = to;
    }
    // Listed twice now: once is enough.
    result.footprints.removeDuplicates();
    return result;
}

QString padProblem(const Pad &pad)
{
    // The messages of the file reader, so that the two say it alike.
    if (pad.sizeX <= 0 || pad.sizeY <= 0)
        return JsonReader::tr("a size greater than zero is expected");
    if (pad.shape == PadShape::Circle && pad.sizeX != pad.sizeY)
        return JsonReader::tr("a round pad must have equal width and height");
    if (pad.hole < 0 || pad.hole >= std::min(pad.sizeX, pad.sizeY))
        return JsonReader::tr("the hole must be smaller than the pad");
    if (!holeLengthFits(pad))
        return JsonReader::tr("an oval hole must be longer than it is wide and shorter than "
                              "the longer side of its pad");
    if (pad.hole == 0 && pad.layers == PadLayers::Both)
        return JsonReader::tr("a pad without a hole must be on one layer");
    return QString();
}

Pad withHoleLength(const Pad &pad, Coord length)
{
    Pad result = pad;
    result.holeLength = 0;
    if (pad.hole <= 0 || length <= pad.hole)
        return result;
    result.holeLength = length;
    // The copper at the ends as wide as at the sides.
    Coord &along = pad.sizeY > pad.sizeX ? result.sizeY : result.sizeX;
    if (pad.sizeX == pad.sizeY || along <= length)
        along = length + std::min(pad.sizeX, pad.sizeY) - pad.hole;
    if (result.shape == PadShape::Circle)
        result.shape = PadShape::Oval;
    return result;
}

QList<Pad> padRow(const PadRow &row, const Pad &like)
{
    const bool twoColumns = row.kind != PadRowKind::Single;
    if (row.count < 1 || (twoColumns && row.count % 2 != 0))
        return {};
    const int down = twoColumns ? row.count / 2 : row.count;
    QList<Pad> pads;
    for (int k = 0; k < row.count; ++k) {
        // Which column and how far down it.
        int column = 0;
        int step = k;
        if (row.kind == PadRowKind::Double) {
            column = k % 2;
            step = k / 2;
        } else if (row.kind == PadRowKind::Dip && k >= down) {
            column = 1;
            step = row.count - 1 - k;
        }
        Pad pad = like;
        pad.number = QString::number(row.firstNumber + k);
        pad.at = Point{column * row.spacing, step * row.pitch};
        if (k == 0 && row.firstSquare)
            pad.shape = PadShape::Rect;
        pads.append(pad);
    }
    return pads;
}

} // namespace ppcb
