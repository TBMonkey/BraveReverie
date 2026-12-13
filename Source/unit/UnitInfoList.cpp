#include "UnitInfoList.h"

void UnitInfoList::clear()
{
    _rows.clear();
}

bool UnitInfoList::add(const UnitInfoEntry& e)
{
    for (const UnitInfoEntry& r : _rows)
    {
        if (r.instanceId == e.instanceId)
        {
            return false;
        }
    }
    _rows.push_back(e);
    return true;
}

std::size_t UnitInfoList::size() const
{
    return _rows.size();
}

// @re[0x1d87034] UserUnitInfoList::getObjectWithUserUnitID
// a '.' at offset 0 behaves like no '.'; otherwise the key is the prefix before the first '.'
const UnitInfoEntry* UnitInfoList::getObjectWithUserUnitID(const std::string& id) const
{
    std::size_t dot = id.find('.');
    std::string key = id;
    if (dot != std::string::npos && dot != 0)
    {
        key = id.substr(0, dot);
    }
    for (const UnitInfoEntry& e : _rows)
    {
        if (e.instanceId == key)
        {
            return &e;
        }
    }
    return nullptr;
}

bool UnitInfoList::exist(const std::string& id) const
{
    return getObjectWithUserUnitID(id) != nullptr;
}

// @re[0x1d84188] UserUnitInfoList::getCountWithUnitID
int UnitInfoList::getCountWithUnitID(int unitId) const
{
    int n = 0;
    for (const UnitInfoEntry& e : _rows)
    {
        if (e.masterId == unitId)
        {
            ++n;
        }
    }
    return n;
}

// @re[0x1d841ec] UserUnitInfoList::getUnitTypeNormalCount
int UnitInfoList::getUnitTypeNormalCount(bool excludeStorage) const
{
    // @re[0x1d841ec] UserUnitInfoList::getUnitTypeNormalCount
    // The client's `master != null` guard is `masterId != 0` here; `useType == 0` is the normal class.
    int n = 0;
    for (const UnitInfoEntry& e : _rows)
    {
        if (e.masterId != 0 && e.master != nullptr && (!excludeStorage || !e.storage) && e.master->unitType == 0)
        {
            ++n;
        }
    }
    return n;
}

// @re[0x1d8427c] UserUnitInfoList::getUnitTypeOtherCount
int UnitInfoList::getUnitTypeOtherCount(bool excludeStorage) const
{
    // @re[0x1d8427c] UserUnitInfoList::getUnitTypeOtherCount
    // The client's test is `(byte)(useType - 1) < 2`, i.e. 1 or 2 -- the pots and the gil snappers.
    int n = 0;
    for (const UnitInfoEntry& e : _rows)
    {
        if (e.masterId != 0 && e.master != nullptr && (!excludeStorage || !e.storage) &&
            (e.master->unitType == 1 || e.master->unitType == 2))
        {
            ++n;
        }
    }
    return n;
}

// @re[0x1d843e8] UserUnitInfoList::getWareHouseUnitTypeNormalCount
int UnitInfoList::getWareHouseUnitTypeNormalCount() const
{
    // @re[0x1d843e8] UserUnitInfoList::getWareHouseUnitTypeNormalCount
    // Storage state == 1 AND the normal class; no `excludeStorage` parameter -- it IS the filter.
    int n = 0;
    for (const UnitInfoEntry& e : _rows)
    {
        if (e.masterId != 0 && e.master != nullptr && e.storage && e.master->unitType == 0)
        {
            ++n;
        }
    }
    return n;
}

// @re[0x1d84468] UserUnitInfoList::getWareHouseUnitTypeOtherCount
int UnitInfoList::getWareHouseUnitTypeOtherCount() const
{
    // @re[0x1d84468] UserUnitInfoList::getWareHouseUnitTypeOtherCount
    // Storage state == 1 AND `(byte)(useType - 1) < 2`.
    int n = 0;
    for (const UnitInfoEntry& e : _rows)
    {
        if (e.masterId != 0 && e.master != nullptr && e.storage && (e.master->unitType == 1 || e.master->unitType == 2))
        {
            ++n;
        }
    }
    return n;
}

// @re[0x1d84310] UserUnitInfoList::getUnitTypeAllCount
int UnitInfoList::getUnitTypeAllCount(bool excludeStorage) const
{
    int total = static_cast<int>(_rows.size());
    if (excludeStorage)
    {
        for (const UnitInfoEntry& e : _rows)
        {
            if (e.storage)
            {
                --total;
            }
        }
    }
    return total;
}

// A true answer means EXCLUDE, and the arm is "some wanted category is absent" -- not an intersection.
// @re[0x1d86534] UserUnitInfoList::isUserCategoryFilter
bool UnitInfoList::isUserCategoryFilter(const UnitInfoEntry& e, const SortFilter& filter) const
{
    if (e.masterId == 0)
        return true;  // no master: excluded, before anything is read
    const std::vector<int> want = filter.getCategoryFilterList();
    if (want.empty())
        return false;  // nothing wanted: nothing to exclude
    for (int w : want)
    {
        bool found = false;
        if (e.master == nullptr)
            return false;  // no master: nothing to intersect
        for (int mine : e.master->equipCategories)
        {
            if (mine == w)
            {
                found = true;
                break;
            }
        }
        if (!found)
            return true;  // one missing wanted category is enough to exclude
    }
    return false;
}

// @re[0x1d846cc] UserUnitInfoList::isFilter
std::optional<bool> UnitInfoList::isFilter(const UnitInfoEntry& e, int mode, const SortFilter& filter) const
{
    // Call-site arguments, not the decompiler's names: isSystemFilter(x0 = unit, w2 = 0), isUserFilter(x0 = unit,
    // x1 = filter). Both unported, so a path that consults either refuses. TRUE = EXCLUDE, for every arm.
    (void)e;
    (void)mode;
    (void)filter;
    return std::nullopt;
}

// @re[0x1d84c00] UserUnitInfoList::isMixFilter
std::optional<bool> UnitInfoList::isMixFilter(const UnitInfoEntry& e, int mode, const SortFilter& filter) const
{
    // ONE argument differs from isFilter: the system filter is called with `true` (cfg: `w2=#1` vs `wzr`).
    (void)e;
    (void)mode;
    (void)filter;
    return std::nullopt;
}

// A true answer means HIDE. The client's conditions are written as "keep going" (`(mask == 0 || P)`), so each bit's
// hidden sense is the NEGATION of the printed guard; the mask is an OR of the set bits' conditions.
std::optional<bool> UnitInfoList::isSystemFilter(const UnitInfoEntry& e,
                                                 int mask,
                                                 bool sellScan,
                                                 const UnitFilterStores* stores) const
{
    (void)sellScan;  // the client's param_3 is read only by bit 7 (the sell scan), which is unported
    if ((mask & ~kSystemFilterKnownBits) != 0)
        return std::nullopt;  // a set bit we cannot evaluate: refuse rather than answer around it
    // A master-backed bit with no master is the client dereferencing null: refuse rather than answer "no".
    if (e.master == nullptr && (mask & ((1 << 6) | (1 << 8))) != 0)
        return std::nullopt;
    if ((mask & (1 << 4)) != 0 && (stores == nullptr || !stores->isInCurrentDeck(e).has_value()))
        return std::nullopt;  // no store, or no answer -- never "not in the deck" from silence
    // bit 2 hides a FAVOURITE (`vslot 161 == 0` fails it); bit 3 hides a non-favourite (`!= 0` fails it).
    if ((mask & (1 << 2)) != 0 && e.favorite != 0)
        return true;
    if ((mask & (1 << 3)) != 0 && e.favorite == 0)
        return true;
    // bit 4 hides a unit in the CURRENT party type's active deck (`GameUtils::isCurrentDeckUnit` 0x19dc9b0:
    // getCurrentPartyType -> getActiveDeckNum(type,false) -> getObject(deckNo) -> contains(id)).
    if ((mask & (1 << 4)) != 0 && *stores->isInCurrentDeck(e))
        return true;
    // bit 8 refines bit 6: a unit the master cannot party-join is still shown if it is COMPOSABLE (a material).
    if ((mask & (1 << 8)) != 0 && e.master != nullptr && e.master->joinParty == 0 && !isComposable(e))
        return true;
    // bit 6 hides a unit whose master cannot join a party (`UnitMst+0x100 == 0`); bit 8 ANDs that with
    // `isComposable()`, which is unported -- so bit 8 refuses (above) and never reaches here.
    if ((mask & (1 << 6)) != 0 && e.master != nullptr && e.master->joinParty == 0)
        return true;
    // bit 13 hides a unit whose storage state is 1 -- its own return label, the same sense as the others.
    if ((mask & (1 << 13)) != 0 && e.storage)
        return true;
    return false;
}

bool UnitInfoList::isComposable(const UnitInfoEntry& e)
{
    const UnitMasterRow& m = *e.master;
    if (m.unitType == 0)
        return true;  // a real unit
    if (m.unitType != 1)
        return false;  // 2 = a gil snapper, and the client's fall-through returns 0 for anything not 0/1
    // useType 1 (a pot/mimic): composable when ANY of the six further traits holds, in the client's own order.
    if (m.affinityType != 0)
        return true;
    for (int role : m.roleIds)
        if (role == 9)
            return true;
    if (m.adjustParamMax != 0)
        return true;
    for (int count : m.adjustParamUp)
        if (count != 0)
            return true;
    return m.adjustMixLbExp > 0;
}

// "Does the unit satisfy this filter's value mask?" -- nullopt when the arm is not ported.
static std::optional<bool> userFilterArm(const UnitInfoEntry& e, int index, int value, const UnitFilterStores* stores)
{
    // The caller guarantees a master (a null one is the client's `cbz x0` -> excluded, handled once there).
    const UnitMasterRow& m = *e.master;
    if (index == 6 || index == 7)
    {
        // `isMaxLv` (0x1dcb4a4) ends `cmp w19,w8 ; cset w0,eq` -- EQUALITY, not >=.
        const bool isMax = e.level == m.maxLv;
        if ((value & 1) != 0 && isMax)
            return true;
        if ((value & 2) != 0 && !isMax)
            return true;
        return false;
    }
    if (index == 0)
    {
        // A RARITY ladder (0x1d85324): getRare() 1..6 for bits 0..5; rarity 7 subdivides into NeoVision (bit 6),
        // NV (bit 7), NVP (bit 8), and those three master tests are plain nvType checks (1|2, 1, 2).
        if ((value & 1) != 0 && m.rarity == 1)
            return true;
        if ((value & 2) != 0 && m.rarity == 2)
            return true;
        if ((value & 4) != 0 && m.rarity == 3)
            return true;
        if ((value & 8) != 0 && m.rarity == 4)
            return true;
        if ((value & 0x10) != 0 && m.rarity == 5)
            return true;
        if ((value & 0x20) != 0 && m.rarity == 6)
            return true;
        if (m.rarity == 7)
        {
            if ((value & 0x40) != 0 && (m.nvType == 1 || m.nvType == 2))
                return true;
            if ((value & 0x80) != 0 && m.nvType == 1)
                return true;
            if ((value & 0x100) != 0 && m.nvType == 2)
                return true;
        }
        return false;
    }
    if (index == 8)
    {
        // A mask-to-mask test (0x1d85c0c): value bit i asks for one category bit -- i 0..15 -> ids 1..16, then
        // i 16..23 -> 30,31,40,41,50,51,52,53. Ids 54+ are never tested. The entry holds decoded ids.
        static constexpr int kCategoryBit[24] = {1,  2,  3,  4,  5,    6,    7,    8,    9,    10,   11,   12,
                                                 13, 14, 15, 16, 0x1e, 0x1f, 0x28, 0x29, 0x32, 0x33, 0x34, 0x35};
        for (int bit = 0; bit < 24; ++bit)
        {
            if ((value & (1 << bit)) == 0)
                continue;
            const int category = kCategoryBit[bit];
            if (e.master == nullptr)
                return false;  // no master: nothing to intersect
            for (int mine : e.master->equipCategories)
                if (mine == category)
                    return true;
        }
        return false;
    }
    if (index == 4)
    {
        // Param boost (0x1d85bc0): bit 0 wants a unit WITH one, bit 1 WITHOUT. `isParamBoost` is six cipher
        // triples tested `(C-B)==A`, seeded at 0x1dcf890 -- a zero test over the Ext values (see the header).
        if (stores == nullptr)
            return std::nullopt;
        const std::optional<bool> answer = stores->hasParamBoost(e);
        if (!answer.has_value())
            return std::nullopt;
        const bool boost = *answer;
        if ((value & 1) != 0 && boost)
            return true;
        if ((value & 2) != 0 && !boost)
            return true;
        return false;
    }
    if (index == 14)
    {
        // The MATERIAL CLASS ladder (0x1d85bd0): bit 0 wants a REAL unit (useType 0), bit 2 a pot (useType 1),
        // bit 1 a snapper (useType 2) -- the client's order, which is not the numeric one.
        const int useType = m.unitType;
        if ((value & 1) != 0 && useType == 0)
            return true;
        if ((value & 4) != 0 && useType == 1)
            return true;
        if ((value & 2) != 0 && useType == 2)
            return true;
        return false;
    }
    if (index == 25)
    {
        // The CLASS-UP ladder (0x1d86324). A match returns FALSE at 0x1d86368 (KEPT); index 25 is the LAST (the loop
        // ends at 0x1a), so "satisfied" and that early return are the same outcome. Sense arbitrated in 2f29839b.
        if ((value & 3) != 0 && !m.classUpKnown)
            return std::nullopt;  // the columns are not wired: refuse rather than report "no class-up"
        if ((value & 1) != 0 && m.has7StarClassUp)
            return true;
        if ((value & 2) != 0 && m.hasNvShiftClassUp)
            return true;
        if ((value & 4) != 0)
            return std::nullopt;  // bit 2 is ExbonusUtil::isPossibleExbonus -- a separate subsystem, unported
        return false;
    }
    if (index == 18 || index == 19)
    {
        // Arm 19 first (its leaves decide bit 1's value in both arms' shared tail).
        bool eligible = false;
        if (index == 19)
        {
            if (stores == nullptr)
                return std::nullopt;
            const std::optional<bool> special = stores->isGetSpecialReward(e);
            const std::optional<bool> super   = stores->isEnableSuperTrust(e);
            const std::optional<bool> subl    = stores->isNvSublimation(e);
            if (!special.has_value() || !super.has_value() || !subl.has_value())
                return std::nullopt;
            // `w0` = 1 when super-trust is disabled or the affinity type is 3; else `isPureNeoVision`, which is
            // the master's isNeoVision AND NOT the instance's NvSublimationUnitFlg.
            const bool isNeoVision = m.nvType == 1 || m.nvType == 2;
            const bool pure        = isNeoVision && !*subl;
            const bool w0          = !*super || m.affinityType == 3 ? true : pure;
            eligible               = *special || w0;
            if ((value & 2) != 0 && eligible)
                return true;
            if ((value & 1) != 0 && (value & 2) == 0)
                return true;  // bit 0 with bit 1 clear: the shared tail's !bit1 term
            return false;
        }
        // ARM 18, slot 1: with affinityType 3 and an entry, compare the MIX trust against its needPoint; else
        // isBondsMaster(1), which collapses to the same compare (see queue_detail).
        const UnitAffinityInfo* a = m.affinity.size() > 1 ? &m.affinity[1] : nullptr;
        const bool hasEntry       = m.affinity.size() > 1 && m.affinity[1].itemType != 0;
        if (hasEntry && m.affinityType == 3)
        {
            if ((value & 3) == 0)
                return false;
            const std::optional<int> mix = stores == nullptr ? std::nullopt : stores->mixTrustPoint(e, 1);
            if (!mix.has_value())
                return std::nullopt;
            if ((value & 1) != 0 && *mix >= m.affinity[1].needPoint)
                return true;
            if ((value & 2) != 0 && *mix < m.affinity[1].needPoint)
                return true;
            return false;
        }
        // isBondsMaster(1) 0x1dcce0c: affinityType 2 is path A (a 0x47 blank entry also rejects); other
        // types are path B, which rejects {1,3} via (t|2)==3. Both reject a null/wildcard entry, then compare.
        bool bonds = false;
        if (m.affinityType != 1 && m.affinityType != 3 && a != nullptr && a->itemType != 0 && a->itemType != 0x46 &&
            !(m.affinityType == 2 && a->itemType == 0x47))
        {
            const std::optional<int> raw = stores == nullptr ? std::nullopt : stores->rawTrustPoint(e, 1);
            if (!raw.has_value())
                return std::nullopt;
            bonds = *raw >= a->needPoint;
        }
        if ((value & 1) != 0 && bonds)
            return true;
        if ((value & 2) != 0 && !bonds)
            return true;
        return false;
    }
    if (index == 24)
    {
        // Leader skill (0x1d85eb8): bit 0 wants a unit WITH one, bit 1 WITHOUT -- `isHaveLeaderSkill` is the
        // master's `+0x218 != 0` (0x1dd1cec ends `ldrh ... cset w0,ne`). It shares arms 4/5's two-bit tail.
        const bool has = m.leaderSkillId != 0;
        if ((value & 1) != 0 && has)
            return true;
        if ((value & 2) != 0 && !has)
            return true;
        return false;
    }
    if (index == 10 || index == 11 || index == 12 || index == 13)
    {
        // One path for all four magic types: arms 10/11/12/13 are `mov w1,#1|2|3|4 ; b <shared tail>`, i.e.
        // getMagicLevel(slot) for slots 0..3, compared with 1..8 for bits 0..7.
        const int slot  = index == 10 ? 0 : index == 11 ? 1 : index == 12 ? 2 : 3;
        const int level = m.magicLevels[static_cast<std::size_t>(slot)];
        for (int bit = 0; bit < 8; ++bit)
            if ((value & (1 << bit)) != 0 && level == bit + 1)
                return true;
        return false;
    }
    if (index == 20)
    {
        // A series rarity ladder (0x1d853c0): bits 0..5 against 1..6; `seriesRarity` replays the client's
        // order-dependent state machine (NV-first seeds 6) in unit_model.py.
        for (int bit = 0; bit < 6; ++bit)
            if ((value & (1 << bit)) != 0 && m.seriesRarity == bit + 1)
                return true;
        return false;
    }
    if (index == 5)
    {
        // `isEquipedItem` (0x1dcf92c) is a DECK-scoped question (the equip store), so the caller supplies it.
        if (stores == nullptr)
            return std::nullopt;
        const std::optional<bool> answer = stores->hasEquippedItem(e);
        if (!answer.has_value())
            return std::nullopt;
        const bool equipped = *answer;
        if ((value & 1) != 0 && equipped)
            return true;
        if ((value & 2) != 0 && !equipped)
            return true;
        return false;
    }
    if (index == 15)
    {
        // The game-title ladder (0x1d85998): bit i wants gameTitleId == kTitleForBit[i]; bit 22 is the
        // catch-all -- any title not in the table (the inverted cascade at 0x1d85b3c..0x1d85b94).
        static constexpr int kTitleForBit[27] = {11001, 10001, 10002, 10003, 10004, 10005, 10006, 10007, 10008,
                                                 10009, 10010, 11004, 10011, 10012, 11005, 10013, 11006, 11007,
                                                 10014, 10015, 11002, 11003, 0,     11008, 11009, 11012, 10016};
        for (int bit = 0; bit < 27; ++bit)
        {
            if (bit == 22 || (value & (1 << bit)) == 0)
                continue;
            if (m.gameTitleId == kTitleForBit[bit])
                return true;
        }
        if ((value & (1 << 22)) == 0)
            return false;
        for (int bit = 0; bit < 27; ++bit)
            if (bit != 22 && m.gameTitleId == kTitleForBit[bit])
                return false;
        return true;
    }
    if (index == 21)
    {
        // The role ladder (0x1d855f4): any carried role id 1..15 with its bit set satisfies.
        for (int role : m.roleIds)
            if (role >= 1 && role <= 15 && (value & (1 << (role - 1))) != 0)
                return true;
        return false;
    }
    if (index == 1 || index == 16)
    {
        // The element-total ladders (cases 1/0x10): bits 0..7 want that element's total >= 1;
        // bit 8 wants every element's total exactly 0 (the recount at 0x1d85984). Asked lazily, point-of-need.
        const auto total = [&](int elem) -> std::optional<int> {
            if (stores == nullptr)
                return std::nullopt;
            return index == 1 ? stores->totalElementResist(e, elem) : stores->totalElementAtk(e, elem);
        };
        for (int elem = 1; elem <= 8; ++elem)
        {
            if ((value & (1 << (elem - 1))) == 0)
                continue;
            const std::optional<int> t = total(elem);
            if (!t.has_value())
                return std::nullopt;
            if (*t >= 1)
                return true;
        }
        if ((value & (1 << 8)) == 0)
            return false;
        for (int elem = 1; elem <= 8; ++elem)
        {
            const std::optional<int> t = total(elem);
            if (!t.has_value())
                return std::nullopt;
            if (*t != 0)
                return false;
        }
        return true;
    }
    if (index == 2)
    {
        // The bad-state ladder (case 2): the config ids 1..13 are hardcoded client-side; convFilterToUnit
        // maps id -> bit (2^(id-1), id 1 -> bit 0). A selected id satisfies iff its status total >= 1.
        for (int id = 1; id <= 13; ++id)
        {
            const int mask = id == 1 ? 1 : (1 << (id - 1));
            if ((mask & value) == 0)
                continue;
            const std::optional<int> t = stores == nullptr ? std::nullopt
                                         : id <= 9         ? stores->totalStatusResist(e, id)
                                                           : stores->totalStatusResistNamed(e, id - 10);
            if (!t.has_value())
                return std::nullopt;
            if (*t >= 1)
                return true;
        }
        return false;
    }
    if (index == 22)
    {
        // The tribe-killer ladder (case 0x16): the client fetches both CSVs first; a short vector
        // (<12) passes outright (phys 0x1d85ea8, magic 0x1d85f5c). Asked point-of-need, in that order.
        if (stores == nullptr)
            return std::nullopt;
        const std::optional<std::vector<int>> phys = stores->tribeKillerPhysicsUpPer(e);
        if (!phys.has_value())
            return std::nullopt;
        if (phys->size() < 12)
            return true;
        bool physTested = false, physAll = true;
        for (int k = 0; k < 12; ++k)
        {
            if ((value & (1 << k)) != 0)
            {
                physTested = true;
                if ((*phys)[k] == 0)
                    physAll = false;
            }
        }
        if (physTested && physAll)
            return true;
        const std::optional<std::vector<int>> magic = stores->tribeKillerMagicUpPer(e);
        if (!magic.has_value())
            return std::nullopt;
        if (magic->size() < 12)
            return true;
        for (int k = 0; k < 12; ++k)
            if ((value & (1 << (12 + k))) != 0 && (*magic)[k] == 0)
                return false;
        return (value & 0xFFF000) != 0;  // some magic bit tested (and all passed)
    }
    if (index == 9 || index == 23)
        return true;  // jump-table entries land on the loop head (0x1d852d4): always satisfied
    if (index == 3)
    {
        // Slot-0 affinity (case 3, block 0x1d857c0): entry + affinityType 1 -> MIX trust(0) vs
        // needPoint (bit0 >=, bit1 <); otherwise isBondsMaster(0) into the shared bit0/bit1 tail.
        const UnitAffinityInfo* a0 = m.affinity.size() > 0 && m.affinity[0].itemType != 0 ? &m.affinity[0] : nullptr;
        if (a0 != nullptr && m.affinityType == 1)
        {
            if ((value & 3) == 0)
                return false;
            const std::optional<int> mix = stores == nullptr ? std::nullopt : stores->mixTrustPoint(e, 0);
            if (!mix.has_value())
                return std::nullopt;
            if ((value & 1) != 0 && *mix >= a0->needPoint)
                return true;
            if ((value & 2) != 0 && *mix < a0->needPoint)
                return true;
            return false;
        }
        bool bonds = false;
        if (m.affinityType != 1 && m.affinityType != 3 && a0 != nullptr && a0->itemType != 0 && a0->itemType != 0x46 &&
            !(m.affinityType == 2 && a0->itemType == 0x47))
        {
            const std::optional<int> raw = stores == nullptr ? std::nullopt : stores->rawTrustPoint(e, 0);
            if (!raw.has_value())
                return std::nullopt;
            bonds = *raw >= a0->needPoint;
        }
        if ((value & 1) != 0 && bonds)
            return true;
        if ((value & 2) != 0 && !bonds)
            return true;
        return false;
    }
    return std::nullopt;  // unreachable: every iterated index is handled above
}

std::optional<bool> UnitInfoList::isUserFilter(const UnitInfoEntry& e,
                                               const SortFilter& filter,
                                               const UnitFilterStores* stores)
{
    // The client's prologue: `bl getUnitMst ; cbz x0, <TRUE>` -- no master means EXCLUDED.
    if (e.master == nullptr)
        return true;
    for (int index = 0; index < kUserFilterIndexCount; ++index)
    {
        if (index == kUserFilterSkippedIndex)
            continue;  // the client skips this index outright (0x1d852e0)
        const int value = filter.getFilter(index);
        if (value == 0)
            continue;  // this category is not applied (0x1d852f4)
        const std::optional<bool> satisfied = userFilterArm(e, index, value, stores);
        if (!satisfied.has_value())
            return std::nullopt;  // an arm we cannot answer: refuse the whole question
        if (!*satisfied)
            return true;  // excluded by an applied filter (0x1d86370)
    }
    return false;  // no applied filter excluded it (0x1d86368)
}
