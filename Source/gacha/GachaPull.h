// GachaPull -- banner-1 pull pure logic (contract gacha_pull.md section 3). Content layer 2; no Axmol
// headers; paths passed in. Signatures LOCKED -- a change needs a written amendment. The content layer
// rolls from its fixture and produces a plain GachaPullReport; state/Authority validates/spends/grants/
// commits (the MissionReport precedent). Authority must not read content fixtures.

#pragma once

#include "gacha/GachaData.h"
#include "state/Authority.h"

#include <string>
#include <vector>

namespace gacha
{
struct GachaPoolEntry
{
    int gachaId           = 0;
    int unitId            = 0;
    int rarity            = 0;
    double rate           = 0.0;
    Provenance provenance = Provenance::Authored;
    int lbLevel           = 0;
};
struct GachaEffectPatternRow
{
    int patternId = 0;
    int groupId   = 0;
    int rarity    = 0;
};  // zoU5J3Kq, X1IuZnj2, 9fW0TePj
struct GachaPullRequest
{
    int gachaId        = 1;
    int detailId       = 10011;
    int costKind       = 51;
    int costItem       = 0;
    int costAmount     = 200;
    int costEntryCount = 1;  // costInfo entry count (currency_matrix.md §2.2): 1 single, 0 free
    int draws          = 1;
    std::string seed   = "1";
};
bool loadPoolFixture(const std::string& path, int gachaId, std::vector<GachaPoolEntry>& out, std::string& error);
bool loadEffectPatterns(const std::string& path, std::vector<GachaEffectPatternRow>& out, std::string& error);
int effectPatternFor(const std::vector<GachaEffectPatternRow>& rows, int gachaId, int rarity);
unsigned long long gachaSeedState(const std::string& seed);
unsigned long long gachaRngNext(unsigned long long& state);
state::GachaPullReport buildGachaPull(const GachaPullRequest& req,
                                      const std::vector<GachaPoolEntry>& pool,
                                      const std::vector<GachaEffectPatternRow>& patterns,
                                      const std::vector<int>& ownedMasterIds,
                                      std::string& error);
int gachaPullProbe(const std::string& poolPath, const std::string& patternsPath);  // PROBE_MODE=gachapull
}  // namespace gacha
