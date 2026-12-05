// UnitView.cpp -- see UnitView.h. The resolution order and the validation contract are the point of this
// file: the master row is recovered data, the instance row is authored, and a contradiction between them
// is REPORTED (never trusted, never silently fixed) -- the rule `tools/host/player_state/README.md` sets.

#include "UnitView.h"

#include <cstdio>
#include <set>

#include "core/Log.h"

namespace
{
// `unitView()` is called by every consumer of a unit and must not spam the log, so the model line and the
// validation print once per id per run. The set is file-local: nothing outside needs to know.
bool firstReport(long long key)
{
    static std::set<long long> seen;
    return seen.insert(key).second;
}
}  // namespace

int UnitView::levelSlot() const
{
    if (!found)
        return -1;
    if (inst.lv <= 1)
        return 0;
    if (master.maxLv > 0 && inst.lv >= master.maxLv)
        return 1;
    return -1;  // between the endpoints -- the consumer derives it from the curve
}

UnitView unitView(int unitId)
{
    // The id-only form: the roster's FIRST row for the master. A caller that holds an instance (`PartySlot`,
    // the deck, the save) must pass it -- two copies of one master have different levels and gear.
    return unitView(unitId, 0);
}

UnitView unitView(int unitId, long long instanceId)
{
    UnitView v;
    v.id         = unitId;
    v.instanceId = instanceId != 0 ? instanceId : playerState().instanceOfUnit(unitId);
    v.master     = lookupUnit(unitId);
    v.found      = v.master.found;

    const std::string rowPath = res::file(playerState().dir, "UserUnitInfo.tsv");
    const auto* row = instanceId != 0 ? playerState().unitRowByInstance(instanceId) : playerState().unitRow(unitId);
    if (row != nullptr)
    {
        v.inst.have    = true;
        const auto num = [row](const char* key, long long dflt) {
            const auto it = row->find(key);
            return it == row->end() ? dflt : std::atoll(it->second.c_str());
        };
        v.inst.lv     = (int)num("lv", 0);
        v.inst.exp    = num("exp", 0);
        v.inst.lbLv   = (int)num("lbLv", 0);
        v.inst.trust  = (int)num("trust", 0);
        v.inst.nvExLv = (int)num("nvExLv", 0);
        // `getLimitExLvNum` -- the instance's own EX level; absent rows read 0 (the client's unset state).
        v.inst.limitExLv = (int)num("limitExLv", 0);
        // 0 = unset, which is how our server serves it (`Z06cK4Qi` absent) and triggers the client's
        // own fallback to the unit's row (`HostData.h`), not the series root's rarity.
        v.inst.firstGetUnitId = (int)num("firstGetUnitId", 0);
        v.inst.favorite       = (int)num("favorite", 0);
    }

    // No authored row: the reference presentation is `maxLv` -- exactly what the detail screen showed
    // before this model existed, so the absence changes nothing on screen and is stated in the report.
    if (!v.inst.have)
        v.inst.lv = v.master.maxLv;

    // The dev override, so a run can exercise any level without editing the fixture. It is applied
    // AFTER the row for that reason: the probe is the one thing that must outrank authored data.
    const std::string wantLv = envStr("PROBE_UNIT_LEVEL", "");
    if (wantLv == "1")
        v.inst.lv = 1;
    else if (wantLv == "max")
        v.inst.lv = v.master.maxLv;
    else if (!wantLv.empty())
    {
        const int n = std::atoi(wantLv.c_str());
        if (n >= 1)
        {
            if (v.master.maxLv > 0 && n > v.master.maxLv)
            {
                printf("UNITVIEW: PROBE_UNIT_LEVEL=%d clamps to maxLv=%d\n", n, v.master.maxLv);
                v.inst.lv = v.master.maxLv;
            }
            else
                v.inst.lv = n;
        }
        else
            printf("UNITVIEW: PROBE_UNIT_LEVEL=%s is not '1', 'max' or a positive integer -- ignored\n",
                   wantLv.c_str());
    }

    // The equipped slots resolve on every call (the stat fold needs them); the print below is once.
    for (const auto& [slot, itemId] : unitEquipSlotsByInstance(v.instanceId, unitId))
    {
        UnitEquipSlot e;
        e.slot   = slot;
        e.itemId = itemId;
        e.item   = equipItem(itemId);
        e.owned  = equipIsOwned(itemId);
        v.equip.push_back(e);
    }

    if (!firstReport(v.instanceId != 0 ? v.instanceId : static_cast<long long>(unitId)))
        return v;

    if (!v.master.found)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("UNITVIEW: %d -- no master row in unit_index.tsv; nothing can be drawn from it", unitId),
                   {{"logical", std::to_string(unitId)}, {"kind", "master_row"}});
        return v;
    }

    const std::string provenance = v.inst.have ? "row " + rowPath : "no authored row -- defaults (lv=maxLv)";
    printf(
        "UNITVIEW: %d '%s' master(rarity=%d maxLv=%d) inst(lv=%d exp=%lld lbLv=%d trust=%d nvExLv=%d "
        "favorite=%d) %s\n",
        unitId, v.master.nameEn.c_str(), v.master.rarity, v.master.maxLv, v.inst.lv, v.inst.exp, v.inst.lbLv,
        v.inst.trust, v.inst.nvExLv, v.inst.favorite, provenance.c_str());

    // The equipped items -- each slot's master row and ownership, printed once. An unknown or unowned item
    // is a NAMED reason for the fold to skip it, not a silent zero.
    for (const UnitEquipSlot& e : v.equip)
    {
        if (e.item == nullptr)
        {
            logx::emit(
                logx::Cat::Content, logx::Level::Error, "content.missing",
                logx::fmt("UNITVIEW: equip slot %d item %d -- no master row in equip_index.tsv; it "
                          "contributes nothing",
                          e.slot, e.itemId),
                {{"logical", std::to_string(e.itemId)}, {"kind", "master_row"}, {"slot", std::to_string(e.slot)}});
            continue;
        }
        if (!e.owned)
        {
            printf(
                "UNITVIEW: equip slot %d item %d '%s' -- equipped but NOT OWNED; the client's item lookup "
                "is null (unit_equip_display.md §3) and it contributes nothing\n",
                e.slot, e.itemId, e.item->nameJp.c_str());
            continue;
        }
        printf("UNITVIEW: equip slot %d item %d '%s' cat=%d ATK+%lld DEF+%lld HP+%lld MP+%lld MAG+%lld SPR+%lld\n",
               e.slot, e.itemId, e.item->nameJp.c_str(), e.item->category, e.item->atk, e.item->def, e.item->hp,
               e.item->mp, e.item->mag, e.item->spr);
    }

    int failed = 0;
    if (v.inst.lv < 1 || (v.master.maxLv > 0 && v.inst.lv > v.master.maxLv))
    {
        printf("UNITVIEW: VALIDATE lv inside [1, maxLv]  [FAIL] (authored %d vs master %d)\n", v.inst.lv,
               v.master.maxLv);
        ++failed;
    }
    if (v.inst.favorite != 0 && v.inst.favorite != 1)
    {
        printf("UNITVIEW: VALIDATE favorite in {0,1}  [FAIL] (authored %d)\n", v.inst.favorite);
        ++failed;
    }
    if (v.inst.exp < 0 || v.inst.lbLv < 0 || v.inst.trust < 0 || v.inst.nvExLv < 0)
    {
        printf("UNITVIEW: VALIDATE carried fields non-negative  [FAIL] (exp=%lld lbLv=%d trust=%d nvExLv=%d)\n",
               v.inst.exp, v.inst.lbLv, v.inst.trust, v.inst.nvExLv);
        ++failed;
    }
    if (failed == 0)
        printf("UNITVIEW: VALIDATE lv inside [1, maxLv] + favorite in {0,1} + fields non-negative  [OK]\n");
    else
        printf("UNITVIEW: VALIDATE %d check(s) FAILED -- the row contradicts the recovered data\n", failed);
    return v;
}

int unitTotalStat(const UnitView& v, int statIndex)
{
    return unitTotalStatAt(v, statIndex, v.inst.lv);
}

int unitTotalStatAt(const UnitView& v, int statIndex, int level)
{
    const int base = unitStatAt(v.master, statIndex, level);
    if (base < 0)
        return -1;
    long long total = base;
    for (const UnitEquipSlot& e : v.equip)
    {
        if (e.item == nullptr || !e.owned)
            continue;  // the client's own read path: an unresolvable item contributes nothing
        switch (statIndex)
        {
        case 0:
            total += e.item->hp;
            break;
        case 1:
            total += e.item->mp;
            break;
        case 2:
            total += e.item->atk;
            break;
        case 3:
            total += e.item->def;
            break;
        case 4:
            total += e.item->mag;
            break;
        case 5:
            total += e.item->spr;
            break;
        default:
            return -1;
        }
    }
    return static_cast<int>(total);
}
