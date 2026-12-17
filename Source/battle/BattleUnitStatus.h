// BattleUnitStatus.h -- the UNIT-MENU status fold (AX-244a): `GameUtils::setUnitStatus` 0x19dcc90 draws six
// totals (`getTotal{Hp,Mp,Atk,Def,Intl,Mnd}`) plus the add-delta mini; this is that total, from one UnitView,
// menu/battle-independent. The client order lives in `statTotalWithBuffs` (BattleBuffs.h).

#pragma once

struct UnitView;

/** The six totals and the add-delta, indexed HP, MP, ATK, DEF, MAG, SPR -- the host's statIndex order 0..5. */
struct UnitStatusTotals
{
    long long total[6] = {};
    long long add[6]   = {};
};

/** `unitMenuStatusTotals(v)` -- the full fold: base curve + passive percents + equipment flats/percents in
 *  the client's order; `add[i]` is the client's `getTotalAdd*` delta (limitEx 0 in our states). */
UnitStatusTotals unitMenuStatusTotals(const UnitView& v);
