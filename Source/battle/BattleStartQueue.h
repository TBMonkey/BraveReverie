// BattleStartQueue.h -- the pre-turn battle-start phase: arm every unit's queue at battle start, drain
// it once, and print each value consulted so the phase is observable apart from turn order.
// Why its own module: the client runs this drain BEFORE turn 1; BattleTurn owns everything after it.
// Client rules and their evidence: `mechanics_research/turn_order_re.md` §9 and §9.1 (the audit-corrected
// `initTurn` polarity). Probe knobs are documented in the probe router.
// Not modelled, and named in the trace: the client's own arm source (an authored fixture stands in),
// its bad-state / nullify-buff gates (this host has neither list), the cross-party interleave, and the
// action type its unresolved slot picks.

#pragma once

#include "BattleState.h"

#include <string>

class BattleStartQueue
{
public:
    // @re[0x1bd3a04] BattleUnit::createBattleStartAbilityParamsList -> procId 0x67 (103)
    // Arm one instance per fixture row whose procId is 103, per unit, in file order -- the host's
    // stand-in for the client's passive-list order; clears each list first, as the client rebuilds.
    static int arm(BattleState& state, const std::string& fixturePath);

    // @re[0x1bd3c20] BattleUnit::checkBattleStartAbility -> LIFO drain, gates, inclusive roll
    // One attempt per unit per pass: `block` walks parties then units, `alternate` walks sides per
    // unit. Prints the trace, returns how many fired, and never moves the turn counter.
    static int run(BattleState& state, bool block, unsigned seed);

    // @re[0x1ba9eac] BattleUnit::initTurn -> changeState(2) polarity (turn_order_re.md §9.1)
    // Action-ready as a pure function: fires when no param is active or the active one is armed; a
    // spent param withholds it.
    static bool actionReadyAtTurnInit(bool paramActive, bool armed);
};
