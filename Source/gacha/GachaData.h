// GachaData -- the gacha slice's locked host API (contract gacha_banner.md section 8). Pure logic, no Axmol.
// Signatures LOCKED. Client bodies (whole-function rule; cache ../../../APK_emulator_work/out/decompile/):
// parseCostInfo 0x1cec090 · schedule 0x1cf1560 · detail 0x21433cc · extra-row 0x196b664 · predicates
// 0x1cea47c/c4/e8/1cea504 (DF-S01) · isFriendGacha 0x1cecb24 (GachaDetailMst cost-map scan -- free fn).
// Layer: content 2.

#pragma once

#include <set>
#include <string>
#include <vector>

namespace gacha
{
enum class GachaTab
{
    Default  = 0,
    Free     = 1,
    Limited  = 2,
    Exchange = 3
};
enum class Provenance
{
    Shipped,
    Authored,
    Mixed
};

// The four tab predicates read GachaMst+0x8c (DF-S01). isFriendGacha is NOT one of them: 0x1cecb24 is
// GachaDetailMst::isFriendGacha -- a cost-map scan (any entry's first int == 0x33 == 51), so it takes
// the parsed cost, not the gacha type (free function below GachaCostFields).
struct GachaMstMirror
{
    int gachaType = 0;
    bool isPayType() const;
    bool isFreeType() const;
    bool isExchangeType() const;
    bool isLimitedType() const;
};

struct GachaCostFields
{
    bool prefixed9999 = false;
    std::vector<std::vector<int>> entries;  // one int vector per comma element; 9999 form = [f0, 0, f2, f3, f4]
    std::string field1;                     // last 9999-form field1 string (+0x130)
};
void parseCostInfo(const std::string& raw, GachaCostFields& out);
bool isFriendGacha(const GachaCostFields& cost);  // GachaDetailMst::isFriendGacha 0x1cecb24: any entry[0] == 51

struct GachaScheduleEntry
{
    int key = 0;
    std::string value;
};
struct GachaScheduleFields
{
    std::string single;                       // 1-field bare entry (+0x60)
    std::vector<GachaScheduleEntry> entries;  // 2-field pairs sorted ascending (+0x78)
    std::string windowStart;                  // names inferred (DF-U6)
    std::string windowEnd;
};
void parseScheduleBannerInfo(const std::string& raw, GachaScheduleFields& out);

struct GachaBannerInfo
{
    int index = 0;
    std::string text;
    int overlay = 0;  // +0x20; path-B int overwrite (0x21433cc), 0 on path-A append
};
// Appends to `out` (never clears); path B overwrites the first matching index's `overlay` (+0x20).
void parseDetailBannerInfo(const std::string& listA, const std::string& listB, std::vector<GachaBannerInfo>& out);

struct GachaDetailExtraRow
{
    int gachaId  = 0;
    int detailId = 0;
    std::set<int> newFlagSet;      // ugydc5sa, StrToInt(token)-1
    std::set<int> upgradeFlagSet;  // nQEbI6iO, StrToInt(token)-1
};
bool parseDetailExtraRow(const std::string& idToken,
                         const std::string& detailToken,
                         const std::string& newFlagsRaw,
                         const std::string& upgradeFlagsRaw,
                         GachaDetailExtraRow& out,
                         std::string& error);

struct GachaBannerRow
{
    int gachaId     = 0;
    int detailId    = 0;
    int dispOrder   = 0;
    int type        = 0;
    int gachaLayout = 0;
    GachaCostFields cost;  // parseCostInfo(costInfo column); positional, field names UNKNOWN (DF-U2)
    std::string titleKey;
    std::string explainLongKey;
    std::string explainShortKey;
    std::string listArt;
    std::string detailArt;
    std::string buttonBase;
    std::string windowStart;
    std::string windowEnd;
    int overlayVariant    = 0;      // mst+0x2c fixture value (authored; meaning U-L2)
    bool rateGate50       = false;  // [scene+0x5e8]+0x50 fixture value (authored; meaning DF-U1)
    Provenance provenance = Provenance::Authored;
};
struct GachaBannerList
{
    std::vector<GachaBannerRow> rows;
};
bool loadGachaFixture(const std::string& path, GachaBannerList& out, std::string& error);
}  // namespace gacha
