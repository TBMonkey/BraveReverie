#pragma once

// UnitInfoList -- host-side port of the client's UserUnitInfoList container.
// Indexes small value entries by user-unit instance id; it never owns them.
// Layer stays inside unit/ and the standard library.

#include "unit/AffinityInfo.h"
#include "unit/SortFilter.h"

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

// The master row: the definition, one per unitId (design: units_and_loadouts.md section 8a). Owned by a
// store, never by an instance; the client's equivalent is the object `getUnitMst()` returns.
struct UnitMasterRow
{
    int unitId         = 0;
    int unitType       = 0;  // the material class (`getUseType` +0x138): 0 real, 1 pot, 2 snapper
    int rarity         = 0;  // `getRare` (+0x84, a byte)
    int nvType         = 0;  // `getNvType` (+0x210): isNeoVision = {1,2}, isNv = 1, isNvp = 2
    int joinParty      = 1;  // `getJoinParty` (+0x100): 1 = party-usable
    int maxLv          = 1;  // a BYTE at +0x85 (`isMaxLv` reads it with `ldrb`)
    int affinityType   = 0;  // `getAffinityType` (+0x1b8)
    int adjustParamMax = 0;  // `getAdjustParamMax` (+0xd8)
    int adjustMixLbExp = 0;  // `getAdjustMixLbExp` (+0xe0)
    int leaderSkillId  = 0;  // `getLeaderSkillId` (+0x218)
    int gameTitleId    = 0;  // token `taQ69cIx` (+0x134, int32 store; arm 15's ladder)
    // The series' minimum non-NeoVision rarity (6 when every member is NeoVision): the value user-filter arm 20's
    // state machine computes. derived by `scripts/unit_model.py`, not a master field.
    int seriesRarity = 0;
    // +0x4e..+0x58, six SIGNED shorts (`getAdjustParamUpList`); held as ints so a negative count survives.
    std::array<int, 6> adjustParamUp{};
    // Four magic levels, one per magic type (0 = unusable). `getMagicLevel(i)` is 1-based over the array at +0x24.
    std::array<int, 4> magicLevels{};
    // Equip categories decoded to ids: +0xf8 is a 64-bit bitmask; list intersection is equivalent (max id 60).
    std::vector<int> equipCategories;
    std::vector<int> roleIds;  // `getVecIdRole` (+0x1c0)
    // The affinity entries, slot 0 then slot 1 (the table carries one record per column; empty = no entry).
    std::vector<UnitAffinityInfo> affinity;
    // The class-up ladder: arm 25's two predicates resolved, i.e. does a F_UNIT_CLASS_UP_MST row exist for this unit's
    // rarity-7 variant (bit 0) and its NV-shift variant (bit 1). The leaves' gates and the inert date test are folded
    // in by the mill; derived by `scripts/unit_model.py`, not a master field.
    bool has7StarClassUp   = false;
    bool hasNvShiftClassUp = false;
    // False until the loader has actually seen those columns. Without this, an unwired row's `false` would read as
    // "no class-up row" and the arm would silently hide the unit -- the exact failure the per-arm rule forbids.
    bool classUpKnown = false;
};

// The instance: the player's record, which references its master exactly as the client's `getUnitMst()` does.
// `master == nullptr` is the client's null master.
struct UnitInfoEntry
{
    std::string instanceId;  // the key the list indexes by
    int masterId = 0;        // F_UNIT_MST unit id
    int level    = 1;        // the INSTANCE's level (`lv` in the roster row)
    int favorite = 0;        // `getFavorite` (vslot 161)
    // `getStorageState() == 1` on an INT; exact as a bool only because `project_state.guard_storage` refuses any
    // state outside {0,1} at the projection.
    bool storage                = false;
    const UnitMasterRow* master = nullptr;  // null = the client's null master
};

// The stores: the client reaches these through singletons; the host through one interface. Every answer is an
// optional: `nullopt` means "this host cannot vouch", which the arms turn into a refusal.
class UnitFilterStores
{
public:
    virtual ~UnitFilterStores()                                             = default;
    virtual std::optional<bool> isInCurrentDeck(const UnitInfoEntry&) const = 0;  // isSystemFilter bit 4
    virtual std::optional<bool> hasEquippedItem(const UnitInfoEntry&) const = 0;  // isUserFilter arm 5
    virtual std::optional<bool> hasParamBoost(const UnitInfoEntry&) const   = 0;  // isUserFilter arm 4 (wire Ext)
    // Arms 3/18 ask two trust quantities per slot: the raw [this+0x318+slot*4] read isBondsMaster
    // compares against (rawTrustPoint), and getMixTrustPoint's gated MIX value (mixTrustPoint).
    virtual std::optional<int> rawTrustPoint(const UnitInfoEntry&, int slot) const = 0;
    // @re[0x1da9304] UserUnitInfo::getMixTrustPoint
    // MIX trust: instance entry ([this+0x380+slot*8]) -> raw; else isBondsMaster(slot) -> 0;
    // else master entry (direct call 0x1da9358): null -> 0, else raw + [entry+0x18].
    virtual std::optional<int> mixTrustPoint(const UnitInfoEntry&, int slot) const = 0;
    virtual std::optional<bool> isGetSpecialReward(const UnitInfoEntry&) const     = 0;  // instance byte +0x2a0
    virtual std::optional<bool> isEnableSuperTrust(const UnitInfoEntry&) const     = 0;  // master byte +0x1b9
    virtual std::optional<bool> isNvSublimation(const UnitInfoEntry&) const        = 0;  // vslot 0x5b0
    // @re[0x1dcacb0] UnitInfoBase::getTotalElementResist
    // Arm 1's element total (element 1..8, client arg 1-based); nullopt = needed total unvouched.
    virtual std::optional<int> totalElementResist(const UnitInfoEntry&, int element) const = 0;
    // @re[0x1dcac48] UnitInfoBase::getTotalElementAtk
    // Arm 16's element total (element 1..8, client arg 1-based); nullopt = needed total unvouched.
    virtual std::optional<int> totalElementAtk(const UnitInfoEntry&, int element) const = 0;
    // @re[0x1dcad18] UnitInfoBase::getTotalStatusResist
    // Arm 2's per-id status total (ids 1..9 by id); nullopt = needed total unvouched.
    virtual std::optional<int> totalStatusResist(const UnitInfoEntry&, int statusId) const = 0;
    // @re[0x1dcb2d0] UnitInfoBase::getTotalStatusResistDeath
    // Arm 2's named totals (ids 10..13; which 0=Death 1=Charm 2=Stop 3=Berserk; siblings at
    // 0x1dcb328/0x1dcb380/0x1dcb3d8); nullopt = needed total unvouched.
    virtual std::optional<int> totalStatusResistNamed(const UnitInfoEntry&, int which) const = 0;
    // @re[0x1dcdb44] UnitInfoBase::getTribeKillerPhysicsUpPer
    // Arm 22's physics entries (tribe positions 1..12, as the client's CSV carries them);
    // nullopt = needed entries unvouched; producer sums are the mirror's (queue_detail).
    virtual std::optional<std::vector<int>> tribeKillerPhysicsUpPer(const UnitInfoEntry&) const = 0;
    // @re[0x1dcdbd0] UnitInfoBase::getTribeKillerMagicUpPer
    // Arm 22's magic entries, same shape as the physics twin.
    virtual std::optional<std::vector<int>> tribeKillerMagicUpPer(const UnitInfoEntry&) const = 0;
};

class UnitInfoList
{
public:
    void clear();
    // false when the instance id is already present (no overwrite -- the client's dictionary setObject
    // overwrites/updates instead, readParam 0x1925f0c tail; divergence named)
    bool add(const UnitInfoEntry& e);
    std::size_t size() const;
    // @re[0x1d87034] UserUnitInfoList::getObjectWithUserUnitID
    // key is the instance id up to the first '.', or the whole string
    const UnitInfoEntry* getObjectWithUserUnitID(const std::string& id) const;
    bool exist(const std::string& id) const;
    // @re[0x1d84188] UserUnitInfoList::getCountWithUnitID
    int getCountWithUnitID(int unitId) const;
    // @re[0x1d84310] UserUnitInfoList::getUnitTypeAllCount
    int getUnitTypeAllCount(bool excludeStorage) const;
    // @re[0x1d841ec] UserUnitInfoList::getUnitTypeNormalCount
    // @re[0x1d8427c] UserUnitInfoList::getUnitTypeOtherCount
    // `useType` 0 = a real unit, 1..2 = a material one; `excludeStorage` drops the warehouse rows.
    int getUnitTypeNormalCount(bool excludeStorage) const;
    int getUnitTypeOtherCount(bool excludeStorage) const;
    // @re[0x1d843e8] UserUnitInfoList::getWareHouseUnitTypeNormalCount
    // @re[0x1d84468] UserUnitInfoList::getWareHouseUnitTypeOtherCount
    // Warehouse rows only; the client null-tests the ELEMENT, the host refuses an unknown master instead.
    int getWareHouseUnitTypeNormalCount() const;
    int getWareHouseUnitTypeOtherCount() const;

    // @re[0x1d86534] UserUnitInfoList::isUserCategoryFilter
    // TRUE = EXCLUDE this unit. Excluded when a wanted category is missing; no master excludes; empty list does not.
    bool isUserCategoryFilter(const UnitInfoEntry& e, const SortFilter& filter) const;
    // @re[0x1d846cc] UserUnitInfoList::isFilter
    // @re[0x1d84c00] UserUnitInfoList::isMixFilter
    // Ported WHOLE; the leaves are unported, so it REFUSES (nullopt) -- see the .cpp. isMixFilter passes `true`.
    std::optional<bool> isFilter(const UnitInfoEntry& e, int mode, const SortFilter& filter) const;
    std::optional<bool> isMixFilter(const UnitInfoEntry& e, int mode, const SortFilter& filter) const;
    // FIFTEEN bits (0,1 attached . 2,3 favourite . 4 deck . 5 guest . 6-8 master . 9 alliance . 10,12 party .
    // 13 storage . 14 DefineMst . 20 reinforcement); ported 2, 3, 4, 6, 13, and any other SET bit REFUSES.
    static constexpr int kSystemFilterKnownBits = (1 << 2) | (1 << 3) | (1 << 4) | (1 << 6) | (1 << 8) | (1 << 13);
    // A true answer means HIDE. Store-backed bits ask `stores`; a null store or a nullopt answer REFUSES.
    // @re[0x1cf8fd4] UnitMst::isComposable
    // useType 0 -> composable, 1 -> any of the six further traits, anything else (2 = a snapper) -> not.
    static bool isComposable(const UnitInfoEntry& e);
    // STATIC (the unit is x0), TRUE = EXCLUDED; indexes 0..25, 0x11 skipped, 0 = not applied. See the .cpp.
    // @re[0x1d85284] UserUnitInfoList::isUserFilter
    static std::optional<bool> isUserFilter(const UnitInfoEntry& e,
                                            const SortFilter& filter,
                                            const UnitFilterStores* stores);
    // The filter index count the client loops to (`cmp w22,#0x1a`: the loop EXITS at 0x1a, so that table entry is
    // dead and is not ported as live).
    static constexpr int kUserFilterIndexCount   = 0x1a;
    static constexpr int kUserFilterSkippedIndex = 0x11;
    // @re[0x1d8672c] UserUnitInfoList::isSystemFilter
    std::optional<bool> isSystemFilter(const UnitInfoEntry& e,
                                       int mask,
                                       bool sellScan,
                                       const UnitFilterStores* stores) const;

private:
    std::vector<UnitInfoEntry> _rows;  // insertion order; the client's array order is its sort order
};

int unitListSelfCheck();

// PROBE_MODE=unitfilter: the roster consumer over the real save rows (the sort/filter family's
// first observational check; not a hermetic fixture -- it reads the live projection).
int unitFilterCheck();
