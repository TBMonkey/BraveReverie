// BattleResultModel -- the settled facts one mission produced, in the client's own shape.
//
// The client accumulates ONE array (`MissionResultInfoBase+0x8`) and every result screen draws a projection of
// it; the same array also fills the battle's end panel and the suspend save (flow.md §3.1). This is that array,
// its projections and its totals -- no layout name, no page order, no parsing. It is the seam that keeps a
// retired presentation a FORM rather than a data change (design/battle_results/architecture.md, invariant I3).
#pragma once

#include <string>
#include <vector>

#include "BattleLoot.h"

namespace result
{
/**
 * The id at `MissionGetItemInfo+0x24` on the lines the gates read. NOT a universal discriminator: `addRewardItem`
 * (0x1e16c68) puts its 8/9/10 selector at **+0x2c** and `getFirstClearBonusList` (0x1e15504) selects **+0x2c ==
 * 17** while dropping `+0x24 == 99`. Only the values a page or a gate branches on are named here.
 */
enum class Kind
{
    Item     = 0,   // the generic item family; a drop's category 0
    Treasure = 5,   // a drop's category 5 (the reply's treasure kind)
    Unit     = 10,  // `isGetUnit` 0x1e15694: `cmp w8,#0xa`; a drop's category 10
    UnitExp  = 99,  // `getTotalUnitExp` 0x1e15c70: `cmp #0x63`, skipping `+0x2c == 7`
};

/** One line of the accumulator. `amount` is the gil/EXP a kind carries; items leave it 0. */
struct Payout
{
    Kind kind        = Kind::Item;
    int id           = 0;
    int count        = 0;
    long long amount = 0;
    int sub          = 0;  // `MissionGetItemInfo+0x2c`; kind 99 uses 7 to mean "the second EXP bucket"
    std::string name;      // a resolved display name; empty where the client shows the id's own row
    bool isNew = false;    // `isNewUnit` -- the NEW badge, not a different kind
};

/** One party member's settled gain, the shape the unit-EXP page draws (`flow.md` §5.2). */
struct UnitGain
{
    int unitId = 0;
    // The `Qic38SuC` row's KEY is the client's USER UNIT id (`og2GHy49`, an instance), not a master id -- 13 digits, so
    // `atoi` overflowed it. The master is resolved from the save's row (`unitRowByInstance(...)["unitId"]`).
    long long instanceId = 0;
    bool limitChanged    = false;  // the unit's LB level (0x1d) or LB exp (0x1c) moved
    std::string name;
    int exp         = 0;
    int limitExp    = 0;
    int trust       = 0;
    int levelBefore = 0;
    int levelAfter  = 0;
    int limitBefore = 0;
    int limitAfter  = 0;
    // The SIX STAT GROUPS the row carries (fields 3..8, each `a-b-c-d-e`), summed the way the client's `getTotal*`
    // sums its five contributions. `hasStats` false = the row did not carry them.
    int stats[6]  = {};
    bool hasStats = false;
};

/** One mission objective and whether this run moved it (`checkChallengeAvailable`'s two sets). */
struct Challenge
{
    int id  = 0;
    int seq = 0;  // the MST row's order; seq 0 is the mission's first-clear row, the rest are achievements
    std::string text;
    std::string reward;           // `dX6cor8j`, `kind:id:count` (50 = lapis)
    bool achievedNow    = false;  // `isChallengeJustCompleted`
    bool achievedBefore = false;  // `isAlreadyAchievedChallenge`
};

class Model
{
public:
    void reset();

    /** The mission the result belongs to. `subType` is `MissionMst+0x40`, the field the ending scene switches
     *  on (`flow.md` §2.1); kept because a form's page list may depend on it. */
    void setMission(int missionId, int subType, bool repeatRun, bool win);

    /** The PARTY that fought, in the deck's own order (the client's `Qic38SuC` rows are in that order too). The reply
     *  keys its unit rows by user-unit INSTANCE, which a serve-side roster may not match; when a row's instance is not
     *  in the save, the card falls back to this list by POSITION -- same party, same slot. */
    void setPartyInstances(std::vector<long long> instances) { _partyInstances = std::move(instances); }
    const std::vector<long long>& partyInstances() const { return _partyInstances; }

    /** A settled drop (the client never rolls; the rate is discarded -- DEPARTURES U-10). */
    void addDrop(const battleloot::Drop& drop);
    void
    addPayout(Kind kind, int id, int count, long long amount, const std::string& name, bool isNew = false, int sub = 0);
    /** A `getRewardItemList` line: a SEPARATE accumulator (`+0xb0`), not a kind on `+0x8` (`flow.md` §11.1). */
    void addReward(int kind, int category, long long value, const std::string& name);
    void addUnitGain(const UnitGain& gain);
    void addChallenge(const Challenge& challenge);

    /** `MissionMst::getMissionName()` -- the mission's row name, the one fact the summary gets from the MST. */
    void setMissionName(const std::string& n) { _missionName = n; }
    const std::string& missionName() const { return _missionName; }
    void setGil(long long gil) { _gil = gil; }
    void setUserExp(long long exp) { _userExp = exp; }
    void setRank(int before, int after);

    /** True when this model came from a real mission-end REPLY (not the page fixture) -- the one flag that
     *  decides whether the result may be persisted (`results/BattleResultSave.h`). */
    void setFromReply(bool v) { _fromReply = v; }
    bool fromReply() const { return _fromReply; }

    int missionId() const { return _missionId; }
    int subType() const { return _subType; }
    bool repeatRun() const { return _repeatRun; }
    bool win() const { return _win; }
    long long gil() const { return _gil; }
    long long userExp() const { return _userExp; }
    int rankBefore() const { return _rankBefore; }
    int rankAfter() const { return _rankAfter; }

    const std::vector<Payout>& payouts() const { return _payouts; }
    const std::vector<UnitGain>& unitGains() const { return _unitGains; }
    const std::vector<Challenge>& challenges() const { return _challenges; }

    // The client's projections. A page asks for one of these; it never filters the raw list itself.
    std::vector<const Payout*> byKind(Kind kind) const;
    std::vector<const Payout*> items() const { return byKind(Kind::Item); }
    std::vector<const Payout*> treasures() const { return byKind(Kind::Treasure); }
    /** `getRewardItemList` 0x1e154b0: the `+0xb0` list, kind-99 lines excluded. Read only by the retired family
     *  and `TfaResultScene` -- the live summary draws its items from `items()`. */
    std::vector<const Payout*> rewards() const;
    std::vector<const Payout*> unitGets() const { return byKind(Kind::Unit); }

    /** The unit-EXP page's gate (`flow.md` §4a): Σ of the per-unit EXP CREDITED (`+0x6f0`), the count of moved
     *  limit gauges (`+0x728`), the trust delta (`+0x72c`). Zero on all three = nothing to show = the page skips. */
    int partyExpCredited() const;
    int limitChangedCount() const;
    int totalTrust() const;

    /** Sum of the per-unit EXP gains -- the same rows, kept as a named display projection. */
    int totalUnitExp() const;

    /** `MissionResultInfoBase::getTotalUnitExp` 0x1e15c70: the accumulator's OWN EXP lines (kind 99, sub != 7),
     *  i.e. the number the summary's EXP counter draws. Distinct from the gate above, which walks the party. */
    int payoutUnitExp() const;

private:
    int _missionId  = 0;
    int _subType    = 0;
    bool _repeatRun = false;
    bool _win       = true;
    std::string _missionName;
    std::vector<long long> _partyInstances;
    long long _gil     = 0;
    bool _fromReply    = false;
    long long _userExp = 0;
    int _rankBefore    = 0;
    int _rankAfter     = 0;
    std::vector<Payout> _payouts;  // the client's `+0x8` accumulator
    std::vector<Payout> _rewards;  // the client's `+0xb0` reward list
    std::vector<UnitGain> _unitGains;
    std::vector<Challenge> _challenges;
};
}  // namespace result