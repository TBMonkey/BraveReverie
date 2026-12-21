// GachaSelfCheck.cpp -- see GachaSelfCheck.h. The Stage 4 fixture gate (PROBE_MODE=gachacheck, ACC-2/ACC-5):
// the locked parsers/predicates against the labelled fixture and the contract's locked reference rows. The
// oracles are the contract rows and the decompiled grammars (cited VMAs) -- never self-recomputed arithmetic.

#include "gacha/GachaSelfCheck.h"

#include "gacha/GachaData.h"
#include "gacha/GachaRates.h"

#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <set>
#include <string>
#include <vector>

namespace
{
int g_fail = 0;

void check(const char* what, bool ok)
{
    std::printf("GACHACHECK: %-58s %s\n", what, ok ? "[OK]" : "[FAIL]");
    if (!ok)
        ++g_fail;
}

// Locked reference raw (contract section 8, banner-1 costInfo column), verbatim -- an independent oracle.
const char* kRefCost = "51:0:200:1";
// Authored 9999-form vector; mirrors fixture row 1's costInfo column (grammar coverage, ACC-5).
// Prefix form: "9999" + 4 more ':' fields = EXACTLY 5 (0x1cec090 requires 5); f0 is the 9999 sentinel.
const char* k9999Cost = "9999:7:11:13:17";

bool inSet(int t, std::initializer_list<int> s)
{
    for (const int v : s)
        if (t == v)
            return true;
    return false;
}

// Entry tab mapping in the section 6 order: free->1, exchange->3, limited->2, else 0 (type 6 -> free).
int entryTab(int t)
{
    const gacha::GachaMstMirror m{t};
    if (m.isFreeType())
        return static_cast<int>(gacha::GachaTab::Free);
    if (m.isExchangeType())
        return static_cast<int>(gacha::GachaTab::Exchange);
    if (m.isLimitedType())
        return static_cast<int>(gacha::GachaTab::Limited);
    return static_cast<int>(gacha::GachaTab::Default);
}
}  // namespace

namespace gacha
{
int gachaSelfCheck(const std::string& bannerFixturePath, const std::string& rateFixturePath)
{
    g_fail = 0;
    std::string err;

    // 1. Banner fixture load + provenance (ACC-2).
    GachaBannerList banners;
    const bool loaded = loadGachaFixture(bannerFixturePath, banners, err);
    check("fixture: banner TSV loads (locked header, '#' comments)", loaded);
    if (!loaded)
    {
        std::printf("GACHACHECK: error: %s\n", err.c_str());
        std::printf("GACHACHECK: %d failure(s)\n", g_fail);
        return g_fail;
    }
    check("fixture: >=1 row (every row provenance-labelled by the loader)", !banners.rows.empty());
    if (banners.rows.empty())
    {
        std::printf("GACHACHECK: %d failure(s)\n", g_fail);
        return g_fail;
    }
    const GachaBannerRow& r0 = banners.rows[0];
    check("fixture: row0 == locked reference (banner 1 / detail 10011 / mixed)",
          r0.gachaId == 1 && r0.detailId == 10011 && r0.dispOrder == 1 && r0.type == 0 && r0.gachaLayout == 0 &&
              r0.provenance == Provenance::Mixed);
    check("fixture: row0 keys/window/gate per the locked reference row",
          r0.titleKey == "MST_GACHA_NAME_1" && r0.explainLongKey == "MST_GACHA_EXPLAIN_LONG_1" &&
              r0.explainShortKey == "MST_GACHA_EXPLAIN_SHORT_1" && r0.buttonBase == "gacha_btn_n" &&
              r0.windowStart == "2026-01-01 00:00:00" && r0.windowEnd == "2030-12-31 23:59:59" &&
              r0.overlayVariant == 2 && r0.rateGate50);
    check("fixture: banner-1 art mapping splits list/detail (authored stand-in)",
          r0.listArt == "gacha_20200430_free_daily_10ren_top.png" &&
              r0.detailArt == "gacha_20200430_free_daily_10ren.png");
    check("fixture: row0.cost == parseCostInfo('51:0:200:1') -> one entry {51,0,200,1}",
          r0.cost.entries == std::vector<std::vector<int>>({{51, 0, 200, 1}}) && !r0.cost.prefixed9999);
    const bool has3 = banners.rows.size() >= 3;
    check("fixture: row1.cost 9999 branch -> {{9999,0,11,13,17}} + field1 '7'",
          has3 && banners.rows[1].cost.entries == std::vector<std::vector<int>>({{9999, 0, 11, 13, 17}}) &&
              banners.rows[1].cost.prefixed9999 && banners.rows[1].cost.field1 == "7");
    check("fixture: authored coverage rows (type 7 limited; type 6 overlap)",
          has3 && banners.rows[1].type == 7 && banners.rows[2].type == 6 &&
              banners.rows[1].provenance == Provenance::Authored && banners.rows[2].provenance == Provenance::Authored);
    GachaBannerList bad;
    check("fixture: unreadable path fails with an error",
          !loadGachaFixture("/nonexistent/gacha_fixture.tsv", bad, err) && !err.empty());

    // 2. Rates fixture: the locked authored rows (the client renders a WebView; Option A, DF-U4).
    GachaRateTable rates;
    const bool ratesLoaded = loadRateTiersFixture(rateFixturePath, 1, rates, err);
    check("rates: TSV loads for gacha 1", ratesLoaded);
    check("rates: rows == locked reference (1:0.50 2:0.45 3:0.05), provenance authored",
          ratesLoaded && rates.gachaId == 1 && rates.tiers.size() == 3 && rates.provenance == Provenance::Authored &&
              rates.tiers[0].rarity == 1 && std::fabs(rates.tiers[0].rate - 0.50) < 1e-9 &&
              rates.tiers[1].rarity == 2 && std::fabs(rates.tiers[1].rate - 0.45) < 1e-9 &&
              rates.tiers[2].rarity == 3 && std::fabs(rates.tiers[2].rate - 0.05) < 1e-9);
    GachaRateTable nope;
    check("rates: unknown gachaId fails with an error",
          !loadRateTiersFixture(rateFixturePath, 999, nope, err) && !err.empty());

    // 3. Cost grammar, both branches incl. the placeholder 0 (ACC-5). Oracle: 0x1cec090 + locked raw.
    GachaCostFields cost;
    parseCostInfo(kRefCost, cost);
    check(
        "cost: plain '51:0:200:1' -> one entry {51,0,200,1}, no 9999 prefix",
        !cost.prefixed9999 && cost.entries == std::vector<std::vector<int>>({{51, 0, 200, 1}}) && cost.field1.empty());
    parseCostInfo(k9999Cost, cost);
    check("cost: 9999 form -> entry [f0,0,f2,f3,f4] placeholder at index 1 + field1 string",
          cost.prefixed9999 && cost.entries == std::vector<std::vector<int>>({{9999, 0, 11, 13, 17}}) &&
              cost.field1 == "7");
    parseCostInfo("9999:7:11:13:17:19", cost);
    check("cost: 9999 with !=5 fields contributes nothing (map insert inside the 5-field path)",
          cost.prefixed9999 && cost.entries.empty());
    parseCostInfo("1:9999:2", cost);
    check("cost: '9999' mid-element stays plain (starts-with test, 0x1cec214)",
          !cost.prefixed9999 && cost.entries == std::vector<std::vector<int>>({{1, 9999, 2}}));
    GachaCostFields noFriend;
    parseCostInfo("52:0:200:1", noFriend);
    parseCostInfo(kRefCost, cost);
    check("friend: 0x1cecb24 scan -- entry[0]==51 true; empty cost and non-51 entry false",
          isFriendGacha(cost) && !isFriendGacha(GachaCostFields{}) && !isFriendGacha(noFriend));

    // 4. Schedule grammar (0x1cf1560): sort ascending, 1-field single, >=3-field ignored.
    GachaScheduleFields sched;
    parseScheduleBannerInfo("2:beta,1:alpha", sched);
    check("schedule: pairs sort ascending by (key,value)",
          sched.single.empty() && sched.entries.size() == 2 && sched.entries[0].key == 1 &&
              sched.entries[0].value == "alpha" && sched.entries[1].key == 2 && sched.entries[1].value == "beta");
    parseScheduleBannerInfo("1:a,2:b,c", sched);
    check("schedule: 1-field -> single; >=3-field ignored", sched.single == "c" && sched.entries.size() == 2);
    parseScheduleBannerInfo("solo", sched);
    check("schedule: bare 1-field raw -> single only", sched.single == "solo" && sched.entries.empty());

    // 5. Detail grammar (0x21433cc): path A appends in list order; path B overwrites the first index
    // match's +0x20 with atoi(f1); no match -> no append.
    std::vector<GachaBannerInfo> det;
    parseDetailBannerInfo("3:gamma,1:alpha,5", "", det);
    check(
        "detail: path A appends (int,string) in list order, non-2-field skipped",
        det.size() == 2 && det[0].index == 3 && det[0].text == "gamma" && det[1].index == 1 && det[1].text == "alpha");
    std::vector<GachaBannerInfo> detB;
    parseDetailBannerInfo("1:alpha,2:beta", "2:42,9:77", detB);
    check("detail: path B overwrites first index match (+0x20=atoi f1); no match -> no append",
          detB.size() == 2 && detB[0].index == 1 && detB[0].overlay == 0 && detB[1].index == 2 &&
              detB[1].text == "beta" && detB[1].overlay == 42);

    // 6. Extra-table parse (0x196b664): ids atoi, flags StrToInt-1, empty tokens skipped. ACC-5: the
    // shipped table has NO banner-1 row -- detail_id 10011 is authored (fixture row 0 carries it).
    GachaDetailExtraRow extra;
    const bool extraOk = parseDetailExtraRow("12", "345", "1,3,5", "2,4", extra, err);
    check("extra: ids atoi; flags StrToInt-1; sets hold {0,2,4} / {1,3}",
          extraOk && extra.gachaId == 12 && extra.detailId == 345 && extra.newFlagSet == std::set<int>({0, 2, 4}) &&
              extra.upgradeFlagSet == std::set<int>({1, 3}));
    parseDetailExtraRow("12", "345", "1,,3", "", extra, err);
    check("extra: empty tokens skipped; empty flag raw -> empty set",
          extra.newFlagSet == std::set<int>({0, 2}) && extra.upgradeFlagSet.empty());
    check("extra: empty id token -> host-guard error (the client would atoi 0)",
          !parseDetailExtraRow("", "345", "", "", extra, err) && !err.empty());
    check("extra: banner-1 detail_id 10011 authored (no shipped row; fixture row 0)",
          r0.detailId == 10011 && r0.provenance == Provenance::Mixed);

    // 7. Tab predicates vs the DF-S01 sets + entry-order mapping (ACC-2; sections 6/7).
    const int types[] = {0, 1, 2, 6, 7, 8, 9, 50, 899, 900};
    bool payOk        = true;
    bool freeOk       = true;
    bool exchOk       = true;
    bool limOk        = true;
    for (const int t : types)
    {
        const GachaMstMirror m{t};
        payOk &= m.isPayType() == !inSet(t, {0, 6, 8, 7, 50, 900});
        freeOk &= m.isFreeType() == inSet(t, {0, 6, 900});
        exchOk &= m.isExchangeType() == inSet(t, {6, 8});
        limOk &= m.isLimitedType() == inSet(t, {7, 50});
    }
    check("predicates DF-S01: isPayType false on {0,6,8,7,50,900}", payOk);
    check("predicates DF-S01: isFreeType true on {0,6,900}", freeOk);
    check("predicates DF-S01: isExchangeType true on {6,8}", exchOk);
    check("predicates DF-S01: isLimitedType true on {7,50}", limOk);
    const GachaMstMirror m6{6};
    check("type-6 overlap: free AND exchange; entry order gives free before exchange",
          m6.isFreeType() && m6.isExchangeType());
    check("tab mapping: 0/6/900->Free 7->Limited 8->Exchange 1->Default", entryTab(0) == 1 && entryTab(6) == 1 &&
                                                                              entryTab(900) == 1 && entryTab(7) == 2 &&
                                                                              entryTab(8) == 3 && entryTab(1) == 0);
    check("banner 1 (type 0) lands the FREE tab (section 7.16)",
          entryTab(banners.rows[0].type) == static_cast<int>(GachaTab::Free));

    std::printf("GACHACHECK: %d failure(s)\n", g_fail);
    return g_fail;
}
}  // namespace gacha
