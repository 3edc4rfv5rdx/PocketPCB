#pragma once

#include "project.h"

#include <QPointF>

#include <optional>

namespace ppcb {

// 'design.board' with its piece of track 'moved.id' where 'moved' has it,
// level, upright or at 45 degrees, however far off, and joined there again
// to the rest of its track by ways round the copper of other nets, the
// edge of the board, the holes and the keep-out areas. The piece keeps the
// stretch round its point nearest to 'at' (millimetres) that is clear. The
// rest of the track on either side, up to a pad, a via, a wire link or a
// fork, is kept as far as a way from it to the piece leaves the track
// shortest. All on the side the piece is on: no via is put, and the tracks
// of other nets stay as they are. Nothing when the piece is not clear at
// 'at', another track ends on its middle, or there is no way.
std::optional<Board> withPieceJoinedRound(const Design &design, const Track &moved,
                                          const QPointF &at);

} // namespace ppcb
