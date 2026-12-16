#pragma once

#include "paint.h"

#include <QByteArray>
#include <QHash>
#include <QSet>

namespace ppcb {

// What the mouse finds on a sheet and what is done to a selection there.
// A selection is a set of object ids; ids of objects not on the sheet are
// left alone, so a selection may outlive the objects it names.

// How far 'point' is from the segment 'a'-'b'.
double distanceToSegment(const QPointF &point, const QPointF &a, const QPointF &b);

// True when 'point' lies within 'tolerance' of the line 'polyline' (all in
// millimetres), or of its one point.
bool isNearPolyline(const QPolygonF &polyline, const QPointF &point, double tolerance);

// The object under 'point' (millimetres): one found by its line when within
// 'tolerance' of it, any other when the point is in its rectangle grown by
// 'tolerance'. One found by its line comes first, so that a wire can be
// taken where it reaches a part; then one by its drawing without its texts
// (SheetObjectShape::body), so that the texts of a part beside it do not
// take the click; then the topmost. A null id when nothing is.
ObjectId objectAt(const QList<SheetObjectShape> &shapes, const QPointF &point, double tolerance);

// The objects that lie wholly inside 'rect' (millimetres): a component or
// a power symbol by its drawing alone (SheetObjectShape::body).
QSet<ObjectId> objectsInside(const QList<SheetObjectShape> &shapes, const QRectF &rect);

// The rectangle around the selected objects; empty when none is on the sheet.
QRectF selectionBounds(const QList<SheetObjectShape> &shapes, const QSet<ObjectId> &ids);

// The point of the object 'id' that a drag lands on the grid: a part's own
// point, the point of a wire or a bus nearest to 'near' (millimetres), a
// label's or a mark's point, a drawing's first point. 'near' itself, in
// nanometres, when the sheet has no such object.
Point dragAnchor(const Sheet &sheet, const ObjectId &id, const QPointF &near);

// A text that a click chooses alone and a drag moves while its object
// stays: the designator or the value of a component, the text of a label,
// the net name of a power symbol or one place of the name of a bus, whose
// 'text' is not used. A null owner when there is none.
struct TextHit
{
    ObjectId owner;
    ComponentText text = ComponentText::Designator;
    // Which place of a bus's name (Bus::namesAt); 0 for the rest.
    int index = 0;
    // The other text of a component is taken with it (withBothTexts()): they
    // move together. 'text' is the one the click took.
    bool both = false;
};
inline bool operator==(const TextHit &a, const TextHit &b)
{
    return a.owner == b.owner && a.text == b.text && a.index == b.index && a.both == b.both;
}
// The text under 'point' (millimetres): the topmost whose rectangle holds
// the point, the texts of components first. No room is added around it, as
// the rectangle has room enough and a click on the symbol next to it must
// take the component. An empty value is found by its mark (see
// componentTextShown()), when 'library' shows one; an empty designator not
// at all. A value is found with the power 'power' shows after it.
TextHit textAt(const Sheet &sheet, const Library &library, const ComponentShown &power,
               const QPointF &point);
// True when 'sheet' has the text 'hit'.
bool hasText(const Sheet &sheet, const TextHit &hit);
// 'hit' with the other text of its component taken too; as it is for a text
// of anything else, or when the other is not shown (componentTextShown()).
TextHit withBothTexts(const Sheet &sheet, const Library &library, const ComponentShown &power,
                      const TextHit &hit);
// Where the text stands, which a drag lands on the grid, and the point of
// its object; the origin when 'sheet' has no such text.
Point textPoint(const Sheet &sheet, const TextHit &hit);
Point textOwnerPoint(const Sheet &sheet, const TextHit &hit);
// A rectangle surely holding the text, in millimetres; empty when 'sheet'
// has no such text.
QRectF textRect(const Sheet &sheet, const Library &library, const ComponentShown &power,
                const TextHit &hit);
// 'sheet' with the text 'hit', or both, moved by 'delta'; its object stays.
Sheet withTextMoved(const Sheet &sheet, const TextHit &hit, const Point &delta);
// 'sheet' with the bus 'bus' showing its name once more, standing at 'at';
// 'sheet' as it is without such a bus.
Sheet withBusNameAdded(const Sheet &sheet, const ObjectId &bus, const Point &at);
// True when 'hit' is a place of a bus's name that may go: the bus, or a
// bus joined to it (joinedBuses()), shows the name somewhere else too.
bool isBusNameRemovable(const Sheet &sheet, const TextHit &hit);
// 'sheet' without that place of the name; as it is when it may not go.
Sheet withoutBusName(const Sheet &sheet, const TextHit &hit);

// Free texts of the author's own on a sheet (SheetGraphic of
// GraphicKind::Text); the other drawings are left alone by these.

// The letter height of a text put on a sheet before another is chosen.
constexpr Coord DEFAULT_SHEET_TEXT_HEIGHT = 3810000;
// The letter heights the Text button's arrow offers: those of GOST 2.304
// (2.5 to 14 mm) taken to the inch grid.
constexpr Coord SHEET_TEXT_HEIGHTS[] = {2540000, 3810000, 5080000, 7620000, 10160000, 12700000};
// A new text 'text' of letter height 'height', read from its left end,
// which stands on 'at'.
SheetGraphic newSheetText(const Point &at, const QString &text, Coord height);
// The texts of 'sheet' among 'ids'.
QSet<ObjectId> sheetTextsOf(const Sheet &sheet, const QSet<ObjectId> &ids);
// The text 'id' saying 'text' without the spaces around it; 'sheet' as it
// is when that leaves nothing.
Sheet withSheetText(const Sheet &sheet, const ObjectId &id, const QString &text);
// The texts 'ids' of letter height 'height'.
Sheet withSheetTextsHeight(const Sheet &sheet, const QSet<ObjectId> &ids, Coord height);
// The texts 'ids' in a frame, or with none.
Sheet withSheetTextsFramed(const Sheet &sheet, const QSet<ObjectId> &ids, bool framed);
// The texts 'ids' with a leader, or with none. One given a leader points
// two pin steps left of and below where it begins, to be dragged from
// there to the point it is about; one that has one keeps it.
Sheet withSheetTextsLeader(const Sheet &sheet, const QSet<ObjectId> &ids, bool leader);
// The leader of the text 'id' pointing to 'to'.
Sheet withLeaderAt(const Sheet &sheet, const ObjectId &id, const Point &to);

// Notes with the value of components (SheetGraphic::valueOf): each a text
// of its own, for one component or more of its sheet that have one value;
// a component is in one note at most.

// The components among 'ids' of 'sheet' whose value a note may say: all but
// those that have none and need none (Part::noValue).
QSet<ObjectId> notableParts(const Sheet &sheet, const Library &library, const QSet<ObjectId> &ids);
// 'sheet' with the components 'ids' in new notes of letter height 'height',
// one for each value they have, in the order of their designators, the
// first standing on 'at' and the others under it; they leave the notes they
// were in.
Sheet withValueNotes(const Sheet &sheet, const QSet<ObjectId> &ids, const Point &at, Coord height);
// 'sheet' with the components 'ids' added to the note 'note', out of those
// they were in. They should have its value: any other does not stay in it.
Sheet withPartsNoted(const Sheet &sheet, const ObjectId &note, const QSet<ObjectId> &ids);
// 'sheet' with the components 'ids' in no note; a note left with none goes.
Sheet withoutPartsNoted(const Sheet &sheet, const QSet<ObjectId> &ids);
// 'sheet' with its notes as its components are now: a component gone leaves
// its note, and so does one whose value is no longer that of the note, but
// when all of them have got one new value, the note takes it; the text is
// made anew, '?' for an empty value, and a note with no component goes. The
// document keeps its sheets so after every step.
Sheet withValueNotesKept(const Sheet &sheet);

// Properties of components. Each returns 'sheet' with the components of
// 'ids' changed; the other objects stay as they are.

// The value set to 'value', without the spaces around it.
Sheet withComponentValue(const Sheet &sheet, const QSet<ObjectId> &ids, const QString &value);
// The net name of the power symbols 'ids' set to 'name', without the spaces
// around it; 'sheet' as it is when that leaves no name.
Sheet withPowerName(const Sheet &sheet, const QSet<ObjectId> &ids, const QString &name);
// The same for the text of the labels 'ids'.
Sheet withLabelText(const Sheet &sheet, const QSet<ObjectId> &ids, const QString &text);
// The same for the name of the buses 'ids' and of the buses joined to
// them (joinedBuses()).
Sheet withBusName(const Sheet &sheet, const QSet<ObjectId> &ids, const QString &name);
// The name a new bus gets: "BUS" and the lowest number no bus of the
// schematic has ("BUS1" first). Only a label joins a net, so the name is a
// caption and may be anything; it is given so that a bus always has one.
QString nextBusName(const Schematic &schematic);
// The text a label placed after one with 'text' is offered: the number at
// its end one more, as wide as it was at least ("D0" gives "D1", "A09"
// gives "A10"); 'text' itself when it ends in no number.
QString nextLabelText(const QString &text);
// The designator set to 'designator', without the spaces around it; an empty
// one leaves the designator as it was.
Sheet withComponentDesignator(const Sheet &sheet, const QSet<ObjectId> &ids,
                              const QString &designator);
Sheet withComponentFootprint(const Sheet &sheet, const QSet<ObjectId> &ids,
                             const QString &footprint);
Sheet withComponentOffBoard(const Sheet &sheet, const QSet<ObjectId> &ids, bool offBoard);
// The comment, without the spaces round it.
Sheet withComponentComment(const Sheet &sheet, const QSet<ObjectId> &ids, const QString &comment);
// With a line from their texts to the symbol (Component::lineToPart), or none.
Sheet withComponentLined(const Sheet &sheet, const QSet<ObjectId> &ids, bool lined);
// Rated power in milliwatts, 0 for none; only components of parts that
// have one (Part::powerMw) take it.
Sheet withComponentPower(const Sheet &sheet, const QSet<ObjectId> &ids, int powerMw,
                         const Library &library);
// 'sheet' with the components 'ids' made unit 'unit' of their parts.
Sheet withComponentUnit(const Sheet &sheet, const QSet<ObjectId> &ids, int unit);
// True when a component of the schematic other than 'except' and the
// other units of its part (withUnitSiblings()) has 'designator'.
bool isDesignatorTaken(const Schematic &schematic, const Library &library,
                       const QString &designator, const ObjectId &except);

// Locking (Component::locked, PowerSymbol::locked): the components and the
// power symbols may be locked; the transforms below leave those as they are.

// 'ids' without the locked objects of 'sheet': what a move, a turn, a
// delete or a cut takes.
QSet<ObjectId> movableIds(const Sheet &sheet, const QSet<ObjectId> &ids);
// True when 'ids' hold a component or a power symbol of 'sheet': something
// that may be locked.
bool hasLockable(const Sheet &sheet, const QSet<ObjectId> &ids);
// True when 'ids' hold something that may be locked and all such are.
bool areObjectsLocked(const Sheet &sheet, const QSet<ObjectId> &ids);
// The components and power symbols among 'ids' locked or unlocked.
Sheet withObjectsLocked(const Sheet &sheet, const QSet<ObjectId> &ids, bool locked);

// The selected objects moved by 'delta'.
Sheet movedObjects(const Sheet &sheet, const QSet<ObjectId> &ids, const Point &delta);
// The selected objects turned by 90 degrees clockwise on screen about
// 'center'. Turning four times gives the sheet back.
Sheet rotatedObjects(const Sheet &sheet, const QSet<ObjectId> &ids, const Point &center);
// The selected objects mirrored left to right about the vertical line
// through 'center', but for texts, which stay as they are. Mirroring twice
// gives the sheet back.
Sheet mirroredObjects(const Sheet &sheet, const QSet<ObjectId> &ids, const Point &center);
// The same top to bottom about the level line through 'center': mirrored
// and turned half round. Flipping twice gives the sheet back.
Sheet flippedObjects(const Sheet &sheet, const QSet<ObjectId> &ids, const Point &center);
// The sheet without the selected objects.
Sheet withoutObjects(const Sheet &sheet, const QSet<ObjectId> &ids);
// The no-connect marks on the pins of the components 'ids' of 'sheet' that
// no pin of another component shares: they go when those components go.
QSet<ObjectId> marksOnPinsOf(const Sheet &sheet, const QSet<ObjectId> &ids,
                             const Library &library);

// Segments of lines, wires and buses alike: segment 'index' runs from point
// 'index' to the next. The segment of the line 'points' nearest to 'point'
// (millimetres); -1 when the line has no segment.
int segmentAt(const QList<Point> &points, const QPointF &point);
int segmentAt(const Wire &wire, const QPointF &point);
// The points of the wire or the bus 'line' of 'sheet'; empty when there is none.
QList<Point> linePoints(const Sheet &sheet, const ObjectId &line);
// The sheet without the segment 'index' of the wire or the bus 'line': what
// is left on either side of it stays as two lines, the second with a new id
// (a bus keeps its name on both), and a side with no segment goes. The sheet
// as it is when it has no such segment.
Sheet withoutSegment(const Sheet &sheet, const ObjectId &line, int index);
// A piece of a sheet holding the segment 'index' of the wire or the bus
// 'line' as a line of its own, with the line's id; empty when there is no
// such segment.
Sheet segmentOf(const Sheet &sheet, const ObjectId &line, int index);

// Copying and pasting. A piece of a sheet is a Sheet that holds only some
// objects; its id, title and paper mean nothing.

// The selected objects of 'sheet', none of them locked: a piece to copy. A
// note with the value of components (SheetGraphic::valueOf) is of those of
// them in the piece, and left out when none is.
Sheet objectsOf(const Sheet &sheet, const QSet<ObjectId> &ids);
// The ids of every object of 'sheet'.
QSet<ObjectId> objectIds(const Sheet &sheet);
// 'piece' with a new id for every object, its notes of the same components.
Sheet withNewIds(const Sheet &piece);
// 'sheet' with the objects of 'piece' added after its own.
Sheet withObjectsAdded(const Sheet &sheet, const Sheet &piece);

// The type of the clipboard data that holds a piece, so that it goes from
// one running program to another.
extern const char SHEET_PIECE_MIME_TYPE[];
// 'piece' as clipboard data, with what of 'library' its components and
// power symbols are drawn with (withPartFrom(), withSymbolFrom()).
QByteArray sheetPieceToData(const Sheet &piece, const Library &library);
// The piece and the library 'data' holds; false, both left as they are,
// when it holds no piece that can be read.
bool sheetPieceFromData(const QByteArray &data, Sheet &piece, Library &library);
// 'piece' with its components numbered on after those of 'schematic' and
// after each other, by the prefix their part has in 'library', skipping
// the designators in 'alsoTaken' (those of the board's wire links); units
// sharing a designator keep sharing one, as in renumbered(). A component
// whose part 'library' lacks keeps its designator.
Sheet numberedOn(const Sheet &piece, const Schematic &schematic, const Library &library,
                 DesignatorStyle style, const QStringList &alsoTaken = {});

// The width of a column in which renumbered() goes down the sheet.
constexpr Coord RENUMBER_COLUMN = 12700000;
// 'design' with every component of its schematic numbered anew, as GOST
// 2.702 has it: sheet after sheet, on each by columns RENUMBER_COLUMN wide
// from left to right and down each column, every prefix from 1, skipping
// the designators of the board's wire links. The units of a part of several
// keep sharing one designator, but a unit met twice in a group starts
// another chip; a component whose part the library lacks
// keeps its own, which the others skip. The placements on the board take
// the designators of their components.
Design renumbered(const Design &design);

// Units of parts of several (Part::units). The units of one part that share
// a designator are one part on the board and in the bill of materials.

// The leader of every group of units of 'schematic', by the id of each of
// its components: the first of 'preferred' in the group, else its lowest
// unit, the first in the order of the sheets among equals. Components of
// parts of one unit, or of parts 'library' lacks, are not in it.
QHash<ObjectId, ObjectId> unitLeaders(const Schematic &schematic, const Library &library,
                                      const QSet<ObjectId> &preferred = {});
// The units of the part of component 'id' that no component of its group
// is, in their order; empty for a component of a part of one unit.
QList<int> missingUnits(const Schematic &schematic, const Library &library, const ObjectId &id);
// The units 'units' of the part of 'model' as components with new ids, its
// designator, value, footprint, rated power, comment and off-board flag,
// standing in a row rightwards, the first at the origin, each with the text
// places of its symbol, the origins on the pin grid and a pin step between
// the drawings at least.
Sheet unitsInARow(const Library &library, const Component &model, const QList<int> &units);
// 'ids' with the other units of the groups of those of them that are units.
QSet<ObjectId> withUnitSiblings(const Schematic &schematic, const Library &library,
                                const QSet<ObjectId> &ids);

// Placing parts.

// How the components of 'schematic' are shown in the designator style of
// 'project', the value of a part of several on its leader alone, and none
// at the components a note of their sheet says it for (ComponentShown).
ComponentShown componentShown(const Project &project, const Schematic &schematic,
                              const Library &library);
// The designator prefix of 'part' in 'style': R, VD, DD...
QString designatorPrefix(const Part &part, DesignatorStyle style);
// 'schematic' with its designators switched from style 'from' to 'to': one
// made of its part's prefix in 'from' and a number with whatever follows
// it ("VD3", "VD3a") gets the prefix in 'to' with the same rest. One that
// would repeat a designator kept, or one given before it in the order of
// designatorLess() (R1 and RV1 both become R1 in GOST), gets the first free
// number instead. The others stay: those of parts 'library' lacks, of parts
// whose prefix is the same in both styles, and those not made so.
Schematic withDesignatorStyle(const Schematic &schematic, const Library &library,
                              DesignatorStyle from, DesignatorStyle to);
// The first designator with 'prefix' no component of the schematic has,
// on any sheet, nor is in 'alsoTaken': R1, then R2, and a gap left by a
// deleted R3 is filled.
QString nextDesignator(const Schematic &schematic, const QString &prefix,
                       const QStringList &alsoTaken = {});
// A component of unit 'unit' of the part 'partName' of 'library', not
// placed yet: a new id, at the origin, with the text places of the unit's
// symbol, the part's value and 'footprint'. It stays off the board when the
// part has no footprints.
Component newComponent(const Library &library, const QString &partName,
                       const QString &footprint, int unit = 0);
// 'project' with the part, the symbols of its units and all its footprints
// taken from 'source' where 'project' lacks them, and so its mating part.
// What 'project' has stays as it is: the project does not change because
// the library did.
Library withPartFrom(const Library &project, const Library &source, const QString &partName);
// The same for the symbol 'symbolName' of a power symbol.
// How a part used on the schematic differs between the project library and
// another one: its own fields (any of Part), the drawing of its symbol, the
// places or numbers of its pins, the footprints it lists.
struct PartDifference
{
    // The part's name, or, for 'powerSymbol', the symbol's.
    QString part;
    // A power symbol: only its drawing can differ.
    bool powerSymbol = false;
    bool fields = false;
    bool drawing = false;
    bool pins = false;
    bool footprints = false;

    bool any() const { return fields || drawing || pins || footprints; }
};

// The parts the components of 'design' use, and the mating parts those
// name, that 'source' has otherwise than the project library, by name;
// then, the same way, the symbols its power symbols are drawn with. What
// 'source' lacks is left out.
QList<PartDifference> partDifferences(const Design &design, const Library &source);

// How the power symbol 'name' differs between 'project' and 'source';
// nothing when 'source' lacks it.
PartDifference powerSymbolDifference(const Library &project, const Library &source,
                                     const QString &name);

// How the power symbol 'name' placed from 'source' would differ from it:
// the project's own copy is what a placed one takes (withSymbolFrom()).
PartDifference placedPowerSymbolDifference(const Library &project, const Library &source,
                                           const QString &name);

// How the part 'name' differs between 'project' and 'source'; nothing when
// 'source' lacks it.
PartDifference partDifference(const Library &project, const Library &source, const QString &name);

// How the part 'name' placed from 'source' would differ from it: the
// project's own copies of it, its symbols and footprints are what a placed
// component takes (withPartFrom()).
PartDifference placedPartDifference(const Library &project, const Library &source,
                                    const QString &name);

// 'design' with the parts 'parts' taken from 'source' into its library with
// their symbols and footprints, which other parts sharing them get too, and
// a mating part they name that the library lacks (withPartFrom()). A
// component of such a part with no rated power gets the part's, and one
// whose footprint the part no longer lists gets its first. Wires stay where
// they are, also where pins have moved.
Design withPartsUpdated(const Design &design, const Library &source, const QStringList &parts);

// 'design' with the symbols 'symbols' of its power symbols taken from
// 'source' into its library; parts drawn with one of them get it too.
Design withPowerSymbolsUpdated(const Design &design, const Library &source,
                               const QStringList &symbols);

Library withSymbolFrom(const Library &project, const Library &source, const QString &symbolName);

} // namespace ppcb
