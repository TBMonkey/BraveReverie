// BattleUnitTick.h -- the client's per-unit INPUT tick: `checkCmdInput` 0x1bbf640 (the base, whose whole
// body is `mov w0, wzr; ret`), its `MonsterUnit` override 0x1b63510, `autoCmdInput` 0x1bbf7ac, and the idle
// arm `loopIdle` 0x1bbf4dc that dispatches them. It says WHEN a unit is asked and where its state lands;
// choosing an ACTION is `battleAiDecide` (BattleAi.h), which this module only reaches, through vtable slot
// 445. OURS -- stand-ins, each reported `battle.unported` once: `isEscape()` 0x1bd2734 is `false` until
// `setEscape` installs one; slot 445 is SKIPPED until `setTargetList` installs the body; `changeState`
// 0x1b8f0c8 assigns `u.state` and nothing more. `+0x954` is `getEscapeReadyFlg` 0x1b60a9c, and `!u.enemy`
// stands in for it; no host field sits at that offset. Not modelled: the target decision, entry hooks.

#pragma once

#include "BattleState.h"  // BattleUnitState (the client's `BattleUnit` fields) and BattleState (the lists)

#include <functional>
#include <string>
#include <vector>

// BattleAi's `battleAiDecide` re-implements `autoCmdInput`'s buff-0x35 / bad-state-6 gate to fill its
// `gated`; the gate now lives here, so that copy is redundant once a caller routes through this module.
namespace unitTick
{

// The one `battle.unported` emitter: a callee this module (or BattleCounter) cannot source is NAMED with its VMA
// rather than answered with an invented default. Returns `false`, the stand-in value every caller here wants.
bool reportUnported(const char* fn, const char* vma);

// @re[0x1bde3d4] BattleUnit::setAiTargetList
// The body of vtable slot 445 (`+0xde8`), installed by the host. With none installed the call is SKIPPED and
// reported: the client's is not a no-op, so skipping is a hole, not a default.
using TargetListFn = std::function<void(BattleUnitState&, BattleState&)>;
void setTargetList(TargetListFn fn);

// @re[0x1b6d750] BattleUnit::isEscape
// No slot and no host state of its own, so `setEscape` supplies the predicate; unset, it stands in as
// `false`, which leaves the early-return guard driven by `state` and `inputIssued` alone.
using EscapeFn = std::function<bool(const BattleUnitState&)>;
void setEscape(EscapeFn fn);

// @re[0x1b8f0c8] BattleUnit::changeState
// The stand-in sets `u.state = state`, arms state 9's `+0xe44` (0x1b8f374) and runs `initDead` on 0xd (0x1b8f40c);
// every other entry hook is unmodelled, and it reports once per (side, slot, state).
void changeState(BattleUnitState& u, BattleState& battle, int state, bool flag);

// @re[0x1bbf640] BattleUnit::checkCmdInput
// The BASE: always false. It is virtual; nothing here answers for a subclass.
bool checkCmdInputBase(const BattleUnitState& u);

// @re[0x1b63510] MonsterUnit::checkCmdInput
// Asks the base, calls `autoCmdInput` only if the base refused, and returns true either way (0x1b6353c).
// A base returning 1 is what suppresses the AI.
bool checkCmdInputMonster(BattleUnitState& u, BattleState& state);

// @re[0x1bbf7ac] BattleUnit::autoCmdInput
// The early-return guard, the input counter, the buff-0x35 / bad-state-6 gate, then one tail
// `changeState`: 3 on the AI path, 0xf on the player path.
void autoCmdInput(BattleUnitState& u, BattleState& state);

// @re[0x1349cf0] BattleUnitBuffList::exist
// Sourced here as "an ACTIVE buff carries `id`".
bool hasBuff(const BattleState& state, const BattleUnitState& u, int id);

// @re[0x1bb0ca0] BattleUnit::update
// The state dispatch: TRUE for every state 2..0xf and for 0x13/0x14/0x16/0x1d/0x25, FALSE for the 19 arms still inline
// in the client, so the caller keeps its own behaviour rather than meeting silence; handled arms share the tail.
bool update(BattleUnitState& u, BattleState& state, bool tickParam);

// @re[0x1bbf4dc] BattleUnit::loopIdle
// The idle arm's body, read whole: the AI arm consults `checkTurnAbility` and returns on a hit, the player arm
// forces `changeState(0xb)`, and both fall through to vtable slot 448 (`checkCmdInput`).
void loopIdle(BattleUnitState& u, BattleState& state);

// @re[0x1bd30f8] BattleUnit::checkTurnAbility
// A stand-in, reported once. Its walk runs over `+0x4d8`, the list `createTurnAbilityTurnWaitParamsList`
// 0x1bd2eb0 builds, which this host never fills; the client's own absent-list answer is 0, so the AI acts.
bool checkTurnAbility(BattleUnitState& u, BattleState& state);

// @re[0x1bcdfdc] BattleUnit::getAutoSkillTargetList
// The client's target-type switch (jump table 0x2f4293b) over `getOtherParty` slot 275 and `getMyParty` slot
// 274. `BattleUnitSkill` / `SkillMstBase` are unported, so the skill's type and range ARRIVE as arguments.
std::vector<const BattleUnitState*> getAutoSkillTargetList(const BattleUnitState& u,
                                                           const BattleState& battle,
                                                           int targetType,
                                                           int targetRange);

// @re[0x1bb16a0] BattleUnit::loopWait
// The pre-move WAIT: five blocked terms, then `+0x5d8` down one per call, or out to 9 / 0x23 / 0x2e / 5.
void loopWait(BattleUnitState& u, BattleState& state);

// @re[0x1bb0f74] BattleUnit::update
// Its state-5 arm, inline in the client's switch: `+0xe90` then `+0xe4c` down one per call, then state 6 once both
// are spent and no move-before anime is running.
void loopActionWait(BattleUnitState& u, BattleState& state);

// @re[0x1bb1fac] BattleUnit::loopBack
// The return's frame: `loopBackAction` gates it, `+0x50c` plays the back-hit once, then `changeState(+0xe68)`.
void loopBack(BattleUnitState& u, BattleState& state);

// @re[0x1bb2274] BattleUnit::loopEscape
// The escape's frame: once nothing runs it raises `+0x955` beside `changeState(9)`, then the raid-boss tail.
void loopEscape(BattleUnitState& u, BattleState& state);

// @re[0x1bbae60] BattleUnit::checkDying
// CGS 6 `dying` at or below 25 % HP when the unit owns that sheet, else CGS 1, else `changeDeadAnime(!flag)`.
void checkDying(BattleUnitState& u, bool flag);

// @re[0x1ba9eac] BattleUnit::initTurn
// Its three state transitions only, not the body's 1272 instructions: `changeState(2)`, `(0x2a or 0x2b)` and
// `(0x1d or 0x1e)`, each with the guard in front of it. TRUE when one of them ran.
bool initTurnState(BattleUnitState& u, BattleState& state);

// @re[0x1bb1a20] BattleUnit::loopAction
// The action's own frame, read from its DISASSEMBLY. It carries the per-turn budget: action type 0xa spends
// `maxActionCount` into `actionCount` (0x1bb1afc), and `actionCount`/`turnActionCount` rise together at 0x1bb1abc
void loopAction(BattleUnitState& u, BattleState& state);

// @re[0x1b65dec] MonsterUnit::initTurnChild
// The max comes from the parts row's two count columns, which the extractor does not carry, so `maxActionCount` keeps
// its default and an unmeasured row is reported; a measured one draws on the unit's own generator (BattleRandom.h).
void initTurnChild(BattleUnitState& u);

// @re[0x1b93740] BattleUnit::procCommand -> 0x1f44618
// The target-select arm: the command's first two tokens as the bounds of an INCLUSIVE draw on the target's own pair.
// A SET `flag` (the caller's first bool, 0x1b93740) skips it; the tail's `checkReserveState` is a reported stand-in.
bool procCommandTargetSelect(BattleUnitState& actor, const std::string& command, BattleUnitState& target, bool flag);

// @re[0x1bb130c] BattleUnit::update
// The post-switch block states 0xa/0x16/0x1d enter from the jump table: `procSkill(false)`, then a unit STILL at 0x13
// leaves for 0x14 only when the other party's turn is over and no damage is landing.
void procSkillArm(BattleUnitState& u, BattleState& state);

// @re[0x1bb0e78] BattleUnit::update
// The state-9 arm: `+0xe94` counts down, then the byte `+0xe80` parks the unit on 0x14 or `+0xe44` counts to 0xb.
void loopBlockedFrames(BattleUnitState& u, BattleState& state);

// @re[0x1bb1360] BattleUnit::update
// The tail's last test, after every handled arm: a unit whose `+0x310` reads 0x14 gets `checkCounterAttack` in that
// same frame -- the state-0x13 exit (0x1bb135c) and arm 0x9's flag (0x1bb1118) both arrive that way.
void counterAttackArm(BattleUnitState& u, BattleState& state);

// @re[0x1bb0e8c] BattleUnit::update
// The state-0xd arm: `deadStateFrames` counts down, then a targeted move position of 1 resets the manager's reserve
// before the unit drops to 0xe.
void loopDeadFrames(BattleUnitState& u, BattleState& state);

// @re[0x1bb03d0] BattleUnit::changeTurn
// Only `+0xe80`'s clear (0x1bb03fc) is carried: the other fourteen stores, the three list drains, slots 292/377 and
// the `+0xfe0` `std::map` all sit on fields this host lacks, so the tail is one seam.
void changeTurn(BattleUnitState& u, BattleState& state);

// @re[0x1bb49c8] BattleUnit::checkCounterAttack
// The guard, both `+0xe80` clears and the raise 0x1bb4b04-0x1bb4d48, whose five entry vcalls read the queue's own
// fields; the three MST dictionaries and `BattleUnitSkill` are the seam. Gated on the pending array `+0x1088`.
void checkCounterAttack(BattleUnitState& u, BattleState& state);

// @re[0x1b63564] BattleUnit::getOtherParty
// vtable slot 275: a monster answers `BattleState::shared()->getPlayerParty()`, a player `getEnemyParty()` 0x1c32f70.
const std::vector<BattleUnitState>& otherParty(const BattleUnitState& u, const BattleState& state);

// @re[0x1aeba70] BattleParty::isEndTurn
// Every unit's `isTurnEnd` 0x1bd4400 -- `+0x618` empty, then state 0xe or `isEndAction` 0x1bc5b60, both ported
// whole here. An empty party is vacuously true. Three field gaps, each reported: `+0x954`, `+0x10d8`, the damage list.
bool isEndAction(const BattleUnitState& u, const BattleState& state);
bool isTurnEnd(const BattleUnitState& u, const BattleState& state);
bool partyEndTurn(const std::vector<BattleUnitState>& party, const BattleState& state);

// @re[0x1bbca20] BattleUnit::initDead
// The entry only, 397 instructions short: `+0xfc0`'s clear and its buff-0x15 raise (0x1bbcaa4); `getObjectWithBuffID`
// is `hasBuff`, the same walk as `exist` 0x1b85640. Stand-ins: `+0xb28`, the morale bar, the dead log.
void initDead(BattleUnitState& u, BattleState& state);

}  // namespace unitTick
