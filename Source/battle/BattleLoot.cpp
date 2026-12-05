// BattleLoot.cpp -- the roll stage described in the header. Every rule here names its source.

#include "BattleLoot.h"
#include "core/Log.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

#include "HostData.h"       // hostDir() -- the fixture lives beside the binary's Content
#include "BattleContent.h"  // xorshift32 -- the ONE battle RNG (the client's `getRandom` family)

namespace battleloot
{
namespace
{
// The client's own splitter for this grammar is `parseList`-style on ',' and ':' (see `9BetM2Ds`); the 4-field
// rule is APK's, and a short entry is a REFUSED row rather than a zero rate.
bool splitInts(const std::string& entry, std::vector<int>& out)
{
    out.clear();
    std::size_t start = 0;
    while (start <= entry.size())
    {
        const std::size_t colon = entry.find(':', start);
        const std::string tok   = entry.substr(start, colon == std::string::npos ? std::string::npos : colon - start);
        if (tok.empty())
            return false;
        char* end    = nullptr;
        const long v = std::strtol(tok.c_str(), &end, 10);
        if (end == tok.c_str() || *end != '\0')
            return false;
        out.push_back(static_cast<int>(v));
        if (colon == std::string::npos)
            break;
        start = colon + 1;
    }
    return true;
}

// A LOCAL stream, NOT shared with the damage/AI users (they keep their own). Seeded per battle by
// `battleloot::seed()`; identical runs therefore roll identically, which is what makes an A/B repeatable.
unsigned s_rngState = 0x9e3779b9u;

int rollOne(int rate)
{
    // The client's inclusive roll: `getRandom(1, 100) <= chance` (`CommonUtils::getRandom`, 0x1f44618 family).
    const int draw = 1 + static_cast<int>(xorshift32(s_rngState) % 100u);
    return draw <= rate ? 1 : 0;
}
}  // namespace

bool parsePool(const std::string& csv, Pool& out, std::string& why)
{
    out.rows.clear();
    if (csv.empty())
        return true;
    std::size_t start = 0;
    while (start <= csv.size())
    {
        const std::size_t comma = csv.find(',', start);
        const std::string entry = csv.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
        if (!entry.empty())
        {
            std::vector<int> f;
            if (!splitInts(entry, f))
            {
                why = "non-numeric field in '" + entry + "'";
                return false;
            }
            if (f.size() < 4)
            {
                why = "entry '" + entry + "' has " + std::to_string(f.size()) +
                      " field(s); the grammar needs 4 (cat:id:count:rate) -- APK SW-23, an unguarded over-read";
                return false;
            }
            Drop d;
            d.category = f[0];
            d.itemId   = f[1];
            d.count    = f[2];
            d.unique   = f.size() >= 5 && f[4] != 0;  // the client's `cmp x9,#5` guard
            // f[3] is the rate. It is KEPT here because this stage plays the server, which is where the client's
            // 4th field is meaningful; the RENDER path must discard it, as 0x19f7ce0/0x19f7ce4 does.
            d.rate  = f[3];
            d.count = d.count > 0 ? d.count : 1;
            out.rows.push_back(d);
        }
        if (comma == std::string::npos)
            break;
        start = comma + 1;
    }
    return true;
}

Candidates candidatesForPart(int partId, const std::string& path)
{
    Candidates c;
    const RateDefaults d = rateDefaults();
    c.common.defaultRate = d.common;
    c.rare.defaultRate   = d.rare;
    c.unique.defaultRate = d.unique;

    // `hostDir()` ends in `.../host`, so the argument names a file INSIDE it -- a leading "host/" doubled it and a
    // missing separator concatenated it; both read zero rows, which is indistinguishable from "no drops".
    std::string rel = path;
    if (rel.rfind("host/", 0) == 0)
        rel = rel.substr(5);
    const std::string full = !rel.empty() && rel.rfind("/", 0) == 0 ? rel : hostDir() + "/" + rel;
    std::ifstream in(full);
    if (!in)
    {
        logx::emit(
            logx::Cat::Content, logx::Level::Error, "content.missing",
            logx::fmt(
                "LOOT: candidates file '%s' NOT FOUND -- no drops for any part (this is an error, not \"no drops\")",
                full.c_str()),
            {{"logical", full}, {"kind", "file"}});
        return c;
    }
    std::string line;
    while (std::getline(in, line))
    {
        if (line.empty() || line[0] == '#')
            continue;
        std::istringstream ss(line);
        std::string key, common, rare, unique;
        if (!std::getline(ss, key, '\t'))
            continue;
        std::getline(ss, common, '\t');
        std::getline(ss, rare, '\t');
        std::getline(ss, unique);
        if (std::atoi(key.c_str()) != partId)
            continue;
        std::string why;
        if (!parsePool(common, c.common, why) || !parsePool(rare, c.rare, why) || !parsePool(unique, c.unique, why))
            printf("LOOT: part %d pool REFUSED -- %s\n", partId, why.c_str());
        break;
    }
    return c;
}

std::vector<Drop> roll(const Candidates& c)
{
    std::vector<Drop> out;
    const auto take = [&out](const Pool& p) {
        for (const Drop& d : p.rows)
            if (rollOne(d.rate >= 0 ? d.rate : p.defaultRate) != 0)  // the row's own rate wins
                out.push_back(d);
    };
    take(c.common);
    take(c.rare);
    take(c.unique);
    return out;
}

void seed(unsigned s)
{
    s_rngState = s != 0u ? s : 0x9e3779b9u;
}

RateDefaults rateDefaults()
{
    // ONE home for the authored numbers (APK's server set). Balancing changes land here and in APK together.
    return RateDefaults{};
}

std::string describe(const std::vector<Drop>& drops)
{
    std::string s;
    for (const Drop& d : drops)
    {
        if (!s.empty())
            s += ", ";
        s += std::to_string(d.category) + ":" + std::to_string(d.itemId) + " x" + std::to_string(d.count);
        if (d.unique)
            s += " (unique)";
    }
    return s.empty() ? std::string("none") : s;
}
}  // namespace battleloot
