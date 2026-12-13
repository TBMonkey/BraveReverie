// EquipData.cpp -- the equipment master + the player's owned/equipped rows (see EquipData.h for the shape
// and the read path). Loaded ONCE, lazily; every shape mismatch is a reported failure, never a guess.

#include "EquipData.h"
#include "res/ResourceProvider.h"  // `res::path`: a logical path resolved through the packs

#include <cstdlib>
#include <map>
#include <set>
#include <sstream>

#include "HostData.h"  // envStr, playerState(), loadRowTable

namespace
{
// The master's column order, mirrored from `tools/equip_index.py`'s COLUMNS. The `#cols` header is checked
// against this list, so a regenerated file that reorders or renames a column fails the load loudly.
constexpr const char* kMasterCols[] = {
    "itemId", "nameJp", "rarity",   "category",      "hp",           "mp",         "atk",       "def",
    "mag",    "spr",    "hitRange", "elementResist", "statusResist", "physResist", "magResist", "elementInflict"};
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

int toInt(const std::string& s)
{
    return std::atoi(s.c_str());
}
long long toLongLong(const std::string& s)
{
    return std::atoll(s.c_str());
}

struct EquipTables
{
    bool loaded = false;
    std::map<int, EquipItem> items;
    std::map<int, int> owned;  // held copies, per id (`UserEquipItemInfo`, the type-21 list)
    std::map<long long, std::map<std::string, std::string>> equipped;
    std::set<int> wornIds;  // every id worn on SOME unit -- the other half of "owned"
};

const EquipTables& tables()
{
    static const EquipTables t = [] {
        EquipTables out;

        // ---- the master: equip_index.tsv (generated, `#cols` checked) --------------------------------
        const std::string masterPath = res::envPath("PROBE_EQUIP_INDEX", "ffbe/equip_index.tsv");
        const std::string text       = ax::FileUtils::getInstance()->getStringFromFile(masterPath);
        if (text.empty())
        {
            printf("EQUIPDATA: cannot read %s -- no equipment master; the stat fold is OFF\n", masterPath.c_str());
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
                    // The appended columns (twoHand, twoHandPair, learnAbility, extraStatus) are optional: accept the bare 16-name
                    // header through the 20-name one; the first 16 must match and each extra must be the right name.
                    bool ok = f.size() >= kMasterColsCount + 1;
                    for (std::size_t i = 1; ok && i <= kMasterColsCount; ++i)
                        ok = f[i] == kMasterCols[i - 1];
                    if (ok && f.size() > kMasterColsCount + 1)
                        ok = f[kMasterColsCount + 1] == "twoHand";
                    if (ok && f.size() > kMasterColsCount + 2)
                        ok = f[kMasterColsCount + 2] == "twoHandPair";
                    if (ok && f.size() > kMasterColsCount + 3)
                        ok = f[kMasterColsCount + 3] == "learnAbility";
                    if (ok && f.size() > kMasterColsCount + 4)
                        ok = f[kMasterColsCount + 4] == "extraStatus";
                    if (!ok)
                    {
                        printf(
                            "EQUIPDATA: %s: the #cols header does not match this build's columns -- "
                            "regenerate with tools/equip_index.py\n",
                            masterPath.c_str());
                        return out;
                    }
                    headerChecked = true;
                }
                continue;
            }
            splitTabs(line, f);
            if (f.size() < kMasterColsCount)
            {
                printf(
                    "EQUIPDATA: %s: a row has %zu fields, expected at least %zu -- regenerate with "
                    "tools/equip_index.py\n",
                    masterPath.c_str(), f.size(), kMasterColsCount);
                return out;
            }
            EquipItem it;
            it.id             = toInt(f[0]);
            it.nameJp         = f[1];
            it.rarity         = toInt(f[2]);
            it.category       = toInt(f[3]);
            it.hp             = toLongLong(f[4]);
            it.mp             = toLongLong(f[5]);
            it.atk            = toLongLong(f[6]);
            it.def            = toLongLong(f[7]);
            it.mag            = toLongLong(f[8]);
            it.spr            = toLongLong(f[9]);
            it.hitRange       = f[10];
            it.elementResist  = f[11];
            it.statusResist   = f[12];
            it.physResist     = toInt(f[13]);
            it.magResist      = toInt(f[14]);
            it.elementInflict = f[15];
            // The two-hand pair, present only in the later artifact vintage. Absent means
            // `twoHandKnown` stays false and the modes that need it refuse rather than read false.
            if (f.size() > 16)
            {
                it.twoHandByte  = toInt(f[16]);
                it.twoHand      = it.twoHandByte != 0;
                it.twoHandKnown = true;
            }
            if (f.size() > 17)
            {
                it.pairByte    = toInt(f[17]);
                it.twoHandPair = it.pairByte != 0;
            }
            if (f.size() > 18)
                it.learnAbility = f[18];  // the equipment share (`t42Xb3jV`)
            if (f.size() > 19)
                it.extraStatus = f[19];
            parseEquipResistArrays(it);
            out.items[it.id] = std::move(it);
        }
        if (!headerChecked)
        {
            printf("EQUIPDATA: %s has no #cols header -- regenerate with tools/equip_index.py\n", masterPath.c_str());
            return out;
        }
        printf("EQUIPDATA: equip_index %4zu item row(s) <- %s\n", out.items.size(), masterPath.c_str());

        // ---- the owned list: UserEquipItemInfo.tsv (tag MBPCGT84; itemId -> itemNum) -----------------
        const std::string ownedPath = res::file(playerState().dir, "UserEquipItemInfo.tsv");
        std::map<long long, std::map<std::string, std::string>> rows;
        const long long nOwned = loadRowTable(ownedPath, rows);
        if (nOwned == 0)
            printf(
                "EQUIPDATA: %s has no rows -- the type-21 list is empty; ownership comes from the equipped\n"
                "EQUIPDATA: half of the union rule (a roster-borne starter kit is normal, not a fault)\n",
                ownedPath.c_str());
        for (const auto& [id, row] : rows)
        {
            const auto it                   = row.find("itemNum");
            out.owned[static_cast<int>(id)] = it == row.end() ? 0 : toInt(it->second);
        }
        printf("EQUIPDATA: owned      %4lld item row(s) <- %s\n", nOwned, ownedPath.c_str());

        // ---- the equipped slots: UserUnitEquipInfo.tsv (tag TJ9eL80N; unitId -> slot1..slot6) -------
        const std::string equipPath = res::file(playerState().dir, "UserUnitEquipInfo.tsv");
        const long long nEquip      = loadRowTable(equipPath, out.equipped);
        if (nEquip == 0)
            printf("EQUIPDATA: %s has no rows -- no unit carries equipment\n", equipPath.c_str());
        printf("EQUIPDATA: equipped   %4lld unit row(s) <- %s\n", nEquip, equipPath.c_str());

        // OWNERSHIP = held OR equipped somewhere (the recovered rule). The starter kit is worn with the type-21
        // list empty, so a gate that reads that list alone would fold the account's own gear to zero.
        for (const auto& [inst, slots] : out.equipped)
            for (const auto& [slot, val] : slots)
                if (const int id = toInt(val); id > 0)
                    out.wornIds.insert(id);
        std::size_t borne = 0;
        for (int id : out.wornIds)
            borne += out.owned.count(id) ? 0 : 1;
        printf("EQUIPDATA: owned = held %zu + %zu equipped-elsewhere (roster-borne %zu) -- the union rule\n",
               out.owned.size(), out.wornIds.size(), borne);

        out.loaded = true;
        return out;
    }();
    return t;
}
}  // namespace

void parseEquipResistArrays(EquipItem& it)
{
    const auto fill8 = [](const std::string& csv, int* out) {
        std::size_t at = 0;
        for (int i = 0; i < 8; ++i)
            out[i] = 0;
        for (int i = 0; i < 8; ++i)
        {
            const std::size_t comma = csv.find(',', at);
            out[i]                  = static_cast<std::int16_t>(std::atoi(csv.substr(at, comma - at).c_str()));
            if (comma == std::string::npos)
                break;
            at = comma + 1;
        }
    };
    fill8(it.elementInflict, it.elemAtk.data());
    for (int& v : it.elemAtk)
        v = v != 0 ? 1 : 0;  // the setter's cset-ne normalization (0x1c65c50)
    fill8(it.elementResist, it.elemResistArr.data());
    fill8(it.statusResist, it.statusResistArr.data());
    it.deathResist = 0;
    if (!it.extraStatus.empty())
    {
        const std::size_t colon = it.extraStatus.find(':');
        if (std::atoi(it.extraStatus.substr(0, colon).c_str()) == 1)
            it.deathResist =
                colon == std::string::npos
                    ? 100
                    : static_cast<int>(static_cast<std::int16_t>(std::atoi(it.extraStatus.c_str() + colon + 1)));
    }
}

const EquipItem* equipItem(int itemId)
{
    const EquipTables& t = tables();
    const auto it        = t.items.find(itemId);
    return it == t.items.end() ? nullptr : &it->second;
}

int equipOwnedCount(int itemId)
{
    const EquipTables& t = tables();
    const auto it        = t.owned.find(itemId);
    return it == t.owned.end() ? 0 : it->second;
}

bool equipIsOwned(int itemId)
{
    const EquipTables& t = tables();
    if (!t.loaded)
        return false;
    const auto it = t.owned.find(itemId);
    if (it != t.owned.end() && it->second > 0)
        return true;                      // held
    return t.wornIds.count(itemId) != 0;  // equipped somewhere (the roster-borne starter kit)
}

std::vector<std::pair<int, int>> unitEquipSlotsByInstance(long long instanceId, int masterId)
{
    std::vector<std::pair<int, int>> out;
    const EquipTables& t = tables();
    const auto row       = t.equipped.find(instanceId);
    if (row == t.equipped.end())
    {
        // A tree keyed by the MASTER id predates the instance re-key. Use it (equipment is equipment) and
        // report, so the stale fixture is visible rather than silently empty.
        for (const auto& [key, slots] : t.equipped)
        {
            const auto it = slots.find("unitId");
            if (it == slots.end() || std::atoi(it->second.c_str()) != masterId)
                continue;
            printf(
                "EQUIP: UserUnitEquipInfo has no row for instance %lld; using master-keyed row %lld -- "
                "regenerate the tables (tools/project_state.py)\n",
                instanceId, key);
            return unitEquipSlotsByInstance(key, masterId);
        }
        return out;
    }
    for (int slot = 1; slot <= 6; ++slot)
    {
        const auto it = row->second.find("slot" + std::to_string(slot));
        if (it == row->second.end())
            continue;
        const int itemId = toInt(it->second);
        if (itemId > 0)
            out.emplace_back(slot, itemId);
    }
    return out;
}

// `UserEquipItemInfo::getLearnAbilityIdList` 0x1d94214, whole: master via vtable slot 3 (0x1d94244), its
// `getLearnAbility()` (`this+0x80`, `t42Xb3jV`) length-checked (0x1d9427c) and split on "," by 0x134c770.
std::vector<int> equipLearnAbilityIds(const EquipItem* item)
{
    std::vector<int> out;
    if (item == nullptr)
        return out;
    if (item->learnAbility.empty())
        return out;
    // The client appends a second source, the kind-0x18 entries of `getExLearnSkillInfoList()` (slot 9 0x1d941fc,
    // 0x1d942a0): per-INSTANCE state no host fixture carries, so absent rather than assumed empty.
    std::istringstream in(item->learnAbility);
    std::string tok;
    while (std::getline(in, tok, ','))
        out.push_back(std::atoi(tok.c_str()));
    return out;
}
