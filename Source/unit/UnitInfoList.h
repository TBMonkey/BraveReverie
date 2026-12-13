#pragma once

// UnitInfoList -- host-side port of the client's UserUnitInfoList container.
// Indexes small value entries by user-unit instance id; it never owns them.
// Layer stays inside unit/ and the standard library.

#include <cstddef>
#include <string>
#include <vector>

struct UnitInfoEntry
{
    std::string instanceId;  // the key
    int masterId = 0;        // F_UNIT_MST unit id
    int unitType = 0;        // the master's type (0 when unknown)
    bool storage = false;    // F_UNIT_MST storage state (warehouse)
};

class UnitInfoList
{
public:
    void clear();
    // false when the instance id is already present (no overwrite)
    bool add(const UnitInfoEntry& e);
    std::size_t size() const;
    // @re[0x1d87034] UserUnitInfoList::getObjectWithUserUnitID
    // key is the instance id up to the first '.', or the whole string
    const UnitInfoEntry* getObjectWithUserUnitID(const std::string& id) const;
    bool exist(const std::string& id) const;
    // @re[0x1d84188] UserUnitInfoList::getCountWithUnitID
    int getCountWithUnitID(int unitId) const;
    // @re[0x1d84310] UserUnitInfoList::getUnitTypeAllCount
    int getUnitTypeAllCount(bool excludeStorage) const;

private:
    std::vector<UnitInfoEntry> _rows;  // insertion order; the client's array order is its sort order
};

int unitListSelfCheck();
