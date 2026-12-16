#pragma once

#include "topology/Network.h"

#include <QList>
#include <QString>
#include <optional>

// Ready-made experiments with a simulated network: what if a cable breaks, a
// router fails, an address is used twice? They are worked out on a copy with the
// same Simulator as a ping sent by hand, so every statement in a result is
// something the simulator really did.
namespace Topo {

struct Simulation
{
    QString id;    // "cable"
    QString title; // "Break a cable"
};

struct SimulationResult
{
    QString text;      // everyday words; paragraphs separated by an empty line
    QString technical; // the single pings
    std::optional<Network> changed; // the network with the fault; empty when nothing was changed
    int from = 0;      // a ping that shows the point, to be played
    QString target;
};

// The ones that make sense for this network. Cheap: nothing is simulated yet.
QList<Simulation> simulationsFor(const Network &network);

// Empty when the network does not have what this one needs.
std::optional<SimulationResult> simulate(const QString &id, const Network &network);

// With more end devices only this many take part; the result says so.
constexpr int kMostSimulated = 12;

} // namespace Topo
