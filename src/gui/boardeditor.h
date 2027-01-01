#pragma once

#include "alerts.h"

#include "board.h"
#include "boardedit.h"
#include "drc.h"
#include "document.h"
#include "inplaceedit.h"
#include "lockflash.h"
#include "trackedit.h"

#include <QElapsedTimer>
#include <QHash>
#include <QLineF>
#include <QObject>
#include <QPolygonF>
#include <QRectF>
#include <QTimer>

#include <optional>

namespace ppcb {

class CanvasView;

// Editing of the board shown on the canvas: its outline (see outline.h)
// and its placements (see boardedit.h). Choosing: a corner of the outline is
// dragged along the grid, and so is a side, the sides beside it stretching
// after it; a double click on a corner types its radius in place. A click
// on a placement chooses it, with Ctrl adds it to what is chosen or takes
// it away, and a drag moves what is chosen along the grid; a frame drawn
// on the empty board chooses the placements wholly inside it. A click on a
// placement's designator or value chooses that text alone, and a drag
// moves it away from the placement. Mounting holes are chosen and dragged
// as placements are, and with them; Delete takes them off and moves the
// placements off the board, as they come from the schematic. Texts of the
// board's own (boardTextAt()) are put from the menu of the empty board,
// typed in place, and chosen, dragged, turned (R), flipped (F) and deleted
// as placements are; a double click types one again. Placing
// holes: every click puts one on the grid. Laying tracks: a click on a pad
// or a track starts one on the side chosen, every click after it lays a
// straight piece and one at 45 degrees up to it (Shift: one piece at any
// angle), as one step, and a click on copper ends it; V puts a via and goes
// on on the other side. Drawing the outline: every click sets a corner on
// the grid; a click on the first corner closes it. Copper areas (Zone) are
// drawn the same way, and their corners and sides dragged as the
// outline's; a click on a side chooses one. Cutting
// out: a rectangle drawn across the edge is taken off the board. Each
// change is one step. Positions come in scene millimetres.
class BoardEditor : public QObject
{
    Q_OBJECT

public:
    BoardEditor(Document *document, CanvasView *canvas, QObject *parent = nullptr);

    // What is done to the board: the name of the menu item and of the step.
    enum class Action {
        DrawOutline,
        CutOut,
        RectangleBoard,
        MoveCorner,
        MoveSide,
        MoveOutline,
        RoundCorner,
        DeleteCorner,
        LockOutline,
        UnlockOutline,
        MoveParts,
        RotateParts,
        FlipParts,
        MirrorBodies,
        MovePartText,
        MoveLinkText,
        MoveLinks,
        LockParts,
        UnlockParts,
        ShowValue,
        HideValue,
        LabelOnSilkscreen,
        ShowLabel,
        ContactLabelsOnSilkscreen,
        LineToPart,
        BodyColor,
        PlaceHole,
        MoveHoles,
        DeleteHoles,
        MovePartsOff,
        HoleDiameter,
        PlatedHoles,
        CopperRing,
        LockHoles,
        UnlockHoles,
        LockZones,
        UnlockZones,
        PadSides,
        PadNet,
        LayTrack,
        ViaAndOtherSide,
        OtherSide,
        LayWireLink,
        DeleteTracks,
        DeleteAllTracks,
        DeleteTrackStubs,
        TrackWidth,
        Autoplace,
        Autoroute,
        MoveTrack,
        MoveVia,
        SpreadTracks,
        AddBend,
        ReplaceLinks,
        TrackSide,
        PlaceText,
        EditText,
        MoveTexts,
        RotateTexts,
        FlipTexts,
        DeleteTexts,
        TextHeight,
        TextSide,
        Paste,
        Duplicate,
        DrawZone,
        MoveZoneCorner,
        MoveZoneSide,
        MoveZones,
        DeleteZones,
        ZoneNet,
        ZoneSide,
        DrawKeepOut,
        KeepOutSides,
        DrawSlot,
    };
    static QString actionName(Action action);
    // An outline drawn or changed would cross itself.
    static QString outlineCrossesMessage();
    // Asks for a hole's diameter in millimetres, after a wrong one.
    static QString diameterHint();
    // "Top layer", "Bottom layer".
    static QString sideName(BoardSide side);
    // "Tracks" and "Vias" before a count of them, as in "Vias: 3".
    static QString tracksCountName();
    static QString viasCountName();

    // While the board is shown. Leaving it drops what is being drawn or
    // dragged and goes back to choosing.
    bool isActive() const { return m_active; }
    void setActive(bool active);

    // What the mouse does now.
    // Paste: a copy follows the cursor (copyChosen(), paste()).
    enum class Tool { Select, Outline, Zone, KeepOut, Slot, CutOut, Hole, Track, Paste, Measure };
    Tool tool() const { return m_tool; }
    void chooseSelectTool();
    // Drawing a new outline, which takes the place of the old one once
    // closed.
    void startDrawingOutline();
    // Drawing a cut-out corner by corner, as the outline is; closing it
    // takes what it holds off the board.
    void startCuttingOut();
    // Drawing a new copper area on the side chosen (trackSide()). Closing
    // it asks for its net (zoneNetWanted()); closeZone() then adds it,
    // chosen. Until then its corners stay drawn.
    void startDrawingZone();
    void closeZone(const QString &net);
    // Drawing a new keep-out area, on both sides; closing it adds it,
    // chosen.
    void startDrawingKeepOut();
    // Drawing a new slot through the board; closing it adds it, chosen.
    void startDrawingSlot();
    // The outline or the copper area being drawn closed from its last
    // corner to its first, as a click on the first does: by a double click
    // or a short right click. False, and nothing done, while it has fewer
    // than three corners or none is drawn.
    bool closeOutline();
    // Placing holes of the diameter holeDrill().
    void startPlacingHoles();
    // The diameter of the holes placed: the one chosen last, DEFAULT_HOLE_DRILL
    // at first. Choosing one starts placing them.
    Coord holeDrill() const { return m_holeDrill; }
    void setHoleDrill(Coord drill);
    // Laying tracks on the side chosen (trackSide()).
    void startLayingTracks();
    // The side tracks are laid on, and shown brighter than the other: the
    // board's only side of copper, or the one chosen.
    BoardSide trackSide() const;
    // V: while a track is laid, it goes to the cursor, a via is put there
    // and the track goes on on the other side. Nothing without a track or
    // on a board with copper on one side.
    void viaAndOtherSide();
    // S: the other side is chosen, never with a via. A track being laid
    // goes on there from its last point when the copper at that point is on
    // both sides (a pad with a hole, a via); else the side stays. Nothing on
    // a board with copper on one side.
    void switchSide();
    // J: while a track is laid, it goes to the cursor and a wire link
    // starts there; the next click puts its other end, bare when its shape
    // lets it be (bareLinkShape()), else insulated, and the track goes on
    // from there, or ends on copper of its net. Esc gives the link up.
    void wireLinkAndOn();
    // Chooses 'side', as S does when it is the other one.
    void setTrackSide(BoardSide side);
    // M: a click starts a measurement, the next ends it, the one after
    // starts a new one; each end on the nearest point of the board within
    // reach (measurePointNear()), else on the grid, with Shift where the
    // mouse is. Esc drops the measurement, then the tool.
    void startMeasuring();
    // The measurement in millimetres, its far end following the mouse
    // until clicked; nothing when none is under way.
    std::optional<QLineF> measurement() const;
    // While the silkscreen is hidden, parts and their texts are not chosen;
    // hiding it drops them from what is chosen.
    void setSilkscreenShown(bool shown);
    // While the tracks and the vias are hidden, they are not chosen and the
    // mouse resting on them lights nothing; hiding them drops them from what
    // is chosen and ends laying tracks.
    bool tracksShown() const { return m_tracksShown; }
    void setTracksShown(bool shown);
    // The wires of the wire links and their designators shown, whether the
    // silkscreen is or not; hidden, their designators are not chosen.
    bool linkWiresShown() const { return m_linkWiresShown; }
    void setLinkWiresShown(bool shown);
    // The labels of wire pads and connector contacts that are on the screen
    // only (paintPadLabelsOffSilkscreen()) shown; hidden, they are not
    // chosen. Those on the silkscreen stay.
    bool padLabelsShown() const { return m_padLabelsShown; }
    void setPadLabelsShown(bool shown);
    // Space: the piece at 45 degrees goes first or last.
    void swapTrackCorner();
    // Drawing the outline or a cut-out, placing holes, laying tracks or
    // measuring is going on: a short right click ends it, as Esc does.
    bool isDrawing() const
    {
        return !m_outlinePoints.isEmpty()
               || (m_active
                   && (m_tool == Tool::Hole || m_tool == Tool::Track || m_tool == Tool::Paste
                       || m_tool == Tool::Measure || m_tool == Tool::CutOut));
    }
    // The pieces of the track being laid, from its last point to the
    // cursor; empty when none is.
    QList<Track> trackPreview() const;
    // The wire link begun by J, from its start to the cursor; none while
    // none is begun.
    std::optional<WireLink> linkPreview() const;
    // Where the next hole goes, as it would stand; nothing while not placing.
    std::optional<MountingHole> holeToPlace() const;
    // The outline becomes a rectangle 'width' by 'height' with its top left
    // corner at the origin, as one step; choosing comes back.
    void makeRectangleBoard(Coord width, Coord height);
    // The outline's size; empty for a board without one.
    QRectF outlineBounds() const;
    // The outline may not be changed or moved (Board::outlineLocked).
    bool isOutlineLocked() const { return m_document->design().board.outlineLocked; }
    // The locked parts and holes, and the outline, shown red for a moment
    // after they were kept from moving (see LockFlash).
    const LockFlash &lockFlash() const { return m_lockFlash; }

    // The outline is chosen whole: by a double click on a side or by
    // chooseAll(); a drag on any of its sides or corners then moves it all,
    // with the placements chosen. Esc or a click off it drops it.
    bool outlineChosen() const { return m_active && m_outlineChosen && !outline().isEmpty(); }
    // The placements chosen, of those the board has.
    QSet<ObjectId> chosenPlacements() const;
    // True when some parts are chosen and all of them are wire pads
    // (isWirePad()).
    bool chosenAreWirePads() const;
    // True when all the parts chosen show their labels (Placement::showLabel).
    bool chosenLabelsShown() const;
    // The labels of the parts chosen shown or not, as one step.
    void setChosenLabelsShown(bool shown);
    // True when some parts are chosen and all of them label their contacts
    // (hasContactLabels()).
    bool chosenHaveContactLabels() const;
    // True when all the parts chosen put those labels on the silkscreen.
    bool chosenContactLabelsOnSilkscreen() const;
    // The contact labels of the parts chosen put on the silkscreen or taken
    // off it, as one step.
    void setChosenContactLabelsOnSilkscreen(bool on);
    // The holes chosen, of those the board has.
    QSet<ObjectId> chosenHoles() const;
    // The copper areas chosen, of those the board has.
    QSet<ObjectId> chosenZones() const;
    // The net, the sides, or the kind, of every copper or keep-out area or
    // slot chosen; nothing when they differ or none is.
    std::optional<QString> chosenZonesNet() const;
    std::optional<CopperSides> chosenZonesSides() const;
    std::optional<ZoneKind> chosenZonesKind() const;
    // Given to the areas chosen as one step; both sides only to keep-outs.
    void setChosenZonesNet(const QString &net);
    void setChosenZonesSides(CopperSides sides);
    // The texts of the board's own chosen (boardTextsOf()). They are chosen,
    // dragged, turned, flipped and deleted as the placements are, with
    // them; they hide with the silkscreen.
    QSet<ObjectId> chosenTexts() const;
    // Ctrl+C: the holes and texts chosen go to the clipboard (boardPiece()),
    // about the middle of them on the grid; with nothing of them chosen,
    // the status bar says only they are copied. Ctrl+V: a copy of the
    // clipboard follows the cursor on the grid, and a click puts it there
    // as one step, chosen. Ctrl+D: the same with what is chosen, the
    // clipboard left as it is. Esc gives the copy up.
    void copyChosen();
    void paste();
    void duplicateChosen();
    bool hasClipboard() const { return !pieceIds(m_clipboard).isEmpty(); }
    // Types a new text in place where the menu was opened, offering
    // offeredBoardText(); Enter puts it there, on the grid, of the height
    // chosen last, on the silkscreen of the layer chosen (trackSide()) of a
    // board with copper on both sides, else of the top.
    void placeMenuText();
    // Types the text chosen again in place, the one the menu was opened on.
    void editMenuText();
    // The letter height of every text chosen; 0 when they differ or none is.
    Coord chosenTextsHeight() const;
    // Given to the texts chosen as one step, and to the texts put after.
    void setChosenTextsHeight(Coord height);
    // Types the letter height of the texts chosen in place.
    void editMenuTextHeight();
    // The side of every text chosen; nothing when they differ.
    std::optional<BoardSide> chosenTextsSide() const;
    // The texts chosen put on the silkscreen of 'side' as one step.
    void setChosenTextsSide(BoardSide side);
    // The tracks, the vias and the wire links chosen, of those the board has.
    QSet<ObjectId> chosenTracks() const;
    // The nets of the pads of the placements chosen, lit on the board.
    QSet<QString> litNets() const;
    // The net of the copper chosen, when it is all the copper joined to it
    // (joinedCopper(), as Shift and a click choose): its unrouted
    // connections are drawn bold. Empty otherwise.
    QString joinedChosenNet() const;
    // What the rules check found on the board when it last ran
    // (findProblems()); none after a project is opened.
    const QList<DrcProblem> &problems() const { return m_problems; }
    // Runs the rules check of the board (drcProblems()).
    void findProblems();
    // The text chosen alone, or both of a placement taken together
    // (PlacementText::both); null when none is.
    PlacementText chosenText() const { return m_active ? m_chosenText : PlacementText(); }
    // The lines from a placement's point to where its texts stand, to show
    // whose they are: for the text chosen alone, and for both shown texts of
    // every placement chosen, as the board stands while dragged.
    QList<QLineF> textGuides() const;
    // Something is chosen that may be locked: the outline, placements,
    // holes or areas.
    bool hasChosen() const
    {
        return outlineChosen() || !chosenPlacements().isEmpty() || !chosenHoles().isEmpty()
               || !chosenZones().isEmpty();
    }
    // The outline, every placement and every hole.
    void chooseAll();
    // The placements and holes 'ids' and nothing else, as after an Undo of
    // a step that touched them.
    void setChosen(const QSet<ObjectId> &ids);
    // Everything chosen is locked (the lock button is pressed); locking or
    // unlocking it is one step.
    bool chosenLocked() const;
    void setChosenLocked(bool locked);
    // The placements chosen turned by 90 degrees clockwise as one step:
    // one about its own point, several about the middle of them on the grid.
    // While they are dragged, they turn about the point of the one taken,
    // and the drag goes on. Locked ones stay.
    void rotateChosen();
    // The placements chosen put on the other side as one step
    // (withPartsFlipped()): one mirrored about its own point, several about
    // the middle of them on the grid. Locked ones stay. While they are
    // dragged, they flip about the point of the one taken, and the drag
    // goes on.
    void flipChosen();
    // The bodies of the placements chosen put on the other side of their
    // rows of pads as one step (withBodiesMirrored()), also while they are
    // dragged, the drag going on. Locked ones stay.
    void mirrorChosenBodies();
    // One of the placements chosen has a body that may be.
    bool canMirrorChosenBodies() const;
    // Tells in the status bar of the placements 'ids' of 'board' that stand
    // on the wrong side of a board with copper on one side
    // (partsOnWrongSide()).
    void warnWrongSide(const Board &board, const QSet<ObjectId> &ids);
    // Delete, as one step: the holes chosen are taken off the board, and
    // the placements chosen, which come and go with the schematic, are
    // packed off it to the right (withPlacementsPacked()). Locked ones stay.
    void deleteChosen();
    // Every track and via of the board deleted as one step.
    void deleteAllTracks();
    // The pieces of track that join nothing (trackStubs()) deleted as one
    // step; hasTrackStubs() tells whether there are any.
    void deleteTrackStubs();
    bool hasTrackStubs() const;
    // The tracks of the board put in the middle of the room they run in
    // (withTracksSpread()) on its grid, as one step.
    void spreadTracks();
    // The same for the tracks chosen alone.
    void spreadChosenTracks();
    // A bend put into the track chosen that the menu was opened on, there
    // (withTrackBend()), as one step, the part before it chosen;
    // canAddMenuBend() tells whether one can be.
    void addMenuBend();
    bool canAddMenuBend() const;
    // The wire links chosen taken off and their connections laid by the
    // autorouter as tracks, with no link, as one step; nothing changes, said
    // in the status bar, when that leaves a connection unrouted.
    void replaceChosenLinks();
    // Some of what is chosen is a wire link.
    bool linksChosen() const;
    // The track addMenuBend() is for; null when there is none.
    ObjectId menuTrack() const;
    // That for the tracks 'ids', every one when empty.
    void spreadTracksOf(const QSet<ObjectId> &ids);
    // The nets of what is chosen: of the pads of the parts and holes, and of
    // the tracks and vias.
    QSet<QString> chosenNets() const;
    // 'board', laid by the autorouter, made the board as one step.
    void applyRouted(const Board &board);
    // 'board', its parts placed by the autoplacer, made the board as one
    // step.
    void applyPlaced(const Board &board);

    // What a short right click at 'at' is on, choosing it as a click
    // would, unless it is chosen already: a placement (also by one of its
    // texts), a hole, a corner or a side of the outline, or nothing (what is
    // chosen then stays).
    enum class MenuTarget { None, Placement, Hole, Track, Text, Corner, Side, Zone };
    MenuTarget chooseForMenu(const QPointF &at);
    // The corner of the outline the menu was opened on; -1 for none.
    int menuCorner() const { return m_menuCorner; }
    // Types the radius of that corner in place.
    void editMenuCornerRadius()
    {
        if (m_menuCorner >= 0)
            editRadius(m_menuCorner);
    }
    // That corner taken out of the outline (withOutlineCornerRemoved()) as
    // one step; why not in the status bar.
    void deleteMenuCorner();
    // The width of every track chosen; 0 when they differ or none is.
    Coord chosenTracksWidth() const;
    // Given to the tracks chosen as one step.
    void setChosenTracksWidth(Coord width);
    void setChosenTracksSide(BoardSide side);
    // Types the width of the tracks chosen in place, where the menu was
    // opened.
    void editMenuTrackWidth();
    // The diameter of every hole chosen; 0 when they differ or none is.
    Coord chosenHolesDrill() const;
    // The holes chosen get the diameter 'drill' as one step.
    void setChosenHolesDrill(Coord drill);
    // Types the diameter of the holes chosen in place, over the hole the
    // menu was opened on.
    void editMenuHoleDrill() { editHoleValue(Typed::Drill); }
    // Every hole chosen is plated (areHolesPlated()); made plated or bare as
    // one step.
    bool chosenHolesPlated() const;
    // Every hole chosen is locked: its diameter, plating and ring stay.
    bool chosenHolesLocked() const;
    // Every hole chosen has a copper pad, and none of them is plated.
    bool chosenHolesHavePads() const;
    bool chosenHolesPlatedNone() const;
    // The sides of the pads of the holes chosen, or the net of the pads,
    // when all of them have the same; nothing otherwise.
    std::optional<CopperSides> chosenHolesPadSides() const;
    std::optional<QString> chosenHolesNet() const;
    // Given to the holes chosen as one step (withHolesPadSides(),
    // withHolesNet()).
    void setChosenHolesPadSides(CopperSides sides);
    void setChosenHolesNet(const QString &net);
    void setChosenHolesPlated(bool plated);
    // Types the width of the copper ring of the holes chosen in place; 0
    // takes it off, except from the plated ones.
    void editMenuHoleRing() { editHoleValue(Typed::Ring); }
    // Every placement chosen shows its value; shown or hidden as one step.
    bool chosenValuesShown() const;
    void setChosenValuesShown(bool shown);
    // Every placement chosen has the lines from its texts to it
    // (Placement::refLine, valueLine); set or taken off as one step.
    bool chosenLined() const;
    void setChosenLined(bool lined);
    // True when a placement chosen has a body to colour (Footprint::bodies).
    bool chosenHaveBodies() const;
    // The colour their bodies are seen in, when it is the same for all;
    // empty otherwise.
    QString chosenBodyColor() const;
    // True when one of them has a colour of its own (Placement::bodyColor).
    bool chosenHaveOwnBodyColor() const;
    // Given to those with a body as one step; empty for the footprint's.
    void setChosenBodyColor(const QString &color);

    // The left mouse button; with 'adding' (Ctrl) a placement clicked is
    // added to what is chosen or taken away, and a frame adds what it holds.
    // A second click in a row is a press as well; in choosing, a corner
    // under it gets its radius typed and a side under it chooses the
    // outline whole. With 'joined' (Shift) a track or a via clicked is
    // chosen with all the copper joined to it (joinedCopper()).
    void press(const QPointF &at, bool adding = false, bool joined = false);
    void move(const QPointF &at);
    void release(const QPointF &at);
    void doubleClick(const QPointF &at);
    // Where the cursor is, on the grid: the side being drawn follows it.
    void hover(const Point &at);
    // The mouse over the board with no button held: the corner or the side
    // under it is lit.
    void hoverMouse(const QPointF &at);
    // Esc: a drag is called off, or the outline or the cut-out being drawn
    // is dropped, or the outline chosen whole; else drawing ends and
    // choosing comes back.
    void cancel();

    // What the canvas shows: the board as a drag would leave it.
    Board shownBoard() const;
    // The frame drawn to choose placements; empty when none is.
    QRectF chooserFrame() const { return m_framing ? m_frame : QRectF(); }
    // The outline being drawn up to the cursor; empty when none is.
    QPolygonF drawnOutline() const;
    // Where the next corner of the outline or of the cut-out goes, or where
    // a dragged corner is, so that its coordinates can be shown: the cursor
    // while drawing, from before the first click on; the dragged corner, or
    // the end of a dragged side nearer to where it was taken; nothing
    // otherwise.
    std::optional<Point> drawnPoint() const;
    // The corners are marked while choosing; one of them or a side is lit
    // when under the mouse or dragged: an index, or -1.
    bool showsCorners() const
    {
        return m_active && m_tool == Tool::Select && !isOutlineLocked();
    }
    int litCorner() const { return m_litCorner; }
    int litSide() const { return m_litSide; }
    // The copper area whose corner or side is lit; null for the outline.
    ObjectId litZone() const { return m_litZone; }
    // The corners of the copper areas are marked while they are chosen, and
    // dragged whatever the lock of the outline.
    bool showsZoneCorners() const { return m_active && m_tool == Tool::Select; }

signals:
    // What the canvas shows of the editing changed: redraw.
    void changed();
    // Why something could not be done, for the status bar.
    void message(const QString &text);
    // A warning, in a box (Alerts::show()).
    void alert(const ppcb::Alert &alert);
    // problems() changed.
    void problemsChanged();
    // The copper area drawn is closed: its net is to be chosen.
    void zoneNetWanted();

private:
    // What the line typed in place is for.
    enum class Typed { None, Radius, Drill, Ring, TrackWidth, NewText, Text, TextHeight };

    const QList<OutlineCorner> &outline() const { return m_document->design().board.outline; }
    // The corners dragged: of the copper area 'm_dragZone', else of the
    // outline.
    QList<OutlineCorner> draggedCorners() const;
    // The copper areas within reach of 'at', on the sides of copper the
    // board has: the chosen ones first.
    ZoneEdge zoneCornerUnder(const QPointF &at) const;
    ZoneEdge zoneSideUnder(const QPointF &at) const;
    // A press on the corner or the side 'edge' of a copper area: the area is
    // chosen (with 'adding', added or taken away) and the drag changes it.
    void pressZone(const ZoneEdge &edge, bool adding);
    // Starts drawing a copper area or a keep-out ('tool').
    void startDrawingArea(Tool tool);
    // Adds the area 'added', closed from the corners drawn, chosen.
    void addZone(const Zone &added);
    int boardPage() const;
    // Makes 'outline' the board's as one step named after 'action'.
    void apply(Action action, const QList<OutlineCorner> &outline);
    // A click while drawing the outline, at the grid point 'at'.
    void outlineClick(const Point &at);
    // The closed line through 'points' cut off the board, or why not.
    void cutOut(const QList<Point> &points);
    // Opens the line to type the radius of 'corner' in.
    void editRadius(int corner);
    void radiusTyped(const QString &text);
    // What the line typed holds, in millimetres, as the diameter of the
    // holes chosen or the width of their rings; refused in the status bar when it is
    // not a size, or is 0 for a hole.
    void holeValueTyped(Typed typed, const QString &text);
    // Says in the status bar that the outline is locked; true when it is,
    // and then the outline is shown red for a moment.
    bool refuseLocked();
    // The locked parts and holes chosen, which a move, a turn, a flip or a
    // delete leaves, shown red for a moment.
    void flashLocked();
    // Says in the status bar that the holes chosen are locked, when holes
    // are chosen and all of them are; true then.
    bool refuseHolesLocked();
    // The same for the areas chosen, when every one of them is locked.
    bool refuseZonesLocked();
    // Says in the status bar that the rings of the holes 'ids' on
    // 'changed' come onto or too near copper of another net, more than they
    // do on the board now (as the rules check finds); true then.
    bool refuseRingsTooNear(const Board &changed, const QSet<ObjectId> &ids);
    // Makes 'board' the board as one step named after 'action', with the
    // placements 'ids' as those it touched.
    void applyBoard(Action action, const Board &board, const QSet<ObjectId> &ids);
    // A click while laying tracks at 'at' (millimetres): starts a track, or
    // lays the pieces up to it.
    void trackClick(const QPointF &at);
    // Where the track being laid goes from its last point when the mouse
    // is at 'at': the middle of the copper under it on the side, else the
    // grid point.
    Point trackTarget(const QPointF &at) const;
    // A wire link of the track's net from 'from' to 'to', of the rules'
    // sizes, bare when its shape lets it be.
    WireLink newWireLink(const Point &from, const Point &to) const;
    // The click at 'at', on 'copper' if any, puts the other end of the
    // wire link begun (m_linkFrom), as one step.
    void endWireLink(const QPointF &at, const std::optional<CopperPoint> &copper);
    // The pieces from the last point to 'target'.
    QList<Point> trackPieces(const Point &target) const;
    // Lays the pieces to 'target' as tracks, and 'via' with them when
    // given, as one step named after 'action'. With 'width', the pieces of
    // the track laid since it began, as wide as it is laid, and these take
    // that width instead, in the same step.
    void layTrack(const Point &target, Action action, const std::optional<Via> &via,
                  const std::optional<Coord> &width = std::nullopt);
    // A press in choosing on a placement's text, a hole or a placement;
    // false when there is none of them under 'at'.
    bool pressChoosable(const QPointF &at, bool adding, bool joined);
    // What may be chosen under 'at', texts aside, the one taken first
    // first: a hole, then on the pad of a part a stub on it
    // (stubsOnPads()) and the part, then vias, wire links, tracks and wire
    // link wires, then the placement, as what is shown lets them be taken.
    QList<ObjectId> hitsUnder(const QPointF &at) const;
    // The hole under 'at', as the mouse reaches.
    ObjectId holeUnder(const QPointF &at) const;
    // The text of the board's own under 'at', while the silkscreen is shown.
    ObjectId boardTextUnder(const QPointF &at) const;
    // The silkscreen layers shown, where texts are chosen.
    BoardLayerSet shownSilkscreen() const;
    // Opens the line to type the text 'id' again in.
    void editText(const ObjectId &id);
    // What the line typed holds made a new text, or the text edited.
    void textTyped(Typed typed, const QString &text);
    // The point the placements and texts 'placements', 'texts' of 'board'
    // turn or flip about: the point of the one alone, else the middle of
    // them on the grid.
    Point turnCenter(const Board &board, const QSet<ObjectId> &placements,
                     const QSet<ObjectId> &texts) const;
    // The text of a placement, and the placement, under 'at', as far as
    // what is shown lets them be taken (setSilkscreenShown()).
    PlacementText textUnder(const QPointF &at) const;
    // The colour of the body of each placement chosen that has one, its own
    // or the footprint's, by the placement's id.
    QHash<ObjectId, QString> chosenBodyColors() const;
    // True when that text of 'placement' is on the screen: not hidden with
    // the labels of wire pads.
    bool isTextSeen(const Placement &placement, ComponentText text) const;
    ObjectId placementUnder(const QPointF &at) const;
    // Opens the line over the hole the menu was opened on.
    void editHoleValue(Typed typed);
    void valueTyped(const QString &text);
    // Places a hole of holeDrill() at 'at', unless one stands there.
    void placeHole(const Point &at);
    // The board as a drag of placements or of a text to 'at' leaves it;
    // 'held' says why a drag of track stopped short of 'at', if it did.
    Board draggedBoard(const QPointF &at, TrackHold *held = nullptr) const;
    // Drops what is chosen: the outline, the placements, the text.
    void dropChosen();
    // Chooses the outline whole, and nothing else.
    void chooseOutline();
    // Drops a drag and what is lit: the board changed under them.
    void dropDrag();
    void setLit(int corner, int side, const ObjectId &zone = ObjectId());

    Document *m_document;
    CanvasView *m_canvas;
    bool m_active = false;
    Tool m_tool = Tool::Select;

    // Drawing the outline: the corners set so far, and the cursor.
    QList<Point> m_outlinePoints;
    Point m_cursor;

    // Choosing: the press, what it took, and the outline as dragged so far.
    bool m_pressed = false;
    // Where the last click without a drag was, and what lay under the press
    // when it fell there again on the one chosen alone (hitsUnder()).
    std::optional<QPointF> m_lastClickAt;
    QList<ObjectId> m_clickHits;
    bool m_dragging = false;
    QPointF m_pressAt;
    Point m_pressGrid;
    int m_dragCorner = -1;
    int m_dragSide = -1;
    // The copper area whose corner or side is taken; null for the outline.
    ObjectId m_dragZone;
    // The side was taken nearer to its end corner than to its start.
    bool m_dragSideEnd = false;
    // The press took the outline chosen whole: a drag moves it all.
    bool m_dragWhole = false;
    // A drag of the locked outline was refused once since the press.
    bool m_lockTold = false;
    LockFlash m_lockFlash;
    bool m_outlineChosen = false;
    std::optional<QList<OutlineCorner>> m_preview;

    // The placements and the holes chosen, and a text chosen alone.
    QSet<ObjectId> m_chosen;
    PlacementText m_chosenText;
    // The press took one of both texts chosen together: a release that did
    // not drag keeps it chosen alone. Set by every press.
    bool m_narrowText = false;
    QList<DrcProblem> m_problems;
    // The press took a placement chosen, or a text: a drag moves them from
    // 'm_dragAnchor', the point of the one taken that lands on the grid
    // (placementGridPoint() of a placement); 'm_dragTaken' is the placement
    // or the hole taken.
    bool m_dragPlacements = false;
    bool m_dragText = false;
    // A piece of track taken: dragged across itself, or by its corner at
    // its start (0) or its end (1); -1 for the piece.
    ObjectId m_dragTrack;
    int m_dragTrackCorner = -1;
    // A via taken: dragged alone, the tracks on it following
    // (withViaMovedClear()), from 'm_dragAnchor'.
    ObjectId m_dragVia;
    // A piece of track or a via is taken.
    bool dragsCopper() const { return !m_dragTrack.isNull() || !m_dragVia.isNull(); }
    // The board with the piece or the corner taken where 'at' puts it, as
    // far as nothing holds it back (withTrackPieceMovedClear()).
    Board trackDragged(const QPointF &at, TrackHold *held) const;
    // What to tell when a drag of track, or of a via with 'ofVia', is held
    // back by 'hold', not None.
    static QString holdMessage(TrackHold hold, bool ofVia);
    // The reasons a drag of track or of a via was held back already told
    // since the press.
    QList<TrackHold> m_trackHoldsTold;
    Point m_dragAnchor;
    ObjectId m_dragTaken;
    std::optional<Board> m_movedBoard;
    // The board the drag starts from, with the turns made while dragging,
    // and where the mouse was last.
    Board m_dragBase;
    QPointF m_lastAt;
    // The press was on the empty board: a drag draws a frame choosing the
    // placements inside it, added to those chosen with 'm_frameAdding'.
    bool m_framing = false;
    bool m_frameAdding = false;
    QRectF m_frame;
    bool m_pressEmpty = false;

    int m_litCorner = -1;
    int m_litSide = -1;
    ObjectId m_litZone;

    // The line typed in place: a corner's radius, the diameter of the holes
    // chosen or the width of their rings.
    InPlaceEdit m_valueEdit;
    Typed m_typed = Typed::None;
    int m_radiusCorner = -1;
    int m_menuCorner = -1;
    // The hole the menu was opened on, and where it was opened.
    ObjectId m_menuHole;
    QPointF m_menuAt;

    // The net under the mouse, lit once the mouse has stayed on it a while
    // (CanvasView::HOVER_DELAY_MS), and its name shown beside the cursor.
    QTimer m_hoverTimer;
    QString m_pendingNet;
    QString m_hoveredNet;
    // Lights the net under 'at' after a while; one lit goes out off it.
    void hoverNet(const QPointF &at);
    void setHoveredNet(const QString &net);

    Coord m_holeDrill = DEFAULT_HOLE_DRILL;
    // The holes and texts copied, and the copy following the cursor with
    // the step it is put as; when it was last put, so that the second click
    // of a double click does not take what it put.
    Board m_clipboard;
    Board m_floating;
    Action m_floatAction = Action::Paste;
    QElapsedTimer m_floatPut;
    // The holes and texts chosen as a piece about their middle on the grid;
    // empty when none is chosen.
    Board chosenPiece() const;
    // A copy of 'piece' follows the cursor, to be put as 'action'.
    void startFloating(const Board &piece, Action action);
    // The letter height of the texts put: the one chosen last.
    Coord m_textHeight = DEFAULT_BOARD_TEXT_HEIGHT;
    // The text typed again in place, and where a new one goes.
    ObjectId m_typedText;
    Point m_newTextAt;
    bool m_silkscreenShown = true;
    bool m_tracksShown = true;
    bool m_linkWiresShown = true;
    bool m_padLabelsShown = true;

    // Laying tracks: the last point laid (none before the first click),
    // the net, the width and the side of the track, its corner, and where
    // the mouse is.
    std::optional<Point> m_trackFrom;
    // Where the wire link begun by J starts, while its other end is to be
    // clicked; the track goes on from that end.
    std::optional<Point> m_linkFrom;
    QString m_trackNet;
    // The class of the group of pins whose copper the track starts on
    // (pinGroupClassAt()), which it is laid in until it ends on copper
    // outside the group; empty for the net's own.
    QString m_trackGroupClass;
    Coord m_trackWidth = 0;
    BoardSide m_trackSide = BoardSide::Top;
    bool m_diagonalFirst = false;
    QPointF m_mouseAt;
    // The ends of the measurement, the far one once clicked.
    std::optional<Point> m_measureFrom;
    std::optional<Point> m_measureTo;
    // The point a measurement takes at 'at' (startMeasuring()).
    Point measurePoint(const QPointF &at) const;
    // The points the track being laid went through, the start first, each
    // with the side it goes on from and the project as it was there. An
    // Undo gives back the project of the point before, whatever the limit
    // of the history, so that is how it is told.
    struct LaidPoint
    {
        Point at;
        BoardSide side = BoardSide::Top;
        Design design;
    };
    QList<LaidPoint> m_laid;
    // A step of laying is being made: the change is its own.
    bool m_layingStep = false;
    // After a click or V laid a step: the point and the side laying goes on
    // from are remembered, when the step changed the project.
    void noteLaid();
    // The project changed while laying: an Undo steps back to the point
    // before; back past the start, or a Redo or another change, ends laying.
    void laidChanged();
    // The steps that put a via and went to the other side: the project and
    // the side before and after each, the newest last.
    struct ViaStep
    {
        Design before;
        Design after;
        BoardSide sideBefore = BoardSide::Top;
        BoardSide sideAfter = BoardSide::Top;
    };
    QList<ViaStep> m_viaSteps;
    // The project changed by Undo or Redo to one before or after a via
    // step: the side is the one it had there.
    void sideFollowed();
};

} // namespace ppcb
