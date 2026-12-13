// UnitEquipInfoList.cpp -- see UnitEquipInfoList.h. Stage A: the container, its party-type instances and the
// accessors that do not maintain the reverse indexes. `setObject`/`removeObject` are the next stage, and they
// are absent rather than half-written.

#include "UnitEquipInfoList.h"

#include <algorithm>
#include <cstdlib>

namespace
{
// The client's static array of list instances, one per party type, and the temporary override. Both are lazy:
// `shared(k)` creates slot k on first use, which is why no array bound is needed (and none was read).
std::vector<std::unique_ptr<UnitEquipInfoList>>& instances()
{
    static std::vector<std::unique_ptr<UnitEquipInfoList>> v;
    return v;
}

UnitEquipInfoList*& temporaryInstance()
{
    static UnitEquipInfoList* t = nullptr;
    return t;
}
}  // namespace

UnitEquipInfoList* UnitEquipInfoList::shared()
{
    return temporaryInstance() ? temporaryInstance() : shared(kDefaultPartyType);
}

UnitEquipInfoList* UnitEquipInfoList::shared(int partyType)
{
    if (partyType < 0)
        return nullptr;
    auto& v = instances();
    if (static_cast<std::size_t>(partyType) >= v.size())
        v.resize(static_cast<std::size_t>(partyType) + 1);
    if (!v[static_cast<std::size_t>(partyType)])
        v[static_cast<std::size_t>(partyType)] = std::make_unique<UnitEquipInfoList>();
    return v[static_cast<std::size_t>(partyType)].get();
}

UnitEquipInfoList* UnitEquipInfoList::temporary()
{
    return temporaryInstance();
}

void UnitEquipInfoList::setTemporaryInstance(UnitEquipInfoList* list)
{
    temporaryInstance() = list;
}

int UnitEquipInfoList::partyTypeOf(const UnitEquipInfoList* list)
{
    const auto& v = instances();
    for (std::size_t i = 0; i < v.size(); ++i)
        if (v[i].get() == list)
            return static_cast<int>(i);
    return -1;
}

int UnitEquipInfoList::currentPartyType()
{
    if (temporaryInstance())
        return partyTypeOf(temporaryInstance());  // @re[0x1da145c] the temp's own slot, else the default
    return kDefaultPartyType;
}

void UnitEquipInfoList::dispose()
{
    temporaryInstance() = nullptr;
    instances().clear();
}

void UnitEquipInfoList::setDeckNo(Deck deck)
{
    // @re[0x1da1d24] UserUnitEquipInfoList::setDeckNo
    // A non-zero deck is kept for every list slot except index 3, which is forced to 0.
    const auto& v     = instances();
    const bool noDeck = v.size() > 3 && v[3].get() == this;
    _deckNo           = noDeck ? 0 : deck;
}

std::vector<UnitEquipInfoList::Deck> UnitEquipInfoList::deckNoList() const
{
    std::vector<Deck> out;
    for (const auto& [deck, _] : _equipIndex)  // @re[0x1da1928] the 0x40 index's keys, deduplicated by the map
        out.push_back(deck);
    return out;
}

UnitEquipInfo* UnitEquipInfoList::getObject(const UnitId& unitId)
{
    return getObject(_deckNo, unitId);
}

UnitEquipInfo* UnitEquipInfoList::getObject(Deck deck, const UnitId& unitId)
{
    // @re[0x1da3b6c] UserUnitEquipInfoList::getObject
    // CREATES the node on a miss; the record stays null until one is set.
    return _store[deck][unitId];
}

void UnitEquipInfoList::removeAllObjects()
{
    clearStore();
    clearIndexes();
}

void UnitEquipInfoList::removeUserUnitEquipMap()
{
    clearStore();
}

void UnitEquipInfoList::clearStore()
{
    _store.clear();
    _owned.clear();
}

void UnitEquipInfoList::clearIndexes()
{
    _equipIndex.clear();
    _materiaIndex.clear();
    _visionCardIndex.clear();
    _secondStringIndex.clear();
}

std::map<int, std::vector<UnitEquipInfoList::UnitId>>& UnitEquipInfoList::equipItemIndex()
{
    return _equipIndex[_deckNo];  // @re[0x1da6028] the current deck's map, created on access
}

std::map<int, std::vector<UnitEquipInfoList::UnitId>>& UnitEquipInfoList::materiaIndex()
{
    return _materiaIndex[_deckNo];
}

std::map<UnitEquipInfoList::UnitId, std::vector<UnitEquipInfoList::UnitId>>& UnitEquipInfoList::visionCardIndex()
{
    return _visionCardIndex[_deckNo];
}

void UnitEquipInfoList::addEquipedUserVisionCardId(const UnitId& cardId,
                                                   const UnitId& unitId,
                                                   std::map<UnitId, std::vector<UnitId>>& index)
{
    std::vector<UnitId>& wearers = index[cardId];  // @re[0x1da39ec] emplace-if-absent, then a dedupe compare
    if (std::find(wearers.begin(), wearers.end(), unitId) == wearers.end())
        wearers.push_back(unitId);
}

void UnitEquipInfoList::removeEquipedUserVisionCardId(const UnitId& cardId,
                                                      const UnitId& unitId,
                                                      std::map<UnitId, std::vector<UnitId>>& index)
{
    std::vector<UnitId>& wearers = index[cardId];  // @re[0x1da6e8c] unknown card => an EMPTY entry, not a skip
    const auto at                = std::find(wearers.begin(), wearers.end(), unitId);
    if (at != wearers.end())
        wearers.erase(at);  // the key is KEPT: the body has no tree removal
}

namespace
{
std::vector<std::string> splitOn(const std::string& s, const char* sep)
{
    std::vector<std::string> out;
    const std::string delim(sep);
    std::size_t at = 0;
    while (at <= s.size())
    {
        const std::size_t hit = s.find(delim, at);
        out.push_back(s.substr(at, hit == std::string::npos ? std::string::npos : hit - at));
        if (hit == std::string::npos)
            break;
        at = hit + delim.size();
    }
    return out;
}

std::string join(const std::vector<std::string>& parts, const char* sep)
{
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i)
    {
        if (i)
            out += sep;
        out += parts[i];
    }
    return out;
}
}  // namespace

void UnitEquipInfoList::addEquipedUserUnitId(int itemId,
                                             const UnitId& unitId,
                                             int section,
                                             std::map<int, std::vector<UnitId>>& index,
                                             const UnitId& /*x*/,
                                             int slot)
{
    // @re[0x1da2eec] UserUnitEquipInfoList::addEquipedUserUnitId
    // Key = ITEM ID, token `<section>-<slot>`: a section hit moves to the NEXT element; a miss appends.
    std::vector<UnitId>& units = index[itemId];
    const UnitId token         = std::to_string(section) + kPartsDive + std::to_string(slot);
    for (UnitId& element : units)
    {
        const auto colon = element.find(kParamDive);
        if (colon == std::string::npos || element.compare(0, colon, unitId) != 0)
            continue;
        std::vector<std::string> toks = splitOn(element.substr(colon + 1), kListShiftDive);
        bool hasSection               = false;
        for (const std::string& t : toks)
            if (std::atoi(t.c_str()) == section)
                hasSection = true;
        if (hasSection)
            continue;
        toks.push_back(token);
        element = unitId + kParamDive + join(toks, kListShiftDive);
        return;
    }
    units.push_back(unitId + kParamDive + token);  // first item for this unit
}

void UnitEquipInfoList::removeEquipedUserUnitId(int itemId,
                                                const UnitId& unitId,
                                                int section,
                                                std::map<int, std::vector<UnitId>>& index,
                                                const UnitId& x,
                                                UnitId& requestOut,
                                                int slot)
{
    // @re[0x1da64b0] UserUnitEquipInfoList::removeEquipedUserUnitId
    // Key = ITEM ID; the token is `<section>-<slot>`; the bucket is NOT created here.
    const auto key = index.find(itemId);
    if (key == index.end() || key->second.empty())
        return;
    const UnitId z             = std::to_string(section) + kPartsDive + std::to_string(slot);
    std::vector<UnitId>& units = key->second;
    for (std::size_t i = 0; i < units.size(); ++i)  // a per-element miss advances; only a hit ends the walk
    {
        const UnitId& element = units[i];
        const auto colon      = element.find(kParamDive);
        if (colon == std::string::npos || element.compare(0, colon, unitId) != 0)
            continue;
        // parseList's SECOND part is the token list; a third ':' would start a part the client never reads
        const auto next   = element.find(kParamDive, colon + 1);
        const UnitId part = element.substr(colon + 1, next == std::string::npos ? std::string::npos : next - colon - 1);
        std::vector<std::string> toks = splitOn(part, kListShiftDive);
        if (std::find(toks.begin(), toks.end(), z) == toks.end())
            continue;
        // The request string is filled from the flag and `x` BEFORE the token goes: the SECTION when the
        // record's changingEquipFlg is set or `x` is empty, else the unit's whole token list (branch B).
        const UnitEquipInfo* record = getObject(_deckNo, unitId);
        const bool changing         = record && record->getChangingEquipFlg();
        requestOut                  = changing || x.empty() ? std::to_string(section) : part;
        toks.erase(std::remove(toks.begin(), toks.end(), z), toks.end());
        if (toks.empty())
        {
            units.erase(units.begin() + static_cast<std::ptrdiff_t>(i));  // the emptied ELEMENT leaves the vector
            if (units.empty())
                index.erase(key);  // and the last one takes the item-type key with it
        }
        else
            units[i] = unitId + kParamDive + join(toks, kListShiftDive);
        return;
    }
}

UnitEquipInfo* UnitEquipInfoList::ensure(Deck deck, const UnitId& unitId)
{
    UnitEquipInfo*& slot = _store[deck][unitId];
    if (!slot)
    {
        _owned.push_back(std::make_unique<UnitEquipInfo>());
        slot = _owned.back().get();
    }
    return slot;
}

void UnitEquipInfoList::releaseRecord(UnitEquipInfo* record)
{
    if (!record)
        return;
    std::erase_if(_owned, [record](const std::unique_ptr<UnitEquipInfo>& p) { return p.get() == record; });
}

void UnitEquipInfoList::removeObject(const UnitId& unitId)
{
    // @re[0x1da3e64] UserUnitEquipInfoList::removeObject
    // The deck bucket is created FIRST, unconditionally; a miss is refused (the client erases end(), U-15).
    auto& bucket    = _store[_deckNo];
    const auto unit = bucket.find(unitId);
    if (unit == bucket.end())
        return;  // the client falls into Ref::release + erase(end()) here; the host refuses (DEPARTURES U-15)
    releaseRecord(unit->second);
    bucket.erase(unit);
}

int UnitEquipInfoList::changeEquipItem(const UnitId& unitId,
                                       int slot,
                                       int itemType,
                                       int newItemId,
                                       int section,
                                       const UnitId& x)
{
    // @re[0x1da4700] UserUnitEquipInfoList::changeEquipItem
    // The transaction, whole: fetch-or-create, record write, branch-B cleanup, index add; displaced return.
    UnitEquipInfo* record = getWithCreate(unitId);
    int displaced         = 0;
    if (itemType == 0x15)
        displaced = record->changeEquip(slot, newItemId, section);
    else if (itemType == 0x16)
        displaced = record->changeMateria(slot, newItemId, section);
    if (displaced >= 1)
    {
        UnitId requestOut;
        removeEquipedUserUnitId(displaced, unitId, section, mapForItemType(itemType), x, requestOut, slot);
        if (!requestOut.empty())
        {
            for (const std::string& token : splitOn(requestOut, kListShiftDive))
            {
                const std::vector<std::string> parts = splitOn(token, "-");
                // Ours, not the client's (it reads vec[0]/vec[1] unchecked): a branch-A requestOut (bare
                // item id) parses to one element; net effect matches (the displaced slot was just written).
                if (parts.size() < 2)
                    continue;
                const int tokSection = std::atoi(parts[0].c_str());
                const int tokSlot    = std::atoi(parts[1].c_str());
                if (tokSection == section)  // @re[0x1da4888] b.eq -> skip: the record write handled this section
                    continue;
                const std::vector<int>& list =
                    itemType == 0x15 ? record->getEquipIdList(tokSection) : record->getMateriaIdList(tokSection);
                for (int i = 0; i < static_cast<int>(list.size()); ++i)
                    if (list[i] == displaced && i == tokSlot)
                    {
                        // (the else is the 0x16 twin: unreachable otherwise -- displaced >= 1 gated entry)
                        if (itemType == 0x15)
                            record->changeEquip(i, 0, tokSection);
                        else
                            record->changeMateria(i, 0, tokSection);
                        break;
                    }
            }
        }
    }
    if (newItemId >= 1)
        addEquipedUserUnitId(newItemId, unitId, section, mapForItemType(itemType), x, slot);
    return displaced;
}

int UnitEquipInfoList::changeEquip(const UnitId& unitId, int slot, int newItemId, int section, const UnitId& x)
{
    return changeEquipItem(unitId, slot, 0x15, newItemId, section, x);  // thunk 0x1da46ec
}

int UnitEquipInfoList::changeMateria(const UnitId& unitId, int slot, int newItemId, int section, const UnitId& x)
{
    return changeEquipItem(unitId, slot, 0x16, newItemId, section, x);  // thunk 0x1da4ad8
}

void UnitEquipInfoList::removeEquipInfo(const UnitId& unitId)
{
    // @re[0x1da2c20] UserUnitEquipInfoList::removeEquipInfo
    // Clears via changeEquipItem(..., 0) per slot (0x1da2d00/2da4); vision/skin clears stay direct (unported).
    UnitEquipInfo* record = getObject(_deckNo, unitId);
    if (record)
    {
        for (int d = 0; d < static_cast<int>(record->equip().size()); ++d)
            for (int s = 0; s < static_cast<int>(record->equip()[d].size()); ++s)
                if (record->equip()[d][s] >= 1)
                    changeEquipItem(unitId, s, 0x15, 0, d, "");
        for (int d = 0; d < static_cast<int>(record->materia().size()); ++d)
            for (int s = 0; s < static_cast<int>(record->materia()[d].size()); ++s)
                if (record->materia()[d][s] >= 1)
                    changeEquipItem(unitId, s, 0x16, 0, d, "");
        if (!record->visionCard().empty())
            removeEquipedUserVisionCardId(record->visionCard(), unitId, _visionCardIndex[_deckNo]);
        for (int i = 0; i < static_cast<int>(record->skinIds().size()); ++i)
            if (record->skinIds()[i] >= 1)
                removeEquipedUserVisionCardId(std::to_string(record->skinIds()[i]), unitId,
                                              _secondStringIndex[_deckNo]);
        removeObject(unitId);  // the client's cbz skips it when the record was null (0x1da2c64)
    }
}

void UnitEquipInfoList::setObject(UnitEquipInfo* record, const UnitId& unitId)
{
    // @re[0x1da231c] UserUnitEquipInfoList::setObject
    // Unregister, re-register, take ownership (the client retains), store.
    if (!record)
        return;  // the client would deserialize a null record; the host refuses (U-15)
    removeEquipInfo(unitId);
    for (int d = 0; d < static_cast<int>(record->equip().size()); ++d)
        for (int s = 0; s < static_cast<int>(record->equip()[d].size()); ++s)
            if (record->equip()[d][s] >= 1)
                addEquipedUserUnitId(record->equip()[d][s], unitId, d, _equipIndex[_deckNo], "", s);
    for (int d = 0; d < static_cast<int>(record->materia().size()); ++d)
        for (int s = 0; s < static_cast<int>(record->materia()[d].size()); ++s)
            if (record->materia()[d][s] >= 1)
                addEquipedUserUnitId(record->materia()[d][s], unitId, d, _materiaIndex[_deckNo], "", s);
    if (!record->visionCard().empty())
        addEquipedUserVisionCardId(record->visionCard(), unitId, _visionCardIndex[_deckNo]);
    for (int i = 0; i < static_cast<int>(record->skinIds().size()); ++i)
        if (record->skinIds()[i] >= 1)
            addEquipedUserVisionCardId(std::to_string(record->skinIds()[i]), unitId, _secondStringIndex[_deckNo]);
    _owned.push_back(std::unique_ptr<UnitEquipInfo>(record));  // the client's Ref::retain (refcounting, not ours)
    _store[_deckNo][unitId] = record;
}

UnitEquipInfo* UnitEquipInfoList::getWithCreate(const UnitId& unitId)
{
    // @re[0x1da4ef0] UserUnitEquipInfoList::getWithCreate
    // Deck from the list's own +0xa0; a hit returns as-is; the client's autorelease is not carried (setObject owns).
    if (UnitEquipInfo* const found = getObject(_deckNo, unitId))
        return found;
    UnitEquipInfo* const record = new UnitEquipInfo();
    setObject(record, unitId);
    return record;
}

void UnitEquipInfoList::loadDeck(Deck deck, const std::vector<DeckRow>& rows)
{
    // Ours -- built from the client's own pieces: a row becomes the wire shape a record is parsed from
    // (`1-<id>@3-<id>`) and `setObject` files it under the list's deck (+0xa0), maintaining the four indexes.
    setDeckNo(deck);
    for (const DeckRow& row : rows)
    {
        std::string wire;
        for (std::size_t s = 0; s < row.slots.size(); ++s)
        {
            if (row.slots[s] < 1)
                continue;
            if (!wire.empty())
                wire += UnitEquipInfo::kSlotSep;
            wire += std::to_string(s + 1) + UnitEquipInfo::kPairSep + std::to_string(row.slots[s]);
        }
        if (wire.empty())
            continue;  // no gear -- see the header: the index is the fact
        auto* record = new UnitEquipInfo();
        record->setEquipInfo(wire);
        setObject(record, row.instanceId);
    }
}

std::map<int, std::vector<UnitEquipInfoList::UnitId>>& UnitEquipInfoList::mapForItemType(int itemType)
{
    // @re[0x1da4f70] UserUnitEquipInfoList::getEquipedUserUnitIdMap
    // 0x15 selects the equip index (+0x40), else materia (+0x58); both are the CURRENT deck's bucket.
    return itemType == 0x15 ? equipItemIndex() : materiaIndex();
}

int UnitEquipInfoList::equipedUserUnitNum(int itemType, int itemId)
{
    // @re[0x1da1d54] UserUnitEquipInfoList::getEquipedUserUnitNum
    // The vector's LENGTH in that map: deck-scoped. The party-type-wide count is getEquipedUserUnitWithPartyType.
    const auto& wearers = mapForItemType(itemType);
    const auto it       = wearers.find(itemId);
    return it == wearers.end() ? 0 : static_cast<int>(it->second.size());
}

std::vector<UnitEquipInfoList::UnitId> UnitEquipInfoList::wearersOf(int itemType,
                                                                    int itemId,
                                                                    int partyType,
                                                                    Deck deck,
                                                                    const std::vector<UnitId>& exclude)
{
    // @re[0x1da7170] UserUnitEquipInfoList::getEquipedUserUnitWithPartyType
    // Swap the temporary to the party type's list, set its deck, read the index, restore -- as the client does.
    UnitEquipInfoList* const saved = temporary();
    UnitEquipInfoList* const list  = shared(partyType);
    setTemporaryInstance(list);
    list->setDeckNo(deck);

    std::vector<UnitId> wearers;
    const std::map<int, std::vector<UnitId>>& index = list->mapForItemType(itemType);
    const auto entry                                = index.find(itemId);
    if (entry != index.end())
        for (const UnitId& element : entry->second)
        {
            const auto colon = element.find(kParamDive);
            const UnitId id  = colon == std::string::npos ? element : element.substr(0, colon);
            if (std::find(exclude.begin(), exclude.end(), id) == exclude.end())
                wearers.push_back(id);
        }
    setTemporaryInstance(saved);
    return wearers;
}
