// ClientData -- the client's own DATA readers, engine-free: every rule came from `libgame.so` and an oracle run,
// so the oracle runs the code the host runs, not a transcription. Why its own module: `HostData.h` was that
// code's old home but includes `MainScene.h` (the Axmol umbrella) for `ax::FileUtils`/`ax::Vec2`, so a harness
// TU including it cannot link without the engine; this header is the std-only boundary -- `tools/stat_runner.cpp`
// and the scenario runner link it directly, and `HostData.h` includes it and keeps the player-state/file-IO
// half. Nothing here may include an `ax::` type. Here: `SkillEffectRow` and its parsers, the pt-arm readers
// over a row's `Ha9G5sCS`/`2kq0BpnD` columns, and `skillTargetIsAlly`; the file readers stay in `HostData.cpp`.
// Tokens, arm addresses and evidence sit on their declaration -- FFBEWW facts, one home.

#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <vector>

struct UnitIdentity
{
    bool found  = false;
    bool hasEn  = false;
    bool hasArt = false;  // the artifact resolved a sprite directory for this unit
    int rarity  = 0;
    // NV type -- `UnitMst::getNvType` 0x1cf9954, token `5Mgpv8hJ` (= the acquire row-nvType token; one enum).
    // ATTENUATION, not equality: a non-NV unit skips acquire rows with nvType > 0, an NV unit filters nothing;
    // 0 = non-NV. NOT here: the series root's rarity (`getFirstGetRarity` 0x1dd2a88), deliberately unread.
    int nvType = 0;
    // The MATERIAL class -- `UnitMst::getUseType` 0x1cf9064 (`ldrb +0x138`, token `2odVXyT8`). 0 = a real
    // unit, 1 = a stat "pot", 2 = a gil "snapper" (3,257 / 49 / 5 of the 3,311 rows). The roster counts
    // partition on it: getUnitTypeNormalCount is 0, getUnitTypeOtherCount is 1 or 2.
    int useType = 0;
    // `UnitMst+0x100` (`getJoinParty`, token `wSB84Usi`): 1 = the unit may be used in a party. Read by
    // `UnitMst::isComposable` and by `UserUnitInfoList::isSystemFilter` bits 6 and 8.
    int joinParty = 1;
    // The four remaining `UnitMst::isComposable` inputs: the six param-up counts (+0x4e..+0x58, a CSV),
    // `adjustParamMax` (+0xd8), `adjustMixLbExp` (+0xe0), `affinityType` (+0x1b8).
    std::string adjustParamUp;
    int adjustParamMax = 0;
    int adjustMixLbExp = 0;
    int affinityType   = 0;
    // The two affinity entry strings (`9mu4boy7` / `C74EmZ1I`, f[44]/f[45]): slot 0 then slot 1
    // (`setAffinityInfo` 0x1cf8d1c). Carried as strings like `adjustParamUp`; the converter parses them.
    std::string affinityInfo;
    std::string affinityInfo2;
    // `isUserFilter` arm 20's value: the MINIMUM `getRare()` among the SERIES' non-NeoVision members, or 6 when
    // every member is NeoVision (nvType 1|2). Derived in `unit_model.py` -- NOT the series root's `rare`.
    int seriesRarity = 0;
    // Four magic levels, one per magic type (0 = not usable). `UnitMst::getMagicLevel(i)` is 1-based over the
    // u16 array at +0x24 that `setMagicLevel` fills from the `5VtY0SIU` CSV, so getMagicLevel(3) is index 2.
    std::array<int, 4> magicLevels{};
    // `UnitMst+0x218` (`getLeaderSkillId`), 0 = none. `isHaveLeaderSkill` is exactly `id != 0`.
    int leaderSkillId = 0;
    // The class-up ladder, i.e. `SortFilter` arm 25's two predicates already resolved by the mill: does a
    // F_UNIT_CLASS_UP_MST row exist for this unit's rarity-7 mate (bit 0) and for its NV-shift base (bit 1). The
    // leaves' gates and their inert date test are folded in -- see `scripts/unit_model.py`.
    bool has7StarClassUp   = false;
    bool hasNvShiftClassUp = false;
    // True only once an artifact actually carried those two columns, so `UnitMasterRow::classUpKnown` can refuse
    // rather than let a default `false` read as "no class-up row" and hide the unit.
    bool classUpKnown = false;
    // Eight element resistances / eight status resistances, straight from the master (values can be negative).
    // Identified by exact value equality against ExviusReborn for all 3,311 shared ids; the SLOT ORDER and any
    // clamping are inference (queue_detail).
    std::array<int, 8> elementResist{};
    std::array<int, 8> statusResist{};
    // The unit's ALLOWED EQUIP CATEGORIES as the CSV the master carries (`yY7U9TsP`), e.g.
    // "1,2,3,9,15,...". `UserUnitInfoList::isUserCategoryFilter` 0x1d86534 intersects it with the filter's ids.
    std::string equipCategories;
    // The LIMIT BURST the battle ability menu opens with: `UnitMst::setLimitBurstID` 0x1cf95d0 =
    // `str w1,[x0,#0xd0]`, token `PR2HIc71`; the value keys `F_LIMITBURST_MST`, and the display name is
    // `F_TEXT_LIMIT_BURST_NAME`'s `MST_LIMITBURST_NAME_<id>` (both joined into `unit_index.tsv`).
    int limitBurstId = 0;
    // The per-record LB-crystal check count -- `UnitMst::getDropCheckCnt` 0x1cf97f8 (`ldrb +0x170`, token
    // `DjNRx0d6`). `DamageData::update` 0x1b2d010 rolls this many drop checks per damage instance (category 1);
    // a monster reads its skill's `+0x11c` instead. 0 = no row carried it (the host then rolls once).
    int dropCheckCnt = 0;
    std::string limitBurstName;
    // The BURST'S ICON FILE, joined in the artifact the way the client joins it: `F_LIMITBURST_MST`'s
    // `0HUPxDf1` is an icon id and `F_ICON_MST` maps it to a file (all 3,584 burst rows in this vintage
    // carry `700000000` -> `limit_00000.png`). Empty = the join found nothing, which the caller reports.
    std::string limitBurstIcon;
    // Burst FLAVOUR TEXT -- `MST_LIMITBURST_DESCRIPTION_<skillId>` via `GameUtils::getLimitBurstString` 0x19ecc68
    // -> `LimitBurstMst::getDescription()` 0x19ecf5c, as the menu row's `SkillData::setExplain` (`setLimitBurstList`
    // 0x2010674), drawn by `BattleSkillFrameObj::getItemExplain` 0x2035df8; empty only with no text-table key.
    std::string limitBurstDesc;
    // `F_UNIT_MST` `a9qg8vnP` -> `UnitMst+0xb8` -- the tribe id LIST as the client stores it (a
    // comma-separated string; `BattleUnit::isTribe` 0x1bca88c parses exactly this with `parseList(s, ",")`
    // and tests membership). Empty when the artifact predates the column.
    std::string tribe;
    int maxLv      = 0;  // level cap of this rarity
    int growthType = 0;  // `F_UNIT_MST` `uk6Wh8mw` -- SELECTS the shared curve; 4 values in use
    std::string nameEn;
    std::string nameJp;
    std::string series;
    // `UnitMst::getDispOrder()` 0x1cf9648 = `ldr w0,[x0,#0xe8]` (token `Z0EN6jSh`), the detail
    // header's "No." digits (`setSubHeaderUi` 0x25c3164 executes `IntToString(*(int*)(UnitMst+0xe8))`).
    // NOT the unit id and not an acquisition order: Rain 2* = 1, Rain 6* (100000106) = 383.
    int dispOrder = 0;
    // Max `rare` over every `UnitMst` row sharing this unit's `unitSeries` (`UnitMst+0xec`):
    // `UnitMstList::getMaxUnitRarityAtMst` 0x1cfd4a8 -> `getMaxUnitRarityAtSeriesId` 0x1cfd4b0 -> the
    // map `setMaxRarity` 0x1cfd1e8 keeps. The detail header hides stars past this count on a non-NV unit.
    int seriesMaxRarity = 0;
    // The game title (`UnitMst+0x134`, token `taQ69cIx`; 11001 = FFBE): user-filter arm 15's ladder.
    int gameTitleId = 0;
    std::string assetDir;  // DISCOVERED from `unit_cgg_<id>.csv`, never tabulated
    // The six stat tuples, artifact order: HP, MP, ATK, DEF, MAG(=Intl), SPR(=Mnd). Each holds FOUR values
    // -- slots Min, Max, Ext, OverLimitMax -- of which only the first two are per-unit data this corpus
    // holds.
    std::string stats[6];
    // The job/role join. `idRole` is a comma list (1-3 entries, `0` = none) and the three role
    // fields are PARALLEL, so index i of each describes role i -- the host can never pair a name with the
    // wrong icon. The frames are the referenced table's own filenames (`F_UNIT_ROLE_MST.fRoJpV53`).
    std::string jobId;
    std::string jobEn;
    std::string jobJp;
    std::string roleIds;
    std::string roleEn;
    std::string roleIcons;
};

namespace clientdata
{
// `CommonUtils::parseList`'s shape, as the readers need it: `splitOn` keeps empty segments, `splitNonEmpty`
// trims and drops them (the `@`-chained rows carry `...&...@...`). One definition, shared by this module and
// `HostData.cpp`'s file readers (its AI-row parser uses the same splitter) -- the two cannot drift.
std::vector<std::string> splitOn(const std::string& s, char sep);
std::vector<std::string> splitNonEmpty(const std::string& s, char sep);
}  // namespace clientdata

std::string envStr(const char* name, std::string fallback);

int statSlot(const std::string& tuple, int slot);

// ---- the shared growth curves (`unit_growth.tsv`) -----------------------------------------------------
// `F_UNIT_GROW_MST`: `UnitGrowMst::getGrowthRate` 0x1d018bc fed by `GameUtils::getUnitParamFromLv` 0x19f02dc;
// no per-level checkpoints -- `growthType` + `maxLv` SELECT a shared curve; -1 when absent, never invented.
int unitGrowthPct(int growthType, int maxLv, int level);
// `stat(slot, L) = min + (max - min) * pct / 100` -- the client's own formula at 0x19f0518..0x19f0544
// (signed, truncating /100). `statIndex` 0..5 = HP, MP, ATK, DEF, MAG, SPR; slots 0/1 of
// `UnitIdentity::stats[statIndex]` are Min/Max. -1 when the tuple is short or the curve is absent.
int unitStatAt(const UnitIdentity& unit, int statIndex, int level);

// Trim ASCII whitespace in place -- the splitters' helper, and `PlayerState`'s inline reader uses it too.
void trimInPlace(std::string& s);

// ---- the per-skill invocation record (`5A8SmwyC` on a skill's own MST row) ----------------------------
// `BattleUnit::playBattleEffect` 0x1ba8560 parses it; at 0x1ba8b1c it calls `playBattleEffectWithGroupID`
// 0x19f3898, so f1 is an `F_EFFECT_GROUP_MST` row, NOT `F_EFFECT_MST`.
struct SkillEffectSegment
{
    int phase         = 0;  // the `@` phase this segment belongs to (the client queues one action per phase)
    int frame         = 0;  // f0 -- 60 fps frames, added to the caller's own frame argument
    long long groupId = 0;  // f1 -- an `F_EFFECT_GROUP_MST` id (the group table schedules the real effects)
    int field2        = 0;  // f2 -- selects the group call's mode (2 vs 3) and the layer band (50 vs 2000)
    int placement     = 1;  // f3 -- the placement code: 1 = the TARGET, 3/7 = the caster (`playBattleEffect`)
    std::string field4;     // f4 -- carried as a string by the client; unused on the battle path
};
// ---- the damage schedule (`a9DvZ70c`) -----------------------------------------------------------------
// `readParam` 0x19622d0 -> `setDamageFrame` 0x19626cc; `getDamageList` 0x1bcfed4 splits `-`/`:`: [0] frame 60fps,
// [1] percent (census 100), [2] setPos, [3] setType; `@` per phase (`getDmgDivCnt` 0x1b40b0c), unmodelled.
struct DamageDivision
{
    int frame   = 0;
    int percent = 0;
    int pos     = 0;
    int type    = 0;
    int phase   = 0;  // the `@` phase this division belongs to -- the client queues ONE ACTION per
                      // phase (`BattleUnit::readySkill` 0x1bc7414), so a phase's damage lands on its own clock
};
struct SkillEffectRow
{
    bool found   = false;
    long long id = 0;
    std::string name;  // the row's own name column, for the log
    std::string raw;   // the whole `5A8SmwyC` string, verbatim -- what was actually read
    std::vector<SkillEffectSegment> segments;
    // Grammar: `@` OUTER -- a PHASE split at `BattleUnitSkill::setEffectFrame` 0x1b6f40c (literal 0x2f39e85), one
    // action per phase (`readySkill` 0x1bc7414); `&` INNER (`divEffectFrames` 0x1b421e8, literal 0x309cc46),
    // played on the ACTION's clock. L1 gate: `Isb1GDe2` -> `getAttackType` (+0x144, `+0x164`), skipped if absent.
    bool haveAttackType = false;
    int attackType      = 0;
    // The skill's OWN ELEMENT CSV -- `Jn6BbR2P` -> `SkillMstBase+0x150`: eight 0/1 fields, position i = element
    // i+1 (same shape as the equipment `elementInflict`). `getActElemsCsv` 0x1befbf4: attack type 1/3 MERGE it
    // over the base, type 2 returns it ALONE (absent behaves like 2). Read here first, by design.
    std::string elementCsv;
    bool haveElementCsv = false;
    // `yjY4GK3X` -> `SkillMstBase::getSkillType` (+0x64): the fine `before_turn_<family>_<kind>` terms' kind.
    int skillType          = 0;
    bool haveSkillType     = false;
    int phaseCount         = 0;      // `@`-separated phases in `5A8SmwyC` (>= 1 when any segment parsed)
    bool phasedQueueUnread = false;  // phaseCount > 1: sequential phases, one CGS each (motion type +0x174 unread)
    // The row's per-phase TARGET codes (`a4hXTIm0`), verbatim -- the column IS the target (`setTarget` 0x1c45e88
    // writes +0x70), NOT the process types (`2kq0BpnD` -> `setProcessType` 0x1c45f18 -> +0xa8, unread here).
    // Ally side only when EVERY `@` phase is non-1 -- a HOST READING (`skillTargetIsAlly`), validated 0.00/0.10/0.91%.
    std::string targetCodes;
    // The process type and the param CSV: `2kq0BpnD` -> `setProcessType` 0x1c45f18 writes +0xa8, `Ha9G5sCS` ->
    // `setProcessParam` writes +0xd8. Both are `@`-split per PHASE (the type compounds: `1@33`, `95@149@149`), so
    // both stay VERBATIM -- the client splits them at `BattleUnitSkill::createParams` 0x1b6eca0.
    std::string processTypeRaw;
    std::string paramCsv;
    std::string damageRaw;  // the whole `a9DvZ70c` string, verbatim -- what was actually read
    std::vector<DamageDivision> damageDivisions;
    int damagePhaseCount       = 0;      // `@`-separated parts in `a9DvZ70c`
    bool damageSeparatorUnread = false;  // a `&` was present in the damage string -- still unread (1 row)
    std::string why;                     // one line for the run log: what was read, or which token was absent
    // LB-only (`F_LIMITBURST_LV_MST`): the level row carries `Ha9G5sCS` (not `5A8SmwyC`/`a9DvZ70c`/`a4hXTIm0`/
    // `2kq0BpnD`, those stay from the base row), the gauge max `7LIoPpG9` (`getCost` +0x24, 800/1000/3000) and
    // `T3Zcf40Q` (`getNeedExp` +0x40 = LB LEVEL EXP, not the gauge); `paramCsv` is OVERRIDDEN from this row.
    int lbLevel = 0;  // `7wV3QZ80` of the level row used; 0 = none (the base row stands)
    int lbCost  = 0;  // `7LIoPpG9` -> `getCost` (+0x24) -- the gauge maximum
};

/**
 *  The `@` / `&` / `-` grammar WITHOUT a table: `skillEffectRow` reads a row's hashed columns and hands them
 *  here, so a record from anywhere else (the fixture's monster-skill row carries the same five strings)
 *  becomes the same playable `SkillEffectRow`; `source` names the record in `why`. */
SkillEffectRow parseSkillEffectRecord(long long id,
                                      const std::string& name,
                                      const std::string& effectRaw,
                                      const std::string& damageRaw,
                                      const std::string& targetCodes,
                                      const std::string& processTypeRaw,
                                      const std::string& paramCsv,
                                      const std::string& source);

/**
 *  The physical coefficient: the **pt = 1 arm** (`procCommand` 0x1b90950) reads `Ha9G5sCS` comma tokens in
 *  order and takes **`[6]` as the float COEFFICIENT** (`calcAttack` 0x1b90a54, 0x1b90a18-1c); LB rows carry it
 *  (180) because of the `LbCrystal`/`SummonCrystal` fields; `@` splits it per phase. False if no phase is pt=1. */
bool physicalCoefficient(const SkillEffectRow& row, float& out, std::string& note);

/**
 *  The arm's numerator, **pt = 102** (1,238 `F_ABILITY_MST` rows): arm **0x1b9aae8** reads `StrToInt(+0x00)` as
 *  the PERCENT, `toNumber<long long>(+0x18)`, `StrToFloat(+0x30)`; `calcAttack` **0x1b26b44** sums it (added at
 *  0x1b26c90, no ATK stat) over `min(tok[1], trunc(calcPercent(ATTACKER def, tok[0])))` -- INVERTED for `atk`. */
bool attackParamsPt102(const SkillEffectRow& row,
                       long long attackerDef,
                       long long& base,
                       float& coefficient,
                       std::string& note);

/**
 *  pt = 21 (0x1b924c4): `token[0]` -> `setReviseAtkPer`, `token[1]` -> `setReviseAtkAdd`, `token[2]` -> the
 *  COEFFICIENT (an int), `token[3]` -> `setReviseDefDownPer` (what `getIgnoreDefPer()` forwards to); `+0xe8c = 1`
 *  set unconditionally, then `calcAttack(u, u, float, bool×4)` 0x1b27198 with all four bools true. */
bool attackParamsPt21(const SkillEffectRow& row,
                      float& coefficient,
                      int& reviseAtkPer,
                      int& reviseAtkAdd,
                      int& ignoreDefPer,
                      std::string& note);

/**
 * pt = 70's arm (0x1b96a10): `token[0]` -> `setReviseIntlPer`,
 * `token[1]` -> `setReviseIntlAdd`, `token[2]` -> the COEFFICIENT (int), `token[3]` ->
 * `setIgnoreMdefPer` (`BattleUnit+0x930`, applied by `calcMagic`). The arm then calls `calcMagic`.
 */
bool attackParamsPt70(const SkillEffectRow& row,
                      float& coefficient,
                      int& reviseIntlPer,
                      int& reviseIntlAdd,
                      int& ignoreMdefPer,
                      std::string& note);

/**
 *  pt = 113 (0x1b9b72c): `token[0]` -> the COEFFICIENT as a **float** (`StrToFloat`), `token[1]`/`token[2]` -> two
 *  chance/threshold gates against a 0..100 roll (ints compared as floats -- unmodelled, named), `token[3]` ->
 *  `setIgnoreMdefPer` (the `BattleUnit+0x930` writer pt=70 shares); 4 tokens needed, fewer leaves it 0. */
bool attackParamsPt113(const SkillEffectRow& row, float& coefficient, int& ignoreMdefPer, std::string& note);

/**
 *  Magic coefficient: **pt = 15** (`0x1b925ec`, -ga/-ja family) is **token[5] AS AN INTEGER** (`mov w19,w0`
 *  0x1b9269c -> `scvtf` -> `calcMagic` 0x1b926f4); **pt = 1016** (`0x1ba21b8`) is **token[0]** + a morale
 *  accumulator we have no data for; **pt = 23** (`0x1b92bd0`) is token[3] only on `isTribe(token[0])`, else 100.0. */
bool magicCoefficient(const SkillEffectRow& row, float& out, std::string& note);

/**
 * the RECOVER pair from the same `Ha9G5sCS` the coefficient readers slice -- the pt=2 arm's two operands
 * (`toNumber<int64>` at the array's +0x30 and `StrToFloat` at +0x48 = tokens 2 and 3 of the FIRST `@` phase).
 * `note` carries what was read, so a miss is visible rather than silently zero.
 */
bool recoverParams(const SkillEffectRow& row, long long& flatAdd, float& coefficient, std::string& note);

/**
 *  pt=25's DRAIN pair, same `Ha9G5sCS`: the arm (`procCommand`'s pt=25 entry, 0x1b90f14) reads `StrToInt(+0x00)`,
 *  `StrToFloat(+0x18)`, `StrToInt(+0x30)` and rolls 1..100 against the third -- token[0] the ABSORB PERCENT,
 *  token[1] the COEFFICIENT, token[2] the CHANCE; an observation of the original is the acceptance. */
bool drainParams(const std::string& paramCsv,
                 int& absorbPercent,
                 float& coefficient,
                 int& chancePercent,
                 std::string& note);
// HOST READING of a record's target side: true when ALL the record's `@` phases (`a4hXTIm0`) carry a non-1 TARGET
// code (1 = the enemy) -- the column IS the target (`setTarget` +0x70), the process types are `2kq0BpnD` -> +0xa8,
// unread here. Validated on placement-2 rows: F_MAGIC 0.00%, F_ABILITY 0.10%, F_LIMITBURST 0.91% (dual misses).
bool skillTargetIsAlly(const SkillEffectRow& row);
