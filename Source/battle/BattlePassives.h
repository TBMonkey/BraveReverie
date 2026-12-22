#pragma once

#include "MainScene.h"  // the Axmol umbrella + the AX_PROBE_LINE selection (the project convention)

#include <set>
#include <string>
#include <vector>

struct UnitView;

// BattlePassiveParam (one instance's data) / BattleUnitPassiveList -- the client's PASSIVE system, the formula's
// passive half: coefficient gate (list 73), element lists (91-94), break pair (95/96), LB term (68); each reads
// `getList(procId)` 0x1c18124 on the instance's proc id (`BattleStartQueue.h`); NOT modelled, named below.

struct BattlePassiveParam
{
    int procId = 0;  // the value `getList(procId)` filters on (`BattlePassiveParam::getProcID`, `[+0x24]`)
    // The params are STRINGS: `std::vector<std::string>` at `+0x28`, no `skillId`; `getParam(i)` is a bounds-checked
    // `StrToInt` (`getParamSize` = `(end-begin)/24`): 1/2 = `TURN_WAIT_PARAMS`, 3 = the gate, 0/1 = the break pair,
    // element = the element lists; the ARM's skill id is `param(0)` (0x1bd3b0c).
    std::vector<std::string> params;
    // `getStrParam(i)` -- the gate token LISTS. A passive's tokens are separated by `&` (0x309cc46), the client's
    // own separator for this layer (buffs use `#`, 0x2f3855a) -- a difference a port that shares one splitter gets
    // wrong on one side.
    std::vector<std::string> strParams;
    int chance = 100;  // the ARM view of this instance (`TURN_WAIT_PARAMS::chance`, ctor default 100) -- it is a
                       // field of the arm record, not of the passive, and the fixture carries it for that reason.

    /** `getParam(i)` -- 0 when out of range, the client's own bounds behaviour. */
    int param(int i) const;
    /** `getStrParam(i)` -- empty when out of range. */
    const std::string& strParam(int i) const;
};

// `BattleUnitPassive` (the unit's `[+0x5f0]`): one instance list per unit, filtered by proc id on read -- the buff
// layer's shape, deliberately (the client keeps no list per proc).
// `EquipForPassive`: the equipment inputs the passive getters need (host's `EquipItem` + `UnitView.equip`).
struct EquipForPassive
{
    int id       = 0;  // the item id -- list 74's CSV is compared against this
    int category = 0;  // `EquipItemMst+0xd9` (`8DZGF4Nn`) -- `isEquipCategory`'s first argument
    // The slot the item sits in: the client's hand ids are the equip VECTOR's entries 0 and 1
    // (`getRightHandEquipItemId`/`getLeftHandEquipItemId` 0x1c2c184/0x1c2c134), i.e. slots 1 and 2 here --
    // `isBothHands()` reads exactly those two.
    int slot = 0;
    // The weapon-class predicates the both-hands family branches on (`isAppliedBothHands`).
    bool isWeapon  = false;  // `EquipItemMst::isWeapon` 0x1c65914 = `+0xd8 == 1`
    bool isOneHand = false;  // `isOneHandWeapon` 0x1c667b0 = `+0xd8 == 1 && (+0xda & 0xfd) == 0`
    // `EquipItemMst::getElemAtk(int e)` 0x1c65b58 = the BYTE at `+0x9b + e` -- the element bytes, which
    // `Jn6BbR2P` exposes as the CSV (`elementInflict`); position i here is byte +0x9b+i.
    int elemAtk[8]    = {0, 0, 0, 0, 0, 0, 0, 0};
    bool twoHandOnly  = false;  // `EquipItemMst+0xd8 == 1 && +0xda == 1` (0x1c658f0)
    bool twoHandKnown = false;  // false when the item-master artifact predates the two-hand columns -- the
                                // modes that need it REFUSE loudly rather than read false
};

class BattleUnitPassiveList
{
public:
    void add(const BattlePassiveParam& p) { _list.push_back(p); }
    const std::vector<BattlePassiveParam>& all() const { return _list; }
    /** `BattleUnitPassive::getList(procId)` 0x1c18124 -- every instance whose proc id matches, in list order. */
    std::vector<const BattlePassiveParam*> getList(int procId) const;

    /** `BattleUnitPassive::exist(int)` -- any instance whose proc id matches. `isDualWield()`
     *  (`BattleCharacter::isDualWield` 0x1c2c69c, read: `getUnitPassive()->exist(0xe)` then a virtual gate)
     *  is the consumer the damage path needs. */
    bool exist(int procId) const { return !getList(procId).empty(); }

    // `getBreakDamageUpPer(int cat)` 0x1c1d46c: scan list 0x5F (95), keep `getParam(0)` 0 or == `cat` (1 physics,
    // 2 magic, 3 both, 4 other), sum `getParam(1)`, clamp [0,300]; `getBreakTakenDamageUpPer` 0x1c1d534 the same over
    // 0x60 (96), [0,999]. Applied ONLY when `targetIsBreak`, a gate the host cannot evaluate yet (`PROBE_BREAK`).
    int breakDamageUpPer(int category) const;
    int breakTakenDamageUpPer(int category) const;

    /** `BattleUnitPassive::getCriticalUpPer` 0x1c1b130, read whole: the sum of `getParam(6)` over list 1,
     *  floored at 0.0f and capped at 300.0f (`fmin s0,s0,300` / `fmax s0,s0,0`). */
    int criticalUpPer() const;

    // ---- the equip-percent family: perA list 13 (0x1c2c058/0x1c2b870) +10003 +99, perB 69 (0x1c2bab4) ----
    // `E` is outside `getTotalUnitAtk` (0x1bcbf60..0x1bcc040): equipFlat = Σ item[+0xe2] - spec-down, ×perA/100, then
    // ×perB/100 -- the base is the unit's OWN stat (DMG-049); `isBothHands` 0x1c2c8d4 = list 13/70 + one weapon hand.
    bool isBothHands(const std::vector<EquipForPassive>& equip) const;

    /** `BattleUnit::isAppliedBothHands(int)` 0x1bd7354 -- the weapon-class test on the FIRST equipped id
     *  (the right hand, else the left): 0 = one-hand weapon, 1 = two-hand-only, 2 = any weapon. */
    static bool isAppliedBothHands(int mode, const std::vector<EquipForPassive>& equip);

    /** `BattleUnitPassive::getBothHandsUpPer(int paramIdx, int cap)` 0x1c184dc, read whole: sum
     *  `getParam(paramIdx)` over list 13 whose `getParam(2)` passes `isAppliedBothHands`; a `cap >= 1`
     *  keeps the SMALLER total (the client's `cmp/csel lt`). */
    int bothHandsUpPer(int paramIdx, const std::vector<EquipForPassive>& equip, int cap) const;

    // The ATK equip percent as far as the host's data reaches: `getOneHandOrTwoHandsStatsuUpPer(3, 1)` 0x1c2c058 for a
    // unit passing `isBothHands` -- ONLY the list-13 term; a list-10003 or list-99 entry makes it LOW and the caller is
    // told (`equipPercentUnmodelled`), never silently zero.
    int equipAtkUpPer(const std::vector<EquipForPassive>& equip) const;

    /** The count of the client's OTHER equip-percent terms this build does not evaluate: list 10003
     *  (`getBothHandsStatupPer`) and list 99 (`getEquipOneWeaponStatusUpPer`). Named, not guessed. */
    int equipPercentUnmodelled(const std::vector<EquipForPassive>& equip) const;

    // The stat-up sisters, one read: `getAtkUpPer` 0x1c1aa30, `getDefUpPer` 0x1c1ac2c, `getIntlUpPer` 0x1c1add8,
    // `getMndUpPer` 0x1c1af84 (hp 0x1c1b1c0 / mp 0x1c1b2e0). Each sums `getParam(idx)` over `getList(1)` (0 atk, 1 def,
    // 2 intl, 3 mnd, 4 hp, 5 mp), then the equip/tribe (list 7) / element-weapon terms; THIS IS THE LIST-1 TERM ONLY.
    int statUpPer(int paramIdx) const { return totalParam(1, paramIdx, -1); }

    /** LIST 7 -- the TRIBE pair. `BattleUnit::isTribe(int)` 0x1bca88c reads the unit's tribe STRING from a
     *  virtual getter (+0x9e0), parses it with `CommonUtils::parseList(s, ",")` and tests MEMBERSHIP; the
     *  stat getter adds `param(1)` of every list-7 instance whose `param(0)` is a member. */
    int tribeStatUpPer(int paramIdx, const std::string& tribeCsv) const;

    int equipCategoryStatUpPer(int statIdx, const std::vector<EquipForPassive>& equip) const;

    // LIST 74 -- `getEquipIDUpPer(int statIdx)` 0x1c182b0: `n` = distinct equipped ids in `strParam(0)`'s CSV
    // (`parseIntList`) passing the mode gate (0 any, 1 two-hand-only, 2 that OR `[0xe18]`) via `getEquipItemNumWithId`
    // 0x1bd7058; contributes `param(statIdx) * n` (0x1c1841c); modes 1/2 refuse (`twoHandKnown`).
    int equipIdStatUpPer(int statIdx, const std::vector<EquipForPassive>& equip) const;

    // The resist family: `getElemResistPer` 0x1c19318 (list 38 percent, clamped 200 -- the percent
    // itself is applied by the total via `calcPercent`), `getElemResist` 0x1c19010 (lists 3 + 76),
    // `getStatusResist` 0x1c195b8 (list 2), and list 55's named slots (Stop/Charm/Berserk, debuff).
    int elemResistPer(int elem) const;
    int elemResist(int elem, const std::vector<EquipForPassive>& equip) const;
    int statusResist(int statusId) const;
    int statusResistStop() const;
    int statusResistCharm() const;
    int statusResistBerserk() const;
    int debuffResist(int idx) const;

    // LIST 10004 -- `getElementWeaponStatUpPer(int arg)` 0x1c13098: the first two equipped ids (slots 1/2, `+0x3d8`,
    // null-checked) are the hands; per row, `sum` = Σ over the row's `&`-separated elements of
    // hand1.getElemAtk(e) + hand2.getElemAtk(e), and when `sum > 0` the row's `param(arg)` is added ONCE (`csel gt`).
    int elementWeaponStatUpPer(int paramIdx, const std::vector<EquipForPassive>& equip) const;

    // The stat getters' TAIL (`0x1c1aba0-bc`): with the bool set the total is CAPPED -- `min(total,
    // isNvp() ? 600.0f : 400.0f)`, `isNvp()` 0x1cf9308 = `UnitMst+0x210 == 2`. paramIdx 4/5 (HP/MP) read ewArg
    // 1/2 and NO list-7 tribe term. `capEnabled = false`: the overlay's passive page, uncapped.
    int passiveStatTotal(int paramIdx,
                         const std::string& tribeCsv,
                         int nvType,
                         const std::vector<struct EquipForPassive>& equip,
                         bool capEnabled = true) const
    {
        // the element-weapon getter's own value indices: 3 atk, 5 def, 4 intl, 6 mnd, 1 hp, 2 mp
        const int ewArg = paramIdx == 0   ? 3
                          : paramIdx == 1 ? 5
                          : paramIdx == 2 ? 4
                          : paramIdx == 3 ? 6
                          : paramIdx == 4 ? 1
                                          : 2;  // paramIdx 5
        // the HP/MP getters call no `isTribe` (0x1c1b1c0/0x1c1b2e0): list 7 is the 0..3 family only
        const int tribe = paramIdx >= 4 ? 0 : tribeStatUpPer(paramIdx, tribeCsv);
        const int total = statUpPer(paramIdx) + tribe + equipCategoryStatUpPer(paramIdx + 1, equip) +
                          equipIdStatUpPer(paramIdx + 1, equip) + elementWeaponStatUpPer(ewArg, equip);
        const int cap   = nvType == 2 ? 600 : 400;
        return (!capEnabled || total <= cap) ? total : cap;
    }

    /** `getBothHandsStatUpPer` 0x1c188dc: list 10003; skip when `getParam(6)` is 0 (the `type == 1`
     *  caller) or 1 (any other), else add `getParam(paramIdx)`. No hand gate -- the hand-gated twin is below. */
    int bothHandsStatUpPer(int paramIdx, bool isTdh) const;

    /** `getDualWieldStatusUpPer` 0x1c189d0: statEnum 3..6; list 69's `getParam(0)` must equal the token
     *  (1,2,4,3)[statEnum-3] (0x2f43b74: ATK->1, DEF->2, SPR->4, MAG->3); sum `getParam(1)`. */
    int dualWieldStatusUpPer(int statEnum) const;

    /** `BattleCharacter::getBothHandsStatupPer` 0x1c2b8cc: `exist(10003)` + EXACTLY one hand filled, that hand
     *  passing `isEnabledBothHands` 0x1c66840; sum list-10003 `getParam(paramIdx)` where `getParam(6) == 1 ||
     *  !isTwoHandOnly(hand)`; `cap` keeps <= 400. */
    int bothHandsStatupHandPer(int paramIdx, bool cap, const std::vector<EquipForPassive>& equip) const;

    /** `BattleCharacter::getDualWieldStatusupPer` 0x1c2bab4: `isDualWield` gate -- read as `exist(0xe)` (its
     *  virtual tail unread: LEAD); list 69 token match, but `getParamSize() < 3` or an empty `strParam(2)`
     *  adds `getParam(1)`, else the `&` list adds only when `count == leftMatch + rightMatch` (sticky). */
    int dualWieldStatusupHandPer(int statEnum, bool cap, const std::vector<EquipForPassive>& equip) const;

    /** `getBothHandsAtkupPer/getBothHandsIntlupPer` 0x1c2b870/0x1c2ba58: the `isBothHands` gate, then list 13 /
     *  list 70 `getBothHands(Up|IntlUp)Per(0, cap?400:-1)`. */
    int bothHandsAtkUpPer(bool cap, const std::vector<EquipForPassive>& equip) const;
    int bothHandsIntlUpPer(bool cap, const std::vector<EquipForPassive>& equip) const;

    /**
     * `BattleUnitPassive::getTotalParam(int procID, int paramIdx, int max)` 0x1c19270, read whole: the sum of
     * `getParam(paramIdx)` over the list, clamped to `max` ONLY when `max > 0`. The LB term calls it as
     * `getTotalParam(0x44 = 68, 0, -1)` -- an unclamped list-68, param-0 sum.
     */
    int totalParam(int procId, int paramIdx, int max) const;

    // The element lists -- `getElementSkillDmgUpCoefficient(int slot)` 0x1c1d22c and its siblings at +0x90 (down
    // 0x1c1d2bc, magic up 0x1c1d34c, magic down 0x1c1d3dc): 91 = element skill dmg up, 92 = skill down, 93 = magic
    // up, 94 = magic down -- each SUMS `getParam(slot)` (0-based, `cmp w1,#7; b.hi`), > 299 -> 300 (0x1c1d294).
    int elementDmgUpPer(int slot, bool magic) const;    // lists 91 (skill) / 93 (magic)
    int elementDmgDownPer(int slot, bool magic) const;  // lists 92 (skill) / 94 (magic)

    // Coefficient gate, `checkEnableCoefficientUp` 0x1b45aac, read whole.
    // `L0/L1/L2` = `strParam(0/1/2)` on `&`; `T1` skill id (LB only), `L2`
    // process type, else all three strings "0"; `L1` (attack type) is not evaluable, so the caller passes a false.
    static bool coeffGateOk(const BattlePassiveParam& p,
                            int skillId,
                            int processType,
                            int attackType,
                            bool isLb,
                            bool b2,
                            bool attackTypeKnown);

    /** The whole-list form: `getList(73)`'s sum of `param(3)` over the instances the gate accepts. */
    int coefficientUp(int skillId, int processType, int attackType, bool isLb, bool b2, bool attackTypeKnown) const;

private:
    std::vector<BattlePassiveParam> _list;
};

// ---- the fixture's loader: `tools/host/passive_fixture.tsv`, the ONE reader of an AUTHORED file ----
// Columns `side,slot,procId,skillId,param1,param2,chance[,params][,strParams]`: `param1`/`param2` ARE the client's
// `getParam(1)`/`getParam(2)` (`TURN_WAIT_PARAMS`' pair); `params` the full list, `strParams` the `&` gate tokens.
int loadPassiveFixture(class BattleState& state, const std::string& path);

// `loadMonsterPassives`: the AUTHENTIC assignment from the extracted tables -- an enemy part's `passiveSetId` ->
// `monsterpassivesets.tsv` -> its passive ids -> each `monsterpassives.tsv` row -> one `BattlePassiveParam` per
// phase. Returns the number added; the authored `passive_fixture.tsv` stays the probe's own arm, loaded separately.
int loadMonsterPassives(class BattleState& state);

// `loadPlayerPassives`: `BattleCharacter::setEquipPassive` 0x1c2a9f4 -- `getSpecialSkills()` via `unitLearnedAbilities`
// -> each id's `AbilityMstList` row -> `getCommandType() == 1` (`KosY4a18`) -> `setPassiveParam(2kq0BpnD, Ha9G5sCS)`;
// the equipment (`t42Xb3jV`) and vision cards take that gate; `isSkillLimitOwner`/`canDuplicateAbility` stay menu-side.
int loadPlayerPassives(class BattleState& state);

// `UnitSkillUtil::setupUnitSkillList` 0x1a5cbf8 runs the learned/level source first and `setupUnitEquipSkillList`
// 0x1a5ced0 after it, so equipment ids join an array that already holds the learned ones -- the array
// `setupItemSkillList` 0x1a5e3ec's duplicate scan then reads.
constexpr int userUnitSkillFlags = -5;  // the word `setupUserUnitSkillIdList` 0x1a5c488 passes (0x1a5c53c `mov w6,#-5`)

/** `setupUnitEquipSkillList` 0x1a5ced0 + `setupItemSkillList` 0x1a5e3ec, the EQUIP half only: each equipped id
 * the player owns (`getUserEquipItemInfo` 0x1dd28c4) -> the abilities it teaches -> `AbilityMstList` -> the
 * limit-owner state -> the duplicate rule. `present` is the unit's array so far and grows as the client's does. */
std::vector<int> setupUnitEquipAbilityList(const UnitView& v, std::set<int>& present, int flags);

/** `BattleCharacter::setEquipPassive` 0x1c2a9f4's passive half for ONE ability: `getCommandType() == 1` (`+0x148`),
 * then one `BattlePassiveParam` per proc (`+0xa8` on '@', each phase's `+0xd8` on ','); returns the count added. */
int appendEquipAbilityPassive(BattleUnitPassiveList& list, int abilityId);

/** The equipment the passive getters read, as the host knows it: `UnitView.equip`'s owned slots with a master
 *  row (the former MainScene.cpp static; the enemy guard stays in that wrapper). */
std::vector<EquipForPassive> equipForPassive(const UnitView& v);

/** `buildUnitPassiveList` -- ONE unit's passive list from that exact UnitView: learned abilities, then the
 *  equipment share, then the EQUIPPED vision card's learn rows (only when `visionCardId != 0`). Count added. */
int buildUnitPassiveList(const UnitView& v, BattleUnitPassiveList& out);
/** `getEquipOneWeaponStatusUpPer` 0x1c2bdfc: isEquipOneWeapon 0x1c2cb48 gate; list 99 token;
 *  `strParam(2)` `&` categories counted through `isEquipCategory(cat, 0)` 0x1bca638; cap 400, floor 0. */
int equipOneWeaponStatusUpPer(const BattleUnitPassiveList& passives, const UnitView& v, int statEnum, bool cap);
