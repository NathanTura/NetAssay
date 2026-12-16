#pragma once

#include "topology/Network.h"

#include <QRandomGenerator>
#include <QStringList>

// A simulated network with a hidden mistake, to be found by looking and pinging.
// The network worked before the mistake was made, and it counts as repaired when
// everyone reaches everyone again, however that was done.
namespace Topo {

enum class ChallengeLevel { Easy, Medium, Hard };
QString levelName(ChallengeLevel level); // "Easy"

struct Challenge
{
    ChallengeLevel level = ChallengeLevel::Easy;
    Network broken;
    Network healthy;
    int from = 0;       // a ping that should work and does not
    int to = 0;
    bool byName = false;
    QString target;     // its address or name
    QString complaint;  // "PC1 cannot reach PC2."
    QStringList hints;  // from a vague one to a plain one
    QStringList solution;
    int suspect = 0;    // the device of the first mistake
};

Challenge makeChallenge(ChallengeLevel level, QRandomGenerator &random);

// Every end device of the healthy network still exists and reaches every other
// one, by address and, where a DNS server is set, by name.
bool isRepaired(const Network &network, const Network &healthy);

} // namespace Topo
