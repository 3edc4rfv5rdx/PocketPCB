#pragma once

#include "board.h"
#include "library.h"

#include <QSet>

#include <functional>

namespace ppcb {

// 'board' with the texts of the placements 'ids', the designators and the
// values or the labels of wire pads, moved where they can be read: off the
// other texts of their side of the board, the pads, the holes and the other
// parts, and on the board. One that stands clear stays; another goes beside
// its part, the nearer the better, inside its drawing only when there is no
// room beside it. Where no place is clear it takes the one that covers
// least; the labels that are
// on the screen only give way to the texts of the silkscreen. Nothing else
// moves. The same board gives the same places. 'goOn', when set, is asked on
// the way; false stops the search at the best places found by then.
Board withTextsClear(const Board &board, const Library &library, const QSet<ObjectId> &ids,
                     const std::function<bool()> &goOn = {});

} // namespace ppcb
