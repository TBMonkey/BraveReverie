// UnitEquipInfo.cpp -- see UnitEquipInfo.h. Behaviour is the client's; every refusal below is a guard the
// client does not have (DEPARTURES U-10), and the parser's empty-token handling is unread (AX-233a).

#include "UnitEquipInfo.h"

#include <cstdlib>

namespace
{
// `CommonUtils::split`: the delimiter is a string, not a char. Empty pieces are dropped (see the header note).
void splitOn(const std::string& s, const char* sep, std::vector<std::string>& out)
{
    out.clear();
    const std::string delim(sep);
    std::size_t at = 0;
    while (at <= s.size())
    {
        const std::size_t hit   = s.find(delim, at);
        const std::string piece = s.substr(at, hit == std::string::npos ? std::string::npos : hit - at);
        if (!piece.empty())
            out.push_back(piece);
        if (hit == std::string::npos)
            break;
        at = hit + delim.size();
    }
}

// `CommonUtils::splitInt`: atoi per piece; a non-numeric piece is 0.
std::vector<int> splitInts(const std::string& s, const char* sep)
{
    std::vector<std::string> pieces;
    splitOn(s, sep, pieces);
    std::vector<int> out;
    out.reserve(pieces.size());
    for (const std::string& p : pieces)
        out.push_back(std::atoi(p.c_str()));
    return out;
}
}  // namespace

UnitEquipInfo::UnitEquipInfo() : _equip(1), _materia(1) {}  // @re[0x1d9f778] one empty section each

// @re[0x1d9faa0] UserUnitEquipInfo::UserUnitEquipInfo
// Copies four members; the flag is forced to 0 and `other` is not read for it.
UnitEquipInfo::UnitEquipInfo(const UnitEquipInfo& other)
    : _equip(other._equip)
    , _materia(other._materia)
    , _visionCard(other._visionCard)
    , _skinIds(other._skinIds)
    , _changingEquipFlg(false)
{}

void UnitEquipInfo::parseSection(const std::string& section, std::vector<int>& out)
{
    out.assign(kSlots, 0);  // @re[0x1aa7658] resize to the requested width, then zero-fill
    std::vector<std::string> pairs;
    splitOn(section, kSlotSep, pairs);
    for (const std::string& pair : pairs)
    {
        const std::vector<int> parts = splitInts(pair, kPairSep);
        if (parts.size() < 2)
            continue;
        const int slot = parts[0];
        if (slot < 1 || slot > kSlots)
            continue;  // the client writes out of bounds here; U-10 refuses instead
        out[static_cast<std::size_t>(slot - 1)] = parts[1];
    }
}

void UnitEquipInfo::setSections(const std::string& info, std::vector<std::vector<int>>& target)
{
    std::vector<std::string> sections;
    splitOn(info, kDeckSep, sections);
    for (std::size_t i = 0; i < sections.size(); ++i)
    {
        if (i >= target.size())
            target.emplace_back();  // @re[0x1d9fd3c] grows; the count is NOT cleared first
        parseSection(sections[i], target[i]);
    }
}

void UnitEquipInfo::setEquipInfo(const std::string& info)
{
    setSections(info, _equip);
}

void UnitEquipInfo::setMateriaInfo(const std::string& info)
{
    setSections(info, _materia);
}

void UnitEquipInfo::setVisionCardInfo(const std::string& id)
{
    if (&id != &_visionCard)  // @re[0x1da01f4] the client's self-assign guard
        _visionCard = id;
}

void UnitEquipInfo::changeVisionCard(const std::string& id)
{
    setVisionCardInfo(id);
}

bool UnitEquipInfo::setSkinInfo(const std::string& info)
{
    std::vector<std::string> parts;
    splitOn(info, kSkinSep, parts);
    if (parts.empty())
        return false;  // @re[0x1da022c] the client throws `__throw_out_of_range`; U-10 refuses instead
    for (int id : splitInts(parts.back(), kDeckSep))
        _skinIds.push_back(id);  // APPENDS -- the client does not clear
    return true;
}

int UnitEquipInfo::changeIn(std::vector<std::vector<int>>& target, int slot, int itemId, int deck)
{
    if (slot < 0 || slot >= kSlots || deck < 0)
        return -1;  // U-10: the client indexes without either check
    if (static_cast<std::size_t>(deck) >= target.size())
        target.resize(static_cast<std::size_t>(deck) + 1);  // @re[0x1da047c] grows to deck+1
    std::vector<int>& section = target[static_cast<std::size_t>(deck)];
    if (static_cast<int>(section.size()) != kSlots)
        section.resize(kSlots, 0);  // U-10: a freshly grown section is empty in the client
    const int previous                      = section[static_cast<std::size_t>(slot)];
    section[static_cast<std::size_t>(slot)] = itemId;
    return previous;  // @re[0x1da047c] the client's own return value (w0) -- the displaced id
}

int UnitEquipInfo::changeEquip(int slot, int itemId, int deck)
{
    return changeIn(_equip, slot, itemId, deck);
}

int UnitEquipInfo::changeMateria(int slot, int itemId, int deck)
{
    return changeIn(_materia, slot, itemId, deck);
}

const std::vector<int>& UnitEquipInfo::listAt(const std::vector<std::vector<int>>& target, int deck)
{
    if (deck >= 0 && static_cast<std::size_t>(deck) < target.size())
        return target[static_cast<std::size_t>(deck)];
    static const std::vector<int> kEmpty(kSlots, 0);  // @re[0x1da07e8] the client's static, six zeros
    return kEmpty;
}

const std::vector<int>& UnitEquipInfo::getEquipIdList(int deck) const
{
    return listAt(_equip, deck);
}

const std::vector<int>& UnitEquipInfo::getMateriaIdList(int deck) const
{
    return listAt(_materia, deck);
}

int UnitEquipInfo::getSkinId(int unitId, int index, bool isNvx) const
{
    if (_skinIds.empty())
        return unitId;
    const int at = (index > 0 && isNvx) ? 0 : index;  // @re[0x1da09a8] an NV unit only uses entry 0
    const int v =
        (at >= 0 && static_cast<std::size_t>(at) < _skinIds.size()) ? _skinIds[static_cast<std::size_t>(at)] : unitId;
    return v != 0 ? v : unitId;
}

void UnitEquipInfo::setSkinId(int skinId, int index)
{
    if (index < 0)
        return;  // @re[0x1da0a20] `-1 < index` gates the whole body
    if (static_cast<std::size_t>(index) >= _skinIds.size())
        _skinIds.resize(static_cast<std::size_t>(index) + 1, 0);  // gaps zero-filled
    _skinIds[static_cast<std::size_t>(index)] = skinId;
}
