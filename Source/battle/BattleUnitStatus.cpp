// BattleUnitStatus.cpp -- the unit-menu status fold: the client's composition order over the host's data.

#include "battle/BattleUnitStatus.h"

#include "battle/BattleBuffs.h"
#include "battle/BattlePassives.h"
#include "unit/UnitView.h"  // also carries ClientData.h (unitStatAt) via HostData.h, as BattleInputs.cpp relies on

#include <cstdio>  // the equipStatType gap line

UnitStatusTotals unitMenuStatusTotals(const UnitView& v)
{
    // The host statIndex -> the client passive paramIdx: HP 4, MP 5, ATK 0, DEF 1, MAG 2, SPR 3.
    static constexpr int kParamIdx[6] = {4, 5, 0, 1, 2, 3};
    UnitStatusTotals out;
    long long base[6]      = {};
    long long equipFlat[6] = {};
    for (int i = 0; i < 6; ++i)
    {
        const int b = unitStatAt(v.master, i, v.inst.lv);
        base[i]     = b < 0 ? 0 : b;  // the curve refuses (mn/mx/pct < 0): the fold starts from zero
        // The equipment flat term is the shared reader: the overlay's `ex` column reads the same.
        equipFlat[i] = unitEquipFlatStat(v, i);
    }
    BattleUnitPassiveList passives;
    buildUnitPassiveList(v, passives);
    const std::vector<EquipForPassive> eq = equipForPassive(v);
    for (int i = 0; i < 6; ++i)
    {
        const int per = passives.passiveStatTotal(kParamIdx[i], v.master.tribe, v.master.nvType, eq);
        // The ATK equip percent (list 13/70 both-hands, 0x1c2c058); list 69 (DEF/MAG/SPR), list 99 and
        // list 10003 stay unmodelled -- named in BattlePassives.h, not guessed.
        const int equipPer = i == 2 ? passives.equipAtkUpPer(eq) : 0;
        out.total[i]       = statTotalWithBuffs(base[i], base[i], static_cast<float>(per), 0, 0, equipFlat[i],
                                                static_cast<float>(equipPer), 0.0f, 0.0f);
        // `getTotalAdd*` (e.g. 0x1dceffc) = total - getLimitExLv* - decodedBase; limitEx 0 here, so
        // add = total - base. Unmodelled: leader skill, beast stat, limit-EX, spec-down, lists 69/99/10003.
        out.add[i] = out.total[i] - base[i];
    }
    return out;
}

long long unitEquipFlatStat(const UnitView& v, int statIndex)
{
    // The client's `UserUnitInfo::getEquip*` 0x1da93ac family: Σ over owned, master-resolved slots of the flat.
    // The spec-down subtraction (getEquipmentSpecDownPer) has no host column -- 0 today.
    long long flat = 0;
    for (const UnitEquipSlot& e : v.equip)
    {
        if (e.item == nullptr || !e.owned)
            continue;  // the client's own read path: an unresolvable item contributes nothing
        switch (statIndex)
        {
        case 0:
            flat += e.item->hp;
            break;
        case 1:
            flat += e.item->mp;
            break;
        case 2:
            flat += e.item->atk;
            break;
        case 3:
            flat += e.item->def;
            break;
        case 4:
            flat += e.item->mag;
            break;
        default:
            flat += e.item->spr;
            break;
        }
    }
    return flat;
}

namespace
{
// The hand items as the client's predicates read them: getEquipItemMst(id) -- master resolution, NO owned
// check (0x1dca60c/0x1dca734 call +0x728 directly). Slot 1 = right hand, slot 2 = left hand.
const EquipItem* handItem(const UnitView& v, int slot)
{
    for (const UnitEquipSlot& e : v.equip)
        if (e.slot == slot)
            return e.item;
    return nullptr;
}

// isEnableDH 0x1dca60c: EXACTLY one hand holds an item and it isOneHandWeapon.
bool isEnableDH(const UnitView& v)
{
    const EquipItem* right = handItem(v, 1);
    const EquipItem* left  = handItem(v, 2);
    if ((right != nullptr) == (left != nullptr))
        return false;  // both filled or both empty -> 0
    const EquipItem* h = right != nullptr ? right : left;
    return h->isOneHandWeapon();
}

// isEnableTDH 0x1dca734: EXACTLY one hand holds an item and it is isOneHandWeapon OR isTwoHandOnlyWeapon.
bool isEnableTDH(const UnitView& v)
{
    const EquipItem* right = handItem(v, 1);
    const EquipItem* left  = handItem(v, 2);
    if ((right != nullptr) == (left != nullptr))
        return false;
    const EquipItem* h = right != nullptr ? right : left;
    return h->isOneHandWeapon() || h->isTwoHandOnlyWeapon();
}

// hasBothHand 0x1dca2e8: lists 13/70 `getParam(2)` == 0 (false) / in {1,2} (true); list 10003 `getParam(6)`
// == 0 (false) / == 1 (true).
bool hasBothHand(const BattleUnitPassiveList& passives, bool isTrue)
{
    for (const int list : {13, 70})
        for (const BattlePassiveParam* p : passives.getList(list))
        {
            const int flag = p->param(2);
            if (isTrue ? (flag == 1 || flag == 2) : flag == 0)
                return true;
        }
    for (const BattlePassiveParam* p : passives.getList(10003))
    {
        const int flag = p->param(6);
        if (isTrue ? flag == 1 : flag == 0)
            return true;
    }
    return false;
}

// isEnabledDualWieldAbility 0x1dcc69c: both hands hold weapons and both categories pass canUnitEquipCategory.
// The mask's ability side (0x1cdaa40/0x1dcd6bc) is not in the host table: the both-weapons branch LOGS, false.
bool isEnabledDualWieldAbility(const UnitView& v)
{
    const EquipItem* right = handItem(v, 1);
    const EquipItem* left  = handItem(v, 2);
    if (right == nullptr || left == nullptr)
        return false;
    if (!right->isWeapon() || !left->isWeapon())
        return false;
    printf(
        "UNITDETAILFOLD: component gap: dual-wield weapon categories (AbilityMst 0x1cdaa40/0x1dcd6bc) are "
        "not in the host ability table -- isEnabledDualWieldAbility reads false\n");
    return false;
}
}  // namespace

int unitDetailEquipStatType(const UnitView& v)
{
    // `UnitDetailScene::checkEquipStatType` 0x25e5aa0, whole: the DH/TDH pairs first, then the dual-wield
    // branch (3 = true dual wield, 4 = EQSTATS otherwise); no predicate passes -> 4.
    BattleUnitPassiveList passives;
    buildUnitPassiveList(v, passives);
    const bool dh  = isEnableDH(v);
    const bool tdh = isEnableTDH(v);
    if (dh && hasBothHand(passives, false) && tdh && hasBothHand(passives, true))
        return 2;
    if (dh && hasBothHand(passives, false))
        return 0;
    if (tdh && hasBothHand(passives, true))
        return 1;
    if (isEnabledDualWieldAbility(v))
        return passives.exist(69) ? 3 : 4;  // hasTrueDualWield 0x1dca374 = exist(0x45)
    return 4;
}
