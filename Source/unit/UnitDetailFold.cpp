// UnitDetailFold.cpp -- the overlay's pure fold: the client's operation order over the host's data. Every
// rule names the address it mirrors; the whole-function reads are recorded in the contract section.

#include "unit/UnitDetailFold.h"

#include "battle/BattlePassives.h"
#include "battle/BattleUnitStatus.h"
#include "battle/DamageCalc.h"  // calcPercent -- the client's 0x1e2db8c, one home
#include "unit/UnitView.h"      // also carries ClientData.h (unitStatAt, statSlot) via HostData.h

#include <cstdio>
#include <string>
#include <vector>

namespace
{
// The contract's stat mapping: display row -> client stat enum -> list-1 paramIdx -> td/passive index.
constexpr int kStatEnum[6] = {1, 2, 3, 4, 6, 5};
constexpr int kParamIdx[6] = {4, 5, 0, 1, 2, 3};
constexpr int kTdIdx[6]    = {0, 1, 2, 4, 3, 5};
// checkEquipUpLimit's k (1..6 = atk, def, mag, spr, hp, mp) per display index.
constexpr int kRateUpK[6] = {5, 6, 1, 2, 3, 4};

std::string join6(const long long* v)
{
    std::string s = std::to_string(v[0]);
    for (int i = 1; i < 6; ++i)
        s += "/" + std::to_string(v[i]);
    return s;
}

std::string join6i(const int* v)
{
    std::string s = std::to_string(v[0]);
    for (int i = 1; i < 6; ++i)
        s += "/" + std::to_string(v[i]);
    return s;
}
}  // namespace

UnitStatusBreakdown unitDetailStatusBreakdown(const UnitView& view)
{
    UnitStatusBreakdown out;
    const UnitStatusTotals totals = unitMenuStatusTotals(view);
    for (int i = 0; i < 6; ++i)
    {
        out.total[i]        = totals.total[i];
        const int b         = unitStatAt(view.master, i, view.inst.lv);
        out.origin[i]       = b < 0 ? 0 : b;  // nvEx: the save schema carries no per-stat column -- 0
        out.ex[i]           = unitEquipFlatStat(view, i);
        out.limitMaxBase[i] = statSlot(view.master.stats[i], 2);
    }
    // The fixtures equip neither a beast nor a vision card; a non-null row is a named gap, never a number.
    if (view.beast != nullptr)
        printf(
            "UNITDETAILFOLD: component gap: linked esper %d -- the per-stat esper fold is not modelled, "
            "the column stays 0\n",
            view.beastId);
    if (view.visionCard != nullptr)
        printf(
            "UNITDETAILFOLD: component gap: vision card %d -- the per-stat vision fold is not modelled, "
            "the column stays 0\n",
            view.visionCardId);

    const std::vector<EquipForPassive> eq = equipForPassive(view);
    BattleUnitPassiveList passives;
    buildUnitPassiveList(view, passives);
    for (int i = 0; i < 6; ++i)
        out.rateUp[i] = passives.equipCategoryStatUpPer(kRateUpK[i], eq) >= 400;
    out.equipStatType = unitDetailEquipStatType(view);

    // Left column: the uncapped getter is statPer; the value is calcPercent(origin, the capped getter) --
    // the client's getStatUp 0x1dc9040. The linked-beast flat term is 0 without a beast (named gap above).
    for (int i = 0; i < 6; ++i)
    {
        out.statPer[i]      = passives.passiveStatTotal(kParamIdx[i], view.master.tribe, view.master.nvType, eq, false);
        const int perCapped = passives.passiveStatTotal(kParamIdx[i], view.master.tribe, view.master.nvType, eq, true);
        out.statValue[i] =
            static_cast<int>(calcPercent(static_cast<double>(out.origin[i]), static_cast<float>(perCapped)));
    }

    // Right column: atk/mag rows take the both-hands arms + list 99; other rows list 99 + the list-10003 twin
    // when a passive exists ((tdIdx | 1) != 3); TDW swaps in the 0x1c2bab4 getter. Values: calcPercent(ex, per).
    for (int i = 0; i < 6; ++i)
    {
        const int statEnum = kStatEnum[i];
        int base           = 0;
        if (statEnum == 3)
            base = passives.bothHandsAtkUpPer(false, eq) + passives.bothHandsStatupHandPer(kTdIdx[i], false, eq) +
                   equipOneWeaponStatusUpPer(passives, view, statEnum, false);
        else if (statEnum == 6)
            base = passives.bothHandsIntlUpPer(false, eq) + passives.bothHandsStatupHandPer(kTdIdx[i], false, eq) +
                   equipOneWeaponStatusUpPer(passives, view, statEnum, false);
        else
            base = equipOneWeaponStatusUpPer(passives, view, statEnum, false);
        if ((kTdIdx[i] | 1) != 3 && passives.exist(10003))
            base += passives.bothHandsStatUpPer(kTdIdx[i], out.equipStatType == 1);
        out.tdPer[i]       = base;
        const int valuePer = out.equipStatType == 3 ? passives.dualWieldStatusupHandPer(statEnum, true, eq) : base;
        out.tdValue[i] = static_cast<int>(calcPercent(static_cast<double>(out.ex[i]), static_cast<float>(valuePer)));
    }
    return out;
}

namespace
{
struct FoldFixture
{
    int unitId;
    long long instanceId;
    const char* lines[11];  // the contract's acceptance table, verbatim -- the gate re-derives them
};
}  // namespace

int runUnitDetailFoldSelfCheck()
{
    static const FoldFixture kFixtures[] = {
        {100000202,
         1729958734001,
         {"UNITDETAILFOLD: unit=100000202 instance=1729958734001 lv=10", "UNITDETAILFOLD: total=581/24/38/44/22/18",
          "UNITDETAILFOLD: origin=581/24/23/20/22/18", "UNITDETAILFOLD: ex=0/0/15/24/0/0",
          "UNITDETAILFOLD: esper=0/0/0/0/0/0", "UNITDETAILFOLD: visions=0/0/0/0/0/0",
          "UNITDETAILFOLD: limitNum=0/0/0/0/0/0", "UNITDETAILFOLD: limitMaxBase=900/150/65/65/65/65",
          "UNITDETAILFOLD: overLimit=0/0/0/0/0/0", "UNITDETAILFOLD: rateUp=000000 equipStatType=4",
          "UNITDETAILFOLD: passive statPer=0/0/0/0/0/0 statValue=0/0/0/0/0/0 tdPer=0/0/0/0/0/0 tdValue=0/0/0/0/0/0"}},
        {100000315,
         1729958734006,
         {"UNITDETAILFOLD: unit=100000315 instance=1729958734006 lv=80", "UNITDETAILFOLD: total=2670/189/88/92/115/98",
          "UNITDETAILFOLD: origin=2670/146/88/92/115/98", "UNITDETAILFOLD: ex=0/0/0/0/0/0",
          "UNITDETAILFOLD: esper=0/0/0/0/0/0", "UNITDETAILFOLD: visions=0/0/0/0/0/0",
          "UNITDETAILFOLD: limitNum=0/0/0/0/0/0", "UNITDETAILFOLD: limitMaxBase=900/150/65/65/65/65",
          "UNITDETAILFOLD: overLimit=0/0/0/0/0/0", "UNITDETAILFOLD: rateUp=000000 equipStatType=4",
          "UNITDETAILFOLD: passive statPer=0/30/0/0/0/0 statValue=0/43/0/0/0/0 tdPer=0/0/0/0/0/0 tdValue=0/0/0/0/0/0"}},
    };
    int fails = 0;
    for (const FoldFixture& f : kFixtures)
    {
        const UnitView v            = unitView(f.unitId, f.instanceId);
        const UnitStatusBreakdown b = unitDetailStatusBreakdown(v);
        char rateUp[8]              = {};
        for (int i = 0; i < 6; ++i)
            rateUp[i] = b.rateUp[i] ? '1' : '0';
        const std::string computed[11] = {
            std::string("UNITDETAILFOLD: unit=") + std::to_string(f.unitId) +
                " instance=" + std::to_string(f.instanceId) + " lv=" + std::to_string(v.inst.lv),
            "UNITDETAILFOLD: total=" + join6(b.total),
            "UNITDETAILFOLD: origin=" + join6(b.origin),
            "UNITDETAILFOLD: ex=" + join6(b.ex),
            "UNITDETAILFOLD: esper=" + join6(b.esper),
            "UNITDETAILFOLD: visions=" + join6(b.visions),
            "UNITDETAILFOLD: limitNum=" + join6(b.limitNum),
            "UNITDETAILFOLD: limitMaxBase=" + join6(b.limitMaxBase),
            "UNITDETAILFOLD: overLimit=" + join6(b.overLimit),
            std::string("UNITDETAILFOLD: rateUp=") + rateUp + " equipStatType=" + std::to_string(b.equipStatType),
            "UNITDETAILFOLD: passive statPer=" + join6i(b.statPer) + " statValue=" + join6(b.statValue) +
                " tdPer=" + join6i(b.tdPer) + " tdValue=" + join6(b.tdValue),
        };
        for (int i = 0; i < 11; ++i)
        {
            printf("%s\n", computed[i].c_str());
            if (computed[i] != f.lines[i])
            {
                printf("UNITDETAILFOLD: FAIL line %d of unit %d: got '%s' want '%s'\n", i, f.unitId,
                       computed[i].c_str(), f.lines[i]);
                ++fails;
            }
        }
    }
    if (fails == 0)
        printf("UNITDETAILFOLD: PASS\n");
    else
        printf("UNITDETAILFOLD: FAIL %d line(s) differ from the acceptance table\n", fails);
    return fails == 0 ? 0 : 1;
}
