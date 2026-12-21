// GachaFlow.cpp -- the wave-5 flow session's pull step (contract gacha_pull.md §2h; §3 line shapes).
// Mirrors gachaPullProbe (GachaPull.cpp) on the screen path: the same fixture loaders, the same
// build/apply order, the §3 print lines, GACHA_FLOW refusals. Content layer 2, no Axmol headers.

#include "gacha/GachaFlow.h"

#include "gacha/GachaPull.h"
#include "state/Wallet.h"

#include <cstdio>
#include <vector>

namespace gacha
{
namespace
{
// §3.1 cost extraction: 9999 form and >1 entries refuse HERE (Confirm's judgeExe refuses the same
// shapes at the tap); empty = free (0/0/0/0); one entry passes through. useCost defaults to 1.
bool extractFlowCost(const GachaBannerRow& row,
                     int& kind,
                     int& item,
                     int& amount,
                     int& entryCount,
                     std::string& refusal)
{
    const auto& cost = row.cost;
    if (cost.prefixed9999)
    {
        refusal = "9999 cost form is not supported";
        return false;
    }
    if (cost.entries.size() > 1)
    {
        refusal = "cost has " + std::to_string(cost.entries.size()) + " entries (single-entry only)";
        return false;
    }
    kind = item = amount = entryCount = 0;
    if (cost.entries.empty())
        return true;  // free
    const auto& e = cost.entries[0];
    kind          = e.empty() ? 0 : e[0];
    item          = e.size() >= 2 ? e[1] : 0;
    amount        = e.size() >= 3 ? e[2] : 1;
    entryCount    = static_cast<int>(cost.entries.size());  // floor 1: one entry here
    return true;
}
}  // namespace

bool gachaFlowPull(GachaFlow& flow)
{
    if (flow.slotDir.empty())
    {
        flow.lastError = "PROBE_GACHA_SAVE not set";
        printf("GACHA_FLOW: refused -- %s\n", flow.lastError.c_str());
        return false;
    }
    std::vector<int> owned;
    if (!state::readRosterMasterIds(flow.slotDir, owned))
    {
        flow.lastError = "cannot read the roster from " + flow.slotDir;
        printf("GACHA_FLOW: refused -- %s\n", flow.lastError.c_str());
        return false;
    }
    std::vector<GachaPoolEntry> pool;
    std::string err;
    if (!loadPoolFixture(flow.poolPath, 1, pool, err))
    {
        flow.lastError = err;
        printf("GACHA_FLOW: refused -- %s\n", err.c_str());
        return false;
    }
    std::vector<GachaEffectPatternRow> patterns;
    if (!loadEffectPatterns(flow.patternsPath, patterns, err))
    {
        flow.lastError = err;
        printf("GACHA_FLOW: refused -- %s\n", err.c_str());
        return false;
    }
    int kind = 0, item = 0, amount = 0, entryCount = 0;
    if (!flow.hasRow)
    {
        flow.lastError = "no banner row (cost source)";
        printf("GACHA_FLOW: refused -- %s\n", flow.lastError.c_str());
        return false;
    }
    std::string costRefusal;
    if (!extractFlowCost(flow.row, kind, item, amount, entryCount, costRefusal))
    {
        flow.lastError = costRefusal;
        printf("GACHA_FLOW: refused -- %s\n", flow.lastError.c_str());
        return false;
    }
    printf("GACHA_FLOW: cost kind=%d item=%d amount=%d entries=%d\n", kind, item, amount, entryCount);
    GachaPullRequest req;
    req.gachaId                         = flow.row.gachaId;
    req.detailId                        = flow.row.detailId;
    req.costKind                        = kind;
    req.costItem                        = item;
    req.costAmount                      = amount;
    req.costEntryCount                  = entryCount;
    req.draws                           = 1;
    req.seed                            = flow.seed;
    const state::GachaPullReport report = buildGachaPull(req, pool, patterns, owned, err);
    if (!err.empty())
    {
        flow.lastError = err;
        printf("GACHA_FLOW: refused -- %s\n", err.c_str());
        return false;
    }
    printf("GACHA_PULL: report gacha=%d detail=%d awards=%zu new=%zu pattern=%d seed=%s\n", report.gachaId,
           report.detailId, report.awards.size(), report.newIds.size(), report.effectPatternId, flow.seed.c_str());
    // §3.1 wallet line input: the pre-pull snapshot; a committed pull re-reads the disk after commit.
    state::Wallet walletBefore;
    std::string werr;
    state::readWallet(flow.slotDir, walletBefore, werr);
    const state::GachaPullOutcome po = state::applyGachaPull(flow.slotDir, report, flow.commit);
    const state::Outcome& o          = po.outcome;
    for (const auto& line : o.applied)
        printf("GACHA_AUTHORITY: applied %s\n", line.c_str());
    for (const auto& line : o.refusals)
        printf("GACHA_AUTHORITY: refused %s\n", line.c_str());
    printf("GACHA_AUTHORITY: %s -- %zu applied, %zu deferred, %zu refusal(s)\n", o.ok ? "OK" : "REFUSED",
           o.applied.size(), o.deferred.size(), o.refusals.size());
    if (!o.ok)
    {
        std::string reason;
        for (const auto& line : o.refusals)
        {
            if (!reason.empty())
                reason += "; ";
            reason += line;
        }
        flow.lastError = reason.empty() ? "authority refusal" : reason;
        printf("GACHA_FLOW: refused -- %s\n", flow.lastError.c_str());
        return false;
    }
    if (flow.commit)
        printf("GACHA_AUTHORITY: committed %s (backup %s)\n", o.path.c_str(), o.backupPath.c_str());
    state::Wallet walletAfter = walletBefore;
    if (flow.commit)
        state::readWallet(flow.slotDir, walletAfter, werr);
    printf("GACHA_FLOW: wallet kind=%d item=%d held=%lld\n", kind, item,
           static_cast<long long>(walletAfter.held(kind, item)));
    flow.hasReport = true;
    flow.report    = report;
    return true;
}
}  // namespace gacha
