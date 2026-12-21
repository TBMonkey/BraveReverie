// GachaRates -- the rates side of the gacha slice (contract gacha_banner.md section 8, Option A). The
// client renders rates in a WebView (sgGachaDropRateWebScene::getUrl 0x2191af0 -> UrlMst::getUrl
// 'GACHA_RATE_URL'; the final <WEB> URL is not recoverable from shipped data), so the host table is
// AUTHORED tiers, labelled per row; the Stage 5 UI waits on the U-19 promotion. Signature LOCKED.

#pragma once

#include <string>
#include <vector>

#include "gacha/GachaData.h"  // Provenance

namespace gacha
{
struct GachaRateTier
{
    int rarity  = 0;
    double rate = 0.0;
};
struct GachaRateTable
{
    int gachaId = 0;
    std::vector<GachaRateTier> tiers;
    Provenance provenance = Provenance::Authored;
};
bool loadRateTiersFixture(const std::string& path, int gachaId, GachaRateTable& out, std::string& error);
}  // namespace gacha
