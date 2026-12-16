#pragma once

#include "document.h"
#include "erc.h"
#include "inplaceedit.h"
#include "lockflash.h"
#include "netlist.h"
#include "paint.h"
#include "sheetedit.h"
#include "wiring.h"

#include <QLineF>
#include <QObject>
#include <QPointF>
#include <QRectF>
#include <QSet>
#include <QTimer>

#include <functional>
#include <optional>

namespace ppcb {

class CanvasView;

// Editing of the sheet shown on the canvas: the selection, choosing with
// the mouse (a click, Ctrl and a click, a rectangle; a click on one of the
// objects chosen keeps it alone), dragging the
// selection along the grid with the wires on it following (Shift tears them
// off), turning and mirroring the selection with the wires on it following
// too, and deleting it. A click on a
// wire chooses the segment under it: a drag moves it, or one end of the
// wire when taken near it, unless that end is on a pin; Delete removes it. A double click chooses the
// whole wire, a run from node to node (withWiresAsRuns()),
// Shift and a click every wire joined to it, on a drawn line every line of
// its style joined to it, a drag moving them. A component's
// designator or value is chosen alone by a click and dragged alone, its
// component staying; a double click on the value edits it in place.
// Positions come in scene millimetres.
class SheetEditor : public QObject
{
    Q_OBJECT

public:
    SheetEditor(Document *document, CanvasView *canvas, QObject *parent = nullptr);

    // How a sheet is called on its tab and in a step's name: its title, or
    // "Sheet <number>" when it has none.
    static QString sheetName(const Sheet &sheet, int index);
    // The index of the sheet of 'sheets', other than 'except', called
    // 'name' (sheetName()), case ignored; -1 for none. No two sheets are
    // given one name, so that their tabs tell them apart.
    static int sheetCalled(const QList<Sheet> &sheets, const QString &name, int except);
    // That a sheet called 'name' is there already.
    static QString sheetNameTakenMessage(const QString &name);

    // What is done to a selection: the name of the menu item and of the step.
    enum class Action {
        Move,
        Rotate,
        Mirror,
        Flip,
        Delete,
        Place,
        Copy,
        Cut,
        Paste,
        Duplicate,
        Wire,
        Value,
        Designator,
        Footprint,
        OffBoard,
        OnBoard,
        Rename,
        Bus,
        AddName,
        Power,
        Comment,
        JoinWires,
        SeparateWires,
        Lock,
        Unlock,
        PlaceContacts,
        Unit,
        Line,
        LineStyle,
        LineWidth,
        Text,
        EditText,
        TextHeight,
        TextFrame,
        TextLeader,
        LineToPart,
        ValueNote,
        AddToNote,
        RemoveFromNote,
    };
    static QString actionName(Action action);
    // The name of a line style, as the menu of the line tool offers it.
    static QString lineStyleName(LineStyle style);

    // The sheet being edited, or -1 when the page shown is not a sheet.
    int sheet() const { return m_sheet; }
    // Drops the selection and any drag in progress.
    void setSheet(int sheet);

    const QSet<ObjectId> &selection() const { return m_selection; }
    // The locked objects shown red for a moment after they were kept from
    // moving.
    const QSet<ObjectId> &lockFlashed() const { return m_lockFlash.ids(); }
    // The segment of a wire chosen alone, in millimetres; a null line when
    // none is, or while it is dragged.
    QLineF chosenSegment() const;
    // The wires chosen, as their ids and points: the whole wires chosen, or
    // the piece of a wire chosen alone; none for a bus.
    QList<QPair<ObjectId, QList<Point>>> chosenWireLines() const;
    // While a text of a component or a label is dragged: from its object's
    // point to the text's; a null line otherwise.
    QLineF textGuide() const;
    // The rectangle of the text chosen alone, in millimetres, or of both
    // texts of a component taken together; none when none is, or while they
    // are dragged.
    QList<QRectF> chosenTextRects() const;
    // Keeps only the ids of objects on the sheet.
    void setSelection(const QSet<ObjectId> &ids);

    // What the canvas shows instead of the sheet while dragging or placing;
    // null when neither is going on.
    const Sheet *preview() const
    {
        return m_dragging || m_placing || isDrawingWire() ? &m_preview : nullptr;
    }
    // The library to draw the preview with: the project's, with the parts
    // being placed; null when nothing is placed.
    const Library *previewLibrary() const { return m_placing ? &m_placeLibrary : nullptr; }

    // Placing: the part 'part' of 'source' with 'footprint' follows the
    // cursor, all its units in a row (unitsInARow()) for a part of several;
    // every click places one more, numbered on, until cancel().
    // R and X turn and mirror the one that follows. Does nothing when no
    // sheet is edited or 'source' lacks the part.
    void startPlacing(const Library &source, const QString &part, const QString &footprint);
    // The same for a power symbol drawn with the power symbol 'symbol' of
    // 'source', named with its net name. Does nothing when 'source' lacks
    // such a power symbol.
    void startPlacingPower(const Library &source, const QString &symbol);
    // Placing labels: one follows the cursor, a click opens a line over it
    // for its text, offered as the last text numbered on ("D0", then "D1").
    // Enter or a click elsewhere puts it down with that text as one step and
    // the next one follows; Esc in the line drops that one only.
    void startPlacingLabel();
    // Placing no-connect marks: one follows the cursor, red while it is on
    // no pin of a part; a click puts it down only on such a pin, and on one
    // that has none yet.
    void startPlacingNoConnect();
    void stopPlacing();
    // Placing, pasting or duplicating: something follows the cursor.
    bool isPlacing() const { return m_placing; }
    // Where the cursor is, on the grid: what is placed follows it.
    void hover(const Point &at);

    // The selection, about the origin, goes to the system clipboard with
    // what of the project library it is drawn with (sheetPieceToData()), so
    // that it is pasted in another window or another running program.
    void copySelection();
    // Copies the selection, then deletes it as one step.
    void cutSelection();
    // A copy of the clipboard, or of the selection, follows the cursor like
    // a part being placed, with new ids and components numbered on; a
    // click puts it down once and chooses it.
    void paste();
    void duplicateSelection();

    // Drawing wires, until cancel() with no wire begun: a click begins a
    // wire and every next one sets a corner; the wire follows the cursor
    // with one corner. A click on a pin or a wire, or a second click on the
    // same point, ends it, and so does a click on a bus. A wire enters a bus
    // it ends or begins on at 45 degrees over its grid step there (see
    // withBusEntries()); cancel() drops the wire begun.
    void startWiring();
    // Drawing buses the same way, until cancel(): a second click on the
    // same point ends one, and it is put down as one step, named with
    // nextBusName(); a double click on the name renames it.
    void startDrawingBus();
    // Drawing lines, which connect nothing, until cancel(): a click begins
    // one, every next click ends it, as one step, and begins the next from
    // there; a second click on the same point stops there, and cancel()
    // drops the line begun. They are drawn in nextLineStyle(), as thick as
    // nextLineWidth().
    void startDrawingLines();
    // Putting texts down, until cancel(): a click opens a line there for
    // the text, of nextTextHeight(); Enter or a click elsewhere puts it
    // down as one step, its left end on the grid point clicked; Esc in the
    // line drops it.
    void startPlacingTexts();
    bool isWiring() const { return m_wiring; }
    // What the mouse does now, as the strip of tools shows it: choosing, or
    // drawing wires, buses or lines, or placing labels, power symbols,
    // no-connect marks or texts; Other for placing parts or what is pasted.
    enum class Tool { Select, Wire, Bus, Line, Label, Power, NoConnect, Text, Other };
    Tool tool() const;
    // Back to choosing: what is placed or drawn, a wire begun or a text
    // being typed for a label put down, is dropped.
    void chooseSelectTool();
    // The corner of the wire that follows the cursor: the other way round,
    // and slanted at 45 degrees or square.
    void swapWireCorner();
    void toggleWireSlant();
    // The mouse over the sheet with no button held: the net of a wire, of
    // the line of a pin, of a label or of a power symbol under 'at' is lit
    // and its name shown beside the cursor, once the mouse has stayed on
    // that net for a while. None is while placing, drawing wires or with a
    // button held.
    void hoverNet(const QPointF &at);
    // The mouse left the sheet: no net is lit, and none waits to be.
    void clearHoveredNet();
    // The nets of the schematic, built again after a change of the design.
    const QList<Net> &nets() const;
    // What the rules check found in the schematic when it last ran
    // (findProblems()); none after a project is opened.
    const QList<ErcProblem> &problems() const { return m_problems; }
    // Runs the rules check of the schematic (checkSchematic()).
    void findProblems();
    // The net chosen in the table of nets, by name: lit whatever sheet is
    // shown; empty for none.
    QString chosenNet() const { return m_chosenNet; }
    void setChosenNet(const QString &name);
    // The net lit: the one under the mouse, else the one chosen; null when
    // none is.
    const Net *litNet() const;
    // The rectangle being drawn to choose with; empty when there is none.
    QRectF rubberBand() const { return m_rubberBanding ? m_rubberBand : QRectF(); }
    // Where the drag under way would join two nets, marked so that it is
    // not done by mistake; none when nothing is dragged.
    QList<Point> joinMarks() const;

    // The left mouse button. 'adding' is Ctrl held: the selection grows or
    // shrinks instead of being replaced. 'net' is Shift held: a wire taken
    // chooses every wire joined to it, a drawn line every line of its style
    // joined to it. 'detached' is Shift held while
    // dragging: what is dragged leaves the wires on it where they are.
    void press(const QPointF &at, bool adding, bool net = false);
    void move(const QPointF &at, bool detached);
    void release(const QPointF &at, bool detached);
    // A second click in a row: the press it also is, and a component under
    // the cursor is opened (see componentOpened), or its value edited in
    // place when that is under it; the net name of a power symbol, the text
    // of a label or the name of a bus under it is edited in place; a wire or
    // a bus under it is chosen whole. Not while placing.
    void doubleClick(const QPointF &at, bool adding);
    // A short right click at 'at', before the menu opens: what is under it is
    // chosen as a click chooses it, unless it is chosen already (whole, or
    // the segment or the text chosen alone there); nothing under it leaves
    // the selection as it is. Returns what under it has a text edited in
    // place (a component's value it shows, a power symbol's net name, a
    // label's text, a bus's name), or a null id. Not while placing.
    ObjectId chooseForMenu(const QPointF &at);
    // Something is chosen: objects, or a segment or a text alone.
    bool hasChosen() const { return !m_selection.isEmpty() || hasSegment() || hasText(); }
    // Something chosen may be locked: a component or a power symbol.
    bool canLockChosen() const;
    // Everything chosen that may be locked is (the lock button is pressed);
    // locking or unlocking it is one step. Locked, it is not moved, turned,
    // mirrored, deleted or cut; its texts still move, and it is copied.
    bool chosenLocked() const;
    void setChosenLocked(bool locked);
    // The text of 'id' edited in place, as a double click does.
    void editInPlace(const ObjectId &id) { editText(id); }
    // True when 'id' is a bus of the sheet shown.
    bool isBus(const ObjectId &id) const;
    // The bus 'bus' shows its name once more, at the grid point nearest to
    // 'at' (millimetres), as one step.
    void addBusName(const ObjectId &bus, const QPointF &at);
    // The name of the menu item that edits the text of 'id' in place; empty
    // when the sheet edited has no such object.
    QString editInPlaceName(const ObjectId &id) const;
    // Wires crossing at the grid point nearest to 'at' (millimetres) can be
    // joined there with a dot, or a dot there taken away leaving them
    // crossing (canJoinWiresAt(), canSeparateWiresAt() of the wiring).
    bool canJoinWiresAt(const QPointF &at) const;
    bool canSeparateWiresAt(const QPointF &at) const;
    // Joins or separates them as one step.
    void joinWiresAt(const QPointF &at);
    void separateWiresAt(const QPointF &at);
    // Esc: placing ends, or a drag is called off, or the selection and the
    // net chosen in the table of nets are dropped.
    void cancel();

    // The chosen components of the sheet edited, in the order of the sheet;
    // the component of the text chosen alone.
    QList<Component> chosenComponents() const;
    // Properties of the components 'ids' of the sheet edited, each change one
    // step; nothing happens when it changes nothing (see sheetedit.h).
    void setComponentValue(const QSet<ObjectId> &ids, const QString &value);
    void setComponentDesignator(const ObjectId &id, const QString &designator);
    void setComponentFootprint(const QSet<ObjectId> &ids, const QString &footprint);
    void setComponentOffBoard(const QSet<ObjectId> &ids, bool offBoard);
    void setComponentsLocked(const QSet<ObjectId> &ids, bool locked);
    void setComponentPower(const QSet<ObjectId> &ids, int powerMw);
    // Their line from the texts to the symbol (withComponentLined()).
    void setComponentsLined(const QSet<ObjectId> &ids, bool lined);
    // What the menu of the parts chosen offers for notes with their value
    // (SheetGraphic::valueOf).
    struct NoteChoices
    {
        // The parts chosen a note may have, the other units of theirs on the
        // sheet with them.
        QSet<ObjectId> parts;
        // The one note chosen beside them; null when there is none, or more.
        ObjectId note;
        // All the parts have the value of that note.
        bool fits = false;
        // One of them is not in that note; one is in some note.
        bool outside = false;
        bool noted = false;
    };
    NoteChoices noteChoices() const;
    // The parts put in new notes under them, one for each value, the notes
    // chosen then; added to the note chosen; or taken out of their notes.
    // One step each.
    void makeValueNotes();
    void addToValueNote();
    void removeFromValueNotes();
    // Component 'id' made unit 'unit' of its part, where it stands.
    void setComponentUnit(const ObjectId &id, int unit);
    // The units of the part of component 'id' that no component of its
    // designator is follow the cursor in a row, with its designator, value
    // and footprint; a click places them.
    void placeMissingUnits(const ObjectId &id);
    // Wire pads put on the nets the off-board components among 'only', all
    // when it is empty, take to the board (withContactsPlaced()), the part
    // taken from 'source' when the project lacks it; one step, the contacts
    // of the sheet shown chosen. The status bar tells how many.
    void placeContacts(const Library &source, const QSet<ObjectId> &only = {});
    void setComponentComment(const QSet<ObjectId> &ids, const QString &comment);
    // The net name of the power symbols 'ids', as one step; nothing happens
    // when it changes nothing or 'name' is blank.
    void setPowerName(const QSet<ObjectId> &ids, const QString &name);
    // The same for the text of the labels 'ids'.
    void setLabelText(const QSet<ObjectId> &ids, const QString &text);
    // The same for the name of the buses 'ids'; a blank name gives them
    // nextBusName().
    void setBusName(const QSet<ObjectId> &ids, const QString &name);

    // The drawings chosen on the sheet edited, other than texts, in the
    // order of the sheet.
    QList<SheetGraphic> chosenDrawings() const;
    // The style and the width the next line is drawn with.
    LineStyle nextLineStyle() const { return m_nextLineStyle; }
    Coord nextLineWidth() const { return m_nextLineWidth; }
    // The drawings chosen, other than texts, get 'style' or 'width', as one
    // step, and the next lines are drawn with it.
    void setLineStyle(LineStyle style);
    void setLineWidth(Coord width);
    // The texts chosen on the sheet edited, in the order of the sheet.
    QList<SheetGraphic> chosenSheetTexts() const;
    // Texts are chosen and nothing else: a mirror has nothing to do.
    bool onlyTextsChosen() const;
    // The letter height the next text is put down with.
    Coord nextTextHeight() const { return m_nextTextHeight; }
    // The texts chosen get letter height 'height', as one step, and the
    // next texts are put down with it.
    void setTextHeight(Coord height);
    // The texts chosen get a frame, or a leader (withSheetTextsLeader()),
    // or lose it, as one step.
    void setTextsFramed(bool framed);
    void setTextsLeader(bool leader);

    void selectAll();
    void rotateSelection();
    void mirrorSelection();
    // Mirrors top to bottom (flippedObjects()).
    void flipSelection();
    void deleteSelection();

signals:
    // The selection, the preview or the rubber band changed: redraw.
    void changed();
    // Why something could not be done, for the status bar.
    void message(const QString &text);
    // A component was double-clicked: its part and its footprint.
    void componentOpened(const QString &part, const QString &footprint);
    // The design changed: nets() are made anew when next asked for.
    void netsChanged();
    // problems() changed.
    void problemsChanged();

private:
    // Opens a line on the canvas over the value of the component 'id', over
    // the net name of the power symbol 'id' or over the text of the label
    // 'id', the one being placed among them: Enter or leaving it sets the
    // text as one step, or puts that label down, Esc drops it.
    void editText(const ObjectId &id);
    // Lights the net 'net' of 'm_nets', or none for -1; hides the name
    // beside the cursor when none is.
    void setHoveredNet(int net);
    // Shows the name of 'net' beside the cursor.
    void showNetTip(const Net &net);
    // What the line held when it was closed keeping it: set as the text of
    // its owner.
    void textEdited(const QString &value);
    // Puts the label being placed down with 'text', as one step, and offers
    // the next one; nothing happens when 'text' is blank.
    void placeLabel(const QString &text);
    // Puts a new text 'text' down where the line for it was opened, as one
    // step; nothing happens when 'text' is blank.
    void placeText(const QString &text);
    const Sheet *currentSheet() const;
    // True when a segment of a wire is chosen alone: no whole object is,
    // and the sheet has the segment.
    bool hasSegment() const;
    void dropSegment() { m_segmentLine = ObjectId(); }
    // True when a text of a component or a label is chosen alone: no whole
    // object is, and the sheet has the text.
    bool hasText() const;
    // Drops the segment and the text chosen alone.
    void dropPieces()
    {
        dropSegment();
        m_chosenText = TextHit();
    }
    // What a step is named by: the chosen objects, or the segment's wire.
    QSet<ObjectId> chosenIds() const;
    QList<SheetObjectShape> shapes() const;
    // How the project shows rated powers (componentShown()).
    ComponentShown shownComponents() const;
    // The drag takes the selection whole, not a wire's end, a segment or a
    // component's text alone: only then does it turn and mirror on the way.
    bool dragsWhole() const;
    // The grid point the selection on 'sheet' is turned and mirrored about:
    // a single component's or power symbol's own point, a single text's
    // anchor, else the middle of the selection.
    Point selectionCenter(const Sheet &sheet) const;
    // What moving, turning or mirroring the selection on 'sheet' takes: the
    // selection that may move (movingIds()) and the contacts on the pins of
    // the off-board parts in it (contactsOnPinsOf()).
    QSet<ObjectId> carriedIds(const Sheet &sheet) const;
    // The selected objects of 'sheet', placed about the point they are
    // turned about, which comes to lie at the origin.
    Sheet selectionPiece(const Sheet &sheet) const;
    // Makes 'piece', placed about the origin, follow the cursor; the parts
    // of its components come from 'source'. 'again': every click places
    // one more, else the first ends placing.
    void startFloating(const Sheet &piece, const Library &source, Action action, bool again);
    // Turns or mirrors what is dragged, on the way, without a step of its own:
    // the drop makes one step of it all.
    void transformDragged(Sheet (*transform)(const Sheet &, const QSet<ObjectId> &, const Point &));
    // 'transform' done to what is placed, dragged or chosen, as a step
    // named 'action' for the selection, the wires on it following.
    void transformSelection(Action action,
                            Sheet (*transform)(const Sheet &, const QSet<ObjectId> &, const Point &));
    // Builds the preview of the drag: the base moved, with the wires on it
    // following unless torn off.
    void updateDrag();
    // Builds the preview of what follows the cursor, numbered on.
    void updateFloating();
    void placeFloating();
    bool isDrawingWire() const { return m_wiring && !m_wirePoints.isEmpty(); }
    // What is drawn from click to click.
    enum class Lines { Wires, Buses, Drawing };
    void beginLines(Lines lines);
    void wireClick(const Point &at);
    // A click while drawing lines (see startDrawingLines()).
    void lineClick(const Point &at);
    // 'edit' done to the drawings chosen, other than texts, as one step
    // named 'action'; nothing happens when it changes none.
    void editChosenDrawings(Action action, const std::function<void(SheetGraphic &)> &edit);
    // Puts the wire or the bus begun on the sheet as one step, when it has
    // a length.
    void finishWire();
    // Builds the preview of the wire begun, up to the cursor.
    void updateWire();
    // The document changed under what follows the cursor: build it again.
    void refreshPreview();
    // Deletes the selection as one step named 'action'.
    void removeSelection(Action action);
    // Makes 'edited' the sheet as one step of the history named 'action'.
    void apply(const QString &action, const Sheet &edited);
    // Says in the status bar that what is chosen is locked when all of it
    // that may be is, and nothing else would move; true then. The locked
    // ones chosen are shown red for a moment either way (flashLocked()).
    // 'moving': for a move, turn or mirror, where an off-board part a
    // locked contact holds (heldByLockedContacts()) counts as locked.
    bool refuseLocked(const Sheet &sheet, bool moving = false);
    // The locked objects chosen, which a move, a turn or a delete leaves,
    // shown red for a moment.
    void flashLocked(const Sheet &sheet, bool moving = false);
    // The ones chosen that a move takes: not locked, nor held by a locked
    // contact.
    QSet<ObjectId> movingIds(const Sheet &sheet) const;
    // Tells that an edit was not done: the wires could not follow it
    // without changing which pins are joined (see wiring.h).
    void tellWiresRefused();
    // Where 'after', the sheet shown edited, joins nets of the schematic
    // that were apart (netsJoined()).
    QList<NetsJoined> joinsMade(const Sheet &after) const;
    // What to tell of 'joins', made on the sheet shown as it is: the nets
    // joined, by name, and where; empty for none. Read before the edit is
    // applied, while the nets are still apart.
    QString joinsText(const QList<NetsJoined> &joins) const;
    // The preview of the drag under way (updateDrag()).
    void previewDrag();
    // The same for a change of the components or power symbols 'ids', named
    // after them as they were.
    void applyToComponents(Action action, const QSet<ObjectId> &ids, const Sheet &edited);
    // 'edit' (a with...() of a sheet and ids) done to the components 'ids'
    // and to the other units of their parts (withUnitSiblings()), on every
    // sheet, as one step named after 'ids' as they were.
    void applyToUnits(Action action, const QSet<ObjectId> &ids,
                      const std::function<Sheet(const Sheet &, const QSet<ObjectId> &)> &edit);
    // "Move R1, C2 (Sheet 1)": the step's name in the Edit menu, for the
    // objects 'ids' of 'objects', on the sheet edited.
    QString stepName(const QString &action, const Sheet &objects,
                     const QSet<ObjectId> &ids) const;
    QString stepName(const QString &action) const;

    Document *m_document;
    CanvasView *m_canvas;
    LockFlash m_lockFlash;
    int m_sheet = -1;
    QSet<ObjectId> m_selection;
    // The segment chosen by a click on a wire or a bus: its line, its
    // index and where it was clicked. It counts only while 'm_selection' is
    // empty (hasSegment()).
    ObjectId m_segmentLine;
    int m_segmentIndex = -1;
    QPointF m_segmentAt;
    // The piece of that segment the click chose, cut short at pins and
    // joints inside it (wirePieceAt()), on 'sheet'.
    WirePiece chosenPiece(const Sheet &sheet) const;
    // The index of that piece on the sheet a segment drag starts from.
    int m_dragSegment = -1;

    // The press that may start a drag or a rectangle.
    bool m_pressed = false;
    QPointF m_pressAt;
    bool m_pressAdding = false;
    // The press was on a selected object: moving the mouse drags.
    bool m_pressOnSelection = false;
    // The press took an object that was chosen already: a release that did
    // not drag keeps it chosen alone. Set by every press.
    ObjectId m_narrowTo;
    // The point of what the press took that a drag lands on the grid.
    Point m_dragAnchor;

    bool m_dragging = false;
    // The press took a wire near one of its ends that is on no pin, or a bus
    // near one of its ends, which a drag moves alone: the line, and its last
    // end or its first. Set by every press.
    ObjectId m_endLine;
    bool m_endIsLast = false;
    // The press took a joint of a wire (jointWire()), which a drag slides
    // along the wire through it. Set by every press.
    std::optional<Point> m_joint;
    // The press took the end of the leader of this text, which a drag moves
    // alone. Set by every press.
    ObjectId m_leaderText;
    // The text chosen alone by a click on it, which a drag moves: of a
    // component or of a label. It counts only while 'm_selection' is empty
    // (hasText()).
    TextHit m_chosenText;
    // The press took one of both texts chosen together: a release that did
    // not drag keeps it chosen alone. Set by every press.
    bool m_narrowText = false;
    // The sheet the drag started from, and the same with what was turned
    // on the way.
    Sheet m_dragStart;
    Sheet m_dragBase;
    bool m_dragDetached = false;
    Sheet m_preview;
    Point m_dragDelta;
    // The preview is the sheet as it was: the wires could not follow.
    bool m_dragRefused = false;
    // What a refused drag would have made, when known: where it would join
    // nets (joinsMade()).
    std::optional<Sheet> m_refusedTry;
    // Where the preview joins nets that were apart (joinsMade()).
    QList<NetsJoined> m_dragJoins;

    bool m_rubberBanding = false;
    QRectF m_rubberBand;

    // Placing: what follows the cursor, about the origin; where its parts
    // come from; where the cursor is; and what is done.
    bool m_placing = false;
    Sheet m_floating;
    Library m_floatSource;
    Point m_floatAt;
    Action m_floatAction = Action::Place;
    bool m_floatAgain = false;
    // The designator the units placed keep, while the missing units of a
    // part follow the cursor; empty: they are numbered on.
    QString m_keptDesignator;
    // The project's library with the parts placed, and what a click puts
    // down: the floating objects where the cursor is, numbered on.
    Library m_placeLibrary;
    Sheet m_placed;

    // Drawing wires: the points set so far (none before the first click),
    // where the cursor is, and the shape of the corner that follows it.
    bool m_wiring = false;
    QList<Point> m_wirePoints;
    Point m_wireCursor;
    bool m_wireSwapped = false;
    bool m_wireSlanted = false;
    // What is drawn: wires, buses or lines; for lines 'm_wirePoints' holds
    // the start of the line begun, if any.
    Lines m_lines = Lines::Wires;
    LineStyle m_nextLineStyle = LineStyle::Solid;
    Coord m_nextLineWidth = SHEET_WIRE_WIDTH;

    // The text being edited in place: the line, and the component, power
    // symbol or label it belongs to.
    InPlaceEdit m_textEdit;
    ObjectId m_textOwner;
    // Placing labels: a click asks for the text (see startPlacingLabel()).
    bool m_askLabelText = false;
    // Putting texts down (see startPlacingTexts()): where the text whose
    // line is open goes, and the letter height of the next one. A line
    // opened with a null 'm_textOwner' is for a new text.
    bool m_placingText = false;
    Point m_newTextAt;
    Coord m_nextTextHeight = DEFAULT_SHEET_TEXT_HEIGHT;
    // Placing no-connect marks: a click puts one down only on a free pin of
    // a part (see startPlacingNoConnect()).
    bool m_onPartPin = false;
    // The text the next label is offered.
    QString m_nextLabelText;

    // The nets of the schematic, built when first asked for after a change
    // of the design (see nets()).
    mutable QList<Net> m_nets;
    mutable bool m_netsBuilt = false;
    QList<ErcProblem> m_problems;
    // The net chosen in the table of nets (see chosenNet()).
    QString m_chosenNet;
    // The net lit under the mouse: an index in 'm_nets', or -1.
    int m_hoveredNet = -1;
    // The net under the mouse waiting to be lit: an index in 'm_nets', or
    // -1; the timer lights it.
    int m_pendingNet = -1;
    QTimer m_hoverTimer;
};

} // namespace ppcb
