// VisionCardData.cpp -- the vision-card master loader + resist parse (see VisionCardData.h). Loaded ONCE,
// lazily; every shape mismatch is a reported failure, never a guess.

#include "VisionCardData.h"
#include "res/ResourceProvider.h"  // `res::path`: a logical path resolved through the packs
#include "unit/UnitView.h"         // same-domain umbrella chain (FileUtils), as UnitAbilities.h reaches it

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <sstream>

namespace
{
// The master's column order, mirrored from `tools/vision_card_index.py`'s COLUMNS.
constexpr const char* kMasterCols[]    = {"vcId", "nameJp", "elementResist", "statusResist", "extraStatus", "spResist"};
constexpr std::size_t kMasterColsCount = sizeof(kMasterCols) / sizeof(kMasterCols[0]);

void splitTabs(const std::string& line, std::vector<std::string>& out)
{
    out.clear();
    std::size_t start = 0;
    for (;;)
    {
        const std::size_t tab = line.find('\t', start);
        if (tab == std::string::npos)
        {
            out.push_back(line.substr(start));
            return;
        }
        out.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
}

void fill8(const std::string& csv, int* out)
{
    for (int i = 0; i < 8; ++i)
        out[i] = 0;
    std::size_t at = 0;
    for (int i = 0; i < 8; ++i)
    {
        const std::size_t comma = csv.find(',', at);
        out[i]                  = static_cast<std::int16_t>(std::atoi(csv.substr(at, comma - at).c_str()));
        if (comma == std::string::npos)
            break;
        at = comma + 1;
    }
}

struct VisionCardTables
{
    bool loaded = false;
    std::map<int, VisionCardItem> cards;
};

const VisionCardTables& tables()
{
    static const VisionCardTables t = [] {
        VisionCardTables out;
        const std::string masterPath = res::envPath("PROBE_VISION_CARD_INDEX", "ffbe/vision_card_index.tsv");
        const std::string text       = ax::FileUtils::getInstance()->getStringFromFile(masterPath);
        if (text.empty())
        {
            printf("VISIONCARDDATA: cannot read %s -- no vision-card master; the VC resist terms are OFF\n",
                   masterPath.c_str());
            return out;
        }
        std::istringstream in(text);
        std::string line;
        std::vector<std::string> f;
        bool headerChecked = false;
        while (std::getline(in, line))
        {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (line.empty())
                continue;
            if (line[0] == '#')
            {
                if (line.rfind("#cols\t", 0) == 0)
                {
                    splitTabs(line, f);
                    bool ok = f.size() >= kMasterColsCount + 1;
                    for (std::size_t i = 1; ok && i <= kMasterColsCount; ++i)
                        ok = f[i] == kMasterCols[i - 1];
                    if (!ok)
                    {
                        printf(
                            "VISIONCARDDATA: %s: the #cols header does not match this build's columns -- "
                            "regenerate with tools/vision_card_index.py\n",
                            masterPath.c_str());
                        return out;
                    }
                    headerChecked = true;
                }
                continue;
            }
            if (!headerChecked)
            {
                printf("VISIONCARDDATA: %s has no #cols header -- regenerate with tools/vision_card_index.py\n",
                       masterPath.c_str());
                return out;
            }
            splitTabs(line, f);
            if (f.size() < kMasterColsCount)
            {
                printf(
                    "VISIONCARDDATA: %s: a row has %zu fields, expected at least %zu -- regenerate with "
                    "tools/vision_card_index.py\n",
                    masterPath.c_str(), f.size(), kMasterColsCount);
                return out;
            }
            VisionCardItem card;
            card.id            = std::atoi(f[0].c_str());
            card.nameJp        = f[1];
            card.elementResist = f[2];
            card.statusResist  = f[3];
            card.extraStatus   = f[4];
            card.spResist      = f[5];
            parseVisionCardResistArrays(card);
            out.cards[card.id] = card;
        }
        printf("VISIONCARDDATA: vision_card_index %4zu card row(s) <- %s\n", out.cards.size(), masterPath.c_str());
        out.loaded = true;
        return out;
    }();
    return t;
}
}  // namespace

void parseVisionCardResistArrays(VisionCardItem& card)
{
    fill8(card.elementResist, card.elemResistArr.data());
    fill8(card.statusResist, card.statusResistArr.data());
    // `setExtraStatusValue` 0x1c71d60: the equip gate's twin -- ":"-split, flag 1 -> vec[1] or 100
    // when size < 2 (the +0x14a short; the death ladder reads it signed, 0x1bd6a10).
    card.deathResist = 0;
    if (!card.extraStatus.empty())
    {
        const std::size_t colon = card.extraStatus.find(':');
        if (std::atoi(card.extraStatus.substr(0, colon).c_str()) == 1)
            card.deathResist =
                colon == std::string::npos
                    ? 100
                    : static_cast<int>(static_cast<std::int16_t>(std::atoi(card.extraStatus.c_str() + colon + 1)));
    }
}

const VisionCardItem* visionCardItem(int vcId)
{
    const auto& cards = tables().cards;
    const auto it     = cards.find(vcId);
    return it == cards.end() ? nullptr : &it->second;
}
