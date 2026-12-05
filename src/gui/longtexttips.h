#pragma once

#include <QStyledItemDelegate>

namespace ppcb {

// Draws the items of a view as usual and, when the mouse rests on one
// whose text is cut short to fit, shows the whole text in a tip; an item
// shown whole gets none.
class LongTextTipDelegate : public QStyledItemDelegate
{
    Q_OBJECT

public:
    using QStyledItemDelegate::QStyledItemDelegate;

    bool helpEvent(QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option,
                   const QModelIndex &index) override;
};

} // namespace ppcb
