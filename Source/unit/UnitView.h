// UnitView.h -- the unit instance view: the host's `UnitInfoBase*`. Why its own module: the client's display API
// takes ONE object -- `UnitInfoBase*` (a master reference plus the player's own state) -- and every path joins the
// halves itself: `GameUtils::getUnitWaitAnime(UnitInfoBase*, ...)` 0x19e6618 calls `getUnitMst(int)` plus
// `UserEquipInfoList::shared()`/`getSkinId`, and `UnitUI::setLayout`/`UnitDetailCommonScene::setUnitInfo` take the same
// pointer. The host used to pass an id and read per-screen knobs for the rest; this is the one place a consumer asks
// "the unit, as this save has it", so two screens cannot disagree about a level or a skin.
// Cites `unit_data_layer.md` (getter/address table, fixture convention, what is deliberately not modelled -- skin) and
// `unit_display.md` §5 (why the display layer needs it).

#pragma once

#include "EquipData.h"  // the equipment master + the player's owned/equipped rows
#include "HostData.h"

// The player's own half -- the row `player_state/UserUnitInfo.tsv` carries per owned unit.
struct UnitInstance
{
    bool have     = false;  // an authored row existed; when false the defaults below are in effect
    int lv        = 0;      // `UnitInfoBase::getLv()`              @ 0x1967d40
    long long exp = 0;      // `UnitInfoBase::getExp()`             @ 0x1967d50
    int lbLv      = 0;      // `UnitInfoBase::getLimitBurstLv()`    @ 0x1968080
    int trust     = 0;      // `UserUnitInfo::getMixTrustPoint()`   @ 0x1da9304
    int nvExLv    = 0;      // `UnitInfoBase::getNvExLv()`          @ 0x1968fe8
    int limitExLv = 0;      // `UnitInfoBase::getLimitExLvNum()`     @ 0x19690a4 (`+0x2ac`); the attack/magic
    // `UnitInfoBase::getFirstGetUnitId()` (`0x1969030`, setter `0x1969038`): SESSION state, served as token
    // `Z06cK4Qi`, unset in our fixture. `getFirstGetRarity` (`0x1dd2a88`) resolves `UnitMst[this]` through it and
    // FALLS BACK to the unit's row when 0 (`0x1dd2ac0`), so unset ⇒ first-get == current ⇒ the bypass cannot fire.
    int firstGetUnitId = 0;
    int favorite       = 0;  // `UnitInfoBase::getFavorite()`        @ 0x1968fa8
};

// One equipped slot as the STAT fold sees it: the id, the master row, and whether the player owns it.
// The owned list decides whether the client can resolve an item object at all (`getUserEquipItemInfo`
// returns null when unowned -- EquipData.h), so an unowned slot contributes nothing and is reported.
struct UnitEquipSlot
{
    int slot              = 0;        // 1..6, the client's slot-vector order
    int itemId            = 0;        // `UserUnitEquipInfoList::getEquipIdList`
    const EquipItem* item = nullptr;  // the master row; null = no `equip_index.tsv` row (reported)
    bool owned            = false;    // present in `UserEquipItemInfo.tsv` (`getItemInfo` != null)
};

struct UnitView
{
    bool found = false;  // the master row resolved
    int id     = 0;
    // The save's identity for this copy (`og2GHy49`), from the roster row; 0 when the save holds none.
    // Equipment is keyed by it (`UnitEquipResponse` `TJ9eL80N` carries `og2GHy49` as its row key).
    long long instanceId = 0;
    UnitIdentity master;               // `unit_index.tsv` -- what the unit IS
    UnitInstance inst;                 // the player's row -- how THIS save holds it
    std::vector<UnitEquipSlot> equip;  // the equipped slots, resolved from the two equipment fixtures

    // Which stat tuple slot the endpoints describe: 0 = `Min` (Lv 1), 1 = `Max` (`maxLv`), -1 = a
    // level BETWEEN them. The between case is DERIVED (`unitStatAt` from the recovered
    // `F_UNIT_GROW_MST` curve), so -1 no longer means "refused" -- it only labels the presentation.
    int levelSlot() const;

    // The sprite directory the DISPLAY should use: the instance's skin when it has one, else the
    // master's `assetDir`. Skin rows (`UserUnitEquipInfo::getSkinId`) are not modelled yet, so this is
    // the master field today -- kept as the single call site so the skin path has one home to land in.
    const std::string& spriteDir() const { return master.assetDir; }
};

// Resolve a unit: master + authored row, then the `PROBE_UNIT_LEVEL` override (1 | max) -- a dev A/B knob that
// outranks authored data. Reports once per INSTANCE; two copies of one master differ in level and gear, so a
// caller holding one (the deck, `PartySlot`, the handover record) must pass it; the id-only form takes row 1.
UnitView unitView(int unitId);
UnitView unitView(int unitId, long long instanceId);

/**
 * The unit's TOTAL stat -- `getTotal*` (`getTotalMaxHp` 0x1ba9760 + ATK/DEF/MAG/SPR twins): the level-curve base
 * `unitStatAt` PLUS each equipped item's flat stat, skipped when the master/owned row is missing. `statIndex` 0..5 is
 * the six stats (HP, MP, ATK, DEF, MAG, SPR); -1 = no base. Measured not read (`unit_stat_source.md` §3).
 */
int unitTotalStat(const UnitView& v, int statIndex);
// The same fold at an arbitrary level: the card shows each crossed level, and the equipment term is constant.
int unitTotalStatAt(const UnitView& v, int statIndex, int level);
