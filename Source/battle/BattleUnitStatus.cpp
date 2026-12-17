// BattleUnitStatus.cpp -- the unit-menu status fold: the client's composition order over the host's data.

#include "battle/BattleUnitStatus.h"

#include "battle/BattleBuffs.h"
#include "battle/BattlePassives.h"
#include "unit/UnitView.h"  // also carries ClientData.h (unitStatAt) via HostData.h, as BattleInputs.cpp relies on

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
        for (const UnitEquipSlot& e : v.equip)
        {
            if (e.item == nullptr || !e.owned)
                continue;  // the client's own read path: an unresolvable item contributes nothing
            switch (i)
            {
            case 0:
                equipFlat[i] += e.item->hp;
                break;
            case 1:
                equipFlat[i] += e.item->mp;
                break;
            case 2:
                equipFlat[i] += e.item->atk;
                break;
            case 3:
                equipFlat[i] += e.item->def;
                break;
            case 4:
                equipFlat[i] += e.item->mag;
                break;
            default:
                equipFlat[i] += e.item->spr;
                break;
            }
        }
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
