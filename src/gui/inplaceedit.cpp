#include "inplaceedit.h"

#include "canvasview.h"
#include "paint.h"

#include <QApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QTimer>
#include <QtMath>

namespace ppcb {

namespace {

// The frame of the box a text of lines is typed into.
const int BOX_FRAME_PIXELS = 2;

} // namespace

InPlaceEdit::InPlaceEdit(CanvasView *canvas, QObject *parent)
    : QObject(parent)
    , m_canvas(canvas)
{
}

void InPlaceEdit::open(const QString &text, const QRectF &rect, int letters, Place where,
                       bool lines)
{
    close(true);
    m_rect = rect;
    m_letters = letters;
    m_place = where;
    QWidget *edit = nullptr;
    if (lines) {
        auto *box = new QPlainTextEdit(text, m_canvas->viewport());
        box->setLineWrapMode(QPlainTextEdit::NoWrap);
        box->setTabChangesFocus(true);
        box->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        // Plain to see over the drawing: a bright frame, a block cursor.
        box->setStyleSheet(QStringLiteral("QPlainTextEdit { border: %1px solid %2; }")
                               .arg(BOX_FRAME_PIXELS)
                               .arg(paintcolor::selection().name()));
        box->setCursorWidth(box->fontMetrics().averageCharWidth());
        box->selectAll();
        // It grows with its lines.
        connect(box, &QPlainTextEdit::textChanged, this, [this]() { place(); });
        edit = box;
    } else {
        auto *line = new QLineEdit(text, m_canvas->viewport());
        line->selectAll();
        connect(line, &QLineEdit::returnPressed, this, [this]() { close(true); });
        edit = line;
    }
    edit->installEventFilter(this);
    connect(m_canvas, &CanvasView::viewMoved, edit, [this]() { place(); });
    m_edit = edit;
    place();
    edit->show();
    edit->setFocus();
}

void InPlaceEdit::place()
{
    if (m_edit.isNull())
        return;
    QWidget *edit = m_edit;
    // Over its place, at least wide enough to type a value into.
    const QRect place = m_canvas->mapFromScene(m_rect).boundingRect();
    const int least = edit->fontMetrics().averageCharWidth() * m_letters;
    int height = edit->sizeHint().height();
    if (auto *box = qobject_cast<QPlainTextEdit *>(edit)) {
        // A row for each line, and the frame and margins round them.
        const int rows = box->document()->blockCount();
        height = rows * box->fontMetrics().lineSpacing()
                 + 2 * (box->frameWidth() + qCeil(box->document()->documentMargin()));
    }
    if (m_place == Place::Over) {
        const int width = qMax(place.width(), least);
        edit->setGeometry(place.center().x() - width / 2, place.center().y() - height / 2, width,
                          height);
        return;
    }
    // No wider than what is left of the view right of the text.
    const int room = m_canvas->viewport()->width() - place.left();
    const int width = qMax(least, qMin(place.width(), room));
    const int below = place.bottom() + 1;
    const int top = below + height <= m_canvas->viewport()->height() ? below : place.top() - height;
    edit->setGeometry(place.left(), top, width, height);
}

void InPlaceEdit::close(bool keep)
{
    if (m_edit.isNull())
        return;
    const QString held = text();
    QWidget *edit = m_edit;
    m_edit.clear();
    // Hiding it takes its focus away: that must not end it again.
    edit->removeEventFilter(this);
    edit->disconnect(this);
    disconnect(m_canvas, nullptr, edit, nullptr);
    edit->hide();
    edit->deleteLater();
    m_canvas->setFocus();
    if (keep)
        emit accepted(held);
}

QString InPlaceEdit::text() const
{
    if (auto *box = qobject_cast<QPlainTextEdit *>(m_edit.data()))
        return box->toPlainText();
    if (auto *line = qobject_cast<QLineEdit *>(m_edit.data()))
        return line->text();
    return QString();
}

bool InPlaceEdit::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != m_edit.data())
        return QObject::eventFilter(watched, event);
    switch (event->type()) {
    case QEvent::ShortcutOverride: {
        // Esc and Enter belong to the line, not to the window's actions.
        const int key = static_cast<QKeyEvent *>(event)->key();
        if (key == Qt::Key_Escape || key == Qt::Key_Return || key == Qt::Key_Enter) {
            event->accept();
            return true;
        }
        break;
    }
    case QEvent::KeyPress: {
        const auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Escape) {
            close(false);
            return true;
        }
        // In a box of lines Enter keeps them and Ctrl+Enter begins a line.
        auto *box = qobject_cast<QPlainTextEdit *>(m_edit.data());
        if (box != nullptr && (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter)) {
            if (key->modifiers() & Qt::ControlModifier)
                box->insertPlainText(QStringLiteral("\n"));
            else
                close(true);
            return true;
        }
        break;
    }
    case QEvent::FocusOut:
        // A press of the panning buttons on the canvas takes the focus, but
        // the view only moves: the line keeps it. A short right click opens
        // a menu, which takes the focus again and ends the line.
        if (static_cast<QFocusEvent *>(event)->reason() == Qt::MouseFocusReason
            && (QApplication::mouseButtons() & (Qt::RightButton | Qt::MiddleButton))
            && (QApplication::focusWidget() == m_canvas
                || QApplication::focusWidget() == m_canvas->viewport())) {
            QWidget *edit = m_edit;
            QTimer::singleShot(0, edit, [edit]() { edit->setFocus(); });
            break;
        }
        close(true);
        break;
    default:
        break;
    }
    return QObject::eventFilter(watched, event);
}

} // namespace ppcb
