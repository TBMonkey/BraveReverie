// UnitEquipInfoList -- the gear STORE: one list per party type, records filed by (deck, unit instance).
// Layout and types are the destructor's own mangled names, not arithmetic: five maps (0x28 store, 0x40/0x58
// int-keyed indexes, 0x70/0x88 string-keyed indexes) plus the current deck at 0xa0. `shared() = temporary
// instance, else instance[1]` -- index 1 is the default party type. Stage A: the container and its accessors;
// `setObject`/`removeObject` (index maintenance) and the query/mutation layers land as their own stages.
#pragma once

#include "UnitEquipInfo.h"

#include <array>
#include <map>
#include <memory>
#include <string>
#include <vector>

class UnitEquipInfoList
{
public:
    using Deck     = long long;
    using UnitId   = std::string;
    using Store    = std::map<Deck, std::map<UnitId, UnitEquipInfo*>>;
    using IntIndex = std::map<Deck, std::map<int, std::vector<UnitId>>>;
    using StrIndex = std::map<Deck, std::map<UnitId, std::vector<UnitId>>>;

    static constexpr int kDefaultPartyType = 1;  // @re[0x1da11ac] shared() falls back to instance[1]

    // @re[0x1da11ac] UserUnitEquipInfoList::shared
    // @re[0x1da1260] UserUnitEquipInfoList::shared
    static UnitEquipInfoList* shared();
    static UnitEquipInfoList* shared(int partyType);
    // @re[0x1da140c] UserUnitEquipInfoList::setTemporaryInstance
    static void setTemporaryInstance(UnitEquipInfoList* list);
    // @re[0x1da145c] UserUnitEquipInfoList::getCurrentPartyType
    // @re[0x1da15f8] UserUnitEquipInfoList::getPartyType
    static int currentPartyType();
    static int partyTypeOf(const UnitEquipInfoList* list);
    // @re[0x1da1314] UserUnitEquipInfoList::dispose
    static void dispose();

    // @re[0x1da1d24] UserUnitEquipInfoList::setDeckNo
    // The client keeps a non-zero deck only for some list slots (index 3 is forced to 0).
    void setDeckNo(Deck deck);
    Deck deckNo() const { return _deckNo; }

    // @re[0x1da1928] UserUnitEquipInfoList::getDeckNoList
    std::vector<Deck> deckNoList() const;

    // @re[0x1da3b5c] UserUnitEquipInfoList::getObject
    // @re[0x1da3b6c] UserUnitEquipInfoList::getObject
    // The 2-arg form CREATES the node on a miss, so it is non-const.
    UnitEquipInfo* getObject(const UnitId& unitId);
    UnitEquipInfo* getObject(Deck deck, const UnitId& unitId);

    // @re[0x1da41a8] UserUnitEquipInfoList::removeAllObjects
    // @re[0x1da104c] UserUnitEquipInfoList::removeUserUnitEquipMap
    void removeAllObjects();
    void removeUserUnitEquipMap();

    // @re[0x1da6028] UserUnitEquipInfoList::getEquipedItemUnitMap
    // @re[0x1da6118] UserUnitEquipInfoList::getEquipedMateriaUnitMap
    // @re[0x1da6208] UserUnitEquipInfoList::getEquipedVisionCardUnitMap
    std::map<int, std::vector<UnitId>>& equipItemIndex();
    std::map<int, std::vector<UnitId>>& materiaIndex();
    std::map<UnitId, std::vector<UnitId>>& visionCardIndex();

    // The LIST-level dividers (GOT-slot runtime reads), NOT the record's: `UserUnitEquipInfo`'s SHIFT_DIVE
    // is '|' for deck sections; this class's is ',' between item tokens. Two symbols, one member name.
    static constexpr const char* kParamDive     = ":";  // unitId <-> first item token
    static constexpr const char* kPartsDive     = "-";  // itemId <-> slot
    static constexpr const char* kListShiftDive = ",";  // between item tokens

    // @re[0x1da2eec] UserUnitEquipInfoList::addEquipedUserUnitId
    // Key = ITEM ID; element = `unitId ':' section-slot (',' section-slot)*`. One token per SECTION per
    // element; a section hit moves to the next element (append-new), a miss appends the token. `x` unused.
    void addEquipedUserUnitId(int itemId,
                              const UnitId& unitId,
                              int section,
                              std::map<int, std::vector<UnitId>>& index,
                              const UnitId& x,
                              int slot);
    // @re[0x1da64b0] UserUnitEquipInfoList::removeEquipedUserUnitId
    // Fills `requestOut` BEFORE the token goes: the section when the record's flag is set or `x` is empty,
    // otherwise the unit's whole token list (branch B). The last wearer takes the item-id key with it.
    void removeEquipedUserUnitId(int itemId,
                                 const UnitId& unitId,
                                 int section,
                                 std::map<int, std::vector<UnitId>>& index,
                                 const UnitId& x,
                                 UnitId& requestOut,
                                 int slot);

    // @re[0x1da7170] UserUnitEquipInfoList::getEquipedUserUnitWithPartyType
    // The wearer ids of one item in ONE deck of a party type, minus `exclude`. "A wearer" is the instance id
    // the index stores: the container indexes by instance id and does not own, so this returns ids.
    static UnitEquipInfoList* temporary();

    // OUR loader (no client function): one row per unit of ONE deck, slots as the projection names them
    // (1-based, 0 = empty). Filed through `setObject`, which maintains the reverse indexes; a gearless row
    // files nothing, because the index is the fact and `getObject` creates a record on demand.
    struct DeckRow
    {
        UnitId instanceId;
        std::array<int, UnitEquipInfo::kSlots> slots{};
    };
    void loadDeck(Deck deck, const std::vector<DeckRow>& rows);

    std::vector<UnitId> wearersOf(int itemType,
                                  int itemId,
                                  int partyType,
                                  Deck deck,
                                  const std::vector<UnitId>& exclude);

    // @re[0x1da4f70] UserUnitEquipInfoList::getEquipedUserUnitIdMap
    // @re[0x1da1d54] UserUnitEquipInfoList::getEquipedUserUnitNum
    std::map<int, std::vector<UnitId>>& mapForItemType(int itemType);
    int equipedUserUnitNum(int itemType, int itemId);

    // @re[0x1da4ef0] UserUnitEquipInfoList::getWithCreate
    // The record for a unit in the CURRENT deck, created and filed when absent. This is why a gearless unit needs
    // no row in a loader: the client materialises its record on demand, through here.
    UnitEquipInfo* getWithCreate(const UnitId& unitId);

    // @re[0x1da231c] UserUnitEquipInfoList::setObject
    // @re[0x1da2c20] UserUnitEquipInfoList::removeEquipInfo
    // @re[0x1da3e64] UserUnitEquipInfoList::removeObject
    void setObject(UnitEquipInfo* record, const UnitId& unitId);
    void removeObject(const UnitId& unitId);
    void removeEquipInfo(const UnitId& unitId);

    // @re[0x1da4700] UserUnitEquipInfoList::changeEquipItem
    // The equip transaction: fetch-or-create, record write by type dispatch, branch-B cleanup, index
    // add; returns the displaced id (0 on the invalid-type path, whose index add still runs).
    int changeEquipItem(const UnitId& unitId, int slot, int itemType, int newItemId, int section, const UnitId& x);
    // @re[0x1da46ec] UserUnitEquipInfoList::changeEquip
    int changeEquip(const UnitId& unitId, int slot, int newItemId, int section, const UnitId& x);
    // @re[0x1da4ad8] UserUnitEquipInfoList::changeMateria
    int changeMateria(const UnitId& unitId, int slot, int newItemId, int section, const UnitId& x);

    // @re[0x1da39ec] UserUnitEquipInfoList::addEquipedUserVisionCardId
    // @re[0x1da6e8c] UserUnitEquipInfoList::removeEquipedUserVisionCardId
    // Card id FIRST (it is the emplace key, register x1); add dedupes, remove keeps the key.
    void addEquipedUserVisionCardId(const UnitId& cardId,
                                    const UnitId& unitId,
                                    std::map<UnitId, std::vector<UnitId>>& index);
    void removeEquipedUserVisionCardId(const UnitId& cardId,
                                       const UnitId& unitId,
                                       std::map<UnitId, std::vector<UnitId>>& index);

    const Store& store() const { return _store; }
    const IntIndex& equipIndex() const { return _equipIndex; }
    const IntIndex& materiaIndexAll() const { return _materiaIndex; }
    const StrIndex& visionCardIndexAll() const { return _visionCardIndex; }
    const StrIndex& secondStringIndex() const { return _secondStringIndex; }

private:
    UnitEquipInfo* ensure(Deck deck, const UnitId& unitId);
    void releaseRecord(UnitEquipInfo* record);
    void clearStore();
    void clearIndexes();

    Store _store;                 // 0x28 deck -> unit -> record
    IntIndex _equipIndex;         // 0x40 deck -> item id -> unit ids
    IntIndex _materiaIndex;       // 0x58 deck -> materia id -> unit ids
    StrIndex _visionCardIndex;    // 0x70 deck -> card id -> unit ids
    StrIndex _secondStringIndex;  // 0x88 same type as 0x70; role unread (getVisionCardEquipedFlgFromAllParty?)
    Deck _deckNo = 0;             // 0xa0 the current deck
    std::vector<std::unique_ptr<UnitEquipInfo>> _owned;  // the client Ref/autoreleases these
};
