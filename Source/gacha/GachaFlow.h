// GachaFlow -- the wave-5 gacha flow session (contract gacha_pull.md §2h). One session is shared across the
// gacha routes (Top -> Detail -> Confirm -> pull -> Effect -> UnitGet -> Detail): the banner row, the env-
// selected slot/seed/commit, the pull report and the last error. MainScene owns it -- routeTo rebuilds
// RouterScreen per route, so a route member would not survive the walk. Content layer 2: pure data + the
// pull step, no Axmol headers (the GachaPull.cpp shape; paths passed in, env read directly).

#pragma once

#include "gacha/GachaData.h"
#include "state/Authority.h"

#include <string>

namespace gacha
{
struct GachaFlow
{
    GachaBannerRow row;  // banner fixture row 0 (§2h: the pull's cost source)
    bool hasRow = false;
    std::string slotDir;  // PROBE_GACHA_SAVE (required for the pull)
    std::string seed = "1";
    bool commit      = false;
    std::string poolPath;
    std::string patternsPath;
    bool hasReport = false;
    state::GachaPullReport report;
    std::string lastError;  // the last refusal reason (Confirm stays on a refusal)
};

/** The pull step (§2h): mirrors §3 gachaPullProbe on the screen path, printing the §3 lines. True on
 *  success (the report is stored; route Effect); false on refusal (lastError set; stay on Confirm). */
bool gachaFlowPull(GachaFlow& flow);
}  // namespace gacha
