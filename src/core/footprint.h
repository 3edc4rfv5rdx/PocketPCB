#pragma once

#include <optional>

#include "graphic.h"

#include <QList>

namespace ppcb {

enum class PadShape { Circle, Rect, Oval };

// Copper layers of a pad, relative to the side the part is mounted on:
// Front is that side, Back the opposite one.
enum class PadLayers { Both, Front, Back };

struct Pad
{
    // Connects the pad to the pin with the same number. Several pads may
    // share a number; an empty number is a pad connected to no pin.
    QString number;
    // Centre of the pad and of its hole.
    Point at;
    PadShape shape = PadShape::Circle;
    // Width and height; equal for a Circle.
    Coord sizeX = 0;
    Coord sizeY = 0;
    // Drill diameter; 0 is a pad without a hole (surface mount).
    Coord hole = 0;
    // The length of an oval hole, 'hole' across, lying along the longer side
    // of the pad; 0 for a round one.
    Coord holeLength = 0;
    // A pad without a hole is never on Both.
    PadLayers layers = PadLayers::Both;
};

bool operator==(const Pad &a, const Pad &b);
inline bool operator!=(const Pad &a, const Pad &b) { return !(a == b); }

// True when the hole of 'pad' is round, or oval, longer than wide and
// inside the longer side of the pad.
bool holeLengthFits(const Pad &pad);
// From the centre of the pad to the centre of one round end of its hole,
// the other as far the other way; (0, 0) for a round hole.
Point holeReach(const Pad &pad);

// A piece of the body of a part over the board, for the picture of the
// board in three dimensions: a box, a cylinder standing up, one lying along
// the longer side of its plan, a cone standing up (cut at its top or not),
// or a dome (half of an ellipsoid, round its plan).
enum class BodyShape { Box, Upright, Lying, Cone, Dome };

// True for the shapes standing round over a circle in the square of their
// plan: an upright cylinder, a cone and a dome.
bool isRoundBody(BodyShape shape);

struct Body
{
    BodyShape shape = BodyShape::Box;
    // Across and down the page; 0 for both takes the drawing of the body
    // on the silkscreen. A round one (isRoundBody()) is as wide as the
    // smaller, a lying cylinder as thick.
    Coord sizeX = 0;
    Coord sizeY = 0;
    // How high it stands, its top above its bottom; a lying cylinder's is
    // its thickness, and this is not used.
    Coord height = 0;
    // How far its bottom stands above the board.
    Coord raised = 0;
    // "#rrggbb".
    QString color;
    // Where its middle is: from the origin of the footprint for a piece
    // with a size, so that it stays put whatever the silkscreen; from the
    // middle of the drawing of the silkscreen for one that takes that.
    Point offset;
    // The width of a cone's top; 0 for a point. Not used by other shapes.
    Coord topSize = 0;
    // A lying cylinder lies along the shorter side of its plan, a disc
    // standing on its edge: the thick end of a resistor. Not used by other
    // shapes.
    bool across = false;
};

// True for a piece with a size of its own; one without takes the drawing
// of the silkscreen.
bool hasOwnSize(const Body &body);

bool operator==(const Body &a, const Body &b);
inline bool operator!=(const Body &a, const Body &b) { return !(a == b); }

// The colour of a body that is given none: a black plastic.
extern const char DEFAULT_BODY_COLOR[];

// A footprint. Coordinates are relative to the footprint's origin, as seen
// from the side the part is mounted on.
struct Footprint
{
    QList<Pad> pads;
    // Body outline for the silkscreen.
    QList<Graphic> graphics;
    // Where the reference designator and the value are first placed.
    Point refAt;
    Point valueAt;
    // The pieces of its body, each a solid of its own; none for a part drawn
    // in three dimensions with only its pads and silkscreen.
    QList<Body> bodies;
};

bool operator==(const Footprint &a, const Footprint &b);
inline bool operator!=(const Footprint &a, const Footprint &b) { return !(a == b); }

// True for a footprint of a part on the surface of the board (SMD): it has
// pads, and none of them has a hole.
bool isSurfaceMounted(const Footprint &footprint);

// The colour of the body of 'footprint', its first piece's; empty for none.
QString bodyColor(const Footprint &footprint);
// 'footprint' with its body in 'color' ("#rrggbb"): the pieces as coloured
// as the first, the others (the screws of a terminal, the pins of a header)
// keeping theirs. As it is when 'color' is empty.
Footprint withBodyColor(const Footprint &footprint, const QString &color);

// A colour as "#rrggbb"; anything else is an error of 'reader'.
QString colorFromJson(const QJsonObject &object, const char *key, const QString &where,
                      JsonReader &reader);
QJsonObject footprintToJson(const Footprint &footprint);
// 'where' is the path of the object for error messages. After a failure
// (see reader.ok()) the result is not meaningful.
Footprint footprintFromJson(const QJsonObject &object, const QString &where, JsonReader &reader);

} // namespace ppcb
