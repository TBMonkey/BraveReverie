// GachaRates.cpp -- see GachaRates.h. The client never formats rates natively (WebView GACHA_RATE_URL,
// final URL not recoverable); these are the locked Option A AUTHORED tiers from the labelled fixture.

#include "gacha/GachaRates.h"

#include <cstdlib>
#include <fstream>
#include <stdexcept>

namespace gacha
{
namespace
{
int clientAtoi(const std::string& s)
{
    return static_cast<int>(std::strtol(s.c_str(), nullptr, 10));
}

// Split on tabs, preserving empty tokens ("" -> no tokens); mirrors GachaData.cpp's splitter -- the
// leaves are independent, and a shared internal header would cross the locked-file boundary.
std::vector<std::string> splitTabs(const std::string& s)
{
    std::vector<std::string> out;
    if (s.empty())
        return out;
    size_t start = 0;
    while (true)
    {
        const size_t pos = s.find('\t', start);
        if (pos == std::string::npos)
        {
            out.push_back(s.substr(start));
            break;
        }
        out.push_back(s.substr(start, pos - start));
        start = pos + 1;
    }
    return out;
}

bool provenanceFromString(const std::string& s, Provenance& out)
{
    if (s == "shipped")
    {
        out = Provenance::Shipped;
        return true;
    }
    if (s == "authored")
    {
        out = Provenance::Authored;
        return true;
    }
    if (s == "mixed")
    {
        out = Provenance::Mixed;
        return true;
    }
    return false;
}
}  // namespace

bool loadRateTiersFixture(const std::string& path, int gachaId, GachaRateTable& out, std::string& error)
{
    // Locked schema (contract section 8): gachaId rarity rate provenance; TSV, header, '#' comments.
    // Rows for other gachaIds are skipped; zero matching rows is an error (the table must exist).
    out         = GachaRateTable{};
    out.gachaId = gachaId;
    error.clear();
    std::ifstream file(path);
    if (!file)
    {
        error = "cannot open " + path;
        return false;
    }
    const std::vector<std::string> kHeader = {"gachaId", "rarity", "rate", "provenance"};
    bool headerSeen                        = false;
    bool provSeen                          = false;
    std::string line;
    int lineNo = 0;
    while (std::getline(file, line))
    {
        ++lineNo;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        const size_t first = line.find_first_not_of(" \t");
        if (first == std::string::npos || line[first] == '#')
            continue;
        const std::vector<std::string> cols = splitTabs(line);
        if (!headerSeen)
        {
            headerSeen = true;
            if (cols != kHeader)
            {
                error = "header mismatch at line " + std::to_string(lineNo);
                return false;
            }
            continue;
        }
        if (cols.size() != kHeader.size())
        {
            error = "line " + std::to_string(lineNo) + ": expected 4 columns, got " + std::to_string(cols.size());
            return false;
        }
        if (clientAtoi(cols[0]) != gachaId)
            continue;
        GachaRateTier tier;
        tier.rarity = clientAtoi(cols[1]);
        try
        {
            tier.rate = std::stod(cols[2]);
        }
        catch (const std::exception&)
        {
            error = "line " + std::to_string(lineNo) + ": bad rate '" + cols[2] + "'";
            return false;
        }
        Provenance prov = Provenance::Authored;
        if (!provenanceFromString(cols[3], prov))
        {
            error = "line " + std::to_string(lineNo) + ": bad provenance '" + cols[3] + "'";
            return false;
        }
        if (!provSeen)
        {
            provSeen       = true;
            out.provenance = prov;
        }
        else if (prov != out.provenance)
        {
            error = "line " + std::to_string(lineNo) + ": provenance disagrees with earlier rows";
            return false;
        }
        out.tiers.push_back(tier);
    }
    if (!headerSeen)
    {
        error = "no header row in " + path;
        return false;
    }
    if (out.tiers.empty())
    {
        error = "no rate rows for gachaId " + std::to_string(gachaId);
        return false;
    }
    return true;
}
}  // namespace gacha
