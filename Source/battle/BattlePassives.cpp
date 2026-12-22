// BattlePassives.cpp -- the client's passive list, its consumers, and the fixture's one reader; every rule names
// the instruction it mirrors. Its own module because the passive list is the stat formula's input and each consumer
// reads it in place (`BattlePassives.h` carries the contracts); the model's limits are named in the header.
// OURS: the AUTHORED fixture (`PROBE_VC_LEARN`, `playerState()`) and the PASSIVE/BATTLEDMG console lines.

#include "BattlePassives.h"
#include "core/Log.h"
#include "BattleUnitTick.h"  // `reportUnported`: the one `battle.unported` emitter
#include <set>
#include "HostData.h"
#include "UnitAbilities.h"
#include "UnitView.h"
#include "BattleContent.h"
#include "res/ResourceProvider.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#include "BattleState.h"

namespace
{
std::string trimmed(const std::string& s)
{
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos)
        return std::string();
    const auto e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

// `CommonUtils::parseIntList(str, sep)`: each token through `StrToInt`, an unparseable one reading 0 (the buff layer's
// behaviour); empty input yields an EMPTY list, which the gate reads as "cannot match", never "matches everything".
std::vector<std::string> splitOn(const std::string& s, char sep)
{
    std::vector<std::string> out;
    std::string cur;
    for (char c : s)
    {
        if (c == sep)
        {
            out.push_back(cur);
            cur.clear();
        }
        else
            cur.push_back(c);
    }
    out.push_back(cur);
    return out;
}

/** A list test as the coefficient gate performs it: non-empty, first element non-zero, and it CONTAINS the value.
 *  (`[0] != 0` is the client's own guard -- a list that starts with 0 is treated as absent.) */
bool containsAsId(const std::vector<std::string>& toks, int value)
{
    if (toks.empty())
        return false;
    if (std::atoi(toks[0].c_str()) == 0)
        return false;
    for (const std::string& t : toks)
        if (std::atoi(t.c_str()) == value)
            return true;
    return false;
}

/** The gate's fallback: all three raw strings are exactly the literal "0". */
bool allThreeAreZero(const std::vector<std::string>& a,
                     const std::vector<std::string>& b,
                     const std::vector<std::string>& c)
{
    const auto one = [](const std::vector<std::string>& v) { return v.size() == 1 && trimmed(v[0]) == "0"; };
    return one(a) && one(b) && one(c);
}
}  // namespace

int BattlePassiveParam::param(int i) const
{
    if (i < 0 || static_cast<std::size_t>(i) >= params.size())
        return 0;  // the client's own bounds test returns 0 rather than throwing
    return std::atoi(params[static_cast<std::size_t>(i)].c_str());  // `getParam` = `StrToInt(strParams[i])`
}

const std::string& BattlePassiveParam::strParam(int i) const
{
    static const std::string empty;
    if (i < 0 || static_cast<std::size_t>(i) >= strParams.size())
        return empty;
    return strParams[static_cast<std::size_t>(i)];
}

std::vector<const BattlePassiveParam*> BattleUnitPassiveList::getList(int procId) const
{
    std::vector<const BattlePassiveParam*> out;
    for (const BattlePassiveParam& p : _list)
        if (p.procId == procId)
            out.push_back(&p);
    return out;
}

int BattleUnitPassiveList::elementDmgUpPer(int slot, bool magic) const
{
    if (slot < 0 || slot > 7)
        return 0;  // the client's own `cmp w1,#7 ; b.hi` guard
    int sum = 0;
    for (const BattlePassiveParam* p : getList(magic ? 93 : 91))
        sum += p->param(slot);
    return sum > 299 ? 300 : sum;  // 0x1c1d294 -- POSITIVE side only, per list
}

int BattleUnitPassiveList::elementDmgDownPer(int slot, bool magic) const
{
    if (slot < 0 || slot > 7)
        return 0;
    int sum = 0;
    for (const BattlePassiveParam* p : getList(magic ? 94 : 92))
        sum += p->param(slot);
    return sum > 299 ? 300 : sum;
}

int BattleUnitPassiveList::totalParam(int procId, int paramIdx, int max) const
{
    // `BattleUnitPassive::getTotalParam(procID, paramIdx, max)` 0x1c19270: a float sum of `getParam(paramIdx)` over the
    // list, clamped to `max` only when `max > 0` (0x1c192d8-0x1c192fc); the LB term calls `getTotalParam(0x44, 0, -1)`.
    float total = 0.0f;
    for (const BattlePassiveParam* p : getList(procId))
        total += static_cast<float>(p->param(paramIdx));
    if (max > 0 && total > static_cast<float>(max))
        total = static_cast<float>(max);
    return static_cast<int>(total);
}

int BattleUnitPassiveList::elemResistPer(int elem) const
{
    // `getElemResistPer` 0x1c19318: list 38 at `getParam(elem-1)`, float-summed; the total is
    // clamped at 200 ONCE after the loop (0x1c1938c); truncation on return.
    float total = 0.0f;
    for (const BattlePassiveParam* p : getList(38))
        total += static_cast<float>(p->param(elem - 1));
    if (total > 200.0f)
        total = 200.0f;
    return static_cast<int>(total);
}

int BattleUnitPassiveList::elemResist(int elem, const std::vector<EquipForPassive>& equip) const
{
    // `getElemResist` 0x1c19010: list 3 flat at `getParam(elem-1)`; list 76 adds `getParam(elem)`
    // once per MATCHING `&`-category in raw slot 0 (no break -- two matches add twice).
    float total = 0.0f;
    for (const BattlePassiveParam* p : getList(3))
        total += static_cast<float>(p->param(elem - 1));
    for (const BattlePassiveParam* p : getList(76))
    {
        if (p->params.empty() || p->params[0].empty())
            continue;
        for (const std::string& cat : splitOn(p->params[0], '&'))
        {
            bool any = false;
            for (const EquipForPassive& e : equip)
                if (e.id != 0 && e.category == std::atoi(cat.c_str()))
                    any = true;
            if (any)
                total += static_cast<float>(p->param(elem));
        }
    }
    return static_cast<int>(total);
}

int BattleUnitPassiveList::statusResist(int statusId) const
{
    // `getStatusResist` 0x1c195b8: list 2 at `getParam(statusId-1)` -- the RAW slot, no bad-state
    // remap on the passive side (the map indexes the stored equip/unit/VC arrays only).
    return totalParam(2, statusId - 1, -1);
}

int BattleUnitPassiveList::statusResistStop() const
{
    return totalParam(55, 4, -1);  // `getStatusResistStop` 0x1c196d0
}

int BattleUnitPassiveList::statusResistCharm() const
{
    return totalParam(55, 5, -1);  // `getStatusResistCharm` 0x1c1964c
}

int BattleUnitPassiveList::statusResistBerserk() const
{
    return totalParam(55, 6, -1);  // `getStatusResistBerserk` 0x1c19754
}

int BattleUnitPassiveList::debuffResist(int idx) const
{
    return totalParam(55, idx, -1);  // `getDebuffResist` 0x1c197d8 -- direct index, no slot shift
}

int BattleUnitPassiveList::equipCategoryStatUpPer(int statIdx, const std::vector<EquipForPassive>& equip) const
{
    float total = 0.0f;
    for (const BattlePassiveParam* p : getList(6))
    {
        const int category = p->param(0);
        const int mode     = p->param(7);  // `isEquipCategory`'s second argument
        // mode 0 = any item of the category; 1 = a TWO-HAND-ONLY one (`+0xd8==1 && +0xda==1`, 0x1c658f0); 2 = that
        // OR the unit's `[0xe18]` getter, still unidentified -- modes 1/2 refuse when the two-hand columns are absent.
        bool matched = false, refused = false;
        for (const EquipForPassive& e : equip)
        {
            if (e.category != category)
                continue;
            if (mode == 0)
            {
                matched = true;
                break;
            }
            // modes 1 and 2 are the SAME test: mode 2 adds `unit->[0xe18]()`, `BattleUnit::isBothHands()` 0x1bf3eec --
            // a `mov w0, wzr; ret` STUB in v9.0.0 (vtable reloc 0x367b550; `probe.py vtable 10BattleUnit 0xe18`).
            if (mode == 1 || mode == 2)
            {
                if (!e.twoHandKnown)
                {
                    refused = true;
                    break;
                }
                if (e.twoHandOnly)
                {
                    matched = true;
                    break;
                }
                continue;
            }
            refused = true;  // any other mode value: there is no data for it
            break;
        }
        if (refused)
        {
            printf(
                "BATTLEDMG: list-6 equip category %d asks mode %d -- the item master carries no two-hand "
                "columns, so this row contributes 0 and is named here\n",
                category, mode);
            continue;
        }
        if (matched)
            total += static_cast<float>(p->param(statIdx));
    }
    return static_cast<int>(total);
}

int BattleUnitPassiveList::equipIdStatUpPer(int statIdx, const std::vector<EquipForPassive>& equip) const
{
    float total = 0.0f;
    for (const BattlePassiveParam* p : getList(74))
    {
        const int mode = p->param(7);  // modes 1 and 2 are one test: `isBothHands()` 0x1bf3eec is a stub
        if (mode != 0 && mode != 1 && mode != 2)
        {
            printf(
                "BATTLEDMG: list-74 equip-id row asks mode %d -- there is no data for it, so this row "
                "contributes 0 and is named here\n",
                mode);
            continue;
        }
        const std::string& csv = p->strParam(0);
        if (csv.empty())
            continue;
        // the DISTINCT equipped ids the CSV names (`sort` + `unique` in the client); mode 1 keeps only a
        // two-hand-only item, and refuses when the item-master artifact carries no two-hand columns
        std::vector<int> seen;
        bool refused = false;
        for (const EquipForPassive& e : equip)
        {
            bool listed = false;
            for (const std::string& tok : splitOn(csv, ','))
                if (std::atoi(tok.c_str()) == e.id)
                {
                    listed = true;
                    break;
                }
            if (!listed)
                continue;
            if (mode == 1 || mode == 2)
            {
                if (!e.twoHandKnown)
                {
                    refused = true;
                    break;
                }
                if (!e.twoHandOnly)
                    continue;
            }
            if (std::find(seen.begin(), seen.end(), e.id) == seen.end())
                seen.push_back(e.id);
        }
        if (refused)
        {
            printf(
                "BATTLEDMG: list-74 equip-id row asks mode 1 -- the item master carries no two-hand columns, "
                "so this row contributes 0 and is named here\n");
            continue;
        }
        if (!seen.empty())
            total += static_cast<float>(p->param(statIdx) * static_cast<int>(seen.size()));
    }
    return static_cast<int>(total);
}

int BattleUnitPassiveList::elementWeaponStatUpPer(int paramIdx, const std::vector<EquipForPassive>& equip) const
{
    const EquipForPassive* hand1 = equip.empty() ? nullptr : &equip[0];     // the client's ids[0]
    const EquipForPassive* hand2 = equip.size() > 1 ? &equip[1] : nullptr;  // and ids[1]
    float total                  = 0.0f;
    for (const BattlePassiveParam* p : getList(10004))
    {
        const int value       = p->param(paramIdx);
        const std::string& es = p->strParam(0);
        int sum               = 0;
        for (const std::string& tok : splitOn(es, '&'))  // the client parses this token with `&` (0x309cc46)
        {
            const int e = std::atoi(tok.c_str());
            if (e < 0 || e > 7)
                continue;
            if (hand1 != nullptr)
                sum += hand1->elemAtk[e];
            if (hand2 != nullptr)
                sum += hand2->elemAtk[e];
        }
        if (sum > 0)
            total += static_cast<float>(value);
    }
    return static_cast<int>(total);
}

int BattleUnitPassiveList::tribeStatUpPer(int paramIdx, const std::string& tribeCsv) const
{
    if (tribeCsv.empty())
        return 0;
    float total = 0.0f;
    for (const BattlePassiveParam* p : getList(7))
    {
        const int need = p->param(0);
        for (const std::string& tok : splitOn(tribeCsv, ','))
        {
            if (std::atoi(tok.c_str()) == need)
            {
                total += static_cast<float>(p->param(paramIdx + 1));  // the VALUE sits at param[1]
                break;
            }
        }
    }
    return static_cast<int>(total);
}

int BattleUnitPassiveList::criticalUpPer() const
{
    const int total = totalParam(1, 6, /*max=*/0);  // max 0 leaves `totalParam` unclamped
    if (total < 0)
        return 0;
    return total > 300 ? 300 : total;
}

// ---- the equip-percent family ------------------------------------------------------------------------

bool BattleUnitPassiveList::isAppliedBothHands(int mode, const std::vector<EquipForPassive>& equip)
{
    // `isAppliedBothHands(int)` 0x1bd7354: the FIRST equipped id (`ids[0]`, `ids[1]` if `ids[0] == 0`) through
    // `getEquipItemMst` (`[x0,#0x728]`), then the mode's predicate; null master = false; slot 1 is `ids[0]`.
    const EquipForPassive* first = nullptr;
    for (const EquipForPassive& e : equip)
        if (e.slot == 1)
            first = &e;
    if (first == nullptr)
        for (const EquipForPassive& e : equip)
            if (e.slot == 2)
                first = &e;
    if (first == nullptr)
        return false;
    switch (mode)
    {
    case 0:
        return first->isOneHand;  // `EquipItemMst::isOneHandWeapon` 0x1c667b0
    case 1:
        return first->twoHandOnly;  // `isTwoHandOnlyWeapon` 0x1c658f0
    case 2:
        return first->isWeapon;  // `isWeapon` 0x1c65914
    default:
        return false;
    }
}

bool BattleUnitPassiveList::isBothHands(const std::vector<EquipForPassive>& equip) const
{
    // `BattleCharacter::isBothHands()` 0x1c2c8d4: TWO equipped hands fall to `mov w0, wzr` -- dual-wield is NOT this;
    // it is a list-13/70 passive + one hand's weapon (`isEnabledBothHands` 0x1c66840, union = `isWeapon` 0x1c65914).
    if (!exist(13) && !exist(70))
        return false;
    const EquipForPassive* right = nullptr;
    const EquipForPassive* left  = nullptr;
    for (const EquipForPassive& e : equip)
    {
        if (e.slot == 1)
            right = &e;
        else if (e.slot == 2)
            left = &e;
    }
    if (right != nullptr && left != nullptr)
        return false;  // both hands hold an item: the client returns 0 here
    const EquipForPassive* one = right != nullptr ? right : left;
    if (one == nullptr)
        return false;
    return one->isWeapon;
}

int BattleUnitPassiveList::bothHandsUpPer(int paramIdx, const std::vector<EquipForPassive>& equip, int cap) const
{
    // `getBothHandsUpPer(int paramIdx, int cap)` 0x1c184dc: walk `getList(13)`, `getParam(2)` through
    // `isAppliedBothHands`, sum `getParam(paramIdx)`; the cap is a MINIMUM, only when `cap >= 1` (`cmp/csel lt`).
    int total = 0;
    for (const BattlePassiveParam* p : getList(13))
    {
        if (!isAppliedBothHands(p->param(2), equip))
            continue;
        total += p->param(paramIdx);
    }
    if (cap >= 1 && total > cap)
        total = cap;
    return total;
}

int BattleUnitPassiveList::equipPercentUnmodelled(const std::vector<EquipForPassive>& /*equip*/) const
{
    // list 10003 (`getBothHandsStatupPer` 0x1c2b8cc: `exist(0x2713)`, `getParam(2)` for ATK) and list 99
    // (`getEquipOneWeaponStatusUpPer` 0x1c2bdfc) join perA over the same test; neither is implemented, only counted.
    return static_cast<int>(getList(10003).size() + getList(99).size());
}

int BattleUnitPassiveList::equipAtkUpPer(const std::vector<EquipForPassive>& equip) const
{
    // `getOneHandOrTwoHandsStatsuUpPer(3, 1)` 0x1c2c058's ATK arm, minus two unmodelled lists: `getBothHandsAtkupPer`
    // 0x1c2b870 = the `isBothHands` gate, `getBothHandsUpPer(0, 400)`, then [0,400] (`csel`/`bic` 0x1c2c110-0x1c2c11c).
    if (!isBothHands(equip))
        return 0;
    const int missing = equipPercentUnmodelled(equip);
    if (missing != 0)
        printf(
            "PASSIVE: the equip percent has %d unmodelled term(s) (list 10003 %zu / list 99 %zu) -- the ATK "
            "total is LOW by their share\n",
            missing, getList(10003).size(), getList(99).size());
    int per = bothHandsUpPer(0, equip, 400);
    if (per < 0)
        per = 0;
    return per > 400 ? 400 : per;
}

int BattleUnitPassiveList::bothHandsStatUpPer(int paramIdx, bool isTdh) const
{
    // `getBothHandsStatUpPer` 0x1c188dc: list 10003; skip when `getParam(6)` is 0 (the `type == 1` caller)
    // or 1 (any other); the value sits at `getParam(paramIdx)`.
    int total = 0;
    for (const BattlePassiveParam* p : getList(10003))
    {
        const int flag = p->param(6);
        if (flag == (isTdh ? 0 : 1))
            continue;
        total += p->param(paramIdx);
    }
    return total;
}

int BattleUnitPassiveList::dualWieldStatusUpPer(int statEnum) const
{
    // `getDualWieldStatusUpPer` 0x1c189d0: statEnum 3..6; list 69's `getParam(0)` must equal token 0x2f43b74;
    // the value sits at `getParam(1)`.
    static constexpr int kToken[4] = {1, 2, 4, 3};
    if (statEnum < 3 || statEnum > 6)
        return 0;
    const int token = kToken[statEnum - 3];
    int total       = 0;
    for (const BattlePassiveParam* p : getList(69))
        if (p->param(0) == token)
            total += p->param(1);
    return total;
}

int BattleUnitPassiveList::bothHandsStatupHandPer(int paramIdx,
                                                  bool cap,
                                                  const std::vector<EquipForPassive>& equip) const
{
    // `getBothHandsStatupPer` 0x1c2b8cc: exist(10003) + EXACTLY one hand (0x1c2b940's XOR), that hand passing
    // isEnabledBothHands 0x1c66840; rows add when `getParam(6) == 1 || !isTwoHandOnly`; `cap` keeps <= 400.
    if (!exist(10003))
        return 0;
    const EquipForPassive* right = nullptr;
    const EquipForPassive* left  = nullptr;
    for (const EquipForPassive& e : equip)
    {
        if (e.slot == 1)
            right = &e;
        else if (e.slot == 2)
            left = &e;
    }
    if ((right != nullptr) == (left != nullptr))
        return 0;  // both hands filled or both empty
    const EquipForPassive* hand = right != nullptr ? right : left;
    if (!(hand->isWeapon && (hand->isOneHand || hand->twoHandOnly)))
        return 0;
    int total = 0;
    for (const BattlePassiveParam* p : getList(10003))
        if (p->param(6) == 1 || !hand->twoHandOnly)
            total += p->param(paramIdx);
    if (cap && total > 399)
        total = 400;
    return total;
}

int BattleUnitPassiveList::dualWieldStatusupHandPer(int statEnum,
                                                    bool cap,
                                                    const std::vector<EquipForPassive>& equip) const
{
    // `getDualWieldStatusupPer` 0x1c2bab4, traced: isDualWield gate (exist(0xe); tail unread -- LEAD), list 69
    // token; paramSize < 3 / empty strParam(2) add `getParam(1)`, else count == sticky hand matches (0x1c2bcf8).
    if (!exist(0xe))
        return 0;
    if (statEnum < 3 || statEnum > 6)
        return 0;
    static constexpr int kToken[4] = {1, 2, 4, 3};
    int rightCate                  = 0;
    int leftCate                   = 0;
    for (const EquipForPassive& e : equip)
    {
        if (e.slot == 1)
            rightCate = e.category;
        else if (e.slot == 2)
            leftCate = e.category;
    }
    const std::vector<const BattlePassiveParam*> rows = getList(69);
    if (rows.empty())
        return 0;
    const int token = kToken[statEnum - 3];
    int total       = 0;
    for (const BattlePassiveParam* p : rows)
    {
        if (p->param(0) != token)
            continue;
        if (static_cast<int>(p->params.size()) < 3 || p->strParam(2).empty())
        {
            total += p->param(1);
            continue;
        }
        std::vector<int> cats;
        for (const std::string& tok : splitOn(p->strParam(2), '&'))
            cats.push_back(std::atoi(tok.c_str()));  // `CommonUtils::parseIntList(s, "&")`
        if (cats.empty() || cats[0] == 0)
        {
            total += p->param(1);
            continue;
        }
        bool leftMatch = false, rightMatch = false;
        for (const int c : cats)
        {
            if (!leftMatch && c == leftCate)
                leftMatch = true;
            if (!rightMatch && c == rightCate)
                rightMatch = true;
        }
        if (static_cast<int>(cats.size()) == (leftMatch ? 1 : 0) + (rightMatch ? 1 : 0))
            total += p->param(1);
    }
    if (cap)
    {
        if (total > 399)
            total = 400;
        if (total < 0)
            total = 0;
    }
    return total;
}

int BattleUnitPassiveList::bothHandsAtkUpPer(bool cap, const std::vector<EquipForPassive>& equip) const
{
    // `getBothHandsAtkupPer` 0x1c2b870: the isBothHands gate, then list 13 `getBothHandsUpPer(0, cap?400:-1)`.
    if (!isBothHands(equip))
        return 0;
    return bothHandsUpPer(0, equip, cap ? 400 : -1);
}

int BattleUnitPassiveList::bothHandsIntlUpPer(bool cap, const std::vector<EquipForPassive>& equip) const
{
    // `getBothHandsIntlupPer` 0x1c2ba58: the same gate over list 70 `getBothHandsIntlUpPer(0, ...)` 0x1c185c0
    // -- getBothHandsUpPer's twin: getList(70), isAppliedBothHands gate, min-cap.
    if (!isBothHands(equip))
        return 0;
    int total = 0;
    for (const BattlePassiveParam* p : getList(70))
    {
        if (!isAppliedBothHands(p->param(2), equip))
            continue;
        total += p->param(0);
    }
    const int capVal = cap ? 400 : -1;
    if (capVal >= 1 && total > capVal)
        total = capVal;
    return total;
}

int BattleUnitPassiveList::breakDamageUpPer(int category) const
{
    int total = 0;
    for (const BattlePassiveParam& p : _list)
    {
        if (p.procId != 0x5f)  // list 95
            continue;
        const int cat = p.param(0);
        if (cat != 0 && cat != category)  // 0 = any damage type
            continue;
        total += p.param(1);
    }
    return std::max(0, std::min(300, total));  // the client's own clamp
}

int BattleUnitPassiveList::breakTakenDamageUpPer(int category) const
{
    int total = 0;
    for (const BattlePassiveParam& p : _list)
    {
        if (p.procId != 0x60)  // list 96
            continue;
        const int cat = p.param(0);
        if (cat != 0 && cat != category)
            continue;
        total += p.param(1);
    }
    return std::max(0, std::min(999, total));
}

bool BattleUnitPassiveList::coeffGateOk(const BattlePassiveParam& p,
                                        int skillId,
                                        int processType,
                                        int attackType,
                                        bool isLb,
                                        bool b2,
                                        bool attackTypeKnown)
{
    const std::vector<std::string> l0 =
        p.strParams.size() > 0 ? splitOn(p.strParams[0], '&') : std::vector<std::string>();
    const std::vector<std::string> l1 =
        p.strParams.size() > 1 ? splitOn(p.strParams[1], '&') : std::vector<std::string>();
    const std::vector<std::string> l2 =
        p.strParams.size() > 2 ? splitOn(p.strParams[2], '&') : std::vector<std::string>();
    // T1 -- the SKILL ID, only consulted when this is an LB action.
    if (isLb && containsAsId(l0, skillId))
        return true;
    // `b2` skips the L1/L2 tests (the client's own `L_ce8` branch).
    if (b2)
        return allThreeAreZero(l0, l1, l2);
    // T2 -- the ability's ATTACK TYPE, not evaluable (the column is not carried): the caller passes
    // `attackTypeKnown = false` and the test is skipped with a printed notice; skipping can only UNDER-count.
    const bool t2 = attackTypeKnown && containsAsId(l1, attackType);
    // T3 -- the PROCESS TYPE the host already dispatches on.
    const bool t3 = containsAsId(l2, processType);
    return t2 || t3 || allThreeAreZero(l0, l1, l2);
}

int BattleUnitPassiveList::coefficientUp(int skillId,
                                         int processType,
                                         int attackType,
                                         bool isLb,
                                         bool b2,
                                         bool attackTypeKnown) const
{
    int total = 0;
    for (const BattlePassiveParam* p : getList(73))
        if (coeffGateOk(*p, skillId, processType, attackType, isLb, b2, attackTypeKnown))
            total += p->param(3);
    return total;
}

namespace
{
// The vision-card share: `getVisionCardSkillList` 0x1a5f7a4 reads a (cardId, level) -> ability-id table
// (`VisionCardLvAcquireMstList::getObjectWithVisionCardId` 0x133b930) from `scripts/ability_model.py --emit-vc-learn`.
struct VcLearnRow
{
    int cardId = 0, level = 0, abilityId = 0;
};
const std::vector<VcLearnRow>& vcLearnTable()
{
    static const std::vector<VcLearnRow> rows = [] {
        std::vector<VcLearnRow> out;
        std::ifstream in(res::envPath("PROBE_VC_LEARN", "host/vision_card_learn.tsv"));
        std::string line;
        while (std::getline(in, line))
        {
            if (line.empty() || line[0] == '#')
                continue;
            const std::vector<std::string> f = splitOn(line, '\t');
            if (f.size() < 4 || f[3].empty())
                continue;  // a magicId row (the ability column is empty)
            VcLearnRow r;
            r.cardId    = std::atoi(f[0].c_str());
            r.level     = std::atoi(f[1].c_str());
            r.abilityId = std::atoi(f[3].c_str());
            out.push_back(r);
        }
        return out;
    }();
    return rows;
}

/** The player's OWNED cards (`UserVisionCardInfo.tsv`: `vcId, key, level`) -- the same state directory the
 *  equipment's owned list comes from. */
struct OwnedCard
{
    int id = 0, level = 0;
};
std::vector<OwnedCard> ownedVisionCards()
{
    std::vector<OwnedCard> out;
    std::ifstream in(res::file(playerState().dir, "UserVisionCardInfo.tsv"));
    std::string line;
    while (std::getline(in, line))
    {
        if (line.empty() || line[0] == '#')
            continue;
        const std::vector<std::string> f = splitOn(line, '\t');
        if (f.size() < 3)
            continue;
        OwnedCard c;
        c.id    = std::atoi(f[0].c_str());
        c.level = std::atoi(f[2].c_str());
        if (c.id != 0)
            out.push_back(c);
    }
    return out;
}

// `F_ABILITY_MST.t5Q4wZ7v` -- the EQUIP REQUIREMENT list: `6@<space>:<id>@<count>`, comma-separated OR, 21 = item id,
// 22 = materia (unmodelled -- printed, never satisfied); empty is satisfied; the client's reader is not located.
bool equipRequirementMet(const std::string& spec, const UnitView& v, const char* route)
{
    if (spec.empty())
        return true;
    bool sawMateria = false;
    for (const std::string& entry : splitOn(spec, ','))
    {
        if (entry.empty())
            continue;
        const std::vector<std::string> parts = splitOn(entry, '@');
        if (parts.size() < 3)
            continue;  // a malformed entry satisfies nothing (the builder skips it the same way)
        const std::size_t colon = parts[1].find(':');
        if (colon == std::string::npos)
            continue;
        const std::string space = parts[1].substr(0, colon);
        const int id            = std::atoi(parts[1].c_str() + colon + 1);
        if (space == "21")
        {
            for (const UnitEquipSlot& e : v.equip)
                if (e.item != nullptr && e.itemId == id)
                    return true;
        }
        else if (space == "22")
        {
            sawMateria = true;  // no materia model in this host -- never satisfied, and said so
        }
    }
    if (sawMateria)
        printf(
            "PASSIVE: '%s' requires '%s' -- the materia route (space 22) is not modelled, so this passive "
            "stays OFF\n",
            route, spec.c_str());
    return false;
}

// `getUnitSkillType()` 0x1cda540 is the constant 2 for every ability row, so `setupItemSkillList`'s state is the
// limit-owner test alone: 3 when a non-empty `getLimitOwner()` (`+0x1c0`, `6p90IFnC`) is not the unit's, else 0.
int abilityLimitOwnerState(int abilityId)
{
    (void)abilityId;
    // An empty owner matches every unit (0x1abedbc), and `ability_def.tsv` carries no `6p90IFnC` column, so every
    // id reads ownerless here. 1,019 of 44,021 rows in `mst_decoded/F_ABILITY_MST.ndjson` carry one: a named hole.
    unitTick::reportUnported("AbilityMst::getLimitOwner (+0x1c0 `6p90IFnC`, not in ability_def.tsv)", "0x1cdafdc");
    return 0;
}
}  // namespace

std::vector<EquipForPassive> equipForPassive(const UnitView& v)
{
    // The equipment the passive getters read (the former MainScene.cpp static, moved here so the unit-menu
    // fold shares ONE reader); the wrapper there keeps the enemy guard -- a monster has no UnitView.
    std::vector<EquipForPassive> out;
    for (const UnitEquipSlot& e : v.equip)
    {
        if (e.item == nullptr || !e.owned)
            continue;
        EquipForPassive f;
        f.id           = e.item->id;
        f.category     = e.item->category;
        f.slot         = e.slot;  // the client's hand ids are the vector's entries 0/1 = our slots 1/2
        f.isWeapon     = e.item->isWeapon();
        f.isOneHand    = e.item->isOneHandWeapon();
        f.twoHandOnly  = e.item->isTwoHandOnlyWeapon();
        f.twoHandKnown = e.item->twoHandKnown;
        // the element bytes, positionally: Jn6BbR2P token k is getElemAtk(k+1)'s byte (normalized
        // 0/1 by the setter), parsed once on the master row (parseEquipResistArrays).
        for (int i = 0; i < 8; ++i)
            f.elemAtk[i] = e.item->elemAtk[i];
        out.push_back(f);
    }
    return out;
}

int equipOneWeaponStatusUpPer(const BattleUnitPassiveList& passives, const UnitView& v, int statEnum, bool cap)
{
    // `getEquipOneWeaponStatusUpPer` 0x1c2bdfc: isEquipOneWeapon 0x1c2cb48 (EXACTLY one hand isWeapon); list 99
    // token adds `getParam(1) * n`, n = strParam(2)'s `&` cats passing isEquipCategory(cat, 0) 0x1bca638 mode 0.
    static constexpr int kToken[4] = {1, 2, 4, 3};
    int weapons                    = 0;
    for (const UnitEquipSlot& e : v.equip)
        if ((e.slot == 1 || e.slot == 2) && e.item != nullptr && e.item->isWeapon())
            ++weapons;
    if (weapons != 1)
        return 0;
    if (statEnum < 3 || statEnum > 6)
        return 0;
    const int token = kToken[statEnum - 3];
    int total       = 0;
    for (const BattlePassiveParam* p : passives.getList(99))
    {
        if (p->param(0) != token)
            continue;
        const std::string& csv = p->strParam(2);
        if (csv.empty())
            continue;  // parseIntList("") is an EMPTY list: nothing counts, nothing adds
        int count = 0;
        for (const std::string& tok : splitOn(csv, '&'))
        {
            const int cat = std::atoi(tok.c_str());
            if (cat == 0)
            {
                ++count;
                continue;
            }
            for (const UnitEquipSlot& e : v.equip)
                if (e.itemId != 0 && e.item != nullptr && e.item->category == cat)
                {
                    ++count;
                    break;
                }
        }
        if (count > 0)
            total += p->param(1) * count;
    }
    if (cap)
    {
        if (total > 399)
            total = 400;
        if (total < 0)
            total = 0;
    }
    return total;
}

std::vector<int> setupUnitEquipAbilityList(const UnitView& v, std::set<int>& present, int flags)
{
    std::vector<int> added;
    for (const UnitEquipSlot& es : v.equip)
    {
        // `setupUnitEquipSkillList` 0x1a5cf20-24 walks the id vector in order and skips a 0 entry (`cbz w1`).
        if (es.itemId == 0)
            continue;
        // `getUserEquipItemInfo(id)` 0x1dd28c4 returns null unless the account owns the item, and the caller's
        // `if (lVar4 != 0)` (0x1a5cf38) then skips the slot, so nothing reaches `setupItemSkillList`.
        if (es.item == nullptr || !es.owned)
            continue;
        for (const int id : equipLearnAbilityIds(es.item))
        {
            if (id == 0)
                continue;
            // `AbilityMstList::shared()->objectForKey(id)` (0x1a5e498): a null row adds nothing and says nothing.
            const AbilityPassiveFields f = abilityPassiveFields(id);
            if (!f.found)
            {
                printf(
                    "PASSIVE: equipment %d teaches ability %d, which has no `ability_def.tsv` row -- the "
                    "client's `AbilityMstList` lookup returns null and adds nothing\n",
                    es.itemId, id);
                continue;
            }
            const int state = abilityLimitOwnerState(id);
            // Flag bit 0 (0x1a5e468): a resolved non-zero state is dropped outright.
            if ((flags & 1) != 0 && state != 0)
            {
                printf("PASSIVE: equipment %d ability %d carries limit-owner state %d -- flag bit 0 drops it\n",
                       es.itemId, id, state);
                continue;
            }
            // `checkLearnAbilityCondition` 0x1a5e7f4 carries the ability's own `t5Q4wZ7v` requirement; a rejected
            // ability must not enter the array, because the duplicate scan below would then hide the card copy.
            if (!equipRequirementMet(f.equipRequirement, v, "equipment"))
            {
                printf("PASSIVE: equipment %d grants ability %d, which requires '%s' -- NOT applied\n", es.itemId, id,
                       f.equipRequirement.c_str());
                continue;
            }
            // `tbnz w19,#2` (0x1a5e580) skips the duplicate scan outright; with bit 2 clear it runs for every id
            // whose `canDuplicateAbility()` 0x1cdaebc is false -- that whole body is `[+0x148] == 1`, command type 1.
            if ((flags & 4) == 0 && f.commandType != 1 && present.count(id) != 0)
            {
                printf(
                    "PASSIVE: ability %d is already in the unit's array and `canDuplicateAbility` is false, so "
                    "`setupItemSkillList` skips it\n",
                    id);
                continue;
            }
            present.insert(id);
            added.push_back(id);
            printf("PASSIVE: equipment %d grants ability %d (limit-owner state %d)\n", es.itemId, id, state);
        }
    }
    return added;
}

int appendEquipAbilityPassive(BattleUnitPassiveList& list, int abilityId)
{
    // `setEquipPassive` 0x1c2a9f4's own gate is `getCommandType() == 1` (`KosY4a18` -> `SkillMstBase+0x148`).
    const AbilityPassiveFields f = abilityPassiveFields(abilityId);
    if (!f.found || f.commandType != 1 || f.procTypes.empty())
        return 0;
    const std::vector<std::string> procs  = splitOn(f.procTypes, '@');
    const std::vector<std::string> params = splitOn(f.params, '@');
    int added                             = 0;
    for (std::size_t i = 0; i < procs.size(); ++i)
    {
        BattlePassiveParam param;
        param.procId             = std::atoi(procs[i].c_str());
        const std::string& phase = i < params.size() ? params[i] : std::string();
        for (const std::string& tok : splitOn(phase, ','))
            param.params.push_back(tok);
        param.chance = 100;
        list.add(param);
        ++added;
    }
    return added;
}

int buildUnitPassiveList(const UnitView& v, BattleUnitPassiveList& out)
{
    int loaded = 0;
    // `setupItemSkillList` skips a present ability unless `canDuplicateAbility()` 0x1cdaebc, whose whole body is
    // `ldr w8,[x0,#0x148] ; cmp w8,#1` -- not the `+0x1c8 == 0x31` an earlier comment claimed unchecked.
    std::set<int> seenAbilityIds;
    for (const LearnedAbility& la : unitLearnedAbilities(v))
    {
        if (la.magic)
            continue;  // `getSpecialSkills()` is the special (ability) vector, not the magic one
        const AbilityPassiveFields f = abilityPassiveFields(la.id);
        if (!f.found || f.commandType != 1 || f.procTypes.empty())
            continue;
        // The ability's own equip requirement gates WHETHER it is in the list at all.
        if (!equipRequirementMet(f.equipRequirement, v, "learned"))
        {
            printf("PASSIVE: learned ability %d requires '%s' -- NOT applied\n", la.id, f.equipRequirement.c_str());
            continue;
        }
        if (seenAbilityIds.count(la.id) != 0)
            continue;
        seenAbilityIds.insert(la.id);
        loaded += appendEquipAbilityPassive(out, la.id);
        printf("PASSIVE: learned ability %d is command type 1 -> passive proc '%s' params '%s'\n", la.id,
               f.procTypes.c_str(), f.params.c_str());
    }
    // The equipment share: `setupUnitSkillList` 0x1a5cbf8 runs the learned/level source first and
    // `setupUnitEquipSkillList` 0x1a5ced0 after it, so these ids join an array already holding the learned ones.
    unitTick::reportUnported("UnitInfoBase::getEquipMateriaIdList", "0x1dd0ce4");  // the materia second call
    for (const int id : setupUnitEquipAbilityList(v, seenAbilityIds, userUnitSkillFlags))
    {
        const std::size_t before = out.all().size();
        loaded += appendEquipAbilityPassive(out, id);
        const std::vector<BattlePassiveParam>& entries = out.all();
        for (std::size_t k = before; k < entries.size(); ++k)
            printf("PASSIVE: equipment ability %d -> entry %zu proc id %d\n", id, k, entries[k].procId);
    }
    // The vision-card share: `setupVisionCardSkillList` 0x1a5d6d8 -> `getVisionCardSkillList` 0x1a5f7a4 ->
    // `getObjectWithVisionCardId(cardId, level)` 0x133b930, rows at level <= the card's own. EQUIPPED card only.
    if (v.visionCardId != 0)
        for (const OwnedCard& c : ownedVisionCards())
        {
            if (c.id != v.visionCardId)
                continue;
            for (const VcLearnRow& r : vcLearnTable())
            {
                if (r.cardId != c.id || r.level > c.level || r.abilityId == 0)
                    continue;
                const AbilityPassiveFields cf = abilityPassiveFields(r.abilityId);
                if (!cf.found || cf.commandType != 1 || cf.procTypes.empty())
                    continue;
                if (!equipRequirementMet(cf.equipRequirement, v, "vision card"))
                {
                    printf("PASSIVE: vision card %d grants ability %d, which requires '%s' -- NOT applied\n", c.id,
                           r.abilityId, cf.equipRequirement.c_str());
                    continue;
                }
                if (seenAbilityIds.count(r.abilityId) != 0)
                {
                    printf(
                        "PASSIVE: ability %d is already in the list -- the vision-card copy is skipped, as "
                        "`setupItemSkillList`'s duplicate rule does\n",
                        r.abilityId);
                    continue;
                }
                seenAbilityIds.insert(r.abilityId);
                loaded += appendEquipAbilityPassive(out, r.abilityId);
                printf("PASSIVE: vision card %d lv %d grants ability %d -> passive proc '%s' params '%s'\n", c.id,
                       c.level, r.abilityId, cf.procTypes.c_str(), cf.params.c_str());
            }
        }
    return loaded;
}

int loadPlayerPassives(BattleState& state)
{
    int loaded = 0;
    for (int slot = 1; slot <= 8; ++slot)
    {
        BattleUnitState* u = state.playerSlot(slot);
        if (u == nullptr)
            break;
        // The id-only form, as before: battle behaviour must not change on an instanceId refinement that
        // is not verified as needed. The build itself is shared with the unit-menu fold (BattleUnitStatus).
        const UnitView v = unitView(u->unitId);
        loaded += buildUnitPassiveList(v, u->passives);
    }
    return loaded;
}

int loadMonsterPassives(BattleState& state)
{
    int loaded = 0;
    for (int slot = 1; slot <= 8; ++slot)  // the client's enemy slots are 1..N; enemySlot() is null past the end
    {
        BattleUnitState* u = state.enemySlot(slot);
        if (u == nullptr)
            break;
        if (u->passiveSetId == 0)
            continue;
        const MonsterPassiveSetRow set = monsterPassiveSetRow(u->passiveSetId);
        if (!set.found)
        {
            printf("PASSIVE: enemy %d part %d names set %d, which has no monsterpassivesets row\n", slot, u->unitId,
                   u->passiveSetId);
            continue;
        }
        for (const std::string& idTok : splitOn(set.passiveIds, ','))
        {
            const long long id = std::atoll(idTok.c_str());
            if (id == 0)
                continue;
            const MonsterPassiveRow pr = monsterPassiveRow(id);
            if (!pr.found)
            {
                printf("PASSIVE: set %d references passive %lld, which has no monsterpassives row\n", u->passiveSetId,
                       id);
                continue;
            }
            // PHASING: `procTypes` is `@`-separated and `params` the same, one pair per phase (the client's
            // `setPassiveParam` per phase). A single-phase row is the common case.
            const std::vector<std::string> procs  = splitOn(pr.procTypes, '@');
            const std::vector<std::string> params = splitOn(pr.params, '@');
            for (std::size_t i = 0; i < procs.size(); ++i)
            {
                BattlePassiveParam param;
                param.procId             = std::atoi(procs[i].c_str());
                const std::string& phase = i < params.size() ? params[i] : std::string();
                for (const std::string& tok : splitOn(phase, ','))
                    param.params.push_back(tok);
                param.chance = 100;  // the slice's tables carry no chance column (the fixture's own arm)
                u->passives.add(param);
            }
            printf("PASSIVE: enemy %d set %lld -> passive %lld '%s' (proc %s, params %s)\n", slot, set.id, id,
                   pr.nameJp.c_str(), pr.procTypes.c_str(), pr.params.c_str());
            ++loaded;
        }
    }
    return loaded;
}

int loadPassiveFixture(BattleState& state, const std::string& path)
{
    std::ifstream in(path);
    if (!in.good())
    {
        printf("PASSIVE: fixture '%s' could not be opened -- no passive is loaded\n", path.c_str());
        return 0;
    }
    int loaded = 0, lineNo = 0, bad = 0;
    std::string line;
    while (std::getline(in, line))
    {
        ++lineNo;
        const std::size_t hash = line.find('#');
        if (hash != std::string::npos)
            line = line.substr(0, hash);
        line = trimmed(line);
        if (line.empty())
            continue;
        const std::vector<std::string> f = splitOn(line, ',');
        if (f.size() < 3 || f[0].empty())
        {
            printf("PASSIVE: fixture line %d has %zu field(s), need at least side,slot,procId -- skipped\n", lineNo,
                   f.size());
            ++bad;
            continue;
        }
        BattleUnitState* unit = nullptr;
        const char side       = static_cast<char>(std::toupper(static_cast<unsigned char>(f[0][0])));
        const int slot        = std::atoi(f[1].c_str());
        unit                  = side == 'E' ? state.enemySlot(slot) : state.playerSlot(slot);
        if (unit == nullptr)
        {
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("PASSIVE: fixture line %d names %c%d, which is not in the battle -- skipped", lineNo,
                                 side, slot),
                       {{"logical", logx::fmt("%c%d", side, slot)}, {"kind", "fixture_row"}});
            ++bad;
            continue;
        }
        BattlePassiveParam p;
        p.procId = std::atoi(f[2].c_str());
        // column 4 is the ARM's skill id -- for proc 103 the client reads it from `param(0)`
        // (`createBattleStartAbilityParamsList` 0x1bd3b0c), so it is NOT a field of this object.
        const int p1 = f.size() > 4 ? std::atoi(f[4].c_str()) : 0;
        const int p2 = f.size() > 5 ? std::atoi(f[5].c_str()) : 0;
        p.chance     = f.size() > 6 ? std::atoi(f[6].c_str()) : 100;
        // `params` (column 8) is the FULL list when present; otherwise it is built from param1/param2, which ARE
        // `getParam(1)`/`getParam(2)` -- so an old row keeps its meaning and the index base is unchanged.
        const std::string paramsCol = f.size() > 7 ? trimmed(f[7]) : std::string();
        if (!paramsCol.empty())
            for (const std::string& tok : splitOn(paramsCol, ':'))
                p.params.push_back(trimmed(tok));  // kept as STRINGS, as the client stores them
        else
            p.params = {std::to_string(f.size() > 3 ? std::atoi(f[3].c_str()) : 0), std::to_string(p1),
                        std::to_string(p2)};
        // `strParams` (column 9): the `&`-separated gate token lists, one per `getStrParam(i)`.
        const std::string strCol = f.size() > 8 ? trimmed(f[8]) : std::string();
        if (!strCol.empty())
            for (const std::string& tok : splitOn(strCol, '|'))
                p.strParams.push_back(tok);
        unit->passives.add(p);
        ++loaded;
    }
    printf("PASSIVE: %d instance(s) loaded for %zu player and %zu enemy unit(s)%s\n", loaded, state.party().size(),
           state.enemies().size(), bad ? " (some lines skipped -- see above)" : "");
    return loaded;
}
