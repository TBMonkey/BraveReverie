// GachaSelfCheck -- the Stage 4 fixture selfcheck for the gacha banner list + rates slice: the locked
// parsers/predicates in GachaData/GachaRates against the labelled host fixture. Run with PROBE_MODE=gachacheck;
// returns the number of failed checks. See gacha_banner.md §8/§10.

#pragma once

#include <string>

namespace gacha
{
int gachaSelfCheck(const std::string& bannerFixturePath, const std::string& rateFixturePath);
}
