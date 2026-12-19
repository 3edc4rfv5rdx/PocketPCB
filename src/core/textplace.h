#pragma once

#include "board.h"
#include "library.h"

#include <QSet>

#include <functional>

namespace ppcb {

// What becomes of a text that covers nothing: it stays where it is, also
// to make room for none, or goes to its own part when another is about
// as near to it or nearer, or when that makes room.
enum class ClearTexts { Stay, ToTheirParts };

// 'board' with the texts of the placements 'ids', the designators and the
// values or the labels of wire pads, moved where they can be read: off the
// other texts of their side of the board, the pads, the holes and the other
// parts, and on the board. One that stands clear goes by 'clear'; another beside
// its part, the nearer the better, inside its drawing only when there is no
// room beside it. Where no place is clear it takes the one that covers
// least. The texts of the silkscreen are placed first, as if the labels that
// are on the screen only were not there, then these round them, whether the
// screen shows them now or not. Nothing else
// moves. The same board gives the same places. 'goOn', when set, is asked on
// the way; false stops the search at the best places found by then.
Board withTextsClear(const Board &board, const Library &library, const QSet<ObjectId> &ids,
                     ClearTexts clear = ClearTexts::Stay,
                     const std::function<bool()> &goOn = {});

} // namespace ppcb
