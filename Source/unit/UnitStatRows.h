// UnitStatRows -- the six-stat status block shared by the unit-menu family: `GameUtils::setUnitStatus`
// 0x19dcc90 (menu) and `UnitDetailCommonScene::setUnitParameter` 0x25c6cf8 (detail) both draw six TOTAL
// mains + add-delta minis (arrow + green/red bitmap number, flashing together via setAnimeFlashing
// 0x19df4f4). Not modelled: the rate-up-limit branch -- font 0x2e, `unit_status_uplimit_mini.png`,
// `RateUpLimitUtil::checkReachedRateUpLimit` 0x1a7cc40 (gap AX-246a).

#pragma once

#include <string>

class UiScene;
struct UnitStatusTotals;

namespace unitstats
{
// The mini number's anchor: the client's two builders spell the same 14-high row differently.
enum class MiniAnchor
{
    TopRight,     // UnitMenuScene
    BottomRight,  // UnitDetailCommonScene
};

// @re[0x19dece4] GameUtils::getUnitStatusReviseLabel -> re-point a built number row's bitmap in place.
void setNumberText(UiScene* ui, const std::string& row, const std::string& value, const char* tag);

// @re[0x19dcc90] GameUtils::setUnitStatus -> the six mains + the six add-delta minis, one loop.
void drawStatusBlock(UiScene* ui, const UnitStatusTotals& totals, MiniAnchor anchor, const char* tag);

// The Lv/EXP progress bar (setUnitLevelInfo 0x25c6564 / setUnitStatus 0x19dcc90): fill = exp/need
// (need = needUnitExp(unitId, lv+1)); full at maxLv or absent need. `needExp` is passed by the caller
// so this unit-layer file does not include app/HostData.h.
void drawLevelExpBar(UiScene* ui, int lv, int maxLv, long long exp, int needExp, const char* tag);
}  // namespace unitstats
