#pragma once

#include <QObject>
#include <QPointer>
#include <QRectF>

class QWidget;

namespace ppcb {

class CanvasView;

// A line on the canvas over a place of the scene, to type a text into where
// it stands: it goes with that place when the view is zoomed or scrolled.
// Enter or leaving it keeps what it holds, Esc drops it; a press of the
// panning buttons on the canvas leaves it open. Opened for lines, it is a
// box in which Ctrl+Enter begins a new line, growing with them.
class InPlaceEdit : public QObject
{
    Q_OBJECT

public:
    // The canvas must outlive the edit.
    explicit InPlaceEdit(CanvasView *canvas, QObject *parent = nullptr);

    bool isOpen() const { return !m_edit.isNull(); }
    // The letters the line holds at least, unless opened for more.
    static constexpr int EDIT_LETTERS = 12;
    // Where the line stands: over the middle of its place, or under it from
    // its left edge (over it when there is no room below), leaving a text
    // of any length in sight and the line beside where it begins.
    enum class Place { Over, Under };
    // Opens the line at 'rect' (scene millimetres) holding 'text', all of
    // it chosen, at least 'letters' wide; 'lines': text of several lines,
    // parted by '\n'. A line still open is closed first, keeping what it
    // holds.
    void open(const QString &text, const QRectF &rect, int letters = EDIT_LETTERS,
              Place where = Place::Over, bool lines = false);
    // Closes the line, if one is open; 'keep' sends what it holds through
    // accepted() once it is closed.
    void close(bool keep);

signals:
    void accepted(const QString &text);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    // Puts the line over its place as the view shows it now.
    void place();
    // What the line holds.
    QString text() const;

    CanvasView *m_canvas;
    // A QLineEdit, or a QPlainTextEdit for lines.
    QPointer<QWidget> m_edit;
    QRectF m_rect;
    int m_letters = EDIT_LETTERS;
    Place m_place = Place::Over;
};

} // namespace ppcb
