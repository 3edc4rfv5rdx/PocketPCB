#pragma once

#include "project.h"

#include <QSet>
#include <QString>

#include <functional>
#include <optional>

namespace ppcb {

// Laying the tracks of the board by the program (tz-add.md, Autorouter).
// Fewer vias come before shorter tracks. Each connection still to be made
// (ratsnest()), those of a group of pins first, then the shortest, is laid by the grid search (gridRoute())
// on a grid of half the board's step and no coarser than 0.635 mm, on both sides of a board of two, in
// eight directions: from the pads of one group of copper to those of the
// other, keeping the clearance of the net classes from copper of other
// nets, from holes and from the edge of the board. On the top straight
// pieces go level more cheaply, on the bottom upright; on a board with copper
// on one side (or on any, as asked: WireLinks) a wire link leaps what a track
// cannot pass or would go far round. Where a track of its class's width does not pass, one not of the
// power class is narrowed for a short piece to a narrower width of the rules
// (Track::necked). A step nearer to other copper than it need be costs more. The
// tracks laid are then spread (withTracksSpread()), unless stopped or that
// cuts a copper area so that more is left to lay; the
// tracks already there are kept as they are.

// Where the autorouter may lay wire links.
enum class WireLinks {
    None,
    // On a board with copper on one side only.
    OneSide,
    // On any board: on one of two sides too, where tracks and vias find no
    // way. The wire lies on the side of the parts over its copper, as the
    // solder mask keeps them apart.
    Any,
};

struct AutorouteResult
{
    Board board;
    // The connections there were to lay at first, those laid (how many
    // fewer are unrouted than at first), those still unrouted at the end,
    // and the vias and the wire links this run laid.
    int total = 0;
    int routed = 0;
    int unrouted = 0;
    int vias = 0;
    int links = 0;
    // The nets of the connections still unrouted.
    QSet<QString> unroutedNets;
    // The places a track was narrowed (Track::necked): each run of narrowed
    // tracks joined end to end is one.
    int narrowPlaces = 0;
    // Stopped by 'progress' before all were tried.
    bool stopped = false;
};

// The board of 'design' with the wire links 'links' taken away and laid as
// tracks and vias, where their copper, the fills of the areas too, does not
// join their pads without; nothing when that leaves more connections of their
// nets to lay than now.
std::optional<Board> withLinksAsTracks(const Design &design, const QSet<ObjectId> &links);

// The vias, the wire links and the narrow places of 'result' counted: those
// on its board that were not on 'before', the board before the first run when
// there were several.
void countLaid(AutorouteResult &result, const Board &before);

// The board of 'design' with the connections of the nets 'nets' laid, of
// every net when it is empty. Connections with a pad off the outline are
// left. 'progress', when set, is asked before each connection with how many
// are done and how many there were at first, one more with 'links' for the
// links tried again at the end; false stops the routing, keeping what is
// laid. 'links' says where wire links may be laid.
AutorouteResult autorouted(const Design &design, const QSet<QString> &nets = {},
                           const std::function<bool(int done, int total)> &progress = {},
                           WireLinks links = WireLinks::OneSide);

} // namespace ppcb
