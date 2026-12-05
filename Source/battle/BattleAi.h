// BattleAi.h -- the enemy turn's DECISION, and only the decision: `BattleUnit::setAiTargetList(std::string)` 0x1bde3d4,
// reached from `autoCmdInput` 0x1bbf7ac (which `MonsterUnit`/`EnemyUnit::checkCmdInput` call before
// `changeState(3,0)`). Per unit, per enemy turn: the passive-0x6b override (confusion/charm picks a random target and
// RETURNS); the `AIMstList` rows in FILE ORDER (`w7VR6ypY` is stored, not a sort key); every term AND-ed through
// `checkAiActionTerm` 0x1bdfcbc; `canBeDamaged() && canBeMoved()` then the `getPercent` roll; `searchAiTarget`
// 0x1be8b3c; then commit -- the target joins the list and `addAIExecuteList` 0x1be89cc bumps the row's record (+0x638).
// The FIRST row that produces an action wins. Named, not defaulted: an unread term arm, a non-`random` search term, an
// `ActTarget` arm needing the party list or a missing table FAIL the row, while an unresolved TARGET does not.
#pragma once

#include "MainScene.h"  // the Axmol umbrella + the project convention

#include "BattleState.h"
#include "HostData.h"

/** One row's outcome. `why` carries the row-by-row trace (bounded) -- the observable this slice exists for. */
struct BattleAiDecision
{
    bool decided = false;
    int rowIndex = -1;               // 0-based, the row's position in the aiId's list (the client's walk order)
    std::string actionName;          // wait · turn_end · attack · guard · skill
    int skillIndex         = -1;     // the `skill` TERM's slot; the row's action ints never name one (HostData sets -1)
    bool skillSlotFromTerm = false;  // true when a `skill` term selected it (the client's `[unit+0x358]` write)
    int actTarget          = 0;      // the row's `piK07TV4`
    int targetSlot         = 0;      // 1-based slot resolved for the action (0 = unresolved) -- see targetIsOwnSide
    // `targetSlot` indexes opponents only as far as the issue path goes: an own-side arm's drawn member is DISCARDED
    // and the action is issued on the caster (one destination, so party slot 1 and enemy index 1 collide).
    bool targetIsOwnSide = false;
    int roll             = 0;     // the 1..100 draw that decided the winning row
    float percent        = 0.0f;  // the row's `ixDq7yJ8`
    // The match was a `wait`/`turn_end` row: the unit's own end state (client states 9/10), no actor action. The
    // walk stopped there (`setAiTargetList` returns on ANY match), so this is the AI's "turn over" answer.
    bool endTurn = false;
    // `autoCmdInput` 0x1bbf7ac's gate fired (buff 0x35 or bad state 6): no row walked, no action chosen.
    bool gated = false;
    std::string why;  // the trace: one line per row walked, then the decision
};

/**
 * Decide -- and only decide -- what `self` does this enemy turn. Mutates NOTHING except the row record the client's
 * `addAIExecuteList` also writes on commit (`count += 1`, `lastTurn = turnCount`), and only when a row actually wins.
 * `seed == 0` means "pick one and print it", the same convention the encounter roll uses.
 */
BattleAiDecision battleAiDecide(BattleUnitState& self, BattleState& state, unsigned seed);

/**
 * Per-turn term census: `checkAiActionTerm` CALLS (a multi-candidate term counts once), their pass/fail split, and
 * the blocked terms. Limits: it cannot tell a correct `Fail` from a wrong one, and an arm dead behind an earlier
 * `return` stays invisible.
 */
void battleAiResetTermStats();
std::string battleAiTermStatsLine();

/** `PROBE_AI_CENSUS=1`: walk every `F_AI_MST` row through this file's term evaluator once, against the live state,
 *  and print the per-arm tally. Out-params are optional (`nullptr` = not wanted). */
void battleAiCensus(const BattleState& state,
                    int* rowsOut        = nullptr,
                    int* termsOut       = nullptr,
                    int* blockedRowsOut = nullptr);

/**
 * `BattleUnit::initTurn`'s AI-block tick (0x1baa0fc..0x1baa188): the TIMER view's elements 1..4 (block[20..23]) and
 * the counter view's element 0 (block[24]) advance by one when they are already running, each with its own guard --
 * timer 2 needs `> 0`, the rest `>= 1`. Nothing else in the block is touched there.
 */
void battleAiTurnInit(BattleUnitState& self);
