// UnitDetailFold.h -- the Pilot-A status<->detail overlay's pure fold. The client's
// `UnitDetailScene` detail/passive pages read ONE object -- `UnitInfoBase::getStat*`/`getEquip*`/`getBeast*`
// -- and this is that read from one UnitView, menu-side. The UI (Stage 5) consumes it; nothing recomputes it.

#pragma once

struct UnitView;

/** The locked breakdown (contract `## Pilot A Stage 3 contract` -- field names are the API). The six entries
 *  run in host statIndex order: hp, mp, atk, def, mag, spr. */
struct UnitStatusBreakdown
{
    long long total[6]        = {};  // unitMenuStatusTotals(v).total -- the regression-unchanged Status page
    long long origin[6]       = {};  // base curve (unitStatAt) + nvEx (0 in the save schema)
    long long ex[6]           = {};  // equipment flats (unitEquipFlatStat); spec-down 0 in the host data
    long long esper[6]        = {};  // getBeastParamUp 0x1c293dc -- 0 without a linked esper (named gap)
    long long visions[6]      = {};  // getVisionCardHp 0x1da958c -- 0 without a vision card (named gap)
    long long limitNum[6]     = {};  // getExt* 0x1968108 -- no save column
    long long limitMaxBase[6] = {};  // master UnitMst::getExtHp 0x1cf9418 = stats tuple slot 2 (Ext)
    long long overLimit[6]    = {};  // getOverLimit* 0x1968188 -- no save column
    bool rateUp[6]            = {};  // checkEquipUpLimit 0x1a7cd20 bits (atk 0, def 1, mag 2, spr 3, hp 4, mp 5)
    int equipStatType         = 4;   // checkEquipStatType 0x25e5aa0: 2 DHTDH, 0 DH, 1 TDH, 3 TDW, 4 EQSTATS
    int statPer[6]            = {};  // getStatUpPer(enum, false) 0x1dc8fb8 -- uncapped left column
    long long statValue[6]    = {};  // getStatUp 0x1dc9040 = calcPercent(origin, getStatUpPer(enum, true))
    int tdPer[6]              = {};  // the passive page's right-column percent (lists 13/70/99/10003/69)
    long long tdValue[6]      = {};  // getEquipStatUp 0x1dc90c0 / getDualWieldStatusUp 0x1dc99b8
};

/** `unitDetailStatusBreakdown(view)` -- the whole overlay read, in the client's operation order. */
UnitStatusBreakdown unitDetailStatusBreakdown(const UnitView& view);

/** `runUnitDetailFoldSelfCheck()` -- PROBE_MODE=unitdetailfold: the two acceptance fixtures (the contract's
 *  table, re-derived independently by the wave gate), printed line-for-line; 0 PASS, 1 FAIL. */
int runUnitDetailFoldSelfCheck();
