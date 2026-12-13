// UnitEquipInfo -- one unit's gear record, lifted whole from `UserUnitEquipInfo` (17 functions).
// Sections are the CALLER's grouping (`slot-id@slot-id@...` joined by `|`), 0 on every path we can see and
// NOT the deck -- the list files the record by deck. Both slot vectors are ALWAYS six wide
// (`unitEquiInfoToVector` 0x1aa7658 resizes and zero-fills, so a four-id materia wire leaves 5-6 zero).
// The record's place in the store (party type / deck / unit) is docs/design/units_and_loadouts.md section 2.
// Not carried: the client's reference-counted base -- lifetime, not behaviour. The copy ctor's flag reset IS kept.
#pragma once

#include <string>
#include <vector>

class UnitEquipInfo
{
public:
    static constexpr int kSlots           = 6;    // vector width for BOTH equip and materia
    static constexpr const char* kDeckSep = "|";  // `SHIFT_DIVE`: sections = decks (runtime read)
    static constexpr const char* kSlotSep = "@";  // slots inside one section (literal 0x2f39e85)
    static constexpr const char* kPairSep = "-";  // `<slot>-<itemId>` (literal 0x2fc2e74)
    static constexpr const char* kSkinSep = ":";  // `<instanceId>:<skinId>` (literal 0x2fa40f1)

    UnitEquipInfo();
    UnitEquipInfo(const UnitEquipInfo& other);
    ~UnitEquipInfo() = default;

    // @re[0x1d9fd3c] UserUnitEquipInfo::setEquipInfo
    // @re[0x1d9ff98] UserUnitEquipInfo::setMateriaInfo
    // Section `i` fills section `i`; the section count is not cleared first (client behaviour, kept).
    void setEquipInfo(const std::string& info);
    void setMateriaInfo(const std::string& info);

    // @re[0x1da01f4] UserUnitEquipInfo::setVisionCardInfo
    // @re[0x1da076c] UserUnitEquipInfo::changeVisionCard
    void setVisionCardInfo(const std::string& id);
    void changeVisionCard(const std::string& id);

    // @re[0x1da022c] UserUnitEquipInfo::setSkinInfo
    // Last ":"-separated token, split on `|`, APPENDED to skinIds(). The client throws on empty; host refuses.
    bool setSkinInfo(const std::string& info);

    // @re[0x1da047c] UserUnitEquipInfo::changeEquip
    // @re[0x1da05f4] UserUnitEquipInfo::changeMateria
    // Returns the displaced id; an out-of-range slot is refused with -1 (DEPARTURES U-10).
    int changeEquip(int slot, int itemId, int deck);
    int changeMateria(int slot, int itemId, int deck);

    // @re[0x1da07e8] UserUnitEquipInfo::getEquipIdList
    // @re[0x1da08c8] UserUnitEquipInfo::getMateriaIdList
    // Out of range returns a function-local static of six zeroed ids, as the client does.
    const std::vector<int>& getEquipIdList(int deck) const;
    const std::vector<int>& getMateriaIdList(int deck) const;

    // @re[0x1da09a8] UserUnitEquipInfo::getSkinId
    // An NV unit's non-zero `index` forces 0; `isNvx` is the client's BattleUtils::isNvx seam (AX-233a).
    int getSkinId(int unitId, int index, bool isNvx) const;

    // @re[0x1da0a20] UserUnitEquipInfo::setSkinId
    // Gaps zero-filled; a negative index is a silent no-op (the client's `-1 < index` branch).
    void setSkinId(int skinId, int index);

    // @re[0x1da0b40] UserUnitEquipInfo::getChangingEquipFlg
    // @re[0x1da0b48] UserUnitEquipInfo::setChangingEquipFlg
    bool getChangingEquipFlg() const { return _changingEquipFlg; }
    void setChangingEquipFlg(bool v) { _changingEquipFlg = v; }

    const std::vector<std::vector<int>>& equip() const { return _equip; }
    const std::vector<std::vector<int>>& materia() const { return _materia; }
    const std::string& visionCard() const { return _visionCard; }
    const std::vector<int>& skinIds() const { return _skinIds; }

private:
    // @re[0x1aa7658] UnitEquipUtil::unitEquiInfoToVector
    // Resize to six, zero-fill, then place each `<slot>-<id>` at slot-1.
    static void parseSection(const std::string& section, std::vector<int>& out);
    // The four setters/changers write either `_equip` or `_materia`; the target is a parameter, so one body
    // serves each pair. `listAt` is the out-of-range static of six zeros.
    static void setSections(const std::string& info, std::vector<std::vector<int>>& target);
    static int changeIn(std::vector<std::vector<int>>& target, int slot, int itemId, int deck);
    static const std::vector<int>& listAt(const std::vector<std::vector<int>>& target, int deck);

    std::vector<std::vector<int>> _equip;    // one section per deck
    std::vector<std::vector<int>> _materia;  // one section per deck
    std::string _visionCard;
    std::vector<int> _skinIds;
    bool _changingEquipFlg = false;  // the copy ctor does NOT copy this (client behaviour)
};
