#pragma once

// SortFilter — the client's sort/filter record, READ HALF. Offsets are the accessors' own; the WRITERS
// (setFilter/addFilter/…) land with the unit list screen, and the setters below are OURS, marked so.

#include <vector>

class SortFilter
{
public:
    // Fields, from the accessors: +0x24 filter-applied · +0x28 category-applied · +0x30 the category ids ·
    // +0x50 type · +0x54 order · +0x58 the filter ids · +0x70 party priority.
    bool isAppliedFilter() const { return _appliedFilter != 0; }  // @re[0x1e240a4] SortFilter::isAppliedFilter
    // @re[0x1e24368] SortFilter::isAppliedCategoryFilter
    bool isAppliedCategoryFilter() const { return _appliedCategory != 0; }
    // @re[0x1e24378] SortFilter::isAnyAppliedFilter
    bool isAnyAppliedFilter() const { return _appliedFilter != 0 || _appliedCategory != 0; }
    // CLAMPS to the HALF-OPEN [lo, hi): `ccmp w8, w1, #8, lt` + `csel .. ge` returns lo when type == hi.
    // `getWithSort` calls it as getType(0, 0x1c).
    // @re[0x1e24398] SortFilter::getType
    int getType(int lo, int hi) const { return (_type >= hi || _type < lo) ? lo : _type; }
    // @re[0x1e243dc] SortFilter::getOrder
    int getOrder() const { return _order; }
    // @re[0x1e243f4] SortFilter::getIsPartyPriority
    bool getIsPartyPriority() const { return _partyPriority != 0; }
    // Out of range is 0, and the client's compare is unsigned (a negative index reads as enormous).
    // @re[0x1e23d28] SortFilter::getFilter
    int getFilter(int index) const
    {
        return index >= 0 && static_cast<std::size_t>(index) < _filterIds.size()
                   ? _filterIds[static_cast<std::size_t>(index)]
                   : 0;
    }
    // A COPY of the category vector with the zeros dropped, so empty means "no category filter".
    // @re[0x1e2417c] SortFilter::getCategoryFilterList
    std::vector<int> getCategoryFilterList() const;

    // OURS (no client counterpart read yet): the writers the fixture and, later, the screen need.
    void setFilterIds(std::vector<int> ids) { _filterIds = std::move(ids); }
    // One index's value, growing the vector with zeros as the client's array would be: the fixture drives
    // `isUserFilter` (which loops the indexes) through this rather than through the whole vector.
    void setFilterValue(int index, int value)
    {
        if (index < 0)
            return;
        if (_filterIds.size() <= static_cast<std::size_t>(index))
            _filterIds.resize(static_cast<std::size_t>(index) + 1, 0);
        _filterIds[static_cast<std::size_t>(index)] = value;
    }
    void setCategoryIds(std::vector<int> ids) { _categoryIds = std::move(ids); }
    void setAppliedFilter(bool on) { _appliedFilter = on ? 1 : 0; }
    void setAppliedCategory(bool on) { _appliedCategory = on ? 1 : 0; }
    void setType(int type) { _type = type; }
    void setOrder(int order) { _order = order; }
    void setPartyPriority(bool on) { _partyPriority = on ? 1 : 0; }

private:
    int _appliedFilter   = 0;          // +0x24
    int _appliedCategory = 0;          // +0x28
    std::vector<int> _categoryIds;     // +0x30 begin / +0x38 end
    int _type  = 0;                    // +0x50
    int _order = 0;                    // +0x54
    std::vector<int> _filterIds;       // +0x58 begin / +0x60 end / +0x68 cap
    unsigned char _partyPriority = 0;  // +0x70
};
