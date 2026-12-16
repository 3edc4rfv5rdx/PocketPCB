#pragma once

#include "board.h"
#include "library.h"
#include "schematic.h"

#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

namespace ppcb {

// The bill of materials: the components of the schematic but the wire pads
// (isWirePadComponent(), a pad, nothing to buy), those of one part with the
// same value, footprint, rated power and comment in one row. The
// parts not on the board are there too, and the mating parts of connectors.
struct BomRow
{
    // The group of the part (bomGroup() of Part::group); empty for a part without one or
    // missing from the library.
    QString group;
    // The designators, in the order designatorLess() gives; the units of a
    // part of several sharing one are it once.
    QStringList designators;
    QString part;
    QString value;
    QString footprint;
    int powerMw = 0;
    QString comment;
    // The components of the row, on whatever sheet; for a row of wire
    // links, the links.
    QSet<ObjectId> ids;
    // A row of the board's wire links (linkRows()) of one kind and one
    // length, in nanometres: for a bare link the span between its holes,
    // as such links are bought bent (the wire to cut is bareLinkLength()),
    // for an insulated one the wire to cut
    // (insulatedLinkLength()). Its part, value,
    // footprint and comment are empty.
    bool link = false;
    // A row of MATING_GROUP: the mating part 'part' (Part::mating), with its
    // value, once for each of the components 'designators' and 'ids' name.
    // Its footprint and comment are empty.
    bool mating = false;
    bool insulated = false;
    Coord length = 0;
};

// The rows of 'schematic', their groups taken from 'library': the rows of
// a group together, the groups in the order of their first designators,
// those without a group last; within a group, rows by their first
// designators. The mating parts follow in MATING_GROUP, a row for each
// mating part, by their first designators.
QList<BomRow> bomRows(const Schematic &schematic, const Library &library);

// The footprints every part of 'rows' allows (Part::footprints), in the
// order of the first one's; none when a part is missing from 'library'. Rows
// of wire links and of mating parts have no footprint and are left out.
QStringList commonFootprints(const QList<BomRow> &rows, const Library &library);

// The rows of the wire links of 'board', all of LINK_GROUP: one for the
// bare links of each length, the distance between their holes, and one
// for the insulated ones of each length, that distance and a share more
// for the way round, a lead at each end, rounded up (insulatedLinkLength()).
// Rows by their first designators.
QList<BomRow> linkRows(const Board &board);
// The length of insulated wire to cut for a link whose holes are 'apart'.
Coord insulatedLinkLength(Coord apart);
// The length of bare wire to cut for a link of 'span': a lead at each end,
// rounded up to whole millimetres.
Coord bareLinkLength(Coord span);

// The rated power, in milliwatts, the most components of 'schematic' have:
// the lower of those as many have; 0 when none has a power.
int commonPowerMw(const Schematic &schematic);

// True when designator 'a' comes before 'b': by their letters, then by the
// number after them, so that R2 comes before R10.
bool designatorLess(const QString &a, const QString &b);

// 'designators', in the order designatorLess() gives, as a row of the bill
// of materials writes them: three or more of one prefix numbered one after
// another as "J1...J49", with 'rangeMark' between the two, the rest one by
// one, ", " between.
QString designatorRanges(const QStringList &designators,
                         const QString &rangeMark = QStringLiteral("..."));

// A table, its first row the heading; a later row of one field, when the
// heading has more, is the heading of a group.
// As comma separated values: a field
// holding a comma, a quote or a line break is quoted, its quotes doubled;
// lines end with "\r\n".
QString csvOf(const QList<QStringList> &table);
// The same as plain text: each column as wide as its widest field (group
// headings left out), two spaces between, a line of dashes under the
// heading, a group heading after "=== " and an empty line before it unless
// it follows the rule.
QString plainTextOf(const QList<QStringList> &table);

} // namespace ppcb
