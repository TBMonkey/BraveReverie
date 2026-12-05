// results/BattleResultSave -- build the mission report from the model and hand it to the Local Authority.
//
// What the client does, and why this mirrors it: at mission end the client applies the reply into its own
// singletons (`MissionResultResponse::readParam` 0x197965c -> `addExp(v,0)` 0x1e16950 / `addGil(v,0)` 0x1e16994
// -- confirmed by the emulator harness), and the level it shows is the reply's own `levelAfter`, not a
// curve we recompute. So the report carries the DECIDED level: the authority writes it rather than deriving it,
// which is the "server decides" contract kept intact.

#include "BattleResultSave.h"

#include "BattleResultModel.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace result
{
state::Outcome persistResult(const Model& m)
{
    state::Outcome out;
    const char* dir = std::getenv("PROBE_SLOT_DIR");
    if (dir == nullptr || *dir == '\0')
    {
        std::printf("SAVE: not written -- no PROBE_SLOT_DIR (a projection-only run must never write a save)\n");
        return out;
    }
    if (!m.fromReply())
    {
        std::printf("SAVE: not written -- the model is a fixture, not a mission-end reply\n");
        return out;
    }
    if (!m.win())
    {
        std::printf("SAVE: not written -- the party did not win\n");
        return out;
    }

    state::MissionReport r;
    r.missionId = std::to_string(m.missionId());
    r.gil       = m.gil();
    r.repeatRun = m.repeatRun();
    for (const UnitGain& g : m.unitGains())
    {
        if (g.instanceId == 0)
            continue;  // a card with no instance (the party fallback) cannot be addressed
        state::UnitGain u;
        u.instanceId = g.instanceId;
        u.exp        = g.exp;
        u.lbExp      = g.limitExp;
        u.trust      = g.trust;
        // Only a level CHANGE is the authority's to write; an unchanged level is already the row's.
        u.level       = (g.levelAfter > 0 && g.levelAfter != g.levelBefore) ? g.levelAfter : 0;
        u.levelBefore = g.levelBefore;  // the reply's BEFORE half: the authority asserts it against the save
        r.units.push_back(u);
    }

    std::printf("SAVE: report mission=%s gil=%lld units=%zu repeat=%d\n", r.missionId.c_str(), r.gil, r.units.size(),
                r.repeatRun ? 1 : 0);
    out = state::applyMissionComplete(dir, r, /*commit=*/true);
    for (const auto& line : out.applied)
        std::printf("SAVE: applied  %s\n", line.c_str());
    for (const auto& line : out.deferred)
        std::printf("SAVE: deferred %s\n", line.c_str());
    for (const auto& line : out.refusals)
        std::printf("SAVE: REFUSED  %s\n", line.c_str());
    std::printf("SAVE: %s -- %zu applied, %zu deferred, %zu refusal(s)\n", out.ok ? "OK" : "REJECTED",
                out.applied.size(), out.deferred.size(), out.refusals.size());
    std::fflush(stdout);
    return out;
}
}  // namespace result
