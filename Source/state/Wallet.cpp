// state/Wallet -- see Wallet.h. The read side of the currency matrix: one strict-JSON parse of the
// slot's save.json into plain values, and the section 1 held() table over them. No Axmol, no writes.

#include "Wallet.h"

#include <rapidjson/document.h>

#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace state
{
namespace
{
bool readFile(const std::string& path, std::string& out)
{
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f)
        return false;
    char buf[65536];
    std::size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0)
        out.append(buf, n);
    const bool ok = std::ferror(f) == 0;
    std::fclose(f);
    return ok;
}

/** A numeric JSON field as int64 (number or all-digit string); false when absent or not numeric. */
bool fieldNum64(const rapidjson::Value& obj, const char* key, long long& out)
{
    const auto it = obj.FindMember(key);
    if (it == obj.MemberEnd())
        return false;
    if (it->value.IsString())
    {
        const std::string s  = it->value.GetString();
        const char* first    = s.c_str();
        const auto [ptr, ec] = std::from_chars(first, first + s.size(), out);
        return ec == std::errc{} && ptr == first + s.size();
    }
    if (it->value.IsInt64())
    {
        out = it->value.GetInt64();
        return true;
    }
    if (it->value.IsDouble())
    {
        out = static_cast<long long>(it->value.GetDouble());
        return true;
    }
    return false;
}
}  // namespace

long long Wallet::held(int kind, int itemId) const
{
    switch (kind)
    {
    case 10:
    {
        long long n = 0;
        for (const int m : rosterMasterIds)
            if (m == itemId)
                ++n;
        return n;
    }
    case 20:
    case 22:
    case 23:
    {
        long long sum = 0;
        for (const auto& it : items)
            if (it.type == kind && it.id == itemId)
                sum += it.count;
        return sum;
    }
    case 21:
    {
        long long sum = 0;
        for (const auto& it : equipment)
            if (it.id == itemId)
                sum += it.count;
        return sum;
    }
    case 27:
    {
        long long n = 0;
        for (const int vc : visionCardIds)
            if (vc == itemId)
                ++n;
        return n;
    }
    case 30:
        // Client fidelity: the client reads UserTeamInfo+0x30's LOW 32 bits; spends use the full int64.
        return static_cast<long long>(static_cast<unsigned int>(gil));
    case 50:
        return lapisFree + lapisPaid;
    case 51:
        return friendPoint;
    default:
        return 0;  // 52 (exvius point), 60 (recipe flag) and every other kind: not modelled
    }
}

std::string resolveSlotDir()
{
    if (const char* v = std::getenv("PROBE_GACHA_SAVE"); v != nullptr && *v != '\0')
        return v;
    if (const char* v = std::getenv("PROBE_SLOT_DIR"); v != nullptr && *v != '\0')
        return v;
    return std::string();
}

bool readWallet(const std::string& slotDir, Wallet& out, std::string& error)
{
    out = Wallet{};
    error.clear();
    const std::string path = slotDir + "/save.json";
    std::string text;
    if (!readFile(path, text))
    {
        error = "cannot read " + path;
        return false;
    }
    rapidjson::Document doc;
    doc.Parse(text.c_str(), text.size());
    if (doc.HasParseError() || !doc.IsObject())
    {
        error = path + " is not a JSON object";
        return false;
    }

    if (const auto currencies = doc.FindMember("currencies");
        currencies != doc.MemberEnd() && currencies->value.IsObject())
    {
        long long v = 0;
        if (fieldNum64(currencies->value, "lapis_free", v))
            out.lapisFree = v;
        v = 0;
        if (fieldNum64(currencies->value, "lapis_paid", v))
            out.lapisPaid = v;
        v = 0;
        if (fieldNum64(currencies->value, "gil", v))
            out.gil = v;
        v = 0;
        if (fieldNum64(currencies->value, "friend_point", v))
            out.friendPoint = v;
    }

    const auto inventory = doc.FindMember("inventory");
    if (inventory != doc.MemberEnd() && inventory->value.IsObject())
    {
        if (const auto items = inventory->value.FindMember("items");
            items != inventory->value.MemberEnd() && items->value.IsArray())
        {
            for (const auto& row : items->value.GetArray())
            {
                if (!row.IsObject())
                    continue;
                long long type = 0, id = 0, count = 0;
                if (!fieldNum64(row, "item_type", type) || !fieldNum64(row, "item_id", id) ||
                    !fieldNum64(row, "count", count))
                    continue;
                out.items.push_back({static_cast<int>(type), static_cast<int>(id), count});
            }
        }
        if (const auto equip = inventory->value.FindMember("equipment");
            equip != inventory->value.MemberEnd() && equip->value.IsArray())
        {
            for (const auto& row : equip->value.GetArray())
            {
                if (!row.IsObject())
                    continue;
                long long id = 0, count = 0;
                if (!fieldNum64(row, "item_id", id) || !fieldNum64(row, "count", count))
                    continue;
                out.equipment.push_back({21, static_cast<int>(id), count});
            }
        }
    }

    if (const auto cards = doc.FindMember("vision_cards"); cards != doc.MemberEnd() && cards->value.IsArray())
        for (const auto& row : cards->value.GetArray())
        {
            if (!row.IsObject())
                continue;
            long long vc = 0;
            if (fieldNum64(row, "vc_id", vc))
                out.visionCardIds.push_back(static_cast<int>(vc));
        }

    if (const auto roster = doc.FindMember("roster"); roster != doc.MemberEnd() && roster->value.IsArray())
        for (const auto& row : roster->value.GetArray())
        {
            if (!row.IsObject())
                continue;
            long long master = 0;
            if (fieldNum64(row, "master_id", master))
                out.rosterMasterIds.push_back(static_cast<int>(master));
        }

    return true;
}
}  // namespace state
