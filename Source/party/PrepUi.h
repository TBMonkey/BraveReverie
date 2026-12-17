// PrepUi -- the battle-prep screens' shared surface: the two layout families, their atlases, the mission record.
// Why its own module: the companion picker and the departure page read from the same two shipped families and
// paint from the same atlases, and both are handed the same mission; one home keeps them from drifting apart.
// Not modelled: the area-map widget behind the page (the host draws the shared common ground instead), the
// server's reinforcement lists, and every number the mission's own MST would carry.

#pragma once

#include "SharedChrome.h"     // UiScene, UiSlotHost, the top bar and the legacy sub-header
#include "party/PrepState.h"  // the loadout both screens carry

#include <string>

#include "Resolution.h"  // the design size + the family-CSV resolver

namespace prep
{
// One mission as the prep chain knows it. The host holds no MissionMst row, so the flow passes what it has.
struct MissionContext
{
    int id    = 0;
    int phase = 1;
    std::string name;  // the sub-header title (the client's `MissionMst::getMissionName`)
};

// The mission family is v9.0.0's base-APK copy: the live resource packs do not ship `layout/mission/`, and the
// tutorial tier's anchors differ (unit offset 301 vs 291, the top-right cluster 40 px lower).
const std::string& missionLayoutDir();
// The reinforcement family is the live tier -- it has no APK-tier copy.
const std::string& reinforcementLayoutDir();

// Load every atlas and search path these screens name. Idempotent; each screen calls it from `build`.
void loadPrepAssets();

// The deck pager: 5 OFF marks + the ON mark at `activeMark` (0-based, clamped 0..4) + the arrow pair, per
// `setScrlList` 0x26ca584 / `getMarkPosition` 0x26caff0. The CSV mark rows must be present/built (not in
// `cfg.hidden`) for `rowOrigin`/`rowExplicitSize`; hidden after building. False if page/rect missing.
bool buildDeckPager(UiScene* page, int activeMark);

}  // namespace prep
