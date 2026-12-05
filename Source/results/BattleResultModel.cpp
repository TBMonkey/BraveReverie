#include "results/BattleResultModel.h"

namespace result
{
namespace
{
/** A drop's category is the kind the reply spells (`AX-190`: kind 0 drops, 5 treasure, 10 unit drops). */
Kind kindOfCategory(int category)
{
    switch (category)
    {
    case 5:
        return Kind::Treasure;
    case 10:
        return Kind::Unit;
    default:
        return Kind::Item;
    }
}
}  // namespace

void Model::reset()
{
    *this = Model{};
}

void Model::setMission(int missionId, int subType, bool repeatRun, bool win)
{
    _missionId = missionId;
    _subType   = subType;
    _repeatRun = repeatRun;
    _win       = win;
}

void Model::addDrop(const battleloot::Drop& drop)
{
    addPayout(kindOfCategory(drop.category), drop.itemId, drop.count, 0, std::string{}, false);
}

void Model::addPayout(Kind kind, int id, int count, long long amount, const std::string& name, bool isNew, int sub)
{
    Payout p;
    p.kind   = kind;
    p.id     = id;
    p.count  = count;
    p.amount = amount;
    p.name   = name;
    p.isNew  = isNew;
    p.sub    = sub;
    _payouts.push_back(p);
}

void Model::addReward(int kind, int category, long long value, const std::string& name)
{
    Payout p;
    p.kind   = static_cast<Kind>(kind);
    p.sub    = category;
    p.amount = value;
    p.name   = name;
    _rewards.push_back(p);
}

void Model::addUnitGain(const UnitGain& gain)
{
    _unitGains.push_back(gain);
}

void Model::addChallenge(const Challenge& challenge)
{
    _challenges.push_back(challenge);
}

void Model::setRank(int before, int after)
{
    _rankBefore = before;
    _rankAfter  = after;
}

std::vector<const Payout*> Model::byKind(Kind kind) const
{
    std::vector<const Payout*> out;
    for (const Payout& p : _payouts)
    {
        if (p.kind == kind)
            out.push_back(&p);
    }
    return out;
}

std::vector<const Payout*> Model::rewards() const
{
    std::vector<const Payout*> out;
    for (const Payout& p : _rewards)
    {
        if (static_cast<int>(p.kind) != 99)
            out.push_back(&p);
    }
    return out;
}

int Model::totalUnitExp() const
{
    int total = 0;
    for (const UnitGain& u : _unitGains)
        total += u.exp;
    return total;
}

int Model::payoutUnitExp() const
{
    int total = 0;
    for (const Payout& p : _payouts)
    {
        if (p.kind == Kind::UnitExp && p.sub != 7)
            total += static_cast<int>(p.amount);
    }
    return total;
}

int Model::partyExpCredited() const
{
    int total = 0;
    for (const UnitGain& u : _unitGains)
        total += u.exp;
    return total;
}

int Model::limitChangedCount() const
{
    int count = 0;
    for (const UnitGain& u : _unitGains)
        count += u.limitChanged ? 1 : 0;
    return count;
}

int Model::totalTrust() const
{
    int total = 0;
    for (const UnitGain& u : _unitGains)
        total += u.trust;
    return total;
}
}  // namespace result