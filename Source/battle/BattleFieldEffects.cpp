// BattleFieldEffects.cpp -- the field-effect area. Every rule cites the instruction it mirrors; the objects'
// layout and the reader's token set are in the header.

#include "BattleFieldEffects.h"
#include "res/ResourceProvider.h"  // `res::path`: a logical path resolved through the packs

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

namespace
{
std::vector<std::string> splitOn(const std::string& s, char sep)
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
            cur.push_back(c);
    }
    out.push_back(cur);
    return out;
}

std::string trimmed(const std::string& s)
{
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos)
        return std::string();
    const auto e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

/** `jsonStr`'s job, local to this reader: a flat `"token":"value"` lookup (the records are one JSON object per
 *  line, and the token keys never nest). */
std::string jsonTok(const std::string& line, const std::string& key, bool* have)
{
    if (have)
        *have = false;
    const std::string pat = "\"" + key + "\"";
    const std::size_t k   = line.find(pat);
    if (k == std::string::npos)
        return std::string();
    std::size_t c = line.find(':', k + pat.size());
    if (c == std::string::npos)
        return std::string();
    ++c;
    while (c < line.size() && (line[c] == ' ' || line[c] == '\t'))
        ++c;
    if (c >= line.size())
        return std::string();
    std::string out;
    if (line[c] == '"')
    {
        ++c;
        while (c < line.size() && line[c] != '"')
        {
            if (line[c] == '\\' && c + 1 < line.size())
                ++c;
            out.push_back(line[c]);
            ++c;
        }
    }
    else
    {
        while (c < line.size() && line[c] != ',' && line[c] != '}')
            out.push_back(line[c++]);
        out = trimmed(out);
    }
    if (have)
        *have = true;
    return out;
}
}  // namespace

int BattleFieldEffectParam::param(int elem, int side) const
{
    if (elem < 0 || static_cast<std::size_t>(elem) >= slots.size())
        return 0;  // 0x1ad9b30-0x1ad9b34 -> 0x1ad9ba8
    const std::vector<std::string> list = splitOn(slots[static_cast<std::size_t>(elem)], '&');
    if (list.size() < 2)
        return std::atoi(slots[static_cast<std::size_t>(elem)].c_str());  // a bare value applies to BOTH sides
    if (side < 0 || static_cast<std::size_t>(side) >= list.size())
        return std::atoi(list.back().c_str());
    return std::atoi(list[static_cast<std::size_t>(side)].c_str());
}

float BattleFieldEffectArea::elemDmgUpPer(int slot, int side, bool magic) const
{
    const int want = magic ? 11 : 10;  // `getList(11)` / `getList(10)` -- the element attribute entries
    float sum      = 0.0f;
    for (const BattleFieldEffectParam& p : params)
        if (p.procId == want)
            sum += static_cast<float>(p.param(slot, side));
    return sum;
}

int BattleFieldEffectArea::dmgUpPer(int side, bool magic) const
{
    // 0x1ad8020 / 0x1adb80b0: `getParam(0, side)` over EVERY param -- no proc filter -- accumulated as float and
    // truncated to int per AREA. (`magic` selects the caller's list getter, not a filter here.)
    (void)magic;
    float sum = 0.0f;
    for (const BattleFieldEffectParam& p : params)
        sum += static_cast<float>(p.param(0, side));
    return static_cast<int>(sum);
}

BattleFieldEffectList& BattleFieldEffectList::shared()
{
    static BattleFieldEffectList one;
    return one;
}

BattleFieldEffectArea* BattleFieldEffectList::add(const BattleFieldEffectArea& area)
{
    if (area.params.empty())
        return nullptr;                 // the writer's own guard (an empty proc list creates nothing)
    removeByFieldType(area.fieldType);  // `checkDuplicationFieldEffect` -> `removeEffectFieldType`
    _areas.push_back(area);
    return &_areas.back();
}

int BattleFieldEffectList::decTurn(int nowTurn)
{
    int removed = 0;
    for (BattleFieldEffectArea& a : _areas)
    {
        if (a.fieldType == 0)
            continue;  // a script-created area never ages (0x1ada7e0)
        if ((a.fieldType == 2 && nowTurn == 1) || (a.fieldType == 1 && nowTurn == 2))
            continue;  // the type/side filter, read verbatim
        if (a.restTurn > 0)
            --a.restTurn;  // saturating: `subs` then `b.lt` skips the store
    }
    const std::size_t before = _areas.size();
    _areas.erase(std::remove_if(_areas.begin(), _areas.end(),
                                [](const BattleFieldEffectArea& a) {
        return a.fieldType != 0 && a.restTurn == 0;  // 0x1ada7b0 `cbz` -> removed
    }),
                 _areas.end());
    removed = static_cast<int>(before - _areas.size());
    return removed;
}

int BattleFieldEffectList::removeByFieldType(int fieldType)
{
    const std::size_t before = _areas.size();
    _areas.erase(std::remove_if(_areas.begin(), _areas.end(),
                                [fieldType](const BattleFieldEffectArea& a) { return a.fieldType == fieldType; }),
                 _areas.end());
    return static_cast<int>(before - _areas.size());
}

int BattleFieldEffectArea::elemResist(int elem, int side) const
{
    // `getElemResist` 0x1ad7d28: proc-2 entries, `getParam(elem-1, side)` float-summed, truncated here.
    float total = 0.0f;
    for (const BattleFieldEffectParam& p : params)
        if (p.procId == 2)
            total += static_cast<float>(p.param(elem - 1, side));
    return static_cast<int>(total);
}

int BattleFieldEffectList::elemResist(int elem, bool isPlayer) const
{
    // `BattleFieldEffectAreaList::getElemResist` 0x1adaf04: include iff type 0, or player+type 1, or
    // non-player+type 2; `side = !isPlayer`; per-area truncation, NO clamp.
    const int side = isPlayer ? 0 : 1;
    int total      = 0;
    for (const BattleFieldEffectArea& a : _areas)
    {
        const bool include = a.fieldType == 0 || (isPlayer && a.fieldType == 1) || (!isPlayer && a.fieldType == 2);
        if (include)
            total += a.elemResist(elem, side);
    }
    return total;
}

float BattleFieldEffectList::elemDmgUpPer(int slot, bool isPlayer, bool magic) const
{
    const int side = isPlayer ? 0 : 1;  // `side = !unit->isPlayerUnit()`
    float sum      = 0.0f;
    for (const BattleFieldEffectArea& a : _areas)
    {
        const bool include = a.fieldType == 0 || (isPlayer && a.fieldType == 1) || (!isPlayer && a.fieldType == 2);
        if (!include)
            continue;
        sum += a.elemDmgUpPer(slot, side, magic);
    }
    return std::min(sum, 10000.0f);  // 0x1adb6e0-0x1adb6fc
}

int BattleFieldEffectList::dmgUpPer(bool isPlayer, bool magic) const
{
    const int side = isPlayer ? 0 : 1;
    int sum        = 0;
    for (const BattleFieldEffectArea& a : _areas)
    {
        const bool include = a.fieldType == 0 || (isPlayer && a.fieldType == 1) || (!isPlayer && a.fieldType == 2);
        if (!include)
            continue;
        sum += a.dmgUpPer(side, magic);
    }
    return std::min(sum, 9999);  // 0x1adb414-0x1adb424 -- a DIFFERENT clamp from the element family's
}

int BattleFieldEffectList::lbDmgUpPer(bool isPlayer) const
{
    const int side = isPlayer ? 0 : 1;
    int sum        = 0;
    for (const BattleFieldEffectArea& a : _areas)
    {
        const bool include = a.fieldType == 0 || (isPlayer && a.fieldType == 1) || (!isPlayer && a.fieldType == 2);
        if (!include)
            continue;
        sum += a.dmgUpPer(side, /*magic=*/false);  // the area-level LB getter is `getParam(0, side)` over all params
    }
    return std::min(sum, 9999);
}

bool loadFieldEffectRow(int fieldId, int fieldType, BattleFieldEffectArea* out, std::string* why)
{
    if (out == nullptr)
        return false;
    const char* dir           = std::getenv("PROBE_MST_DIR");
    const std::string logical = std::string(dir != nullptr ? dir : "mst_decoded") + "/F_FIELD_EFFECT_MST.ndjson";
    const std::string path    = res::path(logical);
    const std::string text    = ax::FileUtils::getInstance()->getStringFromFile(path);
    if (text.empty())
    {
        if (why)
            *why = "cannot read " + path + (path == logical ? " (logical path unresolved: no pack carries it)" : "");
        return false;
    }
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line))
    {
        if (line.find("\"Kj4V1iGe\"") == std::string::npos)
            continue;
        bool have            = false;
        const std::string id = jsonTok(line, "Kj4V1iGe", &have);
        if (!have || std::atoi(id.c_str()) != fieldId)
            continue;
        const std::string procsStr            = jsonTok(line, "2kq0BpnD", nullptr);
        const std::string paramsStr           = jsonTok(line, "Ha9G5sCS", nullptr);
        const std::string restStr             = jsonTok(line, "k6Y8ysMA", nullptr);
        const std::string dispStr             = jsonTok(line, "HrM87jye", nullptr);
        const std::vector<std::string> procs  = splitOn(procsStr, '@');
        const std::vector<std::string> params = splitOn(paramsStr, '@');
        BattleFieldEffectArea a;
        a.mstId     = fieldId;
        a.fieldType = fieldType;  // the CALLER's, never the row's
        a.restTurn  = std::atoi(restStr.c_str());
        a.dispelFlg = std::atoi(dispStr.c_str()) != 0;
        for (std::size_t i = 0; i < procs.size(); ++i)
        {
            const std::string p = trimmed(procs[i]);
            if (p.empty())
                continue;
            BattleFieldEffectParam e;
            e.procId = std::atoi(p.c_str());
            if (i < params.size())
                e.slots = splitOn(params[i], ',');
            a.params.push_back(e);
        }
        *out = a;
        return true;
    }
    if (why)
        *why = "F_FIELD_EFFECT_MST has no row with fieldID " + std::to_string(fieldId);
    return false;
}
