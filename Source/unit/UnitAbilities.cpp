// UnitAbilities.cpp -- see UnitAbilities.h. Both artifacts are loaded once and cached; each loader reports
// its own failure once, because a silently empty ability list is indistinguishable from a unit that has
// learned nothing (which is a REAL state -- Rain at Lv1 -- so the absence must never be inferred from the
// emptiness of the result).

#include "UnitAbilities.h"
#include "res/ResourceProvider.h"  // `res::path`: a logical path resolved through the packs

#include <cstdio>
#include <cstdlib>
#include <map>
#include <utility>

#include "HostData.h"

namespace
{
// The acquire artifact (`scripts/ability_model.py`), one row per (source row, id): series lowRare level
// source magicId abilityId nvType nvExLv. `source` is lv|hidden; both id cells are MST comma lists.
struct LearnRow
{
    std::string series;
    int lowRare = 0;
    int level   = 0;
    int nvType  = 0;
    int nvExLv  = 0;
    bool magic  = false;
    int id      = 0;
};

std::vector<std::string> splitTabsLocal(const std::string& line)
{
    std::vector<std::string> out;
    std::size_t pos = 0;
    while (true)
    {
        const std::size_t tab = line.find('\t', pos);
        out.push_back(line.substr(pos, tab == std::string::npos ? tab : tab - pos));
        if (tab == std::string::npos)
            break;
        pos = tab + 1;
    }
    return out;
}

const std::string& readArtifact(const char* env, const std::string& dflt, bool& ok)
{
    static std::map<std::string, std::string> cache;
    static std::map<std::string, bool> cachedOk;
    // `dflt` is a LOGICAL path and is resolved only when no override is set: resolving it at the call site would
    // trace a pack lookup for a file this run got from the override.
    const std::string path = res::envPath(env, dflt);
    auto it                = cache.find(path);
    if (it == cache.end())
    {
        std::string data = ax::FileUtils::getInstance()->getStringFromFile(path);
        cachedOk[path]   = !data.empty();
        if (data.empty())
            printf("ABILITY: %s = NOT READABLE (%s)\n", env, path.c_str());
        else
        {
            // Report the row count from the artifact's own provenance header -- the header is generated with
            // the file, so it cannot drift from it, and it makes the log prove WHICH vintage was read.
            int rows = -1;
            for (std::size_t p = 0; p < data.size() && data[p] == '#';)
            {
                const std::size_t eol = data.find('\n', p);
                const std::string h   = data.substr(p, eol - p);
                const std::size_t rec = h.find("records=");
                if (rec != std::string::npos)
                {
                    rows = std::atoi(h.c_str() + rec + 8);
                    break;
                }
                if (eol == std::string::npos)
                    break;
                p = eol + 1;
            }
            printf("ABILITY: %s = %s (%d record row(s) declared)\n", env, path.c_str(), rows);
        }
        it = cache.emplace(path, std::move(data)).first;
    }
    ok = cachedOk[path];
    return it->second;
}

// series -> its acquire rows, parsed once from the artifact.
const std::map<std::string, std::vector<LearnRow>>& learnTable()
{
    static const std::map<std::string, std::vector<LearnRow>> table = [] {
        std::map<std::string, std::vector<LearnRow>> out;
        bool ok                 = false;
        const std::string& data = readArtifact("PROBE_ABILITY_LEARN", "ffbe/unit_ability_learn.tsv", ok);
        if (!ok)
            return out;
        std::size_t pos = 0;
        int skipped     = 0;
        while (pos < data.size())
        {
            std::size_t eol = data.find('\n', pos);
            if (eol == std::string::npos)
                eol = data.size();
            const std::string line = data.substr(pos, eol - pos);
            pos                    = eol + 1;
            if (line.empty() || line[0] == '#')
                continue;
            const auto f = splitTabsLocal(line);
            if (f.size() < 8 || f[3] != "lv")  // `hidden` rows: no gate read yet, deliberately dropped
            {
                ++skipped;
                continue;
            }
            LearnRow r;
            r.series  = f[0];
            r.lowRare = std::atoi(f[1].c_str());
            r.level   = std::atoi(f[2].c_str());
            // f[6] = nvType, f[7] = nvExLv. Left at 0, the `r.nvType != 0` filter looked implemented while 13,140
            // NV-only acquire lines (408 series past the gates) passed it; assert a patch landed, not the text.
            r.nvType              = std::atoi(f[6].c_str());
            r.nvExLv              = std::atoi(f[7].c_str());
            r.magic               = !f[4].empty();
            const std::string& id = r.magic ? f[4] : f[5];
            if (id.empty())
            {
                ++skipped;
                continue;
            }
            r.id = std::atoi(id.c_str());
            out[r.series].push_back(r);
        }
        if (skipped)
            printf("ABILITY: learn table skipped %d row(s) (hidden, or carrying no id)\n", skipped);
        return out;
    }();
    return table;
}

// (magic, id) -> its definition row: display name + the `isPartyAbility` byte.
struct AbilityDef
{
    std::string name;
    bool partyFlag = false;   // true = the client SKIPS it from the special vector (`0x1a5c684 tbnz`)
    int mpCost     = 0;       // `SkillMstBase+0x28`, token `8cY9hejo`; the menu row shows it (`magic_mp`)
    std::string iconFile;     // `F_ICON_MST`'s file for `SkillMstBase+0x120` (`0HUPxDf1`) -- `ability_22.png`
    int rank      = 0;        // `SkillMstBase+0x60` (`52KBR9qV`); the menu shows it for MAGIC only
    int magicType = 0;        // `MagicMst+0x1bc` (`6X0fxsdw`): 1..4 -> white/black/green/blue orb
    std::string description;  // MST_(ABILITY|MAGIC)_SHORTDESCRIPTION_<id> -- the row's own explain text
    // Field 12 = `Isb1GDe2` -> `SkillMstBase::getAttackType` (+0x144), the coefficient gate's `L1` input;
    // read so the column is USABLE, not just extracted: a column nobody reads reads as absent.
    int attackType = 0;
    // `2kq0BpnD` / `Ha9G5sCS` / `KosY4a18` -- see `abilityPassiveFields`
    std::string procTypes;
    std::string params;
    int commandType = 0;
    // `t5Q4wZ7v` -- the ability's equip requirement list (empty = none)
    std::string equipRequirement;
};
const std::map<std::pair<int, int>, AbilityDef>& defTable()
{
    static const std::map<std::pair<int, int>, AbilityDef> table = [] {
        std::map<std::pair<int, int>, AbilityDef> out;
        bool ok                 = false;
        const std::string& data = readArtifact("PROBE_ABILITY_DEFS", "ffbe/ability_def.tsv", ok);
        if (!ok)
            return out;
        std::size_t pos = 0;
        while (pos < data.size())
        {
            std::size_t eol = data.find('\n', pos);
            if (eol == std::string::npos)
                eol = data.size();
            const std::string line = data.substr(pos, eol - pos);
            pos                    = eol + 1;
            if (line.empty() || line[0] == '#')
                continue;
            // kind \t id \t nameEn \t nameJp \t partyFlag -- split ONCE per field: a name may itself hold
            // a tab, and `ability_model.py --emit-defs` bounds the split the same way for the same reason.
            const std::size_t t1 = line.find('\t');
            const std::size_t t2 = t1 == std::string::npos ? std::string::npos : line.find('\t', t1 + 1);
            const std::size_t t3 = t2 == std::string::npos ? std::string::npos : line.find('\t', t2 + 1);
            const std::size_t t4 = t3 == std::string::npos ? std::string::npos : line.find('\t', t3 + 1);
            // Eleven fields: kind id nameEn nameJp partyFlag mpCost iconId iconFile rank magicType description; the
            // last holds tabs and keeps the remainder. The walker replaced arithmetic that read past its vector.
            const auto tabField = [](const std::string& str, int idx) -> std::string {
                std::size_t p = 0;
                for (int k = 0; k < idx; ++k)
                {
                    const auto t = str.find('\t', p);
                    if (t == std::string::npos)
                        return {};
                    p = t + 1;
                }
                const auto e = str.find('\t', p);
                return str.substr(p, e == std::string::npos ? std::string::npos : e - p);
            };
            if (t3 == std::string::npos)
                continue;
            const int isMagic    = line.compare(0, t1, "magic") == 0 ? 1 : 0;
            const int id         = std::atoi(line.substr(t1 + 1, t2 - t1 - 1).c_str());
            const std::string en = line.substr(t2 + 1, t3 - t2 - 1);
            const std::string jp = line.substr(t3 + 1, t4 == std::string::npos ? t4 : t4 - t3 - 1);
            AbilityDef d;
            d.name        = en.empty() ? jp : en;
            d.partyFlag   = tabField(line, 4) == "1";
            d.mpCost      = std::atoi(tabField(line, 5).c_str());
            d.iconFile    = tabField(line, 7);
            d.rank        = std::atoi(tabField(line, 8).c_str());
            d.magicType   = std::atoi(tabField(line, 9).c_str());
            d.description = tabField(line, 10);
            d.attackType  = std::atoi(tabField(line, 11).c_str());  // (0 when the file predates it)
            // Fields 12/13/14, appended after attackType so nothing above moves
            d.procTypes        = tabField(line, 12);
            d.params           = tabField(line, 13);
            d.commandType      = std::atoi(tabField(line, 14).c_str());
            d.equipRequirement = tabField(line, 15);  // (empty when the file predates it)
            out[{isMagic, id}] = d;
        }
        return out;
    }();
    return table;
}
}  // namespace

AbilityPassiveFields abilityPassiveFields(int id)
{
    AbilityPassiveFields out;
    const auto& defs = defTable();
    const auto it    = defs.find({0, id});  // `{isMagic, id}` -- a special/ability row
    if (it == defs.end())
        return out;
    out.found            = true;
    out.commandType      = it->second.commandType;
    out.procTypes        = it->second.procTypes;
    out.params           = it->second.params;
    out.equipRequirement = it->second.equipRequirement;
    return out;
}

std::vector<LearnedAbility> unitLearnedAbilities(const UnitView& v)
{
    std::vector<LearnedAbility> out;
    if (!v.found)
        return out;

    const auto& table = learnTable();
    const auto it     = table.find(v.master.series);
    if (it == table.end())
        return out;

    const auto& defs = defTable();
    // The acquire clause (ability_data.md §1.1): rarity > getFirstGetRarity (the save's first-got form) skips a
    // below-rarity row's gate (`0x1a5e03c`, `0x1a5e050 b.ne` -> `0x1a5e06c`); save field unread, `Z06cK4Qi`-inert.
    const UnitIdentity firstGetRow = v.inst.firstGetUnitId > 0 ? lookupUnit(v.inst.firstGetUnitId) : UnitIdentity{};
    const int firstGetRarity       = firstGetRow.found ? firstGetRow.rarity : v.master.rarity;
    const bool clauseFires         = v.master.rarity > firstGetRarity;
    if (clauseFires)
        printf(
            "ABILITY: unit %d rarity %d > firstGetRarity %d - the acquire clause is ACTIVE, so rows "
            "below rarity %d skip their level gate (the pre-unlocked path; arms A3'/A4')\n",
            v.id, v.master.rarity, firstGetRarity, v.master.rarity);
    int droppedParty = 0;
    int droppedNoDef = 0;
    int heldNvEx     = 0;
    for (const LearnRow& r : it->second)
    {
        if (r.lowRare > v.master.rarity)
            continue;
        // nvType is an ATTENUATION, not an equality (`0x1cfbac8..0x1cfbad8`): a non-NV unit skips rows with
        // nvType > 0; an NV unit filters nothing HERE (NV state writes do, owed) -- same enum: `UnitMst+0x210`.
        if (v.master.nvType <= 0 && r.nvType > 0)
            continue;
        // Level gate, with the clause: `0x1a5e058`/`0x1a5e064` for rows at the current rarity, skipped for
        // rows below it when the clause fires.
        if (!(r.level <= v.inst.lv || (clauseFires && r.lowRare < v.master.rarity)))
            continue;
        const auto d = defs.find({r.magic ? 1 : 0, r.id});
        if (d == defs.end())
        {
            ++droppedNoDef;  // the client's own `0x1a5c67c cbz x0` on a missed lookup
            continue;
        }
        if (d->second.partyFlag)
        {
            ++droppedParty;  // `0x1a5c684 tbnz w0,#0` -- a TRUE isPartyAbility is SKIPPED from the vector
            continue;
        }
        LearnedAbility a;
        a.id          = r.id;
        a.mpCost      = d->second.mpCost;
        a.iconFile    = d->second.iconFile;
        a.rank        = d->second.rank;
        a.magicType   = d->second.magicType;
        a.description = d->second.description;
        a.magic       = r.magic;
        a.level       = r.level;
        a.lowRare     = r.lowRare;
        a.name        = d->second.name;
        out.push_back(a);
        // The NV-EX threshold (`f8vk4JrD` -> MST +0x40) is NOT applied -- the client's state 5 compares it
        // against `UnitInfoBase::getNvExLv` under unread guards; 937 id-cells have nvType 0 and nvExLv != 0 -- say so.
        if (r.nvExLv != 0)
            ++heldNvEx;
    }
    if (droppedNoDef || droppedParty)
        printf("ABILITY: unit %d dropped %d id(s) with no definition row, %d the client's isPartyAbility\n", v.id,
               droppedNoDef, droppedParty);
    if (heldNvEx)
        printf(
            "ABILITY: unit %d carries %d row(s) with nvExLv > 0 -- the NV-EX threshold is NOT applied "
            "(AX-97), so this list may include rows the client holds back\n",
            v.id, heldNvEx);
    return out;
}
