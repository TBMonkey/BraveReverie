#include "results/BattleResultReply.h"
#include "core/Log.h"

#include <cstdio>
#include <cstdlib>
#include <sstream>

#include "res/ResourceProvider.h"

#include <axmol/axmol.h>

using namespace ax;
#include <vector>

namespace result
{
namespace
{
/** `"key": "value"` in one flat object -- whitespace-tolerant, because the envelope is pretty-printed. */
bool field(const std::string& obj, const std::string& key, std::string& out)
{
    const std::string pat           = "\"" + key + "\"";
    const std::string::size_type at = obj.find(pat);
    if (at == std::string::npos)
        return false;
    std::string::size_type i = at + pat.size();
    while (i < obj.size() && (obj[i] == ' ' || obj[i] == '\t' || obj[i] == '\n' || obj[i] == '\r'))
        ++i;
    if (i >= obj.size() || obj[i] != ':')
        return false;
    ++i;
    while (i < obj.size() && (obj[i] == ' ' || obj[i] == '\t' || obj[i] == '\n' || obj[i] == '\r'))
        ++i;
    if (i >= obj.size() || obj[i] != '"')
        return false;
    const std::string::size_type begin = ++i;
    const std::string::size_type end   = obj.find('"', begin);
    if (end == std::string::npos)
        return false;
    out = obj.substr(begin, end - begin);
    return true;
}

/** The object that follows `"09HRWXDf":` -- brace-counted, because a value may contain `:` and `,` but never `{}`. */
bool tokenObject(const std::string& body, std::string& out)
{
    const std::string::size_type at = body.find("\"09HRWXDf\"");
    if (at == std::string::npos)
        return false;
    const std::string::size_type open = body.find('{', at);
    if (open == std::string::npos)
        return false;
    int depth = 0;
    for (std::string::size_type i = open; i < body.size(); ++i)
    {
        if (body[i] == '{')
            ++depth;
        else if (body[i] == '}' && --depth == 0)
        {
            out = body.substr(open, i - open + 1);
            return true;
        }
    }
    return false;
}

std::vector<std::string> split(const std::string& s, char sep)
{
    std::vector<std::string> out;
    std::string cur;
    for (char c : s)
    {
        if (c == sep)
        {
            out.push_back(cur);
            cur.clear();
        }
        else
        {
            cur.push_back(c);
        }
    }
    out.push_back(cur);
    return out;
}

/** `cat:id:count[,cat:id:count...]` -- the reply's item grammar. `drops` picks the `+0x8` payout list (`xF9Sr1a6`, what
 *  the battle dropped) or the separate `+0xb0` reward accumulator (`Ym8F0ndw`); mixing them put a reward in the list.
 */
int itemLines(const std::string& value, Model& model, bool drops)
{
    int n = 0;
    for (const std::string& line : split(value, ','))
    {
        const std::vector<std::string> f = split(line, ':');
        if (f.size() < 3 || f[0].empty())
            continue;
        // Field 0 is the client's kind at `+0x24`; unread categories stay in `sub`, so nothing is lost.
        const int kind = std::atoi(f[0].c_str());
        const int id   = std::atoi(f[1].c_str());
        const int cnt  = std::atoi(f[2].c_str());
        if (drops)
            model.addPayout(Kind::Item, id, cnt, 0, std::string{}, false, kind);
        else
            model.addReward(kind, 0, cnt, std::string{});  // the `+0xb0` channel: kind, count, no name yet
        ++n;
    }
    return n;
}

/** One `Qic38SuC` unit: `KEY@BEFORE_AFTER`, each half 15 fields -- 9 scalars + six `a-b-c-d` stat groups = 33 ints. */
bool unitRow(const std::string& row, UnitGain& gain)
{
    const std::vector<std::string> at = split(row, '@');
    if (at.size() != 2)
        return false;
    const std::vector<std::string> sides = split(at[1], '_');
    if (sides.size() != 2)
        return false;
    const std::vector<std::string> before = split(sides[0], ':');
    const std::vector<std::string> after  = split(sides[1], ':');
    if (before.size() != 15 || after.size() != 15)
        return false;
    // Flattened as `UserUnitLvInfo::init` does: params[0..2] = fields 0-2, [3..26] = six stats x 4, [27..32] =
    // fields 9-14. `getAfterParam(0x1e)` = index 30 = FIELD 12 = the EXP CREDITED (the before half carries 0).
    gain.instanceId   = std::atoll(at[0].c_str());
    gain.unitId       = 0;  // resolved from the save's row when the card is drawn; the KEY is an instance
    gain.levelBefore  = std::atoi(before[0].c_str());
    gain.levelAfter   = std::atoi(after[0].c_str());
    gain.limitBefore  = std::atoi(before[10].c_str());
    gain.limitAfter   = std::atoi(after[10].c_str());
    gain.exp          = std::atoi(after[12].c_str()) - std::atoi(before[12].c_str());
    gain.limitChanged = before[10] != after[10] || before[11] != after[11];
    // Field 11 = param 28 = the LB EXP (10 = the LB level). `addLimitExp` 0x2391740 pumps this against
    // `getNeedLimitBurstExp`; the before half is the save's residual, so the gain is the delta.
    gain.limitExp = std::max(0, std::atoi(after[11].c_str()) - std::atoi(before[11].c_str()));
    // FIELD 9 = param 27 = the trust/affinity the card's bond plate reads (`getBeforeParam(0x1b)` in
    // `setupUserUnitInfo`); the gate's third term is Σ max(0, after - before), so a trust-only battle still shows.
    const int trustAfter  = std::atoi(after[9].c_str());
    const int trustBefore = std::atoi(before[9].c_str());
    gain.trust            = trustAfter > trustBefore ? trustAfter - trustBefore : 0;
    // The six stat groups ride the AFTER half's fields 3..8 as `a-b-c-d-e`; the client's totals sum the five parts.
    for (int k = 0; k < 6; ++k)
    {
        const std::vector<std::string> parts = split(after[3 + k], '-');
        int sum                              = 0;
        for (const std::string& part : parts)
            sum += std::atoi(part.c_str());
        gain.stats[k] = sum;
        gain.hasStats |= sum != 0;
    }
    return true;
}
}  // namespace

namespace
{
/** `MST_<prefix>_<id>` -> the first element of its `v` array, from one text table. The tables all share the shape, so
 *  the lookup is written once; a caller passes the file and the key prefix, never a bare path. */
std::string textNameFor(const char* file, const char* prefix, int id)
{
    const std::string path = res::path(std::string("text_decoded/") + file);
    if (path.empty())
        return {};
    std::istringstream in(FileUtils::getInstance()->getStringFromFile(path));
    const std::string want = std::string(prefix) + std::to_string(id);
    std::string line;
    while (std::getline(in, line))
    {
        if (line.find(want) == std::string::npos)
            continue;
        const std::size_t q = line.find("\"v\": [\"");
        if (q == std::string::npos)
            return {};
        const std::size_t b = q + 7;  // `"v": ["` is 7 chars
        const std::size_t e = line.find('"', b);
        return e == std::string::npos ? std::string() : line.substr(b, e - b);
    }
    return {};
}
}  // namespace

std::string itemNameFromText(int itemId)
{
    return textNameFor("F_TEXT_ITEM_NAME.ndjson", "MST_ITEM_NAME_", itemId);
}

std::string missionNameFromText(int missionId)
{
    // A LOGICAL path through the pack (`res::path`), not a bare relative one: the corpus is mounted, so a raw
    // "text_decoded/..." resolves to nothing and silently falls back to the MST's base/JP name.
    const std::string file = res::path("text_decoded/F_TEXT_MISSION.ndjson");
    if (file.empty())
        return {};
    std::istringstream in(ax::FileUtils::getInstance()->getStringFromFile(file));
    const std::string want = "MST_MISSION_NAME_" + std::to_string(missionId);
    std::string line;
    while (std::getline(in, line))
    {
        if (line.find(want) == std::string::npos)
            continue;
        const std::size_t q = line.find("\"v\": [\"");
        if (q == std::string::npos)
            return {};
        const std::size_t b = q + 7;  // `"v": ["` is 7 chars; +8 dropped the first letter
        const std::size_t e = line.find('"', b);
        return e == std::string::npos ? std::string() : line.substr(b, e - b);
    }
    return {};
}

void addChallenges(int missionId, const std::string& achievedIds, Model& model)
{
    const std::string file = res::path("host/challenge_index.tsv");
    if (file.empty() || missionId == 0)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("RESULT: challenge index unresolved ('%s', mission %d)", file.c_str(), missionId),
                   {{"logical", file}, {"kind", "layout"}, {"mission", std::to_string(missionId)}});
        return;
    }
    std::istringstream in(ax::FileUtils::getInstance()->getStringFromFile(file));
    std::string line;
    const std::string want = std::to_string(missionId);
    while (std::getline(in, line))
    {
        if (line.empty() || line[0] == '#' || line.rfind("missionId", 0) == 0)
            continue;
        std::stringstream ss(line);
        std::string mission, id, seq, name, reward;
        std::getline(ss, mission, '\t');
        std::getline(ss, id, '\t');
        std::getline(ss, seq, '\t');
        std::getline(ss, name, '\t');
        std::getline(ss, reward, '\t');
        if (mission != want)
            continue;
        Challenge c;
        c.id     = std::atoi(id.c_str());
        c.seq    = std::atoi(seq.c_str());
        c.text   = name;
        c.reward = reward;
        // `qdhWF7z9` is the achieved list; a row in it was completed THIS run (`isChallengeJustCompleted`).
        for (const std::string& got : split(achievedIds, ','))
            if (!got.empty() && got == id)
                c.achievedNow = true;
        model.addChallenge(c);
    }
    std::printf("RESULT: challenge index '%s': %zu row(s) for mission %d\n", file.c_str(), model.challenges().size(),
                missionId);
}

ReplyStats parseReply(const std::string& body, Model& model)
{
    ReplyStats stats;
    std::string tokens;
    if (!tokenObject(body, tokens))
        return stats;
    stats.hasEnvelope = true;

    std::string v;
    // `kcb0tsM6` is the per-unit exp split out of the client's own party total: a kind-99 line with sub 0, which
    // is what `getTotalUnitExp` 0x1e15c70 sums.
    if (field(tokens, "kcb0tsM6", v))
    {
        ++stats.tokens;
        if (!v.empty())
            model.addPayout(Kind::UnitExp, 0, 0, std::atoll(v.c_str()), std::string{}, false, 0);
    }
    // `wuUakq71` is the RANK exp, stored as a kind-99 line with sub 7 -- which is why that sum skips sub 7.
    if (field(tokens, "wuUakq71", v))
    {
        ++stats.tokens;
        if (!v.empty())
            model.setUserExp(std::atoll(v.c_str()));
    }
    if (field(tokens, "16LQuC5r", v))
    {
        ++stats.tokens;
        if (!v.empty())
            model.setGil(std::atoll(v.c_str()));
    }
    if (field(tokens, "Qic38SuC", v))
    {
        ++stats.tokens;
        for (const std::string& row : split(v, ','))
        {
            UnitGain gain;
            if (unitRow(row, gain))
            {
                model.addUnitGain(gain);
                ++stats.unitRows;
            }
        }
    }
    if (field(tokens, "xF9Sr1a6", v))
    {
        ++stats.tokens;
        stats.itemLines += itemLines(v, model, /*drops=*/true);
    }
    if (field(tokens, "Ym8F0ndw", v))
    {
        ++stats.tokens;
        stats.rewardLines += itemLines(v, model, /*drops=*/false);
    }
    if (field(tokens, "qdhWF7z9", v))
    {
        ++stats.tokens;
        const int before = static_cast<int>(model.challenges().size());
        addChallenges(model.missionId(), v, model);
        stats.challengeRows = static_cast<int>(model.challenges().size()) - before;
    }
    // Reported, never dropped silently: the first-clear list, the level-up lapis count (`GfQmi4h5`), and the
    // companion rows (`A90DrNfp`) are not placed yet.
    stats.hasFirstClear = field(tokens, "p1K5NecV", v) && !v.empty();
    stats.hasRankUp     = field(tokens, "GfQmi4h5", v) && !v.empty();
    model.setFromReply(true);  // the ONE flag that lets this result be persisted (BattleResultSave.h)
    return stats;
}
}  // namespace result
