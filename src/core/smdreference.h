#pragma once

#include <QList>
#include <QString>

namespace ppcb {

// The reference of parts on the surface of the board: their packages, and
// the codes small ones are marked with in place of their names.

// What a part of a marking code is.
enum class SmdKind {
    Npn,
    Pnp,
    NMosfet,
    PMosfet,
    Diode,
    DiodesInSeries,
    DiodesCommonCathode,
    DiodesCommonAnode,
    Schottky,
    SchottkyInSeries,
    SchottkyCommonCathode,
    SchottkyCommonAnode,
    Zener,
    Regulator,
};

// A code and a part marked with it; another maker may put the same code on
// another part, so a code may be listed more than once.
struct SmdMarking
{
    QString code;
    QString part;
    SmdKind kind = SmdKind::Npn;
    // Its limits, or the voltage of a zener: "45 V, 0.1 A".
    QString ratings;
    QString package;
    // What its pins 1, 2 and 3 are: "B E C"; empty for two pins.
    QString pins;
};

// Every marking known, by code.
const QList<SmdMarking> &smdMarkings();
// Those 'text' may stand for, the codes equal to it first: by the code, the
// maker's letter or the date beside it left out (pA7, A7W) when no code is
// the whole text, by the start of the code, or by a piece of the part's name.
// All of them for an empty text.
QList<SmdMarking> smdMarkingsOf(const QString &text);

// What comes in a package.
enum class SmdUse { Passive, Tantalum, Electrolytic, Led, Diode, Transistor, PowerTransistor, Chip };
// How a package is soldered with a plain iron.
enum class SmdSoldering { Easy, Fair, Hard };

struct SmdPackage
{
    QString name;
    // Millimetres: "2.0 × 1.25".
    QString size;
    SmdUse use = SmdUse::Passive;
    // The power of a resistor of this size in watts, or the pitch of the pins
    // in millimetres; 0 where it says nothing.
    double power = 0;
    double pitch = 0;
    SmdSoldering soldering = SmdSoldering::Easy;
};

// The common packages, the passive ones first, each kind from the smallest.
const QList<SmdPackage> &smdPackages();

} // namespace ppcb
