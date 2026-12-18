#include "sheeteditor.h"

#include "boardeditor.h"
#include "canvasview.h"
#include "contacts.h"
#include "format.h"
#include "graphicedit.h"
#include "sheetedit.h"
#include "trackedit.h"
#include "wiring.h"

#include <QApplication>
#include <QClipboard>
#include <QCursor>
#include <QLineF>
#include <QMimeData>
#include <QToolTip>

#include <algorithm>

namespace ppcb {

namespace {

// The net of 'nets' that 'member' of the sheet 'sheet' is on, or null: a
// pin joined to nothing is on none.
const Net *netOfMember(const QList<Net> &nets, int sheet, const NetMember &member)
{
    for (const Net &net : nets) {
        if (member.number.isEmpty() ? net.objects.value(sheet).contains(member.id)
                                    : netHasPin(net, member.id, member.number))
            return &net;
    }
    return nullptr;
}

// How many components a step's name lists before it stops.
const int NAMED_COMPONENTS = 3;

// True when the object 'id' is found by its line: a wire, a bus, a drawing.
bool isFoundByLine(const QList<SheetObjectShape> &shapes, const ObjectId &id)
{
    for (const SheetObjectShape &shape : shapes) {
        if (shape.id == id)
            return !shape.polyline.isEmpty();
    }
    return false;
}

} // namespace

SheetEditor::SheetEditor(Document *document, CanvasView *canvas, QObject *parent)
    : QObject(parent)
    , m_document(document)
    , m_canvas(canvas)
    , m_textEdit(canvas)
{
    connect(&m_textEdit, &InPlaceEdit::accepted, this, &SheetEditor::textEdited);
    connect(&m_lockFlash, &LockFlash::changed, this, &SheetEditor::changed);
    connect(m_document, &Document::designChanged, this, &SheetEditor::refreshPreview);
    // The nets are stale, and so is the index of the one lit.
    connect(m_document, &Document::designChanged, this, [this] {
        m_netsBuilt = false;
        clearHoveredNet();
        emit netsChanged();
    });
    // The problems of another project are not shown.
    connect(m_document, &Document::designReset, this, [this] {
        m_problems.clear();
        emit problemsChanged();
    });
    m_hoverTimer.setSingleShot(true);
    m_hoverTimer.setInterval(CanvasView::HOVER_DELAY_MS);
    connect(&m_hoverTimer, &QTimer::timeout, this, [this] {
        // Placing or drawing wires may have begun from the keyboard since.
        if (currentSheet() == nullptr || m_placing || m_wiring || m_pressed) {
            clearHoveredNet();
            return;
        }
        setHoveredNet(m_pendingNet);
        if (m_hoveredNet >= 0)
            showNetTip(m_nets.at(m_hoveredNet));
    });
}

void SheetEditor::setSheet(int sheet)
{
    // Set on the sheet it was begun on.
    m_textEdit.close(true);
    m_sheet = sheet;
    m_placing = false;
    m_placingText = false;
    m_wiring = false;
    m_wirePoints.clear();
    m_selection.clear();
    dropPieces();
    m_pressed = false;
    m_dragging = false;
    m_rubberBanding = false;
    clearHoveredNet();
    emit changed();
}

void SheetEditor::setSelection(const QSet<ObjectId> &ids)
{
    // 'ids' may be the selection itself, which is cleared next.
    const QSet<ObjectId> wanted = ids;
    m_selection.clear();
    dropSegment();
    for (const SheetObjectShape &shape : shapes()) {
        if (wanted.contains(shape.id))
            m_selection.insert(shape.id);
    }
    emit changed();
}

const Sheet *SheetEditor::currentSheet() const
{
    const QList<Sheet> &sheets = m_document->design().schematic.sheets;
    if (m_sheet < 0 || m_sheet >= sheets.size())
        return nullptr;
    return &sheets.at(m_sheet);
}

QList<SheetObjectShape> SheetEditor::shapes() const
{
    const Sheet *sheet = currentSheet();
    if (sheet == nullptr)
        return {};
    return sheetObjectShapes(*sheet, m_document->design().library, shownComponents());
}

ComponentShown SheetEditor::shownComponents() const
{
    const Design &design = m_document->design();
    return componentShown(design.project, design.schematic, design.library);
}

void SheetEditor::press(const QPointF &at, bool adding, bool net)
{
    if (currentSheet() == nullptr)
        return;
    clearHoveredNet();
    if (m_wiring) {
        wireClick(m_canvas->snapped(at));
        return;
    }
    if (m_placingText) {
        // A click with the line open takes what it holds; else a line for
        // a new text opens where the click was.
        if (m_textEdit.isOpen()) {
            m_textEdit.close(true);
            return;
        }
        m_newTextAt = m_canvas->snapped(at);
        m_textOwner = ObjectId();
        m_textEdit.open(QString(),
                        sheetGraphicRect(newSheetText(m_newTextAt, QStringLiteral("M"),
                                                      m_nextTextHeight)),
                        InPlaceEdit::EDIT_LETTERS, InPlaceEdit::Place::Under, true);
        return;
    }
    if (m_placing && m_askLabelText) {
        // A click with the line open takes what it holds; else the label
        // stops where it is and the line opens over it.
        if (m_textEdit.isOpen()) {
            m_textEdit.close(true);
            return;
        }
        hover(m_canvas->snapped(at));
        if (!m_floating.labels.isEmpty())
            editText(m_floating.labels.first().id);
        return;
    }
    if (m_placing) {
        hover(m_canvas->snapped(at));
        if (m_onPartPin && !m_floating.noConnects.isEmpty()) {
            const Point point = m_floatAt;
            const Sheet *sheet = currentSheet();
            const bool marked = std::any_of(sheet->noConnects.cbegin(), sheet->noConnects.cend(),
                                            [&point](const NoConnect &m) { return m.at == point; });
            if (marked || !partPinPoints(*sheet, m_document->design().library).contains(point))
                return;
        }
        placeFloating();
        return;
    }
    m_pressed = true;
    m_pressAt = at;
    m_pressAdding = adding;
    m_endLine = ObjectId();
    m_joint.reset();
    m_leaderText = ObjectId();
    const TextHit chosenBefore = hasText() ? m_chosenText : TextHit();
    m_chosenText = TextHit();
    m_narrowText = false;
    m_narrowTo = ObjectId();
    // Ctrl adds to what is chosen: a line with a segment chosen counts whole.
    if (adding && hasSegment())
        m_selection.insert(m_segmentLine);
    dropSegment();
    // A leader, its arrow included, taken anywhere along it: the text is
    // chosen, and a drag moves the leader's end. Its very tip lies on what
    // else may be dragged there: it takes the leader only of a text chosen.
    if (!adding) {
        const double reach = m_canvas->pixelsToMm(CanvasView::HIT_PIXELS);
        for (const SheetGraphic &item : currentSheet()->graphics) {
            const QLineF leader = sheetTextLeader(item);
            if (leader.isNull() || distanceToSegment(at, leader.p1(), leader.p2()) > reach)
                continue;
            if (m_selection.contains(item.id) || QLineF(at, leader.p2()).length() > reach) {
                m_leaderText = item.id;
                m_selection = {item.id};
                m_pressOnSelection = true;
                m_dragAnchor = *item.leader;
                emit changed();
                return;
            }
        }
    }
    const QList<SheetObjectShape> found = shapes();
    ObjectId hit = objectAt(found, at, m_canvas->pixelsToMm(CanvasView::HIT_PIXELS));
    // The name of a bus lies off its line, which alone finds the bus, or
    // near enough for the line to be found: a click on the name takes it.
    const TextHit name = textAt(*currentSheet(), m_document->design().library, shownComponents(), at);
    const bool onName =
        !name.owner.isNull() && (hit.isNull() || hit == name.owner)
        && findById(currentSheet()->buses, name.owner) != nullptr;
    if (onName)
        hit = name.owner;
    // Ctrl on a text of the component whose text is chosen: that text alone
    // is added or taken away. Any other takes its object, below.
    if (adding && !net && !name.owner.isNull() && name.owner == chosenBefore.owner
        && hit == name.owner && findById(currentSheet()->components, name.owner) != nullptr) {
        m_chosenText = textToggled(chosenBefore, name);
        m_pressOnSelection = false;
        emit changed();
        return;
    }
    m_dragAnchor = dragAnchor(*currentSheet(), hit, at);
    // Shift on a wire: every wire joined to it, added with Ctrl; on a bus,
    // the bus with its branches and the bus it branches off; on a drawn
    // line, the lines of its style joined to it. A drag moves them.
    QSet<ObjectId> wires;
    if (net) {
        wires = isBus(hit) ? joinedBuses(*currentSheet(), hit) : joinedWires(*currentSheet(), hit);
        if (wires.isEmpty())
            wires = joinedLines(*currentSheet(), hit);
    }
    if (!wires.isEmpty()) {
        if (adding)
            m_selection.unite(wires);
        else
            m_selection = wires;
        m_pressOnSelection = !adding;
        emit changed();
        return;
    }
    if (hit.isNull()) {
        m_pressOnSelection = false;
        if (!adding)
            m_selection.clear();
    } else if (adding) {
        // Ctrl and a click switches the object in or out, and never drags.
        if (m_selection.contains(hit))
            m_selection.remove(hit);
        else
            m_selection.insert(hit);
        m_pressOnSelection = false;
    } else {
        m_pressOnSelection = true;
        const Sheet *sheet = currentSheet();
        // A text of a component or a label, unless a line is taken over it:
        // it is chosen alone, and a drag moves it while its object stays.
        const TextHit text = isFoundByLine(found, hit) && !onName
                                 ? TextHit()
                                 : textAt(*sheet, m_document->design().library, shownComponents(),
                                          at);
        // A wire or a bus not chosen whole: the segment under the cursor is
        // chosen, and a drag moves it, or the line's end when taken near it.
        QList<Point> line;
        if (text.owner.isNull() && !m_selection.contains(hit))
            line = linePoints(*sheet, hit);
        const bool isBus = findById(sheet->buses, hit) != nullptr;
        if (!text.owner.isNull()) {
            m_selection.clear();
            m_chosenText = text;
            // Shift takes both texts of a component; a drag by either of
            // them then moves both, a click takes one alone.
            const bool again = chosenBefore.both && chosenBefore.owner == text.owner;
            if (net || again) {
                m_chosenText = withBothTexts(*sheet, m_document->design().library,
                                             shownComponents(), text);
            }
            m_narrowText = m_chosenText.both && !net;
            m_dragAnchor = textPoint(*sheet, text);
        } else if (line.size() >= 2) {
            m_selection.clear();
            m_segmentLine = hit;
            m_segmentIndex = segmentAt(line, at);
            m_segmentAt = at;
            const double first = QLineF(at, toMm(line.first())).length();
            const double last = QLineF(at, toMm(line.last())).length();
            // A wire's end on a pin is not taken alone: that would tear it off.
            const Point end = last < first ? line.last() : line.first();
            const bool onPin =
                !isBus && pinPoints(*sheet, m_document->design().library).contains(end);
            if (qMin(first, last) <= m_canvas->pixelsToMm(CanvasView::END_PIXELS) && !onPin) {
                m_endLine = hit;
                m_endIsLast = last < first;
                m_dragAnchor = end;
            } else {
                m_dragAnchor = line.at(m_segmentIndex);
            }
            // Near a joint the drag slides the joint along the wire through
            // it instead; a click still chooses the segment.
            if (!isBus) {
                const Library &library = m_document->design().library;
                double nearest = m_canvas->pixelsToMm(CanvasView::END_PIXELS);
                for (const Point &dot : junctions(*sheet, library)) {
                    const double distance = QLineF(at, toMm(dot)).length();
                    if (distance <= nearest && !jointWire(*sheet, library, dot).isNull()) {
                        nearest = distance;
                        m_joint = dot;
                    }
                }
                if (m_joint) {
                    m_endLine = ObjectId();
                    m_dragAnchor = *m_joint;
                }
            }
        } else if (!m_selection.contains(hit)) {
            m_selection = {hit};
        } else {
            // A drag takes all that is chosen, a click this one alone.
            m_narrowTo = hit;
        }
    }
    emit changed();
}

bool SheetEditor::hasSegment() const
{
    const Sheet *sheet = currentSheet();
    if (m_segmentLine.isNull() || !m_selection.isEmpty() || sheet == nullptr)
        return false;
    return m_segmentIndex >= 0 && m_segmentIndex + 1 < linePoints(*sheet, m_segmentLine).size();
}

QLineF SheetEditor::chosenSegment() const
{
    if (!hasSegment() || m_dragging)
        return QLineF();
    const WirePiece piece = chosenPiece(*currentSheet());
    const QList<Point> line = linePoints(piece.sheet, m_segmentLine);
    return QLineF(toMm(line.at(piece.index)), toMm(line.at(piece.index + 1)));
}

QList<QPair<ObjectId, QList<Point>>> SheetEditor::chosenWireLines() const
{
    QList<QPair<ObjectId, QList<Point>>> lines;
    const Sheet *sheet = currentSheet();
    if (sheet == nullptr)
        return lines;
    for (const Wire &wire : sheet->wires) {
        if (m_selection.contains(wire.id))
            lines.append({wire.id, wire.points});
    }
    const bool isWire = std::any_of(sheet->wires.cbegin(), sheet->wires.cend(),
                                    [this](const Wire &wire) { return wire.id == m_segmentLine; });
    if (hasSegment() && isWire) {
        const WirePiece piece = chosenPiece(*sheet);
        const QList<Point> line = linePoints(piece.sheet, m_segmentLine);
        lines.append({m_segmentLine, {line.at(piece.index), line.at(piece.index + 1)}});
    }
    return lines;
}

WirePiece SheetEditor::chosenPiece(const Sheet &sheet) const
{
    return wirePieceAt(sheet, m_document->design().library, m_segmentLine, m_segmentIndex,
                       m_segmentAt);
}

bool SheetEditor::hasText() const
{
    const Sheet *sheet = currentSheet();
    return m_selection.isEmpty() && sheet != nullptr && ppcb::hasText(*sheet, m_chosenText);
}

QList<QRectF> SheetEditor::chosenTextRects() const
{
    if (!hasText() || m_dragging)
        return {};
    const Library &library = m_document->design().library;
    const ComponentShown shown = shownComponents();
    QList<QRectF> rects = {textRect(*currentSheet(), library, shown, m_chosenText)};
    if (m_chosenText.both) {
        TextHit other = m_chosenText;
        other.text = otherText(other.text);
        rects.append(textRect(*currentSheet(), library, shown, other));
    }
    return rects;
}

QLineF SheetEditor::textGuide() const
{
    if (!m_dragging || !hasText())
        return QLineF();
    return QLineF(toMm(textOwnerPoint(m_preview, m_chosenText)),
                  toMm(textPoint(m_preview, m_chosenText)));
}

bool SheetEditor::dragsWhole() const
{
    return m_endLine.isNull() && !m_joint && m_leaderText.isNull() && !hasText()
           && !hasSegment();
}

QSet<ObjectId> SheetEditor::chosenIds() const
{
    if (hasSegment())
        return {m_segmentLine};
    if (hasText())
        return {m_chosenText.owner};
    return m_selection;
}

void SheetEditor::doubleClick(const QPointF &at, bool adding)
{
    // The first click ended a wire: the second must not begin another.
    if (m_wiring && m_wirePoints.isEmpty())
        return;
    // The first click opened the line for a new text: it stays open.
    if (m_placingText)
        return;
    const bool placing = m_placing || m_wiring;
    press(at, adding);
    const Sheet *sheet = currentSheet();
    if (placing || sheet == nullptr)
        return;
    // The value of a component, the text of a label or the name of a bus
    // chosen alone.
    if (hasText()) {
        const ObjectId owner = m_chosenText.owner;
        const bool label = findById(sheet->labels, owner) != nullptr;
        const bool bus = findById(sheet->buses, owner) != nullptr;
        if (label || bus || m_chosenText.text == ComponentText::Value) {
            editText(m_chosenText.owner);
            return;
        }
    }
    const ObjectId hit = objectAt(shapes(), at, m_canvas->pixelsToMm(CanvasView::HIT_PIXELS));
    for (const PowerSymbol &power : sheet->powerSymbols) {
        if (power.id == hit) {
            editText(hit);
            return;
        }
    }
    for (const Label &label : sheet->labels) {
        if (label.id == hit) {
            editText(hit);
            return;
        }
    }
    if (!sheetTextsOf(*sheet, {hit}).isEmpty()) {
        editText(hit);
        return;
    }
    for (const Component &component : sheet->components) {
        if (component.id == hit) {
            emit componentOpened(component.part, component.footprint);
            return;
        }
    }
    // A wire or a bus is chosen whole.
    if (!adding) {
        const bool wire = findById(sheet->wires, hit) != nullptr;
        const bool bus = findById(sheet->buses, hit) != nullptr;
        if (wire || bus) {
            dropSegment();
            m_endLine = ObjectId();
            m_joint.reset();
            m_selection = {hit};
            emit changed();
        }
    }
}

ObjectId SheetEditor::chooseForMenu(const QPointF &at)
{
    const Sheet *sheet = currentSheet();
    if (sheet == nullptr || m_placing || m_wiring || m_placingText)
        return ObjectId();
    m_textEdit.close(true);
    const Library &library = m_document->design().library;
    const ObjectId hit = objectAt(shapes(), at, m_canvas->pixelsToMm(CanvasView::HIT_PIXELS));
    const TextHit text = textAt(*sheet, library, shownComponents(), at);
    const bool chosen =
        (!hit.isNull() && m_selection.contains(hit))
        || (hasText() && text.owner == m_chosenText.owner && text.index == m_chosenText.index
            && (m_chosenText.both || text.text == m_chosenText.text))
        || (hasSegment() && hit == m_segmentLine
            && segmentAt(linePoints(*sheet, hit), at) == m_segmentIndex);
    if (!chosen && (!hit.isNull() || !text.owner.isNull())) {
        press(at, false);
        release(at, false);
    }
    // A label's text, a bus's name or a component's value under the cursor.
    if (!text.owner.isNull()
        && (findById(sheet->labels, text.owner) || findById(sheet->buses, text.owner)
            || text.text == ComponentText::Value)) {
        return text.owner;
    }
    if (findById(sheet->powerSymbols, hit) || findById(sheet->labels, hit)
        || findById(sheet->buses, hit) || !sheetTextsOf(*sheet, {hit}).isEmpty())
        return hit;
    for (const Component &component : sheet->components) {
        if (component.id == hit
            && !componentTextShown(component, ComponentText::Value, library, shownComponents())
                    .isEmpty()) {
            return hit;
        }
    }
    return ObjectId();
}

bool SheetEditor::isBus(const ObjectId &id) const
{
    const Sheet *sheet = currentSheet();
    return sheet != nullptr && findById(sheet->buses, id) != nullptr;
}

void SheetEditor::addBusName(const ObjectId &bus, const QPointF &at)
{
    const Sheet *sheet = currentSheet();
    if (sheet == nullptr || !isBus(bus))
        return;
    const Sheet edited = withBusNameAdded(*sheet, bus, m_canvas->snapped(at));
    Design design = m_document->design();
    const QString name = stepName(actionName(Action::AddName), *sheet, {bus});
    design.schematic.sheets[m_sheet] = edited;
    m_document->change(name, design, m_sheet, {bus});
    emit changed();
}

bool SheetEditor::canJoinWiresAt(const QPointF &at) const
{
    const Sheet *sheet = currentSheet();
    return sheet != nullptr
           && ppcb::canJoinWiresAt(*sheet, m_document->design().library, m_canvas->snapped(at));
}

bool SheetEditor::canSeparateWiresAt(const QPointF &at) const
{
    const Sheet *sheet = currentSheet();
    return sheet != nullptr
           && ppcb::canSeparateWiresAt(*sheet, m_document->design().library, m_canvas->snapped(at));
}

void SheetEditor::joinWiresAt(const QPointF &at)
{
    const Sheet *sheet = currentSheet();
    if (sheet == nullptr)
        return;
    const Sheet edited =
        withWiresJoinedAt(*sheet, m_document->design().library, m_canvas->snapped(at));
    // The wires are cut or made one: a segment chosen may be another now.
    dropSegment();
    apply(actionName(Action::JoinWires), edited);
    setSelection(m_selection);
}

void SheetEditor::separateWiresAt(const QPointF &at)
{
    const Sheet *sheet = currentSheet();
    if (sheet == nullptr)
        return;
    const Sheet edited =
        withWiresSeparatedAt(*sheet, m_document->design().library, m_canvas->snapped(at));
    dropSegment();
    apply(actionName(Action::SeparateWires), edited);
    setSelection(m_selection);
}

QString SheetEditor::editInPlaceName(const ObjectId &id) const
{
    const Sheet *sheet = currentSheet();
    if (sheet == nullptr)
        return QString();
    if (findById(sheet->components, id))
        return actionName(Action::Value);
    if (findById(sheet->powerSymbols, id) || findById(sheet->labels, id)
        || findById(sheet->buses, id))
        return actionName(Action::Rename);
    if (const SheetGraphic *item = findById(sheet->graphics, id);
        item != nullptr && !item->valueOf.isEmpty())
        return actionName(Action::Value);
    if (!sheetTextsOf(*sheet, {id}).isEmpty())
        return actionName(Action::EditText);
    return QString();
}

void SheetEditor::editText(const ObjectId &id)
{
    m_textEdit.close(true);
    const Sheet *sheet = currentSheet();
    if (sheet == nullptr)
        return;
    // A value a note says is typed at the note, for all its components.
    for (const SheetGraphic &item : sheet->graphics) {
        if (item.valueOf.contains(id)) {
            editText(item.id);
            return;
        }
    }
    const Library &library = m_document->design().library;
    QString text;
    QRectF rect;
    for (const Component &component : sheet->components) {
        if (component.id == id) {
            text = component.value;
            rect = componentTextFirstLineRect(component, ComponentText::Value, library,
                                              shownComponents());
        }
    }
    for (const PowerSymbol &power : sheet->powerSymbols) {
        if (power.id == id) {
            text = power.name;
            rect = powerNameRect(power, library);
        }
    }
    // Over the place of a bus's name chosen, else the first it shows, else
    // the first of a bus joined to it: they have one name.
    if (findById(sheet->buses, id)) {
        const QSet<ObjectId> group = joinedBuses(*sheet, id);
        for (const Bus &bus : sheet->buses) {
            if (bus.id == id && hasText() && m_chosenText.owner == id) {
                text = bus.name;
                rect = busNameRect(bus, m_chosenText.index);
            }
        }
        for (const Bus &bus : sheet->buses) {
            if (rect.isNull() && bus.id == id && !bus.namesAt.isEmpty()) {
                text = bus.name;
                rect = busNameRect(bus, 0);
            }
        }
        for (const Bus &bus : sheet->buses) {
            if (rect.isNull() && group.contains(bus.id) && !bus.namesAt.isEmpty()) {
                text = bus.name;
                rect = busNameRect(bus, 0);
            }
        }
    }
    // A label of the sheet, or the one being placed, where it stands.
    const QList<Label> labels = sheet->labels + (m_placing ? m_placed.labels : QList<Label>());
    for (const Label &label : labels) {
        if (label.id == id) {
            text = label.text;
            rect = labelTextRect(label);
        }
    }
    // A text: the line under it, from where it begins, across whichever way
    // it reads, so that it stays in sight however long it is.
    InPlaceEdit::Place place = InPlaceEdit::Place::Over;
    bool lines = false;
    for (const SheetGraphic &item : sheet->graphics) {
        if (item.id == id && item.graphic.kind == GraphicKind::Text) {
            SheetGraphic across = item;
            across.rotation = 0;
            // Of a note, the value alone is typed.
            const bool note = !item.valueOf.isEmpty();
            text = note ? item.value : item.graphic.text;
            rect = sheetGraphicRect(across);
            place = InPlaceEdit::Place::Under;
            lines = !note;
        }
    }
    if (rect.isNull())
        return;
    m_textOwner = id;
    m_textEdit.open(text, rect, InPlaceEdit::EDIT_LETTERS, place, lines);
}

void SheetEditor::textEdited(const QString &value)
{
    const Sheet *sheet = currentSheet();
    if (sheet == nullptr)
        return;
    if (m_placing && m_askLabelText && !m_floating.labels.isEmpty()
        && m_floating.labels.first().id == m_textOwner) {
        placeLabel(value);
        return;
    }
    // Only the line of a new text has no owner.
    if (m_textOwner.isNull()) {
        placeText(value);
        return;
    }
    if (const SheetGraphic *item = findById(sheet->graphics, m_textOwner);
        item != nullptr && !item->valueOf.isEmpty()) {
        setComponentValue(QSet<ObjectId>(item->valueOf.cbegin(), item->valueOf.cend()), value);
        return;
    }
    if (!sheetTextsOf(*sheet, {m_textOwner}).isEmpty()) {
        apply(actionName(Action::EditText), withSheetText(*sheet, m_textOwner, value));
        emit changed();
        return;
    }
    for (const PowerSymbol &power : sheet->powerSymbols) {
        if (power.id == m_textOwner) {
            setPowerName({m_textOwner}, value);
            return;
        }
    }
    for (const Label &label : sheet->labels) {
        if (label.id == m_textOwner) {
            setLabelText({m_textOwner}, value);
            return;
        }
    }
    for (const Bus &bus : sheet->buses) {
        if (bus.id == m_textOwner) {
            setBusName({m_textOwner}, value);
            return;
        }
    }
    setComponentValue({m_textOwner}, value);
}

QList<Component> SheetEditor::chosenComponents() const
{
    QList<Component> chosen;
    const QSet<ObjectId> ids = chosenIds();
    if (const Sheet *sheet = currentSheet()) {
        for (const Component &component : sheet->components) {
            if (ids.contains(component.id))
                chosen.append(component);
        }
    }
    return chosen;
}

void SheetEditor::setComponentValue(const QSet<ObjectId> &ids, const QString &value)
{
    applyToUnits(Action::Value, ids, [&value](const Sheet &sheet, const QSet<ObjectId> &all) {
        return withComponentValue(sheet, all, value);
    });
}

void SheetEditor::setLabelText(const QSet<ObjectId> &ids, const QString &text)
{
    if (const Sheet *sheet = currentSheet())
        applyToComponents(Action::Rename, ids, withLabelText(*sheet, ids, text));
}

void SheetEditor::setBusName(const QSet<ObjectId> &ids, const QString &name)
{
    const Sheet *sheet = currentSheet();
    if (sheet == nullptr)
        return;
    const QString given =
        name.trimmed().isEmpty() ? nextBusName(m_document->design().schematic) : name;
    applyToComponents(Action::Rename, ids, withBusName(*sheet, ids, given));
}

void SheetEditor::setPowerName(const QSet<ObjectId> &ids, const QString &name)
{
    if (const Sheet *sheet = currentSheet())
        applyToComponents(Action::Rename, ids, withPowerName(*sheet, ids, name));
}

void SheetEditor::setComponentDesignator(const ObjectId &id, const QString &designator)
{
    applyToUnits(Action::Designator, {id},
                 [&designator](const Sheet &sheet, const QSet<ObjectId> &all) {
                     return withComponentDesignator(sheet, all, designator);
                 });
}

void SheetEditor::setComponentFootprint(const QSet<ObjectId> &ids, const QString &footprint)
{
    applyToUnits(Action::Footprint, ids,
                 [&footprint](const Sheet &sheet, const QSet<ObjectId> &all) {
                     return withComponentFootprint(sheet, all, footprint);
                 });
}

void SheetEditor::setComponentsLocked(const QSet<ObjectId> &ids, bool locked)
{
    if (const Sheet *sheet = currentSheet())
        applyToComponents(locked ? Action::Lock : Action::Unlock, ids,
                          withObjectsLocked(*sheet, ids, locked));
}

void SheetEditor::setComponentOffBoard(const QSet<ObjectId> &ids, bool offBoard)
{
    const Library &library = m_document->design().library;
    applyToUnits(offBoard ? Action::OffBoard : Action::OnBoard, ids,
                 [offBoard, &library](const Sheet &sheet, const QSet<ObjectId> &all) {
                     // Put on the board, a part drops the wire pads on its
                     // pins, as deleting it would.
                     const Sheet changed = withComponentOffBoard(sheet, all, offBoard);
                     return offBoard ? changed
                                     : withoutObjects(changed,
                                                      contactsDeletedWith(sheet, library, all));
                 });
}

void SheetEditor::setComponentComment(const QSet<ObjectId> &ids, const QString &comment)
{
    applyToUnits(Action::Comment, ids, [&comment](const Sheet &sheet, const QSet<ObjectId> &all) {
        return withComponentComment(sheet, all, comment);
    });
}

void SheetEditor::setComponentPower(const QSet<ObjectId> &ids, int powerMw)
{
    const Library &library = m_document->design().library;
    applyToUnits(Action::Power, ids,
                 [powerMw, &library](const Sheet &sheet, const QSet<ObjectId> &all) {
                     return withComponentPower(sheet, all, powerMw, library);
                 });
}

void SheetEditor::setComponentsLined(const QSet<ObjectId> &ids, bool lined)
{
    if (const Sheet *sheet = currentSheet())
        applyToComponents(Action::LineToPart, ids, withComponentLined(*sheet, ids, lined));
}

SheetEditor::NoteChoices SheetEditor::noteChoices() const
{
    NoteChoices choices;
    const Sheet *sheet = currentSheet();
    if (sheet == nullptr)
        return choices;
    const Design &design = m_document->design();
    choices.parts = notableParts(
        *sheet, design.library, withUnitSiblings(design.schematic, design.library, chosenIds()));
    QList<SheetGraphic> notes;
    for (const SheetGraphic &item : sheet->graphics) {
        if (item.valueOf.isEmpty())
            continue;
        if (m_selection.contains(item.id))
            notes.append(item);
        choices.noted = choices.noted
                        || std::any_of(item.valueOf.cbegin(), item.valueOf.cend(),
                                       [&choices](const ObjectId &id) {
                                           return choices.parts.contains(id);
                                       });
    }
    if (notes.size() != 1)
        return choices;
    const SheetGraphic &note = notes.first();
    choices.note = note.id;
    choices.fits = true;
    for (const Component &component : sheet->components) {
        if (!choices.parts.contains(component.id))
            continue;
        choices.fits = choices.fits && component.value == note.value;
        choices.outside = choices.outside || !note.valueOf.contains(component.id);
    }
    return choices;
}

void SheetEditor::makeValueNotes()
{
    const Sheet *sheet = currentSheet();
    const QSet<ObjectId> parts = noteChoices().parts;
    if (sheet == nullptr || parts.isEmpty())
        return;
    // Under the parts, its letters clear of them.
    const QPointF under = selectionBounds(shapes(), parts).bottomLeft();
    const Point at = m_canvas->snapped(under + QPointF(0, nmToMm(SHEET_NAME_TEXT_HEIGHT + PIN_GRID)));
    const Sheet edited = withValueNotes(*sheet, parts, at);
    const QSet<ObjectId> notes = objectIds(edited) - objectIds(*sheet);
    applyToComponents(Action::ValueNote, parts, edited);
    // Chosen, to be dragged where there is room; not made when the project
    // is for reading only.
    sheet = currentSheet();
    if (sheet != nullptr && objectIds(*sheet).contains(notes)) {
        m_chosenText = TextHit();
        setSelection(notes);
    }
}

void SheetEditor::addToValueNote()
{
    const Sheet *sheet = currentSheet();
    const NoteChoices choices = noteChoices();
    if (sheet != nullptr && !choices.note.isNull() && choices.fits)
        applyToComponents(Action::AddToNote, choices.parts,
                          withPartsNoted(*sheet, choices.note, choices.parts));
}

void SheetEditor::removeFromValueNotes()
{
    const Sheet *sheet = currentSheet();
    const QSet<ObjectId> parts = noteChoices().parts;
    if (sheet != nullptr)
        applyToComponents(Action::RemoveFromNote, parts, withoutPartsNoted(*sheet, parts));
}

void SheetEditor::setComponentUnit(const ObjectId &id, int unit)
{
    if (const Sheet *sheet = currentSheet())
        applyToComponents(Action::Unit, {id}, withComponentUnit(*sheet, {id}, unit));
}

void SheetEditor::placeContacts(const Library &source, const QSet<ObjectId> &only)
{
    const Sheet *sheet = currentSheet();
    if (sheet == nullptr)
        return;
    const PlacedContacts placed = withContactsPlaced(m_document->design(), source, only);
    if (placed.placed.isEmpty()) {
        emit message(tr("No net of an off-board part needs a wire pad"));
        return;
    }
    QSet<ObjectId> shown;
    for (const Component &component : placed.design.schematic.sheets.at(m_sheet).components) {
        if (placed.placed.contains(component.id))
            shown.insert(component.id);
    }
    m_document->change(stepName(actionName(Action::PlaceContacts)), placed.design, m_sheet,
                       shown);
    m_selection = shown;
    emit message(tr("Wire pads placed") + QStringLiteral(": ") + QString::number(placed.placed.size()));
    emit changed();
}

void SheetEditor::applyToComponents(Action action, const QSet<ObjectId> &ids,
                                    const Sheet &edited)
{
    const Sheet *sheet = currentSheet();
    if (sheet == nullptr || edited == *sheet)
        return;
    // Named by the designators they had before.
    const QString name = stepName(actionName(action), *sheet, ids);
    Design design = m_document->design();
    design.schematic.sheets[m_sheet] = edited;
    m_document->change(name, design, m_sheet, ids);
    emit changed();
}

void SheetEditor::applyToUnits(
    Action action, const QSet<ObjectId> &ids,
    const std::function<Sheet(const Sheet &, const QSet<ObjectId> &)> &edit)
{
    const Sheet *sheet = currentSheet();
    if (sheet == nullptr)
        return;
    // Named by the designators they had before.
    const QString name = stepName(actionName(action), *sheet, ids);
    Design design = m_document->design();
    const QSet<ObjectId> all = withUnitSiblings(design.schematic, design.library, ids);
    bool edited = false;
    for (Sheet &each : design.schematic.sheets) {
        const Sheet changed = edit(each, all);
        if (!(changed == each)) {
            each = changed;
            edited = true;
        }
    }
    if (!edited)
        return;
    m_document->change(name, design, m_sheet, ids);
    emit changed();
}

void SheetEditor::move(const QPointF &at, bool detached)
{
    const Sheet *sheet = currentSheet();
    if (m_placing || m_wiring) {
        hover(m_canvas->snapped(at));
        return;
    }
    if (!m_pressed || sheet == nullptr)
        return;
    if (!m_dragging && !m_rubberBanding) {
        if (QLineF(at, m_pressAt).length()
            < m_canvas->pixelsToMm(QApplication::startDragDistance()))
            return;
        if (m_pressOnSelection) {
            // Nothing chosen may move: said once, nothing dragged.
            if (dragsWhole() && hasLockable(*sheet, m_selection)
                && movingIds(*sheet).isEmpty()) {
                m_pressed = false;
                flashLocked(*sheet, true);
                emit message(partLockedMessage());
                return;
            }
            // The locked ones chosen stay behind, unless only a text, a
            // piece of wire or a joint is dragged.
            if (dragsWhole())
                flashLocked(*sheet, true);
            m_dragging = true;
            m_dragStart = *sheet;
            m_dragBase = *sheet;
            m_dragSegment = m_segmentIndex;
            // A segment is dragged as the piece the click chose.
            if (hasSegment() && m_endLine.isNull() && !m_joint) {
                const WirePiece piece = chosenPiece(*sheet);
                m_dragStart = piece.sheet;
                m_dragSegment = piece.index;
            }
        } else
            m_rubberBanding = true;
    }
    if (m_dragging) {
        // What was taken lands on the grid, wherever it stood before.
        m_dragDelta = m_canvas->snapped(toMm(m_dragAnchor) + (at - m_pressAt)) - m_dragAnchor;
        m_dragDetached = detached;
        updateDrag();
    } else {
        m_rubberBand = QRectF(m_pressAt, at).normalized();
    }
    emit changed();
}

void SheetEditor::release(const QPointF &at, bool detached)
{
    if (m_placing || m_wiring)
        return;
    move(at, detached);
    // A drag that came back to where it started may still have turned.
    if (m_dragging) {
        const Sheet moved = m_preview;
        m_dragging = false;
        const QString joined = joinsText(m_dragJoins);
        m_dragJoins.clear();
        apply(actionName(Action::Move), moved);
        if (m_dragRefused)
            tellWiresRefused();
        else if (!joined.isEmpty())
            emit message(joined);
        // The wire's segments are counted anew: none stays chosen.
        dropSegment();
    } else if (m_rubberBanding) {
        dropSegment();
        const QSet<ObjectId> inside = objectsInside(shapes(), m_rubberBand);
        if (m_pressAdding)
            m_selection.unite(inside);
        else
            m_selection = inside;
    } else if (m_pressed && !m_narrowTo.isNull()) {
        m_selection = {m_narrowTo};
    } else if (m_pressed && m_narrowText) {
        m_chosenText.both = false;
    }
    m_narrowTo = ObjectId();
    m_narrowText = false;
    m_pressed = false;
    m_dragging = false;
    m_rubberBanding = false;
    emit changed();
}

void SheetEditor::cancel()
{
    if (m_placingText) {
        // A text being typed is dropped with it.
        m_textEdit.close(false);
        m_placingText = false;
        emit changed();
        return;
    }
    if (m_placing) {
        stopPlacing();
        return;
    }
    if (m_wiring) {
        // The wire begun goes first, the drawing of wires next.
        if (m_wirePoints.isEmpty())
            m_wiring = false;
        m_wirePoints.clear();
        emit changed();
        return;
    }
    if (m_dragging || m_rubberBanding) {
        m_dragging = false;
        m_rubberBanding = false;
        m_pressed = false;
    } else {
        m_selection.clear();
        dropPieces();
        m_chosenNet.clear();
    }
    emit changed();
}

void SheetEditor::selectAll()
{
    m_selection.clear();
    dropSegment();
    for (const SheetObjectShape &shape : shapes())
        m_selection.insert(shape.id);
    emit changed();
}

Point SheetEditor::selectionCenter(const Sheet &sheet) const
{
    if (m_selection.size() == 1) {
        for (const Component &component : sheet.components) {
            if (m_selection.contains(component.id))
                return component.at;
        }
        for (const PowerSymbol &power : sheet.powerSymbols) {
            if (m_selection.contains(power.id))
                return power.at;
        }
        for (const SheetGraphic &item : sheet.graphics) {
            if (m_selection.contains(item.id) && item.graphic.kind == GraphicKind::Text)
                return item.graphic.a;
        }
    }
    const QList<SheetObjectShape> found =
        sheetObjectShapes(sheet, m_document->design().library, shownComponents());
    return m_canvas->snapped(selectionBounds(found, m_selection).center());
}

QSet<ObjectId> SheetEditor::movingIds(const Sheet &sheet) const
{
    const QSet<ObjectId> movable = movableIds(sheet, m_selection);
    return QSet<ObjectId>(movable).subtract(
        heldByLockedContacts(sheet, m_document->design().library, movable));
}

QSet<ObjectId> SheetEditor::carriedIds(const Sheet &sheet) const
{
    // Those held by a locked contact stay, as the locked ones do.
    const QSet<ObjectId> moving = movingIds(sheet);
    return QSet<ObjectId>(moving).unite(
        contactsOnPinsOf(sheet, m_document->design().library, moving));
}

void SheetEditor::transformDragged(Sheet (*transform)(const Sheet &, const QSet<ObjectId> &,
                                                      const Point &))
{
    m_dragBase = transform(m_dragBase, carriedIds(m_dragStart), selectionCenter(m_dragBase));
    updateDrag();
    emit changed();
}

void SheetEditor::updateDrag()
{
    previewDrag();
    m_dragJoins = joinsMade(m_dragRefused && m_refusedTry ? *m_refusedTry : m_preview);
}

void SheetEditor::previewDrag()
{
    m_dragRefused = false;
    m_refusedTry.reset();
    if (!m_leaderText.isNull()) {
        m_preview = withLeaderAt(m_dragStart, m_leaderText, m_dragAnchor + m_dragDelta);
        return;
    }
    if (hasText()) {
        m_preview = withTextMoved(m_dragStart, m_chosenText, m_dragDelta);
        return;
    }
    const Library &library = m_document->design().library;
    const auto isBus = [this](const ObjectId &id) {
        return findById(m_dragStart.buses, id) != nullptr;
    };
    if (m_joint) {
        m_preview =
            withJointMoved(m_dragStart, library, *m_joint, *m_joint + m_dragDelta, &m_dragRefused);
        return;
    }
    if (!m_endLine.isNull()) {
        const QList<Point> line = linePoints(m_dragStart, m_endLine);
        if (!line.isEmpty()) {
            const Point to = (m_endIsLast ? line.last() : line.first()) + m_dragDelta;
            m_preview = isBus(m_endLine)
                            ? withBusEndAt(m_dragStart, library, m_endLine, m_endIsLast, to,
                                           &m_dragRefused)
                            : withWireEndAt(m_dragStart, library, m_endLine, m_endIsLast, to,
                                            &m_dragRefused);
        }
        return;
    }
    if (hasSegment()) {
        Sheet tried;
        m_preview = isBus(m_segmentLine)
                        ? withBusSegmentMoved(m_dragStart, library, m_segmentLine, m_dragSegment,
                                              m_dragDelta, &m_dragRefused, &tried)
                        : withSegmentMoved(m_dragStart, library, m_segmentLine, m_dragSegment,
                                           m_dragDelta, &m_dragRefused, &tried);
        if (m_dragRefused)
            m_refusedTry = tried;
        return;
    }
    const QSet<ObjectId> carried = carriedIds(m_dragStart);
    const Sheet moved = movedObjects(m_dragBase, carried, m_dragDelta);
    const QSet<ObjectId> movable = movableIds(m_dragStart, carried);
    m_preview = m_dragDetached
                    ? moved
                    : withWiresFollowing(m_dragStart, withLinesFollowing(m_dragStart, moved, movable),
                                         movable, m_document->design().library,
                                         &m_dragRefused);
}

void SheetEditor::rotateSelection()
{
    if (m_placing) {
        m_floating = rotatedObjects(m_floating, objectIds(m_floating), Point());
        updateFloating();
        return;
    }
    if (m_dragging) {
        if (dragsWhole())
            transformDragged(rotatedObjects);
        return;
    }
    const Sheet *sheet = currentSheet();
    if (sheet == nullptr || m_selection.isEmpty() || refuseLocked(*sheet, true))
        return;
    bool refused = false;
    const QSet<ObjectId> carried = carriedIds(*sheet);
    const Sheet rotated =
        withWiresFollowing(*sheet, rotatedObjects(*sheet, carried, selectionCenter(*sheet)),
                           movableIds(*sheet, carried), m_document->design().library,
                           &refused);
    const QString joined = joinsText(joinsMade(rotated));
    apply(actionName(Action::Rotate), rotated);
    if (refused)
        tellWiresRefused();
    else if (!joined.isEmpty())
        emit message(joined);
}

void SheetEditor::mirrorSelection()
{
    transformSelection(Action::Mirror, mirroredObjects);
}

void SheetEditor::flipSelection()
{
    transformSelection(Action::Flip, flippedObjects);
}

void SheetEditor::transformSelection(
    Action action, Sheet (*transform)(const Sheet &, const QSet<ObjectId> &, const Point &))
{
    if (m_placing) {
        m_floating = transform(m_floating, objectIds(m_floating), Point());
        updateFloating();
        return;
    }
    if (m_dragging) {
        if (dragsWhole())
            transformDragged(transform);
        return;
    }
    const Sheet *sheet = currentSheet();
    if (sheet == nullptr || m_selection.isEmpty() || refuseLocked(*sheet, true))
        return;
    bool refused = false;
    const QSet<ObjectId> carried = carriedIds(*sheet);
    const Sheet transformed =
        withWiresFollowing(*sheet, transform(*sheet, carried, selectionCenter(*sheet)),
                           movableIds(*sheet, carried), m_document->design().library,
                           &refused);
    const QString joined = joinsText(joinsMade(transformed));
    apply(actionName(action), transformed);
    if (refused)
        tellWiresRefused();
    else if (!joined.isEmpty())
        emit message(joined);
}

void SheetEditor::tellWiresRefused()
{
    emit message(tr("The wires cannot follow without changing which pins are joined"));
}

QList<Point> SheetEditor::joinMarks() const
{
    QList<Point> marks;
    if (!m_dragging)
        return marks;
    for (const NetsJoined &join : m_dragJoins)
        marks.append(join.at);
    return marks;
}

QList<NetsJoined> SheetEditor::joinsMade(const Sheet &after) const
{
    const Sheet *sheet = currentSheet();
    if (sheet == nullptr)
        return {};
    QList<NetsJoined> joins;
    for (const NetsJoined &join : netsJoined(*sheet, after, m_document->design().library)) {
        const Net *a = netOfMember(nets(), m_sheet, join.a);
        const Net *b = netOfMember(nets(), m_sheet, join.b);
        if (a != nullptr && b != nullptr && a != b)
            joins.append(join);
    }
    return joins;
}

QString SheetEditor::joinsText(const QList<NetsJoined> &joins) const
{
    const Sheet *sheet = currentSheet();
    if (sheet == nullptr)
        return QString();
    const auto netName = [&](const NetMember &member) {
        const Net *net = netOfMember(nets(), m_sheet, member);
        return net == nullptr ? QString() : net->name;
    };
    // A pin there by its designator and number, else the point.
    const auto place = [&](const NetsJoined &join) {
        for (const NetMember &member : {join.a, join.b}) {
            if (member.number.isEmpty())
                continue;
            if (const Component *component = findById(sheet->components, member.id))
                return component->designator + QLatin1Char('.') + member.number;
        }
        return formatPosition(join.at.x, join.at.y);
    };
    QStringList told;
    for (const NetsJoined &join : joins)
        told.append(tr("Nets %1 and %2 joined at %3")
                        .arg(netName(join.a), netName(join.b), place(join)));
    return told.join(QStringLiteral("; "));
}

void SheetEditor::flashLocked(const Sheet &sheet, bool moving)
{
    if (!moving) {
        m_lockFlash.flash(QSet<ObjectId>(m_selection).subtract(movableIds(sheet, m_selection)));
        return;
    }
    // Moving, the parts held by locked contacts too, and those contacts.
    const Library &library = m_document->design().library;
    QSet<ObjectId> shown = QSet<ObjectId>(m_selection).subtract(movingIds(sheet));
    shown.unite(lockedContactsOnPinsOf(sheet, library, movableIds(sheet, m_selection)));
    m_lockFlash.flash(shown);
}

bool SheetEditor::refuseLocked(const Sheet &sheet, bool moving)
{
    flashLocked(sheet, moving);
    if (!hasLockable(sheet, m_selection)
        || !(moving ? movingIds(sheet) : movableIds(sheet, m_selection)).isEmpty())
        return false;
    emit message(partLockedMessage());
    return true;
}

bool SheetEditor::canLockChosen() const
{
    const Sheet *sheet = currentSheet();
    return sheet != nullptr && hasLockable(*sheet, m_selection);
}

bool SheetEditor::chosenLocked() const
{
    const Sheet *sheet = currentSheet();
    return sheet != nullptr && areObjectsLocked(*sheet, m_selection);
}

void SheetEditor::setChosenLocked(bool locked)
{
    const Sheet *sheet = currentSheet();
    if (sheet == nullptr || !canLockChosen() || locked == chosenLocked())
        return;
    apply(actionName(locked ? Action::Lock : Action::Unlock),
          withObjectsLocked(*sheet, m_selection, locked));
}

void SheetEditor::deleteSelection()
{
    removeSelection(Action::Delete);
}

void SheetEditor::removeSelection(Action action)
{
    const Sheet *sheet = currentSheet();
    // A place of a bus's name chosen alone goes, unless it is the last.
    if (action == Action::Delete && sheet != nullptr && hasText()
        && isBusNameRemovable(*sheet, m_chosenText)) {
        const QString name = stepName(actionName(action));
        Design design = m_document->design();
        design.schematic.sheets[m_sheet] = withoutBusName(*sheet, m_chosenText);
        m_chosenText = TextHit();
        m_document->change(name, design, m_sheet, QSet<ObjectId>());
        emit changed();
        return;
    }
    if (hasSegment()) {
        const QString name = stepName(actionName(action));
        Design design = m_document->design();
        const WirePiece piece = chosenPiece(*sheet);
        design.schematic.sheets[m_sheet] = withoutSegment(piece.sheet, m_segmentLine, piece.index);
        dropSegment();
        m_document->change(name, design, m_sheet, QSet<ObjectId>());
        emit changed();
        return;
    }
    if (sheet == nullptr || m_selection.isEmpty() || refuseLocked(*sheet))
        return;
    // What is locked stays.
    m_selection = movableIds(*sheet, m_selection);
    // Named before the objects are gone.
    const QString name = stepName(actionName(action));
    Design design = m_document->design();
    // The no-connect marks on the pins of the parts go with them, and the
    // wire pads on the pins of the off-board ones.
    const Library &library = m_document->design().library;
    const QSet<ObjectId> deleted = QSet<ObjectId>(m_selection)
                                       .unite(marksOnPinsOf(*sheet, m_selection, library))
                                       .unite(contactsDeletedWith(*sheet, library, m_selection));
    design.schematic.sheets[m_sheet] = withoutObjects(*sheet, deleted);
    m_selection.clear();
    dropSegment();
    m_document->change(name, design, m_sheet, deleted);
    emit changed();
}

void SheetEditor::startPlacing(const Library &source, const QString &part,
                               const QString &footprint)
{
    const Part *found = source.findPart(part);
    if (found == nullptr)
        return;
    // All the units of a part of several, in a row.
    QList<int> units;
    for (int unit = 0; unit < found->unitCount(); ++unit)
        units.append(unit);
    startFloating(unitsInARow(source, newComponent(source, part, footprint), units), source,
                  Action::Place, true);
}

void SheetEditor::placeMissingUnits(const ObjectId &id)
{
    const Design &design = m_document->design();
    const Sheet *sheet = currentSheet();
    if (sheet == nullptr)
        return;
    const auto found = std::find_if(sheet->components.cbegin(), sheet->components.cend(),
                                    [&id](const Component &c) { return c.id == id; });
    if (found == sheet->components.cend())
        return;
    const QList<int> missing = missingUnits(design.schematic, design.library, id);
    if (missing.isEmpty())
        return;
    const Component model = *found;
    startFloating(unitsInARow(design.library, model, missing), design.library, Action::Place,
                  false);
    m_keptDesignator = model.designator;
    updateFloating();
}

void SheetEditor::startPlacingPower(const Library &source, const QString &symbol)
{
    const Symbol *drawing = source.findSymbol(symbol);
    if (drawing == nullptr || !drawing->isPower())
        return;
    PowerSymbol power;
    power.id = newObjectId();
    power.name = drawing->power;
    power.symbol = symbol;
    Sheet piece;
    piece.powerSymbols.append(power);
    startFloating(piece, source, Action::Place, true);
}

void SheetEditor::startPlacingLabel()
{
    Label label;
    label.id = newObjectId();
    label.text = m_nextLabelText;
    Sheet piece;
    piece.labels.append(label);
    startFloating(piece, m_document->design().library, Action::Place, true);
    m_askLabelText = m_placing;
}

void SheetEditor::startPlacingNoConnect()
{
    NoConnect mark;
    mark.id = newObjectId();
    Sheet piece;
    piece.noConnects.append(mark);
    startFloating(piece, m_document->design().library, Action::Place, true);
    m_onPartPin = m_placing;
}

void SheetEditor::startPlacingTexts()
{
    if (currentSheet() == nullptr)
        return;
    m_textEdit.close(true);
    m_placing = false;
    m_wiring = false;
    m_wirePoints.clear();
    m_dragging = false;
    m_rubberBanding = false;
    m_pressed = false;
    m_placingText = true;
    emit changed();
}

void SheetEditor::placeText(const QString &text)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty() || currentSheet() == nullptr)
        return;
    Design design = m_document->design();
    Sheet &sheet = design.schematic.sheets[m_sheet];
    const SheetGraphic item = newSheetText(m_newTextAt, trimmed, m_nextTextHeight);
    sheet.graphics.append(item);
    const QString name = actionName(Action::Text) + QStringLiteral(" (")
                         + sheetName(sheet, m_sheet) + QLatin1Char(')');
    m_document->change(name, design, m_sheet, {item.id});
    emit changed();
}

void SheetEditor::placeLabel(const QString &text)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return;
    m_floating.labels.first().text = trimmed;
    placeFloating();
    // The next one, numbered on, follows the cursor again.
    m_nextLabelText = nextLabelText(trimmed);
    if (m_placing && !m_floating.labels.isEmpty()) {
        m_floating.labels.first().text = m_nextLabelText;
        updateFloating();
    }
}

void SheetEditor::copySelection()
{
    const Sheet *sheet = currentSheet();
    if (sheet == nullptr || m_placing || (m_selection.isEmpty() && !hasSegment()))
        return;
    auto *data = new QMimeData;
    data->setData(QLatin1String(SHEET_PIECE_MIME_TYPE),
                  sheetPieceToData(selectionPiece(*sheet), m_document->design().library));
    QGuiApplication::clipboard()->setMimeData(data);
}

void SheetEditor::cutSelection()
{
    if (m_placing)
        return;
    // What is locked is neither cut nor copied: it stays where it is.
    if (const Sheet *sheet = currentSheet(); !hasSegment() && !hasText() && sheet != nullptr) {
        if (refuseLocked(*sheet))
            return;
        m_selection = movableIds(*sheet, m_selection);
        // The wire pads of the off-board parts go with them, locked or not.
        m_selection.unite(contactsDeletedWith(*sheet, m_document->design().library, m_selection));
    }
    copySelection();
    removeSelection(Action::Cut);
}

void SheetEditor::paste()
{
    if (m_placing)
        return;
    const QMimeData *data = QGuiApplication::clipboard()->mimeData();
    Sheet piece;
    Library library;
    if (data == nullptr
        || !sheetPieceFromData(data->data(QLatin1String(SHEET_PIECE_MIME_TYPE)), piece, library)
        || objectIds(piece).isEmpty())
        return;
    startFloating(withNewIds(piece), library, Action::Paste, false);
}

void SheetEditor::duplicateSelection()
{
    const Sheet *sheet = currentSheet();
    if (sheet == nullptr || m_placing || (m_selection.isEmpty() && !hasSegment()))
        return;
    startFloating(withNewIds(selectionPiece(*sheet)), m_document->design().library,
                  Action::Duplicate, false);
}

Sheet SheetEditor::selectionPiece(const Sheet &sheet) const
{
    if (hasSegment()) {
        const WirePiece chosen = chosenPiece(sheet);
        const Sheet piece = segmentOf(chosen.sheet, m_segmentLine, chosen.index);
        const QList<Point> ends = linePoints(piece, m_segmentLine);
        const Point center =
            m_canvas->snapped(QLineF(toMm(ends.first()), toMm(ends.last())).center());
        return movedObjects(piece, objectIds(piece), Point() - center);
    }
    const Point center = selectionCenter(sheet);
    const Sheet piece = objectsOf(sheet, m_selection);
    return movedObjects(piece, objectIds(piece), Point() - center);
}

void SheetEditor::startFloating(const Sheet &piece, const Library &source, Action action,
                                bool again)
{
    if (currentSheet() == nullptr || objectIds(piece).isEmpty())
        return;
    m_placing = true;
    m_placingText = false;
    m_askLabelText = false;
    m_onPartPin = false;
    m_wiring = false;
    m_wirePoints.clear();
    m_dragging = false;
    m_rubberBanding = false;
    m_pressed = false;
    m_selection.clear();
    dropPieces();
    m_floating = piece;
    m_floatSource = source;
    m_floatAction = action;
    m_floatAgain = again;
    m_keptDesignator.clear();
    m_floatAt = Point{m_canvas->cursorX(), m_canvas->cursorY()};
    updateFloating();
}

SheetEditor::Tool SheetEditor::tool() const
{
    if (m_placingText)
        return Tool::Text;
    if (m_wiring) {
        switch (m_lines) {
        case Lines::Wires:
            return Tool::Wire;
        case Lines::Buses:
            return Tool::Bus;
        case Lines::Drawing:
            return Tool::Line;
        }
    }
    if (!m_placing)
        return Tool::Select;
    if (m_askLabelText)
        return Tool::Label;
    const Sheet &f = m_floating;
    const bool nothingElse = f.components.isEmpty() && f.wires.isEmpty() && f.buses.isEmpty()
                             && f.labels.isEmpty() && f.graphics.isEmpty();
    if (nothingElse && f.powerSymbols.isEmpty() && !f.noConnects.isEmpty())
        return Tool::NoConnect;
    if (nothingElse && f.noConnects.isEmpty() && !f.powerSymbols.isEmpty())
        return Tool::Power;
    return Tool::Other;
}

void SheetEditor::chooseSelectTool()
{
    m_textEdit.close(false);
    m_placing = false;
    m_placingText = false;
    m_wiring = false;
    m_wirePoints.clear();
    emit changed();
}

void SheetEditor::stopPlacing()
{
    m_placing = false;
    emit changed();
}

void SheetEditor::hover(const Point &at)
{
    if (m_wiring) {
        if (m_wireCursor != at) {
            m_wireCursor = at;
            updateWire();
        }
        return;
    }
    // A label waiting for its text stays where it is.
    if (!m_placing || m_floatAt == at || m_textEdit.isOpen())
        return;
    m_floatAt = at;
    updateFloating();
}

void SheetEditor::hoverNet(const QPointF &at)
{
    if (currentSheet() == nullptr || m_placing || m_wiring || m_pressed) {
        clearHoveredNet();
        return;
    }
    const Design &design = m_document->design();
    const int net = netAt(nets(), design.schematic, design.library, m_sheet, at,
                          m_canvas->pixelsToMm(CanvasView::HIT_PIXELS));
    if (net >= 0 && net == m_hoveredNet) {
        // Shown again after it went out by itself or with a click.
        showNetTip(m_nets.at(net));
        return;
    }
    // Off the net lit: it goes out at once, and the next waits its time.
    setHoveredNet(-1);
    if (net < 0) {
        m_hoverTimer.stop();
        m_pendingNet = -1;
    } else if (net != m_pendingNet) {
        m_pendingNet = net;
        m_hoverTimer.start();
    }
}

void SheetEditor::clearHoveredNet()
{
    m_hoverTimer.stop();
    m_pendingNet = -1;
    setHoveredNet(-1);
}

const QList<Net> &SheetEditor::nets() const
{
    if (!m_netsBuilt) {
        const Design &design = m_document->design();
        m_nets = ppcb::nets(design.schematic, design.library, design.project);
        m_netsBuilt = true;
    }
    return m_nets;
}

void SheetEditor::findProblems()
{
    const Design &design = m_document->design();
    m_problems = checkSchematic(design.schematic, design.library, design.project, nets(),
                                linkDesignators(design.board));
    emit problemsChanged();
}

void SheetEditor::setChosenNet(const QString &name)
{
    if (name == m_chosenNet)
        return;
    m_chosenNet = name;
    emit changed();
}

const Net *SheetEditor::litNet() const
{
    if (m_hoveredNet >= 0)
        return &m_nets.at(m_hoveredNet);
    if (m_chosenNet.isEmpty())
        return nullptr;
    for (const Net &net : nets()) {
        if (net.name == m_chosenNet)
            return &net;
    }
    return nullptr;
}

void SheetEditor::showNetTip(const Net &net)
{
    QToolTip::showText(QCursor::pos(), net.name, m_canvas->viewport());
}

void SheetEditor::setHoveredNet(int net)
{
    if (net == m_hoveredNet)
        return;
    m_hoveredNet = net;
    if (net < 0)
        QToolTip::hideText();
    emit changed();
}

void SheetEditor::updateFloating()
{
    const Sheet *sheet = currentSheet();
    if (sheet == nullptr) {
        m_placing = false;
        emit changed();
        return;
    }
    const Design &design = m_document->design();
    m_placeLibrary = design.library;
    for (const Component &component : m_floating.components)
        m_placeLibrary = withPartFrom(m_placeLibrary, m_floatSource, component.part);
    for (const PowerSymbol &power : m_floating.powerSymbols)
        m_placeLibrary = withSymbolFrom(m_placeLibrary, m_floatSource, power.symbol);
    // Numbered as it would be if placed now: the project's own parts say
    // the prefixes.
    Sheet numbered = numberedOn(m_floating, design.schematic, m_placeLibrary,
                                design.project.designatorStyle, linkDesignators(design.board));
    // The missing units of a part go with the units placed.
    if (!m_keptDesignator.isEmpty()) {
        for (Component &component : numbered.components)
            component.designator = m_keptDesignator;
    }
    // Its notes say the new designators.
    numbered = withValueNotesKept(numbered);
    m_placed = movedObjects(numbered, objectIds(numbered), m_floatAt);
    m_preview = withObjectsAdded(*sheet, m_placed);
    emit changed();
}

void SheetEditor::placeFloating()
{
    // Built again from the sheet as it is now: an Undo may have come since
    // the cursor last moved.
    updateFloating();
    if (!m_placing)
        return;
    Design design = m_document->design();
    design.library = m_placeLibrary;
    design.schematic.sheets[m_sheet] = m_preview;
    const QSet<ObjectId> placed = objectIds(m_placed);
    const QString name = stepName(actionName(m_floatAction), m_placed, placed);
    if (!m_floatAgain) {
        m_placing = false;
        m_selection = placed;
    }
    m_document->change(name, design, m_sheet, placed);
    if (m_placing) {
        // The next one: new objects, numbered on, turned the same way.
        m_floating = withNewIds(m_floating);
        updateFloating();
    } else {
        emit changed();
    }
}

void SheetEditor::startWiring()
{
    beginLines(Lines::Wires);
}

void SheetEditor::startDrawingBus()
{
    beginLines(Lines::Buses);
}

void SheetEditor::startDrawingLines()
{
    beginLines(Lines::Drawing);
}

void SheetEditor::beginLines(Lines lines)
{
    if (currentSheet() == nullptr)
        return;
    m_lines = lines;
    m_placing = false;
    m_placingText = false;
    m_dragging = false;
    m_rubberBanding = false;
    m_pressed = false;
    m_selection.clear();
    dropPieces();
    m_wiring = true;
    m_wirePoints.clear();
    m_wireCursor = Point{m_canvas->cursorX(), m_canvas->cursorY()};
    emit changed();
}

void SheetEditor::swapWireCorner()
{
    if (!m_wiring)
        return;
    m_wireSwapped = !m_wireSwapped;
    updateWire();
}

void SheetEditor::toggleWireSlant()
{
    if (!m_wiring)
        return;
    m_wireSlanted = !m_wireSlanted;
    updateWire();
}

void SheetEditor::wireClick(const Point &at)
{
    m_wireCursor = at;
    if (m_lines == Lines::Drawing) {
        lineClick(at);
        return;
    }
    if (m_wirePoints.isEmpty()) {
        m_wirePoints.append(at);
        updateWire();
        return;
    }
    const bool again = at == m_wirePoints.last();
    m_wirePoints.append(wireRoute(m_wirePoints.last(), at, m_wireSwapped, m_wireSlanted));
    // A bus goes on until the second click on its end or until it comes to
    // another bus, which it branches off; a wire stops where it joins
    // something, or on a bus, which it enters.
    const Sheet &sheet = *currentSheet();
    const bool joins =
        m_lines == Lines::Wires && isConnectionPoint(sheet, m_document->design().library, at);
    const bool entersBus = !joins && isOnBus(sheet, at);
    if (again || joins || entersBus)
        finishWire();
    else
        updateWire();
}

void SheetEditor::lineClick(const Point &at)
{
    if (m_wirePoints.isEmpty()) {
        m_wirePoints = {at};
        updateWire();
        return;
    }
    const Point from = m_wirePoints.last();
    if (at == from) {
        m_wirePoints.clear();
        updateWire();
        return;
    }
    Design design = m_document->design();
    Sheet &sheet = design.schematic.sheets[m_sheet];
    SheetGraphic line;
    line.id = newObjectId();
    line.graphic = lineBetween(from, at);
    line.graphic.width = m_nextLineWidth;
    line.style = m_nextLineStyle;
    sheet.graphics.append(line);
    // The next line goes on from the end of this one.
    m_wirePoints = {at};
    const QString name = actionName(Action::Line) + QStringLiteral(" (")
                         + sheetName(sheet, m_sheet) + QLatin1Char(')');
    // The change rebuilds the preview from the new sheet.
    m_document->change(name, design, m_sheet, {line.id});
    updateWire();
}

QList<SheetGraphic> SheetEditor::chosenDrawings() const
{
    QList<SheetGraphic> drawings;
    const Sheet *sheet = currentSheet();
    if (sheet == nullptr)
        return drawings;
    for (const SheetGraphic &item : sheet->graphics) {
        if (item.graphic.kind != GraphicKind::Text && m_selection.contains(item.id))
            drawings.append(item);
    }
    return drawings;
}

void SheetEditor::setLineStyle(LineStyle style)
{
    m_nextLineStyle = style;
    editChosenDrawings(Action::LineStyle, [style](SheetGraphic &item) { item.style = style; });
}

void SheetEditor::setLineWidth(Coord width)
{
    m_nextLineWidth = width;
    editChosenDrawings(Action::LineWidth,
                       [width](SheetGraphic &item) { item.graphic.width = width; });
}

QList<SheetGraphic> SheetEditor::chosenSheetTexts() const
{
    QList<SheetGraphic> texts;
    const Sheet *sheet = currentSheet();
    if (sheet == nullptr)
        return texts;
    for (const SheetGraphic &item : sheet->graphics) {
        if (item.graphic.kind == GraphicKind::Text && m_selection.contains(item.id))
            texts.append(item);
    }
    return texts;
}

bool SheetEditor::onlyTextsChosen() const
{
    const Sheet *sheet = currentSheet();
    return sheet != nullptr && !m_selection.isEmpty()
           && sheetTextsOf(*sheet, m_selection) == m_selection;
}

void SheetEditor::setTextHeight(Coord height)
{
    m_nextTextHeight = height;
    if (const Sheet *sheet = currentSheet())
        apply(actionName(Action::TextHeight), withSheetTextsHeight(*sheet, m_selection, height));
    emit changed();
}

void SheetEditor::setTextsFramed(bool framed)
{
    if (const Sheet *sheet = currentSheet())
        apply(actionName(Action::TextFrame), withSheetTextsFramed(*sheet, m_selection, framed));
    emit changed();
}

void SheetEditor::setTextsLeader(bool leader)
{
    if (const Sheet *sheet = currentSheet())
        apply(actionName(Action::TextLeader), withSheetTextsLeader(*sheet, m_selection, leader));
    emit changed();
}

void SheetEditor::editChosenDrawings(Action action,
                                     const std::function<void(SheetGraphic &)> &edit)
{
    const Sheet *sheet = currentSheet();
    if (sheet != nullptr) {
        Sheet edited = *sheet;
        for (SheetGraphic &item : edited.graphics) {
            if (item.graphic.kind != GraphicKind::Text && m_selection.contains(item.id))
                edit(item);
        }
        apply(actionName(action), edited);
    }
    // The preview of the line begun shows the new look.
    if (isDrawingWire())
        updateWire();
    emit changed();
}

void SheetEditor::finishWire()
{
    const QList<Point> points = simplifiedWire(m_wirePoints);
    m_wirePoints.clear();
    if (points.size() < 2) {
        emit changed();
        return;
    }
    Design design = m_document->design();
    Sheet &sheet = design.schematic.sheets[m_sheet];
    ObjectId id = newObjectId();
    QSet<ObjectId> ids = {id};
    QString name;
    if (m_lines == Lines::Buses) {
        Bus bus;
        bus.id = id;
        bus.points = points;
        bus.name = nextBusName(design.schematic);
        // Begun or ended on another bus, it is a branch of it, with its
        // name, which it does not show until asked.
        for (const Bus &other : sheet.buses) {
            if (isOnWire(other.points, points.first()) || isOnWire(other.points, points.last())) {
                bus.name = other.name;
                bus.namesAt.clear();
                break;
            }
        }
        sheet.buses.append(bus);
        name = actionName(Action::Bus) + QLatin1Char(' ') + bus.name;
    } else {
        // Drawn back over itself, it is laid as wires that cover each
        // stretch once.
        QList<Wire> pieces;
        for (const QList<Point> &piece : wiresNotTurningBack(points)) {
            Wire wire;
            wire.id = pieces.isEmpty() ? id : newObjectId();
            wire.points = piece;
            pieces.append(wire);
        }
        // Their ends on buses enter them at 45 degrees, the first as well;
        // where one ends on another, it joins it.
        const Sheet without = sheet;
        for (int i = 0; i < pieces.size(); ++i) {
            Sheet others = without;
            for (int j = 0; j < pieces.size(); ++j) {
                if (j != i)
                    others.wires.append(pieces.at(j));
            }
            Wire wire = pieces.at(i);
            wire.points = withBusEntries(wire.points, others, design.library,
                                         m_canvas->gridStep());
            sheet.wires.append(wire);
            ids.insert(wire.id);
        }
        name = actionName(Action::Wire);
    }
    name += QStringLiteral(" (") + sheetName(sheet, m_sheet) + QLatin1Char(')');
    m_document->change(name, design, m_sheet, ids);
    emit changed();
}

void SheetEditor::updateWire()
{
    const Sheet *sheet = currentSheet();
    if (sheet == nullptr) {
        m_wiring = false;
        m_wirePoints.clear();
        emit changed();
        return;
    }
    m_preview = *sheet;
    if (m_lines == Lines::Drawing) {
        if (!m_wirePoints.isEmpty() && m_wirePoints.last() != m_wireCursor) {
            SheetGraphic line;
            line.graphic = lineBetween(m_wirePoints.last(), m_wireCursor);
            line.graphic.width = m_nextLineWidth;
            line.style = m_nextLineStyle;
            m_preview.graphics.append(line);
        }
    } else if (!m_wirePoints.isEmpty()) {
        Wire wire;
        wire.points = m_wirePoints
                      + wireRoute(m_wirePoints.last(), m_wireCursor, m_wireSwapped, m_wireSlanted);
        if (wire.points.size() >= 2 && m_lines == Lines::Buses) {
            Bus bus;
            bus.points = wire.points;
            bus.name = nextBusName(m_document->design().schematic);
            m_preview.buses.append(bus);
        } else if (wire.points.size() >= 2) {
            // Shown as it will enter the buses it ends on.
            wire.points = withBusEntries(wire.points, *sheet, m_document->design().library,
                                         m_canvas->gridStep());
            m_preview.wires.append(wire);
        }
    }
    emit changed();
}

void SheetEditor::refreshPreview()
{
    // A change while dragging (Undo, Delete) leaves the copy of the sheet the
    // drag was begun on behind: the drag ends, as Esc ends it, so that the
    // drop does not bring that copy back. The drop's own step comes after
    // the drag has ended.
    if (m_dragging) {
        m_dragging = false;
        m_pressed = false;
        emit changed();
        return;
    }
    if (m_wiring)
        updateWire();
    else if (m_placing)
        updateFloating();
}

void SheetEditor::apply(const QString &action, const Sheet &edited)
{
    Design design = m_document->design();
    if (design.schematic.sheets.at(m_sheet) == edited)
        return;
    const QString name = stepName(action);
    design.schematic.sheets[m_sheet] = edited;
    m_document->change(name, design, m_sheet, m_selection);
}

QString SheetEditor::stepName(const QString &action) const
{
    return stepName(action, *currentSheet(), chosenIds());
}

QString SheetEditor::stepName(const QString &action, const Sheet &objects,
                              const QSet<ObjectId> &ids) const
{
    const Sheet *sheet = currentSheet();
    QStringList names;
    for (const Component &component : objects.components) {
        if (ids.contains(component.id))
            names.append(component.designator);
    }
    for (const PowerSymbol &power : objects.powerSymbols) {
        if (ids.contains(power.id))
            names.append(power.name);
    }
    for (const Label &label : objects.labels) {
        if (ids.contains(label.id))
            names.append(label.text);
    }
    for (const Bus &bus : objects.buses) {
        if (ids.contains(bus.id))
            names.append(bus.name);
    }
    const int others = int(ids.size() - names.size());
    std::sort(names.begin(), names.end());
    if (names.size() > NAMED_COMPONENTS) {
        names = names.mid(0, NAMED_COMPONENTS);
        names.append(QStringLiteral("…"));
    }
    QString what = names.join(QStringLiteral(", "));
    if (others > 0) {
        if (!what.isEmpty())
            what += QStringLiteral(", ");
        what += tr("objects") + QStringLiteral(": ") + QString::number(others);
    }
    return action + QLatin1Char(' ') + what + QStringLiteral(" (") + sheetName(*sheet, m_sheet)
           + QLatin1Char(')');
}

QString SheetEditor::actionName(Action action)
{
    switch (action) {
    case Action::Move:
        return tr("Move");
    case Action::Rotate:
        return tr("Rotate");
    case Action::Mirror:
        return tr("Mirror");
    case Action::Flip:
        return tr("Mirror vertically");
    case Action::Delete:
        return tr("Delete");
    case Action::Place:
        return tr("Place");
    case Action::Copy:
        return tr("Copy");
    case Action::Cut:
        return tr("Cut");
    case Action::Paste:
        return tr("Paste");
    case Action::Duplicate:
        return tr("Duplicate");
    case Action::Wire:
        return tr("Wire");
    case Action::Value:
        return tr("Change value");
    case Action::Designator:
        return tr("Change designator");
    case Action::Footprint:
        return tr("Change footprint");
    case Action::OffBoard:
        return tr("Take off board");
    case Action::OnBoard:
        return tr("Put on board");
    case Action::Rename:
        return tr("Rename");
    case Action::Bus:
        return tr("Bus");
    case Action::AddName:
        return tr("Add name");
    case Action::Power:
        return tr("Change power");
    case Action::Comment:
        return tr("Change comment");
    case Action::Lock:
        return lockPartsName(true);
    case Action::Unlock:
        return lockPartsName(false);
    case Action::JoinWires:
        return tr("Join wires");
    case Action::SeparateWires:
        return tr("Separate wires");
    case Action::PlaceContacts:
        return tr("Place wire pads");
    case Action::Unit:
        return tr("Change unit");
    case Action::Line:
        return tr("Line");
    case Action::LineStyle:
        return tr("Change line style");
    case Action::LineWidth:
        return tr("Change line width");
    case Action::Text:
        return tr("Text");
    // Also the board's, one string to translate.
    case Action::EditText:
        return tr("Edit text");
    case Action::TextHeight:
        return tr("Letter height");
    case Action::TextFrame:
        return tr("Frame");
    case Action::TextLeader:
        return tr("Leader");
    // The board's, one string to translate.
    case Action::LineToPart:
        return BoardEditor::actionName(BoardEditor::Action::LineToPart);
    case Action::ValueNote:
        return tr("Value note");
    case Action::AddToNote:
        return tr("Add to note");
    case Action::RemoveFromNote:
        return tr("Remove from note");
    }
    return QString();
}

QString SheetEditor::lineStyleName(LineStyle style)
{
    switch (style) {
    case LineStyle::Solid:
        return tr("solid");
    case LineStyle::Dashed:
        return tr("dashed");
    case LineStyle::DashDot:
        return tr("dash-dot");
    case LineStyle::Double:
        return tr("double");
    }
    return QString();
}

QString SheetEditor::sheetName(const Sheet &sheet, int index)
{
    return sheet.title.isEmpty() ? tr("Sheet %1").arg(index + 1) : sheet.title;
}

int SheetEditor::sheetCalled(const QList<Sheet> &sheets, const QString &name, int except)
{
    for (int i = 0; i < sheets.size(); ++i) {
        if (i != except && sheetName(sheets.at(i), i).compare(name, Qt::CaseInsensitive) == 0)
            return i;
    }
    return -1;
}

QString SheetEditor::sheetNameTakenMessage(const QString &name)
{
    return tr("There is already a sheet called %1").arg(name);
}

} // namespace ppcb
