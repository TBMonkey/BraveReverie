// BattleInputs -- the handover record: everything the battle is handed, each value with where it came from.
// Why its own module: the save is projected into the host's tables and `BattleState` must not read them itself;
// one resolver names the source of every input (serve · save · probe) so a fixture can never read as served data.
// The join and this record's shape are the data contract's; the persistence rule is that the document is
// the source and the tables its projection.
// Ours, not a client class: the client hands `PlayerParty::entry` live pointers into the save.
// Not modelled: the carrier `nowHp`/`nowMp` (G7), materia / vision card / beast stat folds (G3, no projected
// table), the carry list and the item filter (G6), the saved auto/repeat options (the probes stand in).

#pragma once

#include "BattleContent.h"  // ResolvedBattle (serve) -- the content half of the record

#include <string>
#include <vector>

// One provenance row: the field with its value on the left, the source on the right. `print` is the only reader.
struct BattleInputRow
{
    std::string field;
    std::string source;
};

// A bag row as the item gate reads it (`UserItemInfo`'s id + count). The battle's own list, not the carry list.
struct BattleItemInput
{
    int id    = 0;
    int count = 0;
};

/**
 * One player unit as the battle is handed it: the save's identity and levels, the stat COMPONENTS the totals are
 * summed from, and the equipment-derived terms the damage path reads. Every total is computed here, once, so no
 * getter re-reads the save mid-battle.
 */
struct BattleUnitInput
{
    int slot             = 0;  // 1-based battle slot (the client's `unit_panelN` order)
    long long instanceId = 0;  // `og2GHy49` -- the save's identity for THIS copy
    int masterId         = 0;
    std::string name;
    std::string dir;  // the sprite directory the display layer draws from (the master's, skin rows unmodelled)
    int level = 0, exp = 0;
    int lbId = 0, lbLevel = 0;  // the master's burst id + the instance's level (the action's coefficient and the
                                // gauge's cost both come from `F_LIMITBURST_LV_MST` at this level)
    int limitExLv = 0, nvExLv = 0;
    int memberType = -1, dispOrder = -1;  // the deck row's fields; memberType 0 IS the leader (`isLeader` 0x1d7ef74)
    bool leader    = false;
    bool companion = false;  // the sixth slot -- `setUnitPosition(u, 5, 2)` + the friend/reinforcement flags
    std::string tribeCsv;    // `UnitMst+0xb8` (`a9qg8vnP`)
    int nvType = 0, dropCheckCnt = 0;
    std::string lbName;
    std::vector<int> equip;           // 6 slots, 0 = empty; `UserUnitEquipInfoList`
    std::vector<int> materia;         // 4 slots, 0 = empty -- no projected table yet (G3)
    int visionCard = 0;               // the unit's card -- no projected table yet (G3)
    int beastId = 0, beastLevel = 0;  // the esper -- the deck join ships in UnitView/PartySlot; this copy does not (G3)
    // The stat components, index HP/MP/ATK/DEF/MAG/SPR: the client sums five contributions at read time.
    long long base[6]       = {};    // the level curve (`unitStatAt`), the served BASE standing in
    long long equipFlat[6]  = {};    // the equipped items' flat stats (owned slots only)
    long long friendFlat[6] = {};    // the friend-level component -- absent (G3)
    long long beastFlat[6]  = {};    // the esper component -- absent (G3)
    long long cardFlat[6]   = {};    // the vision card -- absent (G3)
    long long total[6]      = {};    // base + equip (+ the three absent components, reported as absent)
    long long nowHp = 0, nowMp = 0;  // the carrier; `carrierKnown` false means the unit enters at full (G7)
    bool carrierKnown = false;
    std::vector<int> learned;  // `setupUserUnitSkillIdList`'s shipped half -- the ability/magic ids
    // The three equipment terms the damage path reads, resolved here so `BattleState` never calls `unitView`.
    // These follow the CLIENT's own equip-id read (`getWeaponFluctuation` 0x1bd5ed8 / `getEquipWeaponCategory`
    // 0x1c2c220 via `getEquipItemMst`), which has NO ownership gate; only the stat fold needs the owned row.
    bool hasWeaponRange = false;               // a ranged item was found -- `0` is a legal bound, so not the sentinel
    int weaponRangeLo = 0, weaponRangeHi = 0;  // the first equipped item with a hit range (`u2I6pR9T`)
    std::vector<int> equipElements;            // `Jn6BbR2P` positions i = element i+1, deduped
    std::vector<int> handCategories;           // slots 1..2's item categories, deduped
    // The resist snapshot the getTotal* ladders read (filled from the UnitView at the handover, copied
    // to the state at spawn -- see BattleState.h for the index conventions of each array).
    int ownElemResist[8]       = {};
    int ownStatusResist[9]     = {};
    int equipVcElemResist[8]   = {};
    int equipVcStatusResist[9] = {};
    int beastElemResist[8]     = {};
    int beastStatusResist[9]   = {};
    int deathResistTerm        = 0;
    bool acted                 = false;  // `PROBE_ACTED_SLOT` -- a viewing probe, named as such in the provenance
};

/**
 * The battle's one input record. `serve` is what the server and the content chain hand over, `save` is the
 * player's own state through the projection, and the probes are named where they stand in. `rows` is the
 * provenance, one entry per field, printed by `print`.
 */
struct BattleInputs
{
    bool ok = false;
    // ---- serve ----
    int missionId = 0, phase = 0;
    std::string missionSource;
    ResolvedBattle battle;
    unsigned contentSeed = 0;
    // The mission row's permits -- `MissionMst::getItemPermit` 0x1ca29d4 reads `+0xba`, which the parser fills
    // from `fV4Jn13q`'s fourth int; `getForbiddenCmd` 0x1ca2a64 returns the string at `+0xe0` (`0VCy3xHN`).
    // `MissionMst+0x3c` (`getMissionType`): the scene selector, 1 -> WaveBattleScene; 0 = not carried.
    int missionType      = 0;
    bool missionRowFound = false;
    std::string missionName;
    bool permitsRead = false;
    int itemPermit   = -1;  // -1 = not read; 0/1 from the row
    std::string forbiddenCmd;
    std::string missionRowSource;
    // ---- save ----
    int deckNo            = -1;  // `UserPartyDeckList.currentDeckNo`; -1 = the projection carries none
    int leaderSkillId     = 0;   // 0 with `leaderSkillKnown` false = the save document has no such field (G1)
    bool leaderSkillKnown = false;
    std::vector<BattleUnitInput> units;
    std::string partySource;
    int companionId   = 0;
    int companionKind = 0;  // 0 = none · -1 = present, flag unread (the loadout carries no friend/reinforcement)
    std::string companionName;
    std::vector<BattleItemInput> bag;
    std::string bagSource;
    std::string carrySource;        // the carry list's home (G6) -- the bag is not it
    bool autoRepeatEnable = false;  // `UserConfigInfo+0x114`'s probe stand-in
    bool repeatOff        = false;  // the ORIGINAL-command selector, `isBattleRepeatOff`'s stand-in
    std::string settingsSource;
    // ---- provenance ----
    std::vector<BattleInputRow> rows;
    /** One line per field: `<tag>: <field> <- <source>`. */
    void print(const char* tag) const;
};

/**
 * Resolve the record once, before anything renders. Party precedence: `PROBE_PARTY` (a probe) -> the departure
 * page's `prep::Loadout` (a screen's choice) -> the save's active deck (the projection) -> `party_fixture.txt`
 * (the stand-in). `actedSlot` is `PROBE_ACTED_SLOT`'s value, recorded on the matching slot.
 */
BattleInputs resolveBattleInputs(int actedSlot = 0);
