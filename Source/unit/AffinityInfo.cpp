#include "unit/AffinityInfo.h"

#include <charconv>
#include <string>
#include <vector>

// Offsets proved by the getters: getItemType 0x1cfb0f8 (+8), getItemId (+0xc), getItemNum (+0x10),
// getNeedPoint (+0x14), getMixPoint (+0x18), getIsSuperTrust (+0x1c). The parser stores v0,v1,v2,v3,v6 only.

namespace
{
// The client's `splitInt` is strict; a field that is not a whole number yields 0 rather than a partial value.
int parseIntField(const std::string& s)
{
    int value         = 0;
    const char* begin = s.data();
    const char* end   = begin + s.size();
    const auto result = std::from_chars(begin, end, value);
    return result.ec == std::errc{} && result.ptr == end ? value : 0;
}

std::vector<std::string> splitStr(const std::string& value, char sep)
{
    std::vector<std::string> out;
    std::string current;
    for (char c : value)
    {
        if (c == sep)
        {
            out.push_back(current);
            current.clear();
        }
        else
        {
            current.push_back(c);
        }
    }
    out.push_back(current);
    return out;
}
}  // namespace

UnitAffinityInfo parseAffinityInfo(const std::string& value)
{
    UnitAffinityInfo info;  // ctor-zeroed fields stay 0 here (mixPoint is unwritten there below 7; unread)
    if (value.empty())
        return info;
    const std::vector<std::string> fields = splitStr(value, ':');
    // The ctor stores each given field (0x1cfae88): v0..v3 independently, v6 only at seven-plus.
    if (fields.size() > 0)
        info.itemType = parseIntField(fields[0]);
    if (fields.size() > 1)
        info.itemId = parseIntField(fields[1]);
    if (fields.size() > 2)
        info.itemNum = parseIntField(fields[2]);
    if (fields.size() > 3)
        info.needPoint = parseIntField(fields[3]);
    if (fields.size() > 6)
        info.mixPoint = parseIntField(fields[6]);
    return info;
}

bool isValidAffinityInfo(const UnitAffinityInfo& info)
{
    if (info.itemType == 0x47)
        return true;
    if (info.itemType >= 1 && info.itemId >= 1 && info.itemNum > 0)
        return true;
    return info.itemType == 0x46;  // the tail at 0x1cfb00c: `cmp w8,#0x46; cset w0,eq`
}
