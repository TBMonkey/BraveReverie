// EquipData -- the equipment MASTER (`F_EQUIP_ITEM_MST`) and the player's owned/equipped rows. Three objects the
// client keeps apart, so the host does too: the MASTER (`EquipItemMst`, the flat stats), the OWNED list
// (`UserEquipItemInfoList`, `MBPCGT84`, keyed by id with a count) and the per-instance slot vector
// (`UserUnitEquipInfoList`, `TJ9eL80N` -- ids only); the equip view and the stat fold both need all three.
// The read path explains an unowned id folding to zero: `getUserEquipItemInfo` 0x1dd28c4 resolves through the OWNED
// list (`getItemInfo` 0x1d90f34) and returns NULL when not owned, so the view draws a blank frame and the fold
// contributes nothing -- reported, not filled. Data: `equip_index.tsv`
// (`tools/equip_index.py`) and `tools/host/player_state/`; every fixture is READ, and absence is REPORTED.
#pragma once

#include "MainScene.h"  // the Axmol umbrella + the AX_PROBE_LINE selection (the project convention)

#include <array>
#include <string>
#include <utility>
#include <vector>

struct EquipItem
{
    int id = 0;  // `J1YX9kmM` EquipId
    std::string nameJp;
    int rarity   = 0;  // `52KBR9qV` EquipmentRarity
    int category = 0;  // `8DZGF4Nn` EquipmentTypeId -- checked against the unit's `yY7U9TsP` when authoring
    // The six FLAT stat additions. The five non-HP tokens are shared with `F_MONSTER_PARTS_MST`; the
    // ATK/DEF mapping is fixed by the recorded request log's decomposition.
    long long hp = 0, mp = 0, atk = 0, def = 0, mag = 0, spr = 0;
    std::string hitRange;       // `u2I6pR9T`, "min,max" -- carried; its consumer is unread
    std::string elementResist;  // the 8-value arrays
    std::string statusResist;
    int physResist = 0;          // `f67khsQZ`, percent -- the damage-cut fields
    int magResist  = 0;          // `Q1qLbx93`
    std::string elementInflict;  // `Jn6BbR2P`
    std::string extraStatus;     // `zPu2iUK8`, the ":"-gated Death-resist carrier (see below)
    // Parsed resist/atk arrays (the client's stores): CSV position k is getter element k+1; the atk
    // bytes are normalized to 0/1 by the setter (cset ne, 0x1c65c50). Filled by parseEquipResistArrays.
    std::array<int, 8> elemAtk{};
    std::array<int, 8> elemResistArr{};
    std::array<int, 8> statusResistArr{};
    // Death resist short (+0x16e): flag 1 -> vec[1] or 100 when size < 2, else 0 (setExtraStatusValue;
    // the ladder reads the short signed).
    int deathResist = 0;
    // `EquipItemMst+0xd8` (`znGsI4f8`) and `+0xda` (`fUnkv59o`), whose conjunction is
    // `isTwoHandOnlyWeapon` 0x1c658f0. `twoHandKnown` is false on an artifact emitted before the columns
    // existed -- the passive modes that need them REFUSE rather than read false.
    bool twoHand      = false;
    bool twoHandPair  = false;
    bool twoHandKnown = false;
    // The RAW bytes, because the weapon-class predicates are not booleans of the same pair -- `isWeapon`
    // 0x1c65914 is `+0xd8 == 1`, `isOneHandWeapon` 0x1c667b0 adds `(+0xda & 0xfd) == 0` and `isTwoHandOnlyWeapon`
    // 0x1c658f0 adds `+0xda == 1`. A bool pair cannot tell 0 from 2, which is the distinction `isOneHandWeapon` reads.
    int twoHandByte = 0;  // `znGsI4f8` -> `+0xd8`
    int pairByte    = 0;  // `fUnkv59o` -> `+0xda`

    /** `EquipItemMst::isWeapon()` 0x1c65914 -- a weapon at all (`+0xd8 == 1`). */
    bool isWeapon() const { return twoHandKnown && twoHandByte == 1; }
    /** `EquipItemMst::isOneHandWeapon()` 0x1c667b0 -- `+0xd8 == 1 && (+0xda & 0xfd) == 0` (0 or 2). */
    bool isOneHandWeapon() const { return twoHandKnown && twoHandByte == 1 && (pairByte & 0xfd) == 0; }
    /** `EquipItemMst::isTwoHandOnlyWeapon()` 0x1c658f0 -- `+0xd8 == 1 && +0xda == 1`. */
    bool isTwoHandOnlyWeapon() const { return twoHandKnown && twoHandByte == 1 && pairByte == 1; }
    // The equipment share: `EquipItemBase::getLearnAbility()` 0x1c623f8 returns `this+0x80`, the
    // `t42Xb3jV` CSV -- the ability ids the item grants (`getLearnAbilityIdList` parses it on ",").
    std::string learnAbility;
};

/** The item master row, or nullptr when the index has no such id -- the caller reports, never invents. */
const EquipItem* equipItem(int itemId);

/** Parse an item's CSV resist carriers into the arrays above (elemAtk normalized 0/1; deathResist gated). */
void parseEquipResistArrays(EquipItem& it);

/** How many copies the account holds (`UserEquipItemInfoList::getItemNum`, token `Qy5EvcK1`). The TYPE-21
 * equipment list, not the type-20 bag, and the held count rather than "owned" -- an id worn on a unit is owned
 * with an empty list (the starter kit). Use `equipIsOwned` for the ownership question. */
int equipOwnedCount(int itemId);

/** Is the id owned at all? `equipped somewhere OR held in the type-21 list` -- the recovered rule, implemented on
 * server side by the emulator harness's equipment export, which records why both halves are
 * needed: an equipped id that is owned by neither half is invisible (`getItemInfo` returns null -> blank frame). */
bool equipIsOwned(int itemId);

/** One unit INSTANCE's equipped slots, slot 1..6 (`TJ9eL80N`'s row key is `og2GHy49`); a master-keyed row is
 * used AND reported, so an old tree cannot silently lose equipment. */
std::vector<std::pair<int, int>> unitEquipSlotsByInstance(long long instanceId, int masterId);

/** `UserEquipItemInfo::getLearnAbilityIdList()` 0x1d94214: the master's `getLearnAbility()` (`this+0x80`, token
 * `t42Xb3jV`) split on "," by `CommonUtils::toVector<int>` 0x134c770; a null master or an empty string gives none. */
std::vector<int> equipLearnAbilityIds(const EquipItem* item);
