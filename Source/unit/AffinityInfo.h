#pragma once

// A master unit's affinity entry, parsed from the colon-separated string the table carries
// (`9mu4boy7` / `C74EmZ1I`: `21:303002800:1:1000:10:30:50`). The ctor (0x1cfae88) splits on ':' and
// stores v0/v1/v2/v3 as given, v6 only at seven-plus fields; v4/v5 are dropped. See the .cpp.

#include <string>

struct UnitAffinityInfo
{
    int itemType      = 0;      // +0x08 <- v[0]
    int itemId        = 0;      // +0x0c <- v[1]
    int itemNum       = 0;      // +0x10 <- v[2]
    int needPoint     = 0;      // +0x14 <- v[3]: the threshold isBondsMaster compares trust against
    int mixPoint      = 0;      // +0x18 <- v[6]
    bool isSuperTrust = false;  // +0x1c: a byte, not parsed from this string
};

// Fields store as given (0x1cfae88); absent fields stay 0 here (the client leaves mixPoint unwritten
// below seven fields). Never throws.
UnitAffinityInfo parseAffinityInfo(const std::string& value);

// `UnitAffinityInfo::isValidData` 0x1cfafd0, whole: 0x47 always valid; else itemType/itemId >= 1 and
// itemNum > 0, with 0x46 valid regardless. Invalid entries are destroyed to a null slot client-side.
bool isValidAffinityInfo(const UnitAffinityInfo& info);
