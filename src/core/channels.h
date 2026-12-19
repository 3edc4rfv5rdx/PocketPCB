#pragma once

#include "objectid.h"

#include <QList>

#include <functional>

namespace ppcb {

struct Design;

// The same circuit several times on one board: the drivers of four lamps
// with their pads, the two sides of an amplifier. Each channel is a list of
// placements; those at one index do the same in each, and the first is the
// largest.
struct Channels
{
    QList<QList<ObjectId>> channels;
};

// The repeated circuits of the board of 'design', each placement in one of
// them at most. They are found by the connections: from parts alike (of one
// part and footprint), over the nets of the same pads, to parts alike again,
// as long as each channel has exactly one such part at either end. A net
// the channels share, such as the ground, leads nowhere. Circuits of fewer
// than CHANNEL_PARTS parts are none, nor those of parts of two pads whose
// nets differ in the number of pads. 'goOn', when set, is asked on the way;
// false stops the search, and those found by then are given.
constexpr int CHANNEL_PARTS = 3;
QList<Channels> repeatedChannels(const Design &design, const std::function<bool()> &goOn = {});

} // namespace ppcb
