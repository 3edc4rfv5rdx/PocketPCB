#pragma once

#include "footprint.h"
#include "graphic.h"
#include "objectid.h"

#include <QList>
#include <QMap>

namespace ppcb {

// A side of the board.
enum class BoardSide { Top, Bottom };

inline BoardSide otherSide(BoardSide side)
{
    return side == BoardSide::Top ? BoardSide::Bottom : BoardSide::Top;
}

// The layers of the board: each side has its copper, solder mask, silkscreen
// and solder paste (for parts on the surface, later); the outline is one
// for both. What is shown on the screen goes by layer.
enum class BoardLayer {
    CopperTop,
    CopperBottom,
    MaskTop,
    MaskBottom,
    SilkscreenTop,
    SilkscreenBottom,
    PasteTop,
    PasteBottom,
    Outline,
};
constexpr int BOARD_LAYER_COUNT = int(BoardLayer::Outline) + 1;

BoardLayer copperLayer(BoardSide side);
BoardLayer maskLayer(BoardSide side);
BoardLayer silkscreenLayer(BoardSide side);
BoardLayer pasteLayer(BoardSide side);

// A set of layers, such as those shown.
class BoardLayerSet
{
public:
    // Every layer.
    static BoardLayerSet all() { return BoardLayerSet((1u << BOARD_LAYER_COUNT) - 1); }
    BoardLayerSet() = default;

    bool contains(BoardLayer layer) const { return (m_bits & bit(layer)) != 0; }
    void set(BoardLayer layer, bool on)
    {
        m_bits = on ? (m_bits | bit(layer)) : (m_bits & ~bit(layer));
    }
    bool operator==(const BoardLayerSet &other) const { return m_bits == other.m_bits; }
    bool operator!=(const BoardLayerSet &other) const { return m_bits != other.m_bits; }

private:
    explicit BoardLayerSet(quint32 bits) : m_bits(bits) {}
    static quint32 bit(BoardLayer layer) { return 1u << int(layer); }

    quint32 m_bits = 0;
};

// A corner of the board outline. A radius greater than zero rounds it.
struct OutlineCorner
{
    Point at;
    Coord radius = 0;
};

// A footprint placed on the board for one component of the schematic.
struct Placement
{
    ObjectId id;
    // The schematic component it stands for. Renumbering the schematic does
    // not break this tie.
    ObjectId component;
    // Name of its footprint in the project library (see Library).
    QString footprint;
    // Copied from the component when the board is updated from the schematic.
    QString designator;
    QString value;

    // Position of the footprint's origin. On the bottom side the footprint
    // is flipped left to right first; then it is turned by 'rotation': 0, 90,
    // 180 or 270 degrees clockwise as seen from the top.
    Point at;
    int rotation = 0;
    BoardSide side = BoardSide::Top;
    // Its body lies on the other side of its row of pads, the leads bent the
    // other way (withBodiesMirrored()): the footprint is flipped left to
    // right once more before it is turned (isPlacedMirrored()).
    bool bodyMirrored = false;
    // Where the designator and the value are drawn, relative to 'at', and
    // whether they go to the silkscreen.
    Point refAt;
    Point valueAt;
    bool showRef = true;
    bool showValue = false;
    // A line on the silkscreen joins the designator, or the value, to the
    // part, when that text is shown (see leaderLine() in paint.h).
    bool refLine = false;
    bool valueLine = false;
    // It may not be moved or turned until this is taken off.
    bool locked = false;
    // A wire pad shows its label (padLabel); off, it has none, on the
    // screen or the silkscreen.
    bool showLabel = true;
    // A connector puts the labels of its contacts (contactLabels) on the
    // silkscreen; off, they are on the screen only.
    bool contactLabelsOnSilkscreen = false;
    // The colour of its body in three dimensions, "#rrggbb", in place of
    // the footprint's (withBodyColor()); empty for that one.
    QString bodyColor;

    // Net of every connected pad, by pad number. A pad that is not here
    // belongs to no net.
    QMap<QString, QString> padNets;

    // What the label of a wire pad says, where its wire goes (see
    // wirePadLabel()): made from the schematic by the Document each time
    // the design changes, never saved and left out of comparisons; empty
    // for any other part and for one not 'showLabel'. It stands at
    // 'valueAt', in place of the value a wire pad has none of: always on the
    // screen, on the silkscreen while 'showValue'.
    QString padLabel;
    // The same for each contact of a connector that is no wire pad, by pad
    // number (see contactLabel()): made and left out alike; empty for any
    // other part. Each stands beside its pad, out from the row
    // (contactLabelPlaces()).
    QMap<QString, QString> contactLabels;
};

// True when the footprint is flipped left to right before it is turned: on
// the bottom side, or its body mirrored, but not for both.
inline bool isPlacedMirrored(const Placement &placement)
{
    return (placement.side == BoardSide::Bottom) != placement.bodyMirrored;
}

// One straight piece of a track, with round ends. An empty net: not
// connected to anything of the schematic.
struct Track
{
    ObjectId id;
    BoardSide side = BoardSide::Top;
    QString net;
    Coord width = 0;
    Point from;
    Point to;
    // Laid by the autorouter and not touched by hand since: the autorouter
    // may take it up again. Not written when false.
    bool autorouted = false;
    // Laid by the autorouter narrower than its net class, to pass where a
    // track of the class's width does not: the rules check does not ask the
    // class's width of it. Lost when its width is changed. Not written when
    // false.
    bool necked = false;
};

// A via: a round pad with a hole, on both copper layers.
struct Via
{
    ObjectId id;
    Point at;
    QString net;
    // Diameters of the hole and of the copper.
    Coord drill = 0;
    Coord size = 0;
    // As Track::autorouted.
    bool autorouted = false;
};

// A wire link: a bare wire on the side of the parts, soldered into a pad
// with a hole at each end, joining them as a track would; what a board with
// copper on one side has where a track cannot go.
// The wire it is made of, across; it lies on the board between the parts.
constexpr Coord WIRE_LINK_WIRE = 600000;
// A bare link is level or upright, its length a whole number of
// WIRE_LINK_PITCH from the shortest to the longest, in nanometres.
constexpr Coord WIRE_LINK_PITCH = 2540000;
constexpr Coord WIRE_LINK_SHORTEST = 2 * WIRE_LINK_PITCH;
constexpr Coord WIRE_LINK_LONGEST = 12 * WIRE_LINK_PITCH;
// True when a link from 'from' to 'to' may be bare by its shape.
bool bareLinkShape(const Point &from, const Point &to);
// The designator prefix of the wire links.
QString linkPrefix();
struct WireLink
{
    ObjectId id;
    Point from;
    Point to;
    QString net;
    // xx1 (linkPrefix()), in any designator style: a prefix no part has, so
    // that the links never meet the designators of the schematic; printed
    // on the silkscreen. Empty for one laid before links had designators,
    // until the next autorouting names it. Not written when empty; one
    // written as JP1 or XN1, as links were named before, is read as xx1.
    QString designator;
    // Where the designator stands, from its own place beside the middle of
    // the wire (linkTextPoint()): moved by hand. Not written when zero.
    Point textAt;
    // Diameters of the holes and of the pads.
    Coord drill = 0;
    Coord size = 0;
    // An insulated, flexible wire, any way and length, over parts and other
    // links; else bare and straight. Not written when false.
    bool insulated = false;
    // As Track::autorouted.
    bool autorouted = false;
};

// Where copper is: on both sides, or on one; of the board, or of the pad
// of a mounting hole.
enum class CopperSides { Both, Top, Bottom };

// A mounting hole. It may have a copper ring around it, a pad on 'padSides',
// which may be given a net; one without a ring has no net. Plating, for a
// board from a factory, needs the ring on both sides; a board made at home
// has a ring without plating.
struct MountingHole
{
    ObjectId id;
    Point at;
    // Diameter.
    Coord drill = 0;
    bool plated = false;
    // Width of the copper ring.
    Coord ring = 0;
    CopperSides padSides = CopperSides::Both;
    QString net;
    // It may not be moved, changed or deleted until this is taken off.
    bool locked = false;
};

// The diameter a hole takes on the board: of its copper ring, or of the
// hole itself without one.
Coord holeOuterDiameter(const MountingHole &hole);


// The author's own drawing on the silkscreen of one side: text and lines.
struct BoardGraphic
{
    ObjectId id;
    BoardSide side = BoardSide::Top;
    Graphic graphic;
    // A text is turned about its anchor by 0, 90, 180 or 270 degrees
    // clockwise as seen from the top, after one on the bottom is mirrored
    // left to right (as a placement is). Other kinds keep 0. Not written
    // when 0.
    int rotation = 0;
};

// What an area (Zone) is.
enum class ZoneKind {
    // A copper pour.
    Copper,
    // Nothing of copper, no track, via or part may be in it, and the fills
    // of copper areas leave it out. It has no net.
    KeepOut,
    // A hole milled through the board, its outline the edge of the board
    // left round it (boardEdgePath()): what lies in it is off the board.
    // It has no net and goes through both sides.
    Slot,
};

// The narrowest slot a mill makes: the narrowest mill a factory has.
constexpr Coord SLOT_MIN_WIDTH = 1000000;

// An area drawn corner by corner on the board: of copper, a keep-out or a
// slot.
struct Zone
{
    ObjectId id;
    ZoneKind kind = ZoneKind::Copper;
    // The sides it is on: one for copper (zoneSide()), one or both for a
    // keep-out, both for a slot.
    CopperSides sides = CopperSides::Top;
    QString net;
    // Gap between the pour and the copper of other nets.
    Coord clearance = 0;
    // Corners of the outline, at least three; the last is joined to the first.
    QList<Point> points;
    // It may not be moved, reshaped or deleted until this is taken off. Not
    // written when false.
    bool locked = false;
};

// The board of a project.
struct Board
{
    // The sides of the board with copper: both, or one.
    CopperSides copper = CopperSides::Both;
    // The board's edge: a closed chain of corners (see outline.h). Empty
    // while the board has no outline yet.
    QList<OutlineCorner> outline;
    // The outline may not be changed or moved until this is taken off.
    bool outlineLocked = false;
    QList<Placement> placements;
    QList<Track> tracks;
    QList<Via> vias;
    QList<WireLink> links;
    QList<MountingHole> holes;
    QList<BoardGraphic> graphics;
    QList<Zone> zones;
};

bool operator==(const OutlineCorner &a, const OutlineCorner &b);
bool operator==(const Placement &a, const Placement &b);
bool operator==(const Track &a, const Track &b);
bool operator==(const Via &a, const Via &b);
bool operator==(const WireLink &a, const WireLink &b);
bool operator==(const MountingHole &a, const MountingHole &b);
bool operator==(const BoardGraphic &a, const BoardGraphic &b);
bool operator==(const Zone &a, const Zone &b);
bool operator==(const Board &a, const Board &b);

// True when 'sides' hold 'side'.
bool copperOn(CopperSides sides, BoardSide side);
// True when 'a' and 'b' have a side in common.
bool sidesMeet(CopperSides a, CopperSides b);
// The side of a copper area (one side only); of a keep-out on both, the top.
BoardSide zoneSide(const Zone &zone);
// The one side 'side' as sides.
CopperSides onlySide(BoardSide side);
// The sides a pad of a footprint has copper on, once its part is placed on
// 'partSide': a pad's Front is the side the part is on.
CopperSides padCopperSides(PadLayers layers, BoardSide partSide);
// True when the pad of 'hole' on 'board' has copper on 'side': it has a
// ring, on that side or on both; on a board of one side, on that one.
bool holePadOn(const Board &board, const MountingHole &hole, BoardSide side);
inline bool operator!=(const Board &a, const Board &b) { return !(a == b); }

QJsonObject boardToJson(const Board &board);
// Reads the body of a board file (the header is checked by the caller).
// After a failure (see reader.ok()) the result is not meaningful.
Board boardFromJson(const QJsonObject &root, JsonReader &reader);

// Board files (.ppbrd). On failure both return false and put a message for
// the user into 'error'; read() changes 'board' only on success.
class BoardFile
{
public:
    static bool read(const QString &path, Board &board, QString &error);
    static bool write(const QString &path, const Board &board, QString &error);
};

} // namespace ppcb
