#pragma once

#include "graphic.h"
#include "objectid.h"
#include "symbol.h"

#include <QList>

#include <optional>

namespace ppcb {

// A part placed on a sheet. The part, its symbol and its footprint are
// found in the project library by name (see Library).
struct Component
{
    ObjectId id;
    // Name of the part it was placed from.
    QString part;
    // Which unit of a part of several it is (Part::units), 0 the first;
    // the units of one part share its designator.
    int unit = 0;
    // Name of the chosen footprint; empty when it has none.
    QString footprint;
    // Reference designator ("R1") and value ("10k").
    QString designator;
    QString value;
    // Not on the board: mounted on the panel, on a heatsink and so on.
    bool offBoard = false;
    // Rated power in milliwatts, of a part that has one (Part::powerMw);
    // 0 for none. A resistor shows it as a mark inside its body.
    int powerMw = 0;
    // A note of the user's: not drawn on the sheet; for the list of parts.
    QString comment;

    // Position of the symbol's origin; rotation is 0, 90, 180 or 270 degrees
    // clockwise on screen; mirroring flips the symbol left to right first.
    Point at;
    int rotation = 0;
    bool mirrored = false;
    // Where the designator and the value are drawn, relative to 'at'.
    Point refAt;
    Point valueAt;
    // A line with an arrow joins the nearer of those texts to the symbol
    // (see componentLeader() in paint.h). Not written when false.
    bool lineToPart = false;
    // It may not be moved, turned or mirrored until this is taken off.
    bool locked = false;
    // Inputs swapped: pin i of its symbol carries the number and the name
    // of pin pinOrder[i], a permutation of the indexes of the symbol's pins
    // within its groups of pins that may change places
    // (Symbol::swappablePins). Indexes, not numbers, so that it holds for
    // the other gates of a chip, which are drawn alike. Empty, or not such
    // a permutation for its symbol (pinOrderFits()): each pin its own. Not
    // written when empty.
    QList<int> pinOrder;
};

// 'order' is a Component::pinOrder that 'symbol' takes: one index for each
// of its pins, moved only within a group of Symbol::swappablePins.
bool pinOrderFits(const QList<int> &order, const Symbol &symbol);
// The number pin 'index' of 'symbol' has on 'component', after its pins'
// numbers changed places (Component::pinOrder).
QString componentPinNumber(const Component &component, const Symbol &symbol, int index);
// 'symbol' as 'component' shows it, with those numbers and names.
Symbol componentSymbol(const Component &component, const Symbol &symbol);

// A wire: a chain of points; every segment is horizontal, vertical or at 45 degrees.
struct Wire
{
    ObjectId id;
    QList<Point> points;
};

// A bus: a line with a name like "D[0..7]", a chain of points under the
// rules of a wire. It connects nothing by itself: a wire that ends on it is
// joined to the others only by its label ("D0", "D1").
struct Bus
{
    ObjectId id;
    QList<Point> points;
    QString name;
    // Where the name is shown, each place relative to the first point: just
    // above it at first. A bus may show it more than once, and a branch of
    // a bus (see joinedBuses()) not at all.
    QList<Point> namesAt = {Point()};
};

enum class LabelScope { Global, Local };

// A net label: wires with the same label are one net.
struct Label
{
    ObjectId id;
    // The point that joins it: on a wire or a pin.
    Point at;
    QString text;
    // Where the text stands, relative to 'at': at the point itself, just
    // above the wire, unless moved away from it.
    Point textAt;
    LabelScope scope = LabelScope::Global;
    int rotation = 0;
    // Net class given to the net through this label; empty: not given here.
    QString netClass;
};

// A power or ground symbol (GND, +5V): all with one name are one net,
// whatever they are drawn as. Its drawing is a power symbol of the project
// library (see Symbol::power), whose one pin is at 'at'.
struct PowerSymbol
{
    ObjectId id;
    Point at;
    // The net name.
    QString name;
    int rotation = 0;
    // How far the net name is moved from where its symbol puts it (its
    // 'valueAt', turned with it); turned and mirrored with the symbol. Not
    // written when not moved.
    Point nameOffset;
    // Library name of the symbol it is drawn with.
    QString symbol;
    // It may not be moved, turned or mirrored until this is taken off.
    bool locked = false;
};

// The cross on a pin that is left unconnected on purpose.
struct NoConnect
{
    ObjectId id;
    Point at;
};

// How a line drawn on a sheet looks: solid; dashed, as a mechanical link;
// dash-dot, as the edge of a screen or of a block; double, a mechanical link
// where there is little room. Double makes two lines of a line only; other
// kinds of drawing are drawn solid with it.
enum class LineStyle { Solid, Dashed, DashDot, Double };

// Free drawing on a sheet: comments, frames around blocks, mechanical links.
// Connects nothing. Its look is 'style'; 'graphic.dashed' stays false on a
// sheet (a file's "dashed" is read as LineStyle::Dashed).
struct SheetGraphic
{
    ObjectId id;
    Graphic graphic;
    LineStyle style = LineStyle::Solid;
    // A text is turned about its anchor by 0, 90, 180 or 270 degrees
    // clockwise, and drawn so that it reads left to right (0, 180) or
    // bottom to top (90, 270), its lines ('\n' between them) going down or
    // right. Other kinds keep 0. Not written when 0.
    int rotation = 0;
    // A text only: drawn in a frame. Not written when false.
    bool framed = false;
    // A text only: the point a leader line from it points to, ending in an
    // arrow there, as a note on a point of the circuit. It goes with that
    // point when what is there moves (see withMarksCarried()). Not written
    // when there is none.
    std::optional<Point> leader;
    // A text only: a note with the value the components 'valueOf' of its
    // sheet have, 'value', in place of the value at each of them: its text
    // is their designators and that value ("D1-D5, D7: 1N4007"), made
    // anew after every change (withValueNotesKept()). Empty for any other
    // text. Not written when empty.
    QList<ObjectId> valueOf;
    QString value;
};

enum class PaperSize { A4, A3 };

struct Sheet
{
    ObjectId id;
    QString title;
    PaperSize paper = PaperSize::A4;
    // The paper stands upright, its short side along X; else it lies.
    bool portrait = false;
    QList<Component> components;
    QList<Wire> wires;
    QList<Bus> buses;
    QList<Label> labels;
    QList<PowerSymbol> powerSymbols;
    QList<NoConnect> noConnects;
    QList<SheetGraphic> graphics;
};

// The whole schematic of a project.
struct Schematic
{
    // At least one in a schematic read from a file.
    QList<Sheet> sheets;
};

// True when nothing is drawn on 'sheet'.
bool isSheetEmpty(const Sheet &sheet);
// "A4", "A3": as the files and the menus write it.
QString paperSizeName(PaperSize paper);

bool operator==(const Component &a, const Component &b);
bool operator==(const Wire &a, const Wire &b);
bool operator==(const Bus &a, const Bus &b);
bool operator==(const Label &a, const Label &b);
bool operator==(const PowerSymbol &a, const PowerSymbol &b);
bool operator==(const NoConnect &a, const NoConnect &b);
bool operator==(const SheetGraphic &a, const SheetGraphic &b);
bool operator==(const Sheet &a, const Sheet &b);
bool operator==(const Schematic &a, const Schematic &b);
inline bool operator!=(const Schematic &a, const Schematic &b) { return !(a == b); }

QJsonObject schematicToJson(const Schematic &schematic);
// Reads the body of a schematic file (the header is checked by the caller).
// After a failure (see reader.ok()) the result is not meaningful.
Schematic schematicFromJson(const QJsonObject &root, JsonReader &reader);

// Schematic files (.ppsch). On failure both return false and put a message
// for the user into 'error'; read() changes 'schematic' only on success.
class SchematicFile
{
public:
    static bool read(const QString &path, Schematic &schematic, QString &error);
    static bool write(const QString &path, const Schematic &schematic, QString &error);
};

} // namespace ppcb
