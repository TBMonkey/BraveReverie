#include "battle/BattlePassives.h"
#include "battle/BattleUnitStatus.h"
#include "unit/UnitAbilities.h"

#include <map>
#include <set>
#include "battle/BattleState.h"
#include "battle/BattleFieldEffects.h"
#include "battle/DamageCalc.h"
#include "unit/AffinityInfo.h"
#include "unit/UnitInfoList.h"
#include "unit/UnitView.h"  // UnitIdentity + converter decl, transitively via HostData.h (same-layer edge)
#include "unit/VisionCardData.h"
#include "unit/BeastData.h"

#include <cstdio>
#include <cstdlib>

namespace
{
int g_fail = 0;

void check(const char* what, bool ok)
{
    std::printf("UNITLIST: %-58s %s\n", what, ok ? "[OK]" : "[FAIL]");
    if (!ok)
        ++g_fail;
}

void checkU(const char* what, bool ok)
{
    std::printf("UNITFILTER: %-58s %s\n", what, ok ? "[OK]" : "[FAIL]");
    if (!ok)
        ++g_fail;
}
}  // namespace

namespace
{
// The store seam's test double: every answer is settable, and leaving one empty is the refusal path.
class TestStores final : public UnitFilterStores
{
public:
    std::optional<bool> deck;
    std::optional<bool> equipped;
    std::optional<bool> paramBoost;
    std::optional<int> trust;
    std::optional<int> mixTrust;
    std::optional<bool> specialReward;
    std::optional<bool> superTrust;
    std::optional<bool> nvSublimation;
    std::array<std::optional<int>, 8> elemResist{};
    std::array<std::optional<int>, 8> elemAtk{};
    std::array<std::optional<int>, 10> statusResist{};
    std::array<std::optional<int>, 4> statusNamed{};
    std::optional<std::vector<int>> killerPhys;
    std::optional<std::vector<int>> killerMagic;
    std::optional<bool> isInCurrentDeck(const UnitInfoEntry&) const override { return deck; }
    std::optional<bool> hasEquippedItem(const UnitInfoEntry&) const override { return equipped; }
    std::optional<bool> hasParamBoost(const UnitInfoEntry&) const override { return paramBoost; }
    std::optional<int> rawTrustPoint(const UnitInfoEntry&, int) const override { return trust; }
    std::optional<int> mixTrustPoint(const UnitInfoEntry&, int) const override { return mixTrust; }
    std::optional<bool> isGetSpecialReward(const UnitInfoEntry&) const override { return specialReward; }
    std::optional<bool> isEnableSuperTrust(const UnitInfoEntry&) const override { return superTrust; }
    std::optional<bool> isNvSublimation(const UnitInfoEntry&) const override { return nvSublimation; }
    std::optional<int> totalElementResist(const UnitInfoEntry&, int element) const override
    {
        return element >= 1 && element <= 8 ? elemResist[element - 1] : std::nullopt;
    }
    std::optional<int> totalElementAtk(const UnitInfoEntry&, int element) const override
    {
        return element >= 1 && element <= 8 ? elemAtk[element - 1] : std::nullopt;
    }
    std::optional<int> totalStatusResist(const UnitInfoEntry&, int statusId) const override
    {
        return statusId >= 1 && statusId <= 9 ? statusResist[statusId] : std::nullopt;
    }
    std::optional<int> totalStatusResistNamed(const UnitInfoEntry&, int which) const override
    {
        return which >= 0 && which <= 3 ? statusNamed[which] : std::nullopt;
    }
    std::optional<std::vector<int>> tribeKillerPhysicsUpPer(const UnitInfoEntry&) const override { return killerPhys; }
    std::optional<std::vector<int>> tribeKillerMagicUpPer(const UnitInfoEntry&) const override { return killerMagic; }
};
}  // namespace
int unitListSelfCheck()
{
    UnitInfoList list;

    UnitMasterRow aM;
    UnitInfoEntry a;
    a.master     = &aM;
    a.instanceId = "1729958734000";
    a.masterId   = 100;
    aM.unitType  = 1;
    a.storage    = false;
    check("list: add returns true", list.add(a));

    UnitMasterRow bM;
    UnitInfoEntry b;
    b.master     = &bM;
    b.instanceId = "1729958734001";
    b.masterId   = 100;
    bM.unitType  = 2;
    b.storage    = true;
    check("list: add second returns true", list.add(b));

    check("list: size is 2", list.size() == 2);

    const UnitInfoEntry* found = list.getObjectWithUserUnitID("1729958734000");
    check("list: getObjectWithUserUnitID returns entry", found != nullptr && found->masterId == 100);

    UnitMasterRow dupM = aM;
    UnitInfoEntry dup  = a;
    dup.master         = &dupM;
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

    // The material-class partition: a = pot (1), b = snapper (2) and in the warehouse; with two real units and
    // one unknown-master row the four counts partition every row that has a master (inside {0,1,2}).
    UnitMasterRow cM;
    UnitInfoEntry c;
    c.master     = &cM;
    c.instanceId = "1729958734002";
    c.masterId   = 101;
    cM.unitType  = 0;
    list.add(c);
    UnitMasterRow dM;
    UnitInfoEntry d;
    d.master     = &dM;
    d.instanceId = "1729958734003";
    d.masterId   = 102;
    dM.unitType  = 0;
    d.storage    = true;
    list.add(d);
    UnitMasterRow unknownM;
    UnitInfoEntry unknown;
    unknown.master     = &unknownM;  // masterId 0 is the host's "master == null": excluded from every partition
    unknown.instanceId = "1729958734004";
    unknownM.unitType  = 0;
    list.add(unknown);

    check("counts: normal (no storage filter) is the useType-0 rows with a master",
          list.getUnitTypeNormalCount(false) == 2);
    check("counts: normal excluding storage is one", list.getUnitTypeNormalCount(true) == 1);
    check("counts: other (no storage filter) is the two material rows", list.getUnitTypeOtherCount(false) == 2);
    check("counts: other excluding storage drops the warehouse row", list.getUnitTypeOtherCount(true) == 1);
    check("counts: warehouse normal is the one stored real unit", list.getWareHouseUnitTypeNormalCount() == 1);
    check("counts: warehouse other is the stored snapper", list.getWareHouseUnitTypeOtherCount() == 1);
    check("counts: the four counts PARTITION the rows that have a master",
          list.getUnitTypeNormalCount(true) + list.getUnitTypeOtherCount(true) +
                  list.getWareHouseUnitTypeNormalCount() + list.getWareHouseUnitTypeOtherCount() ==
              4);

    check("list: exist present agrees",
          list.exist("1729958734000") == (list.getObjectWithUserUnitID("1729958734000") != nullptr));
    check("list: exist absent agrees",
          list.exist("9999999999999") == (list.getObjectWithUserUnitID("9999999999999") != nullptr));

    // 18. SortFilter's read half: the unsigned index, the CLAMP, and the zero-dropping category list.
    {
        SortFilter f;
        f.setFilterIds({0, 7, 0, 9});
        check("filter: getFilter reads the id vector", f.getFilter(1) == 7 && f.getFilter(3) == 9);
        check("filter: an out-of-range index is 0, and a NEGATIVE one too (unsigned compare)",
              f.getFilter(4) == 0 && f.getFilter(-1) == 0);
        f.setType(5);
        check("filter: getType returns the stored type inside [lo, hi]", f.getType(0, 0x1c) == 5);
        f.setType(0x30);
        check("filter: getType CLAMPS an out-of-range type to lo", f.getType(0, 0x1c) == 0);
        f.setType(0x1c);
        check("filter: the range is HALF-OPEN -- type == hi clamps to lo", f.getType(0, 0x1c) == 0);
        f.setType(0x1b);
        check("filter: type just below hi is kept", f.getType(0, 0x1c) == 0x1b);
        check("filter: isAnyAppliedFilter is false with both flags clear",
              !f.isAnyAppliedFilter() && !f.isAppliedFilter() && !f.isAppliedCategoryFilter());
        f.setAppliedCategory(true);
        check("filter: either flag alone makes it applied", f.isAnyAppliedFilter());
        f.setCategoryIds({0, 2, 0, 3, 0});
        check("filter: getCategoryFilterList drops the ZERO entries",
              f.getCategoryFilterList() == std::vector<int>({2, 3}));
    }

    // 19. isUserCategoryFilter: the master's categories against the filter's, and the client's two early arms.
    {
        UnitInfoList l;
        SortFilter f;
        UnitMasterRow eM;
        UnitInfoEntry e;
        e.master           = &eM;
        e.instanceId       = "2000";
        e.masterId         = 7;
        eM.equipCategories = {5, 6};
        f.setCategoryIds({5, 6});
        check("category filter: covering every wanted category does NOT exclude", !l.isUserCategoryFilter(e, f));
        f.setCategoryIds({6, 9});
        check("category filter: one MISSING wanted category EXCLUDES", l.isUserCategoryFilter(e, f));
        f.setCategoryIds({0, 0});
        check("category filter: an all-zero list drops to empty, so nothing is excluded",
              !l.isUserCategoryFilter(e, f));
        f.setCategoryIds({5});
        UnitMasterRow unknownM;
        UnitInfoEntry unknown;
        unknown.master     = &unknownM;  // masterId 0 is the client's `getUnitMst() == null`
        unknown.instanceId = "2001";
        check("category filter: NO master excludes before anything is read", l.isUserCategoryFilter(unknown, f));
        UnitMasterRow bareM;
        UnitInfoEntry bare;
        bare.master     = &bareM;
        bare.instanceId = "2002";
        bare.masterId   = 8;  // known master, no categories
        check("category filter: a known master with no categories is excluded", l.isUserCategoryFilter(bare, f));
    }

    // 20. The composition REFUSES through a still-unported leaf/arm -- nullopt, never false (never a guess).
    {
        UnitInfoList l;
        SortFilter f;
        UnitMasterRow eM;
        UnitInfoEntry e;
        e.master     = &eM;
        e.instanceId = "3000";
        e.masterId   = 7;
        const auto a = l.isFilter(e, 1, f);
        const auto b = l.isMixFilter(e, 1, f);
        const auto c = l.isFilter(e, 0, f);
        check("composition: isFilter REFUSES (a leaf is still unported) -- nullopt, never false",
              !a.has_value() && !b.has_value() && !c.has_value());
    }

    // 21. isSystemFilter: the three bits we can answer, and a REFUSAL for every other bit.
    {
        UnitInfoList l;
        UnitMasterRow favM;
        UnitInfoEntry fav;
        fav.master            = &favM;
        fav.instanceId        = "4000";
        fav.masterId          = 9;
        fav.favorite          = 1;
        UnitMasterRow plainM  = favM;
        UnitInfoEntry plain   = fav;
        plain.master          = &plainM;
        plain.instanceId      = "4001";
        plain.favorite        = 0;
        UnitMasterRow storedM = plainM;
        UnitInfoEntry stored  = plain;
        stored.master         = &storedM;
        stored.instanceId     = "4002";
        stored.storage        = true;

        check("system filter: an EMPTY mask hides nothing", l.isSystemFilter(fav, 0, false, nullptr) == false);
        check("system filter: bit 2 hides a FAVOURITE", l.isSystemFilter(fav, 1 << 2, false, nullptr) == true);
        check("system filter: bit 2 leaves a non-favourite", l.isSystemFilter(plain, 1 << 2, false, nullptr) == false);
        check("system filter: bit 3 hides a NON-favourite", l.isSystemFilter(plain, 1 << 3, false, nullptr) == true);
        check("system filter: bit 3 leaves a favourite", l.isSystemFilter(fav, 1 << 3, false, nullptr) == false);
        check("system filter: bit 13 hides a stored unit", l.isSystemFilter(stored, 1 << 13, false, nullptr) == true);
        check("system filter: bit 13 leaves a roster unit", l.isSystemFilter(plain, 1 << 13, false, nullptr) == false);
        UnitMasterRow nonPartyM = plainM;
        UnitInfoEntry nonParty  = plain;
        nonParty.master         = &nonPartyM;
        nonParty.instanceId     = "4003";
        nonPartyM.joinParty     = 0;
        check("system filter: bit 6 hides a unit whose master cannot join a party",
              l.isSystemFilter(nonParty, 1 << 6, false, nullptr) == true);
        check("system filter: bit 6 leaves a party-usable unit",
              l.isSystemFilter(fav, 1 << 6, false, nullptr) == false);
        // bit 8 = "not party-usable AND not composable". isComposable: useType 0 -> true; 1 -> any trait; else false.
        check("isComposable: useType 0 is composable", UnitInfoList::isComposable(fav) == true);
        UnitMasterRow snapperM = nonPartyM;
        UnitInfoEntry snapper  = nonParty;
        snapper.master         = &snapperM;
        snapperM.unitType      = 2;
        check("isComposable: useType 2 is NOT", UnitInfoList::isComposable(snapper) == false);
        UnitMasterRow potM = snapperM;
        UnitInfoEntry pot  = snapper;
        pot.master         = &potM;
        potM.unitType      = 1;  // a pot with no traits set yet
        check("isComposable: a USE TYPE 1 unit with no trait is not", UnitInfoList::isComposable(pot) == false);
        check("system filter: bit 8 hides it (not party-usable, not composable)",
              l.isSystemFilter(pot, 1 << 8, false, nullptr) == true);
        potM.adjustParamUp[0] = 20;
        check("isComposable: a param-up count makes it composable", UnitInfoList::isComposable(pot) == true);
        check("system filter: bit 8 now leaves it", l.isSystemFilter(pot, 1 << 8, false, nullptr) == false);
        UnitMasterRow roleNineM = snapperM;
        UnitInfoEntry roleNine  = snapper;
        roleNine.master         = &roleNineM;
        roleNineM.unitType      = 1;
        roleNineM.roleIds       = {3, 9};
        check("isComposable: role 9 (+0x1c0 vector) makes it composable", UnitInfoList::isComposable(roleNine) == true);
        UnitMasterRow lbUpM  = snapperM;
        UnitInfoEntry lbUp   = snapper;
        lbUp.master          = &lbUpM;
        lbUpM.unitType       = 1;
        lbUpM.adjustMixLbExp = 1;
        check("isComposable: adjustMixLbExp > 0 makes it composable", UnitInfoList::isComposable(lbUp) == true);
        check("system filter: a party-usable unit ignores bit 8",
              l.isSystemFilter(fav, 1 << 8, false, nullptr) == false);
        TestStores inDeck;
        inDeck.deck = true;
        TestStores notInDeck;
        notInDeck.deck = false;
        TestStores unknownDeck;  // the caller did not supply the fact
        check("system filter: bit 4 hides a unit in the current deck",
              l.isSystemFilter(fav, 1 << 4, false, &inDeck) == true);
        check("system filter: bit 4 leaves a unit outside it",
              l.isSystemFilter(fav, 1 << 4, false, &notInDeck) == false);
        check("system filter: bit 4 REFUSES when the deck fact is absent",
              !l.isSystemFilter(fav, 1 << 4, false, &unknownDeck).has_value());
        check("system filter: bits 10/12 still REFUSE (one deck projected, the client scans types 0..11)",
              !l.isSystemFilter(fav, 1 << 10, false, &inDeck).has_value() &&
                  !l.isSystemFilter(fav, 1 << 12, false, &inDeck).has_value());
        check("system filter: an UNPORTED bit REFUSES (bit 9, the alliance)",
              !l.isSystemFilter(plain, 1 << 4, false, nullptr).has_value());
        check("system filter: a known bit plus an unported one still refuses",
              !l.isSystemFilter(fav, (1 << 2) | (1 << 9), false, nullptr).has_value());
        check("system filter: the sell-scan flag does not change a known bit",
              l.isSystemFilter(fav, 1 << 2, true, nullptr) == l.isSystemFilter(fav, 1 << 2, false, nullptr));
    }

    // 22. isUserFilter: the dispatch (indexes, the skip, 0 = not applied) and the two ported arms.
    {
        SortFilter f;
        UnitMasterRow eM;
        UnitInfoEntry e;
        e.master = &eM;
        e.level  = 30;
        eM.maxLv = 30;
        f.setFilterValue(6, 1);  // want max level
        check("isUserFilter: a max-level unit satisfies index 6", UnitInfoList::isUserFilter(e, f, nullptr) == false);
        UnitMasterRow lowM = eM;
        UnitInfoEntry low  = e;
        low.master         = &lowM;
        low.level          = 29;
        check("isUserFilter: a non-max unit is EXCLUDED by index 6",
              UnitInfoList::isUserFilter(low, f, nullptr) == true);
        SortFilter f2;
        f2.setFilterValue(6, 2);  // want not-max
        check("isUserFilter: bit 1 wants NOT max level (satisfied)",
              UnitInfoList::isUserFilter(low, f2, nullptr) == false);
        check("isUserFilter: bit 1 excludes a max-level unit", UnitInfoList::isUserFilter(e, f2, nullptr) == true);
        SortFilter f3;
        f3.setFilterValue(7, 1);  // index 7 carries the same predicate
        check("isUserFilter: index 7 shares isMaxLv", UnitInfoList::isUserFilter(e, f3, nullptr) == false);
        SortFilter none;
        check("isUserFilter: nothing applied excludes nobody", UnitInfoList::isUserFilter(low, none, nullptr) == false);
        SortFilter skipped;
        skipped.setFilterValue(0x11, 1);  // the client skips this index outright
        check("isUserFilter: index 0x11 is skipped, not filtered",
              UnitInfoList::isUserFilter(low, skipped, nullptr) == false);
        SortFilter unported;
        unported.setFilterValue(4, 1);  // isParamBoost, unported
        check("isUserFilter: an UNPORTED applied arm REFUSES",
              !UnitInfoList::isUserFilter(low, unported, nullptr).has_value());
        SortFilter mixed;  // a ported arm first, an unported one after it
        mixed.setFilterValue(6, 2);
        mixed.setFilterValue(4, 1);
        check("isUserFilter: a satisfied ported arm plus an unported one still refuses",
              !UnitInfoList::isUserFilter(low, mixed, nullptr).has_value());
    }

    // 23. isUserFilter arms 0 (rarity ladder) and 5 (isEquipedItem, a supplied fact).
    {
        UnitMasterRow eM;
        UnitInfoEntry e;
        e.master  = &eM;
        eM.rarity = 5;
        SortFilter f;
        f.setFilterValue(0, 0x10);  // bit 4 -> rarity 5
        check("isUserFilter arm 0: bit 4 matches rarity 5", UnitInfoList::isUserFilter(e, f, nullptr) == false);
        SortFilter f2;
        f2.setFilterValue(0, 0x20);  // bit 5 -> rarity 6
        check("isUserFilter arm 0: bit 5 excludes rarity 5", UnitInfoList::isUserFilter(e, f2, nullptr) == true);
        UnitMasterRow nvM = eM;
        UnitInfoEntry nv  = e;
        nv.master         = &nvM;
        nvM.rarity        = 7;
        nvM.nvType        = 1;  // NV: also NeoVision
        SortFilter f3;
        f3.setFilterValue(0, 0x80);  // bit 7 -> isNv
        check("isUserFilter arm 0: bit 7 matches an NV unit", UnitInfoList::isUserFilter(nv, f3, nullptr) == false);
        SortFilter f4;
        f4.setFilterValue(0, 0x100);  // bit 8 -> isNvp
        check("isUserFilter arm 0: bit 8 excludes an NV unit", UnitInfoList::isUserFilter(nv, f4, nullptr) == true);
        SortFilter f5;
        f5.setFilterValue(0, 0x40);  // bit 6 -> NeoVision (nvType 1|2)
        check("isUserFilter arm 0: bit 6 matches NeoVision", UnitInfoList::isUserFilter(nv, f5, nullptr) == false);
        check("isUserFilter arm 0: rarity 7 bits do not fire below rarity 7",
              UnitInfoList::isUserFilter(e, f5, nullptr) == true);
        // The exit the audit asked about: bit 8 IS set, rarity IS 7, and isNvp is FALSE. The client reaches
        // 0x1d86374 with w25 already 1 (0x1d853a0), so the answer is EXCLUDED, not "not satisfied".
        UnitMasterRow nvOtherM = eM;
        UnitInfoEntry nvOther  = e;
        nvOther.master         = &nvOtherM;
        nvOtherM.rarity        = 7;
        nvOtherM.nvType        = 3;  // neither NV(1) nor NVP(2)
        check("isUserFilter arm 0: bit 8 with rarity 7 and nvType 3 is EXCLUDED",
              UnitInfoList::isUserFilter(nvOther, f4, nullptr) == true);
        check("isUserFilter arm 0: bit 8 with rarity 7 and nvType 3 fails bit 6 too",
              UnitInfoList::isUserFilter(nvOther, f5, nullptr) == true);
        TestStores equipped;
        equipped.equipped = true;
        SortFilter f6;
        f6.setFilterValue(5, 1);  // bit 0 -> equipped
        check("isUserFilter arm 5: bit 0 matches an equipped unit",
              UnitInfoList::isUserFilter(e, f6, &equipped) == false);
        TestStores notEquipped;
        notEquipped.equipped = false;
        check("isUserFilter arm 5: bit 0 excludes an unequipped unit",
              UnitInfoList::isUserFilter(e, f6, &notEquipped) == true);
        SortFilter f7;
        f7.setFilterValue(5, 2);  // bit 1 -> not equipped
        check("isUserFilter arm 5: bit 1 wants NOT equipped", UnitInfoList::isUserFilter(e, f7, &notEquipped) == false);
        check("isUserFilter arm 5: REFUSES when the equip fact is absent",
              !UnitInfoList::isUserFilter(e, f6, nullptr).has_value());
    }

    // 24. isUserFilter arm 8: value bit i -> the equip-category bit in the client's table.
    {
        UnitMasterRow eM;
        UnitInfoEntry e;
        e.master           = &eM;
        eM.equipCategories = {1, 2, 3, 9, 15, 30, 31, 40, 41, 50, 51, 52, 60};  // Rain's own list
        SortFilter f;
        f.setFilterValue(8, 1 << 0);  // value bit 0 -> category id 1
        check("isUserFilter arm 8: bit 0 matches category 1", UnitInfoList::isUserFilter(e, f, nullptr) == false);
        SortFilter f2;
        f2.setFilterValue(8, 1 << 15);  // bit 15 -> id 16, which Rain does NOT have
        check("isUserFilter arm 8: bit 15 asks id 16 and is excluded",
              UnitInfoList::isUserFilter(e, f2, nullptr) == true);
        SortFilter f3;
        f3.setFilterValue(8, 1 << 16);  // bit 16 -> id 30 (the table's 0x1e)
        check("isUserFilter arm 8: bit 16 asks id 30", UnitInfoList::isUserFilter(e, f3, nullptr) == false);
        SortFilter f4;
        f4.setFilterValue(8, 1 << 17);  // bit 17 -> id 31
        check("isUserFilter arm 8: bit 17 asks id 31", UnitInfoList::isUserFilter(e, f4, nullptr) == false);
        SortFilter f5;
        f5.setFilterValue(8, 1 << 19);  // bit 19 -> id 41
        check("isUserFilter arm 8: bit 19 asks id 41", UnitInfoList::isUserFilter(e, f5, nullptr) == false);
        SortFilter f6;
        f6.setFilterValue(8, 1 << 23);  // bit 23 -> id 53, absent
        check("isUserFilter arm 8: bit 23 asks id 53 and is excluded",
              UnitInfoList::isUserFilter(e, f6, nullptr) == true);
        SortFilter f7;
        f7.setFilterValue(8, (1 << 0) | (1 << 23));  // one match is enough
        check("isUserFilter arm 8: one matching bit among several satisfies",
              UnitInfoList::isUserFilter(e, f7, nullptr) == false);
    }

    // 25. isUserFilter arm 20: series bits 0..5 -> the series rarity 1..6.
    {
        UnitMasterRow eM;
        UnitInfoEntry e;
        e.master        = &eM;
        eM.seriesRarity = 5;
        SortFilter f;
        f.setFilterValue(20, 1 << 4);  // bit 4 -> 5
        check("isUserFilter arm 20: bit 4 matches a series rarity of 5",
              UnitInfoList::isUserFilter(e, f, nullptr) == false);
        SortFilter f2;
        f2.setFilterValue(20, 1 << 5);  // bit 5 -> 6
        check("isUserFilter arm 20: bit 5 excludes a series rarity of 5",
              UnitInfoList::isUserFilter(e, f2, nullptr) == true);
        UnitMasterRow allNvM;
        UnitInfoEntry allNv;
        allNv.master        = &allNvM;
        allNvM.seriesRarity = 6;  // a series whose members are all NeoVision
        check("isUserFilter arm 20: an all-NV series reads 6 and matches bit 5",
              UnitInfoList::isUserFilter(allNv, f2, nullptr) == false);
        SortFilter f3;
        f3.setFilterValue(20, 1 << 6);  // outside this arm's ladder
        check("isUserFilter arm 20: bit 6 is outside the ladder (excluded)",
              UnitInfoList::isUserFilter(e, f3, nullptr) == true);
        // A non-NeoVision RARITY-7 series (28 units in the corpus): the accumulator holds 7, which no bit of the
        // 1..6 ladder matches -- so it is excluded by every value of this arm, as the client's compares do.
        UnitMasterRow sevenM;
        UnitInfoEntry seven;
        seven.master        = &sevenM;
        sevenM.seriesRarity = 7;
        SortFilter f4;
        f4.setFilterValue(20, (1 << 5) | (1 << 4));
        check("isUserFilter arm 20: a series rarity of 7 matches no bit",
              UnitInfoList::isUserFilter(seven, f4, nullptr) == true);
        // The corner the audit named: an NV member listed FIRST seeds 6, so a later non-NV 7-star cannot lower it.
        // The derivation replays that state machine; the value is 6, so bit 5 matches.
        UnitMasterRow nvFirstM;
        UnitInfoEntry nvFirst;
        nvFirst.master        = &nvFirstM;
        nvFirstM.seriesRarity = 6;
        check("isUserFilter arm 20: an NV-first series seeds 6 and matches bit 5",
              UnitInfoList::isUserFilter(nvFirst, f2, nullptr) == false);
    }

    // 26. isUserFilter arm 12: the THIRD magic type's level, bits 0..7 -> levels 1..8.
    {
        UnitMasterRow eM;
        UnitInfoEntry e;
        e.master       = &eM;
        eM.magicLevels = {0, 8, 5, 0};  // Dark Fina's shape in slot 1, ours in slot 2
        SortFilter f;
        f.setFilterValue(12, 1 << 4);  // bit 4 -> level 5
        check("isUserFilter arm 12: bit 4 matches level 5", UnitInfoList::isUserFilter(e, f, nullptr) == false);
        SortFilter f2;
        f2.setFilterValue(12, 1 << 7);  // bit 7 -> level 8
        check("isUserFilter arm 12: bit 7 excludes level 5", UnitInfoList::isUserFilter(e, f2, nullptr) == true);
        UnitMasterRow unusedM;
        UnitInfoEntry unused;
        unused.master       = &unusedM;
        unusedM.magicLevels = {1, 2, 0, 0};  // Rain: the third type is unusable
        check("isUserFilter arm 12: a 0 slot matches no level", UnitInfoList::isUserFilter(unused, f, nullptr) == true);
        UnitMasterRow nineM;
        UnitInfoEntry nine;
        nine.master       = &nineM;
        nineM.magicLevels = {0, 0, 9, 0};  // level 9 exists in the data (155 rows) but the ladder stops at 8
        check("isUserFilter arm 12: level 9 is outside the ladder",
              UnitInfoList::isUserFilter(nine, f2, nullptr) == true);
    }

    // 27. isUserFilter arm 24: leader skill, bits 0/1.
    {
        UnitMasterRow eM;
        UnitInfoEntry e;
        e.master         = &eM;
        eM.leaderSkillId = 10000205;
        SortFilter f;
        f.setFilterValue(24, 1);  // bit 0 -> has a leader skill
        check("isUserFilter arm 24: bit 0 matches a leader-skill unit",
              UnitInfoList::isUserFilter(e, f, nullptr) == false);
        UnitMasterRow plainM;
        UnitInfoEntry plain;
        plain.master = &plainM;
        check("isUserFilter arm 24: bit 0 excludes a unit without one",
              UnitInfoList::isUserFilter(plain, f, nullptr) == true);
        SortFilter f2;
        f2.setFilterValue(24, 2);  // bit 1 -> has none
        check("isUserFilter arm 24: bit 1 wants a unit without one",
              UnitInfoList::isUserFilter(plain, f2, nullptr) == false);
        check("isUserFilter arm 24: bit 1 excludes a leader-skill unit",
              UnitInfoList::isUserFilter(e, f2, nullptr) == true);
    }

    // 28. isUserFilter arm 4: param boost, a SUPPLIED fact (Ext is save/wire state, not projected).
    {
        UnitMasterRow eM;
        UnitInfoEntry e;
        e.master = &eM;
        SortFilter f;
        f.setFilterValue(4, 1);  // bit 0 -> has a param boost
        TestStores boost;
        boost.paramBoost = true;
        check("isUserFilter arm 4: bit 0 matches a boosted unit", UnitInfoList::isUserFilter(e, f, &boost) == false);
        TestStores plain;
        plain.paramBoost = false;
        check("isUserFilter arm 4: bit 0 excludes an unboosted unit", UnitInfoList::isUserFilter(e, f, &plain) == true);
        SortFilter f2;
        f2.setFilterValue(4, 2);  // bit 1 -> has none
        check("isUserFilter arm 4: bit 1 wants an unboosted unit", UnitInfoList::isUserFilter(e, f2, &plain) == false);
        check("isUserFilter arm 4: REFUSES when the fact is absent",
              !UnitInfoList::isUserFilter(e, f, nullptr).has_value());
        // the same call with the OTHER fact set must not be mistaken for this one (the API foot-gun)
        TestStores wrongMember;
        wrongMember.deck = true;
        check("isUserFilter arm 4: a fact object carrying only the deck bit still refuses",
              !UnitInfoList::isUserFilter(e, f, &wrongMember).has_value());
    }

    // 29. The seam the refactor exposes: a null master is the client's `cbz x0` in isUserFilter's prologue,
    // which jumps to TRUE (excluded) -- and for the SYSTEM mask a null master refuses instead of guessing.
    {
        UnitInfoEntry orphan;  // master == nullptr
        orphan.instanceId = "5000";
        orphan.masterId   = 0;
        SortFilter f;
        f.setFilterValue(24, 1);
        check("seam: a null master EXCLUDES under isUserFilter",
              UnitInfoList::isUserFilter(orphan, f, nullptr) == true);
        UnitInfoList l;
        check("seam: a null master REFUSES the master-backed system bits",
              !l.isSystemFilter(orphan, 1 << 6, false, nullptr).has_value());
        // A store wired but silent answers nothing either -- tested on an entry that HAS a master, so the
        // null-master precheck does not short-circuit first.
        UnitMasterRow knownM;
        UnitInfoEntry known;
        known.master = &knownM;
        SortFilter f5;
        f5.setFilterValue(5, 1);  // the equipped arm, which asks the store
        TestStores silent;
        check("seam: a silent store refuses a store-backed arm",
              !UnitInfoList::isUserFilter(known, f5, &silent).has_value());
    }

    // 30. The affinity entry parser (a draft from the local fast model, gated here). Field order is disassembly:
    // v0/v1/v2/v3/v6 -> itemType/itemId/itemNum/needPoint/mixPoint, v4 and v5 dropped.
    {
        const UnitAffinityInfo row1 = parseAffinityInfo("21:303002800:1:1000:10:30:50");
        check("affinity: row 1 maps v0/v1/v2/v3/v6", row1.itemType == 21 && row1.itemId == 303002800 &&
                                                         row1.itemNum == 1 && row1.needPoint == 1000 &&
                                                         row1.mixPoint == 50 && !row1.isSuperTrust);
        const UnitAffinityInfo row2 = parseAffinityInfo("21:408003400:1:1000:0:0:500");
        check("affinity: row 2 maps the seventh field to mixPoint", row2.needPoint == 1000 && row2.mixPoint == 500);
        const UnitAffinityInfo empty = parseAffinityInfo("");
        check("affinity: an empty string is all zero", empty.itemType == 0 && empty.itemId == 0 && empty.itemNum == 0 &&
                                                           empty.needPoint == 0 && empty.mixPoint == 0 &&
                                                           !empty.isSuperTrust);
        const UnitAffinityInfo shortRow = parseAffinityInfo("21:303002800:1");
        check("affinity: prefix fields store as given (the ctor's guarded stores)",
              shortRow.itemType == 21 && shortRow.itemId == 303002800 && shortRow.itemNum == 1 &&
                  shortRow.needPoint == 0 && shortRow.mixPoint == 0);
        const UnitAffinityInfo bad = parseAffinityInfo("21:abc:1:1000:10:30:50");
        check("affinity: a non-numeric field is 0 and does not throw",
              bad.itemType == 21 && bad.itemId == 0 && bad.needPoint == 1000 && bad.mixPoint == 50);
        const UnitAffinityInfo dropped = parseAffinityInfo("21:303002800:1:1000:777:888:50");
        check("affinity: v4 and v5 are dropped", dropped.needPoint == 1000 && dropped.mixPoint == 50);
        const UnitAffinityInfo partial = parseAffinityInfo("21:12abc:1:1000:10:30:50");
        check("affinity: a partially numeric field is 0, not truncated", partial.itemId == 0);
    }

    // 31. isUserFilter arms 18 (bonds master for slot 1) and 19 (special reward / super trust).
    {
        UnitMasterRow m;
        m.affinityType = 3;
        UnitAffinityInfo entry;
        entry.itemType  = 21;  // a normal entry (not 0x46, not 0x47)
        entry.needPoint = 1000;
        m.affinity.push_back(entry);  // slot 0
        m.affinity.push_back(entry);  // slot 1
        UnitInfoEntry e;
        e.master = &m;
        SortFilter f;
        f.setFilterValue(18, 1);  // bit 0: meets the threshold
        TestStores over;
        over.mixTrust = 1500;
        check("isUserFilter arm 18: trust above needPoint satisfies bit 0",
              UnitInfoList::isUserFilter(e, f, &over) == false);
        TestStores under;
        under.mixTrust = 500;
        check("isUserFilter arm 18: trust below needPoint is EXCLUDED by bit 0",
              UnitInfoList::isUserFilter(e, f, &under) == true);
        SortFilter f2;
        f2.setFilterValue(18, 2);  // bit 1: below the threshold
        check("isUserFilter arm 18: bit 1 wants the unit below", UnitInfoList::isUserFilter(e, f2, &under) == false);
        check("isUserFilter arm 18: bit 1 excludes the unit above", UnitInfoList::isUserFilter(e, f2, &over) == true);
        TestStores silent;
        check("isUserFilter arm 18: no trust answer REFUSES", !UnitInfoList::isUserFilter(e, f, &silent).has_value());
        check("isUserFilter arm 18: a null store REFUSES", !UnitInfoList::isUserFilter(e, f, nullptr).has_value());

        // Arm 19: bit 1 = specialReward OR (super-trust off, or affinityType 3), else pure-NV; bit 0 = the negation.
        SortFilter f19;
        f19.setFilterValue(19, 2);
        TestStores plain19;
        plain19.specialReward = false;
        plain19.superTrust    = true;
        plain19.nvSublimation = false;
        check("isUserFilter arm 19: affinityType 3 satisfies bit 1",
              UnitInfoList::isUserFilter(e, f19, &plain19) == false);
        m.affinityType = 0;  // not 3
        m.nvType       = 1;  // NV and not sublimated -> pure
        check("isUserFilter arm 19: a pure-NV unit satisfies bit 1",
              UnitInfoList::isUserFilter(e, f19, &plain19) == false);
        plain19.nvSublimation = true;  // no longer pure
        check("isUserFilter arm 19: a sublimated NV unit fails bit 1",
              UnitInfoList::isUserFilter(e, f19, &plain19) == true);
        plain19.superTrust = false;  // super-trust disabled -> w0 = 1 -> eligible regardless
        check("isUserFilter arm 19: super-trust disabled makes bit 1 match",
              UnitInfoList::isUserFilter(e, f19, &plain19) == false);
    }

    // 32. The magic-type family (arms 10/11/12/13 = slots 0..3) and the material-class ladder (arm 14).
    {
        UnitMasterRow m;
        m.magicLevels = {4, 8, 0, 7};  // white 4, black 8, green unusable, blue 7
        m.unitType    = 0;             // a real unit
        UnitInfoEntry e;
        e.master = &m;
        SortFilter a10;
        a10.setFilterValue(10, 1 << 3);  // slot 0 wants level 4
        check("arm 10 (magic slot 0): bit 3 matches level 4", UnitInfoList::isUserFilter(e, a10, nullptr) == false);
        SortFilter a11;
        a11.setFilterValue(11, 1 << 7);  // slot 1 wants level 8
        check("arm 11 (magic slot 1): bit 7 matches level 8", UnitInfoList::isUserFilter(e, a11, nullptr) == false);
        SortFilter a12;
        a12.setFilterValue(12, 1 << 0);  // slot 2 is 0 -> nothing matches
        check("arm 12 (magic slot 2): an unusable slot matches no bit",
              UnitInfoList::isUserFilter(e, a12, nullptr) == true);
        SortFilter a13;
        a13.setFilterValue(13, 1 << 6);  // slot 3 wants level 7
        check("arm 13 (magic slot 3): bit 6 matches level 7", UnitInfoList::isUserFilter(e, a13, nullptr) == false);
        check("arm 13: the other three arms ignore slot 3's value",
              UnitInfoList::isUserFilter(e, a12, nullptr) == true);
        SortFilter a14;
        a14.setFilterValue(14, 1);  // bit 0 -> real unit
        check("arm 14 (material class): bit 0 matches a real unit",
              UnitInfoList::isUserFilter(e, a14, nullptr) == false);
        m.unitType = 1;  // a pot
        check("arm 14: a pot fails bit 0", UnitInfoList::isUserFilter(e, a14, nullptr) == true);
        SortFilter a14pot;
        a14pot.setFilterValue(14, 4);  // bit 2 -> pot
        check("arm 14: bit 2 matches a pot", UnitInfoList::isUserFilter(e, a14pot, nullptr) == false);
        m.unitType = 2;  // a snapper
        SortFilter a14snap;
        a14snap.setFilterValue(14, 2);  // bit 1 -> snapper
        check("arm 14: bit 1 matches a snapper", UnitInfoList::isUserFilter(e, a14snap, nullptr) == false);
        check("arm 14: a snapper fails the pot bit", UnitInfoList::isUserFilter(e, a14pot, nullptr) == true);
    }

    // 33. The class-up ladder (arm 25). A match KEEPS; bit 2 refuses because its subsystem is unported.
    {
        UnitMasterRow m;
        m.has7StarClassUp   = true;
        m.hasNvShiftClassUp = false;
        UnitInfoEntry e;
        e.master = &m;
        SortFilter a;
        a.setFilterValue(25, 1);  // bit 0 -> the 7-star row
        check("arm 25: an unwired row refuses instead of excluding",
              !UnitInfoList::isUserFilter(e, a, nullptr).has_value());
        m.classUpKnown = true;  // the loader has seen the columns
        check("arm 25: bit 0 keeps a unit with a 7-star class-up row",
              UnitInfoList::isUserFilter(e, a, nullptr) == false);
        a.setFilterValue(25, 2);  // bit 1 -> the NV-shift row
        check("arm 25: bit 1 excludes a unit with no NV-shift row", UnitInfoList::isUserFilter(e, a, nullptr) == true);
        m.hasNvShiftClassUp = true;
        check("arm 25: bit 1 keeps it once the shift row exists", UnitInfoList::isUserFilter(e, a, nullptr) == false);
        a.setFilterValue(25, 4);  // bit 2 -> exbonus, unported
        check("arm 25: bit 2 refuses rather than guessing", !UnitInfoList::isUserFilter(e, a, nullptr).has_value());
        a.setFilterValue(25, 3);  // both known bits, either may satisfy
        check("arm 25: two set bits are an OR, not an AND", UnitInfoList::isUserFilter(e, a, nullptr) == false);
        m.has7StarClassUp = false;
        a.setFilterValue(25, 5);  // bit 0 misses, then bit 2 is reached -> refuse
        check("arm 25: a matched bit short-circuits before the unported one",
              !UnitInfoList::isUserFilter(e, a, nullptr).has_value());
        a.setFilterValue(25, 4);
        check("arm 25: bit 2 alone still refuses", !UnitInfoList::isUserFilter(e, a, nullptr).has_value());
    }

    // 34. The converter: UnitIdentity -> UnitMasterRow (HostData) -- the step that makes arm 25 live.
    {
        UnitIdentity id;
        id.found             = true;
        id.rarity            = 5;
        id.nvType            = 1;
        id.useType           = 0;
        id.joinParty         = 0;
        id.adjustParamUp     = "1,0,-2,0,0,3";
        id.adjustMixLbExp    = 3000;
        id.affinityType      = 3;
        id.affinityInfo      = "21:303002800:1:1000:10:30:50";
        id.affinityInfo2     = "21:408003400:1:1000:0:0:500";
        id.seriesRarity      = 5;
        id.magicLevels       = {1, 2, 0, 0};
        id.leaderSkillId     = 9001;
        id.has7StarClassUp   = true;
        id.hasNvShiftClassUp = true;
        id.classUpKnown      = true;
        id.equipCategories   = "1,2,3,9,15";
        id.roleIds           = "3,9,0,7";
        id.maxLv             = 100;
        const auto row       = toUnitMasterRow(100000102, id);
        check("converter: a found identity converts", row.has_value());
        check("converter: unitId is the caller's lookup key", row && row->unitId == 100000102);
        check("converter: unitType is useType renamed", row && row->unitType == 0);
        check("converter: scalars copy (rarity/nv/join/maxLv)",
              row && row->rarity == 5 && row->nvType == 1 && row->joinParty == 0 && row->maxLv == 100);
        check("converter: composed scalars copy (affinity/mix/leader/series)",
              row && row->affinityType == 3 && row->adjustMixLbExp == 3000 && row->leaderSkillId == 9001 &&
                  row->seriesRarity == 5);
        check("converter: magic levels copy", row && row->magicLevels == id.magicLevels);
        check("converter: adjustParamUp CSV parses, sign kept",
              row && row->adjustParamUp == std::array<int, 6>{1, 0, -2, 0, 0, 3});
        check("converter: equip categories decode to ids",
              row && row->equipCategories == std::vector<int>{1, 2, 3, 9, 15});
        check("converter: role ids drop <1 and cap at 3", row && row->roleIds == std::vector<int>{3, 9, 7});
        UnitIdentity manyRoles = id;
        manyRoles.roleIds      = "3,9,7,5";
        const auto rolesRow    = toUnitMasterRow(12, manyRoles);
        check("converter: role ids stop at three entries", rolesRow && rolesRow->roleIds == std::vector<int>{3, 9, 7});
        check("converter: affinity slots parse in order",
              row && row->affinity.size() == 2 && row->affinity[0].itemId == 303002800 &&
                  row->affinity[0].mixPoint == 50 && row->affinity[1].mixPoint == 500);
        check("converter: class-up flags and known ride through",
              row && row->has7StarClassUp && row->hasNvShiftClassUp && row->classUpKnown);

        check("converter: an unfound identity refuses", !toUnitMasterRow(1, UnitIdentity{}).has_value());
        UnitIdentity ghost = id;
        ghost.found        = false;  // maxLv stays 100: only the !found branch can refuse this
        check("converter: unfound refuses even with a maxLv", !toUnitMasterRow(9, ghost).has_value());
        UnitIdentity noMax = id;
        noMax.maxLv        = 0;
        check("converter: no maxLv column refuses (isMaxLv poison)", !toUnitMasterRow(2, noMax).has_value());

        UnitIdentity wide   = id;
        wide.rarity         = 300;  // atoi -> strb: the client stores the low byte
        wide.useType        = 257;
        wide.joinParty      = 511;
        wide.adjustParamMax = 300;
        wide.affinityType   = 259;
        const auto wideRow  = toUnitMasterRow(3, wide);
        check("converter: byte scalars truncate as the strb stores them",
              wideRow && wideRow->rarity == 44 && wideRow->unitType == 1 && wideRow->joinParty == 255 &&
                  wideRow->adjustParamMax == 44 && wideRow->affinityType == 3);
        UnitIdentity seam = id;
        seam.maxLv        = 256;  // truncates to the poison byte 0: refuse on the stored value
        check("converter: maxLv 256 refuses (truncates to byte 0)", !toUnitMasterRow(10, seam).has_value());
        seam.maxLv         = -1;
        const auto seamRow = toUnitMasterRow(11, seam);
        check("converter: maxLv -1 stores byte 255 and converts", seamRow && seamRow->maxLv == 255);

        UnitIdentity empty;
        empty.found         = true;
        empty.maxLv         = 1;
        const auto emptyRow = toUnitMasterRow(4, empty);
        check("converter: empty CSVs give zeros and empty lists",
              emptyRow && emptyRow->adjustParamUp == std::array<int, 6>{} && emptyRow->equipCategories.empty() &&
                  emptyRow->roleIds.empty());
        check("converter: empty affinity strings give two null slots", emptyRow && emptyRow->affinity.size() == 2 &&
                                                                           emptyRow->affinity[0].itemType == 0 &&
                                                                           emptyRow->affinity[1].itemType == 0);

        // isValidData's table (the whole-function port above): 0x47 always; 0x46 by the tail; else > 0 ids.
        check("affinity validity: a normal entry is valid", isValidAffinityInfo(parseAffinityInfo(id.affinityInfo)));
        check("affinity validity: itemId 0 is invalid",
              !isValidAffinityInfo(parseAffinityInfo("21:0:1:1000:10:30:50")));
        check("affinity validity: itemType 0x46 is valid with zero ids",
              isValidAffinityInfo(parseAffinityInfo("70:0:0:1000:10:30:50")));
        check("affinity validity: itemNum 0 is invalid",
              !isValidAffinityInfo(parseAffinityInfo("21:5:0:1000:10:30:50")));
        check("affinity validity: itemType 0x47 is always valid",
              isValidAffinityInfo(parseAffinityInfo("71:0:0:0:0:0:0")));
        UnitIdentity badAff = id;
        badAff.affinityInfo = "21:0:1:1000:10:30:50";  // parses, but isValidData destroys it client-side
        const auto badRow   = toUnitMasterRow(5, badAff);
        check("converter: an invalid slot 0 nulls both slots (the gate)",
              badRow && badRow->affinity[0].itemType == 0 && badRow->affinity[1].itemType == 0);
        UnitIdentity prefix  = id;
        prefix.affinityInfo  = "21:303002800:1";  // three fields: the ctor stores them, validity passes
        const auto prefixRow = toUnitMasterRow(13, prefix);
        check("converter: a prefix affinity string keeps its given fields",
              prefixRow && prefixRow->affinity[0].itemType == 21 && prefixRow->affinity[0].itemNum == 1 &&
                  prefixRow->affinity[0].needPoint == 0 && prefixRow->affinity[0].mixPoint == 0);

        // The point of the exercise: arm 25 answers from a converted row, and still refuses unwired.
        UnitInfoEntry e;
        e.master = row ? &*row : nullptr;
        SortFilter a25;
        a25.setFilterValue(25, 1);
        check("converter: arm 25 keeps a converted 7-star class-up row",
              row && UnitInfoList::isUserFilter(e, a25, nullptr) == false);
        UnitIdentity unwired  = id;
        unwired.classUpKnown  = false;
        const auto unwiredRow = toUnitMasterRow(6, unwired);
        UnitInfoEntry e2;
        e2.master = unwiredRow ? &*unwiredRow : nullptr;
        check("converter: arm 25 still refuses when the columns never arrived",
              unwiredRow && !UnitInfoList::isUserFilter(e2, a25, nullptr).has_value());

        // And isComposable reads the converted traits, not defaults.
        UnitIdentity pot;
        pot.found         = true;
        pot.maxLv         = 1;
        pot.useType       = 1;
        pot.adjustParamUp = "0,0,0,0,0,3";
        const auto potRow = toUnitMasterRow(7, pot);
        UnitInfoEntry pe;
        pe.master = potRow ? &*potRow : nullptr;
        check("converter: a pot's param-up count makes it composable", potRow && UnitInfoList::isComposable(pe));
        pot.adjustParamUp  = "0,0,0,0,0,0";
        pot.roleIds        = "9";
        const auto potRow2 = toUnitMasterRow(8, pot);
        UnitInfoEntry pe2;
        pe2.master = potRow2 ? &*potRow2 : nullptr;
        check("converter: a pot's role id 9 makes it composable", potRow2 && UnitInfoList::isComposable(pe2));

        // The Swift re-audit's NEW-1/NEW-2: isBondsMaster's affinityType-2 path A, and slot 1's gate.
        UnitIdentity gate  = id;
        gate.affinityInfo  = "";
        gate.affinityInfo2 = "21:408003400:1:1000:0:0:500";
        const auto gateRow = toUnitMasterRow(14, gate);
        check("converter: slot 1 reads null when slot 0 is null (getAffinityInfo gate)",
              gateRow && gateRow->affinity[1].itemType == 0);
        SortFilter a18;
        a18.setFilterValue(18, 1);
        TestStores trustOver;
        trustOver.trust = 1500;
        UnitInfoEntry ge;
        ge.master = gateRow ? &*gateRow : nullptr;
        check("arm 18: a gated slot 1 cannot bond", gateRow && UnitInfoList::isUserFilter(ge, a18, &trustOver) == true);
        UnitIdentity two  = id;
        two.affinityType  = 2;
        const auto twoRow = toUnitMasterRow(15, two);
        UnitInfoEntry te;
        te.master = twoRow ? &*twoRow : nullptr;
        check("arm 18: affinityType 2 bonds when trust meets needPoint (path A)",
              twoRow && UnitInfoList::isUserFilter(te, a18, &trustOver) == false);
        TestStores trustUnder;
        trustUnder.trust = 500;
        check("arm 18: affinityType 2 excludes when trust falls short",
              twoRow && UnitInfoList::isUserFilter(te, a18, &trustUnder) == true);
        UnitIdentity blank  = two;
        blank.affinityInfo2 = "71:408003400:1:1000:0:0:500";
        const auto blankRow = toUnitMasterRow(16, blank);
        UnitInfoEntry be;
        be.master = blankRow ? &*blankRow : nullptr;
        check("arm 18: affinityType 2 rejects a blank (0x47) slot-1 entry",
              blankRow && UnitInfoList::isUserFilter(be, a18, &trustOver) == true);
        UnitIdentity one  = id;
        one.affinityType  = 1;
        const auto oneRow = toUnitMasterRow(17, one);
        UnitInfoEntry oe;
        oe.master = oneRow ? &*oneRow : nullptr;
        check("arm 18: affinityType 1 never bonds", oneRow && UnitInfoList::isUserFilter(oe, a18, &trustOver) == true);
    }

    // 35. Arms 15 (game title) and 21 (role): pure master-field ladders, no store needed.
    {
        UnitIdentity t;
        t.found         = true;
        t.maxLv         = 100;
        t.gameTitleId   = 11001;
        t.roleIds       = "3,9";
        const auto trow = toUnitMasterRow(20, t);
        check("converter: gameTitleId copies from UnitIdentity into the row", trow && trow->gameTitleId == 11001);
        UnitInfoEntry e;
        e.master = trow ? &*trow : nullptr;
        SortFilter a15;
        a15.setFilterValue(15, 1 << 0);  // bit 0 -> 11001 (FFBE)
        check("arm 15: bit 0 matches title 11001", trow && UnitInfoList::isUserFilter(e, a15, nullptr) == false);
        a15.setFilterValue(15, 1 << 1);  // bit 1 -> 10001
        check("arm 15: bit 1 excludes title 11001", trow && UnitInfoList::isUserFilter(e, a15, nullptr) == true);
        UnitIdentity other = t;
        other.gameTitleId  = 20024;  // a collaboration title in no singleton bit
        const auto orow    = toUnitMasterRow(21, other);
        UnitInfoEntry oe2;
        oe2.master = orow ? &*orow : nullptr;
        a15.setFilterValue(15, 1 << 22);  // the catch-all bit
        check("arm 15: bit 22 catch-all matches an unlisted title",
              orow && UnitInfoList::isUserFilter(oe2, a15, nullptr) == false);
        check("arm 15: bit 22 does not match a listed title (11001)",
              trow && UnitInfoList::isUserFilter(e, a15, nullptr) == true);
        a15.setFilterValue(15, 1 << 0);
        check("arm 15: an unlisted title is excluded by a singleton-only value",
              orow && UnitInfoList::isUserFilter(oe2, a15, nullptr) == true);

        SortFilter a21;
        a21.setFilterValue(21, 1 << 8);  // role 9's bit
        check("arm 21: role 9 matches bit 8", trow && UnitInfoList::isUserFilter(e, a21, nullptr) == false);
        a21.setFilterValue(21, 1 << 2);  // role 3's bit
        check("arm 21: role 3 matches bit 2", trow && UnitInfoList::isUserFilter(e, a21, nullptr) == false);
        a21.setFilterValue(21, 1 << 0);  // role 1's bit: not carried
        check("arm 21: an uncarried role does not match", trow && UnitInfoList::isUserFilter(e, a21, nullptr) == true);
        UnitIdentity strider = t;
        strider.roleIds      = "16";
        const auto srow      = toUnitMasterRow(22, strider);
        UnitInfoEntry se;
        se.master = srow ? &*srow : nullptr;
        a21.setFilterValue(21, 1 << 15);
        check("arm 21: role 16 never matches (ladder ends at 15)",
              srow && UnitInfoList::isUserFilter(se, a21, nullptr) == true);
        UnitIdentity none = t;
        none.roleIds      = "";
        const auto nrow   = toUnitMasterRow(23, none);
        UnitInfoEntry ne;
        ne.master = nrow ? &*nrow : nullptr;
        a21.setFilterValue(21, 1 << 8);
        check("arm 21: no roles never matches", nrow && UnitInfoList::isUserFilter(ne, a21, nullptr) == true);
        // Boundaries both audits named: the 0 placeholder, the range legs, and bits past the ladders.
        UnitIdentity bnd = t;
        bnd.gameTitleId  = 0;
        const auto brow  = toUnitMasterRow(24, bnd);
        UnitInfoEntry be2;
        be2.master = brow ? &*brow : nullptr;
        a15.setFilterValue(15, 1 << 22);
        check("arm 15: title 0 satisfies the catch-all (no placeholder match)",
              brow && UnitInfoList::isUserFilter(be2, a15, nullptr) == false);
        bnd.gameTitleId   = 10005;
        const auto midRow = toUnitMasterRow(25, bnd);
        UnitInfoEntry me;
        me.master = midRow ? &*midRow : nullptr;
        check("arm 15: bit 22 excludes a mid-table title (10005)",
              midRow && UnitInfoList::isUserFilter(me, a15, nullptr) == true);
        a15.setFilterValue(15, (1 << 5) | (1 << 22));  // bit 5 is 10005's singleton
        check("arm 15: singleton+catch-all bits satisfy a listed title",
              midRow && UnitInfoList::isUserFilter(me, a15, nullptr) == false);
        bnd.gameTitleId   = 11012;
        const auto topRow = toUnitMasterRow(26, bnd);
        UnitInfoEntry te2;
        te2.master = topRow ? &*topRow : nullptr;
        a15.setFilterValue(15, 1 << 22);
        check("arm 15: bit 22 excludes 11012 (the |1 range leg)",
              topRow && UnitInfoList::isUserFilter(te2, a15, nullptr) == true);
        a15.setFilterValue(15, 1 << 25);  // bit 25 -> 11012
        check("arm 15: bit 25 matches 11012", topRow && UnitInfoList::isUserFilter(te2, a15, nullptr) == false);
        bnd.gameTitleId  = 11010;
        const auto unRow = toUnitMasterRow(27, bnd);
        UnitInfoEntry ue;
        ue.master = unRow ? &*unRow : nullptr;
        a15.setFilterValue(15, 1 << 22);
        check("arm 15: bit 22 matches unlisted 11010 (a shipped title)",
              unRow && UnitInfoList::isUserFilter(ue, a15, nullptr) == false);
        bnd.gameTitleId   = -1;
        const auto negRow = toUnitMasterRow(28, bnd);
        UnitInfoEntry nge;
        nge.master = negRow ? &*negRow : nullptr;
        check("arm 15: bit 22 matches a negative title (unsigned wrap)",
              negRow && UnitInfoList::isUserFilter(nge, a15, nullptr) == false);
        a15.setFilterValue(15, 1 << 27);  // past the ladder
        check("arm 15: bits >= 27 match nothing", trow && UnitInfoList::isUserFilter(e, a15, nullptr) == true);
        UnitIdentity r15  = t;
        r15.roleIds       = "15";
        const auto r15Row = toUnitMasterRow(29, r15);
        UnitInfoEntry r15e;
        r15e.master = r15Row ? &*r15Row : nullptr;
        a21.setFilterValue(21, 1 << 14);  // role 15's bit
        check("arm 21: role 15 matches bit 14 (ladder top)",
              r15Row && UnitInfoList::isUserFilter(r15e, a21, nullptr) == false);
        a21.setFilterValue(21, 1 << 15);
        check("arm 21: bits >= 15 match nothing", trow && UnitInfoList::isUserFilter(e, a21, nullptr) == true);
    }

    // 36. Arms 1/2/16: the resist-total ladders ask the store; an unanswered total refuses.
    {
        UnitMasterRow m;
        UnitInfoEntry e;
        e.master = &m;

        SortFilter a1;
        a1.setFilterValue(1, 1);
        check("arm 1: no store refuses", !UnitInfoList::isUserFilter(e, a1, nullptr).has_value());
        TestStores silent;
        check("arm 1: an unanswered total refuses", !UnitInfoList::isUserFilter(e, a1, &silent).has_value());
        TestStores oneElem;
        oneElem.elemResist[0] = 1;  // element 1 only; the rest stay unanswered (and unneeded)
        check("arm 1: element 1 total >= 1 satisfies bit 0", UnitInfoList::isUserFilter(e, a1, &oneElem) == false);
        TestStores zeroElem;
        zeroElem.elemResist[0] = 0;
        check("arm 1: element 1 total 0 excludes bit 0", UnitInfoList::isUserFilter(e, a1, &zeroElem) == true);
        a1.setFilterValue(1, 1 << 8);  // the all-zero bit
        TestStores allZero;
        for (auto& v : allZero.elemResist)
            v = 0;
        check("arm 1: bit 8 satisfied when every element totals 0",
              UnitInfoList::isUserFilter(e, a1, &allZero) == false);
        allZero.elemResist[2] = 1;
        check("arm 1: bit 8 excluded when one element totals nonzero",
              UnitInfoList::isUserFilter(e, a1, &allZero) == true);
        TestStores recountGap;
        for (auto& v : recountGap.elemResist)
            v = 0;
        recountGap.elemResist[4] = std::nullopt;
        check("arm 1: bit 8 recount refuses on an unanswered element",
              !UnitInfoList::isUserFilter(e, a1, &recountGap).has_value());

        SortFilter a16;
        a16.setFilterValue(16, 1 << 5);  // element 6
        TestStores atk;
        atk.elemAtk[5] = 3;
        check("arm 16: element 6 atk total satisfies bit 5", UnitInfoList::isUserFilter(e, a16, &atk) == false);
        check("arm 16: no store refuses", !UnitInfoList::isUserFilter(e, a16, nullptr).has_value());
        a16.setFilterValue(16, 1 << 8);
        TestStores atkZero;
        for (auto& v : atkZero.elemAtk)
            v = 0;
        check("arm 16: bit 8 satisfied when every atk totals 0", UnitInfoList::isUserFilter(e, a16, &atkZero) == false);

        SortFilter a2;
        a2.setFilterValue(2, 1 << 1);  // id 2's mask bit (2^(2-1))
        check("arm 2: no store refuses", !UnitInfoList::isUserFilter(e, a2, nullptr).has_value());
        TestStores st;
        st.statusResist[2] = 10;
        check("arm 2: id 2 total >= 1 satisfies", UnitInfoList::isUserFilter(e, a2, &st) == false);
        st.statusResist[2] = 0;
        check("arm 2: id 2 total 0 excludes", UnitInfoList::isUserFilter(e, a2, &st) == true);
        a2.setFilterValue(2, 1);  // id 1's mask is bit 0 (convFilterToUnit default)
        st.statusResist[1] = 3;
        check("arm 2: id 1 satisfies via bit 0", UnitInfoList::isUserFilter(e, a2, &st) == false);
        a2.setFilterValue(2, 1 << 9);  // id 10 (Death) mask bit 9
        st.statusNamed[0] = 50;
        check("arm 2: Death total satisfies its bit", UnitInfoList::isUserFilter(e, a2, &st) == false);
        a2.setFilterValue(2, 1 << 11);  // id 12 (Stop) mask bit 11
        st.statusNamed[2] = 0;
        check("arm 2: Stop total 0 excludes", UnitInfoList::isUserFilter(e, a2, &st) == true);
        a2.setFilterValue(2, 1 << 4);  // id 5 selected; statusResist[5] unanswered
        check("arm 2: a selected id's unanswered total refuses", !UnitInfoList::isUserFilter(e, a2, &st).has_value());
        a2.setFilterValue(2, 1 << 12);  // id 13 (Berserk)
        st.statusNamed[3] = 7;
        check("arm 2: Berserk total satisfies its bit", UnitInfoList::isUserFilter(e, a2, &st) == false);
        a2.setFilterValue(2, 1 << 10);  // id 11 (Charm)
        st.statusNamed[1] = 0;
        check("arm 2: Charm total 0 excludes", UnitInfoList::isUserFilter(e, a2, &st) == true);
        a2.setFilterValue(2, 1 << 13);  // no id's mask reaches bit 13
        check("arm 2: no selected id answers even with no store", UnitInfoList::isUserFilter(e, a2, nullptr) == true);
        a2.setFilterValue(2, 1 << 1);
        st.statusResist[2] = -3;
        check("arm 2: a negative total excludes", UnitInfoList::isUserFilter(e, a2, &st) == true);
        st.statusResist[2] = 1;
        check("arm 2: a total of exactly 1 satisfies", UnitInfoList::isUserFilter(e, a2, &st) == false);

        a1.setFilterValue(1, 1 << 9);  // past the ladder
        check("arm 1: bit 9 is ignored (excludes)", UnitInfoList::isUserFilter(e, a1, &allZero) == true);
        a1.setFilterValue(1, 1 << 12);
        check("arm 1: no selected bit answers even with no store", UnitInfoList::isUserFilter(e, a1, nullptr) == true);
        TestStores multi;
        multi.elemResist[0] = 0;
        multi.elemResist[1] = 2;
        a1.setFilterValue(1, 0x3);  // elements 1 and 2
        check("arm 1: second selected element satisfies after the first falls short",
              UnitInfoList::isUserFilter(e, a1, &multi) == false);
        TestStores neg;
        neg.elemResist[0] = -5;
        a1.setFilterValue(1, 1);
        check("arm 1: a negative total excludes", UnitInfoList::isUserFilter(e, a1, &neg) == true);

        a16.setFilterValue(16, 1 << 9);
        check("arm 16: bit 9 is ignored (excludes)", UnitInfoList::isUserFilter(e, a16, &atkZero) == true);
        TestStores atkOne;
        atkOne.elemAtk[0] = 1;
        a16.setFilterValue(16, 1);
        check("arm 16: a total of exactly 1 satisfies", UnitInfoList::isUserFilter(e, a16, &atkOne) == false);
        TestStores atkGap = atkZero;
        atkGap.elemAtk[6] = std::nullopt;
        a16.setFilterValue(16, 1 << 8);
        check("arm 16: bit 8 recount refuses on an unanswered element",
              !UnitInfoList::isUserFilter(e, a16, &atkGap).has_value());
        atkZero.elemAtk[1] = 1;
        check("arm 16: bit 8 excludes when one atk totals nonzero",
              UnitInfoList::isUserFilter(e, a16, &atkZero) == true);
    }

    // 37. Arm 22: the tribe-killer ladder asks the store for both 12-entry vectors; short passes.
    {
        UnitMasterRow m;
        UnitInfoEntry e;
        e.master = &m;
        SortFilter a22;
        a22.setFilterValue(22, 1);
        check("arm 22: no store refuses", !UnitInfoList::isUserFilter(e, a22, nullptr).has_value());
        TestStores nothing;
        check("arm 22: unanswered entries refuse", !UnitInfoList::isUserFilter(e, a22, &nothing).has_value());
        TestStores zero;
        zero.killerPhys  = std::vector<int>(12, 0);
        zero.killerMagic = std::vector<int>(12, 0);
        check("arm 22: all-zero entries exclude bit 0", UnitInfoList::isUserFilter(e, a22, &zero) == true);
        TestStores hit;
        hit.killerPhys            = std::vector<int>(12, 0);
        hit.killerPhys.value()[0] = 1;
        hit.killerMagic           = std::vector<int>(12, 0);
        check("arm 22: physics entry 0 nonzero satisfies bit 0", UnitInfoList::isUserFilter(e, a22, &hit) == false);
        a22.setFilterValue(22, 3);  // bits 0+1: P[0]=1 passes, P[1]=0 fails the AND
        check("arm 22: an AND over selected entries excludes on a zero",
              UnitInfoList::isUserFilter(e, a22, &hit) == true);
        hit.killerMagic.value()[0] = 5;
        a22.setFilterValue(22, 1 << 12);  // magic entry 0's bit
        check("arm 22: magic phase satisfies when physics does not", UnitInfoList::isUserFilter(e, a22, &hit) == false);
        TestStores shortPhys;
        shortPhys.killerPhys = std::vector<int>(11, 0);  // magic left unanswered: never asked
        a22.setFilterValue(22, 1);
        check("arm 22: a short physics vector passes outright",
              UnitInfoList::isUserFilter(e, a22, &shortPhys) == false);
        TestStores shortMagic;
        shortMagic.killerPhys  = std::vector<int>(12, 0);
        shortMagic.killerMagic = std::vector<int>(11, 0);
        a22.setFilterValue(22, 1 << 12);
        check("arm 22: a short magic vector passes outright", UnitInfoList::isUserFilter(e, a22, &shortMagic) == false);
        a22.setFilterValue(22, 1 << 24);  // past both phases
        check("arm 22: bits >= 24 match nothing", UnitInfoList::isUserFilter(e, a22, &zero) == true);
        TestStores neg;
        neg.killerPhys            = std::vector<int>(12, 0);
        neg.killerPhys.value()[3] = -1;
        neg.killerMagic           = std::vector<int>(12, 0);
        a22.setFilterValue(22, 1 << 3);
        check("arm 22: a negative entry satisfies (nonzero test)", UnitInfoList::isUserFilter(e, a22, &neg) == false);
        hit.killerMagic.value()[0] = 0;
        a22.setFilterValue(22, (1 << 0) | (1 << 12));  // both phases tested at once
        check("arm 22: physics carries when magic fails", UnitInfoList::isUserFilter(e, a22, &hit) == false);
        hit.killerPhys.value()[0]  = 0;
        hit.killerMagic.value()[0] = 5;
        check("arm 22: magic carries when physics fails", UnitInfoList::isUserFilter(e, a22, &hit) == false);
        TestStores physPass;
        physPass.killerPhys            = std::vector<int>(12, 0);
        physPass.killerPhys.value()[0] = 1;  // magic left unanswered: phys pass decides first
        a22.setFilterValue(22, 1);
        check("arm 22: a physics pass never asks the magic entries",
              UnitInfoList::isUserFilter(e, a22, &physPass) == false);
        a22.setFilterValue(22, 1 << 24);  // past both phases, but sizes gate first
        check("arm 22: bits >= 24 with no store refuses (sizes decide first)",
              !UnitInfoList::isUserFilter(e, a22, nullptr).has_value());
        check("arm 22: bits >= 24 with a short physics vector passes",
              UnitInfoList::isUserFilter(e, a22, &shortPhys) == false);
        a22.setFilterValue(22, 1);  // physics bit against a short magic vector
        check("arm 22: short magic passes even on a failing physics bit",
              UnitInfoList::isUserFilter(e, a22, &shortMagic) == false);
        TestStores negMagic;
        negMagic.killerPhys             = std::vector<int>(12, 0);
        negMagic.killerMagic            = std::vector<int>(12, 0);
        negMagic.killerMagic.value()[3] = -1;
        a22.setFilterValue(22, 1 << 15);  // magic entry 3's bit
        check("arm 22: a negative magic entry satisfies (nonzero test)",
              UnitInfoList::isUserFilter(e, a22, &negMagic) == false);
    }

    // 38. Indexes 3 (slot-0 affinity), 9 and 23 (client no-ops): the last unported indexes.
    {
        UnitMasterRow m;
        UnitInfoEntry e;
        e.master = &m;
        SortFilter a9;
        a9.setFilterValue(9, 1);
        check("arm 9: the no-op arm answers with no store", UnitInfoList::isUserFilter(e, a9, nullptr) == false);
        SortFilter a23;
        a23.setFilterValue(23, 1 << 5);
        check("arm 23: the no-op arm answers with no store", UnitInfoList::isUserFilter(e, a23, nullptr) == false);

        SortFilter a3;
        a3.setFilterValue(3, 1);
        check("arm 3: no store still answers with no entry (excluded)",
              UnitInfoList::isUserFilter(e, a3, nullptr) == true);
        m.affinityType = 1;
        UnitAffinityInfo entry0;
        entry0.itemType  = 21;
        entry0.needPoint = 1000;
        m.affinity.push_back(entry0);
        TestStores over;
        over.mixTrust = 1500;
        check("arm 3: slot-0 trust meeting needPoint satisfies bit 0",
              UnitInfoList::isUserFilter(e, a3, &over) == false);
        a3.setFilterValue(3, 2);
        check("arm 3: bit 1 excludes when trust meets needPoint", UnitInfoList::isUserFilter(e, a3, &over) == true);
        TestStores under;
        under.mixTrust = 500;
        check("arm 3: bit 1 satisfies when trust falls short", UnitInfoList::isUserFilter(e, a3, &under) == false);
        a3.setFilterValue(3, 1);
        check("arm 3: bit 0 excludes when trust falls short", UnitInfoList::isUserFilter(e, a3, &under) == true);
        a3.setFilterValue(3, 3);
        check("arm 3: both bits satisfy either way", UnitInfoList::isUserFilter(e, a3, &under) == false);
        // Fallback: affinityType != 1 -> isBondsMaster(0) into the shared tail.
        m.affinityType = 0;
        a3.setFilterValue(3, 1);
        over.trust = 1500;  // the fallback compares RAW trust
        check("arm 3: fallback bonds at type 0 (bit 0)", UnitInfoList::isUserFilter(e, a3, &over) == false);
        a3.setFilterValue(3, 2);
        check("arm 3: fallback bonds at type 0 excludes bit 1", UnitInfoList::isUserFilter(e, a3, &over) == true);
        m.affinity.clear();
        m.affinityType = 1;
        a3.setFilterValue(3, 1);
        check("arm 3: fallback with no entry never bonds (bit 0)", UnitInfoList::isUserFilter(e, a3, &over) == true);
        a3.setFilterValue(3, 2);
        check("arm 3: fallback with no entry satisfies bit 1", UnitInfoList::isUserFilter(e, a3, &over) == false);
        // Equality on both bits, and the mix/raw split pinned in both directions (clone audit D1/D2).
        m.affinity.push_back(entry0);
        m.affinityType = 1;
        TestStores eq;
        eq.mixTrust = 1000;
        a3.setFilterValue(3, 1);
        check("arm 3: trust == needPoint satisfies bit 0", UnitInfoList::isUserFilter(e, a3, &eq) == false);
        a3.setFilterValue(3, 2);
        check("arm 3: trust == needPoint excludes bit 1", UnitInfoList::isUserFilter(e, a3, &eq) == true);
        TestStores split;
        split.mixTrust = 1500;
        split.trust    = 0;  // rawTrustPoint reads `trust`
        a3.setFilterValue(3, 1);
        check("arm 3: main path compares MIX trust, not raw", UnitInfoList::isUserFilter(e, a3, &split) == false);
        m.affinityType = 0;  // fallback: raw decides
        check("arm 3: fallback compares RAW trust, not mix", UnitInfoList::isUserFilter(e, a3, &split) == true);
        m.affinityType         = 2;
        m.affinity[0].itemType = 0x47;
        check("arm 3: fallback rejects a blank (0x47) entry at type 2 with no store",
              UnitInfoList::isUserFilter(e, a3, nullptr) == true);
        m.affinity[0].itemType = 21;
        m.affinityType         = 3;
        a3.setFilterValue(3, 2);
        check("arm 3: fallback rejects type 3 with no store (bit 1 satisfies)",
              UnitInfoList::isUserFilter(e, a3, nullptr) == false);
        m.affinityType = 1;
        a3.setFilterValue(3, 4);  // neither bit
        check("arm 3: neither bit answers excluded with no store", UnitInfoList::isUserFilter(e, a3, nullptr) == true);
        TestStores silentMix;
        a3.setFilterValue(3, 1);
        check("arm 3: main path refuses on an unanswered MIX total",
              !UnitInfoList::isUserFilter(e, a3, &silentMix).has_value());
        // Arm 18's fallback (isBondsMaster(1)) compares RAW trust; its t==3 branch compares MIX.
        m.affinityType = 0;
        m.affinity.push_back(entry0);  // slot 1 == entry0 (needPoint 1000)
        SortFilter a18;
        a18.setFilterValue(18, 1);
        TestStores rawOver;
        rawOver.trust = 1500;  // rawTrustPoint
        check("arm 18: fallback bonds on raw trust at type 0", UnitInfoList::isUserFilter(e, a18, &rawOver) == false);
        TestStores rawUnder;
        rawUnder.trust = 500;
        check("arm 18: fallback excludes on short raw trust", UnitInfoList::isUserFilter(e, a18, &rawUnder) == true);
        // Clone audit D3: prefactor-pass refusal, and arm 18's neither-bit answer with no store.
        m.affinityType = 0;
        a3.setFilterValue(3, 1);
        TestStores silentBoth;
        check("arm 3: fallback prefactor-pass refuses on unanswered raw trust",
              !UnitInfoList::isUserFilter(e, a3, &silentBoth).has_value());
        m.affinityType = 3;
        a18.setFilterValue(18, 4);  // neither bit
        check("arm 18: neither bit answers excluded with no store",
              UnitInfoList::isUserFilter(e, a18, nullptr) == true);
    }

    // 39. Equip resist arrays + sums: CSV position k is getter element k+1; atk bytes normalize to 0/1.
    {
        EquipItem item;
        item.elementInflict = "1,0,50,0,0,0,0,-3";
        item.elementResist  = "-50,80,0,0,0,0,0,5";
        item.statusResist   = "10,-20,0,0,0,0,0,0";
        item.extraStatus    = "1";
        parseEquipResistArrays(item);
        check("equip parse: atk bytes normalize nonzero to 1",
              item.elemAtk[0] == 1 && item.elemAtk[2] == 1 && item.elemAtk[7] == 1 && item.elemAtk[1] == 0);
        check("equip parse: resist shorts keep sign",
              item.elemResistArr[0] == -50 && item.elemResistArr[1] == 80 && item.elemResistArr[7] == 5);
        check("equip parse: status shorts keep sign", item.statusResistArr[0] == 10 && item.statusResistArr[1] == -20);
        check("equip parse: extraStatus flag without value means Death 100", item.deathResist == 100);

        EquipItem other;
        other.elementInflict = "0,0,0,0,0,0,1,0";
        other.elementResist  = "0,0,20,0,0,0,0,0";
        other.extraStatus    = "1";
        parseEquipResistArrays(other);
        UnitView v;
        UnitEquipSlot sa;
        sa.item  = &item;
        sa.owned = true;
        UnitEquipSlot sb;
        sb.item  = &other;
        sb.owned = true;
        UnitEquipSlot sc;
        sc.item  = &other;
        sc.owned = false;  // unowned: contributes nothing
        UnitEquipSlot sd;
        sd.item  = nullptr;
        sd.owned = true;  // unresolvable: contributes nothing
        v.equip  = {sa, sb, sc, sd};
        check("equip sums: atk element 1 sums owned only", equipElementAtkSum(v, 1) == 1);
        check("equip sums: atk element 7 sums the second item", equipElementAtkSum(v, 7) == 1);
        check("equip sums: resist element 2 keeps negative", equipElementResistSum(v, 2) == 80);
        check("equip sums: resist element 3 sums both owned", equipElementResistSum(v, 3) == 20);
        check("equip sums: Death sums owned flag-100 items", equipDeathResistSum(v) == 200);
        check("equip sums: resist element 1 keeps negative", equipElementResistSum(v, 1) == -50);
        check("equip sums: out-of-range element sums to 0",
              equipElementAtkSum(v, 9) == 0 && equipElementResistSum(v, 0) == 0);

        item.extraStatus = "1:50";
        parseEquipResistArrays(item);
        check("equip parse: extraStatus value means Death 50", item.deathResist == 50);
        item.extraStatus = "0:50";
        parseEquipResistArrays(item);
        check("equip parse: extraStatus flag 0 means Death 0", item.deathResist == 0);
        item.extraStatus = "";
        parseEquipResistArrays(item);
        check("equip parse: empty extraStatus means Death 0", item.deathResist == 0);
        EquipItem sparse;
        sparse.elementResist = "7";
        sparse.extraStatus   = "1:";
        parseEquipResistArrays(sparse);
        check("equip parse: a short CSV zero-fills the tail",
              sparse.elemResistArr[0] == 7 && sparse.elemResistArr[1] == 0);
        check("equip parse: a trailing-colon extraStatus means Death 0", sparse.deathResist == 0);
        sparse.elementResist = "5,0,0,0,,9,0,0";
        parseEquipResistArrays(sparse);
        check("equip parse: an empty token stays in position",
              sparse.elemResistArr[0] == 5 && sparse.elemResistArr[4] == 0 && sparse.elemResistArr[5] == 9);
    }

    // 40. Passive resist getters + the status remap: proc38 clamp, proc76 gate, proc2/55 slots.
    {
        BattleUnitPassiveList list;
        BattlePassiveParam p38;
        p38.procId = 38;
        p38.params = {"150", "100", "0", "0", "0", "0", "0", "0"};
        BattlePassiveParam p38b;
        p38b.procId = 38;
        p38b.params = {"100", "0", "0", "0", "0", "0", "0", "0"};
        list.add(p38);
        list.add(p38b);
        check("passive proc38: element 1 total clamps at 200", list.elemResistPer(1) == 200);
        BattleUnitPassiveList negList;
        BattlePassiveParam p38c;
        p38c.procId = 38;
        p38c.params = {"150", "0", "0", "0", "0", "0", "0", "0"};
        BattlePassiveParam p38d;
        p38d.procId = 38;
        p38d.params = {"100", "0", "0", "0", "0", "0", "0", "0"};
        BattlePassiveParam p38e;
        p38e.procId = 38;
        p38e.params = {"-100", "0", "0", "0", "0", "0", "0", "0"};
        negList.add(p38c);
        negList.add(p38d);
        negList.add(p38e);
        check("passive proc38: clamp applies once after the loop (150+100-100)", negList.elemResistPer(1) == 150);
        check("passive proc38: element 2 sums unclamped", list.elemResistPer(2) == 100);
        check("passive proc38: out-of-range element reads 0", list.elemResistPer(9) == 0);
        check("calcPercent: plain fraction and 100-percent identity",
              calcPercent(50.0, 100.0f) == 50.0 && calcPercent(50.0, 50.0f) == 25.0);
        check("passive proc38: percent composition (base 80 at 100% -> 160)",
              static_cast<int>(calcPercent(80.0, static_cast<float>(list.elemResistPer(2))) + 80.0) == 160);

        BattlePassiveParam p3;
        p3.procId = 3;
        p3.params = {"20", "0", "30"};
        list.add(p3);
        check("passive proc3: flat slot elem-1",
              list.elemResist(1, {}) == 20 && list.elemResist(3, {}) == 30 && list.elemResist(8, {}) == 0);

        EquipForPassive sword;
        sword.id       = 501;
        sword.category = 3;
        EquipForPassive rod;
        rod.id                           = 502;
        rod.category                     = 7;
        std::vector<EquipForPassive> kit = {sword, rod};
        BattlePassiveParam p76;
        p76.procId = 76;
        p76.params = {"3&7", "11", "22", "0", "0", "0", "0", "0", "0"};
        list.add(p76);
        BattlePassiveParam p76empty;
        p76empty.procId = 76;
        p76empty.params = {"", "33", "0", "0", "0", "0", "0", "0", "0"};
        list.add(p76empty);
        check("passive proc76: empty category slot adds nothing", list.elemResist(1, kit) == 42);
        check("passive proc76: two matching categories add twice (no break)", list.elemResist(1, kit) == 42);
        check("passive proc76: unmatched kit adds nothing", list.elemResist(1, {}) == 20);
        check("passive proc76: element slot is param(elem), not elem-1", list.elemResist(2, kit) == 44);

        BattlePassiveParam p2;
        p2.procId = 2;
        p2.params = {"10", "20", "30"};
        list.add(p2);
        check("passive proc2: status slot id-1, raw (no remap)",
              list.statusResist(1) == 10 && list.statusResist(3) == 30 && list.statusResist(9) == 0);
        BattlePassiveParam p55;
        p55.procId = 55;
        p55.params = {"1", "2", "3", "4", "50", "60"};
        list.add(p55);
        check("passive proc55: stop/charm slots 4/5, berserk slot 6 absent reads 0",
              list.statusResistStop() == 50 && list.statusResistCharm() == 60 && list.statusResistBerserk() == 0);
        check("passive proc55: debuff resist is direct-index", list.debuffResist(2) == 3 && list.debuffResist(9) == 0);

        EquipItem sui;
        sui.statusResist = "10,20,30,40,50,60,70,80";
        parseEquipResistArrays(sui);
        UnitView sv;
        UnitEquipSlot se;
        se.item  = &sui;
        se.owned = true;
        sv.equip = {se};
        check("equip status sum: bad-state id maps to stored slot id-1",
              equipStatusResistSum(sv, 1) == 10 && equipStatusResistSum(sv, 8) == 80);
        check("equip status sum: id 9 and outside-map ids read 0", equipStatusResistSum(sv, 9) == 0 &&
                                                                       equipStatusResistSum(sv, 0) == 0 &&
                                                                       equipStatusResistSum(sv, 10) == 0);
    }

    // 41. Vision-card master: the ":"-gated Death parse (equip's twin) + VC sums via the resolved row.
    {
        VisionCardItem card;
        card.elementResist = "10,-20,0,0,0,0,0,0";
        card.statusResist  = "0,0,30,0,0,0,0,0";
        card.extraStatus   = "1:50";
        parseVisionCardResistArrays(card);
        check("vc parse: element/status shorts keep sign",
              card.elemResistArr[0] == 10 && card.elemResistArr[1] == -20 && card.statusResistArr[2] == 30);
        check("vc parse: gated death vec[1] (equip-identical gate)", card.deathResist == 50);
        card.extraStatus = "1";
        parseVisionCardResistArrays(card);
        check("vc parse: flag without value means Death 100", card.deathResist == 100);
        card.extraStatus = "0:50";
        parseVisionCardResistArrays(card);
        check("vc parse: flag 0 means Death 0", card.deathResist == 0);
        card.extraStatus = "0";
        parseVisionCardResistArrays(card);
        check("vc parse: ungated one-token value means Death 0", card.deathResist == 0);
        card.extraStatus = "0,50";
        parseVisionCardResistArrays(card);
        check("vc parse: comma form is not the gate -> Death 0", card.deathResist == 0);

        UnitView empty;
        check("vc sums: no card equipped contributes 0", visionCardElementResistSum(empty, 1) == 0 &&
                                                             visionCardStatusResistSum(empty, 3) == 0 &&
                                                             visionCardDeathResistSum(empty) == 0);
        card.extraStatus = "1:50";
        parseVisionCardResistArrays(card);
        UnitView vv;
        vv.visionCard = &card;
        check("vc sums: element/status/death resolve through the row",
              visionCardElementResistSum(vv, 1) == 10 && visionCardElementResistSum(vv, 2) == -20 &&
                  visionCardStatusResistSum(vv, 3) == 30 && visionCardDeathResistSum(vv) == 50);
        check("vc sums: out-of-range args contribute 0", visionCardElementResistSum(vv, 9) == 0 &&
                                                             visionCardStatusResistSum(vv, 0) == 0 &&
                                                             visionCardStatusResistSum(vv, 9) == 0);
    }

    // 42. Beast/esper terms: board-piece bonuses (pure fold) + linked sums through the master row.
    {
        std::vector<BeastPiece> pieces;
        BeastPiece wtr;
        wtr.beastId = 1;
        wtr.pieceId = 10;
        wtr.bit     = 2;
        wtr.type    = 102;
        wtr.value   = 20;
        BeastPiece fir;
        fir.beastId = 1;
        fir.pieceId = 11;
        fir.bit     = 5;
        fir.type    = 100;
        fir.value   = 7;
        BeastPiece st;
        st.beastId = 1;
        st.pieceId = 12;
        st.bit     = 2;
        st.type    = 202;
        st.value   = 30;
        BeastPiece stat;
        stat.beastId = 1;
        stat.pieceId = 13;
        stat.bit     = 2;
        stat.type    = 12;
        stat.value   = 99;
        BeastPiece st9;
        st9.beastId             = 1;
        st9.pieceId             = 14;
        st9.bit                 = 2;
        st9.type                = 208;
        st9.value               = 5;
        pieces                  = {wtr, fir, st, stat, st9};
        const std::string board = "24";  // bits 2 and 5 learned
        check("beast bonus: learned element piece counts for its element only",
              beastBoardElementBonus(pieces, board, 3) == 20 && beastBoardElementBonus(pieces, board, 1) == 7 &&
                  beastBoardElementBonus(pieces, board, 2) == 0);
        check("beast bonus: unlearned bit and stat-type pieces contribute 0",
              beastBoardElementBonus(pieces, "00", 3) == 0 && beastBoardElementBonus(pieces, board, 4) == 0);
        check("beast bonus: status pieces are types 200+idx (none shipped yet)",
              beastBoardStatusBonus(pieces, board, 3) == 30 && beastBoardStatusBonus(pieces, board, 9) == 5 &&
                  beastBoardStatusBonus(pieces, board, 1) == 0);
        check("beast bonus: out-of-range index reads 0",
              beastBoardElementBonus(pieces, board, 0) == 0 && beastBoardStatusBonus(pieces, board, 10) == 0);

        const BeastItem* siren = beastItem(1, 3);
        check("beast master: row keyed (beastId, rare) loads with int arrays",
              siren != nullptr && siren->elemResistArr[2] == -50 && siren->elemResistArr[3] == 50 &&
                  siren->statusResistArr[2] == 100);
        OwnedBeast ownedSiren;
        ownedSiren.beastId = 1;
        ownedSiren.rare    = 3;
        ownedSiren.level   = 60;
        ownedSiren.board   = "0";
        UnitView bv;
        bv.beastId = 1;
        bv.beast   = &ownedSiren;
        check("beast sums: master terms by (id, rare), empty board adds 0",
              beastElementResistSum(bv, 3) == -50 && beastElementResistSum(bv, 4) == 50 &&
                  beastStatusResistSum(bv, 3) == 100 && beastStatusResistSum(bv, 1) == 0);
        UnitView unlinked;
        unlinked.beastId = 1;  // an id without the owned row: the link resolves to nothing
        check("beast sums: no owned row contributes 0",
              beastElementResistSum(unlinked, 3) == 0 && beastStatusResistSum(unlinked, 3) == 0);
        check("beast sums: out-of-range index contributes 0", beastElementResistSum(bv, 9) == 0);
        // Master-null path (0x1d73314): no (beastId, rare) row -> the board term alone survives.
        // Find any shipped type-102 (water) piece and learn exactly its bit.
        int wtrBeast = 0, wtrBit = -1, wtrValue = 0;
        for (int id = 1; id <= 20 && wtrBit < 0; ++id)
            for (const BeastPiece& p : beastPieces(id))
                if (p.type == 102)
                {
                    wtrBeast = id;
                    wtrBit   = p.bit;
                    wtrValue = p.value;
                    break;
                }
        std::string hexBoard(static_cast<std::size_t>(wtrBit / 4) + 1, '0');
        if (wtrBit >= 0)
        {
            const int digit = 1 << (3 - (wtrBit & 3));
            hexBoard[static_cast<std::size_t>(wtrBit / 4)] =
                digit < 10 ? static_cast<char>('0' + digit) : static_cast<char>('a' + digit - 10);
        }
        OwnedBeast unlisted;
        unlisted.beastId = wtrBeast;
        unlisted.rare    = 9;  // no (beast, 9) master row ships (rares are 1..3)
        unlisted.board   = hexBoard;
        UnitView bv2;
        bv2.beastId = wtrBeast;
        bv2.beast   = &unlisted;
        check("beast sums: master-null leaves the board term alone",
              wtrBit >= 0 && beastElementResistSum(bv2, 3) == wtrValue);
    }

    // 43. The getTotal* compositions: ladder order, split clamps, buff/field terms (TFA tail unported).
    {
        BattleUnitState u;
        u.ownElemResist[0]     = 80;
        u.equipVcElemResist[0] = 10;
        u.beastElemResist[0]   = 5;
        BattlePassiveParam p38;
        p38.procId = 38;
        p38.params = {"100", "0", "0", "0", "0", "0", "0", "0"};
        BattlePassiveParam p3;
        p3.procId = 3;
        p3.params = {"20", "0", "0", "0", "0", "0", "0", "0"};
        u.passives.add(p38);
        u.passives.add(p3);
        BattleUnitBuffList buffs;
        buffs.set(23, 0, "7", 99, 0, 0, false, 0);  // elem 1 + 22, param 7
        buffs.updateActiveList();
        std::vector<EquipForPassive> kit;
        check("total elem: percent stage, beast, equip+VC, passive flat, buff",
              totalElementResist(u, buffs, kit, 1) == 202);

        BattleFieldEffectArea area;
        area.fieldType = 0;
        BattleFieldEffectParam fp;
        fp.procId   = 2;
        fp.slots    = {"30&40"};
        area.params = {fp};
        BattleFieldEffectList::shared().add(area);
        check("total elem: field term adds player side 30", totalElementResist(u, buffs, kit, 1) == 232);
        u.state = -1;
        check("total elem: negative state skips the field term", totalElementResist(u, buffs, kit, 1) == 202);
        u.state = 0;
        check("total elem: out-of-range element sums defined terms only", totalElementResist(u, buffs, kit, 9) == 0);
        BattleFieldEffectList::shared().clear();

        BattleUnitState s;
        s.ownStatusResist[0]     = 80;
        s.equipVcStatusResist[0] = 50;
        BattlePassiveParam p2;
        p2.procId = 2;
        p2.params = {"10"};
        s.passives.add(p2);
        check("total status: upper clamp 100; counteract zeroes", totalStatusResist(s, buffs, 1) == 100);
        buffs.set(222, 0, "1", 99, 0, 0, false, 0);  // convBuffResistDown(1) = 222
        buffs.updateActiveList();
        check("total status: counteract zeroes after the clamp", totalStatusResist(s, buffs, 1) == 0);
        BattleUnitState neg;
        neg.ownStatusResist[1] = -150;
        check("total status: lower clamp -100 is final", totalStatusResist(neg, buffs, 2) == -100);

        BattleUnitState frac;
        frac.ownElemResist[0] = 10;
        BattlePassiveParam p38f;
        p38f.procId = 38;
        p38f.params = {"15", "0", "0", "0", "0", "0", "0", "0"};
        frac.passives.add(p38f);
        BattleUnitBuffList noBuffs;
        check("total elem: percent truncates once (10 at 15% -> 11, rounding would give 12)",
              totalElementResist(frac, noBuffs, kit, 1) == 11);

        BattleUnitState d;
        d.deathResistTerm = 150;
        check("total death: term capped at 100", totalStatusResistDeath(d) == 100);
        d.deathResistTerm = -30;
        check("total death: no lower clamp", totalStatusResistDeath(d) == -30);
    }

    // 44. The unit-menu status fold (AX-244a) -- `GameUtils::setUnitStatus` 0x19dcc90's totals + add-delta,
    // against the pt12 fixtures. They are pt12/abtest-specific: a fixture that does not match SKIPs.
    {
        const UnitView r30           = unitView(100000102);
        const UnitView r100          = unitView(100000106);
        const long long r30Total[6]  = {1258, 45, 157, 64, 39, 37};
        const long long r30Add[6]    = {114, 0, 116, 24, 0, 0};
        const long long r100Total[6] = {3557, 126, 115, 136, 111, 104};
        const long long r100Add[6]   = {323, 0, 0, 22, 0, 0};
        const auto show              = [](const char* who, int lv, const UnitStatusTotals& t) {
            std::printf("STATCHECK: %s lv%d total=", who, lv);
            for (int i = 0; i < 6; ++i)
                std::printf("%s%lld", i != 0 ? "/" : "", t.total[i]);
            std::printf(" add=");
            for (int i = 0; i < 6; ++i)
                std::printf("%s%lld", i != 0 ? "/" : "", t.add[i]);
            std::printf("\n");
        };
        const auto same = [](const long long* a, const long long* b) {
            for (int i = 0; i < 6; ++i)
                if (a[i] != b[i])
                    return false;
            return true;
        };
        bool r30Fit = r30.found && r30.inst.lv == 30;
        for (const int id : {301003100, 404000200, 406000100, 409000100})
        {
            bool seen = false;
            for (const UnitEquipSlot& e : r30.equip)
                if (e.itemId == id && e.item != nullptr && e.owned)
                    seen = true;
            r30Fit = r30Fit && seen;
        }
        if (r30Fit)
        {
            const UnitStatusTotals t = unitMenuStatusTotals(r30);
            show("Rain", r30.inst.lv, t);
            check("status fold: Rain lv30 total", same(t.total, r30Total));
            check("status fold: Rain lv30 add", same(t.add, r30Add));
        }
        else
            std::printf(
                "STATCHECK: SKIP -- 100000102 is not the lv30 Rain with gear 301003100/404000200/406000100/"
                "409000100 (found=%d lv=%d)\n",
                r30.found ? 1 : 0, r30.inst.lv);
        bool r100Fit = r100.found && r100.inst.lv == 100;
        for (const UnitEquipSlot& e : r100.equip)
            if (e.item != nullptr && e.owned)
                r100Fit = false;
        if (r100Fit)
        {
            const UnitStatusTotals t = unitMenuStatusTotals(r100);
            show(r100.master.nameEn.c_str(), r100.inst.lv, t);
            check("status fold: 100000106 lv100 total", same(t.total, r100Total));
            check("status fold: 100000106 lv100 add", same(t.add, r100Add));
        }
        else
            std::printf("STATCHECK: SKIP -- 100000106 is not the gearless lv100 unit (found=%d lv=%d)\n",
                        r100.found ? 1 : 0, r100.inst.lv);
        // The sanity the fold owes: with every passive percent zero it reduces to `unitTotalStatAt`
        // (base + equipFlat). A lv-1 copy, gear stripped; lv-1 passives would SKIP the identity, not fail.
        if (r30.found)
        {
            UnitView bare = r30;
            bare.equip.clear();
            bare.inst.lv   = 1;
            const int p[6] = {4, 5, 0, 1, 2, 3};
            BattleUnitPassiveList ps;
            buildUnitPassiveList(bare, ps);
            const std::vector<EquipForPassive> eq = equipForPassive(bare);
            bool allZero                          = true;
            for (int i = 0; i < 6; ++i)
                if (ps.passiveStatTotal(p[i], bare.master.tribe, bare.master.nvType, eq) != 0)
                    allZero = false;
            if (!allZero)
                std::printf(
                    "STATCHECK: SKIP sanity -- Rain lv1 carries passives; the zero-percent identity "
                    "is not exercised\n");
            else
            {
                const UnitStatusTotals t = unitMenuStatusTotals(bare);
                for (int i = 0; i < 6; ++i)
                    check("status sanity: zero percents == unitTotalStatAt",
                          t.total[i] == unitTotalStatAt(bare, i, bare.inst.lv));
            }
        }
    }

    std::printf("UNITLIST: %d failure(s)\n", g_fail);
    return g_fail;
}

namespace
{
std::vector<std::string> rosterSplitOn(const std::string& s, char sep)
{
    std::vector<std::string> out;
    std::size_t at = 0;
    for (;;)
    {
        const std::size_t pos = s.find(sep, at);
        if (pos == std::string::npos)
        {
            out.push_back(s.substr(at));
            return out;
        }
        out.push_back(s.substr(at, pos - at));
        at = pos + 1;
    }
}

// The learned-share equip-requirement gate, mirrored from the battle builder (file-local there):
// space 21 entries name an equipped item id; space 22 is materia, which this host does not model.
bool rosterEquipRequirementMet(const std::string& spec, const UnitView& v)
{
    if (spec.empty())
        return true;
    bool sawMateria = false;
    for (const std::string& entry : rosterSplitOn(spec, ','))
    {
        if (entry.empty())
            continue;
        const std::vector<std::string> parts = rosterSplitOn(entry, '@');
        if (parts.size() < 3)
            continue;
        const std::size_t colon = parts[1].find(':');
        if (colon == std::string::npos)
            continue;
        const std::string space = parts[1].substr(0, colon);
        const int id            = std::atoi(parts[1].c_str() + colon + 1);
        if (space == "21")
        {
            for (const UnitEquipSlot& e : v.equip)
                if (e.item != nullptr && e.itemId == id)
                    return true;
        }
        else if (space == "22")
            sawMateria = true;
    }
    if (sawMateria)
        printf(
            "UNITFILTER: an ability requires '%s' -- the materia route (space 22) is not modelled, "
            "so it stays OFF\n",
            spec.c_str());
    return false;
}

// The per-instance passive list, mirroring the battle builder's learned + equipment shares (its
// vision-card share resolves through the equipped card, which no projection carries yet: reads 0).
void rosterBuildPassives(BattleUnitPassiveList& list, const UnitView& v)
{
    std::set<int> seen;
    for (const LearnedAbility& la : unitLearnedAbilities(v))
    {
        if (la.magic)
            continue;
        const AbilityPassiveFields f = abilityPassiveFields(la.id);
        if (!f.found || f.commandType != 1 || f.procTypes.empty())
            continue;
        if (!rosterEquipRequirementMet(f.equipRequirement, v))
            continue;
        if (seen.count(la.id) != 0)
            continue;
        seen.insert(la.id);
        const std::vector<std::string> procs  = rosterSplitOn(f.procTypes, '@');
        const std::vector<std::string> params = rosterSplitOn(f.params, '@');
        for (std::size_t i = 0; i < procs.size(); ++i)
        {
            BattlePassiveParam param;
            param.procId             = std::atoi(procs[i].c_str());
            const std::string& phase = i < params.size() ? params[i] : std::string();
            for (const std::string& tok : rosterSplitOn(phase, ','))
                param.params.push_back(tok);
            param.chance = 100;
            list.add(param);
        }
    }
    for (const int id : setupUnitEquipAbilityList(v, seen, userUnitSkillFlags))
        appendEquipAbilityPassive(list, id);
}

// The roster consumer's stores: arms 1/2 consume the battle-layer totals over a per-instance
// snapshot (empty buffs, state -1: the off-battle meta mirror), arm 16 the equip attack sum.
struct RosterStores final : UnitFilterStores
{
    struct PerUnit
    {
        UnitView view;
        BattleUnitState snap;
        std::vector<EquipForPassive> equip;
    };
    std::map<std::string, PerUnit> byInstance;
    std::set<long long> deckInstances;
    BattleUnitBuffList emptyBuffs;

    const PerUnit* find(const UnitInfoEntry& e) const
    {
        const auto it = byInstance.find(e.instanceId);
        return it == byInstance.end() ? nullptr : &it->second;
    }
    std::optional<bool> isInCurrentDeck(const UnitInfoEntry& e) const override
    {
        return deckInstances.count(std::atoll(e.instanceId.c_str())) != 0;
    }
    // The client's isEquipedItem also scans the materia list (0x168) and is deck-scoped (setDeckNo by
    // party context); the host models neither -- a materia-only/other-deck unit answers false (named).
    std::optional<bool> hasEquippedItem(const UnitInfoEntry& e) const override
    {
        const PerUnit* p = find(e);
        if (p == nullptr)
            return std::nullopt;
        for (const UnitEquipSlot& s : p->view.equip)
            if (s.itemId != 0)
                return true;
        return false;
    }
    std::optional<bool> hasParamBoost(const UnitInfoEntry&) const override { return false; }
    std::optional<int> rawTrustPoint(const UnitInfoEntry& e, int) const override
    {
        const PerUnit* p = find(e);
        return p != nullptr ? std::optional<int>(static_cast<int>(p->view.inst.trust)) : std::nullopt;
    }
    std::optional<int> mixTrustPoint(const UnitInfoEntry& e, int) const override
    {
        return rawTrustPoint(e, 0);  // the mix path is unreachable for this fixture (affinityType 0 on all rows)
    }
    std::optional<bool> isGetSpecialReward(const UnitInfoEntry&) const override { return std::nullopt; }
    std::optional<bool> isEnableSuperTrust(const UnitInfoEntry&) const override { return std::nullopt; }
    std::optional<bool> isNvSublimation(const UnitInfoEntry&) const override { return std::nullopt; }
    std::optional<int> totalElementResist(const UnitInfoEntry& e, int element) const override
    {
        const PerUnit* p = find(e);
        return p != nullptr ? std::optional<int>(::totalElementResist(p->snap, emptyBuffs, p->equip, element))
                            : std::nullopt;
    }
    std::optional<int> totalElementAtk(const UnitInfoEntry& e, int element) const override
    {
        const PerUnit* p = find(e);
        return p != nullptr ? std::optional<int>(equipElementAtkSum(p->view, element)) : std::nullopt;
    }
    std::optional<int> totalStatusResist(const UnitInfoEntry& e, int statusId) const override
    {
        const PerUnit* p = find(e);
        return p != nullptr ? std::optional<int>(::totalStatusResist(p->snap, emptyBuffs, statusId)) : std::nullopt;
    }
    std::optional<int> totalStatusResistNamed(const UnitInfoEntry& e, int which) const override
    {
        const PerUnit* p = find(e);
        if (p == nullptr)
            return std::nullopt;
        switch (which)
        {
        case 0:
            return totalStatusResistDeath(p->snap);
        case 1:
            return std::min(100, p->snap.passives.statusResistCharm());
        case 2:
            return std::min(100, p->snap.passives.statusResistStop());
        case 3:
            return std::min(100, p->snap.passives.statusResistBerserk());
        default:
            return std::nullopt;
        }
    }
    std::optional<std::vector<int>> tribeKillerPhysicsUpPer(const UnitInfoEntry&) const override
    {
        return std::nullopt;
    }
    std::optional<std::vector<int>> tribeKillerMagicUpPer(const UnitInfoEntry&) const override { return std::nullopt; }
};

void rosterBuildStores(RosterStores& stores, const std::vector<UnitInfoEntry>& entries)
{
    int deckNo = activeDeckNo();
    bool held  = false;
    for (const PartyDeckMember& m : partyDeck())
        held = held || m.deckId == deckNo;
    if (!held && !partyDeck().empty())
        deckNo = partyDeck().front().deckId;
    for (const PartyDeckMember& m : partyDeck())
        if (m.deckId == deckNo)
            stores.deckInstances.insert(m.instanceId);
    for (const UnitInfoEntry& e : entries)
    {
        RosterStores::PerUnit p;
        p.view             = unitView(e.masterId, std::atoll(e.instanceId.c_str()));
        BattleUnitState& s = p.snap;
        s.unitId           = e.masterId;
        // Off-battle: the client's field area is null with no BattleManager (fresh menu boot; a
        // post-battle stale manager is the caveat), so the host gate reads the term as off.
        s.state = -1;
        // Slot order is binary-proven (setters write CSV fields sequentially from token 0; getters
        // read elem*2/+0x2a and mapped-idx*2/+0x3c) -- the generator's own disclaimer notwithstanding.
        for (int i = 0; i < 8; ++i)
        {
            s.ownElemResist[i]       = p.view.master.elementResist[i];
            s.equipVcElemResist[i]   = equipElementResistSum(p.view, i + 1) + visionCardElementResistSum(p.view, i + 1);
            s.beastElemResist[i]     = beastElementResistSum(p.view, i + 1);
            s.equipVcStatusResist[i] = equipStatusResistSum(p.view, i + 1) + visionCardStatusResistSum(p.view, i + 1);
            s.beastStatusResist[i]   = beastStatusResistSum(p.view, i + 1);
        }
        for (int id = 1; id <= 8; ++id)
            s.ownStatusResist[id - 1] = p.view.master.statusResist[id - 1];
        s.beastStatusResist[8] = beastStatusResistSum(p.view, 9);
        s.deathResistTerm      = equipDeathResistSum(p.view) + visionCardDeathResistSum(p.view);
        rosterBuildPassives(s.passives, p.view);
        for (const UnitEquipSlot& es : p.view.equip)
        {
            if (es.item == nullptr || !es.owned)
                continue;
            EquipForPassive f;
            f.id           = es.item->id;
            f.category     = es.item->category;
            f.slot         = es.slot;
            f.isWeapon     = es.item->isWeapon();
            f.isOneHand    = es.item->isOneHandWeapon();
            f.twoHandOnly  = es.item->isTwoHandOnlyWeapon();
            f.twoHandKnown = es.item->twoHandKnown;
            for (int i = 0; i < 8; ++i)
                f.elemAtk[i] = es.item->elemAtk[i];
            p.equip.push_back(f);
        }
        stores.byInstance.emplace(e.instanceId, std::move(p));
    }
}
}  // namespace

namespace
{
// setenv/unsetenv are POSIX-only; MSVC's _putenv_s removes a variable when the value is empty
// (Microsoft Learn, _putenv_s). Same shape as apppaths::setEnv in app/AppPaths.cpp.
void clearEnv(const char* name)
{
#if defined(_WIN32)
    _putenv_s(name, "");
#else
    unsetenv(name);
#endif
}

void setEnvValue(const char* name, const char* value)
{
#if defined(_WIN32)
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
}
}  // namespace

int unitFilterCheck()
{
    const char* savedLevel = std::getenv("PROBE_UNIT_LEVEL");
    if (savedLevel != nullptr)
        clearEnv("PROBE_UNIT_LEVEL");  // the probe reads roster levels as authored, never the dev override
    printf("UNITFILTER: roster consumer over the live projection (%lld roster row(s))\n", playerState().unitRowCount());
    const auto& rows = playerState().listRows["UserUnitInfo"];
    std::vector<std::optional<UnitMasterRow>> masters;
    masters.reserve(rows.size());
    std::vector<UnitInfoEntry> entries;
    entries.reserve(rows.size());
    const auto cell = [](const std::map<std::string, std::string>& row, const char* key) {
        const auto it = row.find(key);
        return it == row.end() ? std::string() : it->second;
    };
    for (const auto& [instId, row] : rows)
    {
        UnitInfoEntry e;
        e.instanceId = std::to_string(instId);
        e.masterId   = std::atoi(cell(row, "unitId").c_str());
        e.level      = std::atoi(cell(row, "lv").c_str());
        e.favorite   = std::atoi(cell(row, "favorite").c_str());
        e.storage    = cell(row, "storage") == "1";
        masters.push_back(lookupUnitMasterRow(e.masterId));
        entries.push_back(e);
    }
    for (std::size_t i = 0; i < entries.size(); ++i)
        entries[i].master = masters[i].has_value() ? &*masters[i] : nullptr;

    UnitInfoList list;
    for (const UnitInfoEntry& e : entries)
        checkU("unitfilter: add roster row (no duplicate instance)", list.add(e));
    RosterStores stores;
    rosterBuildStores(stores, entries);

    const long long n = static_cast<long long>(entries.size());
    checkU("unitfilter: list size == roster rows", static_cast<long long>(list.size()) == n);
    checkU("unitfilter: type-all counts", list.getUnitTypeAllCount(false) == n && list.getUnitTypeAllCount(true) == n);
    checkU("unitfilter: normal/other partition",
           list.getUnitTypeNormalCount(false) + list.getUnitTypeOtherCount(false) == n);
    checkU("unitfilter: every roster master is normal type",
           list.getUnitTypeNormalCount(false) == n && list.getUnitTypeOtherCount(false) == 0);
    checkU("unitfilter: no warehouse rows",
           list.getWareHouseUnitTypeNormalCount() == 0 && list.getWareHouseUnitTypeOtherCount() == 0);
    checkU("unitfilter: count by master id",
           list.getCountWithUnitID(100000102) == 1 && list.getCountWithUnitID(999999999) == 0);

    // The client's get() composition, by hand (no host get()/sort exists yet): exclusion id 0 and
    // typeFlag 0 in this probe, then the system mask, the user filter, the category filter.
    enum class Verdict
    {
        Keep,
        Hide,
        Refuse
    };
    const auto compose = [&](const UnitInfoEntry& e, int mask, const SortFilter* filter) {
        if (mask != 0)
        {
            const auto sys = list.isSystemFilter(e, mask, false, &stores);
            if (!sys.has_value())
                return Verdict::Refuse;
            if (*sys)
                return Verdict::Hide;
        }
        if (filter != nullptr)
        {
            const auto user = UnitInfoList::isUserFilter(e, *filter, &stores);
            if (!user.has_value())
                return Verdict::Refuse;
            if (*user)
                return Verdict::Hide;
            if (list.isUserCategoryFilter(e, *filter))
                return Verdict::Hide;
        }
        return Verdict::Keep;
    };
    struct Tally
    {
        long long kept = 0, hidden = 0, refused = 0;
    };
    const auto sweep = [&](int mask, const SortFilter* filter) {
        Tally t;
        for (const UnitInfoEntry& e : entries)
        {
            switch (compose(e, mask, filter))
            {
            case Verdict::Keep:
                ++t.kept;
                break;
            case Verdict::Hide:
                ++t.hidden;
                break;
            case Verdict::Refuse:
                ++t.refused;
                break;
            }
        }
        return t;
    };

    {
        const Tally t = sweep(0x2000, nullptr);  // hide-stored (the unit list screen's mask)
        checkU("unitfilter: system mask 0x2000 keeps all, refuses none", t.kept == n && t.refused == 0);
    }
    {
        const Tally t = sweep(0x2040, nullptr);  // bits 6+13 (the party-select screen's mask)
        checkU("unitfilter: system mask 0x2040 keeps all, refuses none", t.kept == n && t.refused == 0);
    }
    {
        const Tally t = sweep(0x10, nullptr);  // bit 4 hides units in the ACTIVE deck
        printf("UNITFILTER: system mask 0x10 kept %lld hidden %lld refused %lld\n", t.kept, t.hidden, t.refused);
        checkU("unitfilter: system mask bit 4 partitions by the active deck",
               t.kept + t.hidden == n && t.refused == 0 &&
                   t.kept == n - static_cast<long long>(stores.deckInstances.size()));
    }
    {
        const Tally t = sweep(0x1, nullptr);  // bit 0 is outside the ported known bits: refuses
        checkU("unitfilter: system mask bit 0 refuses (unported bit)", t.refused == n);
    }
    {
        SortFilter cat;
        cat.setCategoryIds({40});
        const Tally t = sweep(0, &cat);
        printf("UNITFILTER: category {40} (sword) kept %lld refused %lld\n", t.kept, t.refused);
        // Independent recount of unit_index f[33]: exactly Rain, Dark Fina, Paul and Sabin carry 40.
        checkU("unitfilter: category filter keeps the sword-capable", t.kept == 4 && t.refused == 0);
    }
    const auto armRun = [&](int idx, int value) {
        SortFilter f;
        f.setFilterValue(idx, value);
        return sweep(0, &f);
    };
    {
        const Tally t = armRun(5, 1);  // has-equipped ladder, bit 0
        checkU("unitfilter: arm 5 bit 0 keeps the seven equipped (one bare roster unit)", t.kept == 7);
    }
    {
        const Tally t = armRun(24, 1);  // leader-skill ladder, bit 0
        checkU("unitfilter: arm 24 bit 0 keeps only the leader-skill unit", t.kept == 1);
    }
    {
        const Tally t = armRun(25, 1 << 2);  // class-up ladder, bit 2 (ExbonusUtil::isPossibleExbonus)
        checkU("unitfilter: arm 25 bit 2 refuses (exbonus subsystem unported)", t.refused == n);
    }
    {
        const Tally t = armRun(3, 1);  // raw-trust ladder, bit 0: trust 0 meets no needPoint
        checkU("unitfilter: arm 3 bit 0 keeps none at zero trust", t.kept == 0 && t.refused == 0);
    }
    {
        const Tally t = armRun(18, 1);  // mix-trust ladder, bit 0: same zero-trust fixture
        checkU("unitfilter: arm 18 bit 0 keeps none at zero trust", t.kept == 0 && t.refused == 0);
    }
    for (int idx = 0; idx < UnitInfoList::kUserFilterIndexCount; ++idx)
    {
        if (idx == UnitInfoList::kUserFilterSkippedIndex)
            continue;
        const Tally t = armRun(idx, -1);  // the arm's full ladder mask
        printf("UNITFILTER: arm %2d kept %lld hidden %lld refused %lld\n", idx, t.kept, t.hidden, t.refused);
        if (idx == 9 || idx == 23)
            checkU("unitfilter: client no-op arms keep all", t.kept == n);
        else if (idx == 22)
            checkU("unitfilter: arm 22 refuses (no tribe-killer producer)", t.refused == n);
        else if (idx == 19)
            checkU("unitfilter: arm 19 refuses (no special-reward projection)", t.refused == n);
        else if (idx == 1 || idx == 2 || idx == 16)
            checkU("unitfilter: resist-total arms answer (refused 0)", t.refused == 0);
        else if (idx == 3 || idx == 18)
            checkU("unitfilter: trust arms answer on the fixture-zero equivalence", t.refused == 0);
    }
    if (savedLevel != nullptr)
        setEnvValue("PROBE_UNIT_LEVEL", savedLevel);
    printf("UNITFILTER: %d failure(s)\n", g_fail);
    return g_fail;
}
