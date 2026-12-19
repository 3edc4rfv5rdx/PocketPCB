#include "textplace.h"

#include "boardcopper.h"
#include "paint.h"
#include "units.h"

#include <QPainterPath>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <random>
#include <vector>

namespace ppcb {

namespace {

// What a text costs for each thing it covers, and for each square
// millimetre of it: another text, one of them on the screen only, a pad or
// a hole, another part; and for standing over the edge of the board.
const double TEXT_COST = 100.0;
const double SCREEN_TEXT_COST = 25.0;
const double PAD_COST = 60.0;
const double PART_COST = 40.0;
const double OUTSIDE_COST = 200.0;
const double AREA_COST = 5.0;

// Moved from where it stood; put inside the drawing of its part, where the
// part hides it: only when no place beside it is clear; beside another part
// no further than its own, less and less up to ASTRAY_MARGIN millimetres
// further; and each millimetre from its part and along its side from the
// middle.
const double MOVED_COST = 2.0;
const double INSIDE_COST = 22.0;
const double ASTRAY_COST = 12.0;
const double ASTRAY_MARGIN = 0.5;
const double AWAY_COST = 2.0;
const double ALONG_COST = 0.3;

// A text with more than this share of it inside its part, but not all, lies
// across its edge.
const double ACROSS_SHARE = 0.25;

// The room kept round a text, in millimetres.
const double TEXT_GAP = 0.2;

// The places tried: these distances from the part, in millimetres, every
// STEP along its sides and inside it. The least is over TEXT_GAP, for the
// pads at the edge of the part.
const double GAPS[] = {0.25, 0.4, 0.6, 0.9, 1.3, 1.8, 2.4, 3.0};
const double STEP = 0.635;

// The best places of each text that are tried together with those of the
// others, how often for each text, and the temperatures it begins and ends
// at (simulated annealing).
const int PLACES_KEPT = 60;
const int TRIES_PER_TEXT = 2000;
const double FIRST_TEMPERATURE = 30.0;
const double LAST_TEMPERATURE = 0.1;
// The tries between two questions to 'goOn'.
const int ASK_EVERY = 1000;

// A change smaller than this is no better.
const double LEAST_GAIN = 1e-6;

double gapBetween(const QRectF &a, const QRectF &b)
{
    const double dx = std::max({a.left() - b.right(), b.left() - a.right(), 0.0});
    const double dy = std::max({a.top() - b.bottom(), b.top() - a.bottom(), 0.0});
    return std::hypot(dx, dy);
}

// What covering 'other' by 'rect' costs, 'cost' and more by the area.
double coverCost(const QRectF &rect, const QRectF &other, double cost)
{
    const QRectF common = rect.intersected(other);
    return common.isEmpty() ? 0 : cost + AREA_COST * common.width() * common.height();
}

// A text that stays, or the place of one to move.
struct Label
{
    QRectF rect;
    // Shown on the screen only (a label of a pad).
    bool screenOnly = false;
};

// What 'a' and 'b' cost together, TEXT_GAP kept between them; the same for
// 'b' and 'a', or choosePlaces() would not end.
double labelsCost(const Label &a, const Label &b)
{
    const double half = TEXT_GAP / 2;
    return coverCost(a.rect.adjusted(-half, -half, half, half),
                     b.rect.adjusted(-half, -half, half, half),
                     a.screenOnly || b.screenOnly ? SCREEN_TEXT_COST : TEXT_COST);
}

// A place of a text: how far it is moved from where it stood.
struct Place
{
    Point delta;
    Label label;
    // Without the other texts to place.
    double cost = 0;
};

struct Text
{
    int placement = 0;
    ComponentText which = ComponentText::Designator;
    std::vector<Place> places;
    int chosen = 0;
    // The texts some place of which meets some place of this one.
    std::vector<int> neighbours;
};

Label labelOf(const Placement &placement, ComponentText text)
{
    return Label{placementTextInk(placement, text),
                 placementTextOnSilkscreen(placement, text).isEmpty()};
}

// What the texts of one side of the board keep off while those of one pass
// are placed (sideOf()).
struct Side
{
    std::vector<Label> texts;
    std::vector<QRectF> pads;
    // By placement; null for one on the other side.
    std::vector<QRectF> bodies;
};

// The texts of the placements 'ids' that the pass places, those of the
// screen only or those of the silkscreen, are left out; so are all of the
// screen only while those of the silkscreen are placed.
Side sideOf(const Board &board, const Library &library, BoardSide side, const QSet<ObjectId> &ids,
            bool screenOnly)
{
    Side result;
    const auto addText = [&result, screenOnly](const Label &label) {
        if (!label.rect.isEmpty() && (screenOnly || !label.screenOnly))
            result.texts.push_back(label);
    };
    for (const Placement &placement : board.placements) {
        if (placement.side != side) {
            result.bodies.push_back(QRectF());
            continue;
        }
        result.bodies.push_back(placementBodyRect(placement, library));
        for (const ComponentText which : {ComponentText::Designator, ComponentText::Value}) {
            const Label label = labelOf(placement, which);
            if (!ids.contains(placement.id) || label.screenOnly != screenOnly)
                addText(label);
        }
        if (const Footprint *footprint = library.findFootprint(placement.footprint)) {
            for (const ContactLabelPlace &place : contactLabelPlaces(placement, *footprint))
                addText(Label{contactLabelRect(place), !placement.contactLabelsOnSilkscreen});
        }
    }
    if (side == BoardSide::Top) {
        for (const WireLink &link : board.links)
            addText(Label{linkTextRect(link), false});
    }
    for (const BoardGraphic &graphic : board.graphics) {
        if (graphic.side == side && graphic.graphic.kind == GraphicKind::Text)
            addText(Label{boardGraphicRect(graphic), false});
    }
    const auto addPad = [&result](const Point &at, Coord sizeX, Coord sizeY) {
        const double width = nmToMm(sizeX);
        const double height = nmToMm(sizeY);
        result.pads.emplace_back(nmToMm(at.x) - width / 2, nmToMm(at.y) - height / 2, width,
                                 height);
    };
    for (const CopperPad &pad : copperPads(board, library, side))
        addPad(pad.at, pad.sizeX, pad.sizeY);
    for (const MountingHole &hole : board.holes)
        addPad(hole.at, hole.drill, hole.drill);
    return result;
}

// The places of the text 'which' of placement 'index': the one it has
// first, then the best of the others.
std::vector<Place> placesOf(const Board &board, int index, ComponentText which, const Side &side,
                            const QPainterPath &edge, ClearTexts clear)
{
    const Label label = labelOf(board.placements.at(index), which);
    const QRectF stood = label.rect;
    const QRectF body = side.bodies[index];
    std::vector<Place> places;
    const auto add = [&](const Point &delta) {
        Place place;
        place.delta = delta;
        const QRectF rect = stood.translated(toMm(delta));
        place.label = Label{rect, label.screenOnly};
        const QRectF room = rect.adjusted(-TEXT_GAP, -TEXT_GAP, TEXT_GAP, TEXT_GAP);
        for (const Label &text : side.texts)
            place.cost += labelsCost(place.label, text);
        for (const QRectF &pad : side.pads)
            place.cost += coverCost(room, pad, PAD_COST);
        const double own = gapBetween(rect, body);
        double nearest = std::numeric_limits<double>::max();
        for (int other = 0; other < int(side.bodies.size()); ++other) {
            if (other == index || side.bodies[other].isEmpty())
                continue;
            place.cost += coverCost(rect, side.bodies[other], PART_COST);
            nearest = std::min(nearest, gapBetween(rect, side.bodies[other]));
        }
        if (!edge.isEmpty() && !edge.contains(room))
            place.cost += OUTSIDE_COST;
        if (!places.empty() || clear == ClearTexts::ToTheirParts)
            place.cost += ASTRAY_COST
                          * std::clamp((own + ASTRAY_MARGIN - nearest) / ASTRAY_MARGIN, 0.0, 1.0);
        // The one it has costs no more than what it covers, as the user or
        // the footprint chose it, unless it lies across the edge of its
        // part, or is to go to it (ClearTexts).
        if (places.empty()) {
            const QRectF common = rect.intersected(body);
            if (!body.contains(rect)
                && common.width() * common.height()
                       > ACROSS_SHARE * rect.width() * rect.height())
                place.cost += INSIDE_COST;
        } else {
            const QPointF off = rect.center() - body.center();
            place.cost += MOVED_COST + AWAY_COST * own
                          + ALONG_COST * std::min(std::abs(off.x()), std::abs(off.y()));
            if (rect.intersects(body))
                place.cost += INSIDE_COST;
        }
        places.push_back(place);
    };
    const auto addAt = [&](double x, double y) {
        const QPointF delta = QPointF(x, y) - stood.center();
        add(Point{mmToNm(delta.x()), mmToNm(delta.y())});
    };
    add(Point());
    const QPointF middle = body.center();
    const double reachX = (body.width() + stood.width()) / 2;
    const double reachY = (body.height() + stood.height()) / 2;
    for (const double gap : GAPS) {
        const int alongX = int(reachX / STEP);
        for (int k = -alongX; k <= alongX; ++k) {
            for (const int way : {-1, 1})
                addAt(middle.x() + k * STEP, middle.y() + way * (reachY + gap));
        }
        const int alongY = int(reachY / STEP);
        for (int k = -alongY; k <= alongY; ++k) {
            for (const int way : {1, -1})
                addAt(middle.x() + way * (reachX + gap), middle.y() + k * STEP);
        }
    }
    const int insideX = int(std::max(0.0, body.width() - stood.width()) / 2 / STEP);
    const int insideY = int(std::max(0.0, body.height() - stood.height()) / 2 / STEP);
    for (int i = -insideX; i <= insideX; ++i) {
        for (int j = -insideY; j <= insideY; ++j)
            addAt(middle.x() + i * STEP, middle.y() + j * STEP);
    }
    std::stable_sort(places.begin() + 1, places.end(),
                     [](const Place &a, const Place &b) { return a.cost < b.cost; });
    if (int(places.size()) > PLACES_KEPT)
        places.resize(PLACES_KEPT);
    return places;
}

// What the text 'index' costs at its place 'place', the others standing
// where they do.
double costAt(const std::vector<Text> &texts, int index, int place)
{
    const Place &at = texts[index].places[place];
    double cost = at.cost;
    for (const int other : texts[index].neighbours)
        cost += labelsCost(at.label, texts[other].places[texts[other].chosen].label);
    return cost;
}

// Finds Text::neighbours of all: the others never cost a text anything, and left
// out they keep the work from growing with the square of the texts.
void findNeighbours(std::vector<Text> &texts)
{
    std::vector<QRectF> reach;
    for (const Text &text : texts) {
        QRectF all;
        for (const Place &place : text.places)
            all = all.united(place.label.rect.adjusted(-TEXT_GAP, -TEXT_GAP, TEXT_GAP, TEXT_GAP));
        reach.push_back(all);
    }
    for (int i = 0; i < int(texts.size()); ++i) {
        for (int other = 0; other < int(texts.size()); ++other) {
            if (other != i && reach[i].intersects(reach[other]))
                texts[i].neighbours.push_back(other);
        }
    }
}

// Leaves the texts that cost nothing where they stand no other place.
void holdClear(std::vector<Text> &texts)
{
    for (int i = 0; i < int(texts.size()); ++i) {
        if (costAt(texts, i, 0) < LEAST_GAIN)
            texts[i].places.resize(1);
    }
}

// Chooses the places of 'texts' together, until 'goOn' stops it.
void choosePlaces(std::vector<Text> &texts, ClearTexts clearTexts,
                  const std::function<bool()> &goOn)
{
    findNeighbours(texts);
    if (clearTexts == ClearTexts::Stay)
        holdClear(texts);
    // Each in its turn takes its best place beside the others as they
    // stand, until none finds a better one.
    const auto settle = [&texts] {
        for (bool changed = true; changed;) {
            changed = false;
            for (int i = 0; i < int(texts.size()); ++i) {
                double best = costAt(texts, i, texts[i].chosen);
                for (int k = 0; k < int(texts[i].places.size()); ++k) {
                    // The others only add to it.
                    if (texts[i].places[k].cost >= best - LEAST_GAIN)
                        continue;
                    const double cost = costAt(texts, i, k);
                    if (cost < best - LEAST_GAIN) {
                        best = cost;
                        texts[i].chosen = k;
                        changed = true;
                    }
                }
            }
        }
    };
    settle();
    const auto clear = [&texts](int i) {
        return costAt(texts, i, texts[i].chosen) < SCREEN_TEXT_COST;
    };
    std::vector<int> all(texts.size());
    std::iota(all.begin(), all.end(), 0);
    if (std::all_of(all.begin(), all.end(), clear))
        return;

    // Some cover something: then a text may have to make room for another.
    std::mt19937 random(1);
    const auto below = [&random](int n) {
        return std::uniform_int_distribution<int>(0, n - 1)(random);
    };
    std::vector<int> best;
    for (const Text &text : texts)
        best.push_back(text.chosen);
    double change = 0;
    double bestChange = 0;
    const int tries = int(texts.size()) * TRIES_PER_TEXT;
    for (int t = 0; t < tries; ++t) {
        if (t % ASK_EVERY == 0 && goOn && !goOn())
            break;
        const double temperature =
            FIRST_TEMPERATURE
            * std::pow(LAST_TEMPERATURE / FIRST_TEMPERATURE, double(t) / tries);
        const int i = below(int(texts.size()));
        const int place = below(int(texts[i].places.size()));
        const double delta = costAt(texts, i, place) - costAt(texts, i, texts[i].chosen);
        if (delta > 0
            && std::uniform_real_distribution<double>(0, 1)(random)
                   >= std::exp(-delta / temperature))
            continue;
        texts[i].chosen = place;
        change += delta;
        if (change < bestChange - LEAST_GAIN) {
            bestChange = change;
            for (std::size_t k = 0; k < texts.size(); ++k)
                best[k] = texts[k].chosen;
        }
    }
    for (std::size_t k = 0; k < texts.size(); ++k)
        texts[k].chosen = best[k];
    settle();
}

} // namespace

Board withTextsClear(const Board &board, const Library &library, const QSet<ObjectId> &ids,
                     ClearTexts clear, const std::function<bool()> &goOn)
{
    Board result = board;
    const QPainterPath edge = boardEdgePath(board);
    for (const BoardSide boardSide : {BoardSide::Top, BoardSide::Bottom}) {
        // Those of the silkscreen first, as if the others were not there.
        for (const bool screenOnly : {false, true}) {
            const Side side = sideOf(result, library, boardSide, ids, screenOnly);
            std::vector<Text> texts;
            for (int i = 0; i < int(result.placements.size()); ++i) {
                const Placement &placement = result.placements.at(i);
                if (placement.side != boardSide || !ids.contains(placement.id))
                    continue;
                for (const ComponentText which :
                     {ComponentText::Designator, ComponentText::Value}) {
                    if (!placementTextShown(placement, which).isEmpty()
                        && labelOf(placement, which).screenOnly == screenOnly)
                        texts.push_back(Text{
                            i, which, placesOf(result, i, which, side, edge, clear), 0, {}});
                }
            }
            choosePlaces(texts, clear, goOn);
            for (const Text &text : texts) {
                Placement &placement = result.placements[text.placement];
                Point &at = text.which == ComponentText::Designator ? placement.refAt
                                                                    : placement.valueAt;
                at = at + text.places[text.chosen].delta;
            }
        }
    }
    return result;
}

} // namespace ppcb
