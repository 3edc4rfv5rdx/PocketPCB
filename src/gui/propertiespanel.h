#pragma once

#include "library.h"
#include "objectid.h"
#include "schematic.h"

#include <QList>
#include <QPair>
#include <QSet>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;

namespace ppcb {

class Document;
class BoardEditor;
class SheetEditor;

// The properties of the components chosen on the sheet: designator, value,
// footprint, whether the part is off the board, whether it is locked, the
// rated power of a resistor and a comment. With several chosen, a
// field shows what they all have, or stays empty saying they differ, and
// what is set there goes to them all as one step. The designator is set one
// component at a time; one another component has is shown in red. Enter or
// leaving a field sets what is typed, Esc takes it back. On the board it
// shows the components of the parts chosen there, the lock theirs, to be
// read only: they are edited on the sheet.
class PropertiesPanel : public QWidget
{
    Q_OBJECT

public:
    PropertiesPanel(Document *document, SheetEditor *editor, BoardEditor *board,
                    QWidget *parent = nullptr);

    // The panel's title, and the name of a footprint as a field and in messages.
    static QString propertiesTitle();
    static QString footprintTitle();
    // The value and the comment as fields and as columns of the BOM.
    static QString valueTitle();
    static QString commentTitle();
    // The rated power as a field and a menu, and what it offers: none, then
    // the standard powers (standardPowersMw()), each with its milliwatts.
    static QString powerTitle();
    // What an empty field shows when the things chosen differ in it.
    static QString differentMark();
    static QList<QPair<QString, int>> powerChoices();
    // True when every one of 'components' is of a part with a rated power.
    static bool havePower(const QList<Component> &components, const Library &library);

    // Shows the chosen components again. A field being typed in is left
    // alone while the same components stay chosen, unless 'force'.
    void refresh(bool force = false);
    // Puts the keyboard in the first field that may be typed in: the
    // designator, or with several chosen the value.
    void focusFirstField();

protected:
    // Esc in a field takes back what was typed there.
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void commitDesignator();
    void commitValue();
    void commitFootprint(int index);
    void commitOffBoard();
    void commitLocked();
    void commitPower(int index);
    void commitUnit(int index);
    void commitComment();
    // Red when the designator typed is another component's.
    void markDesignator();
    // True when 'field' keeps what the user is typing.
    bool isTyping(const QWidget *field, bool force) const;

    Document *m_document;
    SheetEditor *m_editor;
    BoardEditor *m_board;
    // The components shown.
    QSet<ObjectId> m_ids;
    QLabel *m_heading = nullptr;
    QLineEdit *m_designator = nullptr;
    QLineEdit *m_value = nullptr;
    QComboBox *m_footprint = nullptr;
    QCheckBox *m_offBoard = nullptr;
    QCheckBox *m_locked = nullptr;
    QComboBox *m_power = nullptr;
    // The unit of one component of a part of several.
    QComboBox *m_unit = nullptr;
    QLineEdit *m_comment = nullptr;
    // The value, the comment differs between the components shown.
    bool m_valuesDiffer = false;
    bool m_commentsDiffer = false;
};

} // namespace ppcb
