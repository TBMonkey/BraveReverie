#pragma once
// state/Authority -- the ONE writer of a save slot: headless, no Axmol
// headers, the slot directory passed in. A refusal writes NOTHING -- whole-report, never partial.

#include <string>
#include <vector>

namespace state
{
/** One unit's mission gain, as the client's mission-end report carries it. */
struct UnitGain
{
    long long instanceId  = 0;
    long long exp         = 0;  // EXP gained this mission
    long long lbExp       = 0;  // Limit-Burst EXP
    long long trust       = 0;  // affinity / trust points
    long long level       = 0;  // the level the AUTHORITY DECIDED (>0 = write it; 0 = derive it, or defer)
    long long levelBefore = 0;  // what the reply says the unit WAS (>0 = a staleness assertion against the row)
};

/** The client's report: the authority decides, the report only proposes ("1,500 vs 300"). */
struct MissionReport
{
    std::string missionId;
    long long gil  = 0;
    bool repeatRun = false;  // a repeat clear carries no first-clear award, so it cannot append a clear
    std::vector<UnitGain> units;
};

/** What the authority did, and why it did nothing when it did not. */
struct Outcome
{
    bool ok = false;
    std::vector<std::string> refusals;
    std::vector<std::string> applied;
    std::vector<std::string> deferred;  // named limits; never silent
    std::string path;
    std::string backupPath;
};

/** Apply a mission report to the slot whose `save.json` lives in `slotDir`; `commit == false` is a dry run. */
Outcome applyMissionComplete(const std::string& slotDir, const MissionReport& report, bool commit);

/** One equip change, as the client's screen wrapper issues it: slot + item type (0x15 equip, 0x16
 *  materia), the new item id (0 = clear) and the wearer to steal it from, if any (0 = none). */
struct EquipItemCommand
{
    long long instanceId = 0;
    int slot             = 0;
    int itemType         = 0x15;
    int newItemId        = 0;
    long long wearerId   = 0;
};

/** Apply an equip change to the slot's save (active deck, projected party type): validate owned-ness
 *  and ranges, clear the wearer's slot first (the wrapper's steal), write the slot, commit atomically. */
Outcome applyEquipChange(const std::string& slotDir, const EquipItemCommand& cmd, bool commit);

/** One unit's favorite flag, the only state `UnitFavoriteRequest` carries (`R8U3uD1i` set/clear). */
struct UnitFavoriteCommand
{
    long long instanceId = 0;
    int favorite         = 0;  // 0 = clear, 1 = set
};

/** Apply a favorite change to the slot's roster row (`roster[].favourite`), commit atomically. */
Outcome applyUnitFavorite(const std::string& slotDir, const UnitFavoriteCommand& cmd, bool commit);

// ---- gacha pull (contract gacha_pull.md section 3; signatures LOCKED) ----------------------------------

/** One awarded unit, as the pull report proposes it. */
struct GachaAward
{
    int masterId      = 0;
    int grantedRarity = 0;  // 1..3 (banner-1 pool tier)
    int level         = 1;  // decided level (1 for a fresh unit)
    int lbLevel       = 0;  // proposed roster default: 1 when the unit carries a limit burst, else 0
};

/** The pull report: the content layer rolls, the authority decides (the mission-report shape, mirrored). */
struct GachaPullReport
{
    int gachaId        = 0;
    int detailId       = 0;
    int costKind       = 0;          // 0 free; 20/23 item; 30 gil; 50 lapis; 51 friend point (currency_matrix.md §1)
    int costItem       = 0;          // item id for kinds 20/23, 0 for 30/50/51
    int costAmount     = 0;          // the cost's amount (banner 1: 200)
    int costEntryCount = 1;          // costInfo entry count: 1 = the single-entry host accepts, 0 = free
    int draws          = 0;          // 1
    std::vector<GachaAward> awards;  // size == draws, draw order
    std::vector<int> newIds;         // awarded masterIds absent from the pre-pull roster
    int effectPatternId = 0;
    std::string provenance;  // labelled ("authored")
};

/** What the authority did with a pull report: the standard Outcome, plus the instance ids it minted. */
struct GachaPullOutcome
{
    Outcome outcome;
    std::vector<long long> assignedInstanceIds;  // one per award in order (filled when outcome.ok)
};

inline constexpr int kGachaUnitBoxLimit = 10000;  // F_DEFINE_MST UNIT_GACHA_LIMIT (shipped, YjIUDJ97=10000)

/** Apply a gacha pull report to the slot: spend friend points, mint roster rows, commit atomically.
 *  Validates everything before touching the document; a refusal writes NOTHING (whole-report rule). */
GachaPullOutcome applyGachaPull(const std::string& slotDir, const GachaPullReport& report, bool commit);

/** Read-only: the slot's roster master ids in roster order; false when save.json is unreadable. */
bool readRosterMasterIds(const std::string& slotDir, std::vector<int>& outMasterIds);

/** `PROBE_MODE=authority`: apply `PROBE_AUTHORITY_SPEC` to `PROBE_AUTHORITY_SAVE`; returns the exit code. */
int runAuthorityProbe();

/** `PROBE_MODE=equipauth`: apply `PROBE_EQUIP_SPEC` to `PROBE_EQUIP_SAVE`; returns the exit code. */
int runEquipAuthorityProbe();

}  // namespace state
