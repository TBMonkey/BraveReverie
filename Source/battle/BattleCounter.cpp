// BattleCounter.cpp -- the counter queue's two writers: the per-passive factory and the decision slice that
// `BattleUnit::setDamage` 0x1bab990 runs once per landed hit (0x1bac520-0x1bac93c). The readers and the drains are
// `unitTick`'s; the layout is in BattleCounter.h.
//
// The slice reads the ACT unit's flags and the TARGET's passive list, and the queue it pushes onto is the TARGET's
// `+0x1088`: the unit that was hit counters the one that hit it. The roles are the function's own -- 0x1babacc prints
// x1 as ' act_unit=', 0x1babb38 x2 as ' target_unit=', and `calcDamageResist` is called at 0x1bac078 with x1 = act,
// x2 = target.

#include "BattleCounter.h"

#include "BattleBuffs.h"
#include "core/Log.h"  // the `battle.counter` queue edge (logx::emit)
#include "BattlePassives.h"
#include "BattleRandom.h"
#include "BattleState.h"
#include "BattleTurn.h"
#include "BattleUnitTick.h"
#include "DamageCalc.h"

#include <utility>
#include <vector>

namespace battleCounter
{
namespace
{

// vtable slot 345 (`ldr x8,[x25,#0xac8]` 0x1bac728). The base 0x1bf30b0 is `mov w0,#1`; `PlayerUnit`'s override
// 0x1c37054 adds a BattleManager chain (`+0x3c0` -> `MissionBattleManager::isEnableAttack` 0x1afbe1c), unported.
bool isEnableAttack(const BattleUnitState&)
{
    unitTick::reportUnported("BattleUnit::isEnableAttack", "0x1c37054");
    return true;  // 0x1bf30b0
}

// 0x1b61054 is `ldrb w0,[x0,#0xaa0]`; its only writers are the ctor's clear (0x1b8d5a0) and
// `checkPartingShotAbility` 0x1bd34bc, unported -- so every host unit holds the constructor's 0.
bool partingShotArmed(const BattleUnitState&)
{
    unitTick::reportUnported("BattleUnit::checkPartingShotAbility", "0x1bd34bc");
    return false;  // 0x1b8d5a0
}

// The factory's arms, off its jump table (0x2f4294c, index `getProcID() - 0xc`). Slot numbers are the entry's own
// vtable offsets: 0x38 coefficient, 0x58 per, 0x68 act type, 0x78 skill id, 0xa8 max act count.
void fillFromPassive(CounterAttackData& e, const BattlePassiveParam& p)
{
    switch (p.procId)
    {
    case 0x0c:  // 12 counter -- 0x1bcf744, the same body as 41
    case 0x29:  // 41 magic counter
        e.per         = p.param(0);
        e.coefficient = p.param(1);  // 0x1bcf76c
        e.actType     = 1;           // 0x1bcf788
        e.maxActCnt   = p.param(2);  // via the tail at 0x1bcf854
        break;
    case 0x27:  // 39 -- 0x1bcf794, the same body as 40
    case 0x28:  // 40
        e.per       = p.param(0);
        e.actType   = 4;           // 0x1bcf7b8
        e.skillId   = p.param(1);  // 0x1bcf7dc
        e.maxActCnt = p.param(2);
        break;
    case 0x31:  // 49 physical counter ability -- 0x1bcf7f0, the same body as 50
    case 0x32:  // 50 magic counter ability
        e.per       = p.param(0);
        e.actType   = p.param(1);  // 0x1bcf828
        e.skillId   = p.param(2);  // 0x1bcf848
        e.maxActCnt = p.param(3);
        break;
    default:
        // 0x1bcf870 returns the fresh entry with the ctor's zeroes (0x1bcf6f4-0x1bcf70c) -- never null.
        break;
    }
}

// `+0xfe0`, the per-key cap filter read at 0x1bac7f8-0x1bac844 (a `std::map<int,int>`; key compares 0x1bac820-830,
// value 0x1bac844). The host carries no map, and its only writer is `incCounterActCnt` 0x1bcfd24, a stand-in.
int counterCap(const BattleUnitState&)
{
    unitTick::reportUnported("BattleUnit::incCounterActCnt (the +0xfe0 counter cap map)", "0x1bcfd24");
    return 0;  // 0x1bac834 `mov w8, wzr` -- the client's own empty-map answer
}

}  // namespace

CounterAttackData entryFromPassive(const BattlePassiveParam& p)
{
    CounterAttackData e;
    fillFromPassive(e, p);
    return e;
}

void noteDamageLanded(BattleState& state,
                      BattleUnitState& actUnit,
                      BattleUnitState& targetUnit,
                      long long damage,
                      DamageCategory category,
                      bool isReserve)
{
    // 0x1bac520-0x1bac530: `[sp+0x98]` (the DamageParam) `->` slot 22 `getDamage()`, and `cbz` skips the whole pass
    // when the hit carries no value. 0x1bac54c is the sixth argument, the trace's `is_reserve`.
    if (damage == 0 || isReserve)
        return;
    // 0x1bac554 `cbnz w20` on `ldrb w20,[x0,#0xe80]`: a unit already holding the counter latch cannot be countered.
    if (actUnit.armFlagE80 != 0)
        return;
    // 0x1bac558 `cmp #9` on the category; 0x1bac564 `eor w8,w0,#1 ; tbz`, so the block runs only when
    // `getPartingShotAbility()` is FALSE.
    if (static_cast<int>(category) == 9 || partingShotArmed(actUnit))
        return;

    // 0x1bac584/0x1bac5e8 pick the passive family by the ACT unit's damage kind; both callees are unported, so the
    // record's own `type` (1 physical / 2 magic, the caller's `category`) stands in -- any other kind adds none.
    unitTick::reportUnported("BattleUnit::isActDmgPhysics", "0x1bce9f0");
    unitTick::reportUnported("BattleUnit::isActDmgMagic", "0x1bc91fc");
    std::vector<CounterAttackData> candidates;
    if (category == DamageCategory::Physical)
    {
        for (int proc : {0x0c, 0x27, 0x31})  // 0x1bac598, 0x1bac5b4, 0x1bac5d0
            for (const BattlePassiveParam* p : targetUnit.passives.getList(proc))
                candidates.push_back(entryFromPassive(*p));
    }
    else if (category == DamageCategory::Magic)
    {
        for (int proc : {0x29, 0x28, 0x32})  // 0x1bac600, 0x1bac61c, 0x1bac638
            for (const BattlePassiveParam* p : targetUnit.passives.getList(proc))
                candidates.push_back(entryFromPassive(*p));
    }
    // 0x1bac6a0 `getCounterAttackListFromBuff(act, target)` -- 744 bytes at 0x1bcf8a4 with its own buff walk, so a
    // named gap: no buff-granted counter reaches the queue.
    unitTick::reportUnported("BattleUnit::getCounterAttackListFromBuff", "0x1bcf8a4");
    // A refusal is silent by default, and silence cannot be told from a hit that never arrived: this records what
    // the pass had to work with (`entry_queue` = candidate count), so "no passive" reads differently from "dice".
    logx::emit(logx::Cat::Battle, logx::Level::Info, "battle.counter", "COUNTER: decide",
               {{"phase", "decide"},
                {"why", "damage-landed"},
                {"side", targetUnit.enemy ? "enemy" : "player"},
                {"slot", std::to_string(targetUnit.slot)},
                {"state", std::to_string(targetUnit.state)},
                {"queue", std::to_string(candidates.size())},
                {"entry_queue", std::to_string(candidates.size())},
                {"flag", actUnit.armFlagE80 ? "1" : "0"},
                {"skill", std::to_string(static_cast<int>(category))},
                {"act", std::to_string(damage)}});

    // 0x1bac6b4's array: the units that have taken an entry in THIS pass.
    std::vector<std::pair<bool, int>> queued;
    for (CounterAttackData entry : candidates)
    {
        // 0x1bac708-0x1bac720: `entry->getCounterUnit()` (slot 2, `+0x28`), the TARGET standing in when it is null
        // -- and for a factory entry it always is, since the factory never writes `+0x28`.
        BattleUnitState& owner = targetUnit;
        // 0x1bac724-0x1bac778: slot 345 `isEnableAttack`, `canBeDamaged`, `canBeMoved`, `skillJump->isEnable()` on
        // `+0x4f8` (the host's `skillJump`), then the bytes `+0xf38`, `+0x576`, `+0x57e`, `+0x955` (`getEscapeFinishFlg`).
        const BattleUnitBuffList& buffs = state.buffs(owner.enemy, owner.slot);
        if (!isEnableAttack(owner) || !BattleTurn::unitCanBeDamaged(owner, buffs) ||
            !BattleTurn::unitCanBeMoved(owner, buffs) || owner.skillJump || owner.targetSelect ||
            owner.rawByte0x576 != 0 || owner.rawByte0x57e != 0 || owner.escapeFinishFlg != 0)
        {
            logx::emit(logx::Cat::Battle, logx::Level::Info, "battle.counter", "COUNTER: refuse",
                       {{"phase", "refuse"},
                        {"why", "unit-gate"},
                        {"side", owner.enemy ? "enemy" : "player"},
                        {"slot", std::to_string(owner.slot)},
                        {"state", std::to_string(owner.state)},
                        {"queue", std::to_string(candidates.size())},
                        {"entry_queue", std::to_string(candidates.size())},
                        {"flag", owner.armFlagE80 ? "1" : "0"},
                        {"skill", std::to_string(entry.skillId)},
                        {"act", std::to_string(entry.actType)}});
            continue;
        }
        // 0x1bac77c `containsObject(x22, x25)`: one entry per countering unit per pass.
        bool seen = false;
        for (const auto& q : queued)
            seen = seen || (q.first == owner.enemy && q.second == owner.slot);
        if (seen)
            continue;
        // 0x1bac78c-0x1bac84c: only an entry that NAMES a cap is filtered by it. `getMaxActCnt()` (slot 20) below 1
        // goes straight to the chance test, which is the common case -- 12/41 read it from `param(2)`.
        if (entry.maxActCnt >= 1)
        {
            const int key = entry.partyCounterFlg ? -2 : (entry.skillId != 0 ? entry.skillId : -1);  // 0x1bac7b0
            (void)key;
            if (counterCap(owner) >= entry.maxActCnt)  // 0x1bac828-0x1bac84c
                continue;
        }
        // 0x1bac850 `getPer()`; 0x1bac864 `getTotalParam(0x14, 0, 0x64)` on the owner's `+0x5f0`; 0x1bac88c
        // `calcPercent(per, bonus)`; 0x1bac8b8 `[x25+0xe58]` -> the owner's own generator, one draw over [1, 100].
        const int per = entry.per;
        const double pc =
            calcPercent(static_cast<double>(per), static_cast<float>(owner.passives.totalParam(0x14, 0, 100)));
        const int roll = battleRandom::draw(owner, 1, 100);
        // 0x1bac890-0x1bac8e8: `per + calcPercent(per, bonus)`, truncated to an int, ZERO when the two units share a
        // type (`ccmp`'s `ne`) or are the same unit. The host's `enemy` is the client's `getType()` as read here.
        const bool sameType = owner.enemy == actUnit.enemy;
        const bool sameUnit = sameType && owner.slot == actUnit.slot;
        const float chance =
            (sameType || sameUnit) ? 0.0f : static_cast<float>(static_cast<int>(pc + static_cast<double>(per)));
        if (chance < static_cast<float>(roll))  // 0x1bac8ec `fcmp; b.lt` -- the roll must not exceed the chance
            continue;
        if (chance < static_cast<float>(roll))  // 0x1bac8ec `fcmp; b.lt` -- the roll must not exceed the chance
        {
            logx::emit(logx::Cat::Battle, logx::Level::Info, "battle.counter", "COUNTER: refuse",
                       {{"phase", "refuse"},
                        {"why", "chance-below-roll"},
                        {"side", owner.enemy ? "enemy" : "player"},
                        {"slot", std::to_string(owner.slot)},
                        {"state", std::to_string(owner.state)},
                        {"queue", std::to_string(static_cast<int>(chance))},
                        {"entry_queue", std::to_string(roll)},
                        {"flag", owner.armFlagE80 ? "1" : "0"},
                        {"skill", std::to_string(entry.skillId)},
                        {"act", std::to_string(entry.actType)}});
            continue;
        }
        // 0x1bac8f4-0x1bac93c: `setTargetUnit(act)`, the push onto the owner's `+0x1088`, `changeState(0x13, false)`,
        // `incCounterActCnt(entry)`, then the owner joins the pass's array (0x1bac930).
        appendPendingCounter(owner, actUnit, entry, state);
        queued.emplace_back(owner.enemy, owner.slot);
    }
}

void appendPendingCounter(BattleUnitState& counterUnit,
                          BattleUnitState& targetUnit,
                          CounterAttackData entry,
                          BattleState& state)
{
    // 0x1bac8f4-0x1bac904: `ldr x8,[x19] ; ldr x8,[x8,#0x28] ; blr` -- vtable slot 5 (`+0x30`) `setTargetUnit`
    // (0x1c16d90 `str x1,[x0,#0x30]`) with the call's FIRST BattleUnit*, the act unit; `+0x28` stays null.
    entry.targetEnemy = targetUnit.enemy;
    entry.targetSlot  = targetUnit.slot;
    // 0x1bac720 `csel x25,x8,x0,eq`: the countering unit is the entry's own `+0x28` when it has one, else the
    // call's second BattleUnit*; the caller has already made that choice, so recording it is a copy, not a rule.
    entry.counterEnemy = counterUnit.enemy;
    entry.counterSlot  = counterUnit.slot;
    // 0x1bac908-0x1bac910: `ldr x0,[x25,#0x1088] ; addObject(x19)` -- the entry joins the COUNTERING unit's queue.
    counterUnit.pendingCounters.push_back(entry);
    // 0x1bac914-0x1bac920: `mov w1,#0x13 ; mov w2,wzr ; bl changeState` -- the unit parks in 0x13, whose exit is
    // 0x1bb1350-0x1bb135c (`changeState(0x14)`) and the 0x14 `update`'s tail tests for.
    unitTick::changeState(counterUnit, state, 0x13, false);
    // 0x1bac924-0x1bac92c: `bl incCounterActCnt` -- the `+0xfe0` map that caps a repeated counter by (party flag ?
    // -2 : skillId ?: -1) against `maxActCnt`. The host carries no such map (`counterCap` says the same of it).
    unitTick::reportUnported("BattleUnit::incCounterActCnt", "0x1bcfd24");
}

}  // namespace battleCounter
