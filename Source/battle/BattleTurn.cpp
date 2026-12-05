// BattleTurn.cpp -- see the header for the client's sequence, the order of the transition, and what is not
// modelled. Every rule here names its instruction.

#include "BattleTurn.h"

#include "BattleBuffs.h"  // BattleUnitBuffList::active() -- the buff terms of canBeMoved/canBeDamaged

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "BattleAi.h"            // the enemy turn's decision
#include "BattleUnitTick.h"      // stage 0a (D-14): the client's door into it
#include "UnitView.h"            // `unitView`: the run header's per-slot equipment, resolved as the inputs resolved it
#include "BattleFieldEffects.h"  // the field areas decay on the same turn-end hook
#include "BattleStartQueue.h"    // the battle-start gate + the `initTurn` action-ready rule (slice 1)
#include "MainScene.h"           // the Axmol umbrella (the project convention)

namespace
{
// The views' bridges (see the header). Unset is a legal state: every use prints that the term was not
// consulted, so a build without actors says so rather than silently passing.
BattleTurn::SidePredicate s_actionGate;
BattleTurn::EnemyIssue s_enemyIssue;
BattleTurn::SideCallback s_turnInit;
BattleTurn::CountFn s_pendingVfx;
BattleTurn::CountFn s_pendingDamage;
BattleTurn::CountFn s_pendingItems;
BattleTurn::TurnResultFn s_turnResult;  // the per-turn popup
// `BattleManager+0x3ac` -- written 1 by `startBattle` 0x1b0af4c, cleared at `initBattle`.
bool s_startBattle = false;
// The `isBattleEnd` 5 s grace stamp (the client's `lRam0000000003ae5480`), reset per battle.
bool s_enemyEndStamped = false;
std::chrono::steady_clock::time_point s_firstEnemyEnd{};
// The live step's per-BATTLE state -- a wave re-seeds the counters to 1, so a stale key would skip the enemy
// turn's arming; `seed()` clears these (one battle, one machine).
int s_nextStep         = 0;
int s_announcedFor     = -1;
int s_announcedWaitFor = -1;
std::vector<int> s_aiDone;
bool s_aiOutstanding    = false;
int s_aiOutstandingSlot = -1;  // whose action the pipeline is settling (the cmd-0x3ec edge targets it)
int s_aiSelects         = 0;
int s_censusSaid        = -1;

/** "P1" / "E2" -- the same unit key the queue's trace uses. */
std::string unitKey(const BattleUnitState& u)
{
    return std::string(u.enemy ? "E" : "P") + std::to_string(u.slot);
}

/** THE A/B ARTIFACT -- one line per ISSUED action, the same shape both sides, so a recorded ORIGINAL run can be
 *  diffed against this host (`tools/ai_seq_diff.py`). `PROBE_AI_SEQ=<path>`, appended and flushed per line. */
void aiSeq(int turn,
           char side,
           int unit,
           const std::string& unitName,
           const std::string& action,
           long long skill,
           int target,
           int row,
           int roll,
           float percent)
{
    static const char* path = std::getenv("PROBE_AI_SEQ");
    if (path == nullptr || *path == '\0')
        return;
    std::ofstream out(path, std::ios::app);
    out << "AISEQ turn=" << turn << " side=" << side << " unit=" << unit << " action=" << action << " skill=" << skill
        << " target=" << target << " row=" << row << " roll=" << roll << " percent=" << static_cast<int>(percent)
        << " name=" << unitName << "\n";
    out.flush();
}

/** THE RUN'S IDENTITY -- one line per battle, asserted by the differ before it compares an action (a party, level or
 *  equipment difference voids every row): `AISEQHEADER mission=.. P1=<id>@<lv>/<lb>:<e1>+.. E1=.. env=.. src=..` */
void aiSeqHeader(const BattleState& state, const std::string& source)
{
    static const char* path = std::getenv("PROBE_AI_SEQ");
    if (path == nullptr || *path == '\0')
        return;
    const auto flat = [](std::string s) {
        for (char& c : s)
            if (c == ' ' || c == '\t' || c == '\n')
                c = '_';
        return s;
    };
    std::ofstream out(path, std::ios::app);
    out << "AISEQHEADER mission=" << state.setup().missionId;
    for (const BattleUnitState& u : state.party())
    {
        int item[7] = {0, 0, 0, 0, 0, 0, 0};
        for (const UnitEquipSlot& e : unitView(u.unitId, u.instanceId).equip)
            if (e.slot >= 1 && e.slot <= 6)
                item[e.slot] = e.itemId;
        out << " P" << u.slot << "=" << u.unitId << "@" << u.level << "/" << u.lbLevel << ":";
        for (int s = 1; s <= 6; ++s)
            out << (s > 1 ? "+" : "") << item[s];
        out << ":mt" << u.memberType;  // -1 = not a deck member; appended AFTER the equipment, so a parser that
                                       // splits on ':' sees it as an extra token and the old grammar still reads
    }
    for (const BattleUnitState& u : state.enemies())
        out << " E" << u.slot << "=" << u.unitId << "@" << u.level;
    out << " env=";
    bool first = true;
    for (const char* name : {"PROBE_PARTY", "PROBE_UNIT_LEVEL", "PROBE_ENEMY_HP", "PROBE_SLOT"})
        if (const char* v = std::getenv(name); v != nullptr && *v != '\0')
        {
            out << (first ? "" : "|") << name << "=" << flat(v);
            first = false;
        }
    if (first)
        out << "-";
    // The provenance sentence is long and prose-shaped; the header carries a clip, the log carries the whole thing.
    std::string src = flat(source.substr(0, source.find(' ')));
    if (src.size() > 32)
        src.resize(32);
    out << " src=" << (src.empty() ? std::string("-") : src) << "\n";
    out.flush();
}

/** Per unit of a party, in party order -- the two loops `BattleParty::initTurn`/`changeTurn` walk. */
template <typename Fn>
void forEachUnit(const std::vector<BattleUnitState>& units, Fn fn)
{
    for (const BattleUnitState& u : units)
        fn(u);
}

// The per-turn buff tick: `checkTurn` 0x1b0a7d8's tail -> `BattleParty::exitTurn` 0x1b0a950, ACTING party only ->
// `decStateTurn` 0x1bb02a8 -> `decTurn` 0x1b85abc. All units tick; the `+0x40` stale byte, then `update()`.
void tickBuffs(BattleState& state, int side)
{
    const bool enemy = (side != 1);
    const int count  = enemy ? static_cast<int>(state.enemies().size()) : static_cast<int>(state.party().size());
    for (int i = 1; i <= count; ++i)
    {
        BattleUnitBuffList& list = enemy ? state.enemyBuffs(i) : state.partyBuffs(i);
        if (list.all().empty())
            continue;
        const char* who = enemy ? "enemy" : "player";
        printf(
            "TURN:   the %s party's status lists tick -- `BattleParty::exitTurn` on the ACTING party only "
            "(-> `BattleUnit::decStateTurn` -> `BattleUnitBuffList::decTurn` 0x1b85abc)\n",
            who);
        list.decTurn();
        list.update();
    }
    // The field areas' own decay, at the client's point: `checkTurn` 0x1b0a7d8+0x190 calls
    // `BattleFieldEffectAreaList::decTurn` after `BattleParty::exitTurn`. See BattleFieldEffects.h.
    {
        const int removed = BattleFieldEffectList::shared().decTurn(side);
        if (removed != 0)
            printf("TURN:   the field-effect area list dropped %d expired area(s) (restTurn reached 0)\n", removed);
    }
}
}  // namespace

void BattleTurn::seed(BattleState& state, bool surprise, const std::string& source, bool verbose)
{
    s_startBattle = false;
    if (verbose)
        printf(
            "TURN: seed -- the client's `BattleManager::initBattle` 0x1b0ae60: counters to 1 (`initTurnCnt` "
            "0x1b0af20), vcall 0x778 `setStartTurn` 0x1af91a0 = `setNowTurn(1)`, then vcall 0x738 "
            "`isTakenUnawares` 0x1af9f24 (scene 0x948 OR `State+0x85`, AND NOT `isDisableUnawares` 0x1aedc00 = "
            "`mov w0,wzr; ret`)\n");
    // `initBattle` 0x1b0af20 seeds every counter in one block, `setStartTurn` (vcall 0x778) = `setNowTurn(1)`; set
    // each explicitly -- a second `seed` otherwise keeps the old `+0x104`/`+0x108` (surprise 2).
    state.setTurnCnt(1);
    state.setPlayerTurnCnt(1);
    state.resetPartyTurnCnts();
    // `BattleScene::initBattle` 0x1e4135c bumps the PLAYER party's `initTurn` at battle start (skipped only when
    // vcall `+0xa58` `isRankBattle()` is true), so the player's counter starts at 1 and the enemy's at 0.
    state.incPartyTurnCnt(false);
    state.setNowTurn(1);
    s_nextStep         = 0;
    s_announcedFor     = -1;
    s_announcedWaitFor = -1;
    s_aiDone.clear();
    s_aiOutstanding = false;
    s_aiSelects     = 0;
    s_censusSaid    = -1;
    if (surprise)
        state.setNowTurn(2);
    printf("TURN: seeded -- nowTurn=%d (%s first); surprise=%s; source: %s\n", state.nowTurn(),
           state.nowTurn() == 1 ? "PLAYER" : "ENEMY", surprise ? "yes" : "no", source.c_str());
    aiSeqHeader(state, source);
}

int BattleTurn::pendingBattleStart(const BattleState& state)
{
    int n = 0;
    forEachUnit(state.party(), [&n](const BattleUnitState& u) { n += static_cast<int>(u.battleStart.size()); });
    forEachUnit(state.enemies(), [&n](const BattleUnitState& u) { n += static_cast<int>(u.battleStart.size()); });
    return n;
}

void BattleTurn::setEnemyIssue(EnemyIssue fn)
{
    s_enemyIssue = std::move(fn);
}

void BattleTurn::setTurnResultHook(TurnResultFn fn)
{
    s_turnResult = std::move(fn);
}

void BattleTurn::setActionGate(SidePredicate fn)
{
    s_actionGate = std::move(fn);
}

void BattleTurn::setTurnInit(SideCallback fn)
{
    s_turnInit = std::move(fn);
}

void BattleTurn::setPendingGates(CountFn vfx, CountFn damage, CountFn items)
{
    s_pendingVfx    = std::move(vfx);
    s_pendingDamage = std::move(damage);
    s_pendingItems  = std::move(items);
}

int BattleTurn::isBattleEnd(BattleState& state)
{
    // `isBattleEnd` 0x1b0ac7c whole (docs/decompiled/BattleManager__isBattleEnd.c): NO early-out on a decided
    // result -- it reassigns `+0x3a4` every frame, which is how a latched defeat is overwritten by victory.
    static int lastPhase = -1;
    const auto say       = [](int phase, const char* text) {
        if (lastPhase != phase)
        {
            lastPhase = phase;
            printf("%s", text);
        }
    };
    static bool saidVfx = false, saidDamage = false, saidItems = false;
    if (!s_pendingVfx && !saidVfx)
    {
        saidVfx = true;
        printf(
            "BATTLEEND: the playing-VFX term is NOT consulted (no gate hook) -- `BishamonDataList::getCount(true)` "
            "is assumed 0\n");
    }
    if (!s_pendingDamage && !saidDamage)
    {
        saidDamage = true;
        printf(
            "BATTLEEND: the pending-DAMAGE term is NOT consulted (no gate hook) -- `DamageList::getCount()` is "
            "assumed 0\n");
    }
    if (!s_pendingItems && !saidItems)
    {
        saidItems = true;
        printf(
            "BATTLEEND: the battle-ITEM term is NOT consulted (no gate hook) -- `BattleItemList::getCount()` is "
            "assumed 0\n");
    }

    if (s_pendingVfx && s_pendingVfx() > 0)
        return 0;

    const bool playerEnded = state.sideEnded(/*enemy=*/false);
    const bool enemyEnded  = state.sideEnded(/*enemy=*/true);
    if (!playerEnded && !enemyEnded)
        return 0;

    if (playerEnded)
    {
        if (!pipelineSettled(/*enemy side*/ 2))
        {
            say(10,
                "BATTLEEND: the PLAYER party ended but an ENEMY unit is still acting (`BattleParty::isAction` "
                "0x1b0acd8) -- the battle stays open\n");
            return 0;
        }
        if (s_pendingDamage && s_pendingDamage() > 0)
        {
            say(11,
                "BATTLEEND: the PLAYER party ended but damage is still scheduled (`DamageList::getCount`) -- "
                "the battle stays open\n");
            return 0;
        }
        state.setBattleResult(2);
        if (!enemyEnded)
        {
            say(12,
                "BATTLEEND: the PLAYER party ended (`BattleParty::isEndBattle` 0x1aebad8) -- result 2 (DEFEAT), "
                "`BattleManager+0x3a4` = 2\n");
            return 2;
        }
        say(13,
            "BATTLEEND: BOTH parties ended -- the client falls through and overwrites the result with 1 "
            "(VICTORY) at 0x1b0ada4\n");
    }

    if (!enemyEnded)
    {
        say(14,
            "BATTLEEND: the enemy party has NOT ended -- and `MonsterParty::isEndBattleMultiDeadFlgStandAlone` "
            "0x1ae4544 (the multi-part path) is NOT modelled, so no victory can come from it here\n");
        return state.battleResult();
    }
    // The victory branch's pending checks sit inside a FIVE-SECOND grace (`4999 < now - stamp`); without the
    // escape a scheduled hit holds the battle open forever. The DEFEAT branch has none.
    using std::chrono::steady_clock;
    if (state.sideEnded(/*enemy=*/true) && !s_enemyEndStamped)
    {
        s_enemyEndStamped = true;
        s_firstEnemyEnd   = steady_clock::now();
    }
    const bool graceOver =
        s_enemyEndStamped &&
        std::chrono::duration_cast<std::chrono::milliseconds>(steady_clock::now() - s_firstEnemyEnd).count() > 4999;
    if (s_pendingDamage && s_pendingDamage() > 0 && !graceOver)
    {
        say(15,
            "BATTLEEND: the ENEMY party ended but damage is still scheduled (`DamageList::getCount`) -- the "
            "battle stays open (the client's 5 s grace still running)\n");
        return 0;
    }
    // 0x1b0ad94/0x1b0ae44: `BattleItemList::getCount()`. The chest is one, so the win waits for it -- the loot
    // precedes the celebration because of this counter, not a separate phase.
    if (s_pendingItems && s_pendingItems() > 0 && !graceOver)
    {
        say(17,
            "BATTLEEND: the ENEMY party ended but a battle item is still live (`BattleItemList::getCount` -- the "
            "treasure box counts) -- the battle stays open (the client's 5 s grace still running)\n");
        return 0;
    }
    state.setBattleResult(1);
    say(16,
        "BATTLEEND: the ENEMY party ended (`BattleParty::isEndBattle` 0x1aebad8, every unit's "
        "`BattleUnit::isEndBattle` 0x1bd4460) -- result 1 (VICTORY), `BattleManager+0x3a4` = 1; the turn machine "
        "STOPS here and the scene transition (`BattleScene::checkBattleEnd` 0x1e420cc + the win event) is not "
        "built yet (AX-118)\n");
    return 1;
}

bool BattleTurn::pipelineSettled(int side)
{
    return s_actionGate ? s_actionGate(side) : true;
}

int BattleTurn::advance(BattleState& state)
{
    // The battle's end comes first -- a turn cannot change after the result is decided (`isBattleEnd` 0x1b0ac7c,
    // polled by the client's `updateChild`, not by `changeNextTurn`; the host's machine is one loop).
    if (state.battleOver())
    {
        printf("TURN: changeNextTurn REFUSED -- the battle is over (result %d; see BATTLEEND)\n", state.battleResult());
        return 0;
    }
    // The gate, first: `checkTurn` 0x1b0a7d8 refuses while damage (0x1b0a7f0) or a Bishamon effect (0x1b0a800)
    // is pending, or the battle-start / revived lists (0x1b0a888/0x1b0a8a0); the host models the queue + pipeline.
    if (s_pendingDamage && s_pendingDamage() > 0)
    {
        static int saidDmg = -1;
        if (saidDmg != state.turnCnt())
        {
            saidDmg = state.turnCnt();
            printf(
                "TURN: changeNextTurn REFUSED -- `checkTurn` 0x1b0a7d8 FIRST gate: `DamageList::getCount()` = %d "
                "(damage scheduled but not yet applied; the client's `DamageList::getCount() > 0` at 0x1b0a7f0)\n",
                s_pendingDamage());
        }
        return 0;
    }
    if (s_pendingVfx && s_pendingVfx() > 0)
    {
        static int saidVfx = -1;
        if (saidVfx != state.turnCnt())
        {
            saidVfx = state.turnCnt();
            printf(
                "TURN: changeNextTurn REFUSED -- `checkTurn` 0x1b0a7d8 second gate: `BishamonDataList::getCount(true)` "
                "= %d (an effect is still playing; 0x1b0a800)\n",
                s_pendingVfx());
        }
        return 0;
    }
    if (!s_actionGate)
    {
        static bool saidOnce = false;
        if (!saidOnce)
        {
            saidOnce = true;
            printf(
                "TURN: the action-pipeline term is NOT consulted (no gate hook set) -- the parties' "
                "`isEndTurn` is then assumed clear\n");
        }
    }
    // `checkTurn`'s later term: BOTH parties' `isEndTurn()` (0x1b0a8b4/0x1b0a8c8) -> `BattleParty::isEndTurn`
    // 0x1aeba70 -> `BattleUnit::isTurnEnd` 0x1bd4400 (`+0x618` list empty, state 0xe or `isEndAction` 0x1bc5b60).
    for (int side = 1; side <= 2; ++side)
    {
        if (s_actionGate && !s_actionGate(side))
        {
            // Once per turn and side: `tickLive` asks every step, so an unguarded line flooded the log.
            static int saidFor = -1;
            const int key      = state.turnCnt() * 2 + side;
            if (saidFor != key)
            {
                saidFor = key;
                printf(
                    "TURN: changeNextTurn REFUSED -- `checkTurn` 0x1b0a7d8's `isEndTurn()` term: the %s party's "
                    "action pipeline is still running (`BattleParty::isEndTurn` 0x1aeba70 = per unit "
                    "`isTurnEnd` 0x1bd4400; the host's analogue is an actor in the dash/action/return stage)\n",
                    side == 1 ? "PLAYER" : "ENEMY");
            }
            return 0;
        }
    }
    const int pending = pendingBattleStart(state);
    if (pending > 0)
    {
        printf(
            "TURN: changeNextTurn REFUSED -- `checkTurn` 0x1b0a7d8: %d battle-start instance(s) still "
            "pending across the two parties (the pre-turn phase must drain first; slice 1's `PROBE_PRETURN` "
            "does that). Not consulted: the revived-ability lists and pending damage (unmodelled).\n",
            pending);
        return 0;
    }

    // The expiry, at the client's own point (see `tickBuffs`): `checkTurn`'s successful tail, after every gate
    // and before the caller's `changeNextTurn`; the side is the one still ACTING -- the flip has not happened.
    tickBuffs(state, state.nowTurn());
    // `BattleUnit::exitTurn` 0x1baf894/0x1baf898 also zeroes the leaving units' per-turn damage counters
    // (`+0x958`, `+0xaa8`); the host keeps `+0xaa8` (`turnTotalDamage`) only -- `+0x958` is category-1-only.
    const int turnDmgCleared = state.clearTurnDamage(state.nowTurn() == 2);
    if (turnDmgCleared > 0)
        printf("TURN:   `BattleUnit::exitTurn` 0x1baf898 zeroed `+0xaa8` on %d %s unit(s)\n", turnDmgCleared,
               state.nowTurn() == 1 ? "player" : "enemy");
    // `checkTurn`'s counter (`+0x3e0`) is bumped at 0x1b0a8dc-0x1b0a8e8 and zeroed with `+0x3dc` at 0x1b0a940;
    // `update(bool)` bumps the SAME field (0x1b0a30c-0x1b0a318), which the host does not, so it never forces 300.
    const int checks = state.bumpTurnCheck();
    printf(
        "TURN:   `checkTurn` counter `+0x3e0` -> %d (the client's second writer is `update`; the 299-force sits "
        "past the late gate)\n",
        checks);
    state.clearTurnWait();

    const int cur = state.nowTurn();
    const int nxt = nextSide(cur);  // `getNextTurn` 0x1b050c0
    // `+0x1108` is cleared by each unit's own `exitTurn`: the side whose turn just ENDED loses its received list.
    // `actionTypes` is NOT cleared here -- the client re-stamps it at the unit's own `initAction`.
    for (BattleUnitState& u : (nxt == 1 ? state.enemiesRef() : state.partyRef()))
        u.receivedActions.clear();

    printf("TURN: changeNextTurn(%d) -- the client's own order (`BattleManager::changeNextTurn` 0x1b0a9c0)\n", nxt);
    printf(
        "TURN:   x21 = vcall 0x788 `getAtkParty` (the CURRENT turn's acting party: %s) / x22 = vcall 0x790 "
        "`getDefParty` (%s)\n",
        cur == 1 ? "the player party (+0x310)" : "the enemy party (+0x318)",
        cur == 1 ? "the enemy party (+0x318)" : "the player party (+0x310)");

    state.setNowTurn(nxt);                // `State+0x100 = param`
    const int cnt = state.bumpTurnCnt();  // `BattleState::intTurnCnt` 0x1c3b664 (`+0x104 += 1`)
    printf("TURN:   `State+0x100 = %d`; `intTurnCnt()` -> turnCnt=%d\n", nxt, cnt);
    // `PlayerParty::exitTurnChild` 0x1ae7a88 -- the ONLY caller of `incPlayerTurnCnt` 0x1c3b674. It fires when a
    // PLAYER turn ENDS, which is the side that was acting (`cur`), not the one taking over.
    if (cur == 1)
    {
        const int before = state.playerTurnCnt();
        const int after  = state.incPlayerTurnCnt();
        printf("TURN:   `PlayerParty::exitTurnChild` 0x1ae7a88 -> `incPlayerTurnCnt()` 0x1c3b674: %d -> %d\n", before,
               after);
    }

    // `changeTurn()` on BOTH parties (per unit, vcall slot 0x558) -- the host has no per-unit changeTurn:
    // nothing here reads whatever it resets, so the call is named, not faked.
    const std::vector<BattleUnitState>& acting = nxt == 1 ? state.party() : state.enemies();
    const std::vector<BattleUnitState>& other  = nxt == 1 ? state.enemies() : state.party();
    printf(
        "TURN:   `changeTurn()` on BOTH parties -- the per-unit slot 0x558 is NOT modelled (no host reader "
        "yet): %zu acting unit(s), %zu defending\n",
        acting.size(), other.size());

    // `initTurn()` on the ACTING party only (`BattleParty::initTurn` 0x1beb764 -> per unit vcall 0x548
    // `BattleUnit::initTurn` 0x1ba9eac), which also resets the per-turn command state the finished turn left.
    for (BattleUnitState& u : (nxt == 1 ? state.partyRef() : state.enemiesRef()))
    {
        u.acted    = false;
        u.guarding = false;  // `initTurn` 0x1ba9f64 stores 0 to `BattleUnit+0x3ad` (the guard's CLEAR)
    }
    printf("TURN:   `initTurn()` on the ACTING party -- %s:", nxt == 1 ? "player (+0x310)" : "enemy (+0x318)");
    int readyCount = 0;
    forEachUnit(acting, [&readyCount](const BattleUnitState& u) {
        const bool ready = BattleStartQueue::actionReadyAtTurnInit(u.battleStartActive, /*armed=*/false);
        if (ready)
            ++readyCount;
        printf(" %s=%s", unitKey(u).c_str(), ready ? "ready" : "withheld");
    });
    printf("\n");
    printf(
        "TURN:   the action-ready decision is `BattleUnit::initTurn`'s own gate (0x1ba9eac, polarity fixed "
        "by the 2026-10-11 audit): state 2 is set when no active param exists OR its +0x4d is non-zero; a "
        "SPENT param withholds it. %d of %zu unit(s) ready; the host's active-param lifecycle is a MODEL "
        "(BattleStartQueue.h). **PRINTED, NOT ENFORCED**: the command path does not consult this gate, so a "
        "\"withheld\" unit is still commandable (2026-10-25 code audit).\n",
        readyCount, acting.size());
    // `initTurn`'s state effects: `checkPosition` 0x1bab314 (the views own positions) and the AI block's tick, whose
    // timers and one counter advance for the side whose turn just opened (0x1baa0fc..0x1baa188).
    {
        state.incPartyTurnCnt(nxt != 1);  // `BattleParty::initTurn` 0x1aeb7cc: `+0x88 += 1`
        std::vector<BattleUnitState>& side = nxt == 1 ? state.partyRef() : state.enemiesRef();
        for (BattleUnitState& u : side)
        {
            // `BattleUnit::initTurn` 0x1ba9f6c: the rodata pair (1,0) at 0x2f41c40 into +0x938/+0x93c, and
            // `+0x940` zeroed. Each class's own `initTurnChild` (slot 0x1e0) may then redraw the max.
            u.maxActionCount  = 1;
            u.actionCount     = 0;
            u.turnActionCount = 0;
            battleAiTurnInit(u);
        }
    }
    if (s_turnInit)
        s_turnInit(nxt);
    else
        printf(
            "TURN:   turn-init unit side effects NOT consulted (no hook set -- the client's `checkPosition` "
            "repair lives there)\n");
    printf(
        "TURN:   not modelled, named: `mgr+0x400 = 0`; `MoraleBarManager::exitTurnBegin(%d)`; "
        "`NGaugeManager::exitTurnBegin(%d)` (both gated on an init flag in the client)\n",
        nxt, nxt);
    return nxt;
}

void BattleTurn::run(BattleState& state, int turns)
{
    printf("TURN: walk -- %d transition(s) requested\n", turns);
    int done = 0;
    for (int i = 0; i < turns; ++i)
    {
        if (advance(state) == 0)
        {
            printf("TURN: walk stopped at transition %d of %d -- the gate refused (see above)\n", i + 1, turns);
            break;
        }
        ++done;
        printf("TURN:   turn %d now acts: %s (turnCnt=%d)\n", state.nowTurn(),
               state.nowTurn() == 1 ? "PLAYER" : "ENEMY", state.turnCnt());
    }
    printf("TURN: walk done -- %d transition(s) taken; nowTurn=%d turnCnt=%d\n", done, state.nowTurn(),
           state.turnCnt());
}

// ---- the input phase (slice 2b) ---------------------------------------------------------------------

bool BattleTurn::startBattle()
{
    return s_startBattle;
}

void BattleTurn::setStartBattle(bool on)
{
    s_startBattle = on;
    // A new battle must not inherit the previous one's end stamp: the grace would already read expired, so
    // victory could be declared with damage still scheduled.
    s_enemyEndStamped = false;
    s_firstEnemyEnd   = {};
}

bool BattleTurn::inputOpen(const BattleState& state)
{
    // The acting side is the player (`getAtkParty` 0x1b050e0: turn 1 -> party@0x310) AND the pre-turn phase has
    // drained -- the same `checkTurn` 0x1b0a7d8 term `advance` honours, because a pending queue blocks the turn.
    return s_startBattle && state.nowTurn() == 1 && pendingBattleStart(state) == 0;
}

bool BattleTurn::commandWindow(const BattleState& state)
{
    // `bigAND`: `updateFooterBtn` 0x1aff014 -> 0x1e45914 (state 8, `waitChangeTurn` 0x1e3efec, damage treated) and
    // `!isStartActionAliveUnitAll()` 0x1aed58c (`isStartAction` 0x1bbf86c, `PlayerUnit::touch` 0x1c32544 = `acted`).
    if (state.battleOver())  // `!isBattleEnd()` 0x1b0ac7c -- w20's FIRST term (slot 0x558, 0x1aff298/0x1aff2a0)
        return false;
    if (state.nowTurn() != 1 || pendingBattleStart(state) != 0)
        return false;
    if (!s_startBattle)
        return false;
    return !turnFinished(state);
}

bool BattleTurn::unitCanBeMoved(const BattleUnitState& u, const BattleUnitBuffList& buffs)
{
    // 0x1bc9850 / 0x1bc9860 / 0x1bc9870: badState(5) | badState(3) | badState(8) -> return 0.
    for (int id : {5, 3, 8})
        if (u.hasBadState(id))
            return false;
    // 0x1bc9880 / 0x1bc9894 / 0x1bc98b8: buff 0x3d, 0x30, 0x36 -> return 0.
    for (const BattleUnitBuff* b : buffs.active())
        if (b != nullptr && (b->id == 0x3d || b->id == 0x30 || b->id == 0x36))
            return false;
    return true;
}

bool BattleTurn::unitActionEnable(const BattleUnitState& u, const BattleUnitBuffList& buffs)
{
    // `docs/decompiled/BattleUnit__isActionEnable.c`: the whole body is these two, in this order.
    return unitCanBeDamaged(u, buffs) && unitCanBeMoved(u, buffs);
}

bool BattleTurn::unitCanBeDamaged(const BattleUnitState& u, const BattleUnitBuffList& /* buffs */)
{
    // Whole function: `docs/decompiled/BattleUnit__canBeDamaged.c` (0x1bceda8). Term 1 is slot 0xf28 =
    // `BattleUnit::getHp()`, i.e. HP > 0 -- our `alive()`, placed first as the client has it.
    if (!u.alive())
        return false;
    // 0x1bcedf0: state(+0x310) == 0xe (erased). 0x1bcee04: isBadState(+0x448, 8).
    if (u.state == 0xe || u.hasBadState(8))
        return false;
    // NOT MODELLED (named from the decompile: SkillJump +0x4f8, bytes +0x955/+0xf49/+0x576/+0x57e, the +0xf38
    // gate, `+0x1128`), so this returns TRUE for them: strictly MORE PERMISSIVE than the client can be.
    return true;
}

const char* BattleTurn::cmdInputRefusal(const BattleState& state,
                                        const BattleUnitState& u,
                                        const BattleUnitBuffList& buffs)
{
    // `docs/decompiled/BattleUnit__isCmdInputEnable.c` (0x1bd29bc): eight terms, tested in the client's order.
    if (state.nowTurn() != 1)  // 1. slot 0x920 `isMyTurn()`
        return "not the player's turn (`isMyTurn` slot 0x920)";
    if (!unitCanBeDamaged(u, buffs))  // 2. `canBeDamaged` 0x1bceda8
        return "cannot be damaged (`canBeDamaged` 0x1bceda8)";
    if (!unitCanBeMoved(u, buffs))  // 3. `canBeMoved` 0x1bc9838
        return "cannot move (`canBeMoved` 0x1bc9838)";
    for (const BattleUnitBuff* b : buffs.active())  // 4. `exist` 0x1b85640 scans +0x30 = the ACTIVE list
        if (b != nullptr && b->id == 0x35)
            return "carries buff 0x35 (`isCmdInputEnable` 0x1bd29fc)";
    // 5. client: `getActionType()` (+0x330, 0x1bc4a74) == -1. `acted` stands in: `reserveCmd` has no writer and
    // its 0 means attack, so it cannot encode "unset".
    if (u.acted)
        return "already commanded (`acted` stands in for `getActionType() == -1`)";
    // 6. `byte(+0x954) == 0` and 8. state(+0x310) in {0x26, 2} are NOT MODELLED. Term 8: our `state` IS +0x310,
    // but only the battle-start path writes it, so a literal test would refuse every command. ALL GAPS FAIL OPEN.
    if (u.hasBadState(6))  // 7. `isBadState(+0x448, 6)`
        return "in bad state 6 (`isCmdInputEnable` 0x1bd29e8)";
    return nullptr;
}

int BattleTurn::activeUnit(const BattleState& state)
{
    if (!inputOpen(state))
        return 0;
    for (const BattleUnitState& u : state.party())
        if (u.alive() && !u.acted)
            return u.slot;
    return 0;
}

bool BattleTurn::turnFinished(const BattleState& state)
{
    const std::vector<BattleUnitState>& acting = state.nowTurn() == 1 ? state.party() : state.enemies();
    for (const BattleUnitState& u : acting)
        if (u.alive() && !u.acted)
            return false;
    return true;
}

bool BattleTurn::requestIssue(BattleState& state, int slot, int reserveCmd)
{
    // `BattleUnit::isCmdInputEnable` 0x1bd29bc as the host can evaluate it -- one term per line, and a refusal
    // names which failed and who is left; the client's extra terms are NOT modelled and listed as unconsulted.
    const auto outstanding = [&state]() {
        std::string left;
        for (const BattleUnitState& m : state.party())
            if (m.alive() && !m.acted)
                left += " P" + std::to_string(m.slot);
        return left.empty() ? std::string(
                                  " (none - the turn is finished; the action pipeline is the remaining "
                                  "term)")
                            : left;
    };
    const char* why = nullptr;
    if (state.battleOver())
        why = state.battleResult() == 1
                  ? "the battle is OVER -- result 1 (VICTORY): `isBattleEnd` 0x1b0ac7c already decided, and the "
                    "scene's result transition (`BattleScene::checkBattleEnd` 0x1e420cc + the win event) is "
                    "AX-118's next slice, not built"
                  : "the battle is OVER -- result 2 (DEFEAT): `isBattleEnd` 0x1b0ac7c already decided, and the "
                    "scene's result transition (`BattleScene::checkBattleEnd` 0x1e420cc + the gameover event) "
                    "is AX-118's next slice, not built";
    if (why == nullptr && !inputOpen(state))
        why = !s_startBattle
                  ? "the battle has not STARTED (`BattleManager+0x3ac` is 0 until the entry state 6)"
                  : (state.nowTurn() != 1
                         ? "the acting side is not the player (`getAtkParty` 0x1b050e0: turn 2 -> party@0x318)"
                         : "the pre-turn phase has not drained yet (`checkTurn` 0x1b0a7d8)");
    BattleUnitState* u = state.playerSlot(slot);
    if (why == nullptr && u == nullptr)
        why = "no such player slot";
    if (why == nullptr && !u->alive())
        why = "the unit is down";
    if (why == nullptr && u->acted)
        why = "the unit already finished this turn's command (`BattleUnit::isFinishedCommandInput` 0x1bd7e08)";
    // The remaining terms of `isCmdInputEnable` 0x1bd29bc come from ONE place: `cmdInputRefusal`, which mirrors
    // the whole function in the client's order. Keeping a second copy here is how the two drift.
    if (why == nullptr)
        why = cmdInputRefusal(state, *u, state.partyBuffs(u->slot));
    if (why != nullptr)
    {
        // A decided battle has nothing to command, so the outstanding list would be a lie there; every other
        // refusal carries it (the commonest is a second tap on a unit that already has its command).
        if (state.battleOver())
            printf("TURN: issue REFUSED -- P%d cmd=%d: %s\n", slot, reserveCmd, why);
        else
            printf("TURN: issue REFUSED -- P%d cmd=%d: %s; STILL TO COMMAND:%s\n", slot, reserveCmd, why,
                   outstanding().c_str());
        return false;
    }
    u->acted = true;
    // `loopAction` 0x1bb1abc bumps `+0x93c`/`+0x940` per action pass, gated on `+0xe8d`/`+0x4b9` -- bytes the host
    // does not carry, so the gate is assumed open here.
    ++u->actionCount;
    ++u->turnActionCount;
    // `BattleUnit+0x3ad` (`isGuard`): set by `initAction` 0x1bbbae0 on the guard, cleared by `initTurn`.
    u->guarding = reserveCmd == 1;
    // `BattleUnit+0xe98` -- `initAction` 0x1bbb978 RESETS then appends `+0x330`, so the unit's own action memory is
    // always its last action (0 attack · 2 magic · 3 ability · 4 sm · 6 LB). The AI's `before_turn_*` arms read it.
    {
        static const int kActionType[] = {0, 1, 2, 3, 3, 3, 6};  // reserve cmd -> client action type
        const int cmd                  = reserveCmd >= 0 && reserveCmd <= 6 ? reserveCmd : 0;
        u->actionTypes.clear();
        u->actionTypes.push_back(kActionType[cmd]);
    }
    // The memory pair, recorded at the reserve exactly as the client's `setLastCmdId` (PlayerUnit vtable slot
    // 176) does: the LAST command becomes this one; the original (`+0x6bc`) is the repeat save's, and is fixed.
    u->lastCmd = reserveCmd;
    printf(
        "TURN: issue ACCEPTED -- P%d cmd=%d (input window open; the unit is eligible) -> acted; STILL TO "
        "COMMAND:%s\n",
        slot, reserveCmd, outstanding().c_str());
    aiSeq(state.turnCnt(), 'P', slot, u->name,
          reserveCmd == 0   ? "attack"
          : reserveCmd == 1 ? "guard"
          : reserveCmd == 6 ? "lb"
                            : "skill",
          0, 1, 0, 0, 0.0f);
    return true;
}

void BattleTurn::tickLive(BattleState& state, int frame, int delayFrames)
{
    // ONE machine step per settle window. The delay is a viewing knob (see the header): the client's own
    // pacing is the action pipeline's, which slice 3 brings.
    int& nextStep     = s_nextStep;
    int& announcedFor = s_announcedFor;  // the input-OPEN line: once per (turn, nowTurn)
    // The pipeline wait gets its OWN key: sharing `announcedFor` made a stall SILENT whenever the turn's input
    // line had already printed for the same `turnCnt` -- exactly when a stall happens, so it went unheard.
    int& announcedWaitFor = s_announcedWaitFor;
    // The end is polled every frame (`MissionBattleManager::updateChild` reads `isBattleEnd` on its own tick):
    // a 30-frame step can miss the quiet window between two actions and advance with a dead enemy.
    {
        // EVERY frame: the client's `updateChild` reads `isBattleEnd` on its own tick. Gating it on closed input let
        // AUTO keep issuing at a dead enemy; the pending-damage/VFX terms do the "do not cut an action off" job.
        if (isBattleEnd(state) != 0)
            return;
    }
    if (frame < nextStep)
        return;

    // The end, polled every step (`MissionBattleManager::updateChild` reads `isBattleEnd` on its own tick) -- but
    // NOT while the input phase is open: `isFinishedCommandInput` (`isStartTurn` 0x1afa388) gates the turn's end.

    if (state.nowTurn() == 2)
    {
        // A LOOP of selections: each settled action re-enters the AI walk, and only a `wait`/`turn_end` answer
        // (`endTurn`) or no match ends it. One action per settled window, so later rows see the earlier writes.
        std::vector<int>& aiDone = s_aiDone;  // enemies whose AI answered "turn over" this turn
        bool& aiOutstanding      = s_aiOutstanding;
        static unsigned aiSeed   = 0;  // the 1..100 draw family, one selection per step (kept across waves)
        static bool aiSeedPicked = false;
        int& aiSelects           = s_aiSelects;  // the host's own bound; the client has no cap
        if (announcedFor != state.turnCnt())
        {
            announcedFor = state.turnCnt();
            aiDone.clear();
            aiOutstanding = false;
            aiSelects     = 0;
            battleAiResetTermStats();
            printf(
                "TURN: the ENEMY turn (turnCnt=%d) -- the AI decides here and the decision is ISSUED through the "
                "actors' own path (AX-121 slice 3); the turn stays open until that pipeline settles\n",
                state.turnCnt());
            if (!aiSeedPicked)
            {
                aiSeedPicked        = true;
                const char* seedEnv = std::getenv("PROBE_AI_SEED");
                aiSeed = static_cast<unsigned>(std::strtoul(seedEnv != nullptr ? seedEnv : "20261012", nullptr, 10));
                printf("TURN:   AI roll seed %u (`PROBE_AI_SEED`; the client draws 1..100 from the battle RNG)\n",
                       aiSeed);
            }
        }
        // The next selection waits for the previous action: the client's state machine re-enters the walk only
        // after the current action's pipeline has played out.
        if (aiOutstanding)
        {
            if (!pipelineSettled(2))
                return;
            aiOutstanding = false;
            // The closing edge: `procCommand` cmd 0x3ec (0x1b94a14) runs `initTurn` (slot 0x548) then
            // `changeState(2, false)` at 0x1b94a38 -- back to IDLE, so the next frame re-enters the walk.
            for (BattleUnitState& e : state.enemiesRef())
            {
                if (e.slot != s_aiOutstandingSlot)
                    continue;
                unitTick::initTurnState(e, state);          // latched per turn by `+0xfe8`
                unitTick::changeState(e, state, 2, false);  // 0x1b94a38: the idle return, unconditionally
                printf(
                    "TURN:   %s settles -- the client's cmd 0x3ec edge (`initTurn` + `changeState(2)`): IDLE again\n",
                    e.name.c_str());
                break;
            }
        }
        // The client steps EVERY unit each frame (`BattleParty::update`), so none is starved by the one ahead of
        // it. Our pipeline plays one action at a time, so each pass starts one unit further on (a rotation).
        static std::size_t aiRotate        = 0;
        std::vector<BattleUnitState>& foes = state.enemiesRef();
        for (std::size_t n = 0; n < foes.size(); ++n)
        {
            BattleUnitState& e = foes[(aiRotate + n) % foes.size()];
            if (e.hp <= 0)
                continue;
            if (std::find(aiDone.begin(), aiDone.end(), e.slot) != aiDone.end())
                continue;
            // The client's budget: `loopAction` 0x1bb1b48 tests `maxAction > actionCount`, so a unit past it is
            // never consulted again. This -- not the host's bound below -- is what ends an enemy's turn.
            if (e.actionCount >= e.maxActionCount)
            {
                printf("TURN:   %s is out of actions (`maxAction %d > actionCount %d` fails: loopAction 0x1bb1b48)\n",
                       e.name.c_str(), e.maxActionCount, e.actionCount);
                aiDone.push_back(e.slot);
                continue;
            }
            // LAST RESORT, and ours: the budget above is the client's stop, so reaching this means a real gap.
            if (++aiSelects > 16)
            {
                printf(
                    "TURN:   -> 16 selections this turn -- the host's own bound (the client's per-turn cap is "
                    "unread); '%s' is finished for the turn\n",
                    e.name.c_str());
                aiDone.push_back(e.slot);
                break;
            }
            // The client's door (D-14 stage 0a): `checkCmdInput` 0x1b63510 -> `autoCmdInput` 0x1bbf7ac -> slot
            // 445. It owns the buff-0x35 / bad-state-6 GATE, which `battleAiDecide` used to duplicate.
            bool consulted = false;
            unitTick::setTargetList([&consulted](BattleUnitState&, BattleState&) { consulted = true; });
            // The state dispatch (0x1bb0ca0). A false means this state's arm is not ported: the decision below
            // then runs as it did before the port, so an unported arm degrades to the old behaviour, not to silence.
            const bool ported = unitTick::update(e, state, true);
            if (!ported)
                printf("TURN:   %s is in state %d, whose `update` arm is not ported yet -- one decision, host path\n",
                       e.name.c_str(), e.state);
            unitTick::setTargetList(nullptr);
            // `consulted` can only be set by a call the machine made, so it is meaningless on the fallback path.
            if (ported && !consulted)
            {
                printf(
                    "TURN:   -> the AI was not consulted: `autoCmdInput` 0x1bbf7ac's gate fired (buff 0x35 or bad "
                    "state 6 held) -- no row walked, this enemy is finished\n");
                aiDone.push_back(e.slot);
                break;
            }
            // The next 1..100 draw (`CommonUtils::getRandom`'s xorshift family), so each selection rolls fresh.
            aiSeed                     = aiSeed * 1103515245u + 12345u;
            const BattleAiDecision dec = battleAiDecide(e, state, aiSeed);
            printf("TURN:   %s\n", dec.why.c_str());
            if (dec.gated)
            {
                printf("TURN:   -> the AI was not consulted (incapacitated): no action, this enemy is finished\n");
                aiDone.push_back(e.slot);
                break;
            }
            if (dec.decided)
            {
                printf("TURN:   -> DECIDED row %d: `%s` on slot %d, roll %d <= %g", dec.rowIndex + 1,
                       dec.actionName.c_str(), dec.targetSlot, dec.roll, dec.percent);
                if (dec.actionName == "skill")
                {
                    // Resolve the skill: an unset ActionID means the ACTIVE skill, chosen by the NGauge path
                    // (`NGaugeManager::getSkillSetId()`, unmodelled) -- the host takes the set's first.
                    const int idx = dec.skillIndex >= 0 ? dec.skillIndex : 0;
                    printf(" -- %s",
                           dec.skillSlotFromTerm
                               ? "every ActionID slot is unset (-1), so the `skill` TERM's own selection "
                                 "(`[unit+0x358]`, the client's active-skill write) is the action's skill"
                               : (dec.skillIndex >= 0 ? "the ActionID names a slot"
                                                      : "every ActionID slot is unset and NO term selected one"));
                    if (e.skills.empty())
                        printf("; this unit's skill set is EMPTY -- nothing to resolve");
                    else if (idx >= static_cast<int>(e.skills.size()))
                        printf("; slot %d is out of range for the %zu skill(s) the set carries", idx, e.skills.size());
                    else
                    {
                        const long long sid      = e.skills[static_cast<std::size_t>(idx)];
                        const MonsterSkillRow ms = monsterSkillRow(sid);
                        if (!ms.found)
                            printf("; slot %d = skill %lld, which has NO row in the fixture", idx, sid);
                        else
                        {
                            std::string coefNote;
                            if (ms.processType == 1)
                            {
                                // pt=1's coefficient is `Ha9G5sCS` token[6] (`battle_ui.md` §The COEFFICIENT);
                                // parsed inline -- the shared splitter is another TU's static.
                                std::size_t start = 0;
                                for (int n = 0; n <= 6; ++n)
                                {
                                    const std::size_t comma = ms.param.find(',', start);
                                    const std::string piece = ms.param.substr(
                                        start, comma == std::string::npos ? std::string::npos : comma - start);
                                    if (n == 6)
                                    {
                                        if (!piece.empty())
                                            coefNote = ", coefficient token[6] = " + piece;
                                        break;
                                    }
                                    if (comma == std::string::npos)
                                        break;
                                    start = comma + 1;
                                }
                            }
                            printf("; slot %d = skill %lld '%s': process type %d%s, effect `%s`, damage `%s`", idx,
                                   ms.id, ms.nameJp.c_str(), ms.processType, coefNote.c_str(), ms.effectFrame.c_str(),
                                   ms.damageFrame.c_str());
                            if (e.skills.size() > 1 && dec.skillIndex < 0)
                                printf(
                                    " [the set carries %zu skills and the ACTIVE-skill choice is the NGauge "
                                    "path, unmodelled -- the host took slot 0]",
                                    e.skills.size());
                        }
                    }
                }
                // The decision and its skill are resolved; the machine owns no actors, so the action is issued
                // through the actors' hook -- unset, the trace says where the decision stops.
                long long chosenSkill = 0;
                if (dec.actionName == "skill" && !e.skills.empty())
                {
                    const std::size_t idx = dec.skillIndex >= 0 ? static_cast<std::size_t>(dec.skillIndex) : 0;
                    if (idx < e.skills.size())
                        chosenSkill = e.skills[idx];
                }
                // PROBE_ENEMY_SKILL=<id> forces the monster's skill: the AI's choice is `dec.skillIndex` (slot
                // 0, NGauge unmodelled), so a probe needing a specific skill row has no other way in.
                bool forcedSkill = false;
                if (const char* forced = std::getenv("PROBE_ENEMY_SKILL"); forced != nullptr && *forced != 0)
                {
                    chosenSkill = std::atoll(forced);
                    forcedSkill = true;
                    printf("TURN:   PROBE_ENEMY_SKILL -> the decision's skill overridden to %lld\n", chosenSkill);
                }
                bool issued = false;  // did an actor path actually take the action?
                if (dec.targetIsOwnSide)
                {
                    // actTarget 1 (own party) / 4 (`{this}`) draw from the own side; the issue path has one
                    // destination, so the drawn member is DISCARDED and the action plays on the caster (slot 0).
                    const std::string action = forcedSkill ? std::string("skill") : dec.actionName;
                    if (s_enemyIssue)
                    {
                        issued = s_enemyIssue(e.slot, action, chosenSkill, 0);
                    }
                    printf(
                        " -- ISSUED as a SELF action (actTarget %d, own side) -> the caster's own rect, skill "
                        "%lld\n",
                        dec.actTarget, chosenSkill);
                }
                else if (s_enemyIssue && dec.targetSlot >= 1)
                {
                    // The monster's reserve command is 3 (special): the AI's action is a skill, not a menu
                    // command; a forced probe skill takes that path whatever the AI's action name.
                    const std::string action = forcedSkill ? std::string("skill") : dec.actionName;
                    issued                   = s_enemyIssue(e.slot, action, chosenSkill, dec.targetSlot);
                    if (issued)
                        printf(
                            "TURN:   -> ISSUED to the actor path (enemy slot %d, %s, skill %lld, target party "
                            "slot %d) -- the turn stays open until the actor's pipeline settles\n",
                            e.slot, action.c_str(), chosenSkill, dec.targetSlot);
                    aiSeq(state.turnCnt(), 'E', e.slot, e.name, action, chosenSkill, dec.targetSlot, dec.rowIndex + 1,
                          dec.roll, dec.percent);
                }
                else
                    printf(" -- NOT issued (%s) -- the decision is where it stops\n",
                           dec.targetSlot < 1 ? "no target resolved" : "no enemy-issue hook set");
                if (issued)
                {
                    // The caster's own action memory: the client's `initAction` appends `+0x330`, reset first.
                    // attack 0 · guard 1 · skill 3 (the monster's reserve command is special).
                    e.actionTypes.clear();
                    e.actionTypes.push_back(dec.actionName == "attack" ? 0 : (dec.actionName == "guard" ? 1 : 3));
                    // The same stand-in the player path carries: `loopAction` 0x1bb1abc bumps `+0x93c`/`+0x940`
                    // per action pass through bytes the host does not carry, so the spend is recorded here.
                    e.acted = true;
                    ++e.actionCount;
                    ++e.turnActionCount;
                    aiOutstanding       = true;  // the pipeline must settle before the next selection
                    s_aiOutstandingSlot = e.slot;
                    aiRotate            = (aiRotate + 1) % foes.size();  // the next pass starts past this unit
                    // NOT `aiDone`: the client re-decides after every settle (r3: four walks per round). Marking
                    // it done here flattened the loop; the 16-action turn was the loop WORKING.
                    break;  // one action per settled window; the unit returns to idle above and walks again
                }
                // Decided but nothing was issued: finish this enemy, or the walk re-decides the same row forever.
                printf("TURN:   -> decided row %d but NOTHING was issued -- this enemy's AI is finished for the turn\n",
                       dec.rowIndex + 1);
                aiDone.push_back(e.slot);
                break;
            }
            else
            {
                if (dec.endTurn)
                    printf("TURN:   -> the AI's turn ENDS on row %d (`%s`, the client's own state %s)\n",
                           dec.rowIndex + 1, dec.actionName.c_str(), dec.actionName == "wait" ? "9" : "10");
                else
                    printf("TURN:   -> no row produced an action (the client's own `w20 == 0xa` exit)\n");
                aiDone.push_back(e.slot);  // this enemy's AI is finished for the turn
            }
        }
        // Any enemy still to decide keeps the turn open (its selection runs once the pipeline is quiet).
        bool stillToDecide = false;
        for (const BattleUnitState& e : state.enemiesRef())
            if (e.hp > 0 && std::find(aiDone.begin(), aiDone.end(), e.slot) == aiDone.end())
                stillToDecide = true;
        if (!stillToDecide)
        {
            std::string seen = "aiDone=[";
            for (std::size_t i = 0; i < aiDone.size(); ++i)
                seen += (i ? "," : "") + std::to_string(aiDone[i]);
            seen += "] enemies=[";
            bool firstE = true;
            for (const BattleUnitState& e : state.enemiesRef())
            {
                seen += (firstE ? "" : ",") + std::to_string(e.slot) + (e.hp > 0 ? "" : "(down)");
                firstE = false;
            }
            seen += "]";
            printf("TURN:   turn closes with %s\n", seen.c_str());
        }
        if (stillToDecide)
            return;
        // The turn's term census: a blocked arm means a row cannot fire, and a silent block is the bug class the
        // audits keep finding -- so every enemy turn states it, once (advance may refuse for several frames).
        if (s_censusSaid != state.turnCnt())
        {
            s_censusSaid = state.turnCnt();
            printf("TURN:   AI term census: %s\n", battleAiTermStatsLine().c_str());
        }
        if (advance(state) != 0)
            nextStep = frame + delayFrames;
        return;
    }

    if (!turnFinished(state))
    {
        if (announcedFor != state.turnCnt())
        {
            announcedFor = state.turnCnt();
            std::string pending;
            for (const BattleUnitState& u : state.party())
                if (u.alive() && !u.acted)
                    pending += " P" + std::to_string(u.slot);
            printf(
                "TURN: input OPEN -- turn %d (turnCnt=%d), the first eligible unit is P%d "
                "(`PlayerParty::getCmdActiveUnit` 0x1ae825c); any eligible unit may be commanded, in any "
                "order. STILL TO COMMAND:%s -- the client's gate is `BattleParty::isFinishedCommandInput` "
                "0x1aeb5c0: every unit either cannot act (`isCmdInputEnable` 0x1bd29bc) or has a command\n",
                state.nowTurn(), state.turnCnt(), activeUnit(state), pending.c_str());
        }
        return;  // wait for the player's input -- the issue path is the only way this turn ends
    }

    if (!pipelineSettled(state.nowTurn()))
    {
        if (announcedWaitFor != state.turnCnt())
        {
            announcedWaitFor = state.turnCnt();
            printf(
                "TURN: the party is finished but the turn WAITS -- `checkTurn` 0x1b0a7d8's pending-VFX term: the "
                "action pipeline is still running (a turn must not cut an action off)\n");
        }
        return;
    }
    // The turn ends only if every gate passes -- `advance` owns them and prints its refusal, so the banner must
    // not fire on a refused transition (the client's is `BattleScene::exitTurn`: the turn actually ending).
    const int nxt = advance(state);
    if (nxt == 0)
        return;
    printf(
        "TURN: the acting party is finished (`BattleParty::isFinishedCommandInput` 0x1aeb5c0) and every "
        "`checkTurn` gate passed -- the turn changed to %d\n",
        nxt);
    // The per-turn result: the client's `DmgRankBattleScene::initTurnResult` fires from its scene update when the
    // turn's actions are done, NOT at the battle's end; this is the host's trigger, a player turn ending.
    if (s_turnResult)
        s_turnResult();
    nextStep = frame + delayFrames;
}
