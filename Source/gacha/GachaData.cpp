// GachaData.cpp -- see GachaData.h. Pure logic port, no Axmol dependency. Operation order, rounding and
// edge cases follow the cited decompiled bodies (whole-function rule); structural mappings the locked
// struct cannot express are documented at the point of loss, never silently dropped.

#include "gacha/GachaData.h"

// Whole-function artifacts (docs/decompiled/): gacha_parseCostInfo.c, gacha_setBannerInfo.c,
// gacha_parseSetBannerInfo.c, gacha_readExtra.c.
#include <algorithm>
#include <cstdlib>
#include <fstream>
// Whole-function artifacts (docs/decompiled/): gacha_isPayType.c, gacha_isFreeType.c,
// gacha_isExchangeType.c, gacha_isLimitedType.c, gacha_isFriendGacha.c.

namespace gacha
{
namespace
{
// The client's StrToInt/atoi (the func_0x01469e60 sites): strtol base 10, partial parse, 0 on no digits.
int clientAtoi(const std::string& s)
{
    return static_cast<int>(std::strtol(s.c_str(), nullptr, 10));
}

// Split preserving empty tokens ("a,,b" -> a, "", b); "" -> no tokens, matching the client's
// length-guarded split sites (setBannerInfo guard; readParam skips empty tokens).
std::vector<std::string> splitTokens(const std::string& s, char delim)
{
    std::vector<std::string> out;
    if (s.empty())
        return out;
    size_t start = 0;
    while (true)
    {
        const size_t pos = s.find(delim, start);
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

bool GachaMstMirror::isPayType() const
{
    // 0x1cea47c transcribed: false for {0,6,8} (mask 0x141 over type<9) and 900, then {50,7}; true else.
    const int t = gachaType;
    if ((t < 9 && ((1u << (t & 0x1f)) & 0x141u) != 0) || t == 900)
        return false;
    return t != 0x32 && t != 7;
}

bool GachaMstMirror::isFreeType() const
{
    // 0x1cea4c4: true for {0,6,900}. DF-S01.
    return gachaType == 0 || gachaType == 6 || gachaType == 900;
}

bool GachaMstMirror::isExchangeType() const
{
    // 0x1cea4e8: true for {6,8}. DF-S01. Type 6 is in BOTH the free and the exchange set (overlap).
    return gachaType == 8 || gachaType == 6;
}

bool GachaMstMirror::isLimitedType() const
{
    // 0x1cea504: true for {50,7}. DF-S01.
    return gachaType == 0x32 || gachaType == 7;
}

void parseCostInfo(const std::string& raw, GachaCostFields& out)
{
    // 0x1cec090: ',' split; STARTS-WITH "9999" (0x1cec214 cmp x0,x22 -- hit at element start, not
    // anywhere) picks the 9999 branch, else parseIntList(':'); one entry vector per comma element.
    out = GachaCostFields{};
    for (const std::string& elem : splitTokens(raw, ','))
    {
        if (elem.size() >= 4 && elem.compare(0, 4, "9999") == 0)
        {
            out.prefixed9999                 = true;
            const std::vector<std::string> f = splitTokens(elem, ':');
            // EXACTLY 5 fields (0x78 B, 0x1cec3a4): [f0, 0, f2, f3, f4] placeholder at index 1;
            // != 5: the client's map insert sits inside this path -- nothing lands. field1 -> +0x130.
            if (f.size() == 5)
            {
                out.entries.push_back({clientAtoi(f[0]), 0, clientAtoi(f[2]), clientAtoi(f[3]), clientAtoi(f[4])});
                out.field1 = f[1];  // the +0x148 float copy of f2 has no field in the locked struct
            }
        }
        else
        {
            std::vector<int> entry;
            for (const std::string& tok : splitTokens(elem, ':'))
                entry.push_back(clientAtoi(tok));
            out.entries.push_back(std::move(entry));
        }
    }
}

bool isFriendGacha(const GachaCostFields& cost)
{
    // 0x1cecb24 (GachaDetailMst): walk the cost map by comma index (size guard `0 < *(this+0x38)`);
    // each entry vector's FIRST int == 0x33 (51) -> true; empty map -> false.
    for (const std::vector<int>& entry : cost.entries)
    {
        if (!entry.empty() && entry[0] == 0x33)
            return true;
    }
    return false;
}

void parseScheduleBannerInfo(const std::string& raw, GachaScheduleFields& out)
{
    // 0x1cf1560: length guard; ',' then ':' split; 1 field -> single (+0x60), 2-field pairs sorted
    // ascending (key,value; DF-U6 inferred) -> entries (+0x78); >=3 ignored. window* are fixture columns.
    out.single.clear();
    out.entries.clear();
    if (raw.empty())
        return;
    std::vector<GachaScheduleEntry> pairs;
    for (const std::string& tok : splitTokens(raw, ','))
    {
        const std::vector<std::string> f = splitTokens(tok, ':');
        if (f.size() == 1)
            out.single = f[0];
        else if (f.size() == 2)
            pairs.push_back({clientAtoi(f[0]), f[1]});
    }
    std::sort(pairs.begin(), pairs.end(), [](const GachaScheduleEntry& a, const GachaScheduleEntry& b) {
        return a.key != b.key ? a.key < b.key : a.value < b.value;
    });
    out.entries = std::move(pairs);
}

void parseDetailBannerInfo(const std::string& listA, const std::string& listB, std::vector<GachaBannerInfo>& out)
{
    // 0x21433cc: path A (+0xc0) appends (atoi(f0), f1), list order, +0x20 zeroed. Path B (+0xd8):
    // linear key walk, FIRST match -> +0x20 = atoi(f1); no match -> nothing (no append, no write).
    if (!listA.empty())
    {
        for (const std::string& elem : splitTokens(listA, ','))
        {
            const std::vector<std::string> f = splitTokens(elem, ':');
            if (f.size() == 2)
                out.push_back({clientAtoi(f[0]), f[1]});
        }
    }
    if (!listB.empty())
    {
        for (const std::string& elem : splitTokens(listB, ','))
        {
            const std::vector<std::string> f = splitTokens(elem, ':');
            if (f.size() != 2)
                continue;
            const int idx = clientAtoi(f[0]);
            for (auto& info : out)
            {
                if (info.index == idx)
                {
                    info.overlay = clientAtoi(f[1]);
                    break;
                }
            }
        }
    }
}

bool parseDetailExtraRow(const std::string& idToken,
                         const std::string& detailToken,
                         const std::string& newFlagsRaw,
                         const std::string& upgradeFlagsRaw,
                         GachaDetailExtraRow& out,
                         std::string& error)
{
    // 0x196b664: ids atoi; flags ','-split, EMPTY tokens skipped, stored StrToInt(t)-1 ("0" -> -1 faithful).
    // The client never errors: the error channel is a HOST authoring guard (empty id/detail token), by design.
    out = GachaDetailExtraRow{};
    error.clear();
    if (idToken.empty() || detailToken.empty())
    {
        error = "empty id/detail token";
        return false;
    }
    out.gachaId  = clientAtoi(idToken);
    out.detailId = clientAtoi(detailToken);
    for (const std::string& tok : splitTokens(newFlagsRaw, ','))
    {
        if (!tok.empty())
            out.newFlagSet.insert(clientAtoi(tok) - 1);
    }
    for (const std::string& tok : splitTokens(upgradeFlagsRaw, ','))
    {
        if (!tok.empty())
            out.upgradeFlagSet.insert(clientAtoi(tok) - 1);
    }
    return true;
}

bool loadGachaFixture(const std::string& path, GachaBannerList& out, std::string& error)
{
    // Locked schema (contract section 8): 17 tab-separated columns, header, '#' comments. costInfo is
    // parsed into row.cost (DF-U2 positional only); note has no locked row field.
    out = GachaBannerList{};
    error.clear();
    std::ifstream file(path);
    if (!file)
    {
        error = "cannot open " + path;
        return false;
    }
    const std::vector<std::string> kHeader = {
        "gachaId",    "detailId",    "dispOrder", "type",           "gachaLayout",
        "costInfo",   "bannerInfo",  "titleKey",  "explainLongKey", "explainShortKey",
        "buttonBase", "windowStart", "windowEnd", "overlayVariant", "rateGate50",
        "provenance", "note"};
    bool headerSeen = false;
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
        const std::vector<std::string> cols = splitTokens(line, '\t');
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
            error = "line " + std::to_string(lineNo) + ": expected " + std::to_string(kHeader.size()) +
                    " columns, got " + std::to_string(cols.size());
            return false;
        }
        GachaBannerRow row;
        row.gachaId     = clientAtoi(cols[0]);
        row.detailId    = clientAtoi(cols[1]);
        row.dispOrder   = clientAtoi(cols[2]);
        row.type        = clientAtoi(cols[3]);
        row.gachaLayout = clientAtoi(cols[4]);
        parseCostInfo(cols[5], row.cost);
        const std::vector<std::string> parts = splitTokens(cols[6], ',');
        if (!parts.empty())
            row.listArt = parts[0];
        if (parts.size() >= 2)
        {
            const std::vector<std::string> d = splitTokens(parts[1], ':');
            row.detailArt                    = (d.size() == 2) ? d[1] : parts[1];
        }
        row.titleKey        = cols[7];
        row.explainLongKey  = cols[8];
        row.explainShortKey = cols[9];
        row.buttonBase      = cols[10];
        row.windowStart     = cols[11];
        row.windowEnd       = cols[12];
        row.overlayVariant  = clientAtoi(cols[13]);
        row.rateGate50      = clientAtoi(cols[14]) != 0;
        if (!provenanceFromString(cols[15], row.provenance))
        {
            error = "line " + std::to_string(lineNo) + ": bad provenance '" + cols[15] + "'";
            return false;
        }
        out.rows.push_back(row);
    }
    if (!headerSeen)
    {
        error = "no header row in " + path;
        return false;
    }
    return true;
}
}  // namespace gacha
