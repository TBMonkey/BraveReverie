#include "unit/UnitInfoList.h"

#include <cstdio>

namespace
{
int g_fail = 0;

void check(const char* what, bool ok)
{
    std::printf("UNITLIST: %-58s %s\n", what, ok ? "[OK]" : "[FAIL]");
    if (!ok)
        ++g_fail;
}
}  // namespace

int unitListSelfCheck()
{
    UnitInfoList list;

    UnitInfoEntry a;
    a.instanceId = "1729958734000";
    a.masterId   = 100;
    a.unitType   = 1;
    a.storage    = false;
    check("list: add returns true", list.add(a));

    UnitInfoEntry b;
    b.instanceId = "1729958734001";
    b.masterId   = 100;
    b.unitType   = 2;
    b.storage    = true;
    check("list: add second returns true", list.add(b));

    check("list: size is 2", list.size() == 2);

    const UnitInfoEntry* found = list.getObjectWithUserUnitID("1729958734000");
    check("list: getObjectWithUserUnitID returns entry", found != nullptr && found->masterId == 100);

    UnitInfoEntry dup = a;
    check("list: duplicate add returns false", !list.add(dup));
    check("list: size unchanged after duplicate", list.size() == 2);

    const UnitInfoEntry* suffixed = list.getObjectWithUserUnitID("1729958734000.7");
    check("list: suffix resolves to base entry", suffixed != nullptr && suffixed->instanceId == "1729958734000");

    const UnitInfoEntry* lead = list.getObjectWithUserUnitID(".7");
    check("list: leading dot does not resolve to 7", lead == nullptr || lead->instanceId != "7");
    check("list: leading dot does not resolve to empty", lead == nullptr || lead->instanceId != "");

    check("list: getCountWithUnitID counts matching", list.getCountWithUnitID(100) == 2);
    check("list: getCountWithUnitID no match", list.getCountWithUnitID(999) == 0);

    check("list: getUnitTypeAllCount(false) is size", list.getUnitTypeAllCount(false) == 2);
    check("list: getUnitTypeAllCount(true) excludes storage", list.getUnitTypeAllCount(true) == 1);

    check("list: exist present agrees",
          list.exist("1729958734000") == (list.getObjectWithUserUnitID("1729958734000") != nullptr));
    check("list: exist absent agrees",
          list.exist("9999999999999") == (list.getObjectWithUserUnitID("9999999999999") != nullptr));

    std::printf("UNITLIST: %d failure(s)\n", g_fail);
    return g_fail;
}
