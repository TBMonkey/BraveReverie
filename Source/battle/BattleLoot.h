// BattleLoot -- where the drops come from, and where they do NOT.
//
// The client NEVER rolls: `getMissionDropItemInfo` 0x19f7c28 parses the 4th field (the rate) with `StrToInt` at
// 0x19f7ce0 and the next `ldp` overwrites it -- DISCARDED (APK; DEPARTURES U-10). We have no server, so this
// module plays that role at the unit's death; downstream reads the settled list, never rates.
// Grammar `category:id:count:rate`; a 3-field entry is REFUSED, not defaulted (APK's SW-23).
#pragma once

#include <string>
#include <vector>

namespace battleloot
{
/** One settled drop -- the client's fields, minus the rate it throws away. */
struct Drop
{
    int category = 0;      // field 0
    int itemId   = 0;      // field 1
    int count    = 0;      // field 2 (`+0x68`)
    bool unique  = false;  // field 4, guarded by `cmp x9,#5` -- only when 5 fields
    int rate     = -1;     // field 3 -- SERVER-SIDE ONLY: this stage rolls on it; the client discards it (0x19f7ce4)
};

struct Pool
{
    std::vector<Drop> rows;
    int defaultRate = 0;  // the AUTHORED pool default; a row's own 4th field wins when present
};

/** The three pools the client keeps apart (`MissionDropInfo` +0x38 / +0x50 / +0x68). */
struct Candidates
{
    Pool common, rare, unique;
};

/** Parse one pool string. The rate is read and DISCARDED, as the client does. False = refused (named in `why`). */
bool parsePool(const std::string& csv, Pool& out, std::string& why);

/** A part's candidates from the authored fixture; empty when the part has no row (no drops). */
Candidates candidatesForPart(int partId, const std::string& path);

/** Roll the pools: each row drops when `getRandom(1,100) <= rate`, once per row. Returns the settled list. */
std::vector<Drop> roll(const Candidates& c);

/** APK's authored `{common 30, rare 8, unique 3}` -- one place, `DEPARTURES.md` U-10. */
struct RateDefaults
{
    int common = 30;
    int rare   = 8;
    int unique = 3;
};
RateDefaults rateDefaults();

/** Seed the roll stream (per battle) so a run is repeatable and two battles are not identical. */
void seed(unsigned s);

/** `20:201000800 x1, 20:201001600 x1` -- for the trace. */
std::string describe(const std::vector<Drop>& drops);
}  // namespace battleloot