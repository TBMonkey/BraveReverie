#include "UnitInfoList.h"

void UnitInfoList::clear()
{
    _rows.clear();
}

bool UnitInfoList::add(const UnitInfoEntry& e)
{
    for (const UnitInfoEntry& r : _rows)
    {
        if (r.instanceId == e.instanceId)
        {
            return false;
        }
    }
    _rows.push_back(e);
    return true;
}

std::size_t UnitInfoList::size() const
{
    return _rows.size();
}

// @re[0x1d87034] UserUnitInfoList::getObjectWithUserUnitID
// a '.' at offset 0 behaves like no '.'; otherwise the key is the prefix before the first '.'
const UnitInfoEntry* UnitInfoList::getObjectWithUserUnitID(const std::string& id) const
{
    std::size_t dot = id.find('.');
    std::string key = id;
    if (dot != std::string::npos && dot != 0)
    {
        key = id.substr(0, dot);
    }
    for (const UnitInfoEntry& e : _rows)
    {
        if (e.instanceId == key)
        {
            return &e;
        }
    }
    return nullptr;
}

bool UnitInfoList::exist(const std::string& id) const
{
    return getObjectWithUserUnitID(id) != nullptr;
}

// @re[0x1d84188] UserUnitInfoList::getCountWithUnitID
int UnitInfoList::getCountWithUnitID(int unitId) const
{
    int n = 0;
    for (const UnitInfoEntry& e : _rows)
    {
        if (e.masterId == unitId)
        {
            ++n;
        }
    }
    return n;
}

// @re[0x1d84310] UserUnitInfoList::getUnitTypeAllCount
int UnitInfoList::getUnitTypeAllCount(bool excludeStorage) const
{
    int total = static_cast<int>(_rows.size());
    if (excludeStorage)
    {
        for (const UnitInfoEntry& e : _rows)
        {
            if (e.storage)
            {
                --total;
            }
        }
    }
    return total;
}
