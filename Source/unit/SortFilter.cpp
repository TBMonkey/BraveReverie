#include "unit/SortFilter.h"

// @re[0x1e2417c] SortFilter::getCategoryFilterList
std::vector<int> SortFilter::getCategoryFilterList() const
{
    // The client walks its category vector and pushes every NON-ZERO entry into a fresh vector -- so a filter
    // carrying only zeros is indistinguishable from an unapplied one, which is what isUserCategoryFilter tests.
    std::vector<int> out;
    for (int id : _categoryIds)
    {
        if (id != 0)
            out.push_back(id);
    }
    return out;
}
