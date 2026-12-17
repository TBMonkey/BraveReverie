// BattleActors.cpp -- the field-unit animation bridge; the recovered-vs-staged split is in the header.

#include "BattleActors.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>

#include "EdgeAnimePlayer.h"
#include "HostData.h"  // unitMoveRow -- the per-unit move data (`F_UNIT_MST`)

namespace
{
// The cgs ids `BattleCharacter::initAnime` registers for every party unit (0x1c23968; list in the header).
// Only the four this step switches to are named here.
constexpr int kIdleCgs         = 1;   // `idle` -- registered by `EdgeAnimePlayer::initWith` itself
constexpr int kAtkCgs          = 3;   // `atk`
constexpr int kMagicStandbyCgs = 4;   // `magic_standby`
constexpr int kStandbyCgs      = 11;  // `standby`
// The two ending sheets (`BattleUtils::getAnimeActionName` 0x1b446e0/0x1b446f8: 6 `dying`, 7 `dead`).
constexpr int kDyingCgs = 6;
constexpr int kDeadCgs  = 7;

// The after-modes are the HOST's staging choice, not a recovered value: `atk` holds its last frame so `tick` can
// return to idle (the client ends in `loopAction`/`exitAction`); the charging poses loop while their command is set.
constexpr int kHoldLast     = 1;
constexpr int kWinBeforeCgs = 9;   // `win_before`
constexpr int kWinCgs       = 10;  // `win`
constexpr int kLoop         = 0;
constexpr int kChain        = 2;  // the client's `reserveAnime(7, 5)`: 6 hands over to 7 when it ends

// `BattleUtils::getAnimeActionName` 0x1b44620: the cgs id -> action token, ids 1..24, each the `<action>` of
// `unit_<action>_cgs_<id>.csv` -- validated by the 1 = idle / 11 = standby anchors and the shipped file set.
struct BattleCgsName
{
    int cgs;
    const char* action;
};
// The CYCLE ORDER is `BattleCharacter::initAnime`'s registration order (0x1c23968): 1, 11, 2, 3, 6, 7, 9,
// 10, 4, 5, 12..24. Not sorted by id, on purpose -- it is the client's own.
constexpr BattleCgsName kBattleCgs[] = {
    {1, "idle"},
    {11, "standby"},
    {2, "move"},
    {3, "atk"},
    {6, "dying"},
    {7, "dead"},
    {9, "win_before"},
    {10, "win"},
    {4, "magic_standby"},
    {5, "magic_atk"},
    {12, "limit_atk_before"},
    {13, "limit_atk"},
    {14, "limit_move_before"},
    {15, "limit_move"},
    {16, "jump"},
    {17, "magic_sealed_sword"},
    {18, "dance"},
    {19, "super_limit_atk_before"},
    {20, "brave_shift"},
    {21, "atk1"},
    {22, "atk2"},
    {23, "atk3"},
    {24, "overdrive_before"},
};

const char* actionNameForCgs(int cgsId)
{
    for (const BattleCgsName& e : kBattleCgs)
        if (e.cgs == cgsId)
            return e.action;
    return "";
}

// ---- the move phases -------------------------------------------------------------------------------
constexpr int kMoveCgs = 2;  // `changeMoveAnime` (0x1bba8f0) gives cgs 2 for the attack's action types

// The battle canvas' local height: `main_canvas` is 640x960 and the actors are its children. Client positions are
// screen units (y down), converted once by `convertToGL` (0x1bc32b8), so the formulas below work in client units.
constexpr float kCanvasH = 960.0f;

constexpr float kMoveDuration = 0.2f;   // initMoveAction 0x1bc32b8 (float 0x3e4ccd)
constexpr float kMoveFast     = 0.04f;  // ... and its move-type-5 case (0x3d23d70a)
constexpr float kReturnDur    = 0.2f;
// STAGED, and named as such: `initMoveBeforeDef` 0x1bbb124 is a phase of a DEFENCE event with no hold of its own,
// so the host's guard issue has no hit to hang one on; `kCoverHold` = 0.3 s is a VIEWING choice, not a reading.
constexpr float kCoverHold = 0.3f;   // initBackAction 0x1bc4c7c (float 0x3e4ccd)
constexpr float kVibeLeg   = 0.05f;  // setVibe 0x1bd1c...: every MoveBy leg (float 0x3d4ccccd)

// `BattleUtils::getBattleRandom(int,int)` -- uniform over the range the client passes. The client's draw is
// not reproducible; this host's is seeded, for the same reason the invoke jitter is (MainScene.cpp).
int battleRandom(int lo, int hi)
{
    static std::mt19937 rng(0xBA7713u);
    if (lo > hi)
        std::swap(lo, hi);
    return std::uniform_int_distribution<int>(lo, hi)(rng);
}

// `BattleUnit::getMoveJumpHeight` 0x1bc4dc8: the jump arc's height for a dy in client units.
float moveJumpHeight(float dyClient)
{
    return std::trunc(std::fabs(dyClient)) / 20.0f + 8.0f;
}

// Pre-move wait: state 3 stores `getActionWait()` (0x1b8f180), `loopWait` 0x1bb16a0 counts it, state 5 adds `+0xe4c`
// = 10 (0x1bbf8bc); `getActionWait` 0x1c347e8 = `actionOrder*10 + rnd(-2,2)` when auto, 0 for a manual + the 10.
int playerPreMoveFrames(int slot, bool autoBattle)
{
    int frames = 10;  // `initMoveBefore`'s `+0xe4c`
    if (autoBattle)
        frames += (slot - 1) * 10 + battleRandom(-2, 2);
    return frames;
}

int monsterPreMoveFrames(bool battleStartActive)
{
    // `MonsterUnit::getActionWait()` 0x1b678c8: `w = getRandom(10,20)`, then `csinc eq` on vcall `+0x1530`
    // (`getActiveBattleStartAbility()`): with an active battle-start ability the wait collapses to 1.
    if (battleStartActive)
        return 1;
    return battleRandom(10, 20);
}
}  // namespace

void BattleActors::addActor(int slot, EdgeAnimePlayer* anime, const std::string& name, int unitId)
{
    if (anime == nullptr)
        return;
    for (Actor& a : _actors)
    {
        if (a.slot == slot)
        {
            a.anime = anime;
            a.name  = name;
            a.home  = anime->getPosition();
            return;
        }
    }
    Actor a;
    a.slot  = slot;
    a.anime = anime;
    a.name  = name;
    a.home  = anime->getPosition();  // the client's `+0x31c/+0x320` -- set at registration, returned to in phase 8
    if (unitId > 0)
    {
        const UnitMoveRow m = unitMoveRow(unitId);
        if (m.found)
        {
            a.moveType     = m.attackMoveType;
            a.moveOffset   = m.moveOffset;
            a.moveOffsetLb = m.moveOffsetLb;
        }
        printf(
            "BATTLEACTOR: slot %d '%s' unit %d -- move data from F_UNIT_MST: attackMoveType=%d offset=(%.0f,%.0f) "
            "lbOffset=(%.0f,%.0f) speed=%d (%s, columns 0x%X)\n",
            slot, name.c_str(), unitId, a.moveType, a.moveOffset.x, a.moveOffset.y, a.moveOffsetLb.x, a.moveOffsetLb.y,
            m.moveSpeed,
            !m.found ? "NOT FOUND -- host defaults (type 1, offset 0,0)"
                     : (m.columns == 0xF ? "read" : "PARTIAL -- some columns absent, see the mask"),
            m.columns);
    }
    _actors.push_back(a);
    printf("BATTLEACTOR: slot %d '%s' registered (field actor; idle cgs %d; home %.0f,%.0f)\n", slot, name.c_str(),
           kIdleCgs, a.home.x, a.home.y);
}

void BattleActors::addTarget(int index,
                             EdgeAnimePlayer* anime,
                             const std::string& name,
                             int moveType,
                             int moveSpeed,
                             const std::string& moveOffsetCsv)
{
    if (anime == nullptr)
        return;
    Actor a;
    a.slot     = -index;  // negative: a destination reference, never a slot `issue()` can be called on
    a.anime    = anime;
    a.name     = name;
    a.home     = anime->getPosition();
    a.isTarget = true;
    a.leftSide = true;  // the enemy stands on the LEFT -- this is the client's `isDispFieldLeft()`
    // The unit's own move data, exactly as a player actor gets its row's. `LBye01Wi` is
    // `x:y[,x:y]`; the first pair is the offset (the second, when present, the Lb offset).
    a.moveType = moveType;
    if (!moveOffsetCsv.empty())
    {
        std::size_t comma       = moveOffsetCsv.find(',');
        const std::string first = moveOffsetCsv.substr(0, comma);
        const std::size_t colon = first.find(':');
        if (colon != std::string::npos)
        {
            a.moveOffset.x = static_cast<float>(std::atof(first.substr(0, colon).c_str()));
            a.moveOffset.y = static_cast<float>(std::atof(first.substr(colon + 1).c_str()));
        }
        if (comma != std::string::npos)
        {
            const std::string second = moveOffsetCsv.substr(comma + 1);
            const std::size_t c2     = second.find(':');
            if (c2 != std::string::npos)
            {
                a.moveOffsetLb.x = static_cast<float>(std::atof(second.substr(0, c2).c_str()));
                a.moveOffsetLb.y = static_cast<float>(std::atof(second.substr(c2 + 1).c_str()));
            }
        }
    }
    _actors.push_back(a);
    printf(
        "BATTLEACTOR: target %d '%s' registered at (%.0f,%.0f) -- its own move data: attackMoveType=%d "
        "offset=(%.0f,%.0f) lbOffset=(%.0f,%.0f) speed=%d (MonsterPartsMst `rtw4F6hn`/`LBye01Wi`/`rB70Ls63`; "
        "the dash is then decided by the client's own vetoes: type & ~4, and the `move` CGS)\n",
        index, name.c_str(), a.home.x, a.home.y, a.moveType, a.moveOffset.x, a.moveOffset.y, a.moveOffsetLb.x,
        a.moveOffsetLb.y, moveSpeed);
}

BattleActors::Actor* BattleActors::firstTarget()
{
    // The host's target-list stand-in (no UI): dead-but-VISIBLE stays attackable (`isErase` 0x1bd9d38, set at the fade;
    // the multi-part `setEraseFlg` 0x1c151c0/0x1ae4480 is NOT modelled); prefer live, else `fadeStarted` unset.
    Actor* standing = nullptr;
    for (Actor& a : _actors)
    {
        if (!a.isTarget || a.fadeStarted)
            continue;
        if (!a.dying)
            return &a;  // a live enemy: the first choice
        if (standing == nullptr)
            standing = &a;  // dead but still on the field -- attackable until the erase
    }
    return standing;
}

void BattleActors::stopCycleIfOwned(int slot)
{
    // The showcase (`PROBE_CGS_CYCLE`, a VIEWER) restarts CGSs on a timer, so an action on its slot has its one-shot
    // reset before it can finish and the phase machine starves (`PROBE_ISSUE`); an issue takes the slot back.
    if (_cycling && slot == _cycleSlot)
    {
        _cycling = false;
        printf("BATTLEACTOR: slot %d -- the showcase cycle stops (an action was issued on its slot)\n", slot);
        fflush(stdout);
    }
}

// ---- the movement ----------------------------------------------------------------------------------

// The ACTION-TYPE gate, `initMove` 0x1bbb368: `1 << (AT+1)` against 0xd6d -> {1,2,4,5,7,9,10} never move.
static bool isMoveActionType(int actionType)
{
    return actionType >= 0 && actionType <= 12 && ((1u << (actionType + 1)) & 0xd6du) == 0;
}

bool BattleActors::startMove(Actor& a, const ax::Vec2& dest, int pendingCgs, const std::string& pendingAction)
{
    if (!isMoveActionType(a.issuedCmd))
    {
        printf("BATTLEACTOR: slot %d '%s' -- action type %d does not move (initMove 0x1bbb3b8: mask 0xd6d)\n", a.slot,
               a.name.c_str(), a.issuedCmd);
        return false;
    }
    // The client's vetoes: a move type of 0/4 never moves (`getAttackMoveType() & ~4`, 0x1bbb40c) and a unit with no
    // move CGS cannot (`isMovePossible` 0x1bedc70, `existCgs(2)`); either way the action still plays, in place.
    if ((a.moveType & ~4) == 0)
    {
        printf("BATTLEACTOR: slot %d '%s' -- move type %d: the client does not move this unit (veto)\n", a.slot,
               a.name.c_str(), a.moveType);
        return false;
    }
    if (!ensureAction(a, "move", kMoveCgs, kLoop))
        return false;  // no `move` CGS -> no movement (the client's gate), the action plays in place
    a.anime->stopAllActions();
    const float dy = std::fabs(dest.y - a.anime->getPositionY());
    switch (a.moveType)
    {
    case 2:  // JumpTo::create(0.2, pos, |dy|/20 + 8, 1) -- 0x1bc3330-0x1bc3368
        a.anime->runAction(ax::JumpTo::create(kMoveDuration, dest, moveJumpHeight(dy), 1));
        break;
    case 3:  // DelayTime(0.2) with the sprite paused -- 0x1bc32fc-0x1bc3328 (no displacement at all)
        a.anime->runAction(ax::DelayTime::create(kMoveDuration));
        break;
    default:  // MoveTo(0.2) for types 1/4, MoveTo(0.04) for 5 -- 0x1bc33a8, the fcsel at 0x1bc32e0
        a.anime->runAction(ax::MoveTo::create(a.moveType == 5 ? kMoveFast : kMoveDuration, dest));
        break;
    }
    a.anime->restartAction(kMoveCgs);  // `changeMoveAnime` runs immediately after `initMoveAction`
    a.stage         = 1;
    a.moveDest      = dest;
    a.pendingCgs    = pendingCgs;
    a.pendingAction = pendingAction;
    printf("BATTLEACTOR: slot %d '%s' -- MOVE (type %d, %s %.2f s) -> (%.0f,%.0f)%s\n", a.slot, a.name.c_str(),
           a.moveType, a.moveType == 2 ? "JumpTo" : (a.moveType == 3 ? "DelayTime" : "MoveTo"),
           a.moveType == 5 ? kMoveFast : kMoveDuration, dest.x, dest.y,
           pendingCgs != 0 ? "; the action follows on arrival" : "; the covered posture");
    fflush(stdout);
    return true;
}

bool BattleActors::actionsSettled(int side) const
{
    const bool enemySide = side == 2;
    for (const Actor& a : _actors)
        if (a.isTarget == enemySide && !a.dying && a.stage != 0)
        {
            if (std::getenv("PROBE_SETTLE_DBG") != nullptr)
                printf("BATTLEACTOR: [dbg] side %d blocked by slot %d '%s' stage %d\n", side, a.slot, a.name.c_str(),
                       a.stage);
            return false;
        }
    return true;
}

void BattleActors::turnInit(int side)
{
    // A dying unit is not the turn machine's: `playDeath` froze it, and a `checkPosition` repair or `startReturn`
    // would `activateAction(kIdleCgs)` over CGS 6/7 and lose the death pose (the client's init is living-only).

    const bool enemySide = side == 2;
    int checked = 0, repaired = 0, busy = 0;
    for (Actor& a : _actors)
    {
        if (a.isTarget != enemySide)
            continue;
        if (a.dying)
            continue;  // no repair, no return: the death pose stays
        ++checked;
        if (a.stage != 0)
        {
            // The phase machine owns it (`tick`'s own rule) -- the client at a turn init has no unit mid-action,
            // because `checkTurn` gated the turn on the pipeline; the host's gate is `actionsSettled`.
            ++busy;
            printf(
                "BATTLEACTOR: slot %d -- turn init: stage %d still running, the phase machine owns it (the "
                "client has no unit mid-action at a turn init -- `checkTurn` 0x1b0a7d8)\n",
                a.slot, a.stage);
            continue;
        }
        const ax::Vec2 pos = a.anime->getPosition();
        if (std::fabs(pos.x - a.home.x) < 0.5f && std::fabs(pos.y - a.home.y) < 0.5f)
            continue;
        ++repaired;
        printf(
            "BATTLEACTOR: slot %d '%s' -- TURN-INIT REPAIR: away from home (%.0f,%.0f vs %.0f,%.0f) with "
            "nothing owning it -> `checkPosition` 0x1bab314 (from `BattleUnit::initTurn`) returns it; terms "
            "NOT modelled: the skill-jump, the hidden flag +0xf38, +0x576/+0x57e/+0x578/+0x955, state "
            "0x2a/0x2b\n",
            a.slot, a.name.c_str(), pos.x, pos.y, a.home.x, a.home.y);
        startReturn(a);
    }
    // ONE line per turn init: proof the hook was consulted (and that the repair was a no-op, which in this
    // flow it is -- the return runs at the action's own end, so a unit is home before its next turn).
    printf(
        "BATTLEACTOR: turn init for side %d -- %d actor(s) checked, %d repaired, %d still in the phase "
        "machine (`checkPosition` 0x1bab314 consulted at every turn init)\n",
        side, checked, repaired, busy);
}

void BattleActors::startReturn(Actor& a)
{
    if (a.dying)
        return;  // a dead unit does not walk home (and must not activate the idle CGS over the death sheets)
    // The client's phase 8 (`initBack` 0x1bbc1b4): a NO-OP on the home/anime position, else `initBackAction`
    // 0x1bc4bf8's `JumpTo(0.2, home, |dy|/20 + 8, 1)`, the idle CGS going on at once (`changeAnime(1)`).
    const ax::Vec2 pos = a.anime->getPosition();
    if (std::fabs(pos.x - a.home.x) < 0.5f && std::fabs(pos.y - a.home.y) < 0.5f)
    {
        a.stage      = 0;
        a.pendingCgs = 0;
        a.anime->activateAction(kIdleCgs);
        return;
    }
    const float dy = std::fabs(a.home.y - pos.y);
    a.anime->stopAllActions();
    a.anime->runAction(ax::JumpTo::create(kReturnDur, a.home, moveJumpHeight(dy), 1));
    a.anime->activateAction(kIdleCgs);
    a.stage      = 3;
    a.pendingCgs = 0;
    printf("BATTLEACTOR: slot %d '%s' -- RETURN -> home (%.0f,%.0f) (initBackAction 0x1bc4bf8: JumpTo %.2f s)\n",
           a.slot, a.name.c_str(), a.home.x, a.home.y, kReturnDur);
    fflush(stdout);
}

ax::Vec2 BattleActors::attackDestination(const Actor& attacker, const Actor& target) const
{
    // `BattleUnit::getAttackMovePosition` 0x1bc35d0, the single-target branch (the ranged/AoE branch needs
    // the attack range, which the host has no data path for yet -- named in the header). Client units: y down.
    const ax::Vec2 tSize = target.anime->animeSize() * target.anime->getScale();
    const ax::Vec2 aSize = attacker.anime->animeSize() * attacker.anime->getScale();
    const float tcx      = target.anime->getPositionX();
    const float tcy      = kCanvasH - target.anime->getPositionY();
    // T = `getTargetedMovePosition` (slot 0x8a0): the target's FRONT edge -- right edge for a left-side
    // unit, left edge for a right-side one.
    const float front = target.leftSide ? tcx + tSize.x * 0.5f : tcx - tSize.x * 0.5f;
    // `hoff` = the MOVER's `getEffectDispRect(false).w/2 - 8` (0x1bc3728-0x1bc37bc reads SELF's Size at `sp+0x30`;
    // the y-band reads the TARGET's height), signed by the TARGET's `isDispFieldLeft` (0x1bc37a8/0x1bc37c8).
    const float hoff = (aSize.x * 0.5f - 8.0f) * (target.leftSide ? 1.0f : -1.0f);
    // y = getBattleRandom((int)(T.y - h/4), (int)T.y) + the attacker's move offset. The target's `B` term
    // (`getAtkPosOffset`, 0 for characters, a monster-MST string) is not read in this host yet.
    const float yClient = (float)battleRandom((int)(tcy - tSize.y * 0.25f), (int)tcy) + attacker.moveOffset.y;
    ax::Vec2 out;
    out.x = front + hoff + attacker.moveOffset.x;
    out.y = kCanvasH - yClient;
    return out;
}

ax::Vec2 BattleActors::coverDestination(const Actor& cover, const Actor& ally) const
{
    // `initMoveBeforeDef` 0x1bbb2a4 -> `getDefendMoveRect` 0x1bc2df4 -> the protected ally's `getFrontRect(0)`
    // 0x1c2e5b8: an 8-px strip at the ally's FACING edge, destination its bottom-centre (0x1bbb2bc-0x1bbb2e4).
    (void)cover;  // the client reads the cover unit only for the multi-cover path (>= 2 defended)
    const float aw    = ally.anime->animeSize().x * ally.anime->getScale();
    const float ax    = ally.anime->getPositionX();
    const float strip = ally.leftSide ? (ax + aw * 0.5f) : (ax - aw * 0.5f - 8.0f);
    ax::Vec2 out;
    out.x = std::trunc(strip + 4.0f);
    out.y = std::trunc(ally.anime->getPositionY());  // the ally's feet row (rect.y + rect.h in client units)
    return out;
}

BattleActors::Actor* BattleActors::actor(int slot, bool enemy)
{
    // Slots and enemy indices both start at 1, so the SIDE is part of the key: an enemy actor's `slot` is NEGATIVE
    // (`addTarget`: a destination reference, never a slot `issue()` takes), so `issueEnemy` passes `-a.slot`.
    for (Actor& a : _actors)
        if (a.isTarget == enemy && (enemy ? a.slot == -slot : a.slot == slot))
            return &a;
    printf("BATTLEACTOR: %s slot %d is not registered -- no animation\n", enemy ? "enemy" : "player", slot);
    return nullptr;
}

bool BattleActors::playDeath(int index, bool enemy, int deadEffect)
{
    Actor* a = actor(index, enemy);
    if (a == nullptr)
        return false;
    if (a->dying)
        return true;  // already dying -- a second hit must not restart the animation
    // Player side only: an enemy death goes through `noteEnemyDead`, which runs the `+0xf70` schedule; this
    // path would fade on the killing hit and skip the countdown, and no caller does that today.
    if (enemy)
    {
        printf(
            "BATTLEACTOR: enemy %d '%s' -- playDeath is the PLAYER path; an enemy's death is `noteEnemyDead` "
            "(the `+0xf70` schedule lives there)\n",
            index, a->name.c_str());
        fflush(stdout);
        return false;
    }
    // `BattleUnit::changeDeadAnime(bool)` 0x1b8f59c: with the dying sheet, play 6 then `reserveAnime(7, 5)` -- the
    // host's chain (afterMode 2, next = 7). A lone `dead` goes straight there; neither sheet keeps the last one.
    const bool deadOk =
        a->anime->hasAction(kDeadCgs) || a->anime->addAction("dead", kDeadCgs, kHoldLast, /*nextCgsId=*/0);
    const bool dyingOk =
        a->anime->hasAction(kDyingCgs) || a->anime->addAction("dying", kDyingCgs, deadOk ? kChain : kHoldLast,
                                                              /*nextCgsId=*/deadOk ? kDeadCgs : 0);
    if (!deadOk && !dyingOk)
    {
        printf(
            "BATTLEACTOR: %s slot %d '%s' -- NO death sheet (`dying` cgs 6 / `dead` cgs 7): this art ships "
            "neither, so the client's `existCgs(6)` gate leaves the sprite on its last sheet too (the DmgRank "
            "dummy and the tutorial monsters are this case)\n",
            enemy ? "enemy" : "player", index, a->name.c_str());
        return false;
    }
    a->dying = true;
    a->stage = 0;  // the phase machine is OVER for this unit: a dying actor must not hold `actionsSettled`
    a->anime->stopAllActions();  // freeze any dash/return tween: the client has no moving unit that is dead
    if (dyingOk)
    {
        a->anime->activateAction(kDyingCgs);
        printf(
            "BATTLEACTOR: %s slot %d '%s' -- DEATH: cgs 6 `dying` now, cgs 7 `dead` on its end (the client's "
            "`changeDeadAnime(true)`: `changeAnime(6)` + `reserveAnime(7, 5)`)\n",
            enemy ? "enemy" : "player", index, a->name.c_str());
    }
    else
    {
        a->anime->activateAction(kDeadCgs);
        printf(
            "BATTLEACTOR: %s slot %d '%s' -- DEATH: straight to cgs 7 `dead` (no `dying` sheet; the client's "
            "`changeDeadAnime(false)` branch)\n",
            enemy ? "enemy" : "player", index, a->name.c_str());
    }
    fflush(stdout);
    return true;
}

void BattleActors::noteEnemyDead(int index, int deadEffect)
{
    Actor* a = actor(index, /*enemy=*/true);
    if (a == nullptr)
        return;
    // `BattleUnit::setBadState(8, ...)` 0x1bb8e38 writes `+0xf70 = 10` on EVERY death hit (monsters only), and
    // `checkDead` treats that field as an int countdown -- so each hit that lands after the kill re-arms it.
    a->deadEffect = deadEffect;
    a->deathWait  = 10;
    if (deadEffect == 2)
    {
        // The boss path: `checkDead` calls `requestBossDead` and RETURNS (0x1bb5290), so the erase is the
        // scene's job -- see `tickBossDead`. The normal `changeEraseState` never runs for this unit.
        printf(
            "BATTLEACTOR: enemy %d '%s' -- HP 0 and `deadEffect == 2`: the scene's boss-dead machine owns "
            "the erase (`requestBossDead` 0x1b050b8 -> state 0x2e)\n",
            index, a->name.c_str());
        fflush(stdout);
    }
    if (a->dying)
    {
        printf("BATTLEACTOR: enemy %d '%s' -- another death hit: `+0xf70` re-armed to 10 frames\n", index,
               a->name.c_str());
        fflush(stdout);
        return;
    }
    a->dying = true;
    a->stage = 0;                // not a target, not a turn-holder (`firstTarget` skips it)
    a->anime->stopAllActions();  // the client has no moving unit that is dead
    printf(
        "BATTLEACTOR: enemy %d '%s' -- HP 0: the unit is DEAD but STANDS (the client erases it later: the last "
        "hit, then `+0xf70`'s 10 frames, then `deadFadeOut`)\n",
        index, a->name.c_str());
    fflush(stdout);
}

bool BattleActors::deathSettled(int slot) const
{
    for (const Actor& a : _actors)
        if (a.isTarget && a.slot == -slot && a.dying && a.deathWait < 0)
            return true;
    return false;
}

bool BattleActors::eraseFinished(int slot) const
{
    for (const Actor& a : _actors)
        if (a.isTarget && a.slot == -slot && a.eraseFinished)
            return true;
    return false;
}

ax::Rect BattleActors::effectRectForSlot(int slot) const
{
    // Enemy actors are registered with `a.slot = -index` (a destination reference, addTarget's own note), so the
    // lookup is against the NEGATIVE -- comparing to +slot matched nothing and put the chest at (0,0).
    for (const Actor& a : _actors)
        if (a.isTarget && a.slot == -slot)
            return effectRect(a);
    return ax::Rect();
}

bool BattleActors::playEnemyFade(Actor& a, int deadEffect)
{
    // `MonsterUnit::deadFadeOut` 0x1b6a6b0, one shot (`+0x11d0` guard); `deadEffect + 1` indexes `.rodata`
    // 0x2f3f0e6, so only -1..2 are handled, else nothing. `BattleUnit::deadFadeOut` 0x1bc5084 is a bare `ret`.
    a.dying = true;
    a.stage = 0;                // the phase machine is OVER for this unit
    a.anime->stopAllActions();  // the client has no moving unit that is dead
    if (deadEffect < -1 || deadEffect > 2)
    {
        printf(
            "BATTLEACTOR: enemy %d '%s' -- DEATH: deadEffect %d is outside the client's table (-1..2): "
            "`MonsterUnit::deadFadeOut`'s `+1 / cmp 3` rejects it and returns with no animation\n",
            -a.slot, a.name.c_str(), deadEffect);
        fflush(stdout);
        return false;
    }
    if (deadEffect == -1)
    {
        // The client's arm 0 (0x1b6a700): `getAnime()->setIsVisible(false)` -- the body simply disappears. This
        // arm starts no action, so it is also the one whose `exitErase` is not deferred by an animation.
        a.anime->fadeTo(0.0f, 0.0f);
        a.eraseFinished = true;
        printf("BATTLEACTOR: enemy %d '%s' -- DEATH: deadEffect -1 -> the body is hidden (`setIsVisible(false)`)\n",
               -a.slot, a.name.c_str());
        fflush(stdout);
        return true;
    }
    if (deadEffect == 2)
    {
        // `deadFadeOut` arm 3 (0x1b6a744): `deadFadeoutBoss` then `LapisSoundPlayer::playSystemSe(0x30)`.
        a.fadeStarted = true;  // one-shot: the boss-dead machine already latched the erase
        return playBossFade(a);
    }

    // `deadFadeoutNormal` 0x1b6a758: `int(c*10)` 0.05 s shake steps (0.5c s), >12 px off home zeroed; the ghost
    // cross-fades on ONE node (createCopy, tint 183,45,214) -- STAGED. The boss arm is `playBossFade` above.
    int ampX = 0, ampY = 0, steps = 0, se = 0;
    float c          = 1.0f;
    const char* what = "";
    if (deadEffect == 0)
    {
        ampX = 0, ampY = 0, c = 1.0f, steps = 10, se = 0x2f;
        what = "deadFadeoutNormal(0,0,1.0)";
    }
    else
    {
        ampX = 3, ampY = 3, c = 5.0f, steps = 50, se = 0x30;
        what = "deadFadeoutNormal(3,3,5.0)";
    }
    const float step       = 0.05f;
    const float tintIn     = 0.3f * c;  // the ghost's fade-in
    const float hold       = 0.3f * c;  // its hold
    const float outDur     = 0.6f * c;  // its fade-out
    const ax::Color32 tint = ax::Color32(183, 45, 214);

    // THE SHAKE -- `getRandom(half, full)` with a random sign, zeroed past the 12 px home guard. `rand()` is
    // unseeded on purpose: the run is reproducible, so a capture pair differs only by what changed.
    ax::Vector<ax::FiniteTimeAction*> shakes;
    if (ampX > 0 || ampY > 0)
    {
        float xOff = a.anime->getPosition().x - a.home.x;
        float yOff = a.anime->getPosition().y - a.home.y;
        auto pick  = [](int full) {
            const int lo = full / 2;  // `getRandom(ax/2, ax)` -- 0 is a legal draw (0x1b6a808)
            const int m  = lo + (int)(std::rand() % (unsigned)(full - lo + 1));
            return (std::rand() & 1) != 0 ? -m : m;
        };
        for (int i = 0; i < steps; ++i)
        {
            int dx = pick(ampX);
            int dy = pick(ampY);
            if (std::fabs(xOff + (float)dx) > 12.0f)
                dx = 0;
            if (std::fabs(yOff + (float)dy) > 12.0f)
                dy = 0;
            xOff += (float)dx;
            yOff += (float)dy;
            shakes.pushBack(ax::Spawn::create(ax::MoveBy::create(step, ax::Vec2((float)dx, 0.0f)),
                                              ax::MoveBy::create(step, ax::Vec2(0.0f, (float)dy)), nullptr));
        }
    }

    // The ghost's clock: tint in, hold, fade out (the original's own `FadeOut(c)` is subsumed).
    a.anime->tintTo(tintIn, tint);
    if (!shakes.empty())
        a.anime->runAction(ax::Sequence::create(shakes));
    a.anime->runAction(ax::Sequence::create(
        ax::DelayTime::create(tintIn + hold),
        ax::CallFunc::create([anime = a.anime, outDur]() { anime->fadeTo(outDur, 0.0f); }), nullptr));
    // The fade's COMPLETION is the transition: `deadFadeoutNormal`'s `$_0` lambda tail-calls slot 0x7f0
    // (`exitErase`), which is what enters state 0xd and builds the box. Total = tintIn + hold + outDur.
    Actor* done = &a;
    a.anime->runAction(ax::Sequence::create(ax::DelayTime::create(tintIn + hold + outDur), ax::CallFunc::create([done] {
        if (done != nullptr)
            done->eraseFinished = true;
    }),
                                            nullptr));
    playSe(se == 0x2f ? "se_battle_extinct_1" : "se_battle_special_extinct_1",
           se == 0x2f ? "MonsterUnit::deadFadeOut 0x1b6a724 -> playSystemSe(0x2f)"
                      : "MonsterUnit::deadFadeOut 0x1b6a74c -> playSystemSe(0x30)");
    printf(
        "BATTLEACTOR: enemy %d '%s' -- DEATH: %s (deadEffect %d): RGB(%d,%d,%d) over %.2fs, hold %.2fs, "
        "fade %.2fs; %d shake step(s) x %.2fs, amplitude 0..%d px; system SE 0x%02x\n",
        -a.slot, a.name.c_str(), what, deadEffect, (int)tint.r, (int)tint.g, (int)tint.b, tintIn, hold, outDur, steps,
        step, ampX, (unsigned)se);
    fflush(stdout);
    return true;
}

bool BattleActors::playBossFade(Actor& a)
{
    a.dying = true;
    a.stage = 0;
    a.anime->stopAllActions();
    // `deadFadeOut` arm 3 (0x1b6a744) plays SE 0x30 right after `deadFadeoutBoss` returns.
    playSe("se_battle_special_extinct_1", "MonsterUnit::deadFadeOut 0x1b6a74c -> playSystemSe(0x30)");
    // `deadFadeoutBoss` 0x1b6ad2c hides the live body (+0x374) and plays TWO render-texture snapshots; the host
    // has no second node, so the live body runs the same concurrent Spawn (the halves are NOT modelled).
    a.anime->setVisible(true);
    a.anime->fadeTo(0.0f, 1.0f);  // `setOpacity(255)` does NOT reset `_overlayAlpha`
    a.anime->setPaused(true);     // `EdgeAnime::pauseAnime` -- the client freezes the corpse

    // `getDeadShakeList(80, 0.05, 1, 1)`: one random sign, then STRICT alternation; 12 px x / 13 px y clamp.
    ax::Vector<ax::FiniteTimeAction*> shakes;
    float xOff = 0.0f, yOff = 0.0f;
    int sx = (std::rand() & 1) != 0 ? 1 : -1;
    int sy = (std::rand() & 1) != 0 ? 1 : -1;
    for (int i = 0; i < 80; ++i)
    {
        int dx = sx;
        int dy = sy;
        if (std::fabs(xOff + (float)dx) > 12.0f)
            dx = 0;
        if (std::fabs(yOff + (float)dy) >= 13.0f)
            dy = 0;
        xOff += (float)dx;
        yOff += (float)dy;
        if (dx != 0)
            sx = -sx;
        else
            sx = (std::rand() & 1) != 0 ? 1 : -1;
        if (dy != 0)
            sy = -sy;
        else
            sy = (std::rand() & 1) != 0 ? 1 : -1;
        shakes.pushBack(ax::Spawn::create(ax::MoveBy::create(0.05f, ax::Vec2((float)dx, 0.0f)),
                                          ax::MoveBy::create(0.05f, ax::Vec2(0.0f, (float)dy)), nullptr));
    }

    // The tint arm (0.5 s -> 1.5 s to RED) and the fade arm (1.5 s -> 2.0 s), both concurrent with the shake.
    a.anime->runAction(ax::Sequence::create(
        ax::DelayTime::create(0.5f),
        ax::CallFunc::create([anime = a.anime]() { anime->tintTo(1.5f, ax::Color32(255, 0, 0)); }), nullptr));
    a.anime->runAction(ax::Sequence::create(ax::DelayTime::create(1.5f),
                                            ax::CallFunc::create([anime = a.anime]() { anime->fadeTo(2.0f, 0.0f); }),
                                            nullptr));
    if (!shakes.empty())
        a.anime->runAction(ax::Sequence::create(shakes));
    // `deadFadeoutBoss`'s own `$_1` lambda: the whole sequence's completion tail-calls `exitErase` (slot 0x7f0),
    // which enters state 0xd. The longest arm is the 80 x 0.05 s shake = 4.0 s.
    Actor* done = &a;
    a.anime->runAction(ax::Sequence::create(ax::DelayTime::create(4.0f), ax::CallFunc::create([done] {
        if (done != nullptr)
            done->eraseFinished = true;
    }),
                                            nullptr));

    printf(
        "BATTLEACTOR: enemy %d '%s' -- DEATH: deadFadeoutBoss() (deadEffect 2, `3t7pZM5V`): the concurrent "
        "`Spawn` -- 80 x 0.05 s shake (1 px), `TintTo(1.5, RED)` from 0.5 s, `FadeOut(2.0)` from 1.5 s (4.0 s "
        "total); the two `getRenderTexture` halves are NOT modelled\n",
        -a.slot, a.name.c_str());
    fflush(stdout);
    return true;
}

void BattleActors::playSe(const char* cue, const char* chain)
{
    if (_sound)
        _sound(cue, chain);
    else
    {
        printf("BATTLEACTOR: SE %s -- not wired (no sound hook); %s\n", cue, chain);
        fflush(stdout);
    }
}

void BattleActors::requestBossDead(int enemyIndex)
{
    _bossDeadSlot  = enemyIndex;
    _bossDeadState = 0x2e;
    _bossDeadTimer = 61;  // the gate opens when `+0x5ec` goes negative (the 61st update, 0x1e3e4a4)
    printf(
        "BOSSDEAD: enemy %d -- `checkDead` called `requestBossDead` (vtable +0x5a8) and returned, so the "
        "normal `changeEraseState` is skipped; the scene's boss-dead machine owns the erase (state 0x2e, 61 "
        "frames + the item/flag gates)\n",
        enemyIndex);
    fflush(stdout);
}

void BattleActors::tickBossDead(float dt)
{
    if (_bossDeadState == 0)
        return;
    if (_bossDeadState == 0x2e)
    {
        if (_bossDeadTimer > 0)
            --_bossDeadTimer;
        if (_bossDeadTimer <= 0)
        {
            // The client also requires `BattleItemList::getCount()==0` (0x1e3e7fc); the host has no item list.
            Actor* boss = nullptr;
            for (Actor& a : _actors)
                if (a.isTarget && -a.slot == _bossDeadSlot)
                {
                    boss = &a;
                    break;
                }
            if (boss != nullptr && boss->deadEffect == 2)
            {
                _bossDeadState = 0x2f;
                printf("BOSSDEAD: state 0x2e -> 0x2f (the timer ran out; the dead effect is 2)\n");
                fflush(stdout);
            }
        }
        return;
    }
    if (_bossDeadState == 0x2f)
    {
        // `initBossDeadBgEffect` pauses every enemy's anime (0x1e3ff70-0x1e3ffa8).
        for (Actor& a : _actors)
            if (a.isTarget)
                a.anime->setPaused(true);
        printf(
            "BOSSDEAD: state 0x2f -> `initBossDeadBgEffect` 0x1e3fed8 -- `battle_boss_dead_bg.bmb` at "
            "(fieldRect.w/2, fieldRect.h/2), layer 5 z 0xff; every enemy's anime pauses; SE 103 "
            "`se_ev_common_flush` (the effect itself is NOT modelled -- no `.efkefc`)\n");
        fflush(stdout);
        playSe("se_ev_common_flush", "BattleScene::initBossDeadBgEffect 0x1e3ffb0 -> playSystemSe(0x67)");
        if (_effect)
            _effect("battle_boss_dead_bg", "BattleScene::initBossDeadBgEffect 0x1e3fed8");
        else
            printf("BOSSDEAD: no effect hook -- the battle_boss_dead_bg flash is not wired\n");
        _bossDeadEffect =
            2.0f;  // FALLBACK ONLY: the asset's root Life, 120 frames @ 60 fps; the ended-hook is the path
        _bossDeadState = 0x30;
        return;
    }
    if (_bossDeadState == 0x30)
    {
        // The client's state 0x30 has NO timer: it waits `BishamonData::getEndFlg()` (0x1e3e4d4) -- the effect's own
        // end. So ask the effect, and keep the asset's 120-frame life only for a host with no ended-hook wired.
        bool ended = false;
        if (_effectEnded)
            ended = _effectEnded();
        else
        {
            _bossDeadEffect -= dt;
            ended = _bossDeadEffect <= 0.0f;
        }
        if (ended)
        {
            _bossDeadState = 0x31;
            printf("BOSSDEAD: state 0x30 -> 0x31 (the bg effect ended)\n");
            fflush(stdout);
        }
        return;
    }
    if (_bossDeadState == 0x31)
    {
        // `initBossDead` 0x1e40064 -> `changeEraseState()` (slot +0x7e8) on every enemy.
        for (Actor& a : _actors)
        {
            if (!a.isTarget || !a.dying || a.fadeStarted)
                continue;
            a.fadeStarted = true;
            if (a.anime->hasAction(1))
                a.anime->activateAction(1);  // `BattleUnit::initErase` 0x1bc4f90 -> `changeAnime(1)`
            playEnemyFade(a, a.deadEffect);  // each enemy runs its OWN `deadFadeOut`
        }
        _bossDeadFade  = 4.0f;  // the concurrent Spawn's 4.0 s
        _bossDeadState = 0x32;
        printf("BOSSDEAD: state 0x31 -> 0x32 (`initBossDead` erased the enemy party)\n");
        fflush(stdout);
        return;
    }
    if (_bossDeadState == 0x32)
    {
        _bossDeadFade -= dt;
        bool allDown = _bossDeadFade <= 0.0f;
        if (allDown)
        {
            _bossDeadState = 0;
            printf("BOSSDEAD: state 0x32 -> 8 (every enemy is erased; `loopBossDead` released the scene)\n");
            fflush(stdout);
        }
        return;
    }
}

bool BattleActors::ensureAction(Actor& a, const char* action, int cgsId, int afterMode)
{
    if (a.anime->hasAction(cgsId))
        return true;
    if (a.anime->addAction(action, cgsId, afterMode, 0))
    {
        printf("BATTLEACTOR: slot %d '%s' -- registered cgs %d ('unit_%s_cgs_<id>.csv', afterMode %d)\n", a.slot,
               a.name.c_str(), cgsId, action, afterMode);
        return true;
    }
    printf(
        "BATTLEACTOR: slot %d '%s' -- cgs %d ('%s') is not in this unit's pack: CAPABILITY-GATED per unit "
        "(the token ships on other units; the client's EdgeAnime::existCgs gate exists for exactly this and "
        "falls back)\n",
        a.slot, a.name.c_str(), cgsId, action);
    return false;
}

void BattleActors::playWinAnime()
{
    // `initWinAnime` 0x1bc5174 whole (docs/decompiled/BattleUnit__initWinAnime.c): dead returns; else CGS 9, reserve
    // 10, state = 0x11 -- a DIRECT write that replaces the action state, so our `stage` must stop. Named: brave shift.
    int played = 0, dead = 0, stopped = 0;
    for (Actor& a : _actors)
    {
        if (a.isTarget || a.anime == nullptr)
            continue;
        if (a.dying)
        {
            ++dead;  // client state 0xe: no anime change, no state write
            continue;
        }
        if (a.stage != 0)
        {
            printf(
                "BATTLEACTOR: slot %d '%s' -- state 0x11 replaces stage %d (active cgs %d, pending cgs %d); the "
                "action state stops, so the pending cgs cannot restart during the celebration\n",
                a.slot, a.name.c_str(), a.stage, a.anime->activeCgsId(), a.pendingCgs);
            ++stopped;
        }
        a.stage      = 0;
        a.pendingCgs = 0;
        a.queuedCmd  = 0;
        a.waitLeft   = -1.0f;
        // `changeAnime(9)` + `reserveAnime(10,-1)`: each no-ops when the CGS is missing; the state write does not.
        const bool haveBefore = ensureAction(a, "win_before", kWinBeforeCgs, kHoldLast);
        const bool haveWin    = ensureAction(a, "win", kWinCgs, kLoop);
        if (haveBefore)
        {
            a.anime->activateAction(kWinBeforeCgs);
            ++played;
        }
        else
            printf("BATTLEACTOR: slot %d '%s' -- changeAnime(9) NO-OPS (existCgs 9 false): the old cgs stays\n", a.slot,
                   a.name.c_str());
        if (!haveWin)
            printf(
                "BATTLEACTOR: slot %d '%s' -- reserveAnime(10,-1) NO-OPS (existCgs 10 false); state 0x11 is "
                "still written\n",
                a.slot, a.name.c_str());
    }
    printf(
        "WAVEBATTLE: win anime started on %d part(ies) -- cgs %d then %d, each on its own end; %d dead skipped "
        "(state 0xe), %d action machine(s) stopped by state 0x11\n",
        played, kWinBeforeCgs, kWinCgs, dead, stopped);
    fflush(stdout);
}

void BattleActors::onClearFloor()
{
    // The 120 frames are a FLOOR: `loopWaveBattleClear` 0x204f590 then waits for the clear anime and the scene
    // transition, while the unit CGS loops. This line names what each unit plays at the floor (no result scene yet).
    for (const Actor& a : _actors)
    {
        if (a.isTarget || a.anime == nullptr)
            continue;
        printf("BATTLEACTOR: slot %d '%s' -- clear floor 120: active cgs %d, stage %d\n", a.slot, a.name.c_str(),
               a.anime->activeCgsId(), a.stage);
    }
    fflush(stdout);
}

bool BattleActors::issueEnemy(int enemyIndex,
                              int reserveCmd,
                              int targetPlayerSlot,
                              long long skillId,
                              bool battleStartActive)
{
    Actor* a = actor(enemyIndex, /*enemy=*/true);
    if (a == nullptr)
    {
        printf(
            "BATTLEACTOR: enemy slot %d has NO actor -- no sprite was registered for it, so the issue is "
            "dropped (the unit still holds its turn's decision)\n",
            enemyIndex);
        return false;
    }
    // The same one-issue-at-a-time gate the player's path honours (the client's action-enable state).
    if (a->stage != 0)
    {
        printf("BATTLEACTOR: enemy %d '%s' -- reserved command %d refused: mid-move (stage %d)\n", enemyIndex,
               a->name.c_str(), reserveCmd, a->stage);
        fflush(stdout);
        return false;
    }
    a->targetIsEnemy = false;  // an enemy's action is aimed at the PARTY
    a->targetSlot    = targetPlayerSlot;
    a->skillId       = skillId;
    beginIssue(*a, reserveCmd, monsterPreMoveFrames(battleStartActive), /*enemyPath=*/true);
    return true;
}

void BattleActors::beginIssue(Actor& a, int reserveCmd, int waitFrames, bool enemyPath)
{
    a.queuedCmd   = reserveCmd;
    a.queuedEnemy = enemyPath;
    if (waitFrames < 0)
        waitFrames = 0;
    // `loopWait`: decrement, and proceed when the result is NEGATIVE -- so `waitFrames` costs `waitFrames + 1`
    // frames. The clock is the frame: `tick` receives `kFixedDelta` (1/60 s) from the scene.
    a.waitLeft = static_cast<float>(waitFrames + 1) / 60.0f;
    a.stage    = 5;
    printf(
        "BATTLEACTOR: %s %d '%s' -- WAIT %d frame(s) before the move (client state 3: `getActionWait` -> `+0x5d8`, "
        "then state 5's `+0xe4c`; STAGED as one clock -- the two countdowns run in different states)\n",
        enemyPath ? "enemy" : "slot", enemyPath ? -a.slot : a.slot, a.name.c_str(), waitFrames);
    fflush(stdout);
}

void BattleActors::issueCommon(Actor& actorRef, int reserveCmd, long long skillId)
{
    (void)skillId;  // carried on the actor for the callback; the switch below is the same for both sides
    // (`changeActionAnime`, 0x1bba914) is a process-type chain whose context is unverified (BT-024).
    const char* action = nullptr;
    int cgs            = 0;
    switch (reserveCmd)
    {
    case 0:
        action = "atk";  // the client's pt-1 physical choice
        cgs    = kAtkCgs;
        break;
    case 2:
        action = "magic_atk";  // the cast, after the `magic_standby` charge the pick set
        cgs    = 5;
        break;
    case 3:
        action = "atk";  // STAGED stand-in: specials have no distinct sheet in the member map
        cgs    = kAtkCgs;
        break;
    case 6:
        action = "limit_atk";
        cgs    = 13;
        break;
    default:
        break;
    }
    if (action == nullptr)
    {
        printf(
            "BATTLEACTOR: slot %d '%s' -- reserved command %d issued: NO unit animation yet (the client's "
            "guard/beast/item execution paths are unread; STAGED)\n",
            actorRef.slot, actorRef.name.c_str(), reserveCmd);
        fflush(stdout);
        return;
    }
    actorRef.issuedCmd = reserveCmd;  // read back by `fireActionStart` whatever phase the action starts in
    // The dash (phase 6) runs before the action (phase 7); `tick` then returns the unit (phase 8), and a unit that
    // cannot move, or has no target, plays in place. A player's aim is `firstTarget()`, an enemy's the AI's slot.
    Actor* target = actor(actorRef.targetSlot, /*enemy=*/!actorRef.isTarget);  // the slot LATCHED at issue
    if (target != nullptr)
    {
        const ax::Vec2 dest = attackDestination(actorRef, *target);
        if (startMove(actorRef, dest, cgs, action))
        {
            printf(
                "BATTLEACTOR: %s %d '%s' -- ISSUE reserved command %d: DASH to (%.0f,%.0f), then %s (cgs "
                "%d) on arrival, then the return (client order: getAttackMovePosition 0x1bc35d0 -> "
                "initMoveAction -> changeMoveAnime -> the action; STAGED trigger)\n",
                actorRef.isTarget ? "enemy" : "slot", actorRef.slot, actorRef.name.c_str(), reserveCmd, dest.x, dest.y,
                action, cgs);
            fflush(stdout);
            return;
        }
    }
    if (!ensureAction(actorRef, action, cgs, kHoldLast))
        return;
    actorRef.anime->restartAction(cgs);
    printf(
        "BATTLEACTOR: %s %d '%s' -- ISSUE reserved command %d -> %s (cgs %d; STAGED mapping -- the client "
        "chooses at execution via changeActionAnime, whose context is unverified, BT-024)\n",
        actorRef.isTarget ? "enemy" : "slot", actorRef.slot, actorRef.name.c_str(), reserveCmd, action, cgs);
    fflush(stdout);
    fireActionStart(actorRef, cgs);
}

void BattleActors::issue(int slot, int reserveCmd, bool autoBattle)
{
    Actor* a = actor(slot);
    if (a == nullptr)
        return;
    // One issue at a time: the client arms its input on the unit's action-enable state, and a second issue
    // mid-move would `stopAllActions()` the running tween and retarget (an audit finding).
    if (a->stage != 0)
    {
        printf(
            "BATTLEACTOR: slot %d '%s' -- reserved command %d refused: the unit is mid-move (stage %d) -- the "
            "client's own gate is its action-enable state\n",
            slot, a->name.c_str(), reserveCmd, a->stage);
        fflush(stdout);
        return;
    }
    // The showcase (`PROBE_CGS_CYCLE`, a VIEWER) restarts CGSs on a timer, so an action on its slot is reset before
    // its one-shot can finish and the phase machine starves (`PROBE_ISSUE`); an issue takes the slot back.
    stopCycleIfOwned(slot);
    // A tap executes the command the unit holds (Attack by default); what waits is the turn's END, not the action:
    // `isFinishedCommandInput` 0x1aeb5c0, so a kill never locks the party out. The pre-move wait staggers AUTO.
    beginIssue(*a, reserveCmd, playerPreMoveFrames(slot, autoBattle), /*enemyPath=*/false);
}

// The issue body -- called by `beginIssue` after the client's pre-move wait (states 3/5), so the command is executed
// on the issue and only the turn's END waits for the party (`isFinishedCommandInput`). The name is historical.
void BattleActors::dispatchQueued(Actor& actorRef, int reserveCmd)
{
    Actor* a       = &actorRef;
    const int slot = actorRef.slot;  // the message's spelling; `actorRef` is the same object
    // The target is latched at EXECUTION: the client builds the list in `PlayerUnit::initMoveBefore` 0x1c343c8 ->
    // `BattleUnit::setTargetList` 0x1c32a88, after the wait and before the move, never inside the action.
    if (Actor* t = firstTarget())
    {
        a->targetIsEnemy = true;
        a->targetSlot    = -t->slot;  // an enemy actor stores `-index` (see `addTarget`)
    }
    // GUARD = action type 1: no move (the mask above), and `initAction` case 1 (0x1bbbad4) sets `isGuard` and plays
    // group 9000170 on its OWN rect. The cover slide is state 4 (`initMoveBeforeDef`) -- defend, not guard.
    if (reserveCmd == 1)
    {
        a->issuedCmd = reserveCmd;
        if (onGuardEffect)
            onGuardEffect(a->isTarget ? -a->slot : a->slot, a->isTarget, effectRect(*a));
        // A posture still has to END: `actionsSettled` counts a non-zero stage as pending, so the hold is a stage.
        a->stage = 4;
        a->anime->activateAction(kIdleCgs);
        a->anime->runAction(ax::DelayTime::create(kCoverHold));
        printf(
            "BATTLEACTOR: slot %d '%s' -- GUARD: stays at home (initMove 0x1bbb3b8 vetoes the tween), effect group "
            "9000170 on its own rect, hold %.2f s\n",
            slot, a->name.c_str(), kCoverHold);
        fflush(stdout);
        return;
    }
    // STAGED mapping (see the header): by reserved command, because the client's real chooser
    issueCommon(*a, reserveCmd, 0);
}

void BattleActors::playReady(int slot, int reserveCmd)
{
    Actor* a = actor(slot);
    if (a == nullptr)
        return;
    stopCycleIfOwned(slot);  // the same race as `issue` (see there)
    // `changeReadyAnime`'s jump table 0x1bba56c (`.rodata` 0x2f427f6 by the `+0xe38` reserve command, which
    // `getReserveCmdID` 0x1bb028c / `setReserveCmdID` 0x1bedbfc store): 2/4 -> cgs 4, 3/6 -> 11, 0/5 -> idle.
    const char* action = nullptr;
    int cgs            = kIdleCgs;
    if (reserveCmd == 2 || reserveCmd == 4)
    {
        action = "magic_standby";
        cgs    = kMagicStandbyCgs;
    }
    else if (reserveCmd == 3 || reserveCmd == 6)
    {
        action = "standby";
        cgs    = kStandbyCgs;
    }
    if (action == nullptr)
    {
        a->anime->activateAction(kIdleCgs);
        printf(
            "BATTLEACTOR: slot %d '%s' -- reserved command %d has NO charging pose (changeReadyAnime's "
            "idle path) -> idle\n",
            slot, a->name.c_str(), reserveCmd);
        fflush(stdout);
        return;
    }
    if (!ensureAction(*a, action, cgs, kLoop))
        return;
    a->anime->restartAction(cgs);
    printf(
        "BATTLEACTOR: slot %d '%s' -- ABILITY (reserved command %d) -> %s (cgs %d; client changeReadyAnime "
        "0x1bba56c)\n",
        slot, a->name.c_str(), reserveCmd, action, cgs);
    fflush(stdout);
}

void BattleActors::setPendingHitsFor(PendingForFn fn)
{
    _pendingHitsFor = std::move(fn);
}

void BattleActors::tick(float dt, bool hitsPending)
{
    // The boss-dead scene machine (`0x2e..0x32`) runs first: in state 0x31 it erases the party, so the
    // actors below must see `fadeStarted` already set.
    tickBossDead(dt);
    for (Actor& a : _actors)
    {
        if (a.anime == nullptr)
            continue;
        // The erase schedule: an enemy killed this action stands until the last hit
        // lands and `+0xf70` (10 frames, reset per death hit) has run out -- then `initErase` + `deadFadeOut`.
        if (a.dying && a.isTarget && !a.fadeStarted)
        {
            // The pin: while hits remain scheduled for this unit the erase countdown holds at 10, and a new action
            // pins it again -- `checkDead`'s state gate (0xb/2): state 2 only once the pipeline is done.
            if (_pendingHitsFor && _pendingHitsFor(true, -a.slot) > 0)
                a.deathWait = 10;
            if (a.deathWait > 0)
                --a.deathWait;
            else if (a.deathWait == 0)
                a.deathWait = -1;  // `+0xf70` expired: the countdown itself no longer gates
            (void)hitsPending;
            if (a.deathWait < 0)
            {
                if (a.deadEffect == 2)
                {
                    if (!a.bossDeadRequested)
                    {
                        a.bossDeadRequested = true;
                        requestBossDead(-a.slot);
                    }
                    continue;  // the boss-dead machine erases it, not this path
                }
                a.fadeStarted = true;
                // `BattleUnit::initErase` 0x1bc4f90 runs `changeAnime(1)` before the virtual `deadFadeOut`.
                if (a.anime->hasAction(1))
                    a.anime->activateAction(1);
                printf(
                    "BATTLEACTOR: enemy %d '%s' -- the action's hits are done and `+0xf70` has run out -> "
                    "`changeEraseState` -> `initErase` (anime 1) -> `deadFadeOut`\n",
                    -a.slot, a.name.c_str());
                fflush(stdout);
                playEnemyFade(a, a.deadEffect);
                continue;
            }
            continue;
        }
        // A dying unit's animation is the death sheets': no phase machine, no idle bounce. The 6 -> 7 chain
        // happens inside `EdgeAnimePlayer` (afterMode 2), reported here where the active id reads back.
        if (a.dying)
        {
            if (a.anime->activeCgsId() == kDeadCgs && a.deathCgsLogged != kDeadCgs)
            {
                a.deathCgsLogged = kDeadCgs;
                printf("BATTLEACTOR: %s %d '%s' -- the DYING sheet ended -> cgs 7 `dead` (the reserved beat)\n",
                       a.isTarget ? "enemy" : "slot", a.isTarget ? -a.slot : a.slot, a.name.c_str());
                fflush(stdout);
            }
            continue;
        }
        // The pre-move wait (the client's states 3/5 -- see `beginIssue`). It is a stage, not a timer outside the
        // machine, so `actionsSettled` counts it and a turn cannot end under a queued command.
        if (a.stage == 5)
        {
            a.waitLeft -= dt;
            if (a.waitLeft > 0.0f)
                continue;
            a.stage = 0;
            printf("BATTLEACTOR: %s %d '%s' -- the pre-move wait ended; issuing now\n", a.isTarget ? "enemy" : "slot",
                   a.isTarget ? -a.slot : a.slot, a.name.c_str());
            fflush(stdout);
            if (a.queuedEnemy)
                issueCommon(a, a.queuedCmd, a.skillId);
            else
                dispatchQueued(a, a.queuedCmd);
            continue;
        }
        // The move phases: 1 dash -> 2 the action -> 3 the return. The end test is
        // the sprite's action count (`loopMoveAction` 0x1bc304c) and, for the action, the CGS end (`EdgeAnime::isEnd`).
        if (a.stage == 1 && a.anime->getNumberOfRunningActions() == 0)
        {
            // The arrival check -- an observable INDEPENDENT of the arithmetic that aimed the move: the node's own
            // position, read back, against what `startMove` intended (else the code under test prints its own pass).
            const ax::Vec2 at = a.anime->getPosition();
            printf(
                "BATTLEACTOR: slot %d '%s' -- arrival check: at (%.1f,%.1f), intended (%.1f,%.1f), delta "
                "(%.1f,%.1f), active cgs %d\n",
                a.slot, a.name.c_str(), at.x, at.y, a.moveDest.x, a.moveDest.y, at.x - a.moveDest.x,
                at.y - a.moveDest.y, a.anime->activeCgsId());
            fflush(stdout);
            // Phase 7 needs a ONE-SHOT to finish or stage 2 never ends: the move CGS loops (afterMode 0) and
            // `oneShotFinished()` stays false (a unit can own `move` but not `limit_atk`), so a missing sheet goes on.
            if (a.pendingCgs != 0 && ensureAction(a, a.pendingAction.c_str(), a.pendingCgs, kHoldLast))
            {
                a.stage        = 2;
                a.phasesPlayed = 0;  // the action starts at phase 0
                a.anime->restartAction(a.pendingCgs);
                printf("BATTLEACTOR: slot %d '%s' -- arrived -> %s (cgs %d); the return follows\n", a.slot,
                       a.name.c_str(), a.pendingAction.c_str(), a.pendingCgs);
                fflush(stdout);
                fireActionStart(a, a.pendingCgs);  // phase 7: the effect layer's clock origin
            }
            else if (a.pendingCgs != 0)
            {
                printf(
                    "BATTLEACTOR: slot %d '%s' -- arrival: the action sheet is not on disk -> the return (a "
                    "stage nothing could finish would stall the actor)\n",
                    a.slot, a.name.c_str());
                fflush(stdout);
                startReturn(a);
            }
            else
            {
                // The cover posture (stage 4) MUST end: `actionsSettled` counts a non-zero stage as pending, so a
                // posture without one freezes `BattleTurn` forever. The hold is `kCoverHold`; then the return.
                a.stage = 4;
                a.anime->activateAction(kIdleCgs);
                a.anime->runAction(ax::DelayTime::create(kCoverHold));
                printf(
                    "BATTLEACTOR: slot %d '%s' -- the cover posture holds %.2f s (STAGED: the client's slide "
                    "belongs to a defence event, so it has no hold of its own), then the return\n",
                    a.slot, a.name.c_str(), kCoverHold);
            }
        }
        else if (a.stage == 2 && a.anime->oneShotFinished())
        {
            // Per-phase queue: `readySkill` 0x1bc7414 fills `+0x618` with one `BattleCommandSkill` per `@` phase;
            // `loopAction` 0x1bb1a20 ends below 1 pending (0x1bb1a94); the host plays one action per phase.
            if (a.phasesPlayed + 1 < a.actionPhases)
            {
                ++a.phasesPlayed;
                a.anime->restartAction(a.pendingCgs);
                printf(
                    "BATTLEACTOR: slot %d '%s' -- phase %d of %d of the action (cgs %d): the client queues one "
                    "action per phase\n",
                    a.slot, a.name.c_str(), a.phasesPlayed + 1, a.actionPhases, a.pendingCgs);
                fflush(stdout);
                fireActionStart(a, a.pendingCgs);  // this phase's own effect/damage rows
            }
            else
            {
                startReturn(a);
            }
        }
        else if (a.stage == 4 && a.anime->getNumberOfRunningActions() == 0)
        {
            startReturn(a);  // the held posture ends -> the return (phase 8), so the pipeline can settle
        }
        else if (a.stage == 3 && a.anime->getNumberOfRunningActions() == 0)
        {
            a.stage = 0;
            a.anime->activateAction(kIdleCgs);
        }
        if (a.stage != 0)
            continue;  // the phase machine owns this actor; the one-shot bounce below would fight it

        if (!a.anime->oneShotFinished())
            continue;
        if (a.anime->activeCgsId() == kWinBeforeCgs)
        {
            // state 0x11: `getActiveCgsID() == 9 && isEnd` -> `changeAnime(10)`.
            a.anime->activateAction(kWinCgs);
            printf("BATTLEACTOR: slot %d '%s' -- win_before ended -> win (state 0x11)\n", a.slot, a.name.c_str());
            fflush(stdout);
            continue;
        }
        if (a.anime->activeCgsId() == kIdleCgs)
            continue;
        // While the showcase cycle owns this slot, the CGS's end must NOT bounce it to idle -- the cycle's own
        // hold timer decides when the next example plays, and a finished one-shot should show its last frame.
        if (_cycling && a.slot == _cycleSlot)
            continue;
        printf(
            "BATTLEACTOR: slot %d '%s' -- action cgs %d finished -> idle (STAGING: the CGS end stands in "
            "for the client's action end)\n",
            a.slot, a.name.c_str(), a.anime->activeCgsId());
        fflush(stdout);
        a.anime->activateAction(kIdleCgs);
    }

    if (!_cycling)
        return;
    _cycleAcc += dt;
    if (_cycleAcc >= _cycleHold)
    {
        _cycleAcc = 0.0f;
        if (!advanceCycle())
        {
            _cycling = false;
            printf("BATTLEACTOR: showcase cycle for slot %d finished -- back to the unit's own state\n", _cycleSlot);
            fflush(stdout);
        }
    }
}

bool BattleActors::playCgs(int slot, int cgsId)
{
    Actor* a = actor(slot);
    if (a == nullptr || a->anime == nullptr)
        return false;
    const char* action = actionNameForCgs(cgsId);
    if (action[0] == 0)
    {
        printf("BATTLEACTOR: slot %d -- cgs %d is not in `getAnimeActionName`'s 1..24 table\n", slot, cgsId);
        return false;
    }
    // A viewer plays a one-shot to its end and holds it; only the idles loop, so the frame keeps moving under
    // the showcase's hold timer. The client's own after-modes come from the state machine, not from here.
    const bool loop  = (cgsId == 1 || cgsId == 11);
    const bool fresh = !a->anime->hasAction(cgsId);  // an existing CGS keeps its own after-mode
    if (!ensureAction(*a, action, cgsId, loop ? kLoop : kHoldLast))
        return false;
    a->anime->restartAction(cgsId);
    printf("BATTLEACTOR: slot %d '%s' -- cgs %d '%s' (%s, %d frame(s))\n", slot, a->name.c_str(), cgsId, action,
           fresh ? (loop ? "loop" : "hold last") : "already registered -- its own after-mode holds",
           a->anime->frameCount());
    fflush(stdout);
    return true;
}

void BattleActors::startCycle(int slot, float seconds)
{
    Actor* a = actor(slot);
    if (a == nullptr || a->anime == nullptr)
        return;
    _cycling    = true;
    _cycleSlot  = slot;
    _cycleIndex = -1;  // `advanceCycle` steps before playing the first
    _cycleHold  = seconds > 0.2f ? seconds : 0.2f;
    _cycleAcc   = 0.0f;
    printf(
        "BATTLEACTOR: showcase cycle for slot %d '%s' at %.1f s per CGS, in initAnime's order (missing "
        "sheets are skipped)\n",
        slot, a->name.c_str(), _cycleHold);
    if (!advanceCycle())
    {
        _cycling = false;
        printf("BATTLEACTOR: showcase cycle for slot %d found no sheet to play\n", slot);
    }
    fflush(stdout);
}

bool BattleActors::advanceCycle()
{
    Actor* a = actor(_cycleSlot);
    if (a == nullptr || a->anime == nullptr)
        return false;
    const int n = (int)(sizeof(kBattleCgs) / sizeof(kBattleCgs[0]));
    for (int i = _cycleIndex + 1; i < n; ++i)
    {
        if (!playCgs(_cycleSlot, kBattleCgs[i].cgs))
            continue;
        _cycleIndex = i;
        return true;
    }
    return false;
}

bool BattleActors::vibeTarget(int index, bool enemy)
{
    Actor* t = actor(index, enemy);  // the party side is addressable now too
    if (t == nullptr || t->anime == nullptr)
        return false;

    // The client's draws (`CommonUtils::getRandom(4, 8)`, `judgePercent(50.0f)`) are unobservable
    // randomness; only the distribution is data -- the same fixed-seed rule as the effect layer's jitter.
    static std::mt19937 rng(0x51BE5EEDu);
    std::uniform_int_distribution<int> ampDraw(4, 8);  // amp/2 .. amp, the caller's (8.0f, 8.0f)
    std::uniform_int_distribution<int> coin(0, 1);

    const ax::Vec2 home = t->home;                  // the client's +0x324/+0x328 (the logic position)
    const ax::Vec2 at   = t->anime->getPosition();  // EdgeAnime::getAnimeX/Y
    const auto drawSign = [&coin](int previous) {
        int s = coin(rng) ? 1 : -1;
        return s == previous ? -s : s;  // the client's flip guard against repeating a sign
    };

    ax::Vector<ax::FiniteTimeAction*> legs;  // Sequence::create(vector) -- the client's own container
    int lastX = 0, lastY = 0;
    for (int i = 0; i < 4; ++i)
    {
        int dx       = ampDraw(rng);
        int dy       = ampDraw(rng);
        const int sx = lastX = drawSign(lastX);
        const int sy = lastY = drawSign(lastY);
        // The anti-drift guard is the PROJECTED landing, not the current offset: `|home - anime + signed_delta| > 12`,
        // TRUNCATED to int (`fcvtzs`; 0x1bd1c84..0x1bd1cb8). Inert while the target is at home.
        const float projectedX = (home.x - at.x) + (float)(sx * dx);
        const float projectedY = (home.y - at.y) + (float)(sy * dy);
        if (std::abs(static_cast<int>(projectedX)) > 12)
            dx = 0;
        if (std::abs(static_cast<int>(projectedY)) > 12)
            dy = 0;
        ax::Vector<ax::FiniteTimeAction*> spawn;
        spawn.pushBack(ax::MoveBy::create(kVibeLeg, ax::Vec2((float)(sx * dx), 0.0f)));
        spawn.pushBack(ax::MoveBy::create(kVibeLeg, ax::Vec2(0.0f, (float)(sy * dy))));
        legs.pushBack(ax::Spawn::create(spawn));
    }
    // The return leg moves by home minus the build-time position, then `Place` SNAPS to home -- the client's
    // `Place::create(Director::convertToGL(home))`; neither side undoes the jitter, and the canvas is that space.
    ax::Vector<ax::FiniteTimeAction*> back;
    back.pushBack(ax::MoveBy::create(kVibeLeg, ax::Vec2(home.x - at.x, 0.0f)));
    back.pushBack(ax::MoveBy::create(kVibeLeg, ax::Vec2(0.0f, home.y - at.y)));
    legs.pushBack(ax::Spawn::create(back));
    legs.pushBack(ax::Place::create(home));
    t->anime->runAction(ax::Sequence::create(legs));
    printf(
        "BATTLEACTOR: target %d '%s' -- VIBE (setVibe 0x1bd1b0c): 4 jitter legs of %.2f s, 4..8 px/axis, "
        "return to (%.0f,%.0f); the sprite only, the logical position is untouched\n",
        index, t->name.c_str(), kVibeLeg, home.x, home.y);
    fflush(stdout);
    return true;
}

bool BattleActors::targetRect(int index, bool enemy, ax::Rect& out) const
{
    // An enemy actor stores `-index`, a player actor its party slot -- the side picks the number space.
    for (const Actor& a : _actors)
        if (a.isTarget == enemy && a.slot == (enemy ? -index : index))
        {
            out = effectRect(a);
            return true;
        }
    printf("BATTLEACTOR: target %d is not registered -- no display rect (the caller skips the number)\n", index);
    return false;
}

void BattleActors::setActionPhases(bool casterIsEnemy, int casterSlot, int phases)
{
    // `actor()` is keyed by the POSITIVE index on both sides (an enemy actor stores `-index` internally), and it is
    // called from the action-start callback, whose caster slot arrives in the callback's convention: normalise.
    const int key = casterSlot < 0 ? -casterSlot : casterSlot;
    Actor* a      = actor(key, casterIsEnemy);
    if (a == nullptr)
        return;
    a->actionPhases = phases < 1 ? 1 : phases;
    // Note: do NOT reset `phasesPlayed` here -- the callback fires ONCE PER PHASE, so a reset restarts the count
    // every replay and the action loops phase 2 forever. The action START resets it, where a new action begins.
}

void BattleActors::fireActionStart(Actor& a, int cgsId)
{
    if (!onActionStart)
        return;
    // BOTH rects: the invocation record's placement code decides which one the effect anchors to (the
    // client's `playBattleEffect` case 1 = the target, cases 3/7 = the caster).
    const ax::Rect casterRect = effectRect(a);
    Actor* target             = actor(a.targetSlot, /*enemy=*/!a.isTarget);  // the slot LATCHED at issue
    const ax::Rect targetRect = target != nullptr ? effectRect(*target) : casterRect;
    // The target's slot in the callback is always a POSITIVE index, and so is the caster's: an enemy actor stores
    // `-index` (`addTarget`), a player actor its party slot; the side flag disambiguates the two number spaces.
    onActionStart(a.isTarget, a.isTarget ? -a.slot : a.slot, a.skillId, a.issuedCmd, cgsId, a.phasesPlayed,
                  a.targetIsEnemy, target != nullptr ? (target->isTarget ? -target->slot : target->slot) : 0,
                  casterRect, targetRect);
}

ax::Rect BattleActors::effectRect(const Actor& a) const
{
    // `resetTouchRect` 0x1c24874 builds [defY-H, defY] in y-DOWN, so the rect's bottom edge is defY == the node
    // (y-up: `pos.y`); the drawn art stops above it, a margin inside the rect. `drawnBounds()` gives x/width.
    const ax::Rect d = a.anime->drawnBounds();
    const ax::Vec2 p = a.anime->getPosition();
    return ax::Rect(p.x + d.origin.x, p.y, d.size.x, d.size.y);
}
