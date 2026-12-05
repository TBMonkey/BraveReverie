// BattleTurn.h -- the turn machine's shell: the seed (which side starts) and the alternation, made observable. The
// client's sequence (`turn_order_re.md` §7.11-7.13, §9/§9.1): SEED `initBattle` 0x1b0ae60 sets both counters
// (`initTurnCnt` 0x1b0af20), vcall 0x778 `setStartTurn` 0x1af91a0 = `setNowTurn(1)` (player first), then vcall 0x738
// `isTakenUnawares` 0x1af9f24 = (scene vcall 0x948 OR `+0x85`) AND NOT `isDisableUnawares` -- true sets `+0x100 = 2`;
// the flag is AUTHORED data (no client artifact), so it is an argument. ALTERNATION `getNextTurn` 0x1b050c0 is
// `nowTurn == 2 ? 1 : 2` -- no speed, no roll. TRANSITION `changeNextTurn` 0x1b0a9c0 in order: getAtkParty (0x788),
// getDefParty (0x790), `+0x100` = new side, `intTurnCnt`, BOTH parties' `changeTurn`, the ACTING party's `initTurn`
// (0x548 -> 0x1ba9eac). GATE `checkTurn` 0x1b0a7d8. Unmodelled, printed: per-unit `changeTurn`, `mgr+0x400`, morale.
#pragma once

#include "BattleState.h"

#include <functional>
#include <string>

class BattleTurn
{
public:
    /**
     * THE SEED -- the client's `initBattle` order: counters to 1, `setStartTurn()` (player first), then the
     * surprise override. `surprise` is AUTHORED (see the header); `source` is the sentence printed as its
     * provenance, so a run can never be read as a served value. Prints the decision.
     */
    static void seed(BattleState& state, bool surprise, const std::string& source, bool verbose);

    /**
     * THE TRANSITION -- `changeNextTurn` in its own order, gated by what `checkTurn` checks and the host can
     * evaluate (a pending battle-start list). Returns the side that now acts, or 0 when the gate refused.
     */
    static int advance(BattleState& state);

    /**
     * The VIEWS' two bridges, both optional (unset = the trace says the term could not be consulted):
     * `actionGate(side)` = "is this side's pipeline settled?" (the `checkTurn` pending-damage/VFX term) and
     * `turnInit(side)` = the client's `BattleUnit::initTurn` repair (`checkPosition` 0x1bab314).
     */
    using EnemyIssue = std::function<bool(int slot,
                                          const std::string& action,
                                          long long skillId,
                                          int targetSlot)>;  // false = no actor took it; never sets aiOutstanding
    static void setEnemyIssue(EnemyIssue fn);

    using CountFn = std::function<int()>;
    /** Fired once when the player's turn ends -- the ordinary `BattleScene::showTurnResult` banner's trigger
     *  (the host's `BattleScene::exitTurn(2)` moment; the DmgRank SS5 motion is event-only). */
    using TurnResultFn = std::function<void()>;
    static void setTurnResultHook(TurnResultFn fn);

    using SidePredicate = std::function<bool(int side)>;
    using SideCallback  = std::function<void(int side)>;
    static void setActionGate(SidePredicate fn);
    static void setTurnInit(SideCallback fn);

    /**
     * The end gates' inputs: `isBattleEnd` 0x1b0ac7c reads three counters the host keeps elsewhere -- the playing VFX
     * (`BishamonDataList::getCount(true)`), the damage (`DamageList::getCount()`) and the live items
     * (`BattleItemList::getCount()`; the chest is one). Unset = 0 and `isBattleEnd` says so.
     */
    static void setPendingGates(CountFn vfx, CountFn damage, CountFn items);

    /** `isBattleEnd` 0x1b0ac7c whole (`docs/decompiled/BattleManager__isBattleEnd.c`), 5 s grace included.
     * Not modelled: `+0x750`, `+0x1a0`, `+0x80`, 0x1ae4544. Returns 0/1/2. */
    static int isBattleEnd(BattleState& state);

    /** `getNextTurn` 0x1b050c0 -- strict alternation, 1 <-> 2. */
    static int nextSide(int nowTurn) { return nowTurn == 2 ? 1 : 2; }

    /**
     * `isStartBattle` -- `BattleManager+0x3ac`: 0 until `startBattle` 0x1b0af4c runs (the scene's entry state 6).
     * The input window AND the footer's `bigAND` read it, so a command cannot be issued during the entry.
     */
    static void setStartBattle(bool on);
    static bool startBattle();

    /** How many battle-start instances are still pending across both parties (the gate's own input). */
    static int pendingBattleStart(const BattleState& state);

    /** The probe: walk `turns` transitions, printing each one. Stops early on a refusal, and says so. */
    static void run(BattleState& state, int turns);

    /**
     * The input window: the acting side is the PLAYER, the pre-turn queues are drained (`checkTurn`'s term), and the
     * turn has not been handed over. `isStartTurn` 0x1afa388 is `isFinishedCommandInput` on party@0x310 (0x1aeb5c0) --
     * true when every unit is commanded or cannot act, so it gates the TURN START, not "input may begin".
     */
    static bool inputOpen(const BattleState& state);

    /**
     * The FOOTER's window -- narrower than `inputOpen`, and what `applyFooterEnable` must use: the client's `bigAND`
     * needs `isRepeatResetBtnActive()` (state 8, `waitChangeTurn`) AND `!isStartActionAliveUnitAll()` (0x1aed58c: an
     * alive unit without a command, `isStartAction` 0x1bbf86c's `+0x8c8`). It goes dark once all are commanded.
     */
    static bool commandWindow(const BattleState& state);

    /**
     * `BattleUnit::canBeMoved()` 0x1bc9838 -- no bad state 5, 3 or 8, and no buff 0x3d, 0x30 or 0x36. The
     * host has all six terms: `BattleUnitState::badStates` and the unit's `BattleUnitBuffList`.
     */
    static bool unitCanBeMoved(const BattleUnitState& u, const BattleUnitBuffList& buffs);

    /**
     * `BattleUnit::canBeDamaged()` 0x1bceda8 -- the host-evaluable terms: alive, not state 0xe, no bad state 8,
     * and the `BattleUnitSkillJump` / running-action terms the host does not model (named in the .cpp).
     */
    static bool unitCanBeDamaged(const BattleUnitState& u, const BattleUnitBuffList& buffs);

    /**
     * `BattleUnit::isActionEnable()` 0x1b8f894 = `canBeDamaged() && canBeMoved()` (56 bytes;
     * `docs/decompiled/BattleUnit__isActionEnable.c`). `isInputCmd` 0x1afa3e0 is the client's caller; `PlayerUnit`'s
     * two `isEnableAuto*` also tail-call it, but the FOOTER's AUTO/REPEAT enable is a SCENE predicate.
     */
    static bool unitActionEnable(const BattleUnitState& u, const BattleUnitBuffList& buffs);

    /**
     * `BattleUnit::isCmdInputEnable()` 0x1bd29bc, whole (`docs/decompiled/BattleUnit__isCmdInputEnable.c`): the
     * eight terms in the client's order. Returns nullptr when the unit may be commanded, else its FIRST failing
     * term's reason. The caller pre-tests scene gates first, so a refusal can name one of those.
     */
    static const char* cmdInputRefusal(const BattleState& state,
                                       const BattleUnitState& u,
                                       const BattleUnitBuffList& buffs);

    /**
     * The first ELIGIBLE player unit -- the slot the client's cmd-active pointer holds by default
     * (`PlayerParty::getCmdActiveUnit` 0x1ae825c / `setCmdActiveUnit` 0x1ae8264). The client sets it when the
     * player picks a unit, so ANY eligible unit may be commanded -- this is what the trace prints, not a gate.
     */
    static int activeUnit(const BattleState& state);

    /**
     * A cue/issue attempt -- `isCmdInputEnable` 0x1bd29bc as the host evaluates it: accepted only while the window is
     * open, the unit is on the acting side, alive, and has not finished this turn's command (0x1bd7e08). Every
     * acceptance and refusal prints its terms. The ORDER of commands is free -- any eligible slot may act.
     */
    static bool requestIssue(BattleState& state, int slot, int reserveCmd);

    /**
     * The action-pipeline term of `checkTurn`, asked the same way `advance` asks it -- the live step uses this
     * so it can WAIT quietly instead of announcing a turn end it will then refuse. Unset hook = true, and the
     * once-only notice says so.
     */
    static bool pipelineSettled(int side);

    /** The acting party is finished -- all its alive units have acted (the client's per-party check). */
    static bool turnFinished(const BattleState& state);

    /**
     * The live step -- the machine the scene runs on EVERY battle: the enemy's turn decides through the AI and ends
     * when its pipeline settles; the player's waits while input is open and advances when the acting party is
     * finished (`isFinishedCommandInput` 0x1aeb5c0) with the pipeline settled. `PROBE_TURN_DELAY` is a viewing settle.
     */
    static void tickLive(BattleState& state, int frame, int delayFrames);
};
