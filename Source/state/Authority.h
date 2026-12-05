#pragma once
// state/Authority -- the ONE writer of a save slot (docs/design/game_state/authority.md): headless, no Axmol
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

/** `PROBE_MODE=authority`: apply `PROBE_AUTHORITY_SPEC` to `PROBE_AUTHORITY_SAVE`; returns the exit code. */
int runAuthorityProbe();

}  // namespace state
