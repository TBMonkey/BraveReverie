// BattleUnitTick.cpp -- the bodies the header declares, each line paired with the instruction it came from. The
// three input bodies are the disassembly of 0x1bbf640 / 0x1b63510 / 0x1bbf7ac, read whole (the cached decompile of
// 0x1bbf7ac overran into a neighbour). The loop bodies 0x1bb16a0 and 0x1bb1fac are DISASSEMBLY too: both cached
// bodies carry `C MAY OVERRUN` and render changeState's tail. 0x1bb2274 and 0x1bbae60 decompiled clean and were
// read as C, each checked line for line against its disassembly. 0x1bb1a20 is a fifth DISASSEMBLY body: its cached
// C carries no overrun warning yet renders 536 lines for 355 instructions, its tail being another class's code.

#include "BattleUnitTick.h"

#include "BattleTurn.h"  // unitCanBeDamaged / unitCanBeMoved -- loopWait's two blocked terms, as BattleAi.cpp does

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "BattleUnitSkill.h"  // the instance the counter's raise builds: ctor, `setSkillParams`, `setMagicType`
#include "BattleContent.h"  // `::monsterSkillRow`: the fixture's `F_MONSTER_SKILL_MST` slice (act type 4's dictionary)
#include "BattleRandom.h"   // the unit's own generator -- `getRandom` 0x1bb78f4 -> `FUN_1f44618`
#include "ClientData.h"     // splitOn, `parseSkillEffectRecord` -- one row record for all three dictionaries
#include "HostData.h"       // `magicEffectRow` / `abilityEffectRow`: the MST tables' own by-id readers
#include "core/Log.h"       // `battle.unported`, declared at tools/log_events.tsv

namespace unitTick
{
namespace
{

TargetListFn g_targetList;  // the body of vtable slot 445 (`+0xde8`)
EscapeFn g_escape;          // `isEscape()` 0x1b6d750, which has no slot

/** `isEscape()` 0x1b6d750 as the host can source it, reached at 0x1bbf7cc. */
bool unitIsEscape(const BattleUnitState& u)
{
    if (g_escape != nullptr)
        return g_escape(u);
    return reportUnported("BattleUnit::isEscape", "0x1b6d750");
}

/** `EdgeAnime::getActiveCgsID()` 0x1ee7bbc: no CGS is ever active here, so `loopIdle`'s `!= 7` test holds. */
int activeCgsId(const BattleUnitState&)
{
    reportUnported("EdgeAnime::getActiveCgsID", "0x1ee7bbc");
    return 0;
}

/** `loopIdle`'s anime and death calls, one set per arm: 0x1bbf538/548/5e0 (player), 0x1bbf598/5a8/614. */
void changeAnime(BattleUnitState&, int /*id*/)
{
    reportUnported("BattleUnit::changeAnime", "0x1bba3ec");
}

void reserveAnime(BattleUnitState&, int /*id*/, int /*wait*/)
{
    reportUnported("BattleUnit::reserveAnime", "0x1bba470");
}

/** `+0xe38` (`reserveCmd`) plus one, then the client's own unsigned compare and mask (0x1bbf5b4 / 0x1bbf5e8). */
void checkDyingOnReserveCmd(BattleUnitState& u)
{
    const std::uint32_t n = static_cast<std::uint32_t>(u.reserveCmd) + 1u;
    if (n <= 6u && ((1u << (n & 0x1fu)) & 0x47u) != 0u)
        checkDying(u, false);
}

/** `CommonUtils::getPercentEff(float, float)` 0x1e2dbb8: `b / (a / 100)`, `b == 0` -> 0 and `a == b` -> 100.
 *  DamageCalc.cpp holds the same read in an anonymous namespace, so this module carries its own. */
float percentEff(float a, float b)
{
    if (b == 0.0f || a == b)
        return b == 0.0f ? 0.0f : 100.0f;
    return b / (a / 100.0f);
}

/** `EdgeAnime::existCgs(int)` 0x1ee77d8 on `+0x2f8`. No CGS sheet is loaded here, and the dying/dead pair is
 *  absent from this pack (`battle_ui.md` §the death animation), so id 6 answers false. */
bool cgsExists(const BattleUnitState&, int /*id*/)
{
    reportUnported("EdgeAnime::existCgs", "0x1ee77d8");
    return false;
}

/** `BattleUnit::changeDeadAnime(bool)` 0x1b8f59c -- the CGS 6 then 7 pair the dying path falls back to. */
void changeDeadAnime(BattleUnitState&, bool /*flag*/)
{
    reportUnported("BattleUnit::changeDeadAnime", "0x1b8f59c");
}

/** `BattleUnitSkillJump::isRecentComeBack()` 0x1b61748 on `+0x4f8`; the jump list is never filled here. */
bool isRecentComeBack(const BattleUnitState&)
{
    reportUnported("BattleUnitSkillJump::isRecentComeBack", "0x1b61748");
    return false;
}

/** vtable slot 442 (`+0xdd0`) = `BattleUnit::checkAction()` 0x1bbf668 -- what a spent WAIT dispatches into. */
void checkAction(BattleUnitState&)
{
    reportUnported("BattleUnit::checkAction", "0x1bbf668");
}

/** `BattleUnitSkill::getSkillID()` 0x1b6f368 = `ldr w0,[x0,#0x24]`, on the skill `+0x358` points at. The host keeps
 *  that as an INDEX into `skillInstances`, and no path but the counter's raise fills one, so -1 reads 0 here. */
long long skillIdOf(const BattleUnitState& u)
{
    if (u.liveSkill < 0 || static_cast<std::size_t>(u.liveSkill) >= u.skillInstances.size())
        return 0;
    return u.skillInstances[static_cast<std::size_t>(u.liveSkill)].skillId;
}

/** vtable slot 400 (`+0xc80`) = `BattleUnit::containLimitBurstCutinMovie(int)` 0x1bf4fec; no movie is loaded. */
bool containLimitBurstCutinMovie(const BattleUnitState&, int /*skillId*/)
{
    reportUnported("BattleUnit::containLimitBurstCutinMovie", "0x1bf4fec");
    return false;
}

/** `BattleUnit::loopBackAction()` 0x1bc4ce0 -- waits for the sprite to stop. With no sprite the return IS finished,
 *  so it answers true and the body below runs; that is an assumption, not a measurement. */
bool loopBackAction(BattleUnitState&)
{
    reportUnported("BattleUnit::loopBackAction", "0x1bc4ce0");
    return true;
}

/** vtable slot 187 (`+0x5d8`) = `BattleUnit::resetTouchRectWithActivePosition()` 0x1bd6db4; no touch rect here. */
void resetTouchRect(BattleUnitState&)
{
    reportUnported("BattleUnit::resetTouchRectWithActivePosition", "0x1bd6db4");
}

/** 0x1bb2004-0x1bb20cc, the one-shot back-hit: two `getEffectDispRect` reads and `calcPercent` feed
 *  `setDamageDec` and `playEffectWithGroupID`. Its rect has no host source, so the block stands in whole. */
void backHit(BattleUnitState&)
{
    reportUnported("BattleUnit::getEffectDispRect", "0x1bed9c8");
    reportUnported("CommonUtils::calcPercent", "0x1e2db8c");
    reportUnported("DamageList::setDamageDec", "0x1b2ebec");
    reportUnported("GameUtils::playEffectWithGroupID", "0x19f3944");
}

/** 0x1bb20d0-0x1bb20f4: `getReleaseBraveShiftFlg` (vcall 0x1650) then `BattleUnitNvxEffectList::setIsEnable`. */
void disableNvxEffect(BattleUnitState&)
{
    reportUnported("BattleUnit::getReleaseBraveShiftFlg", "0x1b61120");
    reportUnported("BattleUnitNvxEffectList::setIsEnable", "0x1b14304");
}

/** 0x1bb2288-0x1bb22d4: `+0xe50`'s position is copied to `+0x314`/`+0x318`, handed to `EdgeAnime::setPosition`,
 *  then the sprite's running actions are tested. The host owns neither object, so nothing here is busy. */
bool escapeSpriteBusy(BattleUnitState&)
{
    reportUnported("GameSprite::getPositionX", "0x1f20c0c");
    reportUnported("GameSprite::getPositionY", "0x1f20c84");
    reportUnported("EdgeAnime::setPosition", "0x1ee8534");
    reportUnported("Node::getNumberOfRunningActions", "0x2a76164");
    return false;
}

/** `EdgeAnime::isRunnningActions()` 0x1ee9140 on `+0x2f8` (0x1bb22d8-0x1bb22e0); no anime object exists here. */
bool escapeAnimeBusy(const BattleUnitState&)
{
    reportUnported("EdgeAnime::isRunnningActions", "0x1ee9140");
    return false;
}

/** vtable slot 297 (`+0x948`) = `updateHpGage(bool)` -- 0x1b66884 monster, 0x1c33460 player, 0x1b5ef20 rival. */
void updateHpGage(BattleUnitState&, bool /*value*/)
{
    reportUnported("MonsterUnit::updateHpGage", "0x1b66884");
}

/** `BattleManager::isRaid()` 0x1b0f770, vcall 0x768 on `+0x3c0`; the host has no raid row. */
bool isRaid()
{
    reportUnported("BattleManager::isRaid", "0x1b0f770");
    return false;
}

/** `BattleManager::getRaidBossEscapeFlg()` 0x1aef0a4, vcall 0x8f0 on `+0x3c0`. */
bool raidBossEscapeFlg()
{
    reportUnported("BattleManager::getRaidBossEscapeFlg", "0x1aef0a4");
    return false;
}

/** vtable slot 193 (`+0x608`) = `BattleUnit::getLinkedBeastMnd(bool)` 0x1bd6de0, the raid tail's target. */
void getLinkedBeastMnd(const BattleUnitState&, bool /*value*/)
{
    reportUnported("BattleUnit::getLinkedBeastMnd", "0x1bd6de0");
}

/** `BattleUnit::changeMoveBeforeAnime()` 0x1bba80c -- every arm of it needs `EdgeAnime::existCgs` on `+0x2f8`. */
bool changeMoveBeforeAnime(BattleUnitState&)
{
    reportUnported("BattleUnit::changeMoveBeforeAnime", "0x1bba80c");
    return false;  // 0x1bba890 `mov w0,wzr`: no sheet is loaded here, so no arm of 0x1bba80c can answer 1
}

/** `EdgeAnime::isEnd()` 0x1ee8920 = `ldrb w0,[x0,#0x358]` on the `+0x2f8` anime object, which the host owns. */
bool edgeAnimeIsEnd(const BattleUnitState&)
{
    reportUnported("EdgeAnime::isEnd", "0x1ee8920");
    return true;  // unreachable while the stand-in above answers false: nothing is playing, so nothing waits
}

/** `BattleManager::getRestartFlg()` 0x1aeefbc = `ldrb w0,[x0,#0x424]`, on `+0x3c0`; the host has no restart row. */
bool battleRestartFlg()
{
    reportUnported("BattleManager::getRestartFlg", "0x1aeefbc");
    return false;
}

/** The armed byte `+0x4d` behind the active param `+0xa50`, read at 0x1ba9f40 and 0x1bb4a54; the host models the
 *  POINTER only (`battleStartActive`). */
bool activeParamArmed()
{
    reportUnported("BattleUnit +0xa50 -> +0x4d armed byte", "0x1ba9f40");
    return true;  // armed, so the read can never be what withholds the idle entry
}

/** The three frames states 4, 6 and 0xb dispatch into, each the arm's only instruction but the tail `b` at 0x1bb0f70,
 *  0x1bb0f90 and 0x1bb0f9c. None is carried, so each reports and the arm ends where the client's does. */
void loopMoveBeforeDef(BattleUnitState&)
{
    reportUnported("BattleUnit::loopMoveBeforeDef", "0x1bb1808");
}

void loopMove(BattleUnitState&)
{
    reportUnported("BattleUnit::loopMove", "0x1bb1984");
}

void loopEnd(BattleUnitState&)
{
    reportUnported("BattleUnit::loopEnd", "0x1bb217c");
}

/** `BattleUnit::loopLimitBurstCutinWait()` 0x1bb2fd0, the one call the state-0x25 arm makes at 0x1bb0fc8. */
void loopLimitBurstCutinWait(BattleUnitState&)
{
    reportUnported("BattleUnit::loopLimitBurstCutinWait", "0x1bb2fd0");
}

/** `BattleUnit::procSkill(bool)` 0x1bb33ac, called with false at 0x1bb1310 -- the action queue's own pump. */
void procSkill(BattleUnitState&)
{
    reportUnported("BattleUnit::procSkill", "0x1bb33ac");
}

/** `DamageList::getCount()` 0x1b2e878 at 0x1bb1348, on the singleton 0x1bb1344 takes; this module holds no handle on
 *  one (BattleEffects.h's `pendingHitCount()` is the analogue), so a reported 0 lets the 0x13 exit through. */
int damageListCount()
{
    reportUnported("DamageList::shared", "0x1b2e4b4");
    reportUnported("DamageList::getCount", "0x1b2e878");
    return 0;
}

/** `BattleUnit::getEscapeReadyFlg()` 0x1b60a9c reads `+0x954`, which only vtable slot 593 raises -- the escape flow,
 *  unported -- so the constructor's clear (0x1b8c5b8) is what a host unit holds. Read first at 0x1bc5b6c. */
bool escapeReadyFlg(const BattleUnitState&)
{
    reportUnported("BattleUnit::getEscapeReadyFlg", "0x1b60a9c");
    return false;
}

/** The `+0x10d8` list's count, read at 0x1bc5bd4: non-empty keeps the action running. No host field holds it, so the
 *  client's own absent-list answer stands. */
bool endActionListBusy(const BattleUnitState&)
{
    reportUnported("BattleUnit +0x10d8 (isEndAction's list)", "0x1bc5bd4");
    return false;
}

/** `DamageList::isActionUnit` 0x1b2edbc on `shared()` 0x1b2e4b4, 0x1bc5bfc-0x1bc5c04. The client DISCARDS the answer
 *  (the tail `b 0x1bc5b90` returns 0 either way), and the host holds no per-unit damage list. */
void damageListActionUnit(const BattleUnitState&)
{
    reportUnported("DamageList::shared", "0x1b2e4b4");
    reportUnported("DamageList::isActionUnit", "0x1b2edbc");
}

/** The host's stand-in for a stored `BattleUnit*`: the unit a `(side, slot)` pair names, null when no vector holds it. */
const BattleUnitState* unitAt(const BattleState& state, bool enemy, int slot)
{
    const std::vector<BattleUnitState>& party = enemy ? state.enemies() : state.party();
    for (const BattleUnitState& v : party)
        if (v.slot == slot)
            return &v;
    return nullptr;
}

/** 0x1bb4b18-0x1bb4b40: `removeAllObjects` on each countered unit's own `+0xf90` array, which the host does not carry. */
void counterTargetDrain(const std::pair<bool, int>&)
{
    reportUnported("BattleUnit +0xf90 (a countered target's own array)", "0x1bb4b28");
}

/** `MagicMstList::shared()` 0x1cd6d80, then `objectForKey(getSkillId())` 0x1bb4ba4-0x1bb4bc4 on the entry's `+0x48`.
 *  The host reads that dictionary as `magicEffectRow` (`F_MAGIC_MST`, key `QV1HE7Wq`), which is the same record type. */
SkillEffectRow counterMagicRow(int skillId)
{
    return magicEffectRow(skillId);
}

/** `AbilityMstList::shared()` 0x1cdea7c, then the same keyed lookup 0x1bb4c10-0x1bb4c50 -- `F_ABILITY_MST` (key
 *  `Ga5V42LZ`), what `abilityEffectRow` reads. A miss keeps `found` false: the client's null `x22`. */
SkillEffectRow counterAbilityRow(int skillId)
{
    return abilityEffectRow(skillId);
}

/** `MonsterSkillMstList::shared()` 0x1cdd6f8, then the same keyed lookup 0x1bb4c58-0x1bb4c94. The host's slice of that
 *  table is the fixture's `MonsterSkillRow`, which carries the same five skill-base strings, so it is one record. */
SkillEffectRow counterMonsterSkillRow(int skillId)
{
    const MonsterSkillRow ms = ::monsterSkillRow(skillId);
    if (!ms.found)
        return {};
    // The process column goes in VERBATIM: `15@95` is two phases and `processType` alone is the first one.
    return parseSkillEffectRecord(ms.id, ms.nameJp, ms.effectFrame, ms.damageFrame, ms.targetCode, ms.processTypeRaw,
                                  ms.param, "the battle-content fixture's monster-skill row");
}

/** 0x1bb4ca0-0x1bb4ce8, the row-found half: the `BattleUnitSkill` ctor 0x1b6e2b4 over the row the dictionary
 *  answered, `setSkillParams` 0x1b3e358, the magic type, then the `+0x620` append and the `+0x358` store. */
void buildCounterSkill(BattleUnitState& u, int builtType, const SkillEffectRow& row)
{
    const char* table = builtType == 2 ? "F_MAGIC_MST" : (builtType == 3 ? "F_ABILITY_MST" : "the fixture");
    printf("COUNTER: unit %d raises skill %d from %s (act type %d): '%s', process `%s`, param `%s`\n", u.slot,
           static_cast<int>(row.id), table, builtType, row.name.c_str(), row.processTypeRaw.c_str(),
           row.paramCsv.c_str());
    // 0x1bb4ca0-0x1bb4cb4: `operator new(0x270)` then the ctor -- one instance, on this unit's heap.
    battleSkill::BattleUnitSkill skill;
    // 0x1bb4cb8-0x1bb4cbc: `setSkillParams(x23, x22, x19)` -- the row the dictionary answered and the unit itself.
    battleSkill::setSkillParams(skill, row, &u);
    // 0x1bb4cc0-0x1bb4cd4: `cbz x21` skips it, and `x21` is the MAGIC row alone -- the chain clears it at 0x1bb4c08
    // whenever the action type is not 2. Then slot +0xb8 `setMagicType`, whose argument is `ldr w1,[x21,#0x1bc]`.
    if (builtType == 2)
    {
        bool haveMagicType  = false;
        const int magicType = battleSkill::magicTypeColumn(row.id, &haveMagicType);
        if (!haveMagicType)
            reportUnported("MagicMst +0x1bc (`6X0fxsdw`)", "0x1bb4cc8");
        skill.setMagicType(magicType);
    }
    // 0x1bb4cd8-0x1bb4ce0: `addObject(+0x620, x23)` -- appended, never replaced; 0x1bb4ce4 stores the new pointer at
    // `+0x358`, which the host keeps as the index just pushed.
    u.skillInstances.push_back(std::move(skill));
    u.liveSkill  = static_cast<int>(u.skillInstances.size()) - 1;
    u.actionType = builtType;  // 0x1bb4ce8 `str w24,[x19,#0x330]`
}

/** vtable slot 276 `getTargetedMovePosition` (monster 0x1b63578, `BattleCharacter` 0x1c2e510), read at 0x1bb1154 and
 *  compared against 1; the host fields no move target, so the client's own zero reads as none. */
int targetedMovePosition(const BattleUnitState&)
{
    reportUnported("BattleUnit::getTargetedMovePosition", "0x1b63578");
    return 0;
}

/** vtable slot 274 `getMyParty` (monster 0x1b63550, player 0x1c32f5c); 0x1bb0ea8-0x1bb0ebc argues `+0xfc4`, 0, 0. */
void getMyParty()
{
    reportUnported("BattleUnit::getMyParty", "0x1b63550");
}

/** vtable slot 244 `BattleManager::resetReserveCmd(int)` 0x1b0a1dc on `+0x3c0`, argued at 0x1bb1164 with `+0x350`. */
void resetReserveCmd(int /*partyPosition*/)
{
    reportUnported("BattleManager::resetReserveCmd", "0x1b0a1dc");
}

/** `[[+0x1088]+0x30]`'s count, `ldr w8,[x8]` at 0x1bb49e8: two dereferences through the array's header, which
 *  `pendingCounters` replaces with its own size. Filled only by `setDamage` 0x1bac910 (BattleCounter.h). */
int pendingCounterCount(const BattleUnitState& u)
{
    return static_cast<int>(u.pendingCounters.size());
}

/** The all-entries drain, `removeAllObjects` at 0x1bb4a80 (a tail branch from 0x1bb4a24 and 0x1bb4a6c). */
void counterListClear(BattleUnitState& u)
{
    u.pendingCounters.clear();
}

/** The ONE-entry drain, `removeObject(this+0x1088, entry, true)` at 0x1bb4d2c-0x1bb4d48. The entry is the queue's
 *  FIRST: 0x1bb4b48-0x1bb4b58 loads `[[+0x1088]+0x30][0]` and that pointer is the one x20 carries to the drain. */
void consumeCounterEntry(BattleUnitState& u)
{
    if (!u.pendingCounters.empty())
        u.pendingCounters.erase(u.pendingCounters.begin());
}

/** The byte `+0xb28` tested first at 0x1bbca48; the host fields it nowhere, and 0 is the client's not-yet-dead. */
bool initDeadReentry(const BattleUnitState&)
{
    reportUnported("BattleUnit +0xb28 (initDead's re-entry guard)", "0x1bbca48");
    return false;
}

/** `MoraleBarManager::checkDeadUnit(BattleUnit*)` 0x1bbca70, on the singleton the 0x1bbca50 guard initialises. */
void moraleBarCheckDeadUnit(const BattleUnitState&)
{
    reportUnported("MoraleBarManager::checkDeadUnit", "0x1bbca70");
}

/** `MissionChallengeLog::addUnitDeadLog(BattleUnit*)` 0x1bbca84. */
void addUnitDeadLog(const BattleUnitState&)
{
    reportUnported("MissionChallengeLog::addUnitDeadLog", "0x1bbca84");
}

}  // namespace

bool reportUnported(const char* fn, const char* vma)
{
    if (logx::once(std::string("unported:") + fn + ":" + vma))
        logx::emit(logx::Cat::Battle, logx::Level::Warn, "battle.unported",
                   "a ported caller reached an unported callee; the stand-in is in BattleUnitTick.h",
                   {logx::Field{"fn", fn}, logx::Field{"vma", vma}});
    return false;
}

void setTargetList(TargetListFn fn)
{
    g_targetList = std::move(fn);
}

void setEscape(EscapeFn fn)
{
    g_escape = std::move(fn);
}

bool hasBuff(const BattleState& state, const BattleUnitState& u, int id)
{
    const BattleUnitBuffList& list = state.buffs(u.enemy, u.slot);  // `+0x600`, keyed (side, slot)
    for (const BattleUnitBuff* b : list.active())
        if (b != nullptr && b->id == id)
            return true;
    return false;
}

void changeState(BattleUnitState& u, BattleState& battle, int state, bool flag)
{
    u.state = state;  // 0x1b8f104 `str w1,[x19,#0x310]` -- the client's entry hooks are not modelled
    (void)flag;       // the client's second argument; both `autoCmdInput` tails pass false
    // The two entry arms the host can source, both keyed on the state just stored (the client re-reads `+0x310`):
    // state 9 arms `+0xe44` at 10 frames (0x1b8f370/0x1b8f374) and state 0xd is `initDead`'s one call site.
    if (u.state == 9)
        u.armFrames0xe44 = 10;  // 0x1b8f370 `mov w9,#0xa` -- a literal, not the incoming state
    if (u.state == 0xd)
        initDead(u, battle);  // 0x1b8f40c `bl BattleUnit::initDead`, its only caller in `.text`
    // Once per (side, slot, state): the side is in the key because a player unit and an enemy can hold the
    // same 1-based slot, and slot alone would let one unit's report silence the other's.
    const std::string slotTxt  = std::to_string(u.slot);
    const std::string stateTxt = std::to_string(state);
    const std::string key =
        std::string("changeState:") + (u.enemy ? "enemy" : "player") + ":" + slotTxt + ":" + stateTxt;
    if (logx::once(key))
        logx::emit(logx::Cat::Battle, logx::Level::Warn, "battle.unported",
                   "BattleUnit::changeState stands in: the state entry hooks are not modelled",
                   {logx::Field{"fn", "BattleUnit::changeState"}, logx::Field{"vma", "0x1b8f0c8"},
                    logx::Field{"slot", slotTxt}, logx::Field{"state", stateTxt}});
}

bool checkCmdInputBase(const BattleUnitState&)
{
    return false;  // 0x1bbf640: `mov w0, wzr; ret` -- the base reads nothing and answers false
}

bool checkCmdInputMonster(BattleUnitState& u, BattleState& state)
{
    // 0x1b63520 calls the base and 0x1b63524 `tbnz w0,#0` skips the vcall when it returns true. The base IS
    // false (0x1bbf640), so the call always happens; the branch is ported, not assumed away.
    if (!checkCmdInputBase(u))
        autoCmdInput(u, state);  // 0x1b63528-0x1b63534: vcall slot 446 (`+0xdf0`) = `autoCmdInput`
    return true;                 // 0x1b6353c: `mov w0,#1` -- both paths answer 1
}

void autoCmdInput(BattleUnitState& u, BattleState& state)
{
    // The guard reads `+0x310` (0x1bbf7b8) and ORs three tests into the body, in the binary's own order.
    if (u.state != 0xe &&    // 0x1bbf7c0/0x1bbf7c4: `cmp w8,#0xe`, `b.eq` -- state 0xe reaches the body
        !unitIsEscape(u) &&  // 0x1bbf7cc/0x1bbf7d0: `bl` -> `isEscape`, `tbnz` -- escaping reaches the body
        u.inputIssued != 0)  // 0x1bbf7d4/0x1bbf7d8: `+0x8c8`, `cbz` -- no input yet reaches the body
        return;              // 0x1bbf7dc-0x1bbf7e4: only the conjunction of the negations returns

    // 0x1bbf7e8-0x1bbf7f8 runs BEFORE the side split: `+0x3a8` is loaded, incremented and stored, and
    // `+0x330` (actionType) is zeroed between those two steps.
    u.actionType = 0;   // 0x1bbf7f0: `str wzr,[x19,#0x330]`
    u.inputCount += 1;  // 0x1bbf7f4/0x1bbf7f8: `add w8,w8,#1`, `str w8,[x19,#0x3a8]`

    // 0x1bbf7fc `cbz` sends `+0x954 == 0` (AI-controlled) to the gate below, so the PLAYER arm is `!u.enemy`.
    if (!u.enemy)
    {
        changeState(u, state, 0xf, false);  // 0x1bbf800 `mov w1,#0xf` -> 0x1bbf804 `b` -> the tail at 0x1bbf858
        return;
    }

    if (hasBuff(state, u, 0x35) || u.hasBadState(6))
    {
        // 0x1bbf808-0x1bbf810 `+0x600` and `exist(0x35)`; 0x1bbf814 `tbnz` jumps here on a hit. Otherwise
        // 0x1bbf818-0x1bbf820 reads `+0x448` and `isBadState(6)`, and 0x1bbf824 `tbz` leaves it for the call.
        std::uint64_t q = 0;  // 0x1bbf828 `ldr x8,[x19,#0x4a0]`; 0x1bbf82c `add x9,x19,#0x4a0`
        std::memcpy(&q, &u.commandBlock[0x00], sizeof(q));
        u.actionType = 0;                                   // 0x1bbf830: written 0 a second time on this arm
        std::memcpy(&u.commandBlock[0x08], &q, sizeof(q));  // 0x1bbf834: `str x8,[x19,#0x4a8]`
        u.commandBlock[0x1a] = 0;                           // 0x1bbf838: `strb wzr,[x9,#0x1a]` -> +0x4ba
        std::uint16_t zero16 = 0;
        std::memcpy(&u.commandBlock[0x18], &zero16, sizeof(zero16));  // 0x1bbf83c: `strh` -> +0x4b8..0x4b9
    }
    else if (g_targetList != nullptr)
    {
        g_targetList(u, state);  // 0x1bbf844-0x1bbf850: vcall slot 445 (`+0xde8`) = `setAiTargetList`
    }
    else
    {
        // Slot 445 is installed by the host; with nothing there the client's call is skipped, which is a
        // hole rather than a default (the client's `setAiTargetList` is not a no-op).
        reportUnported("BattleUnit::setAiTargetList", "0x1bde3d4");
    }

    changeState(u, state, 3, false);  // 0x1bbf854 `mov w1,#3`, then the tail branch at 0x1bbf868
}

bool update(BattleUnitState& u, BattleState& state, bool tickParam)
{
    // 0x1bb0cc0-0x1bb0d5c: three forced transitions before the switch, each gated on a reader that is not
    // lifted (0x134d380, 0x1346960). They only CHANGE the state, so the dispatch below is still right.
    reportUnported("BattleUnit::update prologue", "0x1bb0cc0");
    switch (u.state)
    {
    case 0x2:  // 0x1bb0dc0 `tbz w20,#0` -> return, else slot 441
        if (!tickParam)
            return true;
        loopIdle(u, state);
        return true;
    case 0x3:  // 0x1bb1094: the same guard, then `loopWait`
        if (!tickParam)
            return true;
        loopWait(u, state);
        return true;
    case 0x4:  // 0x1bb0f68: one `bl` and the shared tail -- the arm is that call and nothing else
        loopMoveBeforeDef(u);
        break;
    case 0x5:  // 0x1bb0f74: this arm carries no `param_2` test, unlike cases 2 and 3
        loopActionWait(u, state);
        break;
    case 0x6:  // 0x1bb0f88: the same shape as 0x4, into `loopMove`
        loopMove(u);
        break;
    case 0x7:  // 0x1bb10a4: also no `param_2` test, so the arm is `loopAction` alone
        loopAction(u, state);
        break;
    case 0x8:  // 0x1bb10b0
        loopBack(u, state);
        break;
    case 0x9:  // 0x1bb0e78
        loopBlockedFrames(u, state);
        break;
    // 0x1bb0fa0 is a nested dispatch, not a body: `sub w9,w8,#0x25` and 0x1bb0fa4's `b.hi` send every state under
    // 0x25 to 0x1bb1304 -- the tail's guard, with `w8` still holding the state -- and only 0x25 indexes the table.
    case 0xa:
    case 0x16:
    case 0x1d:  // 0x1bb130c: these three enter the post-switch block from the table itself, guard already passed
        procSkillArm(u, state);
        break;
    case 0xb:  // 0x1bb0f94: the same shape again, into `loopEnd`
        loopEnd(u);
        break;
    case 0xc:
    case 0xe:
    case 0x13:
    case 0x14:  // the other four states 0x1bb0fa0 guards, and the same block for all of them
        procSkillArm(u, state);
        break;
    case 0xd:  // 0x1bb0e8c
        loopDeadFrames(u, state);
        break;
    case 0xf:  // 0x1bb0dd8
        loopEscape(u, state);
        break;
    case 0x25:
        // 0x1bb0fa0's one in-range entry: byte table 0x2f427e6, index 0 -> 0x1bb0fc4, `loopLimitBurstCutinWait`.
        loopLimitBurstCutinWait(u);
        // 0x1bb1300 then RELOADS the state and 0x1bb1308 skips the block below 7. The reload is the client's own, so
        // it is kept: an unported callee above cannot move the state, but a ported one could.
        if (u.state >= 7)
            procSkillArm(u, state);
        break;
    default:
        return false;  // the other 19 arms are inline in the client and not ported yet
    }
    // 0x1bb1300-0x1bb1370 is the tail every arm joins: the >= 7 procSkill block is `procSkillArm` above, the last
    // test the counter check. `case 0x2/0x3`'s `tbz` target 0x1bb1360 is stale for their two states, so it returns.
    counterAttackArm(u, state);
    return true;
}

void loopIdle(BattleUnitState& u, BattleState& state)
{
    // 0x1bbf4e8: `ldrb w8,[x0,#0x954]` then `cbz` -- zero is the AI arm, which reads as `u.enemy` here.
    if (u.enemy)
    {
        const bool gate = checkTurnAbility(u, state);  // 0x1bbf550-0x1bbf55c: vcall slot 459 (`+0xe58`)
        if (u.state == 0xe)                            // 0x1bbf560: `+0x310`, compared against 0xe at 0x1bbf568
        {
            if (!u.hasBadState(8) && activeCgsId(u) != 7)  // 0x1bbf570-0x1bbf58c: bad state 8, then the CGS id
            {
                changeAnime(u, 6);      // 0x1bbf590-0x1bbf598: `mov w1,#6`
                reserveAnime(u, 7, 5);  // 0x1bbf59c-0x1bbf5a8: `mov w1,#7`, `mov w2,#5`
                if (gate)
                    return;  // 0x1bbf5ac `tbnz w20,#0` -> the epilogue at 0x1bbf61c: the AI is not consulted
            }
        }
        else
        {
            checkDyingOnReserveCmd(u);  // 0x1bbf5e8-0x1bbf614
        }
        if (gate)
            return;  // 0x1bbf618 `tbz w20,#0` -- every arm above lands here
    }
    else
    {
        changeState(u, state, 0xb, false);  // 0x1bbf4f4-0x1bbf500: `mov w1,#0xb`, `mov w2,wzr`
        if (u.state == 0xe)                 // 0x1bbf504-0x1bbf50c: read AFTER the changeState call above
        {
            if (!u.hasBadState(8) && activeCgsId(u) != 7)  // 0x1bbf510-0x1bbf52c
            {
                changeAnime(u, 6);      // 0x1bbf538
                reserveAnime(u, 7, 5);  // 0x1bbf548
            }
        }
        else
        {
            checkDyingOnReserveCmd(u);  // 0x1bbf5b4-0x1bbf5e4
        }
    }
    checkCmdInputMonster(u, state);  // 0x1bbf628-0x1bbf63c: vcall slot 448 (`+0xe00`), left as a tail `br x1`
}

bool checkTurnAbility(BattleUnitState& /*u*/, BattleState& /*state*/)
{
    // The walk at 0x1bd3114 runs over `+0x4d8`, the TURN WAIT PARAMS list `createTurnAbilityTurnWaitParamsList`
    // 0x1bd2eb0 builds. Nothing here builds one, so the client's own absent-list branch is the answer.
    reportUnported("BattleUnit::createTurnAbilityTurnWaitParamsList", "0x1bd2eb0");
    return false;  // 0x1bd3118 `cbz` -> 0x1bd3240 `mov w0,wzr`: no pending entry, so the AI stays consulted
}

std::vector<const BattleUnitState*> getAutoSkillTargetList(const BattleUnitState& u,
                                                           const BattleState& battle,
                                                           int targetType,
                                                           int targetRange)
{
    const std::vector<BattleUnitState>& mine   = u.enemy ? battle.enemies() : battle.party();
    const std::vector<BattleUnitState>& others = u.enemy ? battle.party() : battle.enemies();
    std::vector<const BattleUnitState*> out;
    // The client clones each party (`BattleParty::cloneBattleUnitList`) and appends it, so a unit enters once
    // per party; `skip` is the `removeObject(list, this, 1)` at 0x1bce17c, which the client does after both.
    const auto addParty = [&out](const std::vector<BattleUnitState>& party, const BattleUnitState* skip) {
        for (const BattleUnitState& v : party)
            if (&v != skip)
                out.push_back(&v);
    };
    switch (targetType)  // 0x1bce038-0x1bce060: `getTargetType`, then the jump table at 0x2f4293b
    {
    case 0:
    case 4:  // 0x1bce064: the other party, then the fall-through at 0x1bce084 -- both parties
        addParty(others, nullptr);
        addParty(mine, nullptr);
        break;
    case 1:  // 0x1bce114: `getOtherParty` only
        addParty(others, nullptr);
        break;
    case 2:
    case 6:  // 0x1bce084: `getMyParty` only
        addParty(mine, nullptr);
        break;
    case 3:  // 0x1bce120: the unit itself
        out.push_back(&u);
        break;
    case 5:  // 0x1bce130: both parties, then `removeObject` at 0x1bce17c
        addParty(others, &u);
        addParty(mine, &u);
        break;
    default:
        break;  // 0x1bce044 `b.hi`: a target type above 6 adds nothing
    }
    // 0x1bce0ac-0x1bce0fc: type 3, or a range whose `| 2` is 3, keeps ONE entry drawn at 0x1f44618 from the
    // unit's own RNG at `+0xe58`. The generator is ported (BattleRandom.h) but the PICK is not, so the list stays whole.
    if ((targetType == 3 || ((targetRange | 2) == 3)) && !out.empty())
        reportUnported("BattleUnit::getAutoSkillTargetList (the one-entry pick)", "0x1bce0ac");
    return out;
}

void loopWait(BattleUnitState& u, BattleState& state)
{
    const auto& buffs = state.buffs(u.enemy, u.slot);  // `+0x600`, the same list 0x1bb16e4 loads
    // Action type 4 leaves at 0x1bb16c4 `mov w1,#0x23`. The `ldrb` at 0x1bb16bc sends a repeat unit to 0x2e
    // instead; that byte's only writer, 0x1b60bec, belongs to the battle-repeat path, which the host has not.
    if (u.actionType == 4)
    {
        changeState(u, state, 0x23, false);
        return;
    }
    // The five blocked terms of 0x1bb16cc-0x1bb171c, ANDed in the binary's own order. `+0xa48` / `+0xa50` are the
    // TURN_WAIT_PARAMS pointers and this host never allocates either, so `p == 0` answers both armed disjuncts.
    const bool waitParamsArmed = true;  // 0x1bb16f8 and 0x1bb1708 `cbz`: both pointers are null here
    // 0x1bb16d4 `tbz` skips the second test when not damageable, and 0x1bb16e0 `tbnz` proceeds only when the
    // second ALSO holds -- so the client blocks on NOT(damageable AND movable), an OR of the negations.
    const bool blocked = (!BattleTurn::unitCanBeDamaged(u, buffs) || !BattleTurn::unitCanBeMoved(u, buffs)) &&
                         (!hasBuff(state, u, 0x30) || waitParamsArmed) &&  // 0x1bb16ec `exist(0x30)`
                         !isRecentComeBack(u) &&                           // 0x1bb1718 `bl` + `tbz`
                         waitParamsArmed;  // 0x1bb1764-0x1bb1770, the re-test on the not-recent arm
    if (blocked)
    {
        changeState(u, state, 9, false);  // 0x1bb1774 `mov w1,#9` -> the tail branch at 0x1bb17d0
        return;
    }
    // 0x1bb1720-0x1bb1744 is the same byte again: on a wiped enemy party it clears the target list and sends the
    // unit to state 9 (0x1bb1800). Unreachable while `+0x9a7` reads zero, so it is not carried.
    if (u.actionWait > 0)
    {
        u.actionWait -= 1;  // 0x1bb1748 `subs` then 0x1bb1754 `str`, taken only while the result is not negative
        return;
    }
    checkAction(u);         // 0x1bb177c-0x1bb1788: vcall 0xdd0, the spent WAIT's dispatch
    if (u.actionType == 6)  // 0x1bb178c `cmp w8,#6`
    {
        const long long skillId = skillIdOf(u);  // 0x1bb1798-0x1bb179c: `+0x358` -> `getSkillID()`
        if (containLimitBurstCutinMovie(u, static_cast<int>(skillId)))  // 0x1bb17a0-0x1bb17b4: vcall 0xc80
            u.rawByte0x103c = 1;                                        // 0x1bb17b8-0x1bb17c0: `strb w9,[x19,#0x103c]`
    }
    changeState(u, state, 5, false);  // 0x1bb17e4: the 0x1bb17c4 `ldrb` would pick 0x2e for a repeat unit
}

void loopActionWait(BattleUnitState& u, BattleState& state)
{
    // 0x1bb0f74-0x1bb0f84: `+0xe90` down one; `subs` then `b.lt` at 0x1bb0f7c leaves while it is under 1, so a
    // decrement is stored and the arm ends on the shared tail at 0x1bb1300.
    if (u.rawInt0xe90 >= 1)
    {
        u.rawInt0xe90 -= 1;
        return;
    }
    // 0x1bb1120-0x1bb1130: the same shape on `+0xe4c`, whose sub-arm that `b.lt` reaches.
    if (u.moveBeforeFrames >= 1)
    {
        u.moveBeforeFrames -= 1;
        return;
    }
    // 0x1bb1190-0x1bb11a8, both counters spent: the move-before anime, then its CGS, each sending to 0x1bb10c8.
    if (!changeMoveBeforeAnime(u))
    {
        changeState(u, state, 6, false);  // 0x1bb10c8 `mov w1,#6` -> the tail at 0x1bb12f4
        return;
    }
    if (edgeAnimeIsEnd(u))
    {
        changeState(u, state, 6, false);  // 0x1bb11a4 `tbnz` -> the same 0x1bb10c8
        return;
    }
    // 0x1bb11a8 `b` -> 0x1bb1300: the arm ends on the shared tail with no state change at all.
}

void loopBack(BattleUnitState& u, BattleState& state)
{
    if (!loopBackAction(u))
        return;               // 0x1bb1fd4 `bl` -> 0x1bc4ce0; 0x1bb1fd8 `tbz` skips the whole body to the epilogue
    resetTouchRect(u);        // 0x1bb1fdc-0x1bb1fe8: vcall 0x5d8; its w0 is never read
    if (u.rawByte0x50c != 0)  // 0x1bb1fec `ldrb` + 0x1bb1ff0 `cbz` -> 0x1bb20d0
    {
        backHit(u);          // 0x1bb2004-0x1bb20cc
        u.rawByte0x50c = 0;  // 0x1bb20cc `strb wzr,[x19,#0x50c]` -- the one-shot
    }
    disableNvxEffect(u);                          // 0x1bb20d0-0x1bb20f4
    changeState(u, state, u.resumeState, false);  // 0x1bb20f8 `ldr w1,[x19,#0xe68]` -> 0x1bb2104
}

void loopEscape(BattleUnitState& u, BattleState& state)
{
    if (escapeSpriteBusy(u))
        return;  // 0x1bb2288-0x1bb22d4: the position copy, the setPosition, then the running-actions gate
    if (escapeAnimeBusy(u))
        return;                       // 0x1bb22d8-0x1bb22e0: `EdgeAnime::isRunnningActions()` on `+0x2f8`
    u.escapeFinishFlg = 1;            // 0x1bb22e4-0x1bb22f4: `strb w8,[x19,#0x955]`, BEFORE the state change
    changeState(u, state, 9, false);  // 0x1bb22f8
    updateHpGage(u, false);           // 0x1bb22fc-0x1bb230c: vcall 0x948 with `mov w1,wzr`
    if (!isRaid())
        return;  // 0x1bb2310-0x1bb2320: vcall 0x768 on `+0x3c0`
    if (!raidBossEscapeFlg())
        return;                   // 0x1bb2324-0x1bb2334: vcall 0x8f0
    getLinkedBeastMnd(u, false);  // 0x1bb2338-0x1bb2354: the tail `br` through vcall 0x608
}

void checkDying(BattleUnitState& u, bool flag)
{
    const bool haveDyingSheet = cgsExists(u, 6);  // 0x1bbae88 `mov w1,#6` -> 0x1bbae94 `existCgs`, hoisted first
    // `getHp` (vcall 0xf28) returns an xor cipher the caller decodes to `+0x6c0 ^ (+0x6d0 - +0x6c8)`, and the
    // `w2 - w1 == w0` compare at 0x1bbaebc IS that decode against zero, so it reads as `hp == 0` here.
    if (u.hp != 0)
    {
        const float percent = percentEff(static_cast<float>(u.hpMax), static_cast<float>(u.hp));  // 0x1bbaefc-0x1bbaf30
        if (percent <= 25.0f && haveDyingSheet)  // 0x1bbaf3c `fcmp` + `b.gt`; 0x1bbaf40 `eor` + `tbnz`
        {
            changeAnime(u, 6);  // 0x1bbaf48 `mov w1,#6` -> 0x1bbaf4c
            return;
        }
    }
    if (u.hp <= 0)  // 0x1bbaed8-0x1bbaeec: the same decode, read signed
    {
        changeDeadAnime(u, !flag);  // 0x1bbaf58 `mvn` + `and #1` -> 0x1bbaf64
        return;
    }
    changeAnime(u, 1);  // 0x1bbaef0 `mov w1,#1`
}

bool initTurnState(BattleUnitState& u, BattleState& state)
{
    bool applied = false;
    // 0x1ba9f20-0x1ba9f2c: `BattleManager::getTurnCnt()` 0x1b0bcc0 reads `BattleState+0x104`, the host's own
    // counter; an equal latch branches to 0x1bab0e8, past all three sites, so it is a whole-function exit.
    if (u.rawInt0xfe8 == state.turnCnt())
        return false;
    u.rawInt0xfe8 = state.turnCnt();  // 0x1ba9f30: the latch is stored whether or not the entry below runs
    // 0x1ba9f34-0x1ba9f54: the idle entry, withheld by a restart flag and by an active param that is not armed.
    if (!battleRestartFlg() && (!u.battleStartActive || activeParamArmed()))
    {
        changeState(u, state, 2, false);  // 0x1ba9f48 `mov w1,#2` with `mov w2,wzr` at 0x1ba9f50
        applied = true;
    }
    // 0x1baa0a0-0x1baa0c0: the suspend pair, gated on `+0x57e`, a byte only `parseSuspendUnitStatusStr` 0x1c0a070
    // writes (a restored suspend string), so a live battle takes the 0x1baa0a4 skip; 0x1baa114 then clears its pair.
    u.rawInt0xe90    = 0;  // `+0xe90`, low half: the state-5 countdown at 0x1bb0f74, and nothing else sources it
    u.armFrames0xe94 = 0;  // `+0xe94`, high half of the same `str d0,[x19,#0xe90]`; `d0` is `movi v0.2d,#0`
    // 0x1baa548-0x1baa568: the target-select arm. `+0xf38` gates it and `+0xf3c` == 0 picks 0x1e over 0x1d.
    if (u.targetSelect)
    {
        changeState(u, state, u.rawInt0xf3c == 0 ? 0x1e : 0x1d, true);
        applied = true;
    }
    // `+0x8c8` IS set to 1 at 0x1baa530-0x1baa538, but on the skill-jump arm ahead of `changeState(0x17)` at
    // 0x1baa544 -- a fourth site this port does not carry -- so `inputIssued` is deliberately left alone.
    return applied;
}

// ---- the action frame: loopAction 0x1bb1a20 and the writer that feeds its budget ----

namespace
{

/** `EdgeAnime::isLoop()` 0x1ee88f0 on `+0x2f8`, read at 0x1bb1a38; no anime object exists here. */
bool edgeAnimeIsLoop(const BattleUnitState&)
{
    reportUnported("EdgeAnime::isLoop", "0x1ee88f0");
    return false;
}

/** vtable slot 269 (`+0x868`) = `BattleUnit::exitAction()` 0x1bc5c0c, called at 0x1bb1ae4 with `this` alone. */
void exitAction(BattleUnitState&)
{
    reportUnported("BattleUnit::exitAction", "0x1bc5c0c");
}

/** `BattleActionStatus::clear()` 0x1b7c8e0, on the `+0x5e0` status pointer, called at 0x1bb1aec. */
void actionStatusClear(BattleUnitState&)
{
    reportUnported("BattleActionStatus::clear", "0x1b7c8e0");
}

/** `BattleUnitSkillJump::isEnable()` 0x1b61718 on `+0x4f8`, read at 0x1bb1b08 and again at 0x1bb1ce4. The jump
 *  list is never filled here, so the client's own absent-jump answer is what the stand-in gives. */
bool skillJumpEnabled(const BattleUnitState&)
{
    reportUnported("BattleUnitSkillJump::isEnable", "0x1b61718");
    return false;
}

/** `BattleUnitSkillJump::setCountAttack(int)` 0x1b62f78, vcall slot 0x38 on `+0x4f8`, called at 0x1bb1b20. */
void skillJumpSetCountAttack(const BattleUnitState&, int)
{
    reportUnported("BattleUnitSkillJump::setCountAttack", "0x1b62f78");
}

/** 0x1bb1b58-0x1bb1ba0 walks `+0x10c8`, whose entries are `BattleUnitSkill` -- slot 0x50 is `getExecuteType`
 *  0x1b7116c. The host fields none of them, so the count test at 0x1bb1b64 answers zero and the flag stays 0. */
bool multiActionPending(const BattleUnitState&)
{
    reportUnported("BattleUnitSkill::getExecuteType", "0x1b7116c");
    return false;
}

/** The `+0xe8d` latch loopAction raises at 0x1bb1ad8 and tests at 0x1bb1aac. `initTurn` 0x1baa110 raises it at
 *  every turn open, so it reads open; the host carries no byte at that offset. */
bool actionLatchRaised(const BattleUnitState&)
{
    reportUnported("BattleUnit +0xe8d action latch", "0x1bb1aac");
    return true;
}

/** vtable slot 377 (`+0xbc8`) = `BattleUnit::reserveDefaultAction()` 0x1bf4270, called once a battle-start param
 *  has been released (0x1bb1ec0, 0x1bb1ef4, 0x1bb1f24) and on the action-type-0xc arm (0x1bb1f90). */
void reserveDefaultAction(BattleUnitState&)
{
    reportUnported("BattleUnit::reserveDefaultAction", "0x1bf4270");
}

/** vtable slot 696 (`+0x15c0`) = `BattleUnit::getPartingShotAbility()` 0x1b61054 = `ldrb w0,[x0,#0xaa0]`; that
 *  byte is not carried, so the client's own zero reads as no parting shot pending. */
bool partingShotAbility(const BattleUnitState&)
{
    reportUnported("BattleUnit::getPartingShotAbility", "0x1b61054");
    return false;
}

/** vtable slots 685/687 (`+0x1568`/`+0x1578`) = `setSelectCoolTimeSkill` 0x1b60f04 and `setSelectLimitBulletSkill`
 *  0x1b60f54, both called with a null argument at 0x1bb1c94 and 0x1bb1ca8. */
void clearSelectedSkills(BattleUnitState&)
{
    reportUnported("BattleUnit::setSelectCoolTimeSkill", "0x1b60f04");
    reportUnported("BattleUnit::setSelectLimitBulletSkill", "0x1b60f54");
}

/** vtable slot 611 (`+0x1318`) = `BattleUnit::setUsedSummonPoint(int)` 0x1b60b3c, called with 0 at 0x1bb1cd4. */
void setUsedSummonPoint(BattleUnitState&)
{
    reportUnported("BattleUnit::setUsedSummonPoint", "0x1b60b3c");
}

/** 0x1bb1c20-0x1bb1c74 and 0x1bb1d3c-0x1bb1d7c: the `+0x10c8` and `+0x968` lists, and every `+0xfb8` entry's
 *  `+0xf90` list, are emptied through `__Array::removeAllObjects` 0x2b25960. The host fields none of them. */
void clearActionLists(BattleUnitState&)
{
    reportUnported("__Array::removeAllObjects", "0x2b25960");
}

/** 0x1bb1be4-0x1bb1bf4: `+0x10d0` cleared and refilled from `+0x10c8`, the same pair of calls `loopWait` makes. */
void refillTargetList(BattleUnitState&)
{
    reportUnported("__Array::removeAllObjects", "0x2b25960");
    reportUnported("__Array::addObjectsFromArray", "0x2b257d8");
}

/** 0x1bb1cf4-0x1bb1cfc: the command block's two qword halves, `+0x4a0` and `+0x4a8`, which `autoCmdInput` copies
 *  onto each other; unequal, `loopAction` leaves for 0x1bb1d24 without testing the pending flag at all. */
bool commandBlockHalvesMatch(const BattleUnitState& u)
{
    std::uint64_t head = 0;
    std::uint64_t tail = 0;
    std::memcpy(&head, &u.commandBlock[0x00], sizeof(head));
    std::memcpy(&tail, &u.commandBlock[0x08], sizeof(tail));
    return head == tail;
}

/** 0x1bb1d9c-0x1bb1db0: `+0x9a6` set AND `UserConfigInfo::isBattleRepeatOff()` 0x1d5c0a0 false clear `+0x5d8`.
 *  The byte is not carried and reads as its own init value, so the arm is skipped rather than guessed at. */
bool repeatOffClearsWait(const BattleUnitState&)
{
    return false;  // 0x1bb1d9c `ldrb w8,[x19,#0x9a6]`, then 0x1bb1da0 `cbz` to the epilogue
}

/** 0x1bb1d24-0x1bb1dc0, the action's close. Every path leaves by a `changeState`, so the caller stops there. */
void finishAction(BattleUnitState& u, BattleState& state)
{
    // 0x1bb1d24-0x1bb1d38: vcall slot 278 again. PlayerUnit 0x1c32f84 answers 1, MonsterUnit 0x1b635fc and
    // EnemyUnit 0x1b8229c answer 2, so the client's `== 1` is this host's `!u.enemy`.
    if (!u.enemy)
    {
        clearActionLists(u);
        u.resumeState = 3;                // 0x1bb1d94 `str w8,[x19,#0xe68]`
        changeState(u, state, 3, false);  // 0x1bb1d98 `bl changeState` with w1 3 and w2 0
        if (repeatOffClearsWait(u))
            u.actionWait = 0;  // 0x1bb1db0 `str wzr,[x19,#0x5d8]`
        return;
    }
    // 0x1bb1dc4-0x1bb1dd4: slot 393 `isBattleCharacter()` -- BattleCharacter 0x1c2e508 answers 1 and the base
    // 0x1bf48c4 answers 0, so on this host's two sides the arm below has no unit; it is written, not dropped.
    if (!u.enemy)
    {
        u.resumeState = 3;  // 0x1bb1dd8-0x1bb1de0
        changeState(u, state, 3, false);
        return;
    }
    u.inputIssued = 0;   // 0x1bb1e78 `strb wzr,[x19,#0x8c8]`
    u.actionType  = -1;  // 0x1bb1e84 `str w9,[x19,#0x330]`, w9 loaded `-1` at 0x1bb1e74
    u.resumeState = 2;   // 0x1bb1e7c
    changeState(u, state, 8, false);
}

/** 0x1bb1bc4-0x1bb1fa8, the action's teardown. Each of its branches ends on its own tail `changeState`. */
void clearAction(BattleUnitState& u, BattleState& state)
{
    // 0x1bb1bc4-0x1bb1bf4: `+0xe80` and the three param pointers `+0xa48`/`+0xa50`/`+0xa58` are all clear here,
    // which is the arm that refills the target list; none of the four is carried on the host.
    refillTargetList(u);
    // 0x1bb1bf8-0x1bb1c1c releases `+0x10b0` when its slot-0x30 test fails, then 0x1bb1c20-0x1bb1c74 empties the
    // `+0x10c8` and `+0x968` lists and every `+0xfb8` entry's `+0xf90` one. None of those objects is carried.
    clearActionLists(u);

    u.actionType = -1;  // 0x1bb1c7c-0x1bb1c84: `mov w9,#-1` then `str w9,[x19,#0x330]`
    clearSelectedSkills(u);
    u.attracted = false;  // 0x1bb1cbc-0x1bb1cc4: vcall slot 691 = `setAttracted(bool)` 0x1b60ff4
    setUsedSummonPoint(u);
    // 0x1bb1cd8-0x1bb1ce4 clears `+0x4c8` and `+0x104c` before the jump gate; neither byte is carried.
    if (skillJumpEnabled(u))
    {
        changeState(u, state, 0x15, false);  // 0x1bb1cec `mov w1,#0x15` -> the tail at 0x1bb1f54
        return;
    }
    if (u.targetSelect)
    {
        changeState(u, state, 0x1c, false);  // 0x1bb1de8-0x1bb1df4: `+0xf38` set -> 0x1bb1df0 `mov w1,#0x1c`
        return;
    }
    // 0x1bb1e8c-0x1bb1e98 reads `+0xf54`, written only by `procCommand`, and parks a set unit on state 0x20;
    // 0x1bb1e9c-0x1bb1f30 then walks the three battle-start pointers, each parking its unit on 0x27/0x2c/0x2d.
    if (!partingShotAbility(u) && u.actionType != 0xc)
    {
        u.resumeState = 9;  // 0x1bb1f9c `mov w8,#9`
        changeState(u, state, 8, false);
        return;
    }
    if (u.actionType == 0xc)
    {
        u.maxActionCount = 1;  // 0x1bb1f7c-0x1bb1f88: the rodata pair at 0x2f41c40 is (1, 0), one 8-byte store
        u.actionCount    = 0;
        reserveDefaultAction(u);  // 0x1bb1f8c-0x1bb1f90: vcall slot 377
        u.resumeState = 2;        // 0x1bb1f94
        changeState(u, state, 8, false);
        return;
    }
    u.resumeState = 0x29;  // 0x1bb1f6c-0x1bb1fa4: a parting shot parks the unit behind state 8
    changeState(u, state, 8, false);
}

}  // namespace

void loopAction(BattleUnitState& u, BattleState& state)
{
    // 0x1bb1a3c and 0x1bb1a44: a looping anime, or a non-zero action type, skips `EdgeAnime::isEnd()` 0x1ee8920 on
    // `+0x2f8` and reads `+0xe48 < 2` instead; `initTurn` 0x1baa054 zeroes that field, so the test holds.
    bool ready = false;
    if (!edgeAnimeIsLoop(u) && u.actionType == 0)
        ready = edgeAnimeIsEnd(u);  // 0x1bb1b30-0x1bb1b38, then back to 0x1bb1a5c
    else
        ready = true;

    // 0x1bb1a5c-0x1bb1a90: the mask 0x115c over the action type, ANDed with "the command-skill list `+0x618` holds
    // nothing". The host never allocates that list, so the count test at 0x1bb1a88 reads empty.
    const std::uint32_t type      = static_cast<std::uint32_t>(u.actionType);
    const bool commandSkillsEmpty = true;
    if (type <= 0xcu && ((1u << type) & 0x115cu) != 0u)
        ready = ready && commandSkillsEmpty;

    // 0x1bb1a94-0x1bb1aa8: `+0xf74` counts down and returns while it is still positive; it is only ever zeroed
    // (0x1bbb124, 0x1bbb368), so it reads spent and an unready arm is the only way out of here.
    if (!ready)
        return;

    // 0x1bb1aac-0x1bb1acc: the pair `+0x93c`/`+0x940` rise together in one 8-byte add, gated on the `+0xe8d` latch
    // and `+0x4b9` -- NOT on the action type, so any action can spend the turn's allowance.
    if (actionLatchRaised(u) && u.commandBlock[0x19] == 0)
    {
        u.actionCount += 1;
        u.turnActionCount += 1;
    }

    exitAction(u);         // 0x1bb1ad0-0x1bb1ae4: vcall slot 269 (`+0x868`)
    actionStatusClear(u);  // 0x1bb1ae8-0x1bb1aec: on the `+0x5e0` status pointer

    // The budget, verbatim: 0x1bb1afc `ldr w8,[x19,#0x938]` and 0x1bb1b00 `str w8,[x19,#0x93c]` -- action type 0xa
    // spends the whole allowance in one store, so the unit takes no further action after a multi-action.
    if (u.actionType == 0xa)
        u.actionCount = u.maxActionCount;

    // 0x1bb1b04-0x1bb1b2c: a jump skill hands its own count the unit's max and forces `+0x938` to 1. The compare
    // below reads that 1, not the field, so both are written here.
    int maxAction = u.maxActionCount;
    if (skillJumpEnabled(u))
    {
        skillJumpSetCountAttack(u, u.maxActionCount);  // 0x1bb1b10-0x1bb1b20: vcall slot 0x38
        u.maxActionCount = 1;                          // 0x1bb1b24-0x1bb1b28
        maxAction        = 1;
    }

    // 0x1bb1b40-0x1bb1ba4: over the limit answers 1 at once; otherwise the `+0x10c8` multi-action list is walked,
    // and it answers 0 whenever it holds nothing, which is every list this host fields.
    bool pending = maxAction > u.actionCount;  // 0x1bb1b48 `cmp w8,w9`, 0x1bb1b4c `b.le`
    if (!pending)
        pending = multiActionPending(u);

    // 0x1bb1ba8-0x1bb1bbc: vcall slot 278 = `getType()`. The host's two sides answer it as PlayerUnit 1 and
    // MonsterUnit 2, so the client's `== 1` test is `!u.enemy` here.
    bool keep = pending;
    if (u.enemy)
    {
        if (!commandBlockHalvesMatch(u))
        {
            finishAction(u, state);  // 0x1bb1d00 `b.ne` -> 0x1bb1d24, past the flag test
            return;
        }
        // 0x1bb1d04-0x1bb1d1c: `+0x4b9` set is cleared, and `+0x4ba == 0` folded into the flag.
        if (u.commandBlock[0x19] != 0)
        {
            const bool tailClear = u.commandBlock[0x1a] == 0;
            u.commandBlock[0x19] = 0;
            keep                 = keep && tailClear;
        }
    }
    if (keep)
    {
        finishAction(u, state);  // 0x1bb1bc0 `cbnz` and 0x1bb1d20 `tbz` both land on 0x1bb1d24
        return;
    }
    clearAction(u, state);  // 0x1bb1bc4: the teardown, which ends on its own tail `changeState`
}

void initTurnChild(BattleUnitState& u)
{
    // 0x1b65e14-0x1b65e50: the max is DRAWN over the parts row's `[+0x2d8]`..`[+0x2d4]`; `getMaxActCnt` 0x1ce3738 is
    // `[+0x2d4]`, so the pair is (min, max). Unmeasured rows leave `initTurn`'s 1 in place and say so once.
    if (u.actMin <= 0 || u.actMax <= 0)
    {
        reportUnported("MonsterPartsMst +0x2d4/+0x2d8", "0x1b65e24");
        return;
    }
    if (u.rngState[0] == 0 && u.rngState[1] == 0 && u.rngState[2] == 0 && u.rngState[3] == 0)
    {
        // Stand-in seed: the client's is unread. Fixed per (side, slot) so a run repeats exactly.
        u.rngState[0] = 0x9E3779B9u ^ static_cast<unsigned>(u.slot);
        u.rngState[1] = 0x243F6A88u + static_cast<unsigned>(u.slot);
        u.rngState[2] = 0xB7E15162u;
        u.rngState[3] = 0x85EBCA6Bu ^ static_cast<unsigned>(u.slot << 8);
    }
    u.maxActionCount = battleRandom::draw(u, u.actMin, u.actMax);  // 0x1b65e50: `getRandom(min, max)`
}

// ---- procCommand's target-select arm (battle_damage_model.md, the pt=53 row) ----

namespace
{

/** `CommonUtils::StrToInt(std::string const&)` 0x1e2a530: a stringstream extraction into a zeroed int (`str wzr` at
 *  0x1e2a594), so an empty or non-numeric token answers 0 rather than a default this port chose. */
int strToInt(const std::string& s)
{
    int v = 0;
    std::istringstream ss(s);
    ss >> v;
    return v;
}

}  // namespace

bool procCommandTargetSelect(BattleUnitState& actor, const std::string& command, BattleUnitState& target, bool flag)
{
    // 0x1b93740-0x1b93744: `ldr w8,[sp,#0x98] ; tbnz w8,#0` -- the caller's first bool SET leaves for 0x1b95778,
    // past both writes, so the arm does not run at all.
    if (flag)
        return false;
    // 0x1b902d4-0x1b902e4 fills the token vector from `BattleUtils::getSkillCommandParams` 0x1b440b0, whose whole
    // body is `CommonUtils::parseList(command, ",")`; `splitOn` is this host's implementation of that split.
    const std::vector<std::string> tokens = clientdata::splitOn(command, ',');
    // 0x1b93748-0x1b93758 read tokens 0 and 1 with no count test -- an out-of-bounds read in the client for a short
    // command, and a no-op here rather than a second invented token.
    if (tokens.size() < 2)
        return false;
    const int lo = strToInt(tokens[0]);  // 0x1b9374c -> w19, the RNG's `w1`
    const int hi = strToInt(tokens[1]);  // 0x1b9375c -> w0, moved into `w2` at 0x1b9376c
    // 0x1b93764-0x1b93768: `mov w8,#1 ; strb w8,[x20,#0xf38]` on the TARGET unit -- a literal 1, before the draw.
    target.targetSelect = true;
    // 0x1b93770-0x1b9377c: the generator is the ACTING unit's (`[x22,#0xe58]`) and the draw lands on the TARGET.
    target.rawInt0xf3c = battleRandom::draw(actor, lo, hi);
    // 0x1b93780 `b 0x1b95768`: the shared tail calls vtable slot 322 on the target. Unported, so report the call.
    reportUnported("BattleUnit::checkReserveState", "0x1bedeb0");
    return true;
}

// ---- the two shared bodies and the two countdown arms, all read from the disassembly ----

void counterAttackArm(BattleUnitState& u, BattleState& state)
{
    // 0x1bb1360 reloads `+0x310` -- the block above may have JUST stored 0x14 (0x1bb135c, arm 0x9's 0x1bb1118) --
    // then 0x1bb1364 compares it with 0x14 and 0x1bb1368's `b.ne` exits. It runs after every arm: all join 0x1bb1300.
    if (u.state == 0x14)
        checkCounterAttack(u, state);  // 0x1bb1370 `bl BattleUnit::checkCounterAttack`
}

/** vtable slot 275 `getOtherParty()`: `MonsterUnit`'s 0x1b63564 is `BattleState::shared()->getPlayerParty()` and
 *  `PlayerUnit`'s 0x1c32f70 is the same pair on `getEnemyParty()`, so it is the party the unit is not in. */
const std::vector<BattleUnitState>& otherParty(const BattleUnitState& u, const BattleState& state)
{
    return u.enemy ? state.party() : state.enemies();
}

/** `BattleUnit::isEndAction()` 0x1bc5b60, whole: the escape pair, states 0x1b/0x1f, bad state 8 with `+0xfa0`, the two
 *  `canBe*` predicates, the `+0x10d8` list, state 0xb and the damage list. */
bool isEndAction(const BattleUnitState& u, const BattleState& state)
{
    // 0x1bc5b6c-0x1bc5b7c: an escape-ready unit whose escape has NOT finished is still acting.
    if (escapeReadyFlg(u) && u.escapeFinishFlg == 0)
        return false;
    // 0x1bc5b80-0x1bc5b8c: `state | 4 == 0x1f` is exactly states 0x1b and 0x1f.
    if ((u.state | 4) == 0x1f)
        return false;
    // 0x1bc5ba0-0x1bc5bb8: bad state 8 holds the unit until `+0xfa0` has counted to 0x79.
    if (u.hasBadState(8) && u.badStateFrames < 0x79)
        return false;
    // 0x1bc5bbc-0x1bc5bd0: either predicate false ENDS the action -- both branches share 0x1bc5bf4's `return 1`.
    const BattleUnitBuffList& buffs = state.buffs(u.enemy, u.slot);
    if (!BattleTurn::unitCanBeDamaged(u, buffs) || !BattleTurn::unitCanBeMoved(u, buffs))
        return true;
    // 0x1bc5bd4-0x1bc5be4: a non-empty `+0x10d8` list keeps the action running; 0x1bc5be8-0x1bc5bf0: state 0xb IS the
    // end, so it returns before the damage-list query below.
    if (endActionListBusy(u))
        return false;
    if (u.state == 0xb)
        return true;
    damageListActionUnit(u);  // 0x1bc5bfc-0x1bc5c04, whose answer the client discards
    return false;             // 0x1bc5c08 `b 0x1bc5b90` -> `mov w0,wzr`
}

/** `BattleUnit::isTurnEnd()` 0x1bd4400: the command-skill list `+0x618` must be empty (0x1bd4404), state 0xe ends the
 *  turn outright (0x1bd4424) and everything else asks `isEndAction` (0x1bd4430's tail `b`). */
bool isTurnEnd(const BattleUnitState& u, const BattleState& state)
{
    // 0x1bd4404-0x1bd4418: a non-empty list is NOT ended. `readySkill` 0x1bc7414 is its only filler and the host never
    // allocates it, so the count reads 0 -- the same stand-in `loopAction` states at 0x1bb1a88.
    if (u.state == 0xe)
        return true;
    return isEndAction(u, state);
}

/** `BattleParty::isEndTurn()` 0x1aeba70: every unit `isTurnEnd`, and an empty party is vacuously true (0x1aeba88
 *  `cmp w9,#1 ; b.lt` -> 0x1aebac0 `mov w0,#1`). */
bool partyEndTurn(const std::vector<BattleUnitState>& party, const BattleState& state)
{
    for (const BattleUnitState& v : party)
        if (!isTurnEnd(v, state))
            return false;
    return true;
}

/** 0x1bb1324-0x1bb133c: vcall slot 275 `getOtherParty`, then that party's own vtable slot 16 `isEndTurn` 0x1aeba70. */
bool otherPartyEndTurn(const BattleUnitState& u, const BattleState& state)
{
    return partyEndTurn(otherParty(u, state), state);
}

void procSkillArm(BattleUnitState& u, BattleState& state)
{
    procSkill(u);  // 0x1bb130c-0x1bb1314: `mov w1,wzr` -> `BattleUnit::procSkill(false)`

    // 0x1bb1318-0x1bb1320 re-reads the state AFTER that call and leaves for the epilogue on anything but 0x13, so
    // the block below belongs to a unit that is STILL in 0x13 once `procSkill` has run.
    if (u.state != 0x13)
        return;
    if (!otherPartyEndTurn(u, state))
    {
        // 0x1bb1340 `tbz` -> 0x1bb1360: the other party is not finished, so the unit waits in 0x13. WHICH unit
        // blocks it is the only thing that matters here, and silence made it unanswerable across two runs.
        for (const BattleUnitState& o : otherParty(u, state))
            if (!isTurnEnd(o, state))
                logx::emit(logx::Cat::Battle, logx::Level::Info, "battle.counter", "COUNTER: waiting",
                           {{"phase", "wait"},
                            {"why", "other-party-not-ended"},
                            {"side", o.enemy ? "enemy" : "player"},
                            {"slot", std::to_string(o.slot)},
                            {"state", std::to_string(o.state)},
                            {"queue", std::to_string(pendingCounterCount(u))},
                            {"entry_queue", std::to_string(pendingCounterCount(u))},
                            {"flag", o.armFlagE80 ? "1" : "0"},
                            {"skill", std::to_string(o.actionType)}});
        return;
    }
    if (damageListCount() != 0)
        return;  // 0x1bb134c `cbnz` -> 0x1bb1360: damage still landing holds the unit where it is
    changeState(u, state, 0x14, false);  // 0x1bb1350-0x1bb135c: `mov w1,#0x14`, then `mov w2,wzr`
}

void loopBlockedFrames(BattleUnitState& u, BattleState& state)
{
    // The three fields are carried on the unit (`armFrames0xe94` is `+0xe94`, and so on); their WRITERS are unread,
    // so they read zero today and the counters move only if something sets them.
    if (u.armFrames0xe94 >= 1)
    {
        u.armFrames0xe94 -= 1;  // 0x1bb0e84 stores the remainder, then the tail at 0x1bb1300
        return;
    }
    if (u.armFlagE80 != 0)  // 0x1bb1110 `ldrb w8,[x19,#0xe80]`
    {
        changeState(u, state, 0x14, false);  // 0x1bb1118 `mov w1,#0x14` -> the tail at 0x1bb12f4
        return;
    }
    if (u.armFrames0xe44 >= 1)  // 0x1bb117c, and 0x1bb1188 stores the remainder
    {
        u.armFrames0xe44 -= 1;
        return;
    }
    changeState(u, state, 0xb, false);  // 0x1bb12f0 `mov w1,#0xb` -> the tail at 0x1bb12f4
}

void loopDeadFrames(BattleUnitState& u, BattleState& state)
{
    if (u.deadStateFrames >= 1)  // 0x1bb0e8c `ldr w8,[x19,#0xf34]`, `subs` then 0x1bb0e94's `b.ge`
    {
        u.deadStateFrames -= 1;  // 0x1bb10e8 `str w8,[x19,#0xf34]`, then the shared tail at 0x1bb1300
        return;
    }
    // 0x1bb0e98 tests the byte `+0xfc0`, which `initDead` 0x1bbca20 raises with `+0xfc4` only for a unit carrying
    // effect slot 0x15; the host fields neither, so it reads clear and 0x1bb0ea0's `getMyParty` arm is the skip.
    if (u.armFlagFC0 != 0)
    {
        getMyParty();
        return;  // 0x1bb0ec0: the tail, with the state untouched
    }
    // 0x1bb1148-0x1bb115c: vcall slot 276, compared against 1; only a 1 resets the reserve before the drop.
    if (targetedMovePosition(u) == 1)
        resetReserveCmd(u.slot);        // 0x1bb1164 `ldr w1,[x19,#0x350]` = `getPartyPosition` 0x1bc515c, as `u.slot`
    changeState(u, state, 0xe, false);  // 0x1bb1174 `mov w1,#0xe` -> the tail at 0x1bb12f4
}

void changeTurn(BattleUnitState& u, BattleState& /*state*/)
{
    u.armFlagE80 = 0;  // 0x1bb03fc `strb wzr,[x0,#0xe80]` -- the turn boundary's flag clear
    // 0x1bb03dc-0x1bb04f8: fourteen more stores, three list drains, slots 292/377 and the `+0xfe0` `std::map` --
    // every one of them on a field this host does not carry (the header lists them).
    reportUnported("BattleUnit::changeTurn (the remaining stores and drains)", "0x1bb03e8");
}

/** 0x1bb4b04-0x1bb4d48, `checkCounterAttack`'s RAISING arm: drain `+0xfb8` and clear `+0x340`, take the queue's FIRST
 *  entry, drop it uncast when its target is state 0xe, else resolve the act type to a row and build the skill. */
void counterSkillArm(BattleUnitState& u, BattleState& state)
{
    // 0x1bb4b04-0x1bb4b44: each countered unit's own `+0xf90` array, then `+0xfb8` itself.
    for (const auto& t : u.counteredTargets)
        counterTargetDrain(t);
    u.counteredTargets.clear();  // 0x1bb4b44 `bl __Array::removeAllObjects` on `+0xfb8`
    u.rawQword0x340 = 0;         // 0x1bb4b4c `str xzr,[x19,#0x340]`
    // 0x1bb4b48-0x1bb4b68: the queue's element 0 with no count test of its own (the caller's guard is 0x1bb49ec), then
    // that entry's `getTargetUnit()` (vtable slot 4) -- the unit the counter is aimed at.
    if (u.pendingCounters.empty())
        return;
    const battleCounter::CounterAttackData& entry = u.pendingCounters.front();
    const BattleUnitState* target                 = unitAt(state, entry.targetEnemy, entry.targetSlot);
    // 0x1bb4b6c-0x1bb4b74: a target already erased lands on the consume at 0x1bb4d2c with NO raise. The client reads
    // its pointer unguarded; null is the host's own case for a pair no vector holds.
    if (target == nullptr || target->state == 0xe)
    {
        consumeCounterEntry(u);  // 0x1bb4d2c-0x1bb4d48
        return;
    }
    u.counteredTargets.emplace_back(entry.targetEnemy, entry.targetSlot);  // 0x1bb4b80 `addObject(+0xfb8, target)`
    u.actionType = 0;                                                      // 0x1bb4b88 `str wzr,[x19,#0x330]`
    // 0x1bb4b8c-0x1bb4c94: slot 12 `getActType()` picks the dictionary -- magic 2, ability 3, monster skill 4 -- and
    // slot 14 `getSkillId()` is the key, so a row found sets the unit's action type to 2 / 3 / 8 (`w24`, -1 at 0x1bb4c0c).
    SkillEffectRow row;  // the client's `x22`: the record the dictionary answered, empty on a miss
    int builtType = -1;
    switch (entry.actType)
    {
    case 2:  // 0x1bb4ba4-0x1bb4bd0
        row       = counterMagicRow(entry.skillId);
        builtType = 2;
        break;
    case 3:  // 0x1bb4c10-0x1bb4c50
        row       = counterAbilityRow(entry.skillId);
        builtType = 3;
        break;
    case 4:  // 0x1bb4c58-0x1bb4c94
        row       = counterMonsterSkillRow(entry.skillId);
        builtType = 8;
        break;
    default:
        break;  // 0x1bb4c08 `mov x21,xzr ; mov w24,#-1`
    }
    // 0x1bb4c9c `cbz x22` skips BOTH the construction and the `+0x330` store, so an absent row arms the unit at
    // 0x1bb4cec with nothing to cast -- the client's own empty counter, reported here as a row miss.
    if (row.found)
        buildCounterSkill(u, builtType, row);
    else if (logx::once("counterrow:" + std::to_string(entry.actType) + ":" + std::to_string(entry.skillId)))
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   "COUNTER: the dictionary for act type " + std::to_string(entry.actType) +
                       " carries no row for this entry's skill id (0x1bb4c9c `cbz x22`), so the counter arms with "
                       "nothing to cast",
                   {{"logical", std::to_string(entry.skillId)}, {"kind", "mst_row"}, {"vma", "0x1bb4c9c"}});
    u.armFlagE80         = 1;                  // 0x1bb4cec the only raising site
    u.counterCoefficient = entry.coefficient;  // 0x1bb4cf4-0x1bb4d04: slot 6 `getCoefficient()`
    u.counterRefStatus   = entry.refStatus;    // 0x1bb4d08-0x1bb4d18: slot 16 `getRefStatus()`
    changeState(u, state, 5, false);           // 0x1bb4d1c-0x1bb4d28 `mov w1,#5`
    consumeCounterEntry(u);                    // 0x1bb4d48 -- ONE entry, so a second queued counter survives
}

void checkCounterAttack(BattleUnitState& u, BattleState& state)
{
    // The acceptance instrument: the client's measured sequence is `0,1,1,0` per counter (raise on call 1's exit,
    // clear on call 2's), so both edges log the state, the queue length and the `+0xe80` bit the APK probe records.
    const int queueAtEntry  = pendingCounterCount(u);
    const auto counterLeave = [&](const char* why) {
        logx::emit(logx::Cat::Battle, logx::Level::Info, "battle.counter", std::string("COUNTER: leave (") + why + ")",
                   {{"phase", "leave"},
                    {"why", why},
                    {"side", u.enemy ? "enemy" : "player"},
                    {"slot", std::to_string(u.slot)},
                    {"state", std::to_string(u.state)},
                    {"queue", std::to_string(pendingCounterCount(u))},
                    {"entry_queue", std::to_string(queueAtEntry)},
                    {"flag", u.armFlagE80 ? "1" : "0"},
                    {"skill", std::to_string(skillIdOf(u))}});
    };
    logx::emit(logx::Cat::Battle, logx::Level::Info, "battle.counter", "COUNTER: enter",
               {{"phase", "enter"},
                {"why", "check"},
                {"side", u.enemy ? "enemy" : "player"},
                {"slot", std::to_string(u.slot)},
                {"state", std::to_string(u.state)},
                {"queue", std::to_string(queueAtEntry)},
                {"entry_queue", std::to_string(queueAtEntry)},
                {"flag", u.armFlagE80 ? "1" : "0"},
                {"skill", std::to_string(skillIdOf(u))}});
    const auto& buffs = state.buffs(u.enemy, u.slot);  // `+0x600`, the list the two canBe* reads walk
    // 0x1bb49dc-0x1bb4a10, short-circuiting in the client's own order: a pending entry, a unit that can take and
    // give a hit, then the skill jump.
    if (pendingCounterCount(u) != 0 && BattleTurn::unitCanBeDamaged(u, buffs) && BattleTurn::unitCanBeMoved(u, buffs))
    {
        if (!skillJumpEnabled(u))  // 0x1bb4a0c/0x1bb4a10: `+0x4f8`, `tbz` -> 0x1bb4b04 on a DISABLED jump
        {
            counterSkillArm(u, state);  // 0x1bb4b04-0x1bb4d48: the raise, ending in its `changeState(5)`
            counterLeave("raise");
            return;
        }
        u.armFlagE80 = 0;     // 0x1bb4a20 `strb wzr,[x19,#0xe80]`, then `b` to the epilogue at 0x1bb4a70
        counterListClear(u);  // 0x1bb4a80 `removeAllObjects` -- this path DOES drop every entry
        counterLeave("jump-enabled");
        return;
    }
    u.armFlagE80 = 0;  // 0x1bb4a34 `strb wzr` -- every remaining path clears before the 0xb dispatch
    // 0x1bb4a4c-0x1bb4a58: an absent `+0xa50`, or its `+0x4d` byte set, also sends the unit to 0xb.
    if ((BattleTurn::unitCanBeDamaged(u, buffs) && BattleTurn::unitCanBeMoved(u, buffs)) || !u.battleStartActive ||
        activeParamArmed())
    {
        changeState(u, state, 0xb, false);  // 0x1bb4a68 `mov w1,#0xb`
        counterListClear(u);                // 0x1bb4a6c -> the same 0x1bb4a80 `removeAllObjects` epilogue
        counterLeave("state-0xb");
        return;
    }
    // 0x1bb4a84-0x1bb4b00: `changeState(5)` or `(7)` off the count at `+0x618` and `+0x4cc == 5`, then either the
    // state-0xe anime pair (0x1bb4ac4-0x1bb4b00) or the reserveCmd checkDying gate at 0x1bb4bd4. No drain here.
    reportUnported("BattleUnit::checkCounterAttack (the +0xa50 arm)", "0x1bb4a84");
    counterLeave("a50-arm");
}

void initDead(BattleUnitState& u, BattleState& state)
{
    if (initDeadReentry(u))  // 0x1bbca48/0x1bbca4c: a set `+0xb28` leaves before anything is touched
        return;
    moraleBarCheckDeadUnit(u);  // 0x1bbca64-0x1bbca70, the singleton's guard at 0x1bbca50 in front
    u.deadStateFrames = 0;      // 0x1bbca74 `str wzr,[x19,#0xf34]` -- arm 0xd's countdown starts spent
    addUnitDeadLog(u);          // 0x1bbca84; the `+0x5bd` clear at 0x1bbca78 is a byte the host does not carry
    u.armFlagFC0 = 0;           // 0x1bbca90 `strb wzr,[x19,#0xfc0]`, BEFORE the lookup below
    // 0x1bbca88-0x1bbca94: `getObjectWithBuffID(0x15, +0x600)`, the same walk as `exist` 0x1b85640.
    if (!hasBuff(state, u, 0x15))
    {
        reportUnported("BattleUnit::initDead (the body after the buff test)", "0x1bbcafc");
        return;
    }
    u.armFlagFC0 = 1;  // 0x1bbcaa4 `strb w8,[x19,#0xfc0]` -- the only site that raises it
    // 0x1bbcaa8-0x1bbcab0 stores `getParam(0)` into `+0xfc4`, a field with no reader here; the other 397
    // instructions (drops, animes, effects over 59 callees) are the function's remainder.
    reportUnported("BattleUnit::initDead (the body after the buff-0x15 set)", "0x1bbcabc");
}

}  // namespace unitTick
