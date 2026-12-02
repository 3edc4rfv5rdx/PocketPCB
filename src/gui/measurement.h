#pragma once

#include <QString>

class QFont;
class QLineF;
class QPainter;

namespace ppcb {

// "Measure": the mode of the library editor and the tool of the board.
QString measureTitle();

// A measurement from the first end of 'line' to its second, in
// millimetres of the painter's drawing: a dashed line, a ring at each end
// and, by the second end, a dark plate with its length and its distances
// across and up and down in 'font'; the same size on the screen at any
// zoom.
void paintMeasurement(QPainter &painter, const QLineF &line, const QFont &font);

} // namespace ppcb
