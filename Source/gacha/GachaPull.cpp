// GachaPull.cpp -- see GachaPull.h. The locked draw: SplitMix64 over the fixture pool, the authored
// rarity->pattern rule, and the probe that drives it end to end (contract gacha_pull.md section 3).
// Pure logic: no Axmol headers, paths passed in, no file writes beyond the Authority commit it calls.

#include "gacha/GachaPull.h"

#include "state/Wallet.h"

#include <algorithm>
#include <charconv>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

namespace
{
// NDJSON field scan: "key":"value" -- F_GACHA_EFFECT_PATTERN_MST ships strings, and the three keys the
// pull consumes are integers, so a bounded linear scan is enough (contract: no JSON lib needed).
bool ndjsonInt(const std::string& line, const char* key, int& out)
{
    const std::string pat = std::string("\"") + key + "\":\"";
    std::size_t pos       = line.find(pat);
    if (pos == std::string::npos)
        return false;
    pos += pat.size();
    const char* first = line.c_str() + pos;
    const char* end   = static_cast<const char*>(std::memchr(first, '"', line.size() - pos));
    if (end == nullptr)
        return false;
    int v                = 0;
    const auto [ptr, ec] = std::from_chars(first, end, v);
    if (ec != std::errc{} || ptr != end)
        return false;
    out = v;
    return true;
}

std::vector<std::string> splitTabs(const std::string& line)
{
    std::vector<std::string> cols;
    std::size_t start = 0;
    while (true)
    {
        const std::size_t t = line.find('\t', start);
        if (t == std::string::npos)
        {
            cols.push_back(line.substr(start));
            break;
        }
        cols.push_back(line.substr(start, t - start));
        start = t + 1;
    }
    return cols;
}

bool parseInt(const std::string& s, int& out)
{
    const char* first    = s.c_str();
    const auto [ptr, ec] = std::from_chars(first, first + s.size(), out);
    return ec == std::errc{} && ptr == first + s.size();
}

bool parseDouble(const std::string& s, double& out)
{
    const char* first    = s.c_str();
    const auto [ptr, ec] = std::from_chars(first, first + s.size(), out);
    return ec == std::errc{} && ptr == first + s.size();
}
}  // namespace

namespace gacha
{
bool loadPoolFixture(const std::string& path, int gachaId, std::vector<GachaPoolEntry>& out, std::string& error)
{
    out.clear();
    error.clear();
    std::ifstream fh(path);
    if (!fh)
    {
        error = "cannot read " + path;
        return false;
    }
    static const char* kHeader[6] = {"gachaId", "unitId", "rarity", "rate", "provenance", "lbLevel"};
    std::string line;
    bool headerSeen = false;
    int lineNo      = 0;
    while (std::getline(fh, line))
    {
        ++lineNo;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty() || line[0] == '#')
            continue;
        const std::vector<std::string> cols = splitTabs(line);
        if (!headerSeen)
        {
            headerSeen = true;
            if (cols.size() != 6)
            {
                error = "header row: expected 6 columns, got " + std::to_string(cols.size());
                return false;
            }
            for (int i = 0; i < 6; ++i)
                if (cols[i] != kHeader[i])
                {
                    error = "header row: column " + std::to_string(i) + " is '" + cols[i] + "'";
                    return false;
                }
            continue;
        }
        if (cols.size() != 6)
        {
            error = "line " + std::to_string(lineNo) + ": expected 6 columns, got " + std::to_string(cols.size());
            return false;
        }
        GachaPoolEntry e;
        if (!parseInt(cols[0], e.gachaId) || !parseInt(cols[1], e.unitId) || !parseInt(cols[2], e.rarity) ||
            !parseDouble(cols[3], e.rate) || !parseInt(cols[5], e.lbLevel))
        {
            error = "line " + std::to_string(lineNo) + ": a numeric column does not parse";
            return false;
        }
        if (cols[4] == "authored")
            e.provenance = Provenance::Authored;
        else if (cols[4] == "shipped")
            e.provenance = Provenance::Shipped;
        else if (cols[4] == "mixed")
            e.provenance = Provenance::Mixed;
        else
        {
            error = "line " + std::to_string(lineNo) + ": unknown provenance '" + cols[4] + "'";
            return false;
        }
        if (e.gachaId != gachaId)
            continue;
        out.push_back(e);
    }
    if (!headerSeen)
    {
        error = "no header row in " + path;
        return false;
    }
    return true;
}

bool loadEffectPatterns(const std::string& path, std::vector<GachaEffectPatternRow>& out, std::string& error)
{
    // Host fixture TSV (patternId/groupId/rarity) or shipped NDJSON (zoU5J3Kq/X1IuZnj2/9fW0TePj):
    // the TSV is the default `host/gacha` path, the NDJSON the contract's env override.
    out.clear();
    error.clear();
    std::ifstream fh(path);
    if (!fh)
    {
        error = "cannot read " + path;
        return false;
    }
    std::string line;
    int lineNo      = 0;
    bool headerSeen = false;
    while (std::getline(fh, line))
    {
        ++lineNo;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty() || line[0] == '#')
            continue;
        GachaEffectPatternRow r;
        if (line[0] == '{')
        {
            if (!ndjsonInt(line, "zoU5J3Kq", r.patternId) || !ndjsonInt(line, "X1IuZnj2", r.groupId) ||
                !ndjsonInt(line, "9fW0TePj", r.rarity))
            {
                error = "line " + std::to_string(lineNo) + ": missing zoU5J3Kq/X1IuZnj2/9fW0TePj";
                return false;
            }
        }
        else
        {
            const std::vector<std::string> cols = splitTabs(line);
            if (!headerSeen)
            {
                headerSeen = true;
                if (cols.size() == 3 && cols[0] == "patternId" && cols[1] == "groupId" && cols[2] == "rarity")
                    continue;
                error = "line " + std::to_string(lineNo) + ": expected header patternId/groupId/rarity";
                return false;
            }
            if (cols.size() != 3 || !parseInt(cols[0], r.patternId) || !parseInt(cols[1], r.groupId) ||
                !parseInt(cols[2], r.rarity))
            {
                error = "line " + std::to_string(lineNo) + ": expected 3 integer columns";
                return false;
            }
        }
        out.push_back(r);
    }
    if (out.empty())
    {
        error = "no effect pattern rows in " + path;
        return false;
    }
    return true;
}

int effectPatternFor(const std::vector<GachaEffectPatternRow>& rows, int gachaId, int rarity)
{
    // Prefer a row for this gachaId, else the lowest patternId of the rarity (contract section 2;
    // banner 1: rarity 1 -> 1, 2 -> 3, 3 -> 4). 0 = no matching row (the client's miss shape).
    int bestPref = INT_MAX;
    int bestAny  = INT_MAX;
    for (const auto& r : rows)
    {
        if (r.rarity != rarity)
            continue;
        bestAny = std::min(bestAny, r.patternId);
        if (r.groupId == gachaId)
            bestPref = std::min(bestPref, r.patternId);
    }
    if (bestPref != INT_MAX)
        return bestPref;
    return bestAny == INT_MAX ? 0 : bestAny;
}

unsigned long long gachaSeedState(const std::string& seed)
{
    // A non-empty all-digit decimal that fits in u64 IS the state; otherwise FNV-1a 64 over the bytes.
    if (!seed.empty())
    {
        bool allDigits = true;
        for (const char c : seed)
            if (c < '0' || c > '9')
            {
                allDigits = false;
                break;
            }
        if (allDigits)
        {
            unsigned long long v = 0;
            const char* first    = seed.c_str();
            const auto [ptr, ec] = std::from_chars(first, first + seed.size(), v);
            if (ec == std::errc{} && ptr == first + seed.size())
                return v;
        }
    }
    unsigned long long h = 14695981039346656037ULL;
    for (const unsigned char b : seed)
    {
        h ^= b;
        h *= 1099511628211ULL;
    }
    return h;
}

unsigned long long gachaRngNext(unsigned long long& state)
{
    // SplitMix64 (contract section 3, verbatim); u64 wraparound is the language's own.
    state += 0x9E3779B97F4A7C15ULL;
    unsigned long long z = state;
    z                    = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z                    = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

state::GachaPullReport buildGachaPull(const GachaPullRequest& req,
                                      const std::vector<GachaPoolEntry>& pool,
                                      const std::vector<GachaEffectPatternRow>& patterns,
                                      const std::vector<int>& ownedMasterIds,
                                      std::string& error)
{
    state::GachaPullReport report;
    error.clear();
    if (req.draws != 1)
    {
        error = "draws must be 1 (banner-1 single pull)";
        return report;
    }
    if (pool.empty())
    {
        error = "empty pool";
        return report;
    }
    if (patterns.empty())
    {
        error = "empty effect pattern table";
        return report;
    }
    // One draw: u in [0,1) from the top 53 bits, walk the pool in fixture order, first u < c;
    // if rounding selects none, the last row with rate > 0.
    unsigned long long st        = gachaSeedState(req.seed);
    const unsigned long long n   = gachaRngNext(st);
    const double u               = static_cast<double>(n >> 11) * (1.0 / 9007199254740992.0);
    double c                     = 0.0;
    const GachaPoolEntry* chosen = nullptr;
    for (const auto& e : pool)
    {
        if (e.rate <= 0.0)
            continue;
        chosen = &e;  // the fallback: the last row with rate > 0
        c += e.rate;
        if (u < c)
        {
            chosen = &e;
            break;
        }
    }
    if (chosen == nullptr)
    {
        error = "no pool row with rate > 0";
        return report;
    }
    report.gachaId        = req.gachaId;
    report.detailId       = req.detailId;
    report.costKind       = req.costKind;
    report.costItem       = req.costItem;
    report.costAmount     = req.costAmount;
    report.costEntryCount = req.costEntryCount;
    report.draws          = req.draws;
    state::GachaAward a;
    a.masterId      = chosen->unitId;
    a.grantedRarity = chosen->rarity;
    a.level         = 1;
    a.lbLevel       = chosen->lbLevel;
    report.awards.push_back(a);
    const bool owned = std::find(ownedMasterIds.begin(), ownedMasterIds.end(), a.masterId) != ownedMasterIds.end();
    if (!owned)
        report.newIds.push_back(a.masterId);
    report.effectPatternId = effectPatternFor(patterns, req.gachaId, chosen->rarity);
    if (report.effectPatternId == 0)
    {
        error = "no effect pattern for rarity " + std::to_string(chosen->rarity);
        return report;
    }
    report.provenance = "authored";
    return report;
}

int gachaPullProbe(const std::string& poolPath, const std::string& patternsPath)
{
    const char* saveEnv = std::getenv("PROBE_GACHA_SAVE");
    if (saveEnv == nullptr || *saveEnv == '\0')
    {
        std::printf("GACHAPULL: need PROBE_GACHA_SAVE=<slot dir>\n");
        std::fflush(stdout);
        return 2;
    }
    const std::string slotDir = saveEnv;
    const char* commitEnv     = std::getenv("PROBE_GACHA_COMMIT");
    const bool commit         = commitEnv != nullptr && std::atoi(commitEnv) != 0;
    const char* seedEnv       = std::getenv("PROBE_GACHA_SEED");
    const std::string seed    = (seedEnv != nullptr && *seedEnv != '\0') ? seedEnv : "1";

    // Contract currency_matrix.md §2.2: PROBE_GACHA_WALLET (comma list `<kind>:<itemId>`) prints held
    // pairs before the pull; ONLY=1 exits after them; COST (`kind:item:amount`) / COST_ENTRIES pick it.
    std::vector<std::pair<int, int>> walletPairs;
    const char* walletEnv = std::getenv("PROBE_GACHA_WALLET");
    if (walletEnv != nullptr)
    {
        const std::string list = walletEnv;
        std::size_t start      = 0;
        while (start <= list.size())
        {
            const std::size_t comma = list.find(',', start);
            const std::string piece =
                list.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
            if (!piece.empty())
            {
                const std::size_t colon = piece.find(':');
                int kind = 0, itemId = 0;
                if (colon == std::string::npos || !parseInt(piece.substr(0, colon), kind) ||
                    !parseInt(piece.substr(colon + 1), itemId))
                {
                    std::printf("GACHAPULL: bad PROBE_GACHA_WALLET pair '%s' (want kind:item)\n", piece.c_str());
                    std::fflush(stdout);
                    return 2;
                }
                walletPairs.push_back({kind, itemId});
            }
            if (comma == std::string::npos)
                break;
            start = comma + 1;
        }
    }
    const auto emitHeld = [&](const char* tag) -> bool {
        state::Wallet wallet;
        std::string werr;
        if (!state::readWallet(slotDir, wallet, werr))
        {
            std::printf("GACHAPULL: %s\n", werr.c_str());
            return false;
        }
        for (const auto& p : walletPairs)
            std::printf("GACHA_WALLET: %s kind=%d item=%d n=%lld\n", tag, p.first, p.second,
                        static_cast<long long>(wallet.held(p.first, p.second)));
        return true;
    };
    const char* walletOnlyEnv = std::getenv("PROBE_GACHA_WALLET_ONLY");
    if (walletOnlyEnv != nullptr && std::atoi(walletOnlyEnv) == 1)
    {
        if (!emitHeld("held"))
            return 2;
        std::fflush(stdout);
        return 0;
    }
    if (!walletPairs.empty() && !emitHeld("held"))
        return 2;

    int costKind = 0, costItem = 0, costAmount = 0;
    const char* costEnv        = std::getenv("PROBE_GACHA_COST");
    const std::string costSpec = (costEnv != nullptr && *costEnv != '\0') ? costEnv : "51:0:200";
    {
        const std::size_t c1 = costSpec.find(':');
        const std::size_t c2 = c1 == std::string::npos ? std::string::npos : costSpec.find(':', c1 + 1);
        if (c1 == std::string::npos || c2 == std::string::npos || !parseInt(costSpec.substr(0, c1), costKind) ||
            !parseInt(costSpec.substr(c1 + 1, c2 - c1 - 1), costItem) || !parseInt(costSpec.substr(c2 + 1), costAmount))
        {
            std::printf("GACHAPULL: bad PROBE_GACHA_COST '%s' (want kind:item:amount)\n", costSpec.c_str());
            std::fflush(stdout);
            return 2;
        }
    }
    int costEntries        = 1;
    const char* entriesEnv = std::getenv("PROBE_GACHA_COST_ENTRIES");
    if (entriesEnv != nullptr && *entriesEnv != '\0' && !parseInt(entriesEnv, costEntries))
    {
        std::printf("GACHAPULL: bad PROBE_GACHA_COST_ENTRIES '%s'\n", entriesEnv);
        std::fflush(stdout);
        return 2;
    }

    std::vector<int> owned;
    if (!state::readRosterMasterIds(slotDir, owned))
    {
        std::printf("GACHAPULL: cannot read the roster from %s\n", slotDir.c_str());
        std::fflush(stdout);
        return 2;
    }
    std::vector<GachaPoolEntry> pool;
    std::string err;
    if (!loadPoolFixture(poolPath, 1, pool, err))
    {
        std::printf("GACHAPULL: %s\n", err.c_str());
        std::fflush(stdout);
        return 2;
    }
    std::vector<GachaEffectPatternRow> patterns;
    if (!loadEffectPatterns(patternsPath, patterns, err))
    {
        std::printf("GACHAPULL: %s\n", err.c_str());
        std::fflush(stdout);
        return 2;
    }

    int t1 = 0, t2 = 0, t3 = 0;
    double rateSum = 0.0;
    for (const auto& e : pool)
    {
        if (e.rarity == 1)
            ++t1;
        else if (e.rarity == 2)
            ++t2;
        else if (e.rarity == 3)
            ++t3;
        rateSum += e.rate;
    }
    std::printf("GACHA_PULL: pool gacha=1 rows=%zu tiers=1:%d,2:%d,3:%d rateSum=%.6f\n", pool.size(), t1, t2, t3,
                rateSum);

    GachaPullRequest req;
    req.seed                            = seed;
    req.costKind                        = costKind;
    req.costItem                        = costItem;
    req.costAmount                      = costAmount;
    req.costEntryCount                  = costEntries;
    const state::GachaPullReport report = buildGachaPull(req, pool, patterns, owned, err);
    if (!err.empty())
    {
        std::printf("GACHA_PULL: refused %s\n", err.c_str());
        std::fflush(stdout);
        return 1;
    }
    std::printf("GACHA_PULL: report gacha=%d detail=%d awards=%zu new=%zu pattern=%d seed=%s\n", report.gachaId,
                report.detailId, report.awards.size(), report.newIds.size(), report.effectPatternId, seed.c_str());
    for (const auto& a : report.awards)
        std::printf("GACHA_PULL: award master=%d rarity=%d lbLevel=%d\n", a.masterId, a.grantedRarity, a.lbLevel);

    const state::GachaPullOutcome po = state::applyGachaPull(slotDir, report, commit);
    const state::Outcome& o          = po.outcome;
    for (const auto& line : o.applied)
        std::printf("GACHA_AUTHORITY: applied %s\n", line.c_str());
    for (const auto& line : o.refusals)
        std::printf("GACHA_AUTHORITY: refused %s\n", line.c_str());
    std::string ids;
    for (std::size_t i = 0; i < po.assignedInstanceIds.size(); ++i)
    {
        if (!ids.empty())
            ids += ",";
        ids += std::to_string(po.assignedInstanceIds[i]);
    }
    std::printf("GACHA_AUTHORITY: assigned %s\n", ids.c_str());
    std::printf("GACHA_AUTHORITY: %s -- %zu applied, %zu deferred, %zu refusal(s)\n", o.ok ? "OK" : "REFUSED",
                o.applied.size(), o.deferred.size(), o.refusals.size());
    if (o.ok && commit)
        std::printf("GACHA_AUTHORITY: committed %s (backup %s)\n", o.path.c_str(), o.backupPath.c_str());
    if (o.ok)
    {
        // The COST pair's held value from disk -- readWallet AFTER the call, so a committed pull
        // reports the post-spend state (contract §2.2).
        state::Wallet wallet;
        std::string werr;
        if (!state::readWallet(slotDir, wallet, werr))
        {
            std::printf("GACHAPULL: %s\n", werr.c_str());
            std::fflush(stdout);
            return 2;
        }
        std::printf("GACHA_WALLET: held-after kind=%d item=%d n=%lld\n", report.costKind, report.costItem,
                    static_cast<long long>(wallet.held(report.costKind, report.costItem)));
    }
    std::fflush(stdout);
    return o.ok ? 0 : 1;
}
}  // namespace gacha
