// BattleState -- the battle's own state: both parties and every unit's mutable per-battle fields, shaped from the
// client's `BattleState` + `BattleUnit`, never invented (every field names
// its counterpart). Built ONCE: `initializeChild` 0x1aefd94 -> `PlayerParty::entry` 0x1ae5bf4 ->
// `BattleCharacter::initialize` 0x1c229a0 -> `initializeStatus` 0x1c22a4c (`setHp` 0x1c236e4, `setMp` 0x1c236f8,
// the vitals from the INSTANCE); enemy `MonsterParty::entry` 0x1ae2308 -> `MonsterUnit::initialize` 0x1b63688
// (spawn HP/MP = MAX, 0x1b63e00). NOT here: parties/drops (`BattleManager`), field effects, per-mode flags, turn
// counters; no turn engine/AT/state machine yet; the buff lists are the greying pass's. HP is ALIM-CIPHERED in
// the client (`setHp` 0x1bc5114): OURS is a plain int, no observable.

#pragma once

#include "MainScene.h"  // the Axmol umbrella + the AX_PROBE_LINE selection (the project convention)

#include "BattleContent.h"    // the resolved battle content (the enemy party comes from the fixture)
#include "BattleBuffs.h"      // the status lists -- the client's `BattleUnitBuffList`, one per unit
#include "BattleCounter.h"    // `CounterAttackData`, the element of the counter queue at `+0x1088`
#include "BattlePassives.h"   // the client's passive list (`BattleUnitPassive`, the unit's `[+0x5f0]`)
#include "BattleUnitSkill.h"  // `battleSkill::BattleUnitSkill`, what `BattleUnit+0x620` holds

#include <array>
#include <string>
#include <utility>
#include <vector>

struct BattleInputs;  // BattleInputs.h -- the handover record this state is built from
class BattleUnitBuffList;

// A battle-start ability instance -- the client's `BattleUnit::TURN_WAIT_PARAMS` as the pre-turn queue uses it:
// built by `createBattleStartAbilityParamsList` 0x1bd3a04, consumed by `checkBattleStartAbility` 0x1bd3c20; the
// phase is `BattleStartQueue`, re-derived twice.
struct BattleStartParam
{
    int skillId = 0;    // +0x3c -- the passive's member skill id
    int param1  = 0;    // `BattlePassiveParam::getParam(1)` -> +0x4f
    int param2  = 0;    // `getParam(2)` -> +0x4e
    int chance  = 100;  // +0x4c -- the ctor default (`TURN_WAIT_PARAMS::TURN_WAIT_PARAMS` 0x1bcb290 stores
                        // 0x64 = 100); the arm step NEVER writes it. The drain rolls getRandom(1,100)
                        // against it, so only an authored value below 100 can fail.
    bool armed = true;  // +0x4d -- 1 as armed (`mov w27,#1` at 0x1bd3ad4). The drain skips an instance
                        // whose flag is 0; nothing in this host clears it except a fire, which pops it.
    int armOrder = 0;   // 0-based order it was appended in -- the LIFO evidence the trace prints
};

struct BattleUnitState
{
    // IDENTITY -- set once, at the battle config.
    int slot   = 0;  // 1-based within its party (the client's slot / `unit_panelN` order)
    bool enemy = false;
    int unitId = 0;  // player: the UNIT id;  enemy: the **MonsterPartId** (the client's battle id)
    // The save's identity for THIS copy (`og2GHy49`) and the client's leader flag (the deck row's memberType 0).
    long long instanceId = 0;
    bool leader          = false;
    int memberType       = -1;  // the deck row's RAW value, kept beside `leader`: 0 is the leader, other values
                                // are not ours to guess (a header assertion compares it with the client's)
    // The BREAK POINT counter (`getBp` 0x1b5f8b8): 0 = BROKEN, which `decHp` 0x1bd17bc sets and `decStateTurn`
    // 0x1bb0308 restores via `getMaxBp()`. -1 = not carried -- the initial value is a server-sent table row.
    int bp = -1;
    // `outside_field`'s three inputs, each one byte in the client: `getAttracted` `+0xa80` (setter `0x1b60ff4`),
    // `BattleUnitSkillJump::isEnable` (`[+0x4f8]->+0x21`), and `isTargetSelect` `+0xf38` (`0x1bab838`, cleared by
    // `initParam` 0x1b8e670 and set by `procCommand` 0x1b93768 = `unitTick::procCommandTargetSelect`).
    bool attracted    = false;
    bool skillJump    = false;
    bool targetSelect = false;
    // `+0x938` max / `+0x93c` count / `+0x940` turn-action count (`getTurnActionCount` 0x1b60a48). `initTurn`
    // 0x1ba9f6c writes the rodata pair (1,0) at 0x2f41c40 and zeroes +0x940; `loopAction` bumps count and
    // turnActionCount together, and every unit class overrides `initTurnChild` (slot 0x1e0) to redraw the max.
    int maxActionCount  = 1;
    int actionCount     = 0;
    int turnActionCount = 0;
    // The enemy's ART id -- the dictionary MonsterId, a DIFFERENT space from the part id above, joined by
    // `MonsterMstList` (which our tables do not carry; the fixture holds both and the run checks them).
    int artId = 0;
    // The enemy's passive-set key (`MonsterPartsMst+0x68` `jmKe42Yg`), carried so the assignment can resolve the
    // authentic passives after the spawn; 0 for the tutorial monsters.
    int passiveSetId = 0;
    // The enemy death animation, `3t7pZM5V` / `BattleGroupMst+0x4c` on the group-MEMBER row ->
    // `setDeadEffectType` (+0x11f4) -> `deadFadeOut` 0x1b6a6b0: 0 = a short fade · 1 = a larger shaking fade ·
    // 2 = `deadFadeoutBoss()`. SERVER-SENT per encounter, not a monster property.
    int deadEffect = 0;
    // The dummy flag -- `isDmgRankTarget()` is a VIRTUAL (slot 457): base 0x1bf4f3c -> 0, `DmgRankMonsterUnit`
    // 0x1c321b8 -> 1; its ONLY caller is `decHp(DamageData*)` 0x1bd0768 at 0x1bd12a8, whose 0x1bd12c0 branch
    // zeroes the HP subtraction (the counters still take it). `autoCmdInput` 0x1c32188 · `isBattleEnd` 0x1aef4a8.
    bool dmgRankTarget = false;
    // The unit's own tribe id list (`UnitMst+0xb8` via the unit index), the passive tribe-stat term's membership
    // rule (`isTribe`). Empty = no data.
    std::string tribeCsv;
    // The monster's `G5HbL0vM` gate string (`changeDamageWithCalculationFormula`); empty = none. The retired
    // pre-2021 "New Damage Formula" -- DMG-034 carries the grammar and the history.
    std::string damageFormula;
    // The parts row's element-resist list (`hn42BL3Q`, index 0 = element 1) and its `id:percent`
    // special-resist map (`tPh7ue1c`) -- the two strings `calcDamageResist` consumes. Empty for a player.
    std::string elemResist;
    std::string damageResists;
    // `UnitMst+0x210` -- the NV type. `UnitMst::isNvp()` 0x1cf9308 is exactly `nvType == 2`, and the stat-up
    // getters' tail CAPS the total at `isNvp ? 600 : 400` (0x1c1aba0-bc).
    int nvType = 0;
    std::string name;
    int level = 0;  // player: `UnitInfoBase::getLv()`; enemy: `MonsterPartsMst`'s level field
    // `BattleUnit::getUnitLimitExLv()` 0x1bec70c reads `+0x370`; the player's value is the instance's
    // `UnitInfoBase::getLimitExLvNum()` (`+0x2ac`). The formula's level term is `1 + (level + limitExLv)/100`;
    // enemies carry 0.
    int limitExLv = 0;
    // The LB identity -- the master's burst id and the instance's LB level. Both are needed by the ACTION (its
    // coefficient comes from `F_LIMITBURST_LV_MST` at this level) and by the GAUGE (its cost is the level row's
    // `T3Zcf40Q`). Enemies carry 0 (no burst). `inst.lbLv` is `UnitInfoBase::getLimitBurstLv()` 0x1968080.
    int lbId    = 0;
    int lbLevel = 0;
    // The LB gauge value -- `BattleUnit+0x6fc`, `getLbp()` 0x1b5f910: an `alim::cipher_value<int>` in the client,
    // a plain int here. `lbpMax` is the burst's COST (`F_LIMITBURST_LV_MST`'s `T3Zcf40Q`: 1400 at Lv1, +50/level;
    // which of the two ints is the client's `setCost` is open). 0 = no burst row -- the gauge stays empty.
    int lbp    = 0;
    int lbpMax = 0;
    // The per-record drop-check count -- the attacker's own `UnitMst+0x170` (`DjNRx0d6`; our party 6/3/4/3/6/1).
    // `DamageData::update` 0x1b2d010 rolls this many checks per damage instance for a category-1 hit; the count
    // is on the ATTACKER, so only a player's value is used (the drop gate requires a player action unit).
    int dropCheckCnt = 0;
    // The per-enemy LB-crystal budget -- `MonsterPartsMst::getLbDropLimit()` at `mst+0x1c0`, copied into
    // `BattleUnit+0x990`; `+0x9a0` counts the drops; `isDropLbCrystal` requires `rest >= 1 && count < 20`.
    // `+0x9a0` is PER BATTLE: only `decLbCrystalRest` writes it; no setter caller, no per-turn reset.
    int lbDropped = 0;
    /** `BattleUnit::isFullLbp()` 0x1bd8f08 -- `lbp >= getLimitBurstCost()`. */
    bool lbFull() const { return lbpMax > 0 && lbp >= lbpMax; }
    // VITALS -- the mutable fields damage and healing write. `hpMax`/`mpMax` are the client's
    // `getTotalMaxHp` `0x1ba9760` / `getTotalMaxMp` `0x1bcafec`.
    long long hp    = 0;
    long long hpMax = 0;
    int mp          = 0;
    int mpMax       = 0;
    // The damage counter -- `BattleUnit+0x9b8`, `get/setTotalDamage()` 0x1b60c28/0x1b60c30, written by
    // `decHp(DamageData*)` 0x1bd0768 (0x1bd12ac-0x1bd12dc) from `checkBarrierEx`'s 0x1bd10b4-0x1bd10bc remainder,
    // saturating: damage RECEIVED; persisted 0x1bfa39c/0x1c0838c (0x1bfbdc8/0x1c08694); KO log `addKoLog`.
    long long totalDamage = 0;
    // The turn counter -- `BattleUnit+0xaa8`, `get/setTurnTotalDamage()` 0x1b61068/0x1b61070: the SAME
    // `decHp(DamageData*)` block as `totalDamage` (0x1bd12b0-0x1bd12e4), same clamped value, saturating, damage
    // RECEIVED, zeroed by `exitTurn` 0x1baf898 after the turn's own readers ran.
    long long turnTotalDamage = 0;
    // `+0x958` (`getTurnAttackDamage` 0x1b60ac4, `ldr x0,[x0,#0x958]`), same `decHp` block
    // (0x1bd0818-0x1bd0820), **category-1 only**, plain add, RECEIVED, zeroed by `exitTurn` 0x1baf894. Its consumer
    // is the AI's `before_turn_hit_attack` arm (0x1be2dcc): `p == 0 ? v == 0 : p == 1 ? v > 0 : false`.
    long long turnAttackDamage = 0;
    // The four base stats (slots 0xf70/f80/f90/fa0) are SERVED in the client, derived here from the level curve.
    long long atk = 0;
    long long def = 0;
    long long mag = 0;
    long long spr = 0;
    // The four BASES the buff percent is applied to -- `getTotalUnitAtk` 0x1bd5068 takes vcall +0x8f0 = `getAtk()`
    // (`BattleCharacter::getAtk` 0x1c28564 / `MonsterUnit::getAtk` 0x1b65f74) and adds the result to the running
    // total above, which already carries the equipment flats; the percent never applies to that total.
    long long atkBase = 0;
    long long defBase = 0;
    long long magBase = 0;
    long long sprBase = 0;
    // The BROKEN form's four bases (`MonsterPartsBreakMst` at `MonsterUnit+0x1158`; `getAtk` 0x1b65f74 chooses it
    // while `isBreak()`). `broken` is the state; `hasBreak` says the row was loaded. A missing row keeps the normal
    // bases and the break path says so -- the host never invents a broken form.
    bool broken        = false;
    bool hasBreak      = false;
    long long breakAtk = 0, breakDef = 0, breakMag = 0, breakSpr = 0;
    // `BattleUnitBadStateList` (the client's own list, separate from buffs). Disease (id 7) is the one with a
    // damage-relevant term: all four `getTotalUnit*` subtract 10.0 from the percent pile while it is present.
    std::vector<int> badStates;
    bool hasBadState(int id) const
    {
        for (int v : badStates)
            if (v == id)
                return true;
        return false;
    }
    // The EQUIPMENT FLAT per stat -- added OUTSIDE `getTotalUnitAtk`: the damage path builds `E` from the equipped
    // items and calls `getTotalAtkWithEquipAtk(E)` (0x1bcbf60..0x1bcc040), the two equip percents applying to THIS
    // value alone (DMG-049: `201 + 140 + 321 + 210 = 872`) = the own-stat total minus its base.
    long long atkEquip = 0;
    long long defEquip = 0;
    long long magEquip = 0;
    long long sprEquip = 0;
    // The two equip PERCENTS the client folds on the ATK flat (`getOneHandOrTwoHandsStatsuUpPer(3,1)` then
    // `getDualWieldStatusupPer(3,1)`), resolved once at battle start from the loaded passive list. DEF/MAG/SPR
    // take only the list-99 term in the client, which this build does not evaluate -- see BattlePassives.h.
    int atkEquipPer  = 0;
    int atkEquipPer2 = 0;
    // The same pair for the VITALS, whose totals `getTotalMaxHp`/`getTotalMaxMp` 0x1ba9760/0x1bcafec compute the
    // same way (percent on `getMaxHp()`/`getMaxMp()` + the running total + a flat -- ids 49/50 for HP, 51/52 for
    // MP). `hpTotalNoBuff`/`mpTotalNoBuff` are the built totals, kept so a buff can be re-applied.
    long long hpBase        = 0;
    long long mpBase        = 0;
    long long hpTotalNoBuff = 0;
    long long mpTotalNoBuff = 0;
    // The enemy's own config, carried and not executed. The client reads these from the same `MonsterPartsMst` row
    // the stats come from; the AI/skill execution that consumes them is the turn engine's. `partsNum` is the
    // client's `6Yc4RkdM`: 1 = the body, 2..N the limbs, each parts row its own battle unit.
    int partsNum = 0;
    // `BattleUnit+0x440` (`getDispOrder` 0x1b5f7ac / `setDispOrder` slot 0xeb8): the party's 0-based display index.
    // The AI's `disp_order:<n>` search compares it to the term's param.
    int dispOrder = 0;
    // The monster's own basic attack -- what an `attack` action on an enemy side plays and schedules. Carried on the
    // state because it is per-unit data an action needs, exactly as the player's own attack record is fetched from
    // `F_UNIT_MST` by unit id.
    std::string attackEffectFrame;  // `MonsterPartsMst`'s `5A8SmwyC`
    std::string attackDamageFrame;  // ... and its `a9DvZ70c`
    // ... and its MOVE data: the same two tokens a player's row carries, so the actor registration reads them the
    // same way. Type 0/4 = the client's own no-move veto.
    int attackMoveType = 1;
    int moveSpeed      = 0;
    std::string moveOffset;
    std::string aiId;    // `8a6gAwN9` -- a STRING in the client (Belmodar's carries its part id)
    int skillSetId = 0;  // `A5x02C6a` -> `F_MONSTER_SKILL_SET_MST`
    // The AI's per-row records -- the client's `[unit+0x638]`, 0x38-byte `{AIMst*, count, lastTurn}` entries.
    // `addAIExecuteList` 0x1be89cc creates or updates one on commit and does NOT gate: the `limited_act` /
    // `turn_act` terms read these. Keyed here by row index in the aiId's list (stable, so the identity holds).
    struct AiRecord
    {
        int rowIndex = 0;
        int count    = 0;
        int lastTurn = 0;
    };
    std::vector<AiRecord> aiRecords;
    std::vector<int> skills;
    // ONE 185-int block (`clearAllAiFlgs` 0x1b8db9c memsets 0x2e4 at `+0xb38`), read through four VIEWS at int
    // offsets 0 flags · 19 timers · 24 counters · 35 flags2 · 124 their counters -- so a row's `(slot,value)` write
    // and a term's read hit the same memory (slot 26 = block[25] = `flg_cntup_*:1`, slot 21 = timer 1).
    std::array<int, 185> aiFlags{};
    // `BattleUnit+0xe98`: the unit's recent ACTION TYPES (`initAction` 0x1bbb978 appends `+0x330`). The AI's
    // `before_turn_mg/sm/attack/ab/lb` terms scan it for 2/4/0/3/6 -- i.e. "how did the players hit me since my last
    // turn".
    std::vector<int> actionTypes;
    // `BattleUnit+0x1108`: the RECEIVED-action list (`BattleUnit::ReceivedActionInfo`, appended by
    // `addReceivedActionInfo` 0x1bca790, cleared by `removeReceivedActionInfoList` at `exitTurn`). The fine
    // `before_turn_<family>_<kind>` terms scan it for (actionType, skillType).
    struct ReceivedAction
    {
        int type = 0;  // the action's `+0x330` family (0 attack · 2 magic · 3 special · 4 beast · 5 item · 6 LB)
        int kind = 0;  // the skill's `skillType` (1 attack · 3 heal · 4 support; 0 = not recorded yet)
        long long skillId = 0;
    };
    std::vector<ReceivedAction> receivedActions;  // the writer: docs/decompiled/BattleUnit__addReceivedActionInfo.c
    // `BattleUnit+0x1110`: the RECEIVED-DAMAGE list (`ReceivedDamageInfo`, created by `setDamage` ->
    // `addReceivedDamageInfo` 0x1bcebd8; the five call sites pass damage type 1 = physical / 2 = magic). The
    // `physics_*`/`magic_*` terms scan it for the damage type and an element bit.
    struct ReceivedDamage
    {
        int damageType = 0;  // 1 = physical, 2 = magic (the `setDamage` call sites' constant)
        int elemMask   = 0;  // bit i+1 = element i+1 (fire..dark), from the skill's `Jn6BbR2P` CSV
        // `ReceivedDamageInfo::getActionType()` (vtable slot 12, `+0x4c`) -- the issuing action's type, and the
        // `_lb` element arms require it to be 6: 0 attack · 1 guard · 2 magic · 3 special · 4 beast · 5 item · 6 limit.
        int actionType = 0;
        // `ReceivedDamageInfo::getSkillDmgType()` (vtable slot 14, `+0x50`) BEFORE `getCalcDmgType` expands 3 -> 1,2:
        // the `physics_and_magic_elem_*` arms test it against 3, so the expanded `damageType` cannot answer them.
        int skillDmgType = 0;
    };
    std::vector<ReceivedDamage> receivedDamages;  // the writer: docs/decompiled/BattleUnit__addReceivedDamageInfo.c
    // `BattleUnit+0x1088`: the COUNTER-ATTACK queue, an array of `CounterAttackData` the ctor stores at 0x1b8cbf0 and
    // the dtor releases at 0x1b8ddf0. Appended at `setDamage` 0x1bac910 (battleCounter.h); read by `checkCounterAttack`
    // 0x1bb49dc and drained at 0x1bb4a80 (all) / 0x1bb4d48 (the consumed one -- several entries coexist, measured).
    std::vector<battleCounter::CounterAttackData> pendingCounters;
    // `BattleUnit+0x620`'s skill list (a `__Array` of `BattleUnitSkill`) and `+0x358`, the LIVE skill: an index
    // here, a pointer in the client. The counter's raise writes both (0x1bb4cd8, 0x1bb4ce4); `skills` above is a
    // DIFFERENT list -- a monster skill SET's ids (`F_MONSTER_SKILL_SET_MST`), as ints.
    std::vector<battleSkill::BattleUnitSkill> skillInstances;
    int liveSkill = -1;  // -1 = nothing at `+0x358`, which `getSkillID` 0x1b6f368 cannot be asked about
    // The turn's state. `reserveCmd` is `BattleUnit+0xe38` (writer `setReserveCmdID` `0x1bedbfc`, cleared in
    // `initParam` `0x1b8e770`): 0 attack · 1 guard · 2 magic · 3 special · 4 beast · 5 item · 6 limit. `acted` is
    // the per-turn action spent -- `+0x93c`/`+0x940`, and which one the panel reads is NOT ESTABLISHED.
    int reserveCmd = 0;
    bool acted     = false;
    // `BattleUnit+0x3ad` (`isGuard`): set by `initAction`'s case-1 arm (0x1bbbae0), cleared by `initTurn`
    // 0x1ba9f64, so a guard lasts until the unit's next turn. Action type 1 IS the guard -- that arm tests passive
    // 28 「ぼうぎょでHP回復」 and case 0 tests proc 44 「たたかう攻撃回数アップ」. Read by `getDamageDecList`'s 50 %.
    bool guarding = false;
    // The remembered command pair -- TWO per unit: `PlayerUnit+0x128c` (the last, `getLastCmdId` 0x1c373b8) and
    // `PlayerUnit+0x6bc` (the original, `getOriginalLastCmdId` 0x1c373f0); the getter returns the ORIGINAL when
    // `isBattleRepeatOff()` 0x1d5c0a0 (`PROBE_BATTLE_REPEAT_OFF`); the skill-id half `+0x1290`/`+0xa18` NOT carried.
    int lastCmd     = 0;  // `+0x128c`; 0 is ATTACK, which is also the field's zero value on a fresh unit
    int originalCmd = 0;  // `+0x6bc`; 0 = attack until a previous battle's repeat save lands here
    // The action status' attack-revise pair -- `BattleActionStatus`' `getReviseAtkAdd`/`getReviseAtkPer`
    // (0x1b7cb7c/0x1b7cb8c), read by `getTotalUnitAtk` at 0x1bd4eac-0x1bd4ecc: the ADD is a flat on the stat total,
    // the PER joins the buff percents' float accumulator. pt=21's arm 0x1b924c4 writes both, past 0x1bd4ea0's gates.
    float reviseAtkPer = 0.0f;
    float reviseAtkAdd = 0.0f;
    // `BattleActionStatus::setReviseDamagePer(float)` 0x1b7cbec / `getReviseDamagePer` -- the action status'
    // own DAMAGE percentage, applied additively by the formula (`d += calcPercent(d, per)`, DamageCalc.cpp), so
    // it is a different term from the two above even though all three live on the same object.
    float reviseDamagePer = 0.0f;
    // `BattleActionStatus::getReviseCritical` 0x1b7cbac = `ldr s0,[x0,#0x30]` -- the action-status field the
    // crit chance adds to its 10.0f base (`BattleUnit::getTotalCriticalPer` 0x1bc6b14).
    float reviseCritical = 0.0f;
    // `getReviseDefDownPer()` (0x1b7cecc, the object's `+0x98`), which `getIgnoreDefPer()` **forwards to**
    // (0x1beec3c: `[[this+0x5e0]]->vtable[+0x90]`); the formula's `ignoreDefPer` is that value, not a unit field
    // (the const overload 0x1b60a18 reads `+0x934`, a different thing).
    int reviseDefDownPer = 0;
    // `isIgnoreDef()`'s only live source: the byte at `BattleUnit+0xe8c`, which ONE arm sets before its
    // `calcAttack` -- **pt=21's** (0x1b924c4; `strb w8,[x22,#0xe8c]` at 0x1b92520-28) -- so that action takes the
    // formula's INVERSE branch (`def += per%`, every other path `def -= per%`); other writers clear it (0x1b9bff8).
    bool ignoreDefAction = false;
    // `getIgnoreMdefPer` -- the const getter at 0x1b60a08, which `calcMagic` calls virtually (slot vptr+0x11f0, no
    // non-const overload): `[unit+0x930]`. Its only writer is `procCommand`'s arm (0x1b96a88, clears 0x1b96b34 /
    // 0x1b9bf94) -- a scripted parameter, not a buff -- so nothing sets it yet; `PROBE_REVISE`'s fifth field can.
    int ignoreMdefPer = 0;
    // Placement -- the field anchor (the feet, `unit_dot<N>`'s bottom-centre). The client keeps current, home and
    // active pairs; this host's movement still owns its own `home`, so one pair is kept here until they merge.
    ax::Vec2 home{0.0f, 0.0f};

    // The pre-turn queue -- the unit's battle-start instances, APPENDED in arm order and consumed TAIL-FIRST by
    // `BattleStartQueue`. Empty until armed (the fixture is the host's arm source until the real passive list
    // exists). `battleStartActive` MODELS the active-param pointer `+0xa50` -- BattleStartQueue.h's STAGED note.
    std::vector<BattleStartParam> battleStart;
    // The equipment terms the damage path reads, resolved at the handover (BattleInputs) -- no save re-read:
    // the ranged weapon's fluctuation pair, the equip elements (1..8, `Jn6BbR2P`) and the hands' categories
    // (`getEquipWeaponCategory` 0x1c2c220; `getEquipDamageChangePer` 0x1c14990 is the buff fold).
    bool hasWeaponRange = false;
    int weaponRangeLo   = 0;
    int weaponRangeHi   = 0;
    std::vector<int> equipElements;
    std::vector<int> handCategories;
    bool battleStartActive = false;
    // The passive instances (the client's `BattleUnitPassive`, the unit's `[+0x5f0]`) -- the model the formula's
    // coefficient gate, its element lists and its break pair read. Loaded from the authored fixture (see
    // BattlePassives.h); the generated content carries no passive column yet.
    BattleUnitPassiveList passives;
    // The resist snapshot (the getTotal* ladders' non-passive terms, resolved at the handover): own-master
    // arrays, equip+VC sums, beast sums and the death term. Zero = absent. Enemy own terms read the
    // UNBROKEN parts row only -- the broken form's resists are not carried (divergence, named).
    int ownElemResist[8]       = {};  // element 1..8 -> index elem-1 (player: UnitMst; enemy: parts row)
    int ownStatusResist[9]     = {};  // bad-state id 1..9 -> index id-1 through the map gate (id 9 reads 0)
    int equipVcElemResist[8]   = {};  // equip + vision-card element sums (the ladder's equipVc term)
    int equipVcStatusResist[9] = {};  // equip + VC status sums by bad-state id (index id-1)
    int beastElemResist[8]     = {};  // linked-beast element sums (slot 194)
    int beastStatusResist[9]   = {};  // linked-beast status sums by getter index (slot 195, direct)
    int deathResistTerm        = 0;   // equip + VC death shorts, uncapped (the death total caps at 100)
    // The two fields the battle-start path writes on a fire: the unit STATE (the client's +0x310,
    // `changeState` 0x1b8f0c8) and the ACTION TYPE (its +0x330, `getActionType` 0x1bc4a74 -- NOT an "AT"; the
    // client has no such stat). The DEATH path writes `state`: 0xd in `initDead` 0x1bbca20, 0xe in `loopDead`.
    int state      = 0;
    int actionType = 0;
    // `BattleUnit+0x3a8` -- the INPUT counter, bumped once per `autoCmdInput` 0x1bbf7ac (its first body statement).
    // Not the per-turn action count (`+0x93c`/`+0x940`, above): this one counts how many times the state machine has
    // asked the unit for input, so it rises across a turn's repeated idle re-entries.
    int inputCount = 0;
    // The monster parts row's action budget, `minActCnt` `+0x2d8` / `maxActCnt` `+0x2d4`, MEASURED from the client
    // (unkeyed columns). 0 = unmeasured, and `initTurnChild` then leaves `maxActionCount` at its `initTurn` value.
    int actMin = 0, actMax = 0;
    // `[[+0xe58]+8]` -- the per-unit xorshift128 state (`FUN_1f44618`), four words in the client's own order
    // `w,x,y,z` (BattleRandom.cpp). The client seeds it where we cannot read, so the host seeds it per (side, slot)
    // and declares that seed a stand-in.
    unsigned rngState[4] = {0, 0, 0, 0};
    // The state arms' own countdowns and flags, read by `update`'s arms 0x9 and 0xd. `+0xe94` shares the turn-start
    // clear at 0x1baa114; the other three name their writers on their own line.
    int armFrames0xe94       = 0;  // `+0xe94` -- arm 0x9's first countdown, the high half of the 0x1baa114 store
    unsigned char armFlagE80 = 0;  // `+0xe80` -- arm 0x9's flag: on, it leaves for state 0x14; cleared 0x1bb03fc
    int armFrames0xe44       = 0;  // `+0xe44` -- arm 0x9's second countdown; `changeState` arms 10 on entry to 9
    unsigned char armFlagFC0 = 0;  // `+0xfc0` -- arm 0xd: `initDead` clears it, then raises it for buff 0x15
    // The counter the unit is RAISING: the entry's `getCoefficient()` (slot 6) and `getRefStatus()` (slot 16), copied
    // at 0x1bb4cf4-0x1bb4d18 by `checkCounterAttack` 0x1bb49c8 just before its `changeState(5)`.
    int counterCoefficient = 0;
    int counterRefStatus   = 0;  // 1 on a fresh entry (0x1bcf704 stores `0x100000000` at +0x48)
    // `+0x340` -- the qword the same raise clears (0x1bb4b4c `str xzr`); nothing here reads it, so no meaning claimed.
    long long rawQword0x340 = 0;
    // `BattleUnit+0xfb8` -- the units this one has countered, appended at 0x1bb4b84 and drained at 0x1bb4b44 (also by
    // `changeTurn` 0x1bb03d0 and `loopAction` 0x1bb1a20). `(side, slot)` pairs, as the queue uses; each element's
    // own `+0xf90` array is drained with it and is not carried.
    std::vector<std::pair<bool, int>> counteredTargets;
    // `BattleUnit+0x8c8`, read (never written) by `autoCmdInput`'s first guard: with the unit NOT in state 0xe and
    // `isEscape()` false, a non-zero value makes it RETURN before touching anything. Its writer is unread -- carried
    // as a byte so the guard is faithful rather than assumed.
    unsigned char inputIssued = 0;
    // The pre-move WAIT countdown -- `BattleUnit+0x5d8`, `getActionWait()` (vcall 0xb78) stored by `initWait`
    // 0x1bbb0e0 and counted down by `loopWait` 0x1bb16a0 (`docs/rules.tsv` BT-062).
    int actionWait = 0;
    // `+0xe68` -- the state a unit resumes at when its return finishes; `loopBack` 0x1bb1fac tails `changeState`
    // with it.
    int resumeState = 0;
    // The move-before countdown -- `BattleUnit+0xe4c`, stored 10 by `initMoveBefore` 0x1bbf8bc for a
    // `BattleCharacter` and counted down by the state-5 arm 0x1bb1120 (`docs/rules.tsv` BT-062). No writer here.
    int moveBeforeFrames = 0;
    // `BattleUnit+0xe90` -- the low half of the pair `initTurn` clears at 0x1baa114, counted down by arm 0x5
    // (0x1bb0f74). Only that clear and decrements write it: no battle-time meaning.
    int rawInt0xe90 = 0;
    // The four words `BattleUnit::initTurn` 0x1ba9eac's state guards read: `+0xfe8` 0x1ba9f24, `+0x578` 0x1baa0a8,
    // `+0xf3c` 0x1baa550 and the byte `+0x57e` 0x1baa0a0. `+0xf3c` is written by `procCommand` 0x1b9377c (the
    // target-select arm); `+0x57e` only by `parseSuspendUnitStatusStr` 0x1c0a070, on restore, so its guard is folded.
    int rawInt0xfe8            = 0;
    int rawInt0x578            = 0;
    int rawInt0xf3c            = 0;
    unsigned char rawByte0x57e = 0;
    unsigned char rawByte0x576 = 0;  // its pair, the same single writer 0x1c09af4 -- restore-only, 0 when live
    // Bytes the client only tests or only writes, so no meaning is claimed: `+0x9a7` (its one writer 0x1b60bec is
    // the battle-repeat path's, so `loopWait` folds the zero), `+0x103c` (`loopWait`), `+0x50c` (`loopBack`).
    unsigned char rawByte0x9a7  = 0;
    unsigned char rawByte0x50c  = 0;
    unsigned char rawByte0x103c = 0;
    // `+0x955` is NAMED: `getEscapeFinishFlg`/`setEscapeFinishFlg` 0x1b60ab0/0x1b60ab8; `loopEscape` raises it at
    // 0x1bb22e4, and `isEndAction` 0x1bc5b78, `isEscape` 0x1bd2800 and the counter filter 0x1bac778 read it. Its
    // pair `+0x954` (`getEscapeReadyFlg` 0x1b60a9c) is vtable-slot-593-set, so `unitTick` answers it as a stand-in.
    unsigned char escapeFinishFlg = 0;
    // `BattleUnit+0x4a0..0x4bb` -- the block `autoCmdInput` CLEARS when buff 0x35 / bad state 6 blocks the AI: it
    // copies the qword at +0x00 to +0x08 and zeroes the halfword at +0x18 and the byte at +0x1a. The contents' meaning
    // is unread, so the block is carried as raw bytes; the CLEAR is the part the client's behaviour needs.
    unsigned char commandBlock[0x1c] = {};

    bool alive() const { return hp > 0; }
    // `+0xfa0` -- frames since bad state 8 landed: `setBadState` 0x1bb8e48 zeroes it, `BattleUnit::update`
    // 0x1bb1384 increments it while held. `isEndBattle` 0x1bd44a8 ends a dead BATTLE CHARACTER at `> 0x78`;
    // that arm is `isBattleCharacter()`'s, so no enemy reads this field.
    int badStateFrames = 0;
    // `+0xf34` -- the state-0xd countdown: `initDead` zeroes it (0x3c when the unit carries effect slot 0x15)
    // and `loopDead` 0x1bb2e8c decrements it; the unit enters 0xe when it goes negative.
    int deadStateFrames = 0;
};

/**
 * `getWeaponFluctuation` 0x1bd5ed8 -- the `weapon` term: the FIRST equipped item with a range (`byte[item+0xd8]`
 * ==1; our `hitRange` (`u2I6pR9T`, "min,max": 513 at `110,120`, 465 at `105,125`, non-weapons empty) gives
 * `min + rand % (max-min+1)`, else **100**; the jump-both-hands combine (`mov w0,#100; ret`) is a no-op we omit.
 */
float weaponFluctuation(const BattleUnitState& u);

/**
 * The attacker's element mask -- the half of `getActElemsCsv` 0x1befbf4 this host can source, as the INDICES (1..8)
 * the resist getters take: the EQUIPMENT column (`Jn6BbR2P`, eight flags, position i = element i+1) and the buff
 * list's `getAddElements` (ids 86+e); the live skill's own CSV (`SkillMstBase+0x150`) is named, not approximated.
 */
std::vector<int> elementMaskOf(const BattleUnitState& u, const BattleUnitBuffList& buffs);

/**
 * `getEquipDamageChangePer(BattleUnit* attacker)` 0x1c14990 -- the formula's `equipDamageChangePer` (target slot
 * 0xce0): an integer MEAN over the attacker's first two weapon categories (its hands), the target's buff list
 * adding `getEquipDamageUp/Down(cat)`; ÷count when >= 2, else 0, signed. Host slots 1..6 keep the client's order.
 */
int equipDamageChangePer(const BattleUnitState& attacker, const BattleUnitBuffList& targetBuffs);

/**
 * The battle's configuration -- the client's `BattleState` identity block, filled ONCE before anything renders and
 * never mutated by a view. A SINGLETON (`shared()` 0x1c3ae9c) whose slots 2..80 are these getter/setter pairs;
 * Each offset is named field by field; the rest of the map (parties, drops, field effects, counters) is others'.
 */
struct BattleSetup
{
    int missionId = 0;  // `+0xb8` `getMissionId()` -- the MissionMst id (a server mission instance)
    int phase     = 0;  // the `MissionPhaseMst` key the content row names; no BattleState field of its own
    // The `BattleGroupMst` our content is keyed by (the string `2fY1IomW`) and its NUMERIC key (`+0x70`
    // `getBattleGroupID()`). Both are kept because the client's field is the number and our content's is the
    // string; a reader must be able to see which one it has.
    std::string battleGroupKey;
    int battleGroupId = 0;
    // The battle-flow script: the client's `+0xf4` is a numeric id; our content row carries the STRING
    // `V2mCH5UR`. Carried, not executed (the script machine is unbuilt).
    std::string battleScriptKey;
    int battleScriptId = 0;
    int battleBgId     = 0;  // `+0x6c` `getBattleBgID()`
    // The content row's `YS9kfCX7`; the client resolves the id to a cue NAME and stores that at `+0x88`
    // (`getActiveBgm`). The host has the id, not the resolution, so the field is named for what it holds.
    int battleBgmId        = 0;
    int battleNum          = 1;      // `+0x7c` `getBattleNum()` -- 1 for a single battle, > 1 in a chain
    bool waveBattle        = false;  // `+0xbc` `getWaveBattleFlg()`
    int totalWaveBattleCnt = 0;      // `+0xec` `getTotalWaveBattleCnt()` (0 = not a wave battle)
    bool boss              = false;  // `+0xe8` `getBossFlg()`
    // The battle RNG -- `initBattleRandom(int)` 0x1b471b8 builds the file-scope MT19937 (0x39e9ab0), `getBattleRandom`
    // 0x1b45984 draws from it; `BattleState+0x118` is only a 4×u32 SEED HOLDER (`setRandomSeeds` 0x1c3b684), not the
    // generator. NOT that seed: the content roll's, `PROBE_BATTLE_SEED`, hence the name.
    unsigned contentSeed = 0;
    // The surprise flag's real home -- `+0x85`, read by `isTakenUnawares` 0x1af9f24. ITS FIELD IS THE PHASE ROW's
    // `4K8t5dVh` (+0xa4; the JP oracle omits the token, so it reads 0 today) -- `PROBE_SURPRISE` is the working source.
    bool unawares = false;
    // The phase row's other battle fields: `turnLimit` (the scene's slot 343 display), `rerunPermit` (a story
    // phase's gate), the two switch lists (`isEnablePhase` 0x204d730), and `condInfo` (the four ints, verbatim).
    int turnLimit       = 0;
    bool rerunPermit    = false;
    bool continuePermit = false;  // the phase row's `T03qgLWA` (+0x90) -- the continue-after-a-wipe permit
    std::string switchInfo;
    std::string switchNonInfo;
    std::string condInfo;
    bool scenarioBattleContinueEnable = false;  // `+0x84`
    int scenarioBattleId              = 0;      // `+0x80`; `isEventBattle()` 0x1c3b624 is `!= 0`
    // NOT captured here: the saved auto/repeat settings. The client reads the saved `UserConfigInfo` into
    // `BattleState+0x65`/`+0x12d` (`setBattleStartAutoFlg` 0x1e465f8) = the host's `userAutoBattle()`/
    // `userAutoRepeatBattle()`: two homes for one fact. The party/bag provenance names its stand-in.
    std::string partySource;
    std::string bagSource;
    /** `BattleState::isEventBattle()` 0x1c3b624 -- `getScenarioBattleID() != 0`. */
    bool isEventBattle() const { return scenarioBattleId != 0; }
    /** One line per factor with its offset and its source, so the setup is auditable from a run log. */
    void print(const char* tag) const;
};

class BattleState
{
public:
    /**
     * The battle config, player side -- the client's `MissionBattleManager::initializeChild` + `PlayerParty::entry`.
     * Built ONCE, before anything renders; the acted flag comes from the resolved party, which is where the turn
     * engine's outcome lands (nothing else owns it yet). Every value's source is printed.
     */
    int buildPlayerParty(const BattleInputs& inputs);
    /**
     * The battle config, enemy side -- `MonsterParty::entry` 0x1ae2308 -> `BattleGroupMst` -> `MonsterPartsMst`: the
     * resolved content (`resolveBattle`, BattleContent.h), ONE UNIT PER PARTS ROW at the row's authored position.
     * `canvasH` (design units) makes TOP-LEFT `x,y` the axmol `home`, one owner; returns the count (not-ok = none).
     */
    int buildEnemyParty(const BattleInputs& inputs, float canvasH);

    /**
     * The HP write-back -- the client's order and bounds: `clampDamage(long long)` 0x1b2b8bc (`min(max(v,0),
     * 9,999,999,999)`) then `decHp(long long)` 0x1bd24b0: `newHp = min(max(hp - damage, 0), getTotalMaxHp())`, the
     * floor/cap at 0x1bd2514-0x1bd2530; returns `hp_after > 0`. NOT modelled: `+0xf49`'s early-return (no source).
     */
    bool decHp(BattleUnitState& unit, long long damage);

    /** The damage record's accumulator (`decHp(DamageData*)` 0x1bd0768): `totalDamage`/`turnTotalDamage` += rec,
     *  saturating, rec = `checkBarrierEx`'s remainder clamped to [0, HP-1]; returns the capped value.
     *  `categoryIsOne` also feeds `turnAttackDamage` (`+0x958`), added ONLY for Category 1. */
    long long noteReceivedDamage(BattleUnitState& unit, long long damage, bool categoryIsOne = true);

    /**
     * The LB crystal's landing -- `addLimitBurstCrystal()` 0x1becd4c: `gain = 100 + calcPercent(100.0, buff/passive
     * LB-gauge-up)`, added and clamped to `getLimitBurstCost()`; crossing `old < cost <= new` plays SE 0x2e (46).
     * The gauge-up terms are 0 in the host, so the gain is 100; returns true when the crystal FILLED the gauge.
     */
    bool addLimitBurstCrystal(BattleUnitState& unit);

    /**
     * The drop roll -- `DamageData::update()` 0x1b2cf98-0x1b2d258, one batch per RECORD (hit 1 only): rate
     * 0x1bd7424 = 35.0, ×1.5 if overkill (0x1b2d1b8, vcall 0x1380; `lb_drops.md`), budget min(part, 20), one check
     * per record (no category), dest `getActiveUnitForRandom` 0x1aec8e0 (0x1b33714/0x1b337d8), 0x1b3452c per crystal.
     */
    std::vector<int> rollLbCrystals(BattleUnitState& enemy, bool overkill, int checks);

    /** `BattleUnit::initAction`'s spend (0x1bbbee0, `−w0`): the burst's cost leaves the gauge when the action
     *  executes. Returns the value after the spend. */
    int spendLb(BattleUnitState& unit);

    /** `BattleCharacter::initializeStatus` 0x1c23700: the gauge starts from the INSTANCE's served value
     *  (`UnitInfoBase::getNowLimit`). Our fixture carries none, so this is 0 and named; the save layer will fill
     *  it. */
    void setStartingLbp(BattleUnitState& unit, int v) { unit.lbp = std::min(std::max(v, 0), unit.lbpMax); }

    /**
     * The turn's own reset -- `exitTurn` 0x1baf894/0x1baf898 zeroes `+0x958` and `+0xaa8` after the turn's readers
     * ran (the host has no reader yet); called for the side LEAVING the turn, at the same point in the transition,
     * so a battle ending mid-turn still reports the last turn's totals. Returns how many units changed.
     */
    int clearTurnDamage(bool enemy);

    /**
     * The battle report -- what the host can hand an evaluator, every field traced to its client owner: the result,
     * the counters (+0x104/+0x108) and each unit's `totalDamage` (+0x9b8) with the surviving HP. NOT the client's
     * `MissionResultInfo` (the result pass); also on demand (`PROBE_REPORT=<frame>`).
     */
    void report() const;

    /**
     * `initBattle` 0x1b0ae60 zeroes the turn block via `initTurnCnt` 0x1b0af20 (`+0x104 = 1`, `+0x108 = 1`). The
     * setter exists for the seed, which must be idempotent on a state that has already run (`seed` once relied on
     * member defaults and never reset turnCnt).
     */
    void setTurnCnt(int v) { _turnCnt = v; }

    /**
     * Re-apply the status terms to the vitals -- the client computes `getTotalMaxHp`/`getTotalMaxMp` on EVERY read
     * (getters over the buff list), so a mid-battle buff changes the maximum at once; the host stores them and
     * recomputes from the no-buff total plus the list's terms (percent 49/51, flat 50/52). Returns the count.
     */
    int refreshVitals();

    /**
     * The RECOVER counterpart of `decHp` -- `setRecover` 0x1bc4624's own write. Clamped at `hpMax` (a heal cannot
     * exceed the maximum) and at 0 below (a negative amount is not a heal and is refused by the caller). Returns
     * the amount actually applied, so the log can show a clamped heal as clamped.
     */
    long long heal(BattleUnitState& unit, long long amount);

    /** ELEMENT ABSORPTION (proc 42) -- `DamageData::initialize` 0x1b2c914-0x1b2c990: the record is RE-LABELLED
     *  Proc 1 -> 2 (0x1b2c98c) when the target's `getTotalParam(42, i, -1)` matches a carried element, so `update`
     *  calls `incHp(getDamage())` and never `decHp`; `isBadState(9)` vetoes. Flags are 1-based (param 1..8). */
    bool absorbsElement(const BattleUnitState& unit, const std::vector<int>& elements) const;

    const std::vector<BattleUnitState>& party() const { return _party; }
    const std::vector<BattleUnitState>& enemies() const { return _enemies; }
    std::vector<BattleUnitState>& enemies() { return _enemies; }  // the death scan writes `state` 0xd/0xe
    /**
     * MUTABLE party access -- the turn machine resets the acting party's per-turn command state and marks a
     * unit finished. Exposed as a pair so `BattleTurn` never writes a field directly, the same rule the
     * counters follow; views keep reading the const getters above.
     */
    std::vector<BattleUnitState>& partyRef() { return _party; }
    std::vector<BattleUnitState>& enemiesRef() { return _enemies; }
    /** 1-based; nullptr when out of range. */
    BattleUnitState* playerSlot(int slot);
    BattleUnitState* enemySlot(int index);

    // ---- The status lists (BattleBuffs.h) ----
    // One `BattleUnitBuffList` per unit, keyed exactly as the units above (both 1-based). They live here, not on
    // `BattleUnitState`: a copied unit could alias the list's owner pointer. Out of range returns an empty list.
    BattleUnitBuffList& partyBuffs(int slot);
    BattleUnitBuffList& enemyBuffs(int index);
    const BattleUnitBuffList& partyBuffs(int slot) const;
    const BattleUnitBuffList& enemyBuffs(int index) const;
    /** The list for a unit of either side -- the key is `(enemy, slot-or-index)`, both 1-based. */
    BattleUnitBuffList& buffs(bool enemy, int index);
    const BattleUnitBuffList& buffs(bool enemy, int index) const;

    // The battle's counters -- `BattleState+0x100` (nowTurn, written by `setNowTurn` 0x1b0ab3c) and `+0x104`
    // (turnCnt, `intTurnCnt` 0x1c3b664): 1 = player, 2 = enemy. `changeNextTurn` 0x1b0a9c0 only APPLIES the side
    // it is given, so where the client flips is UNLOCATED -- the alternation here is a MODEL.
    int nowTurn() const { return _nowTurn; }
    int turnCnt() const { return _turnCnt; }
    bool playerTurn() const { return _nowTurn == 1; }
    /**
     * THE COUNTERS' own transitions -- the client's `BattleManager::setNowTurn` 0x1b0ab3c (`State+0x100 = v`,
     * the side about to act) and `BattleState::intTurnCnt` 0x1c3b664 (`+0x104 += 1`). Only the turn machine
     * (`BattleTurn`) calls them, in `changeNextTurn`'s own order; no view writes a counter.
     */
    void setNowTurn(int side);
    int bumpTurnCnt();
    // Each party's OWN counter (`BattleParty+0x88`, `getTurnCount` 0x1aec8c8): it increments in that party's
    // `initTurn` 0x1aeb7cc, and `turn_act` 0x1be0a84 reads it -- a different counter from the battle's two.
    int partyTurnCnt(bool enemy) const { return _partyTurnCnt[enemy ? 1 : 0]; }
    int incPartyTurnCnt(bool enemy) { return ++_partyTurnCnt[enemy ? 1 : 0]; }
    void resetPartyTurnCnts() { _partyTurnCnt[0] = _partyTurnCnt[1] = 0; }

    // ---- The battle's end: `BattleParty::isEndBattle()` 0x1aebad8 is every unit's `isEndBattle()` 0x1bd4460
    // (empty = vacuous-true). Modelled: the death arm's two branches (enemy at state 0xe, battle character at
    // `+0xfa0 > 0x78`) plus state 0xe itself; the +0x955 / +0x57x / +0xf28 terms never occur on these packets.
    bool sideEnded(bool enemy) const;
    /**
     * THE RESULT -- `BattleManager+0x3a4`, written at the END of `isBattleEnd` with the client's own values:
     * **1 = victory** (the enemy party ended: `0x1b0ada4`), **2 = defeat** (the player party ended: `0x1b0acf0`).
     * A simultaneous wipe takes the victory value, which is what the client's fall-through does.
     */
    void addTurnDamage(long long v) { _turnDamage += v; }
    long long turnDamage() const { return _turnDamage; }
    void resetTurnDamage() { _turnDamage = 0; }

    int battleResult() const { return _battleResult; }
    bool battleOver() const { return _battleResult != 0; }
    void setBattleResult(int result) { _battleResult = result; }

    // ---- The auto / repeat flags (the footer buttons) and the configuration record: `BattleState+0x64/65/12c/12d`
    // are 0x1c3b5fc/0x1c3b608, 0x1c3b610/0x1c3b61c, 0x1c3fdc0/0x1c3fdb8, 0x1c3fdd4 (the `user` halves the persisted
    // preference, 0x1e465f8; the modes exclude each other, 0x1af3098/0x1af3130). The setup is set ONCE; views read.
    void setSetup(const BattleSetup& s)
    {
        _setup = s;
        // The battle RNG's seed: the setup's content seed is the only per-battle seed the host has. The client's
        // battle MT is re-seeded per move, so this is a distributional stand-in, not a sequence match.
        _battleRng = s.contentSeed != 0 ? s.contentSeed : 1u;
    }
    const BattleSetup& setup() const { return _setup; }

    // ---- The player-turn counter (`BattleState+0x108`) ----
    // `getPlayerTurnCnt()` 0x1c3fd50 / `incPlayerTurnCnt()` 0x1c3b674: `initBattle` seeds it to **1** (0x1b0af20),
    // `exitTurnChild` 0x1ae7a88 is the only writer after (turn ENDS), persisted 0x1c3e0a0 -- durable, not display.
    int playerTurnCnt() const { return _playerTurnCnt; }
    void setPlayerTurnCnt(int v) { _playerTurnCnt = v; }
    int incPlayerTurnCnt() { return ++_playerTurnCnt; }

    // ---- The battle clock (`+0x110`): `getBattleTimer()` 0x1c3fd70 / `setBattleTimer(int)` 0x1c3fd78 --
    // `updateCommon` 0x1b0a230-0x1b0a23c adds 1 per UPDATE: a frame counter, NOT milliseconds, never hit timing
    // (the hit reaction); zeroed 0x1b0af04, persisted 0x1c3e0a0, 16 ms clock 0x1c3b198.
    int battleTimer() const { return _battleTimer; }
    int tickBattleTimer() { return ++_battleTimer; }

    // ---- The turn-end handshake (`BattleManager+0x3e0` / `+0x3dc`): `isTurnEndwait()` 0x1b0ab74,
    // `isTurnChangeReady()` 0x1b0ab9c. `+0x3e0` has TWO writers -- `checkTurn` 0x1b0a7d8 (0x1b0a8dc-0x1b0a8e8, forcing
    // past 299) and `update` 0x1b0a30c-0x1b0a318; only first modelled (not dead code); zeroed 0x1b0a940-0x1b0a94c.
    int turnCheckCount() const { return _turnCheckCount; }
    int bumpTurnCheck() { return ++_turnCheckCount; }
    bool turnEndWait() const { return _turnCheckCount != 0 && _turnChangeCountdown < 1; }
    bool turnChangeReady() const { return _turnChangeCountdown > 0; }
    /** The successful-change zeroing of `+0x3dc` and `+0x3e0` (one 8-byte store in the client). */
    void clearTurnWait()
    {
        _turnChangeCountdown = 0;
        _turnCheckCount      = 0;
    }

    // The wave counters: `BattleState+0xc0` phase (`getWaveBattlePhase` 0x1c3fc68) and `+0xc4` order
    // (`getWaveBattleOrder` 0x1c3fc78). The order counts BATTLE phases only; BattleWave owns both.
    int wavePhase() const { return _wavePhase; }
    void setWavePhase(int v) { _wavePhase = v; }
    int waveOrder() const { return _waveOrder; }
    void setWaveOrder(int v) { _waveOrder = v; }

    /**
     * The wave boundary's reset -- `clearBattle(true)` 0x1e42a00 -> `BattleManager::exitBattle` 0x1b0b00c -> both
     * parties' `exitBattle` 0x1aec254 -> each `BattleUnit::exitBattle` 0x1ba94cc: `initParam`, the buff and
     * bad-state lists cleared, the AI execute list (`+0x638`) cleared. HP/MP and the LB gauge are not reset.
     */
    int resetForNextWave();

    /** The PHASE-derived half of the configuration, re-applied at a wave boundary (the client reads these per
     *  phase: group, bg, bgm, script, the permits, the switch lists, the surprise flag, the turn limit). */
    void applyWaveSetup(const BattleInputs& inputs);

    bool autoBattle() const { return _autoBattle; }
    void setAutoBattleFlg(bool v) { _autoBattle = v; }
    bool userAutoBattle() const { return _userAutoBattle; }
    void setUserAutoBattleFlg(bool v) { _userAutoBattle = v; }
    bool autoRepeatBattle() const { return _autoRepeatBattle; }
    void setIsAutoRepeatBattle(bool v) { _autoRepeatBattle = v; }
    bool userAutoRepeatBattle() const { return _userAutoRepeatBattle; }
    void setIsUserAutoRepeatBattle(bool v) { _userAutoRepeatBattle = v; }

private:
    std::vector<BattleUnitState> _party;
    std::vector<BattleUnitState> _enemies;
    // The status lists, parallel to the two vectors above and indexed the same way (1-based).
    std::vector<BattleUnitBuffList> _partyBuffs;
    std::vector<BattleUnitBuffList> _enemyBuffs;
    BattleSetup _setup;
    int _nowTurn         = 1;
    int _turnCnt         = 1;
    int _wavePhase       = 0;       // `+0xc0`
    int _waveOrder       = 0;       // `+0xc4`
    int _partyTurnCnt[2] = {0, 0};  // index 0 = player party, 1 = enemy party; their `initTurn` increments each
    int _playerTurnCnt   = 1;       // `+0x108`; 1 at `initBattle`, +1 when a player turn exits
    int _battleTimer     = 0;       // `+0x110`; one per update (`BattleManager::updateCommon`)
    // The battle RNG here -- xorshift32, seeded from the setup's content seed. The client's is the file-scope MT19937
    // at 0x39e9ab0 re-seeded per move, so the SEQUENCE cannot match; the target is the distribution.
    // One home, so the crystal roll and any future battle draw agree.
    unsigned _battleRng      = 1;
    int _turnCheckCount      = 0;  // `+0x3e0` -- `checkTurn`'s counter; > 299 forces the change
    int _turnChangeCountdown = 0;  // `+0x3dc` -- no writer in this build (see the accessors above)
    int _battleResult        = 0;  // `BattleManager+0x3a4`: 0 running · 1 victory · 2 defeat (see battleResult())
    long long _turnDamage    = 0;  // the sum the per-turn popup shows (reset after it plays)
    // The footer modes -- the client's `BattleState+0x64/+0x65/+0x12c/+0x12d` (see the accessors above).
    bool _autoBattle           = false;
    bool _userAutoBattle       = false;
    bool _autoRepeatBattle     = false;
    bool _userAutoRepeatBattle = false;
};
