#pragma once

#include "boardprint.h"
#include "drc.h"
#include "erc.h"
#include "project.h"
#include "zonefill.h"

#include <QColor>
#include <QLineF>
#include <QPainterPath>
#include <QPointF>
#include <QPolygonF>
#include <QRectF>
#include <QTransform>

#include <optional>

class QPainter;

namespace ppcb {

// How thick wires and the lines of symbols are drawn on a sheet, and the
// lines drawn on it at first.
constexpr Coord SHEET_WIRE_WIDTH = 500000;
// The dot where wires join.
constexpr Coord SHEET_JUNCTION_DIAMETER = 1600000;

// Drawing of library objects, of a schematic sheet and of the board. The
// painter works in millimetres, the unit of the canvas scene; the model's
// nanometres are converted here.

// Every colour of the drawing, in one place.
namespace paintcolor {
inline QColor background() { return QColor(255, 255, 255); }
inline QColor symbol() { return QColor(132, 0, 0); }
inline QColor pinText() { return QColor(0, 100, 100); }
// "REF" and "VALUE" marks and the origin cross.
inline QColor placeholder() { return QColor(140, 140, 140); }
// The silkscreen of a footprint shown alone, on the paper.
inline QColor silkscreen() { return QColor(0, 132, 132); }
// The plate of a measurement in the library editor and its text.
inline QColor measureBack() { return QColor(30, 34, 44, 235); }
inline QColor measureText() { return QColor(255, 255, 255); }
inline QColor padBoth() { return QColor(190, 150, 0); }
inline QColor padFront() { return QColor(200, 50, 50); }
inline QColor padBack() { return QColor(50, 90, 200); }
inline QColor padText() { return QColor(255, 255, 255); }
// The schematic.
inline QColor wire() { return QColor(0, 132, 0); }
// The dot where wires join: the colour of the parts, so that it stands out
// on the wires.
inline QColor junction() { return symbol(); }
inline QColor bus() { return QColor(0, 0, 160); }
inline QColor label() { return QColor(0, 100, 100); }
// The plate under the text of a label that lies on no wire and no pin, and
// so joins nothing; the text on it has the background's colour.
inline QColor looseLabel() { return QColor(220, 0, 0); }
inline QColor noConnect() { return QColor(0, 0, 160); }
// A no-connect mark on no pin of a part.
inline QColor looseNoConnect() { return QColor(220, 0, 0); }
inline QColor sheetGraphic() { return QColor(70, 70, 70); }
inline QColor sheetFrame() { return QColor(90, 90, 90); }
// The board, on black. Copper has the colours of the pads: padFront() on
// the top side, padBack() on the bottom, padBoth() for what goes through;
// a via is violet.
inline QColor boardBackground() { return QColor(0, 0, 0); }
inline QColor via() { return QColor(160, 80, 220); }
inline QColor silkscreenTop() { return QColor(240, 240, 240); }
inline QColor silkscreenBottom() { return QColor(160, 160, 160); }
inline QColor maskTop() { return QColor(40, 150, 70); }
inline QColor maskBottom() { return QColor(40, 110, 150); }
inline QColor pasteTop() { return QColor(180, 180, 180); }
inline QColor pasteBottom() { return QColor(120, 120, 120); }
// Lilac, so that yellow is left to the locked parts.
inline QColor boardOutline() { return QColor(200, 162, 200); }
// The silkscreen of a locked part on the board, and a locked hole, on the
// screen only.
inline QColor lockedPart() { return QColor(230, 200, 0); }
// What was kept from moving because it is locked, for a moment.
inline QColor lockRefused() { return QColor(230, 30, 30); }
// A ring where a drag would join two nets.
inline QColor netsJoined() { return QColor(230, 30, 30); }
// The label of a wire pad that is not on the silkscreen, on the screen.
inline QColor padLabel() { return QColor(255, 170, 90); }
// The lines of the pads still to be joined (ratsnest()), on the screen only.
inline QColor ratsnest() { return QColor(150, 240, 150); }
// The mark of the origin, which coordinates on the board count from.
inline QColor boardOrigin() { return QColor(0, 200, 220); }
// The origin of a footprint in its editor: red orange, seen on anything.
inline QColor footprintOrigin() { return QColor(255, 80, 0); }
inline QColor bareHole() { return QColor(100, 100, 100); }
// The plating of a hole, a line round the inside of its pad.
inline QColor platedWall() { return QColor(255, 255, 255); }
// What stands in for a symbol or a footprint the project library lacks.
inline QColor missing() { return QColor(220, 0, 0); }
// An error and a warning wherever they are told by colour: the rings of
// the rules checks, the status bar, a count of connections left unrouted.
inline QColor error() { return QColor(220, 0, 0); }
inline QColor warning() { return QColor(255, 140, 0); }
// The circle round a narrowed track (Track::necked) when shown: a deeper
// green than the ratsnest.
inline QColor narrowPlace() { return QColor(0, 190, 0); }
// A count to look at, as of wire links laid.
inline QColor noteCount() { return QColor(0, 80, 210); }
// The selection and the rectangle drawn to choose with.
inline QColor selection() { return QColor(0, 120, 215); }
// The dashed line from a part's text chosen to the part: bright on the dark
// board, dark on the sheet, whatever colour its background is.
inline QColor textGuide() { return QColor(255, 130, 0); }
inline QColor sheetTextGuide() { return QColor(90, 40, 0); }
// The edge and the hatching of a keep-out area on the board.
inline QColor keepOut() { return QColor(230, 40, 60); }
// The net lit: under the mouse, or chosen in the table of nets.
inline QColor litNet() { return QColor(255, 115, 0); }
// The question mark of a question asked before deleting much.
inline QColor deleteQuestion() { return QColor(255, 140, 0); }
// The ring around a problem the rules check found.
inline QColor ercMark() { return error(); }
// The ring around a warning of the board's rules check.
inline QColor drcWarning() { return warning(); }
} // namespace paintcolor

QPointF toMm(const Point &point);
// The letter height of the designators and the values on a sheet.
constexpr Coord SHEET_NAME_TEXT_HEIGHT = 2540000;

// The end of a pin's line that touches the symbol body.
Point pinBodyEnd(const Pin &pin);

// Rectangles that hold everything paintSymbol() / paintFootprint() draw.
// Never empty, so a view can always be fitted to them.
QRectF symbolBounds(const Symbol &symbol);
// The rectangle the drawings of 'symbol' take, its body: pins and the
// texts of the program left out. Null when the symbol has no drawings.
QRectF symbolBodyBounds(const Symbol &symbol);
QRectF footprintBounds(const Footprint &footprint);
// The rectangle the silkscreen drawings of 'footprint' take, its body;
// null when it has none.
QRectF footprintBodyBounds(const Footprint &footprint);
// The rectangle of the copper of 'pad', in millimetres.
QRectF padRect(const Pad &pad);
// The outline of a hole 'diameter' wide about 'at', its round ends 'reach'
// either way from there, across or down (holeReach()), in millimetres; a
// circle when that is (0, 0).
QPainterPath holePath(const QPointF &at, const QPointF &reach, double diameter);
// 'points' in millimetres.
QPolygonF toPolygon(const QList<Point> &points);
// The rectangle 'graphic' covers, its line included, in millimetres.
QRectF graphicRect(const Graphic &graphic);
// The line 'graphic' is found by, in millimetres: its outline, circles and
// arcs cut into straight pieces; empty for one found by its area (a text,
// a filled polygon).
QPolygonF graphicOutline(const Graphic &graphic);
// Where the drawing of 'item' is put on the board: for a text, from its
// own drawing about the origin (its anchor moved there) mirrored on the
// bottom, turned by its rotation and moved to its anchor; nothing for
// other kinds, which stand where they are.
QTransform boardGraphicTransform(const BoardGraphic &item);
// The drawing of 'item' that transform puts on the board: a text with its
// anchor at the origin, other kinds as they are.
Graphic boardGraphicDrawn(const BoardGraphic &item);
// The rectangle 'item' covers on the board, in millimetres.
QRectF boardGraphicRect(const BoardGraphic &item);
// The same for a drawing of a sheet: a text is drawn about the origin,
// turned by its rotation and moved to its anchor; other kinds stand where
// they are. Its rectangle holds both lines of a double line.
QTransform sheetGraphicTransform(const SheetGraphic &item);
Graphic sheetGraphicDrawn(const SheetGraphic &item);
QRectF sheetGraphicRect(const SheetGraphic &item);
// The frame of a text of a sheet, in millimetres: the text's rectangle with
// a margin round it. A framed text is found and chosen by it.
QRectF sheetTextFrame(const SheetGraphic &item);
// The leader of a text of a sheet (SheetGraphic::leader), in millimetres:
// from the nearest point of its frame, drawn or not, to the point it points
// to. Null when it has none, or when that point lies inside the frame.
QLineF sheetTextLeader(const SheetGraphic &item);

void paintSymbol(QPainter &painter, const Symbol &symbol);
void paintFootprint(QPainter &painter, const Footprint &footprint);
// The pads alone, and the drawings of the silkscreen alone, as
// paintFootprint() draws them.
void paintFootprintPads(QPainter &painter, const QList<Pad> &pads);
void paintFootprintGraphics(QPainter &painter, const QList<Graphic> &graphics);
// The drawings alone, and the pins alone, as paintSymbol() draws them.
void paintSymbolGraphics(QPainter &painter, const QList<Graphic> &graphics);
void paintSymbolPins(QPainter &painter, const QList<Pin> &pins, bool showNumbers, bool showNames);

// The paper of a sheet: its top left corner is the origin, the long side
// along X, or along Y on portrait paper.
QRectF paperRect(const Sheet &sheet);

// What maps 'paper' (millimetres) onto a page 'page' wide and high, in the
// page's own units: turned a quarter clockwise when one stands upright and
// the other lies, then as large as it fits without changing its shape,
// centred. A paper the size of the page fills it exactly. Nothing for an
// empty paper or page.
QTransform paperOnPage(const QRectF &paper, const QSizeF &page);

// While one lives, everything this file draws on this thread is in its
// colour, but for what is drawn in the background's colour over it: a
// sheet for paper. Ones made inside another change nothing more.
class SingleInk
{
public:
    explicit SingleInk(const QColor &color);
    ~SingleInk();
    SingleInk(const SingleInk &) = delete;
    SingleInk &operator=(const SingleInk &) = delete;

private:
    bool m_set = false;
};

// The same in black.
class MonochromeInk : public SingleInk
{
public:
    MonochromeInk();
};

// How components are shown on a sheet, by the project's designator style:
// in the GOST style a rated power is a mark inside the body and a unit of a
// part of several is "DA1.1"; in the international one the power is text
// after the value where it is not the power most components have, and the
// unit "U1A".
struct ComponentShown
{
    DesignatorStyle style = DesignatorStyle::Gost;
    // The power left without text (commonPowerMw()), in milliwatts.
    int commonMw = 0;
    // The units of parts of several that are not the leaders of their
    // groups (unitLeaders()): they repeat the leader's value, so it is not
    // drawn on them.
    QSet<ObjectId> valueHidden;
    // The components whose value a note says (SheetGraphic::valueOf): it is
    // not drawn at them, but a power shown as text is.
    QSet<ObjectId> valueNoted;

    bool powerMarks() const { return style == DesignatorStyle::Gost; }
};

// Sheet 'index' of the schematic: the frame with the title block, then
// everything placed on the sheet. Texts stay readable whatever way a symbol
// is turned or mirrored. An index out of range draws nothing. Symbols come
// from 'library'; one it lacks is drawn as a red square with a question mark.
// Rated powers are shown as 'power' says. 'boldWires', pieces of wires in
// millimetres, are drawn twice as thick, under the dots where wires join.
void paintSheet(QPainter &painter, const Schematic &schematic, const Library &library,
                int index, const TitleBlock &titleBlock, const ComponentShown &power,
                const QList<QLineF> &boldWires = {});
// A red ring around each of 'problems' on sheet 'index'.
void paintErcMarks(QPainter &painter, const QList<ErcProblem> &problems, int index);
// A ring around each of the board's 'problems': red for an error, orange
// for a warning, the errors over the warnings.
void paintDrcMarks(QPainter &painter, const QList<DrcProblem> &problems);

// Where an object of a sheet is for the mouse, in millimetres. What is a
// line — a wire, a bus, a drawing that is not filled in — is found by its
// line; anything else by a rectangle around what is drawn of it (a
// component's texts included). 'rect' holds the whole object either way.
struct SheetObjectShape
{
    ObjectId id;
    QRectF rect;
    // The line, for what is found by it; empty for the rest.
    QPolygonF polyline;
    // What a rectangle must hold to choose it: the drawing of a component
    // or a power symbol without its texts. Null for the whole 'rect'.
    QRectF body;
};

// The shapes of everything placed on 'sheet', in the order it is drawn: the
// last is on top.
QList<SheetObjectShape> sheetObjectShapes(const Sheet &sheet, const Library &library,
                                          const ComponentShown &power);

// What holds everything placed on 'sheet', texts and bus names included:
// what a view fitted to the drawing shows. Null when nothing is placed.
QRectF sheetDrawingBounds(const Sheet &sheet, const Library &library, const ComponentShown &power);

// "Revision", the title block's field, as the title block and the dialogs
// name it.
QString revisionWord();
// The rows of the title block of sheet 'index', top down: each field of
// 'titleBlock' that is not empty, the sheet's title second, the revision as
// "Revision: B", then "Sheet 1 of 2" and the note.
QStringList titleBlockRows(const Schematic &schematic, int index, const TitleBlock &titleBlock);

// The texts a component shows beside its symbol.
enum class ComponentText { Designator, Value };
// The other of the two.
inline ComponentText otherText(ComponentText text)
{
    return text == ComponentText::Designator ? ComponentText::Value : ComponentText::Designator;
}
// The texts chosen of one part, a TextHit on a sheet or a PlacementText on
// the board, after Ctrl and a click on 'clicked', a text of that part: taken
// away when it was chosen, the other staying if it was too, else added.
template <typename Text>
Text textToggled(const Text &chosen, const Text &clicked)
{
    if (!chosen.both && chosen.text == clicked.text)
        return Text();
    Text result = clicked;
    result.both = !chosen.both;
    if (chosen.both)
        result.text = otherText(clicked.text);
    return result;
}
// Where the grey REF or VALUE mark of a symbol or a footprint of the
// library stands at 'at', in millimetres.
QRectF placeholderRect(const Point &at, ComponentText text);
// What is drawn for the text: the designator, with the unit of a part of
// several after it (unitSuffix()), or the value, nothing for a unit in
// 'power.valueHidden', nor for a component in 'power.valueNoted' but its
// rated power; a grey "VALUE"
// mark stands where the value is empty, to show where it goes and to be
// taken there, unless the component's part in 'library' needs no value.
// The rated power goes on a line of its own under the value, or the mark
// ('\n' between them), when 'power' shows it as text and it is not the
// common one.
QString componentTextShown(const Component &component, ComponentText text,
                           const Library &library, const ComponentShown &power);
// Where the text stands on the sheet: the component's point and the text's offset.
Point componentTextPoint(const Component &component, ComponentText text);
// A rectangle surely holding the text as it is drawn, in millimetres.
QRectF componentTextRect(const Component &component, ComponentText text,
                         const Library &library, const ComponentShown &power);
// The same for its first line alone: where the value is typed in place.
QRectF componentTextFirstLineRect(const Component &component, ComponentText text,
                                  const Library &library, const ComponentShown &power);
// The line from a component's texts to its symbol, when it has one
// (Component::lineToPart), in millimetres: from the edge of the text shown
// nearer to the middle of the symbol's body, towards that middle, to the edge
// of the body's rectangle, where its arrow points. Null otherwise, or when
// that text reaches the body.
QLineF componentLeader(const Component &component, const Library &library,
                       const ComponentShown &power);

// Where the name of a bus stands the 'index'th time it is shown: its first
// point and that place's offset; its first point when there is no such place.
Point busNamePoint(const Bus &bus, int index);
// A rectangle surely holding the name of a bus shown there, in millimetres:
// just above where it stands.
QRectF busNameRect(const Bus &bus, int index);

// Where the text of a label stands: its point and the text's offset.
Point labelTextPoint(const Label &label);
// A rectangle surely holding the text of a label, in millimetres. The
// label as a whole is also found by its point (see sheetObjectShapes()).
QRectF labelTextRect(const Label &label);

// A rectangle surely holding the net name of a power symbol, in
// millimetres, where it is drawn or would be if its symbol did not hide it;
// a square around its point when 'library' lacks the symbol.
QRectF powerNameRect(const PowerSymbol &power, const Library &library);
// The same where the name is drawn; empty where it is not: its symbol
// hides it, or 'library' lacks the symbol.
QRectF shownPowerNameRect(const PowerSymbol &power, const Library &library);

// The colour 'layer' is drawn in on the board.
QColor boardLayerColor(BoardLayer layer);

// The rectangle a placement covers on the board, in millimetres: its
// footprint turned and flipped with it, or the mark of a missing one when
// 'library' lacks the footprint.
QRectF placementRect(const Placement &placement, const Library &library);
// The rectangle its body covers: the pads and the silkscreen drawings of
// its footprint, without the places of its texts; placementRect() when
// 'library' lacks the footprint or it has neither.
QRectF placementBodyRect(const Placement &placement, const Library &library);
// The designator or the value a placement shows on the screen, where it
// is chosen and dragged; empty when it shows none. A wire pad shows its
// label (Placement::padLabel) in place of the value, on the silkscreen or
// not.
QString placementTextShown(const Placement &placement, ComponentText text);
// The same as it goes onto the silkscreen: a wire pad's label only while
// 'showValue'.
QString placementTextOnSilkscreen(const Placement &placement, ComponentText text);
// The labels of the wire pads of 'board' and of the contacts of its
// connectors that are not on the silkscreen, in a colour of their own, as
// the screen shows them over the board; only those on a side whose
// silkscreen is in 'shown'. 'library' has the footprints.
void paintPadLabelsOffSilkscreen(QPainter &painter, const Board &board, const Library &library,
                                 const BoardLayerSet &shown);
// Where the label of a contact of a connector stands (Placement::
// contactLabels): beside its pad, out from the row the pads stand in, on
// the side of the row's middle the pad is on, up or left of a single row;
// the text runs along that way out, turned a quarter where it points up or
// down on the board so that labels of pads side by side do not meet.
struct ContactLabelPlace
{
    QString text;
    // The point the text starts or ends at, on the board in millimetres.
    QPointF at;
    // How the text is turned and mirrored about 'at'.
    QTransform turn;
    TextAlign align = TextAlign::Left;
};
QList<ContactLabelPlace> contactLabelPlaces(const Placement &placement, const Footprint &footprint);
// A rectangle surely holding that text as it is drawn, in millimetres.
QRectF contactLabelRect(const ContactLabelPlace &place);
// Where that text stands on the board: the placement's point and the
// text's offset.
Point placementTextPoint(const Placement &placement, ComponentText text);
// A rectangle surely holding that text as it is drawn, in millimetres;
// one of no size when it is not shown.
QRectF placementTextRect(const Placement &placement, ComponentText text);
// The same, no lower than its own letters reach: capitals and digits do not
// go under the baseline.
QRectF placementTextInk(const Placement &placement, ComponentText text);
// Where the designator of a wire link stands on the board: beside the
// middle of its wire, clear of its pads, and moved by its offset
// (WireLink::textAt).
Point linkTextPoint(const WireLink &link);
// A rectangle surely holding it as it is drawn, in millimetres; one of no
// size for a link without a designator.
QRectF linkTextRect(const WireLink &link);

// The line on the silkscreen from a placement's text to the part, when
// the text is shown and has its line (Placement::refLine, valueLine): from
// the placement's point to the nearest point of the text's edge, in
// millimetres. Null otherwise, or when the text covers that point.
QLineF leaderLine(const Placement &placement, ComponentText text);

// The closed outline of the board, its corners rounded; empty for a board
// without one.
QPainterPath outlinePath(const QList<OutlineCorner> &outline);
// The edge of the board: its outline and the outline of each slot in it
// (ZoneKind::Slot), each a closed subpath, filled odd-even so that what it
// holds (contains()) is the board left between them; slots that overlap or
// touch are one subpath, their union. Empty for a board
// without an outline: its slots then count for nothing.
QPainterPath boardEdgePath(const Board &board);
// The lines of boardEdgePath(), each closed (its last point its first):
// the outline's, then the slots'.
QList<QPolygonF> boardEdgeLines(const Board &board);
// A rectangle that holds everything paintBoard() draws; never empty.
QRectF boardBounds(const Board &board, const Library &library);
// A rectangle that holds what is laid on the board, without its outline:
// parts (those off the board too), tracks, vias, holes, drawings and zones;
// boardBounds() when nothing but the outline is there.
QRectF layoutBounds(const Board &board, const Library &library);
// The board as seen from the top: bottom copper under top copper, the
// silkscreen and the outline over them. What lies on the bottom side is
// mirrored, texts included, as it is on the real board. Footprints come
// from 'library'; one it lacks is drawn as a red square with a question mark.
// Only the layers in 'shown' are drawn; a pad or a via through the board
// shows while either copper layer does, and holes always show. With
// 'lockedMarked', for the screen, the silkscreen of a locked part is drawn
// yellow instead of its side's colour, and so is a locked hole. With
// 'bright', the side chosen on the screen, the copper of the other side
// is darker and under it. The wires of wire links and their designators,
// though on the top silkscreen, go by 'linkWires' alone, so that the
// screen shows them with the silkscreen hidden or hides them with it
// shown; their pads are copper. The copper areas are outlined dashed, and
// filled under the tracks of their side with 'fills' (zoneFills()) when
// given.
void paintBoard(QPainter &painter, const Board &board, const Library &library,
                const BoardLayerSet &shown = BoardLayerSet::all(), bool lockedMarked = false,
                std::optional<BoardSide> bright = std::nullopt, bool linkWires = true,
                const QList<ZoneFill> *fills = nullptr);

// Layer 'print.layer' of side 'print.side' of 'board', printed for a board
// made at home (boardprint.h), in the board's millimetres and not
// mirrored, with the outline as a thin line and the registration marks
// around 'area' (the board's rectangle) when asked for.
// The copper: the fills of the copper areas ('fills', zoneFills()), the
// tracks, the pads of parts, wire links and holes, the vias, and a centre
// hole of print.centreHole, no wider than the drill, in
// the middle of each pad with a hole, and a circle inside the edge of each
// hole without a pad with a cross over its middle; in black on white, or
// white on black over 'area' and the marks when inverted. Edges are not
// smoothed: solid black to the last dot. The silkscreen: what the board
// shows on it, in black.
void paintBoardLayerPrint(QPainter &painter, const Board &board, const Library &library,
                          const QList<ZoneFill> &fills, const BoardPrint &print,
                          const QRectF &area);
// The silkscreen of 'side' as it is made, in black: what the board shows
// on it (see paintBoard()), locked parts not marked.
void paintSilkscreenLayer(QPainter &painter, const Board &board, const Library &library,
                          BoardSide side);
// The same in 'color'.
void paintSilkscreenLayer(QPainter &painter, const Board &board, const Library &library,
                          BoardSide side, const QColor &color);
// The band at the top of a page of the board's print, in black, its top
// left corner at 'at': 'caption', under it the scale ruler of
// SCALE_RULER_LENGTH mm with 'rulerLabel' after it, and under that the
// lines of the drill table (boardPrintDrillLines()), BOARD_PRINT_DRILL_LINE
// apart.
void paintBoardPrintHeader(QPainter &painter, const QPointF &at, const QString &caption,
                           const QString &rulerLabel, const QStringList &drillLines);
// The entries of the drill table on lines no wider than 'width' mm, in the
// header's text, a few spaces between two on a line; an entry wider than
// that on a line alone. None for no entries.
QStringList boardPrintDrillLines(const QStringList &entries, double width);

} // namespace ppcb
