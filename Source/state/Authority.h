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

/** `PROBE_MODE=authority`: apply `PROBE_AUTHORITY_SPEC` to `PROBE_AUTHORITY_SAVE`; returns the exit code. */
int runAuthorityProbe();

/** `PROBE_MODE=equipauth`: apply `PROBE_EQUIP_SPEC` to `PROBE_EQUIP_SAVE`; returns the exit code. */
int runEquipAuthorityProbe();

}  // namespace state
