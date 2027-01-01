#include "boardeditor.h"

#include "autoroute.h"
#include "canvasview.h"
#include "contacts.h"
#include "format.h"
#include "outline.h"
#include "paint.h"
#include "ratsnest.h"
#include "sheeteditor.h"

#include <QApplication>
#include <QCursor>
#include <QGuiApplication>
#include <QLineF>
#include <QToolTip>

#include <algorithm>
#include <utility>

namespace ppcb {

namespace {

// How many via steps the side is followed back through (sideFollowed()).
const int VIA_STEPS_KEPT = 100;

// The letters the line typing a text of the board holds at least.
const int TEXT_EDIT_LETTERS = 36;

// Whether 'id' is a track, a via or a wire link of 'board'.
// Said when a locked area is not moved, reshaped or deleted.
QString zoneLockedMessage()
{
    return QCoreApplication::translate("ppcb::BoardEditor", "The area is locked");
}

bool isCopper(const Board &board, const ObjectId &id)
{
    return findById(board.tracks, id) != nullptr || findById(board.vias, id) != nullptr
           || findById(board.links, id) != nullptr;
}

} // namespace

BoardEditor::BoardEditor(Document *document, CanvasView *canvas, QObject *parent)
    : QObject(parent)
    , m_document(document)
    , m_canvas(canvas)
    , m_valueEdit(canvas)
{
    connect(&m_valueEdit, &InPlaceEdit::accepted, this, &BoardEditor::valueTyped);
    connect(&m_lockFlash, &LockFlash::changed, this, &BoardEditor::changed);
    connect(m_document, &Document::designChanged, this, &BoardEditor::sideFollowed);
    connect(m_document, &Document::designChanged, this, &BoardEditor::laidChanged);
    m_hoverTimer.setSingleShot(true);
    m_hoverTimer.setInterval(CanvasView::HOVER_DELAY_MS);
    connect(&m_hoverTimer, &QTimer::timeout, this, [this] {
        // Something else may have begun since.
        if (m_active && m_tool == Tool::Select && !m_pressed)
            setHoveredNet(m_pendingNet);
    });
    // The problems of another project are not shown.
    connect(m_document, &Document::designReset, this, [this] {
        m_problems.clear();
        emit problemsChanged();
    });
    // Undo, Redo or a project opened: what was dragged or lit may be gone.
    connect(m_document, &Document::designChanged, this, [this] {
        m_valueEdit.close(false);
        setHoveredNet(QString());
        dropDrag();
        emit changed();
    });
}

QString BoardEditor::actionName(Action action)
{
    switch (action) {
    case Action::DrawOutline:
        return tr("Draw board outline");
    case Action::CutOut:
        return tr("Cut out of the board");
    case Action::RectangleBoard:
        return tr("Rectangular board");
    case Action::MoveCorner:
        return tr("Move board corner");
    case Action::MoveSide:
        return tr("Move board edge");
    case Action::MoveOutline:
        return tr("Move board outline");
    case Action::LockOutline:
        return tr("Lock board outline");
    case Action::UnlockOutline:
        return tr("Unlock board outline");
    case Action::RoundCorner:
        return tr("Round board corner");
    case Action::DeleteCorner:
        return tr("Delete board corner");
    case Action::MoveParts:
        return tr("Move parts");
    case Action::RotateParts:
        return tr("Rotate parts");
    case Action::FlipParts:
        return tr("Flip to other side");
    case Action::MirrorBodies:
        return tr("Mirror body");
    case Action::MovePartText:
        return tr("Move part text");
    case Action::MoveLinkText:
        return tr("Move wire link designator");
    case Action::MoveLinks:
        return tr("Move wire links");
    case Action::ShowValue:
        return tr("Show value");
    case Action::HideValue:
        return tr("Hide value");
    case Action::LabelOnSilkscreen:
        return tr("Label on silkscreen");
    case Action::ShowLabel:
        return tr("Show label");
    case Action::ContactLabelsOnSilkscreen:
        return tr("Contact labels on silkscreen");
    case Action::LineToPart:
        return tr("Line to part");
    case Action::BodyColor:
        return tr("Body colour");
    case Action::PlaceHole:
        return tr("Place hole");
    case Action::MoveHoles:
        return tr("Move holes");
    case Action::DeleteHoles:
        return tr("Delete holes");
    case Action::MovePartsOff:
        return tr("Move parts off the board");
    case Action::HoleDiameter:
        return tr("Hole diameter");
    case Action::PlatedHoles:
        return tr("Plated");
    case Action::CopperRing:
        return tr("Copper ring");
    case Action::LockHoles:
        return tr("Lock holes");
    case Action::UnlockHoles:
        return tr("Unlock holes");
    case Action::LockZones:
        return tr("Lock areas");
    case Action::UnlockZones:
        return tr("Unlock areas");
    case Action::PadSides:
        return tr("Pad side");
    case Action::PadNet:
        return tr("Pad net");
    case Action::LayTrack:
        return tr("Lay track");
    case Action::ViaAndOtherSide:
        return tr("Via to the other side");
    case Action::OtherSide:
        return tr("Switch the track layer");
    case Action::LayWireLink:
        return tr("Lay wire link");
    case Action::DeleteTracks:
        return tr("Delete tracks");
    case Action::DeleteAllTracks:
        return tr("Delete all tracks");
    case Action::DeleteTrackStubs:
        return tr("Delete track stubs");
    case Action::Autoplace:
        return tr("Autoplace");
    case Action::Autoroute:
        return tr("Autoroute");
    case Action::MoveTrack:
        return tr("Move track");
    case Action::MoveVia:
        return tr("Move via");
    case Action::SpreadTracks:
        return tr("Spread tracks");
    case Action::AddBend:
        return tr("Add bend");
    case Action::ReplaceLinks:
        return tr("Replace with track");
    case Action::TrackWidth:
        return tr("Track width");
    case Action::TrackSide:
        return tr("Track layer");
    case Action::PlaceText:
        return tr("Text here");
    case Action::EditText:
        return SheetEditor::actionName(SheetEditor::Action::EditText);
    case Action::MoveTexts:
        return tr("Move texts");
    case Action::RotateTexts:
        return tr("Rotate texts");
    case Action::FlipTexts:
        return tr("Texts to other side");
    case Action::DeleteTexts:
        return tr("Delete texts");
    case Action::TextHeight:
        return SheetEditor::actionName(SheetEditor::Action::TextHeight);
    case Action::TextSide:
        return tr("Text layer");
    // Named as on the sheet, one string to translate.
    case Action::Paste:
        return SheetEditor::actionName(SheetEditor::Action::Paste);
    case Action::Duplicate:
        return SheetEditor::actionName(SheetEditor::Action::Duplicate);
    case Action::DrawZone:
        return tr("Draw copper area");
    case Action::MoveZoneCorner:
        return tr("Move copper area corner");
    case Action::MoveZoneSide:
        return tr("Move copper area edge");
    case Action::MoveZones:
        return tr("Move copper areas");
    case Action::DeleteZones:
        return tr("Delete copper areas");
    case Action::ZoneNet:
        return tr("Copper area net");
    case Action::ZoneSide:
        return tr("Copper area layer");
    case Action::DrawKeepOut:
        return tr("Draw keep-out area");
    case Action::KeepOutSides:
        return tr("Keep-out area sides");
    case Action::DrawSlot:
        return tr("Draw slot");
    case Action::LockParts:
        return lockPartsName(true);
    case Action::UnlockParts:
        return lockPartsName(false);
    }
    return QString();
}

QString BoardEditor::sideName(BoardSide side)
{
    return side == BoardSide::Top ? tr("Top layer") : tr("Bottom layer");
}

QString BoardEditor::tracksCountName()
{
    return tr("Tracks");
}

QString BoardEditor::viasCountName()
{
    return tr("Vias");
}

void BoardEditor::setTrackSide(BoardSide side)
{
    if (side != trackSide())
        switchSide();
}

QString BoardEditor::diameterHint()
{
    return tr("Type the diameter in millimetres");
}

void BoardEditor::setActive(bool active)
{
    m_valueEdit.close(true);
    m_active = active;
    m_tool = Tool::Select;
    m_trackFrom.reset();
    m_linkFrom.reset();
    m_measureFrom.reset();
    m_measureTo.reset();
    m_hoverTimer.stop();
    m_pendingNet.clear();
    setHoveredNet(QString());
    dropChosen();
    m_outlinePoints.clear();
    dropDrag();
    emit changed();
}

void BoardEditor::chooseSelectTool()
{
    m_tool = Tool::Select;
    m_trackFrom.reset();
    m_linkFrom.reset();
    m_measureFrom.reset();
    m_measureTo.reset();
    m_outlinePoints.clear();
    emit changed();
}

void BoardEditor::startDrawingOutline()
{
    if (!m_active || refuseLocked())
        return;
    chooseSelectTool();
    dropChosen();
    m_tool = Tool::Outline;
    // Where the cursor is now, before it moves.
    m_cursor = Point{m_canvas->cursorX(), m_canvas->cursorY()};
    emit changed();
}

void BoardEditor::startCuttingOut()
{
    if (!m_active || refuseLocked())
        return;
    chooseSelectTool();
    dropChosen();
    m_tool = Tool::CutOut;
    // Where the cursor is now, before it moves.
    m_cursor = Point{m_canvas->cursorX(), m_canvas->cursorY()};
    emit changed();
}

void BoardEditor::startDrawingZone()
{
    startDrawingArea(Tool::Zone);
}

void BoardEditor::startDrawingKeepOut()
{
    startDrawingArea(Tool::KeepOut);
}

void BoardEditor::startDrawingSlot()
{
    startDrawingArea(Tool::Slot);
}

void BoardEditor::startDrawingArea(Tool tool)
{
    if (!m_active)
        return;
    chooseSelectTool();
    dropChosen();
    m_tool = tool;
    // Where the cursor is now, before it moves.
    m_cursor = Point{m_canvas->cursorX(), m_canvas->cursorY()};
    emit changed();
}

void BoardEditor::closeZone(const QString &net)
{
    const QList<OutlineCorner> drawn = sharpOutline(m_outlinePoints);
    if (!m_active || m_tool != Tool::Zone || outlineProblem(drawn) != OutlineProblem::None)
        return;
    addZone(newZone(outlinePoints(drawn), trackSide(), net,
                    m_document->design().project.rules.clearance));
}

void BoardEditor::addZone(const Zone &added)
{
    m_outlinePoints.clear();
    m_tool = Tool::Select;
    Board board = m_document->design().board;
    board.zones.append(added);
    dropChosen();
    m_chosen = {added.id};
    const Action action = added.kind == ZoneKind::Slot      ? Action::DrawSlot
                          : added.kind == ZoneKind::KeepOut ? Action::DrawKeepOut
                                                            : Action::DrawZone;
    applyBoard(action, board, {added.id});
    emit changed();
}

void BoardEditor::startLayingTracks()
{
    if (!m_active)
        return;
    chooseSelectTool();
    dropChosen();
    m_tool = Tool::Track;
    m_mouseAt = toMm(Point{m_canvas->cursorX(), m_canvas->cursorY()});
    m_cursor = Point{m_canvas->cursorX(), m_canvas->cursorY()};
    emit message(sideName(trackSide()));
    emit changed();
}

void BoardEditor::startMeasuring()
{
    if (!m_active)
        return;
    chooseSelectTool();
    m_tool = Tool::Measure;
    m_mouseAt = toMm(Point{m_canvas->cursorX(), m_canvas->cursorY()});
    m_cursor = Point{m_canvas->cursorX(), m_canvas->cursorY()};
    emit changed();
}

Point BoardEditor::measurePoint(const QPointF &at) const
{
    if (QGuiApplication::keyboardModifiers() & Qt::ShiftModifier)
        return Point{mmToNm(at.x()), mmToNm(at.y())};
    const Design &design = m_document->design();
    const std::optional<Point> near = measurePointNear(
        design.board, design.library, at, m_canvas->pixelsToMm(CanvasView::HIT_PIXELS));
    return near ? *near : m_canvas->snapped(at);
}

std::optional<QLineF> BoardEditor::measurement() const
{
    if (!m_active || m_tool != Tool::Measure || !m_measureFrom)
        return std::nullopt;
    const Point to = m_measureTo ? *m_measureTo : measurePoint(m_mouseAt);
    return QLineF(toMm(*m_measureFrom), toMm(to));
}

BoardSide BoardEditor::trackSide() const
{
    switch (m_document->design().board.copper) {
    case CopperSides::Top:
        return BoardSide::Top;
    case CopperSides::Bottom:
        return BoardSide::Bottom;
    case CopperSides::Both:
        break;
    }
    return m_trackSide;
}

void BoardEditor::swapTrackCorner()
{
    if (!m_active || m_tool != Tool::Track)
        return;
    m_diagonalFirst = !m_diagonalFirst;
    emit changed();
}

void BoardEditor::viaAndOtherSide()
{
    if (!m_active)
        return;
    if (m_document->design().board.copper != CopperSides::Both) {
        emit message(tr("The board has copper on one side"));
        return;
    }
    if (m_tool != Tool::Track || !m_trackFrom) {
        emit message(tr("Start a track on a pad or a track"));
        return;
    }
    const BoardSide other = otherSide(trackSide());
    m_linkFrom.reset();
    const NetClass *netClass = trackClass(m_document->design(), m_trackNet, m_trackGroupClass);
    const Rules &rules = m_document->design().project.rules;
    Via via;
    via.id = newObjectId();
    via.at = trackTarget(m_mouseAt);
    via.net = m_trackNet;
    via.drill = netClass != nullptr ? netClass->viaDrill : rules.viaDrill;
    via.size = netClass != nullptr ? netClass->viaSize : rules.viaSize;
    const Design before = m_document->design();
    layTrack(via.at, Action::ViaAndOtherSide, via);
    m_trackFrom = via.at;
    m_viaSteps.append(ViaStep{before, m_document->design(), trackSide(), other});
    if (m_viaSteps.size() > VIA_STEPS_KEPT)
        m_viaSteps.removeFirst();
    m_trackSide = other;
    noteLaid();
    emit message(sideName(other));
    emit changed();
}

void BoardEditor::switchSide()
{
    if (!m_active)
        return;
    const Design &design = m_document->design();
    if (design.board.copper != CopperSides::Both) {
        emit message(tr("The board has copper on one side"));
        return;
    }
    const BoardSide other = otherSide(trackSide());
    if (m_tool == Tool::Track && m_trackFrom) {
        const std::optional<CopperPoint> copper =
            copperAt(design.board, design.library, toMm(*m_trackFrom), 0);
        if (!copper || !copper->top || !copper->bottom || copper->net != m_trackNet) {
            emit message(tr("A via is needed here") + QStringLiteral(" (V)"));
            return;
        }
        m_linkFrom.reset();
        // An Undo back to this point goes on from it on the side chosen now.
        if (!m_laid.isEmpty() && m_laid.last().at == *m_trackFrom)
            m_laid.last().side = other;
    }
    m_trackSide = other;
    emit message(sideName(other));
    emit changed();
}

void BoardEditor::wireLinkAndOn()
{
    if (!m_active)
        return;
    if (m_tool != Tool::Track || !m_trackFrom) {
        emit message(tr("Start a track on a pad or a track"));
        return;
    }
    if (m_linkFrom)
        return;
    const Point target = trackTarget(m_mouseAt);
    if (target != *m_trackFrom) {
        layTrack(target, Action::LayTrack, std::nullopt);
        m_trackFrom = target;
        noteLaid();
    }
    m_linkFrom = target;
    emit message(tr("Click where the wire link ends"));
    emit changed();
}

std::optional<WireLink> BoardEditor::linkPreview() const
{
    if (!m_active || m_tool != Tool::Track || !m_trackFrom || !m_linkFrom)
        return std::nullopt;
    return newWireLink(*m_linkFrom, trackTarget(m_mouseAt));
}

WireLink BoardEditor::newWireLink(const Point &from, const Point &to) const
{
    const Rules &rules = m_document->design().project.rules;
    WireLink link;
    link.id = newObjectId();
    link.from = from;
    link.to = to;
    link.net = m_trackNet;
    link.drill = rules.linkDrill;
    link.size = rules.linkSize;
    link.insulated = !bareLinkShape(from, to);
    return link;
}

void BoardEditor::endWireLink(const QPointF &at, const std::optional<CopperPoint> &copper)
{
    const Design &design = m_document->design();
    const bool ending = copper && copper->on(trackSide());
    const Point end = trackTarget(at);
    if (end == *m_linkFrom)
        return;
    const WireLink link = newWireLink(*m_linkFrom, end);
    Board board = design.board;
    board.links.append(link);
    m_layingStep = true;
    applyBoard(Action::LayWireLink, withLinkDesignators(board, design.schematic), {link.id});
    m_layingStep = false;
    m_linkFrom.reset();
    // On copper of its own side the track ends; else it goes on from there.
    if (ending) {
        m_trackFrom.reset();
    } else {
        m_trackFrom = end;
        noteLaid();
    }
    emit changed();
}

Point BoardEditor::trackTarget(const QPointF &at) const
{
    const Design &design = m_document->design();
    const std::optional<CopperPoint> copper = copperAt(
        design.board, design.library, at, m_canvas->pixelsToMm(CanvasView::HIT_PIXELS));
    if (copper && copper->on(trackSide()))
        return copper->at;
    return m_canvas->snapped(at);
}

QList<Point> BoardEditor::trackPieces(const Point &target) const
{
    if (!m_trackFrom)
        return {};
    // Shift: one piece at any angle.
    if (QGuiApplication::queryKeyboardModifiers() & Qt::ShiftModifier) {
        if (target == *m_trackFrom)
            return {target};
        return {*m_trackFrom, target};
    }
    return trackCorners(*m_trackFrom, target, m_diagonalFirst);
}

QList<Track> BoardEditor::trackPreview() const
{
    QList<Track> preview;
    if (!m_active || m_tool != Tool::Track || !m_trackFrom || m_linkFrom)
        return preview;
    const QList<Point> points = trackPieces(trackTarget(m_mouseAt));
    for (int i = 1; i < points.size(); ++i) {
        Track track;
        track.side = trackSide();
        track.net = m_trackNet;
        track.width = m_trackWidth;
        track.from = points.at(i - 1);
        track.to = points.at(i);
        preview.append(track);
    }
    return preview;
}

void BoardEditor::layTrack(const Point &target, Action action, const std::optional<Via> &via,
                           const std::optional<Coord> &width)
{
    Board board = m_document->design().board;
    QSet<ObjectId> ids;
    if (width && !m_laid.isEmpty()) {
        // The pieces laid since the track began, as wide as it was laid.
        const QList<Track> &before = m_laid.first().design.board.tracks;
        for (Track &track : board.tracks) {
            if (track.width == m_trackWidth && findById(before, track.id) == nullptr) {
                track.width = *width;
                ids.insert(track.id);
            }
        }
        m_trackWidth = *width;
    }
    // First, as a piece is not made one with another at a via.
    if (via) {
        board.vias.append(*via);
        ids.insert(via->id);
    }
    // A track begun on the copper of a group of pins may get another width
    // as it ends: what was there before it stays apart from it.
    QSet<ObjectId> apart;
    if (!m_trackGroupClass.isEmpty() && !m_laid.isEmpty()) {
        for (const Track &track : m_laid.first().design.board.tracks)
            apart.insert(track.id);
    }
    const Library &library = m_document->design().library;
    const QList<Point> points = trackPieces(target);
    for (int i = 1; i < points.size(); ++i) {
        Track track;
        track.id = newObjectId();
        track.side = trackSide();
        track.net = m_trackNet;
        track.width = m_trackWidth;
        track.from = points.at(i - 1);
        track.to = points.at(i);
        board = withTrackLaid(board, library, track, apart);
        ids.insert(track.id);
    }
    if (!ids.isEmpty()) {
        m_layingStep = true;
        applyBoard(action, board, ids);
        m_layingStep = false;
    }
}

void BoardEditor::noteLaid()
{
    const Design &design = m_document->design();
    if (m_trackFrom && !m_laid.isEmpty() && design != m_laid.last().design)
        m_laid.append(LaidPoint{*m_trackFrom, trackSide(), design});
}

void BoardEditor::sideFollowed()
{
    if (m_layingStep)
        return;
    const Design &design = m_document->design();
    for (auto step = m_viaSteps.crbegin(); step != m_viaSteps.crend(); ++step) {
        if (design == step->before || design == step->after) {
            m_trackSide = design == step->before ? step->sideBefore : step->sideAfter;
            emit changed();
            return;
        }
    }
}

void BoardEditor::laidChanged()
{
    if (m_layingStep || !m_trackFrom || m_laid.isEmpty())
        return;
    const Design &design = m_document->design();
    while (!m_laid.isEmpty() && m_laid.last().design != design)
        m_laid.removeLast();
    // A link begun is given up: the step it started from is undone.
    m_linkFrom.reset();
    if (m_laid.isEmpty()) {
        m_trackFrom.reset();
    } else {
        m_trackFrom = m_laid.last().at;
        m_trackSide = m_laid.last().side;
    }
    emit changed();
}

void BoardEditor::trackClick(const QPointF &at)
{
    m_mouseAt = at;
    const Design &design = m_document->design();
    const std::optional<CopperPoint> copper = copperAt(
        design.board, design.library, at, m_canvas->pixelsToMm(CanvasView::HIT_PIXELS));
    if (!m_trackFrom) {
        if (!copper) {
            emit message(tr("Start a track on a pad or a track"));
            return;
        }
        // Copper on the other side only: the track starts there.
        if (!copper->on(trackSide()) && design.board.copper == CopperSides::Both)
            m_trackSide = trackSide() == BoardSide::Top ? BoardSide::Bottom : BoardSide::Top;
        m_trackFrom = copper->at;
        m_laid = {LaidPoint{copper->at, trackSide(), design}};
        m_trackNet = copper->net;
        m_trackGroupClass =
            pinGroupClassAt(design.board, design.library, design.project, copper->at, m_trackNet);
        const NetClass *netClass = trackClass(design, m_trackNet, m_trackGroupClass);
        m_trackWidth =
            netClass != nullptr ? netClass->trackWidth : design.project.rules.defaultTrackWidth;
        emit changed();
        return;
    }
    const bool ending = copper && copper->on(trackSide());
    if (ending && !copper->net.isEmpty() && !m_trackNet.isEmpty() && copper->net != m_trackNet) {
        emit message(tr("The copper there is on another net"));
        return;
    }
    if (m_linkFrom) {
        endWireLink(at, copper);
        return;
    }
    const Point target = trackTarget(at);
    if (target == *m_trackFrom) {
        // Back on the copper it started from: nothing laid, the track ends.
        if (ending)
            m_trackFrom.reset();
        emit changed();
        return;
    }
    // Begun on the copper of a group of pins and ended on copper outside
    // it: the track joins the group to the rest of its net, laid in the
    // net's class, unless its width was changed while it was laid.
    std::optional<Coord> netWidth;
    if (ending && !m_trackGroupClass.isEmpty()
        && pinGroupClassAt(design.board, design.library, design.project, copper->at, m_trackNet)
               != m_trackGroupClass) {
        const NetClass *groupClass = trackClass(design, m_trackNet, m_trackGroupClass);
        const NetClass *netClass = trackClass(design, m_trackNet);
        const Coord width =
            netClass != nullptr ? netClass->trackWidth : design.project.rules.defaultTrackWidth;
        if (groupClass != nullptr && m_trackWidth == groupClass->trackWidth)
            netWidth = width;
    }
    layTrack(target, Action::LayTrack, std::nullopt, netWidth);
    // On copper of its own side the track ends; else it goes on from there.
    if (ending) {
        m_trackFrom.reset();
    } else {
        m_trackFrom = target;
        noteLaid();
    }
    emit changed();
}

void BoardEditor::startPlacingHoles()
{
    if (!m_active)
        return;
    chooseSelectTool();
    dropChosen();
    m_tool = Tool::Hole;
    // Where the cursor is now, before it moves.
    m_cursor = Point{m_canvas->cursorX(), m_canvas->cursorY()};
    emit changed();
}

void BoardEditor::setHoleDrill(Coord drill)
{
    if (drill <= 0)
        return;
    m_holeDrill = drill;
    startPlacingHoles();
}

std::optional<MountingHole> BoardEditor::holeToPlace() const
{
    if (!m_active || m_tool != Tool::Hole)
        return std::nullopt;
    MountingHole hole;
    hole.at = m_cursor;
    hole.drill = m_holeDrill;
    return hole;
}

void BoardEditor::placeHole(const Point &at)
{
    const Board &board = m_document->design().board;
    // A second click of a double click lands on the hole just placed.
    if (std::any_of(board.holes.cbegin(), board.holes.cend(),
                    [&at](const MountingHole &hole) { return hole.at == at; }))
        return;
    Board placed = board;
    const MountingHole hole = newHole(at, m_holeDrill);
    placed.holes.append(hole);
    applyBoard(Action::PlaceHole, placed, {hole.id});
}

void BoardEditor::makeRectangleBoard(Coord width, Coord height)
{
    if (refuseLocked())
        return;
    // Back to choosing: the edges of the new board are dragged next.
    chooseSelectTool();
    if (width > 0 && height > 0)
        apply(Action::RectangleBoard, rectangleOutline(Point(), width, height));
}

QRectF BoardEditor::outlineBounds() const
{
    QPolygonF corners;
    for (const OutlineCorner &corner : outline())
        corners.append(toMm(corner.at));
    return corners.boundingRect();
}

int BoardEditor::boardPage() const
{
    return int(m_document->design().schematic.sheets.size());
}

void BoardEditor::apply(Action action, const QList<OutlineCorner> &edited)
{
    Design design = m_document->design();
    design.board.outline = edited;
    m_document->change(actionName(action), design, boardPage());
}

void BoardEditor::applyBoard(Action action, const Board &board, const QSet<ObjectId> &ids)
{
    Design design = m_document->design();
    design.board = board;
    m_document->change(actionName(action), design, boardPage(), ids);
}

QSet<ObjectId> BoardEditor::chosenPlacements() const
{
    QSet<ObjectId> chosen;
    if (!m_active)
        return chosen;
    for (const Placement &placement : m_document->design().board.placements) {
        if (m_chosen.contains(placement.id))
            chosen.insert(placement.id);
    }
    return chosen;
}

QSet<ObjectId> BoardEditor::chosenHoles() const
{
    QSet<ObjectId> chosen;
    if (!m_active)
        return chosen;
    for (const MountingHole &hole : m_document->design().board.holes) {
        if (m_chosen.contains(hole.id))
            chosen.insert(hole.id);
    }
    return chosen;
}

QSet<ObjectId> BoardEditor::chosenZones() const
{
    if (!m_active)
        return QSet<ObjectId>();
    return zonesOf(m_document->design().board, m_chosen);
}

QSet<ObjectId> BoardEditor::chosenTexts() const
{
    if (!m_active)
        return QSet<ObjectId>();
    return boardTextsOf(m_document->design().board, m_chosen);
}

QSet<ObjectId> BoardEditor::chosenTracks() const
{
    QSet<ObjectId> chosen;
    if (!m_active)
        return chosen;
    const Board &board = m_document->design().board;
    for (const Track &track : board.tracks) {
        if (m_chosen.contains(track.id))
            chosen.insert(track.id);
    }
    for (const Via &via : board.vias) {
        if (m_chosen.contains(via.id))
            chosen.insert(via.id);
    }
    for (const WireLink &link : board.links) {
        if (m_chosen.contains(link.id))
            chosen.insert(link.id);
    }
    return chosen;
}

bool BoardEditor::chosenLocked() const
{
    if (!hasChosen())
        return false;
    if (outlineChosen() && !isOutlineLocked())
        return false;
    const Board &board = m_document->design().board;
    const QSet<ObjectId> placements = chosenPlacements();
    const QSet<ObjectId> holes = chosenHoles();
    const QSet<ObjectId> zones = chosenZones();
    return (placements.isEmpty() || arePlacementsLocked(board, placements))
           && (holes.isEmpty() || areHolesLocked(board, holes))
           && (zones.isEmpty() || areZonesLocked(board, zones));
}

Point BoardEditor::turnCenter(const Board &board, const QSet<ObjectId> &placements,
                              const QSet<ObjectId> &texts) const
{
    if (placements.size() == 1 && texts.isEmpty()) {
        if (const Placement *one = findById(board.placements, *placements.cbegin()))
            return one->at;
    }
    if (texts.size() == 1 && placements.isEmpty()) {
        if (const BoardGraphic *one = findById(board.graphics, *texts.cbegin()))
            return one->graphic.a;
    }
    QRectF bounds = placementsBounds(board, m_document->design().library, placements);
    for (const BoardGraphic &item : board.graphics) {
        if (texts.contains(item.id))
            bounds = bounds.isNull() ? boardGraphicRect(item) : bounds.united(boardGraphicRect(item));
    }
    return m_canvas->snapped(bounds.center());
}

void BoardEditor::rotateChosen()
{
    const QSet<ObjectId> ids = chosenPlacements();
    const QSet<ObjectId> texts = chosenTexts();
    if (ids.isEmpty() && texts.isEmpty())
        return;
    if (m_dragging) {
        if (m_dragPlacements && !m_dragWhole) {
            const Library &library = m_document->design().library;
            // About the point of the one taken, its grid point following it.
            const Placement *taken = findById(m_dragBase.placements, m_dragTaken);
            const BoardGraphic *takenText = findById(m_dragBase.graphics, m_dragTaken);
            const Point center = taken != nullptr       ? taken->at
                                 : takenText != nullptr ? takenText->graphic.a
                                                        : m_dragAnchor;
            m_dragBase = withBoardTextsRotated(
                withTracksFollowingPads(m_dragBase, withPlacementsRotated(m_dragBase, ids, center),
                                        library),
                texts, center);
            if (const Placement *turned = findById(m_dragBase.placements, m_dragTaken))
                m_dragAnchor = placementGridPoint(*turned, library);
            m_movedBoard = draggedBoard(m_lastAt);
            emit changed();
        }
        return;
    }
    const Board &board = m_document->design().board;
    flashLocked();
    // The texts turn whether or not the parts chosen with them are locked.
    if (texts.isEmpty() && arePlacementsLocked(board, ids)) {
        emit message(partLockedMessage());
        return;
    }
    const Point center = turnCenter(board, ids, texts);
    const Design &design = m_document->design();
    applyBoard(ids.isEmpty() ? Action::RotateTexts : Action::RotateParts,
               withBoardTextsRotated(
                   withoutShortingStretches(
                       board,
                       withTracksFollowingPads(board, withPlacementsRotated(board, ids, center),
                                               design.library),
                       design),
                   texts, center),
               QSet<ObjectId>(ids).unite(texts));
}

void BoardEditor::flipChosen()
{
    const QSet<ObjectId> ids = chosenPlacements();
    const QSet<ObjectId> texts = chosenTexts();
    if (ids.isEmpty() && texts.isEmpty())
        return;
    if (m_dragging) {
        // As R while dragging: about the point of the one taken, its grid
        // point following it; the move and the flip are one step.
        if (m_dragPlacements && !m_dragWhole) {
            if (texts.isEmpty() && arePlacementsLocked(m_dragBase, ids)) {
                flashLocked();
                emit message(partLockedMessage());
                return;
            }
            const Library &library = m_document->design().library;
            const Placement *taken = findById(m_dragBase.placements, m_dragTaken);
            const BoardGraphic *takenText = findById(m_dragBase.graphics, m_dragTaken);
            const Point center = taken != nullptr       ? taken->at
                                 : takenText != nullptr ? takenText->graphic.a
                                                        : m_dragAnchor;
            m_dragBase = withBoardTextsFlipped(withPartsFlipped(m_dragBase, library, ids, center),
                                               texts, center);
            if (const Placement *flipped = findById(m_dragBase.placements, m_dragTaken))
                m_dragAnchor = placementGridPoint(*flipped, library);
            m_movedBoard = draggedBoard(m_lastAt);
            warnWrongSide(m_dragBase, ids);
            emit changed();
        }
        return;
    }
    const Design &design = m_document->design();
    const Board &board = design.board;
    flashLocked();
    if (texts.isEmpty() && arePlacementsLocked(board, ids)) {
        emit message(partLockedMessage());
        return;
    }
    const Point center = turnCenter(board, ids, texts);
    const Board flipped = withPartsFlipped(board, design.library, ids, center);
    applyBoard(ids.isEmpty() ? Action::FlipTexts : Action::FlipParts,
               withBoardTextsFlipped(withoutShortingStretches(board, flipped, design), texts,
                                     center),
               QSet<ObjectId>(ids).unite(texts));
    warnWrongSide(flipped, ids);
}

bool BoardEditor::canMirrorChosenBodies() const
{
    const Design &design = m_document->design();
    return canBodiesBeMirrored(design.board, design.library, chosenPlacements());
}

void BoardEditor::mirrorChosenBodies()
{
    const QSet<ObjectId> ids = chosenPlacements();
    if (!canMirrorChosenBodies() || (m_dragging && (!m_dragPlacements || m_dragWhole)))
        return;
    const Design &design = m_document->design();
    const Board &board = m_dragging ? m_dragBase : design.board;
    flashLocked();
    if (arePlacementsLocked(board, ids)) {
        emit message(partLockedMessage());
        return;
    }
    const Board mirrored = withBodiesMirrored(board, design.library, ids);
    if (!m_dragging) {
        applyBoard(Action::MirrorBodies, mirrored, ids);
        return;
    }
    m_dragBase = mirrored;
    if (const Placement *taken = findById(m_dragBase.placements, m_dragTaken))
        m_dragAnchor = placementGridPoint(*taken, design.library);
    m_movedBoard = draggedBoard(m_lastAt);
    emit changed();
}

void BoardEditor::warnWrongSide(const Board &board, const QSet<ObjectId> &ids)
{
    const QStringList wrong = partsOnWrongSide(board, m_document->design().library, ids);
    if (!wrong.isEmpty())
        emit alert(Alert::warning(tr("On the wrong side of a one-sided board") + QStringLiteral(": ")
                                      + wrong.join(QStringLiteral(", ")),
                                  QStringLiteral("wrongSide")));
}

void BoardEditor::deleteChosen()
{
    if (!m_active || m_dragging)
        return;
    // The locked ones stay, chosen.
    flashLocked();
    const Design &design = m_document->design();
    const Board &board = design.board;
    QSet<ObjectId> holes;
    for (const MountingHole &hole : board.holes) {
        if (m_chosen.contains(hole.id) && !hole.locked)
            holes.insert(hole.id);
    }
    QSet<ObjectId> parts;
    for (const Placement &placement : board.placements) {
        if (m_chosen.contains(placement.id) && !placement.locked)
            parts.insert(placement.id);
    }
    // The tracks of the parts and holes taken off go with them.
    const QSet<ObjectId> tracks = chosenTracks().unite(
        tracksOfPads(board, design.library, QSet<ObjectId>(parts).unite(holes)));
    const QSet<ObjectId> texts = chosenTexts();
    QSet<ObjectId> zones;
    for (const Zone &zone : board.zones) {
        if (m_chosen.contains(zone.id) && !zone.locked)
            zones.insert(zone.id);
    }
    if (holes.isEmpty() && parts.isEmpty() && tracks.isEmpty() && texts.isEmpty()
        && zones.isEmpty()) {
        if (!chosenPlacements().isEmpty())
            emit message(partLockedMessage());
        else if (!refuseHolesLocked())
            refuseZonesLocked();
        return;
    }
    // The parts stay chosen where they go; an Undo brings all back chosen.
    m_chosen.subtract(holes);
    m_chosen.subtract(tracks);
    m_chosen.subtract(texts);
    m_chosen.subtract(zones);
    const Board result = withPlacementsPacked(
        withoutZones(withoutBoardTexts(withoutTracks(withoutHoles(board, holes), tracks), texts),
                     zones),
        design.library, parts, design.project.boardGridStep);
    const Action action = !parts.isEmpty()    ? Action::MovePartsOff
                          : !holes.isEmpty()  ? Action::DeleteHoles
                          : !tracks.isEmpty() ? Action::DeleteTracks
                          : !texts.isEmpty()  ? Action::DeleteTexts
                                              : Action::DeleteZones;
    applyBoard(action, result,
               QSet<ObjectId>(holes).unite(parts).unite(tracks).unite(texts).unite(zones));
    emit changed();
}

void BoardEditor::deleteAllTracks()
{
    if (!m_active || m_dragging)
        return;
    const Board &board = m_document->design().board;
    if (board.tracks.isEmpty() && board.vias.isEmpty())
        return;
    m_chosen.subtract(chosenTracks());
    applyBoard(Action::DeleteAllTracks, withoutAnyTracks(board), {});
    emit changed();
}

bool BoardEditor::hasTrackStubs() const
{
    const Design &design = m_document->design();
    return !trackStubs(design.board, design.library, m_document->zoneFills()).isEmpty();
}

void BoardEditor::deleteTrackStubs()
{
    if (!m_active || m_dragging)
        return;
    const Design &design = m_document->design();
    const QSet<ObjectId> stubs = trackStubs(design.board, design.library, m_document->zoneFills());
    if (stubs.isEmpty())
        return;
    m_chosen.subtract(stubs);
    applyBoard(Action::DeleteTrackStubs, withoutTracks(design.board, stubs), stubs);
    emit changed();
}

QString BoardEditor::holdMessage(TrackHold hold, bool ofVia)
{
    if (ofVia) {
        // What is too near may be the via or a track on it.
        switch (hold) {
        case TrackHold::Short:
            return tr("The via or its track would come too near another net");
        case TrackHold::Hole:
            return tr("The via or its track would come too near a hole");
        case TrackHold::Edge:
            return tr("The via or its track would come too near the edge of the board");
        case TrackHold::Area:
            return tr("The via or its track would go into a keep-out area");
        case TrackHold::SmdPad:
            return tr("The solder of the SMD pad would run off into the via");
        case TrackHold::None:
        case TrackHold::Blocked:
            break;
        }
        return tr("The via cannot go further this way");
    }
    switch (hold) {
    case TrackHold::Short:
        return tr("The track would come too near another net");
    case TrackHold::Hole:
        return tr("The track would come too near a hole");
    case TrackHold::Edge:
        return tr("The track would come too near the edge of the board");
    case TrackHold::Area:
        return tr("The track would go into a keep-out area");
    case TrackHold::None:
    case TrackHold::SmdPad:
    case TrackHold::Blocked:
        break;
    }
    return tr("The track cannot go further this way");
}

Board BoardEditor::trackDragged(const QPointF &at, TrackHold *held) const
{
    const Design &design = m_document->design();
    if (m_dragTrackCorner >= 0) {
        // Shift: the two pieces straight to the corner, at any angle.
        const bool anyAngle =
            QGuiApplication::queryKeyboardModifiers().testFlag(Qt::ShiftModifier);
        return withTrackCornerMovedClear(design, m_dragTrack, m_dragTrackCorner == 1,
                                         m_canvas->snapped(at), anyAngle, m_canvas->gridStep(),
                                         held);
    }
    const Point cursor = m_canvas->snapped(at);
    const Point delta = cursor - m_canvas->snapped(m_pressAt);
    TrackHold stopped = TrackHold::None;
    const Board moved =
        withTrackPieceMovedClear(design, m_dragTrack, delta, m_canvas->gridStep(), &stopped);
    if (stopped != TrackHold::None) {
        // The mouse is past what stopped it: there, joined round that, when
        // there is room and a way.
        if (const std::optional<Board> joined = withTrackPieceMovedRound(
                design, m_dragTrack, delta, toMm(cursor), m_canvas->gridStep()))
            return *joined;
    }
    if (held != nullptr)
        *held = stopped;
    return moved;
}

void BoardEditor::spreadTracks()
{
    spreadTracksOf({});
}

void BoardEditor::spreadChosenTracks()
{
    const QSet<ObjectId> chosen = chosenTracks();
    if (!chosen.isEmpty())
        spreadTracksOf(chosen);
}

void BoardEditor::spreadTracksOf(const QSet<ObjectId> &ids)
{
    if (!m_active || m_dragging)
        return;
    const Design &design = m_document->design();
    const Board spread =
        withTracksSpread(design.board, design, design.project.boardGridStep, ids);
    if (spread == design.board) {
        emit message(tr("The tracks have no more room to take"));
        return;
    }
    applyBoard(Action::SpreadTracks, spread, {});
    emit changed();
}

ObjectId BoardEditor::menuTrack() const
{
    const QSet<ObjectId> chosen = chosenTracks();
    for (const ObjectId &id :
         tracksAt(m_document->design().board, m_menuAt,
                  m_canvas->pixelsToMm(CanvasView::HIT_PIXELS), trackSide())) {
        if (chosen.contains(id))
            return id;
    }
    return ObjectId();
}

bool BoardEditor::canAddMenuBend() const
{
    const Design &design = m_document->design();
    return withTrackBend(design.board, design.library, menuTrack(), m_menuAt,
                         m_canvas->gridStep())
        .has_value();
}

void BoardEditor::addMenuBend()
{
    if (!m_active || m_dragging)
        return;
    const Design &design = m_document->design();
    const ObjectId track = menuTrack();
    const std::optional<Board> bent =
        withTrackBend(design.board, design.library, track, m_menuAt, m_canvas->gridStep());
    if (!bent)
        return;
    dropChosen();
    // One part alone, so that where the bend is can be seen.
    m_chosen = {track};
    applyBoard(Action::AddBend, *bent, {track});
    emit changed();
}

bool BoardEditor::linksChosen() const
{
    const QList<WireLink> &links = m_document->design().board.links;
    return std::any_of(links.cbegin(), links.cend(),
                       [this](const WireLink &link) { return m_chosen.contains(link.id); });
}

void BoardEditor::replaceChosenLinks()
{
    if (!m_active || m_dragging)
        return;
    if (m_document->isReadOnly()) {
        emit message(Document::readOnlyMessage());
        return;
    }
    const Design &design = m_document->design();
    QSet<ObjectId> links;
    for (const WireLink &link : design.board.links) {
        if (m_chosen.contains(link.id))
            links.insert(link.id);
    }
    if (links.isEmpty())
        return;
    const std::optional<Board> board = withLinksAsTracks(design, links);
    if (!board) {
        emit message(tr("There is no way for a track there"));
        return;
    }
    m_chosen.subtract(links);
    applyBoard(Action::ReplaceLinks, *board, {});
    emit changed();
}

QSet<QString> BoardEditor::chosenNets() const
{
    QSet<QString> nets;
    const Board &board = m_document->design().board;
    const QSet<ObjectId> placements = chosenPlacements();
    for (const Placement &placement : board.placements) {
        if (placements.contains(placement.id)) {
            for (const QString &net : placement.padNets)
                nets.insert(net);
        }
    }
    const QSet<ObjectId> holes = chosenHoles();
    for (const MountingHole &hole : board.holes) {
        if (holes.contains(hole.id))
            nets.insert(hole.net);
    }
    const QSet<ObjectId> tracks = chosenTracks();
    for (const Track &track : board.tracks) {
        if (tracks.contains(track.id))
            nets.insert(track.net);
    }
    for (const Via &via : board.vias) {
        if (tracks.contains(via.id))
            nets.insert(via.net);
    }
    nets.remove(QString());
    return nets;
}

void BoardEditor::applyRouted(const Board &board)
{
    if (m_active && board != m_document->design().board)
        applyBoard(Action::Autoroute, board, {});
}

void BoardEditor::applyPlaced(const Board &board)
{
    if (m_active && board != m_document->design().board)
        applyBoard(Action::Autoplace, board, {});
}

QSet<QString> BoardEditor::litNets() const
{
    QSet<QString> nets;
    // The pads of the track's net while it is laid, and the net the mouse
    // stays on, unless tracks or vias are chosen: they stand out alone then,
    // the net named in the tip only.
    if (m_active && m_tool == Tool::Track && m_trackFrom && !m_trackNet.isEmpty())
        nets.insert(m_trackNet);
    if (!m_hoveredNet.isEmpty() && chosenTracks().isEmpty())
        nets.insert(m_hoveredNet);
    const QSet<ObjectId> chosen = chosenPlacements();
    for (const Placement &placement : m_document->design().board.placements) {
        if (!chosen.contains(placement.id))
            continue;
        for (const QString &net : placement.padNets)
            nets.insert(net);
    }
    return nets;
}

QString BoardEditor::joinedChosenNet() const
{
    const QSet<ObjectId> chosen = chosenTracks();
    if (chosen.isEmpty())
        return QString();
    const Design &design = m_document->design();
    const ObjectId any = *chosen.cbegin();
    if (joinedCopper(design.board, design.library, any) != chosen)
        return QString();
    if (const Track *track = findById(design.board.tracks, any))
        return track->net;
    if (const Via *via = findById(design.board.vias, any))
        return via->net;
    return QString();
}

QList<QLineF> BoardEditor::textGuides() const
{
    QList<QLineF> guides;
    const Board board = shownBoard();
    const QSet<ObjectId> chosen = chosenPlacements();
    const PlacementText alone = chosenText();
    for (const Placement &placement : board.placements) {
        for (const ComponentText text : {ComponentText::Designator, ComponentText::Value}) {
            const bool wanted = chosen.contains(placement.id)
                                || (alone.owner == placement.id
                                    && (alone.both || alone.text == text));
            if (wanted && !placementTextShown(placement, text).isEmpty())
                guides.append(QLineF(toMm(placement.at),
                                     toMm(placementTextPoint(placement, text))));
        }
    }
    // A wire link's designator from the middle of its wire.
    if (const WireLink *link = findById(board.links, alone.owner))
        guides.append(
            QLineF((toMm(link->from) + toMm(link->to)) / 2, toMm(linkTextPoint(*link))));
    return guides;
}

Board BoardEditor::shownBoard() const
{
    if (m_movedBoard)
        return *m_movedBoard;
    Board board = m_document->design().board;
    if (m_preview && !m_dragZone.isNull())
        board = withZoneCorners(board, m_dragZone, *m_preview);
    else if (m_preview)
        board.outline = *m_preview;
    // The copy at the cursor, as it would be put.
    if (m_active && m_tool == Tool::Paste)
        board = withPiece(board, placedPiece(m_floating, m_cursor));
    return board;
}

Board BoardEditor::chosenPiece() const
{
    const Board &board = m_document->design().board;
    const QSet<ObjectId> ids = chosenHoles().unite(chosenTexts());
    const Board piece = boardPiece(board, ids, Point());
    if (pieceIds(piece).isEmpty())
        return piece;
    return boardPiece(board, ids, m_canvas->snapped(boardPieceBounds(piece).center()));
}

void BoardEditor::copyChosen()
{
    if (!m_active || m_dragging || m_tool != Tool::Select)
        return;
    const Board piece = chosenPiece();
    if (pieceIds(piece).isEmpty()) {
        if (!m_chosen.isEmpty() || m_outlineChosen)
            emit message(tr("Only holes and texts are copied"));
        return;
    }
    m_clipboard = piece;
}

void BoardEditor::paste()
{
    if (m_active && !m_dragging && hasClipboard())
        startFloating(m_clipboard, Action::Paste);
}

void BoardEditor::duplicateChosen()
{
    if (!m_active || m_dragging || m_tool != Tool::Select)
        return;
    const Board piece = chosenPiece();
    if (pieceIds(piece).isEmpty()) {
        if (!m_chosen.isEmpty() || m_outlineChosen)
            emit message(tr("Only holes and texts are copied"));
        return;
    }
    startFloating(piece, Action::Duplicate);
}

void BoardEditor::startFloating(const Board &piece, Action action)
{
    m_valueEdit.close(true);
    chooseSelectTool();
    dropChosen();
    m_floating = piece;
    m_floatAction = action;
    m_tool = Tool::Paste;
    // Where the cursor is now, before it moves.
    m_cursor = Point{m_canvas->cursorX(), m_canvas->cursorY()};
    emit changed();
}

void BoardEditor::setSilkscreenShown(bool shown)
{
    m_silkscreenShown = shown;
    // What is chosen of the parts is not seen any more; the designator of a
    // wire link still is.
    if (!shown) {
        if (findById(m_document->design().board.links, m_chosenText.owner) == nullptr)
            m_chosenText = PlacementText();
        m_chosen.subtract(chosenPlacements());
        m_chosen.subtract(chosenTexts());
        emit changed();
    }
}

void BoardEditor::setTracksShown(bool shown)
{
    m_tracksShown = shown;
    if (!shown) {
        if (m_tool == Tool::Track)
            chooseSelectTool();
        m_chosen.subtract(chosenTracks());
        if (findById(m_document->design().board.links, m_chosenText.owner) != nullptr)
            m_chosenText = PlacementText();
        m_hoverTimer.stop();
        m_pendingNet.clear();
        setHoveredNet(QString());
    }
    emit changed();
}

void BoardEditor::setLinkWiresShown(bool shown)
{
    m_linkWiresShown = shown;
    if (!shown && findById(m_document->design().board.links, m_chosenText.owner) != nullptr)
        m_chosenText = PlacementText();
    emit changed();
}

void BoardEditor::setPadLabelsShown(bool shown)
{
    m_padLabelsShown = shown;
    const Placement *owner = findById(m_document->design().board.placements, m_chosenText.owner);
    if (owner != nullptr && !isTextSeen(*owner, ComponentText::Value)) {
        if (m_chosenText.text == ComponentText::Value)
            m_chosenText = PlacementText();
        else
            m_chosenText.both = false;
    }
    emit changed();
}

bool BoardEditor::isTextSeen(const Placement &placement, ComponentText text) const
{
    if (placementTextShown(placement, text).isEmpty())
        return false;
    return text == ComponentText::Designator || m_padLabelsShown || placement.showValue
           || placement.padLabel.isEmpty();
}

PlacementText BoardEditor::textUnder(const QPointF &at) const
{
    // The texts of parts hide with the silkscreen, the designators of wire
    // links with their wires and with the links.
    Board board = m_document->design().board;
    if (!m_silkscreenShown)
        board.placements.clear();
    if (!m_tracksShown || !m_linkWiresShown)
        board.links.clear();
    // The labels of wire pads on the screen only hide on their own.
    if (!m_padLabelsShown) {
        for (Placement &placement : board.placements) {
            if (!placement.showValue)
                placement.padLabel.clear();
        }
    }
    return placementTextAt(board, at);
}

ObjectId BoardEditor::placementUnder(const QPointF &at) const
{
    const Design &design = m_document->design();
    if (!m_silkscreenShown)
        return ObjectId();
    return placementAt(design.board, design.library, at);
}

ObjectId BoardEditor::holeUnder(const QPointF &at) const
{
    return holeAt(m_document->design().board, at,
                  m_canvas->pixelsToMm(CanvasView::HIT_PIXELS));
}

BoardLayerSet BoardEditor::shownSilkscreen() const
{
    BoardLayerSet shown;
    for (const BoardSide side : {BoardSide::Top, BoardSide::Bottom})
        shown.set(silkscreenLayer(side), m_silkscreenShown);
    return shown;
}

ObjectId BoardEditor::boardTextUnder(const QPointF &at) const
{
    return boardTextAt(m_document->design().board, at,
                       m_canvas->pixelsToMm(CanvasView::HIT_PIXELS), shownSilkscreen());
}

QList<ObjectId> BoardEditor::hitsUnder(const QPointF &at) const
{
    const Design &design = m_document->design();
    const double reach = m_canvas->pixelsToMm(CanvasView::HIT_PIXELS);
    QList<ObjectId> hits;
    const auto add = [&hits](const ObjectId &id) {
        if (!id.isNull() && !hits.contains(id))
            hits.append(id);
    };
    // Holes are drawn over the pads; texts of the board's own are the
    // author's, put where he takes them.
    add(holeUnder(at));
    add(boardTextUnder(at));
    QList<ObjectId> copper;
    if (m_tracksShown) {
        copper.append(viaAt(design.board, at, reach));
        copper.append(linkAt(design.board, at, reach));
        copper.append(tracksAt(design.board, at, reach, trackSide()));
        if (m_linkWiresShown)
            copper.append(linkWireAt(design.board, at, reach));
    }
    const ObjectId placement = placementUnder(at);
    // The pads of parts are the parts', before the copper on them; only a
    // stub lying on a pad comes first, and with the part hidden the copper
    // stays out.
    if (padAt(design.board, design.library, at, 0)) {
        if (m_tracksShown) {
            const QSet<ObjectId> stubs = stubsOnPads(design.board, design.library, reach);
            for (const ObjectId &id : copper) {
                if (stubs.contains(id))
                    add(id);
            }
        }
        if (placement.isNull())
            return hits;
        add(placement);
    }
    for (const ObjectId &id : copper)
        add(id);
    add(placement);
    return hits;
}

bool BoardEditor::pressChoosable(const QPointF &at, bool adding, bool joined)
{
    const Design &design = m_document->design();
    const PlacementText text = textUnder(at);
    // Ctrl on a text of the part whose text is chosen: that text alone is
    // added or taken away. Any other takes its part, below.
    if (adding && !joined && !text.isNull() && text.owner == m_chosenText.owner
        && findById(design.board.placements, text.owner) != nullptr) {
        m_chosenText = textToggled(m_chosenText, text);
        return true;
    }
    if (!text.isNull() && !adding) {
        m_chosen.clear();
        m_outlineChosen = false;
        // Shift takes both texts of a part; a drag by either of them then
        // moves both, a click takes one alone.
        const bool again = m_chosenText.both && m_chosenText.owner == text.owner;
        const Placement *owner = findById(design.board.placements, text.owner);
        m_chosenText = text;
        m_chosenText.both = (joined || again) && owner != nullptr
                            && isTextSeen(*owner, otherText(text.text));
        m_narrowText = m_chosenText.both && !joined;
        m_dragText = true;
        m_dragAnchor = placementTextPoint(design.board, text);
        return true;
    }
    const QList<ObjectId> hits = hitsUnder(at);
    if (hits.isEmpty())
        return false;
    // Of what lies there, the one chosen is taken again.
    ObjectId hit = hits.first();
    if (!adding && !joined) {
        const auto chosen = std::find_if(hits.cbegin(), hits.cend(), [this](const ObjectId &id) {
            return m_chosen.contains(id);
        });
        if (chosen != hits.cend())
            hit = *chosen;
    }
    // Clicked again where it was taken, chosen alone: the click goes on to
    // what lies under it (release()).
    if (!adding && !joined && hits.size() > 1 && m_chosen == QSet<ObjectId>{hit}
        && !m_outlineChosen && m_lastClickAt
        && QLineF(*m_lastClickAt, at).length()
               <= m_canvas->pixelsToMm(QApplication::startDragDistance()))
        m_clickHits = hits;
    const ObjectId hole =
        findById(design.board.holes, hit) != nullptr ? hit : ObjectId();
    const ObjectId copper = isCopper(design.board, hit) ? hit : ObjectId();
    // A piece of track or a via is dragged alone.
    if (!copper.isNull()) {
        m_chosenText = PlacementText();
        // With Shift, all the copper joined to it.
        const QSet<ObjectId> taken =
            joined ? joinedCopper(design.board, design.library, copper) : QSet<ObjectId>{copper};
        if (adding) {
            if (m_chosen.contains(copper))
                m_chosen.subtract(taken);
            else
                m_chosen.unite(taken);
        } else if (joined || !m_chosen.contains(copper)) {
            m_chosen = taken;
            m_outlineChosen = false;
        }
        // A piece of track is dragged across itself, or by a corner taken
        // near it.
        if (!adding && !joined && findById(design.board.tracks, copper) != nullptr) {
            m_dragTrack = copper;
            const Track &track = *findById(design.board.tracks, copper);
            const double near = m_canvas->pixelsToMm(CanvasView::END_PIXELS);
            for (const bool atTo : {false, true}) {
                const Point end = atTo ? track.to : track.from;
                if (QLineF(at, toMm(end)).length() <= near
                    && !cornerNeighbour(design.board, design.library, copper, atTo).isNull())
                    m_dragTrackCorner = atTo ? 1 : 0;
            }
        }
        const Via *via = findById(design.board.vias, copper);
        if (!adding && !joined && via != nullptr) {
            m_dragVia = copper;
            m_dragAnchor = via->at;
        }
        // A wire link is dragged whole, with what else is chosen, by the
        // end taken or the one nearer its wire taken, which lands on the
        // grid; the tracks on its pads stretch after it.
        if (!adding && !joined) {
            if (const WireLink *link = findById(design.board.links, copper)) {
                m_dragPlacements = true;
                m_dragTaken = copper;
                m_dragAnchor = QLineF(at, toMm(link->from)).length()
                                       <= QLineF(at, toMm(link->to)).length()
                                   ? link->from
                                   : link->to;
            }
        }
        return true;
    }
    m_chosenText = PlacementText();
    if (adding) {
        if (m_chosen.contains(hit))
            m_chosen.remove(hit);
        else
            m_chosen.insert(hit);
        return true;
    }
    if (!m_chosen.contains(hit)) {
        m_chosen = {hit};
        m_outlineChosen = false;
    }
    m_dragPlacements = true;
    m_dragTaken = hit;
    if (!hole.isNull())
        m_dragAnchor = findById(design.board.holes, hit)->at;
    else if (const BoardGraphic *text = findById(design.board.graphics, hit))
        m_dragAnchor = text->graphic.a;
    else
        m_dragAnchor = placementGridPoint(*findById(design.board.placements, hit), design.library);
    return true;
}

Board BoardEditor::draggedBoard(const QPointF &at, TrackHold *held) const
{
    const Board &board = m_dragBase;
    // What was taken lands on the grid, wherever it stood before.
    const Point delta = m_canvas->snapped(toMm(m_dragAnchor) + (at - m_pressAt)) - m_dragAnchor;
    if (m_dragText)
        return withPlacementTextMoved(board, m_chosenText, delta);
    if (!m_dragTrack.isNull())
        return trackDragged(at, held);
    if (!m_dragVia.isNull())
        return withViaMovedClear(m_document->design(), m_dragVia, m_dragAnchor + delta,
                                 m_canvas->gridStep(), held);
    Board moved = withPlacementsMoved(board, chosenPlacements(), delta);
    moved = withHolesMoved(moved, chosenHoles(), delta);
    moved = withBoardTextsMoved(moved, chosenTexts(), delta);
    moved = withZonesMoved(moved, chosenZones(), delta);
    if (outlineChosen() && !isOutlineLocked())
        moved.outline = outlineMoved(board.outline, delta);
    // The tracks and vias chosen go along whole, unless a part or a hole
    // chosen is locked and stays (a locked outline staying holds nothing);
    // the tracks on the pads moved stretch after them.
    const bool lockedChosen =
        std::any_of(board.placements.cbegin(), board.placements.cend(),
                       [this](const Placement &placement) {
                           return placement.locked && m_chosen.contains(placement.id);
                       })
        || std::any_of(board.holes.cbegin(), board.holes.cend(), [this](const MountingHole &hole) {
               return hole.locked && m_chosen.contains(hole.id);
           });
    const QSet<ObjectId> carried = lockedChosen ? QSet<ObjectId>() : chosenTracks();
    moved = withTracksMoved(moved, carried, delta);
    const Design &design = m_document->design();
    // One stretched onto copper of another net goes back to the ratsnest.
    return withoutShortingStretches(
        design.board, withTracksFollowingPads(board, moved, design.library, carried), design);
}

void BoardEditor::dropChosen()
{
    m_outlineChosen = false;
    m_chosen.clear();
    m_chosenText = PlacementText();
}

void BoardEditor::chooseOutline()
{
    chooseSelectTool();
    dropChosen();
    m_outlineChosen = !outline().isEmpty();
    emit changed();
}

QList<OutlineCorner> BoardEditor::draggedCorners() const
{
    if (m_dragZone.isNull())
        return outline();
    const Zone *zone = findById(m_document->design().board.zones, m_dragZone);
    return zone != nullptr ? sharpOutline(zone->points) : QList<OutlineCorner>();
}

ZoneEdge BoardEditor::zoneCornerUnder(const QPointF &at) const
{
    const Board &board = m_document->design().board;
    return zoneCornerAt(board, at, m_canvas->pixelsToMm(CanvasView::END_PIXELS), m_chosen,
                        board.copper);
}

ZoneEdge BoardEditor::zoneSideUnder(const QPointF &at) const
{
    const Board &board = m_document->design().board;
    return zoneSideAt(board, at, m_canvas->pixelsToMm(CanvasView::HIT_PIXELS), m_chosen,
                      board.copper);
}

void BoardEditor::pressZone(const ZoneEdge &edge, bool adding)
{
    m_chosenText = PlacementText();
    m_outlineChosen = false;
    if (adding) {
        // Only chosen or taken away: nothing is dragged.
        if (m_chosen.contains(edge.zone))
            m_chosen.remove(edge.zone);
        else
            m_chosen.insert(edge.zone);
        m_pressed = false;
        emit changed();
        return;
    }
    if (!m_chosen.contains(edge.zone))
        m_chosen = {edge.zone};
    m_dragZone = edge.zone;
    m_dragCorner = edge.corner;
    m_dragSide = edge.side;
    if (m_dragSide >= 0) {
        const QList<OutlineCorner> corners = draggedCorners();
        const int count = int(corners.size());
        const QPointF start = toMm(corners.at(m_dragSide).at);
        const QPointF end = toMm(corners.at((m_dragSide + 1) % count).at);
        m_dragSideEnd = QLineF(m_pressAt, end).length() < QLineF(m_pressAt, start).length();
    }
    setLit(m_dragCorner, m_dragSide, m_dragZone);
    emit changed();
}

void BoardEditor::press(const QPointF &at, bool adding, bool joined)
{
    if (!m_active)
        return;
    m_valueEdit.close(true);
    switch (m_tool) {
    case Tool::Outline:
    case Tool::Zone:
    case Tool::KeepOut:
    case Tool::Slot:
    case Tool::CutOut:
        outlineClick(m_canvas->snapped(at));
        return;
    case Tool::Hole:
        placeHole(m_canvas->snapped(at));
        return;
    case Tool::Track:
        trackClick(at);
        return;
    case Tool::Paste: {
        const Board placed = placedPiece(m_floating, m_canvas->snapped(at));
        const QSet<ObjectId> ids = pieceIds(placed);
        chooseSelectTool();
        applyBoard(m_floatAction, withPiece(m_document->design().board, placed), ids);
        m_chosen = ids;
        m_floatPut.start();
        emit changed();
        return;
    }
    case Tool::Measure: {
        const Point point = measurePoint(at);
        // A new measurement after one is done.
        if (!m_measureFrom || m_measureTo) {
            m_measureFrom = point;
            m_measureTo.reset();
        } else {
            m_measureTo = point;
        }
        emit changed();
        return;
    }
    case Tool::Select:
        break;
    }
    dropDrag();
    m_clickHits.clear();
    m_narrowText = false;
    m_lockTold = false;
    m_pressed = true;
    m_pressAt = at;
    m_lastAt = at;
    m_pressGrid = m_canvas->snapped(at);
    m_dragBase = m_document->design().board;
    // A corner of a copper area chosen comes before the outline's, which
    // comes before the others' unless it is locked, as hoverMouse() lights
    // them.
    const ZoneEdge zoneCorner = zoneCornerUnder(at);
    const bool chosenCorner = !zoneCorner.isNull() && m_chosen.contains(zoneCorner.zone);
    const bool outlineFirst = !isOutlineLocked();
    if (!chosenCorner && (outlineFirst || zoneCorner.isNull()))
        m_dragCorner =
            outlineCornerAt(outline(), at, m_canvas->pixelsToMm(CanvasView::END_PIXELS));
    if (m_dragCorner < 0 && !zoneCorner.isNull()) {
        pressZone(zoneCorner, adding);
        return;
    }
    // A placement, its text or a hole lies over the sides of the outline
    // and of the copper areas.
    if (m_dragCorner < 0 && pressChoosable(at, adding, joined)) {
        emit changed();
        return;
    }
    const ZoneEdge zoneSide = m_dragCorner < 0 ? zoneSideUnder(at) : ZoneEdge();
    if (!zoneSide.isNull() && m_chosen.contains(zoneSide.zone)) {
        pressZone(zoneSide, adding);
        return;
    }
    if (m_dragCorner < 0 && (outlineFirst || zoneSide.isNull()))
        m_dragSide = outlineSideAt(outline(), at, m_canvas->pixelsToMm(CanvasView::HIT_PIXELS));
    if (m_dragSide < 0 && m_dragCorner < 0 && !zoneSide.isNull()) {
        pressZone(zoneSide, adding);
        return;
    }
    if (m_dragSide >= 0) {
        const int count = int(outline().size());
        const QPointF start = toMm(outline().at(m_dragSide).at);
        const QPointF end = toMm(outline().at((m_dragSide + 1) % count).at);
        m_dragSideEnd = QLineF(at, end).length() < QLineF(at, start).length();
    }
    const bool onOutline = m_dragCorner >= 0 || m_dragSide >= 0;
    m_dragWhole = onOutline && outlineChosen();
    m_chosenText = PlacementText();
    if (m_dragWhole) {
        // The outline chosen whole goes with the placements chosen.
        m_dragPlacements = true;
        m_dragAnchor = m_pressGrid;
    } else if (!adding) {
        m_outlineChosen = false;
        m_chosen.clear();
    }
    // On the empty board a drag draws a frame.
    m_pressEmpty = !onOutline;
    m_frameAdding = adding;
    setLit(m_dragCorner, m_dragSide);
    emit changed();
}

void BoardEditor::move(const QPointF &at)
{
    if (!m_active)
        return;
    const bool takes = m_dragPlacements || m_dragText || dragsCopper();
    if (!m_pressed || (!takes && !m_pressEmpty && m_dragCorner < 0 && m_dragSide < 0))
        return;
    if (!m_dragging) {
        if (QLineF(at, m_pressAt).length()
            < m_canvas->pixelsToMm(QApplication::startDragDistance()))
            return;
        if (m_pressEmpty) {
            m_dragging = true;
            m_framing = true;
        } else if (takes) {
            // Nothing taken may move: say why, once.
            const bool outlineGoes = outlineChosen() && !isOutlineLocked();
            const QSet<ObjectId> placements = chosenPlacements();
            const bool placementsGo =
                !placements.isEmpty()
                && !arePlacementsLocked(m_document->design().board, placements);
            const QSet<ObjectId> holes = chosenHoles();
            const bool holesGo =
                !holes.isEmpty() && !areHolesLocked(m_document->design().board, holes);
            const QSet<ObjectId> zones = chosenZones();
            const bool zonesGo =
                !zones.isEmpty() && !areZonesLocked(m_document->design().board, zones);
            if (!m_dragText && !dragsCopper() && !outlineGoes && !placementsGo && !holesGo
                && !linksChosen() && chosenTexts().isEmpty() && !zonesGo) {
                if (!m_lockTold) {
                    flashLocked();
                    if (!placements.isEmpty())
                        emit message(partLockedMessage());
                    else if (!refuseHolesLocked() && !refuseZonesLocked())
                        refuseLocked();
                }
                m_lockTold = true;
                return;
            }
            // The locked ones chosen stay behind.
            if (!m_dragText && !dragsCopper())
                flashLocked();
            m_dragging = true;
        } else if (m_dragZone.isNull() && isOutlineLocked()) {
            if (!m_lockTold)
                refuseLocked();
            m_lockTold = true;
            return;
        } else if (!m_dragZone.isNull()
                   && areZonesLocked(m_document->design().board, {m_dragZone})) {
            if (!m_lockTold) {
                m_lockFlash.flash({m_dragZone});
                emit message(zoneLockedMessage());
            }
            m_lockTold = true;
            return;
        }
        if (!takes && !m_pressEmpty) {
            m_dragging = true;
            m_preview = draggedCorners();
        }
    }
    if (m_framing) {
        m_frame = QRectF(m_pressAt, at).normalized();
        emit changed();
        return;
    }
    if (takes) {
        // A piece of track goes by the grid: the same point, the same board.
        if (!m_dragTrack.isNull() && m_dragTrackCorner < 0 && m_movedBoard
            && m_canvas->snapped(at) == m_canvas->snapped(m_lastAt)) {
            m_lastAt = at;
            return;
        }
        m_lastAt = at;
        TrackHold held = TrackHold::None;
        const Board moved = draggedBoard(at, &held);
        // Why a track or a via stops short of the mouse, each reason once a drag.
        if (held != TrackHold::None && !m_trackHoldsTold.contains(held)) {
            m_trackHoldsTold.append(held);
            emit message(holdMessage(held, !m_dragVia.isNull()));
        }
        if (!m_movedBoard || *m_movedBoard != moved) {
            m_movedBoard = moved;
            emit changed();
        }
        return;
    }
    // Where the outline would go wrong, it stays as it was last right.
    const Point cursor = m_canvas->snapped(at);
    const QList<OutlineCorner> corners = draggedCorners();
    std::optional<QList<OutlineCorner>> moved;
    if (m_dragCorner >= 0)
        moved = withOutlineCornerMoved(corners, m_dragCorner, cursor);
    else
        moved = withOutlineSideMoved(corners, m_dragSide, cursor - m_pressGrid);
    if (moved && *moved != *m_preview) {
        m_preview = moved;
        emit changed();
    }
}

void BoardEditor::release(const QPointF &at)
{
    if (!m_active)
        return;
    if (m_framing) {
        const Design &design = m_document->design();
        const QSet<ObjectId> inside = (m_silkscreenShown
                                           ? placementsInside(design.board, design.library, m_frame)
                                           : QSet<ObjectId>())
                                          .unite(holesInside(design.board, m_frame))
                                          .unite(boardTextsInside(design.board, m_frame,
                                                                  shownSilkscreen()))
                                          .unite(m_tracksShown ? tracksInside(design.board, m_frame)
                                                               : QSet<ObjectId>())
                                          .unite(zonesInside(design.board, m_frame));
        if (m_frameAdding)
            m_chosen.unite(inside);
        else
            m_chosen = inside;
        dropDrag();
        emit changed();
        return;
    }
    if (m_movedBoard && dragsCopper()) {
        // What the preview shows, which stopped clear of what holds it; the
        // check guards against the two rules drifting apart.
        const Board moved = *m_movedBoard;
        const Design &design = m_document->design();
        const bool ofVia = !m_dragVia.isNull();
        const ObjectId taken = ofVia ? m_dragVia : m_dragTrack;
        QSet<ObjectId> touched = changedTracks(design.board, moved);
        if (ofVia)
            touched.insert(taken);
        dropDrag();
        const TrackHold held = moveHold(design.board, moved, design);
        if (held != TrackHold::None)
            emit message(holdMessage(held, ofVia));
        else if (moved != design.board)
            applyBoard(ofVia ? Action::MoveVia : Action::MoveTrack,
                       withTracksByHand(moved, touched), {taken});
        emit changed();
        return;
    }
    if (m_movedBoard) {
        const Board moved = *m_movedBoard;
        const QSet<ObjectId> ids = chosenPlacements();
        const QSet<ObjectId> holes = chosenHoles();
        const QSet<ObjectId> texts = chosenTexts();
        const QSet<ObjectId> zones = chosenZones();
        const bool linkText =
            m_dragText && findById(m_document->design().board.links, m_chosenText.owner);
        const Action action = linkText           ? Action::MoveLinkText
                              : m_dragText       ? Action::MovePartText
                              : !ids.isEmpty()   ? Action::MoveParts
                              : !holes.isEmpty() ? Action::MoveHoles
                              : linksChosen()    ? Action::MoveLinks
                              : !texts.isEmpty() ? Action::MoveTexts
                              : !zones.isEmpty() ? Action::MoveZones
                                                 : Action::MoveOutline;
        const QSet<ObjectId> touched =
            m_dragText ? QSet<ObjectId>{m_chosenText.owner}
                       : QSet<ObjectId>(ids).unite(holes).unite(chosenTracks()).unite(texts).unite(
                             zones);
        const QSet<ObjectId> movedHoles = m_dragText ? QSet<ObjectId>() : holes;
        dropDrag();
        // Holes dragged with a ring onto copper of another net stay.
        if (moved != m_document->design().board
            && (movedHoles.isEmpty() || !refuseRingsTooNear(moved, movedHoles)))
            applyBoard(action, moved, touched);
        emit changed();
        return;
    }
    const std::optional<QList<OutlineCorner>> moved = m_dragging ? m_preview : std::nullopt;
    const ObjectId zone = m_dragZone;
    const bool clicked = m_pressed && !m_dragging;
    if (clicked && m_narrowText)
        m_chosenText.both = false;
    m_narrowText = false;
    if (!zone.isNull()) {
        const bool corner = m_dragCorner >= 0;
        const QList<OutlineCorner> was = draggedCorners();
        dropDrag();
        if (moved && *moved != was)
            applyBoard(corner ? Action::MoveZoneCorner : Action::MoveZoneSide,
                       withZoneCorners(m_document->design().board, zone, *moved), {zone});
        m_lastClickAt.reset();
        emit changed();
        return;
    }
    const Action action = m_dragCorner >= 0 ? Action::MoveCorner : Action::MoveSide;
    dropDrag();
    if (moved && *moved != outline())
        apply(action, *moved);
    // A click again on the one chosen chooses the next lying there.
    if (clicked && !m_clickHits.isEmpty() && m_chosen.size() == 1) {
        const qsizetype taken = m_clickHits.indexOf(*m_chosen.cbegin());
        if (taken >= 0) {
            m_chosen = {m_clickHits.at((taken + 1) % m_clickHits.size())};
            m_chosenText = PlacementText();
        }
    }
    m_clickHits.clear();
    m_lastClickAt = clicked ? std::optional<QPointF>(at) : std::nullopt;
    emit changed();
}

void BoardEditor::doubleClick(const QPointF &at)
{
    if (!m_active)
        return;
    // The first click of the two laid the track there: it ends.
    if (m_tool == Tool::Track) {
        m_trackFrom.reset();
        m_linkFrom.reset();
        emit changed();
        return;
    }
    // The first click of the two set a corner there: the outline or the
    // copper area closes.
    if (closeOutline())
        return;
    if (m_tool != Tool::Select) {
        press(at);
        return;
    }
    // The second click of the one that put a copy.
    if (m_floatPut.isValid() && m_floatPut.elapsed() < QApplication::doubleClickInterval())
        return;
    // A text of the board's own is typed again in place.
    const ObjectId text = boardTextUnder(at);
    if (!text.isNull()) {
        dropChosen();
        m_chosen = {text};
        editText(text);
        emit changed();
        return;
    }
    // A track off the pads chooses the whole of it.
    const Design &design = m_document->design();
    if (m_tracksShown && !padAt(design.board, design.library, at, 0)) {
        const ObjectId track = trackAt(design.board, at,
                                       m_canvas->pixelsToMm(CanvasView::HIT_PIXELS), trackSide());
        if (!track.isNull()) {
            dropChosen();
            m_chosen = trackRun(design.board, design.library, track);
            emit changed();
            return;
        }
    }
    const int corner =
        outlineCornerAt(outline(), at, m_canvas->pixelsToMm(CanvasView::END_PIXELS));
    if (corner >= 0) {
        if (!refuseLocked())
            editRadius(corner);
        return;
    }
    if (outlineSideAt(outline(), at, m_canvas->pixelsToMm(CanvasView::HIT_PIXELS)) >= 0)
        chooseOutline();
}

void BoardEditor::chooseAll()
{
    if (!m_active)
        return;
    chooseSelectTool();
    dropChosen();
    m_outlineChosen = !outline().isEmpty();
    for (const Placement &placement : m_document->design().board.placements)
        m_chosen.insert(placement.id);
    for (const MountingHole &hole : m_document->design().board.holes)
        m_chosen.insert(hole.id);
    // Hidden or not: hiding only takes them out of sight for a while.
    for (const Track &track : m_document->design().board.tracks)
        m_chosen.insert(track.id);
    for (const Via &via : m_document->design().board.vias)
        m_chosen.insert(via.id);
    for (const WireLink &link : m_document->design().board.links)
        m_chosen.insert(link.id);
    for (const Zone &zone : m_document->design().board.zones)
        m_chosen.insert(zone.id);
    QSet<ObjectId> graphics;
    for (const BoardGraphic &item : m_document->design().board.graphics)
        graphics.insert(item.id);
    m_chosen.unite(boardTextsOf(m_document->design().board, graphics));
    emit changed();
}

BoardEditor::MenuTarget BoardEditor::chooseForMenu(const QPointF &at)
{
    m_menuCorner = -1;
    m_menuHole = ObjectId();
    m_menuAt = at;
    if (!m_active || m_tool != Tool::Select)
        return MenuTarget::None;
    const Design &design = m_document->design();
    // A text stands for its placement, a wire link's designator for its
    // link; else of what lies there the one chosen is taken.
    const PlacementText text = textUnder(at);
    ObjectId hit = text.owner;
    if (hit.isNull()) {
        const QList<ObjectId> hits = hitsUnder(at);
        const auto chosen = std::find_if(hits.cbegin(), hits.cend(), [this](const ObjectId &id) {
            return m_chosen.contains(id);
        });
        hit = chosen != hits.cend() ? *chosen : hits.value(0);
    }
    if (!hit.isNull()) {
        if (!m_chosen.contains(hit)) {
            dropChosen();
            m_chosen = {hit};
        }
        const bool hole = findById(design.board.holes, hit) != nullptr;
        m_menuHole = hole ? hit : ObjectId();
        emit changed();
        if (hole)
            return MenuTarget::Hole;
        if (findById(design.board.graphics, hit) != nullptr) {
            m_typedText = hit;
            return MenuTarget::Text;
        }
        return isCopper(design.board, hit) ? MenuTarget::Track : MenuTarget::Placement;
    }
    // A copper area chosen comes before the outline, the outline before
    // the other areas, as for a press.
    ZoneEdge zone = zoneCornerUnder(at);
    if (zone.isNull())
        zone = zoneSideUnder(at);
    const auto menuOnZone = [this, &zone] {
        if (!m_chosen.contains(zone.zone)) {
            dropChosen();
            m_chosen = {zone.zone};
        }
        emit changed();
        return MenuTarget::Zone;
    };
    if (!zone.isNull() && m_chosen.contains(zone.zone))
        return menuOnZone();
    m_menuCorner = outlineCornerAt(outline(), at, m_canvas->pixelsToMm(CanvasView::END_PIXELS));
    const bool side =
        m_menuCorner < 0
        && outlineSideAt(outline(), at, m_canvas->pixelsToMm(CanvasView::HIT_PIXELS)) >= 0;
    // Inside a copper area, off everything else: the area.
    if (m_menuCorner < 0 && !side && zone.isNull()) {
        const Board &board = m_document->design().board;
        zone.zone = zoneAt(board, at, board.copper);
    }
    if (m_menuCorner < 0 && !side)
        return zone.isNull() ? MenuTarget::None : menuOnZone();
    if (!outlineChosen())
        chooseOutline();
    return m_menuCorner >= 0 ? MenuTarget::Corner : MenuTarget::Side;
}

namespace {

// What 'property' gives for every item of 'ids' in 'items', when it gives
// the same for all of them; nothing otherwise, or when none is there.
template <typename Item, typename Property>
auto commonOf(const QList<Item> &items, const QSet<ObjectId> &ids, Property property)
    -> std::optional<decltype(property(std::declval<const Item &>()))>
{
    std::optional<decltype(property(std::declval<const Item &>()))> common;
    for (const Item &item : items) {
        if (!ids.contains(item.id))
            continue;
        const auto value = property(item);
        if (common && *common != value)
            return std::nullopt;
        common = value;
    }
    return common;
}

} // namespace

std::optional<QString> BoardEditor::chosenZonesNet() const
{
    return commonOf(m_document->design().board.zones, chosenZones(),
                    [](const Zone &zone) { return zone.net; });
}

std::optional<CopperSides> BoardEditor::chosenZonesSides() const
{
    return commonOf(m_document->design().board.zones, chosenZones(),
                    [](const Zone &zone) { return zone.sides; });
}

std::optional<ZoneKind> BoardEditor::chosenZonesKind() const
{
    return commonOf(m_document->design().board.zones, chosenZones(),
                    [](const Zone &zone) { return zone.kind; });
}

void BoardEditor::setChosenZonesNet(const QString &net)
{
    const QSet<ObjectId> ids = chosenZones();
    const Board &board = m_document->design().board;
    const Board result = withZonesNet(board, ids, net);
    if (result != board)
        applyBoard(Action::ZoneNet, result, ids);
}

void BoardEditor::setChosenZonesSides(CopperSides sides)
{
    const QSet<ObjectId> ids = chosenZones();
    const Board &board = m_document->design().board;
    const Board result = withZonesSides(board, ids, sides);
    if (result != board)
        applyBoard(chosenZonesKind() == ZoneKind::KeepOut ? Action::KeepOutSides
                                                          : Action::ZoneSide,
                   result, ids);
}

Coord BoardEditor::chosenTracksWidth() const
{
    return commonOf(m_document->design().board.tracks, chosenTracks(),
                    [](const Track &track) { return track.width; })
        .value_or(0);
}

void BoardEditor::setChosenTracksWidth(Coord width)
{
    const QSet<ObjectId> ids = chosenTracks();
    const Board &board = m_document->design().board;
    const Board changedBoard = withTracksWidth(board, ids, width);
    if (width > 0 && changedBoard != board)
        applyBoard(Action::TrackWidth, withTracksByHand(changedBoard, ids), ids);
}

void BoardEditor::setChosenTracksSide(BoardSide side)
{
    const QSet<ObjectId> ids = chosenTracks();
    const Board &board = m_document->design().board;
    const Board changedBoard = withTracksSide(board, ids, side);
    if (changedBoard != board)
        applyBoard(Action::TrackSide, withTracksByHand(changedBoard, ids), ids);
}

void BoardEditor::editMenuTrackWidth()
{
    // A line still open keeps what it holds for its own tracks.
    m_valueEdit.close(true);
    const QSet<ObjectId> ids = chosenTracks();
    const Board &board = m_document->design().board;
    const auto first = std::find_if(board.tracks.cbegin(), board.tracks.cend(),
                                    [&ids](const Track &track) { return ids.contains(track.id); });
    if (first == board.tracks.cend())
        return;
    m_typed = Typed::TrackWidth;
    const Coord width = chosenTracksWidth();
    m_valueEdit.open(formatMmShort(width != 0 ? width : first->width), QRectF(m_menuAt, QSizeF(0, 0)));
}

void BoardEditor::placeMenuText()
{
    m_valueEdit.close(true);
    if (!m_active)
        return;
    m_typed = Typed::NewText;
    m_newTextAt = m_canvas->snapped(m_menuAt);
    m_valueEdit.open(offeredBoardText(m_document->titleBlockShown()),
                     QRectF(toMm(m_newTextAt), QSizeF(0, 0)), TEXT_EDIT_LETTERS);
}

void BoardEditor::editMenuText()
{
    editText(m_typedText);
}

void BoardEditor::editText(const ObjectId &id)
{
    // A line still open keeps what it holds for its own text.
    m_valueEdit.close(true);
    const BoardGraphic *item = findById(m_document->design().board.graphics, id);
    if (item == nullptr)
        return;
    m_typed = Typed::Text;
    m_typedText = id;
    m_valueEdit.open(item->graphic.text, QRectF(toMm(item->graphic.a), QSizeF(0, 0)),
                     TEXT_EDIT_LETTERS);
}

void BoardEditor::textTyped(Typed typed, const QString &text)
{
    const QString typedText = text.trimmed();
    if (typedText.isEmpty()) {
        emit message(tr("Type the text"));
        return;
    }
    const Board &board = m_document->design().board;
    if (typed == Typed::Text) {
        const BoardGraphic *item = findById(board.graphics, m_typedText);
        if (item != nullptr && item->graphic.text != typedText)
            applyBoard(Action::EditText, withBoardText(board, m_typedText, typedText),
                       {m_typedText});
        return;
    }
    const BoardSide side =
        board.copper == CopperSides::Both ? trackSide() : BoardSide::Top;
    const BoardGraphic item = newBoardText(m_newTextAt, typedText, m_textHeight, side);
    Board result = board;
    result.graphics.append(item);
    dropChosen();
    m_chosen = {item.id};
    applyBoard(Action::PlaceText, result, {item.id});
    emit changed();
}

Coord BoardEditor::chosenTextsHeight() const
{
    return commonOf(m_document->design().board.graphics, chosenTexts(),
                    [](const BoardGraphic &item) { return item.graphic.height; })
        .value_or(0);
}

void BoardEditor::setChosenTextsHeight(Coord height)
{
    m_textHeight = height;
    const QSet<ObjectId> ids = chosenTexts();
    const Board &board = m_document->design().board;
    const Board result = withBoardTextsHeight(board, ids, height);
    if (result != board)
        applyBoard(Action::TextHeight, result, ids);
}

void BoardEditor::editMenuTextHeight()
{
    m_valueEdit.close(true);
    const BoardGraphic *item = findById(m_document->design().board.graphics, m_typedText);
    if (item == nullptr || chosenTexts().isEmpty())
        return;
    m_typed = Typed::TextHeight;
    const Coord height = chosenTextsHeight();
    m_valueEdit.open(formatMmShort(height != 0 ? height : item->graphic.height),
                     QRectF(m_menuAt, QSizeF(0, 0)));
}

std::optional<BoardSide> BoardEditor::chosenTextsSide() const
{
    return commonOf(m_document->design().board.graphics, chosenTexts(),
                    [](const BoardGraphic &item) { return item.side; });
}

void BoardEditor::setChosenTextsSide(BoardSide side)
{
    const QSet<ObjectId> ids = chosenTexts();
    const Board &board = m_document->design().board;
    const Board result = withBoardTextsSide(board, ids, side);
    if (result != board)
        applyBoard(Action::TextSide, result, ids);
}

void BoardEditor::hoverNet(const QPointF &at)
{
    const Design &design = m_document->design();
    // Only the copper shown: hidden tracks and vias light nothing.
    const double reach = m_canvas->pixelsToMm(CanvasView::HIT_PIXELS);
    const std::optional<CopperPoint> copper =
        m_tracksShown ? copperAt(design.board, design.library, at, reach)
                      : copperAt(withoutAnyTracks(design.board), design.library, at, reach);
    const QString net = copper ? copper->net : QString();
    if (!net.isEmpty() && net == m_hoveredNet) {
        // Shown again after it went out by itself or with a click.
        QToolTip::showText(QCursor::pos(), net, m_canvas->viewport());
        return;
    }
    // Off the net lit: it goes out at once, and the next waits its time.
    setHoveredNet(QString());
    if (net.isEmpty()) {
        m_hoverTimer.stop();
        m_pendingNet.clear();
    } else if (net != m_pendingNet) {
        m_pendingNet = net;
        m_hoverTimer.start();
    }
}

void BoardEditor::setHoveredNet(const QString &net)
{
    if (net == m_hoveredNet)
        return;
    m_hoveredNet = net;
    if (net.isEmpty())
        QToolTip::hideText();
    else
        QToolTip::showText(QCursor::pos(), net, m_canvas->viewport());
    emit changed();
}

Coord BoardEditor::chosenHolesDrill() const
{
    return commonOf(m_document->design().board.holes, chosenHoles(),
                         [](const MountingHole &hole) { return hole.drill; })
        .value_or(0);
}

bool BoardEditor::chosenHolesHavePads() const
{
    return commonOf(m_document->design().board.holes, chosenHoles(),
                         [](const MountingHole &hole) { return hole.ring > 0; })
               == std::optional<bool>(true);
}

bool BoardEditor::chosenHolesPlatedNone() const
{
    return commonOf(m_document->design().board.holes, chosenHoles(),
                         [](const MountingHole &hole) { return hole.plated; })
               == std::optional<bool>(false);
}

std::optional<CopperSides> BoardEditor::chosenHolesPadSides() const
{
    return commonOf(m_document->design().board.holes, chosenHoles(),
                         [](const MountingHole &hole) { return hole.padSides; });
}

std::optional<QString> BoardEditor::chosenHolesNet() const
{
    return commonOf(m_document->design().board.holes, chosenHoles(),
                         [](const MountingHole &hole) { return hole.net; });
}

void BoardEditor::setChosenHolesPadSides(CopperSides sides)
{
    const QSet<ObjectId> ids = chosenHoles();
    const Board &board = m_document->design().board;
    if (refuseHolesLocked())
        return;
    const Board changedBoard = withHolesPadSides(board, ids, sides);
    if (changedBoard != board)
        applyBoard(Action::PadSides, changedBoard, ids);
}

void BoardEditor::setChosenHolesNet(const QString &net)
{
    const QSet<ObjectId> ids = chosenHoles();
    const Board &board = m_document->design().board;
    if (refuseHolesLocked())
        return;
    const Board changedBoard = withHolesNet(board, ids, net);
    if (changedBoard != board)
        applyBoard(Action::PadNet, changedBoard, ids);
}

void BoardEditor::setChosenHolesDrill(Coord drill)
{
    const QSet<ObjectId> ids = chosenHoles();
    const Board &board = m_document->design().board;
    if (refuseHolesLocked())
        return;
    const Board drilled = withHolesDrill(board, ids, drill);
    if (drill > 0 && drilled != board && !refuseRingsTooNear(drilled, ids))
        applyBoard(Action::HoleDiameter, drilled, ids);
}

bool BoardEditor::chosenHolesPlated() const
{
    return areHolesPlated(m_document->design().board, chosenHoles());
}

bool BoardEditor::chosenHolesLocked() const
{
    return areHolesLocked(m_document->design().board, chosenHoles());
}

bool BoardEditor::refuseRingsTooNear(const Board &changed, const QSet<ObjectId> &ids)
{
    // The shorts and clearances the rings of 'ids' have on 'board'.
    const auto meetings = [this, &ids](const Board &board) {
        Design design = m_document->design();
        design.board = board;
        int count = 0;
        for (const DrcProblem &problem : drcProblems(design)) {
            if (problem.kind != DrcKind::Short && problem.kind != DrcKind::Clearance)
                continue;
            for (const DrcItem &item : problem.items)
                count += item.kind == DrcItem::Kind::HolePad && ids.contains(item.id) ? 1 : 0;
        }
        return count;
    };
    if (meetings(changed) <= meetings(m_document->design().board))
        return false;
    emit message(tr("The copper ring would come too near copper of another net"));
    return true;
}

void BoardEditor::setChosenHolesPlated(bool plated)
{
    const QSet<ObjectId> ids = chosenHoles();
    const Board &board = m_document->design().board;
    if (refuseHolesLocked())
        return;
    const Board changedBoard = withHolesPlated(board, ids, plated);
    if (changedBoard != board && !refuseRingsTooNear(changedBoard, ids))
        applyBoard(Action::PlatedHoles, changedBoard, ids);
}

void BoardEditor::editHoleValue(Typed typed)
{
    // A line still open keeps what it holds for its own holes.
    m_valueEdit.close(true);
    const MountingHole *hole = findById(m_document->design().board.holes, m_menuHole);
    if (hole == nullptr || chosenHoles().isEmpty() || refuseHolesLocked())
        return;
    m_typed = typed;
    const Coord value = typed == Typed::Ring ? hole->ring : hole->drill;
    m_valueEdit.open(formatMmShort(value), QRectF(toMm(hole->at), QSizeF(0, 0)));
}

void BoardEditor::holeValueTyped(Typed typed, const QString &text)
{
    // A ring of 0 is taken off; a hole has a diameter.
    Coord value = 0;
    const bool ring = typed == Typed::Ring;
    if (!parseMm(text, value) || value < 0 || (!ring && value == 0)) {
        emit message(ring ? tr("Type the ring width in millimetres") : diameterHint());
        return;
    }
    if (!ring) {
        setChosenHolesDrill(value);
        return;
    }
    const QSet<ObjectId> ids = chosenHoles();
    const Board &board = m_document->design().board;
    // A plated one keeps its ring: say why.
    for (const MountingHole &hole : board.holes) {
        if (!ids.contains(hole.id) || hole.locked || takesRing(hole, value))
            continue;
        emit message(tr("A plated hole needs a copper ring"));
        break;
    }
    const Board ringed = withHolesRing(board, ids, value);
    if (ringed != board && !refuseRingsTooNear(ringed, ids))
        applyBoard(Action::CopperRing, ringed, ids);
}

void BoardEditor::valueTyped(const QString &text)
{
    const Typed typed = m_typed;
    m_typed = Typed::None;
    switch (typed) {
    case Typed::Radius:
        radiusTyped(text);
        break;
    case Typed::TrackWidth: {
        Coord width = 0;
        if (parseMm(text, width) && width > 0)
            setChosenTracksWidth(width);
        else
            emit message(tr("Type the width in millimetres"));
        break;
    }
    case Typed::Drill:
    case Typed::Ring:
        holeValueTyped(typed, text);
        break;
    case Typed::NewText:
    case Typed::Text:
        textTyped(typed, text);
        break;
    case Typed::TextHeight: {
        Coord height = 0;
        if (parseMm(text, height) && height > 0)
            setChosenTextsHeight(height);
        else
            emit message(tr("Type the letter height in millimetres"));
        break;
    }
    case Typed::None:
        break;
    }
}

bool BoardEditor::chosenAreWirePads() const
{
    const QSet<ObjectId> ids = chosenPlacements();
    const Design &design = m_document->design();
    const QList<Placement> &placements = design.board.placements;
    return !ids.isEmpty()
           && std::all_of(placements.cbegin(), placements.cend(),
                          [&ids, &design](const Placement &p) {
                              return !ids.contains(p.id) || isWirePad(p, design);
                          });
}

bool BoardEditor::chosenLabelsShown() const
{
    const QSet<ObjectId> ids = chosenPlacements();
    const QList<Placement> &placements = m_document->design().board.placements;
    return !ids.isEmpty()
           && std::all_of(placements.cbegin(), placements.cend(), [&ids](const Placement &p) {
                  return !ids.contains(p.id) || p.showLabel;
              });
}

void BoardEditor::setChosenLabelsShown(bool shown)
{
    const QSet<ObjectId> ids = chosenPlacements();
    Board board = m_document->design().board;
    for (Placement &placement : board.placements) {
        if (ids.contains(placement.id))
            placement.showLabel = shown;
    }
    if (board != m_document->design().board)
        applyBoard(Action::ShowLabel, board, ids);
}

bool BoardEditor::chosenHaveContactLabels() const
{
    const QSet<ObjectId> ids = chosenPlacements();
    const Design &design = m_document->design();
    const QList<Placement> &placements = design.board.placements;
    return !ids.isEmpty()
           && std::all_of(placements.cbegin(), placements.cend(),
                          [&ids, &design](const Placement &p) {
                              return !ids.contains(p.id) || hasContactLabels(p, design);
                          });
}

bool BoardEditor::chosenContactLabelsOnSilkscreen() const
{
    const QSet<ObjectId> ids = chosenPlacements();
    const QList<Placement> &placements = m_document->design().board.placements;
    return !ids.isEmpty()
           && std::all_of(placements.cbegin(), placements.cend(), [&ids](const Placement &p) {
                  return !ids.contains(p.id) || p.contactLabelsOnSilkscreen;
              });
}

void BoardEditor::setChosenContactLabelsOnSilkscreen(bool on)
{
    const QSet<ObjectId> ids = chosenPlacements();
    Board board = m_document->design().board;
    for (Placement &placement : board.placements) {
        if (ids.contains(placement.id))
            placement.contactLabelsOnSilkscreen = on;
    }
    if (board != m_document->design().board)
        applyBoard(Action::ContactLabelsOnSilkscreen, board, ids);
}

bool BoardEditor::chosenValuesShown() const
{
    const QSet<ObjectId> ids = chosenPlacements();
    const QList<Placement> &placements = m_document->design().board.placements;
    return !ids.isEmpty()
           && std::all_of(placements.cbegin(), placements.cend(), [&ids](const Placement &p) {
                  return !ids.contains(p.id) || p.showValue;
              });
}

void BoardEditor::setChosenValuesShown(bool shown)
{
    const QSet<ObjectId> ids = chosenPlacements();
    Board board = m_document->design().board;
    for (Placement &placement : board.placements) {
        if (ids.contains(placement.id))
            placement.showValue = shown;
    }
    const Action action = chosenAreWirePads() ? Action::LabelOnSilkscreen
                          : shown             ? Action::ShowValue
                                              : Action::HideValue;
    if (board != m_document->design().board)
        applyBoard(action, board, ids);
}

bool BoardEditor::chosenLined() const
{
    const QSet<ObjectId> ids = chosenPlacements();
    const QList<Placement> &placements = m_document->design().board.placements;
    return !ids.isEmpty()
           && std::all_of(placements.cbegin(), placements.cend(), [&ids](const Placement &p) {
                  return !ids.contains(p.id) || (p.refLine && p.valueLine);
              });
}

void BoardEditor::setChosenLined(bool lined)
{
    const QSet<ObjectId> ids = chosenPlacements();
    Board board = m_document->design().board;
    for (Placement &placement : board.placements) {
        if (ids.contains(placement.id)) {
            placement.refLine = lined;
            placement.valueLine = lined;
        }
    }
    if (board != m_document->design().board)
        applyBoard(Action::LineToPart, board, ids);
}

QHash<ObjectId, QString> BoardEditor::chosenBodyColors() const
{
    const QSet<ObjectId> ids = chosenPlacements();
    const Design &design = m_document->design();
    QHash<ObjectId, QString> colors;
    for (const Placement &placement : design.board.placements) {
        if (!ids.contains(placement.id))
            continue;
        const Footprint *footprint = design.library.findFootprint(placement.footprint);
        if (footprint == nullptr || footprint->bodies.isEmpty())
            continue;
        colors.insert(placement.id,
                      placement.bodyColor.isEmpty() ? bodyColor(*footprint) : placement.bodyColor);
    }
    return colors;
}

bool BoardEditor::chosenHaveBodies() const
{
    return !chosenBodyColors().isEmpty();
}

QString BoardEditor::chosenBodyColor() const
{
    const QHash<ObjectId, QString> colors = chosenBodyColors();
    if (colors.isEmpty())
        return QString();
    const QString first = *colors.cbegin();
    const bool same = std::all_of(colors.cbegin(), colors.cend(), [&first](const QString &color) {
        return color.compare(first, Qt::CaseInsensitive) == 0;
    });
    return same ? first : QString();
}

bool BoardEditor::chosenHaveOwnBodyColor() const
{
    const QSet<ObjectId> ids = chosenPlacements();
    const QList<Placement> &placements = m_document->design().board.placements;
    return std::any_of(placements.cbegin(), placements.cend(), [&ids](const Placement &p) {
        return ids.contains(p.id) && !p.bodyColor.isEmpty();
    });
}

void BoardEditor::setChosenBodyColor(const QString &color)
{
    const QSet<ObjectId> ids = chosenPlacements();
    const QHash<ObjectId, QString> bodies = chosenBodyColors();
    Board board = m_document->design().board;
    for (Placement &placement : board.placements) {
        // One whose footprint lost its body can still be given back its own.
        if (bodies.contains(placement.id) || (color.isEmpty() && ids.contains(placement.id)))
            placement.bodyColor = color;
    }
    if (board != m_document->design().board)
        applyBoard(Action::BodyColor, board, ids);
}

void BoardEditor::findProblems()
{
    m_problems = drcProblems(m_document->design());
    emit problemsChanged();
}

void BoardEditor::setChosen(const QSet<ObjectId> &ids)
{
    dropChosen();
    m_chosen = ids;
    // Hidden tracks and vias, or parts with the silkscreen hidden, are not
    // chosen, after Undo either.
    if (!m_tracksShown)
        m_chosen.subtract(chosenTracks());
    if (!m_silkscreenShown) {
        m_chosen.subtract(chosenPlacements());
        m_chosen.subtract(chosenTexts());
    }
    emit changed();
}

void BoardEditor::setChosenLocked(bool locked)
{
    if (!hasChosen() || locked == chosenLocked())
        return;
    Design design = m_document->design();
    const QSet<ObjectId> placements = chosenPlacements();
    const QSet<ObjectId> holes = chosenHoles();
    const QSet<ObjectId> zones = chosenZones();
    if (outlineChosen())
        design.board.outlineLocked = locked;
    design.board = withPlacementsLocked(design.board, placements, locked);
    design.board = withHolesLocked(design.board, holes, locked);
    design.board = withZonesLocked(design.board, zones, locked);
    const Action action = !placements.isEmpty() ? (locked ? Action::LockParts : Action::UnlockParts)
                          : !holes.isEmpty()    ? (locked ? Action::LockHoles : Action::UnlockHoles)
                          : !zones.isEmpty()    ? (locked ? Action::LockZones : Action::UnlockZones)
                                                : (locked ? Action::LockOutline
                                                          : Action::UnlockOutline);
    m_document->change(actionName(action), design, boardPage(),
                       QSet<ObjectId>(placements).unite(holes).unite(zones));
}

bool BoardEditor::refuseHolesLocked()
{
    if (!chosenHolesLocked())
        return false;
    flashLocked();
    emit message(tr("The hole is locked"));
    return true;
}

bool BoardEditor::refuseZonesLocked()
{
    const QSet<ObjectId> zones = chosenZones();
    if (!areZonesLocked(m_document->design().board, zones))
        return false;
    flashLocked();
    emit message(zoneLockedMessage());
    return true;
}

void BoardEditor::flashLocked()
{
    const Board &board = m_document->design().board;
    QSet<ObjectId> locked;
    for (const Placement &placement : board.placements) {
        if (placement.locked && m_chosen.contains(placement.id))
            locked.insert(placement.id);
    }
    for (const MountingHole &hole : board.holes) {
        if (hole.locked && m_chosen.contains(hole.id))
            locked.insert(hole.id);
    }
    for (const Zone &zone : board.zones) {
        if (zone.locked && m_chosen.contains(zone.id))
            locked.insert(zone.id);
    }
    m_lockFlash.flash(locked);
}

bool BoardEditor::refuseLocked()
{
    if (!isOutlineLocked())
        return false;
    m_lockFlash.flash({}, true);
    emit message(tr("The board outline is locked"));
    return true;
}

void BoardEditor::hover(const Point &at)
{
    if (m_cursor == at)
        return;
    m_cursor = at;
    // The side being drawn, the hole to place and the coordinates follow it.
    if (m_active && m_tool != Tool::Select)
        emit changed();
}

void BoardEditor::hoverMouse(const QPointF &at)
{
    // The far end of a measurement follows the mouse.
    if (m_active && m_tool == Tool::Measure) {
        m_mouseAt = at;
        if (m_measureFrom && !m_measureTo)
            emit changed();
        return;
    }
    // The track being laid follows the mouse.
    if (m_active && m_tool == Tool::Track) {
        m_mouseAt = at;
        if (m_trackFrom)
            emit changed();
        return;
    }
    if (!m_active || m_tool != Tool::Select || m_pressed)
        return;
    hoverNet(at);
    // What a press would take is lit (press()): a corner of a copper area
    // chosen, of the outline, of another area; then a side the same way. A
    // locked outline is not offered for dragging.
    const bool outlineFree = !isOutlineLocked();
    const double sideReach = m_canvas->pixelsToMm(CanvasView::HIT_PIXELS);
    const ZoneEdge zoneCorner = zoneCornerUnder(at);
    if (!zoneCorner.isNull() && m_chosen.contains(zoneCorner.zone)) {
        setLit(zoneCorner.corner, -1, zoneCorner.zone);
        return;
    }
    const int corner =
        outlineFree ? outlineCornerAt(outline(), at, m_canvas->pixelsToMm(CanvasView::END_PIXELS))
                    : -1;
    if (corner >= 0) {
        setLit(corner, -1);
        return;
    }
    if (!zoneCorner.isNull()) {
        setLit(zoneCorner.corner, -1, zoneCorner.zone);
        return;
    }
    const ZoneEdge zoneSide = zoneSideUnder(at);
    if (!zoneSide.isNull() && m_chosen.contains(zoneSide.zone)) {
        setLit(-1, zoneSide.side, zoneSide.zone);
        return;
    }
    const int side = outlineFree ? outlineSideAt(outline(), at, sideReach) : -1;
    if (side < 0 && !zoneSide.isNull())
        setLit(-1, zoneSide.side, zoneSide.zone);
    else
        setLit(-1, side);
}

void BoardEditor::cancel()
{
    if (!m_active)
        return;
    if (m_dragging) {
        dropDrag();
    } else if (!m_outlinePoints.isEmpty()) {
        m_outlinePoints.clear();
    } else if (m_linkFrom) {
        // The wire link begun is given up; the track goes on.
        m_linkFrom.reset();
    } else if (m_trackFrom) {
        // The track begun stops where it was last laid to.
        m_trackFrom.reset();
    } else if (m_measureFrom) {
        m_measureFrom.reset();
        m_measureTo.reset();
    } else if (m_tool == Tool::Select
               && (m_outlineChosen || !m_chosen.isEmpty() || !m_chosenText.isNull())) {
        dropChosen();
    } else {
        chooseSelectTool();
        setLit(-1, -1);
    }
    emit changed();
}

QPolygonF BoardEditor::drawnOutline() const
{
    QPolygonF line;
    if (m_outlinePoints.isEmpty())
        return line;
    for (const Point &point : m_outlinePoints)
        line.append(toMm(point));
    line.append(toMm(m_cursor));
    return line;
}

std::optional<Point> BoardEditor::drawnPoint() const
{
    if (!m_active)
        return std::nullopt;
    // A corner dragged, or the corner of a dragged side nearer to where it
    // was taken.
    const QList<OutlineCorner> *dragged =
        m_preview ? &*m_preview : (m_movedBoard && m_dragWhole ? &m_movedBoard->outline : nullptr);
    if (m_dragging && dragged != nullptr) {
        const int count = int(dragged->size());
        int corner = m_dragCorner;
        if (corner < 0 && m_dragSide >= 0 && m_dragSide < count)
            corner = m_dragSideEnd ? (m_dragSide + 1) % count : m_dragSide;
        if (corner >= 0 && corner < count)
            return dragged->at(corner).at;
    }
    if (m_tool != Tool::Select)
        return m_cursor;
    return std::nullopt;
}

void BoardEditor::outlineClick(const Point &at)
{
    if (m_outlinePoints.isEmpty()) {
        m_outlinePoints.append(at);
        emit changed();
        return;
    }
    // Back on the first corner too early: three corners make the least outline.
    const bool early = at == m_outlinePoints.first() && m_outlinePoints.size() < 3;
    if (at == m_outlinePoints.last() || early)
        return;
    if (at != m_outlinePoints.first()) {
        m_outlinePoints.append(at);
        emit changed();
        return;
    }
    closeOutline();
}

bool BoardEditor::closeOutline()
{
    if ((m_tool != Tool::Outline && m_tool != Tool::Zone && m_tool != Tool::KeepOut
         && m_tool != Tool::Slot && m_tool != Tool::CutOut)
        || m_outlinePoints.size() < 3)
        return false;
    // Closed: the new outline takes the place of the old one; a new copper
    // area is added, chosen.
    const QList<OutlineCorner> drawn = sharpOutline(m_outlinePoints);
    if (outlineProblem(drawn) != OutlineProblem::None) {
        emit message(outlineCrossesMessage());
        return true;
    }
    if (m_tool == Tool::Zone) {
        emit zoneNetWanted();
        return true;
    }
    if (m_tool == Tool::KeepOut) {
        addZone(newKeepOut(outlinePoints(drawn)));
        return true;
    }
    if (m_tool == Tool::Slot) {
        addZone(newSlot(outlinePoints(drawn)));
        return true;
    }
    if (m_tool == Tool::CutOut) {
        // Drawn anew after each, failed or not; the tool stays.
        m_outlinePoints.clear();
        cutOut(outlinePoints(drawn));
        emit changed();
        return true;
    }
    m_outlinePoints.clear();
    m_tool = Tool::Select;
    apply(Action::DrawOutline, drawn);
    emit changed();
    return true;
}

void BoardEditor::cutOut(const QList<Point> &points)
{
    const OutlineCut cut = withOutlineCut(outline(), points, m_canvas->gridStep());
    switch (cut.problem) {
    case OutlineCutProblem::None:
        apply(Action::CutOut, cut.outline);
        break;
    case OutlineCutProblem::Misses:
        emit message(tr("The cut-out takes nothing off the board"));
        break;
    case OutlineCutProblem::Inside:
        emit message(tr("The cut-out must reach the edge of the board"));
        break;
    case OutlineCutProblem::Splits:
        emit message(tr("The cut-out would split the board"));
        break;
    }
}

QString BoardEditor::outlineCrossesMessage()
{
    return tr("The outline crosses itself");
}

void BoardEditor::deleteMenuCorner()
{
    if (m_menuCorner < 0 || m_menuCorner >= outline().size())
        return;
    const std::optional<QList<OutlineCorner>> removed =
        withOutlineCornerRemoved(outline(), m_menuCorner);
    if (!removed) {
        emit message(outlineCrossesMessage());
        return;
    }
    apply(Action::DeleteCorner, *removed);
}

void BoardEditor::editRadius(int corner)
{
    // A line still open keeps what it holds for its own corner.
    m_valueEdit.close(true);
    if (corner >= outline().size())
        return;
    m_typed = Typed::Radius;
    m_radiusCorner = corner;
    const Point at = outline().at(corner).at;
    m_valueEdit.open(formatMmShort(outline().at(corner).radius), QRectF(toMm(at), QSizeF(0, 0)));
}

void BoardEditor::radiusTyped(const QString &text)
{
    const int corner = m_radiusCorner;
    m_radiusCorner = -1;
    if (corner < 0 || corner >= outline().size())
        return;
    Coord radius = 0;
    if (!parseMm(text, radius) || radius < 0) {
        emit message(tr("Type the radius in millimetres"));
        return;
    }
    QList<OutlineCorner> edited = outline();
    edited[corner].radius = radius;
    if (edited != outline())
        apply(Action::RoundCorner, edited);
}

void BoardEditor::dropDrag()
{
    m_pressed = false;
    m_dragging = false;
    m_dragCorner = -1;
    m_dragSide = -1;
    m_dragZone = ObjectId();
    m_dragWhole = false;
    m_preview.reset();
    m_dragPlacements = false;
    m_dragText = false;
    m_dragTrack = ObjectId();
    m_dragVia = ObjectId();
    m_dragTrackCorner = -1;
    m_trackHoldsTold.clear();
    m_movedBoard.reset();
    m_framing = false;
    m_pressEmpty = false;
    m_litCorner = -1;
    m_litSide = -1;
    m_litZone = ObjectId();
}

void BoardEditor::setLit(int corner, int side, const ObjectId &zone)
{
    if (corner == m_litCorner && side == m_litSide && zone == m_litZone)
        return;
    m_litCorner = corner;
    m_litSide = side;
    m_litZone = zone;
    emit changed();
}

} // namespace ppcb
