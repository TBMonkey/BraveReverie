// DamageCalc -- the client's own damage arithmetic, ported (`BattleCalc::calcAttack` 0x1b26b44, `calcMagic` 0x1b27e10).
// Every branch cites the instruction it mirrors; the full reading and the modifier sources are
// `docs/battle_damage_model.md`, and the verification status is `docs/design/battle/damage_verification.md`.
// The formula: `val = ((coefSum/100)·min(atk,INT_MAX)²·(weapon/100))·lvl/def·rnd/100`, then `floor(val)` (`fcvtms`
// 0x1e2b694 -- FLOOR, not truncation), then in double two additive percentages, the LB percentage and four
// multiplicative ones (element coefficient, element resist, equipment, break), each factor computed in FLOAT32 and
// widened. The magic twin is NOT a stat swap (numerator `getTotalIntl`, divisor the DEFENDER's `getTotalMnd`). Not
// here: `clampDamage` (the scene applies it) and the crit rider (the caller's).

#pragma once

#include <string>
#include <utility>
#include <vector>

// `CommonUtils::calcPercent(double, float)` 0x1e2db8c -- the fraction `v·p/100` in double, shared with the
// skill readers below so the rule has ONE home (its body, and the `p == 100.0f` identity, are documented in
// DamageCalc.cpp's own header comment and were read whole).
double calcPercent(double value, float percent);

struct DamageInputs
{
    // ---- THE OPERANDS (the client's own sources; named so the wrong stat family cannot be passed) --------
    long long atk     = 0;       // the attacker's TOTAL: `getTotalAtk(1, isLbAction)`
    long long def     = 0;       // the target's TOTAL: `getTotalDefE(1,1,1)` -- the ignore-DEF step is applied HERE
    float coefficient = 100.0f;  // the caller's float argument: the skill's own coefficient (`param+0x90`)
    int actionStatusCoefficient = 0;  // `BattleActionStatus::getCoefficient()` (vtable +0x10): when `>= 1` it
    // `getWeaponFluctuation()` (slot 0x5b0) is NOT a weapon stat: a per-hit random around 100, overridden by
    // `getJumpBothHandWeaponFluctuation()` (0xd40) when >= 101 and larger, exactly 100 when the gating bool is clear.
    // The host supplies it from the equipped `hitRange`; the jump getter is `mov w0,#100`, so the combine is a no-op.
    float weapon  = 100.0f;
    int level     = 0;  // the attacker's `getUnitLevel()`
    int limitExLv = 0;  // ... plus `getUnitLimitExLv()`

    // ---- the coefficient ups (the client's four getters; 0 when nothing grants them) ----------------------
    int coefficientUp           = 0;  // `getCoefficientUp(isLb, false)`
    int lbCoefficientUp         = 0;  // `getLBCoefficientUp(isLb, false)`
    int coefficientUpByMorale   = 0;  // `getCoefficientUpByMorale(isLb)`
    int lbCoefficientUpByMorale = 0;  // `getLBCoefficientUpByMorale(isLb, false)`

    // ---- the ignore-defence step (0x1b26c58..0x1b26ccc), applied to `def` inside ---------------------------
    int ignoreDefPer = 0;  // `getIgnoreDefPer() >= 1` -> def −= per%

    // The twin's own operands: the numerator square is the attacker's `getTotalIntl(1,1,1)`, the DIVISOR the
    // DEFENDER's `getTotalMnd(1,1,1)` with `getIgnoreMdefPer` (0x11f0) and `getMdefUpPer`, then `max(·,1)`. Everything
    // after is the same arithmetic; this overload never calls `getCoefficient`, so that term is attack-only.
    long long intl    = 0;      // the attacker's `getTotalIntl(1,1,1)` (the host state's `mag`)
    long long mnd     = 0;      // the DEFENDER's `getTotalMnd(1,1,1)` (the host state's `spr`)
    int ignoreMdefPer = 0;      // `getIgnoreMdefPer()` (slot 0x11f0) >= 1 -> mnd −= per%
    int mdefUpPer     = 0;      // `BattleUnitBuffList::getMdefUpPer()` -> mnd += per% of the reduced value
    bool isIgnoreDef  = false;  // `isIgnoreDef()` -> def += per%  (the client's second, inverse branch)

    // ---- THE MODIFIERS (percentages; 0 = neutral) ----------------------------------------------------------
    float reviseDamagePer     = 0.0f;   // `BattleActionStatus::getReviseDamagePer` -- additive
    int damageUpPer           = 0;      // `BattleUnit::getDamageUpPer` -- additive
    int lbDamageUpPer         = 0;      // `BattleCalc::getLbDamageUpPer` -- additive, sign honoured (LB actions only)
    int elementCoefficientPer = 0;      // attacker vtable slot 0xcc0 -- multiplicative
    int elementResistPer      = 0;      // target slot 0xcd8 (arg = attacker) -- multiplicative
    int equipDamageChangePer  = 0;      // target slot 0xce0 (arg = attacker) -- multiplicative, ALWAYS applied
    int breakDamageUpPer      = 0;      // attacker slot 0xce8 -- multiplicative, only when the target is broken
    int breakTakenDamageUpPer = 0;      // target slot 0xcf0 (arg = attacker) -- ditto
    bool targetIsBreak        = false;  // the target's slot 0xd38 gate for the two break terms
};

/**
 * The client's arithmetic, one call. Returns the damage before `clampDamage` and before the bad-state/crit
 * riders -- i.e. exactly what `calcAttack` stores through `DamageParam::setDamage` (vtable slot +0xb8).
 */
long long damageCalc(const DamageInputs& in);

/**
 * The magic twin -- `calcMagic(BattleUnit*, BattleUnit*, float, long long, bool x5)` 0x1b27e10: a DELIBERATE COPY of
 * `damageCalc`'s spine, because the attack path is audited instruction-by-instruction and a refactor is how such a
 * path silently changes. It differs where the client does: the divisor's own steps and the `intl` numerator.
 */
long long damageCalcMagic(const DamageInputs& in);

/**
 * The recover (heal) calculator -- `calcMagicRecover` 0x1b2847c: `d9 = 0.1·intl + 0.5·mnd`, `r = getRandom(85,100)`,
 * `s = d9·(coefficient/100) + flatAdd`, `v = s·r/100` (then a TFA-only modifier, not modelled). The operands are the
 * row's `Ha9G5sCS` -- pt=2's token[2] is the FLAT ADD, token[3] the COEFFICIENT. The result goes to `setRecover`.
 */
struct RecoverInputs
{
    long long intl    = 0;       // the CASTER's `getTotalIntl(1,1,1)`
    long long mnd     = 0;       // the CASTER's `getTotalMnd(1,1,1)`
    float coefficient = 100.0f;  // the row's token[3]
    long long flatAdd = 0;       // the row's token[2]
    // `calcMagicRecover` sums ALL FOUR coefficient getters into the coefficient in float32 before the `/100`
    // (0x1b284fc..0x1b28560). A heal is not an LB, yet the getters are asked with isLb true -- the call site must use
    // (1,1) for `getCoefficientUp`/`getLBCoefficientUp`, (1) for Morale 5010 and (1,0) for 5011.
    int coefficientUp           = 0;  // `getCoefficientUp(1,1)` -- passive list 73 + buff 219
    int lbCoefficientUp         = 0;  // `getLBCoefficientUp(1,1)` -- buff 384
    int coefficientUpByMorale   = 0;  // `getCoefficientUpByMorale(1)` -- buff 5010
    int lbCoefficientUpByMorale = 0;  // `getLBCoefficientUpByMorale(1,0)` -- buff 5011
};

long long damageCalcRecover(const RecoverInputs& in);

/**
 * The client's own roll: `getRandom(85,100)` 0x1b26cf0, INCLUSIVE, so the multiplier is [0.85, 1.00], applied last.
 * (At rnd = 100 the float32 round-trip is not exactly the identity (audit C5), so it can exceed the base by ~1; the
 * port keeps the same operations.) The host uses a fixed seed; `PROBE_DMG_SEED=<n>` reseeds it for an A/B.
 */
int damageDraw85To100();

/**
 * The client's own `getRandom(min,max)` shape -- `min + uint32(next) % (max-min+1)`, the one its PRNG body
 * (0x1f44618) implements -- exposed for the WEAPON FLUCTUATION, whose bounds come from the equipped item
 * (`BattleUnit::getWeaponFluctuation` 0x1bd5ed8). One generator, one seed knob.
 */
int damageDrawInclusive(int lo, int hi);

/** `BattleUnit::getRandom(1,100)` -- the pt=25 arm's own chance roll (0x1b90f50-60 reads `w1=1, w2=100`). */
int damageDraw1To100();

/**
 * The crit rider -- outside the calculators: `setDamage` 0x1bab990 reads `getCriticalFlg` (vtable +0xc0) and adds
 * `calcPercent(damage, 50.0f)` BEFORE the clamp. The flag is rolled once per (action, target) in `procAttack`
 * 0x1bc3d90..e8 as `getRandom(1,100) <= getTotalCriticalPer(target)`; only `procAttack` rolls one in v9.0.0.
 */
long long criticalDamage(long long damage);

/** `getTotalCriticalPer` 0x1bc6b14's base: 10.0f (`fmov d8,#10.0` at 0x1bc6b54), before the skill's
 *  `reviseCritical` token, the buff/passive terms and the target's resist terms -- none of which the host
 *  models yet, so a site that applies crit must say which of them it is omitting. */
constexpr int kBaseCriticalChance = 10;

// `BattleCalc::calcDamageResist` (wrapper 0x1b29080, worker 0x1b29e88): the layer `setDamage` runs after
// the formula and before the crit rider. Each input is one of the wrapper's arguments; see the .cpp.
/** `CommonUtils::parseList(s, ",")` -- "1,2" -> {1,2}; an empty source is an EMPTY list, not {0}. */
std::vector<int> parseListInts(const std::string& csv);
/** A `id:percent` list (`setDamageResists`, e.g. "4:100,5:100") -> the pairs, in source order. */
std::vector<std::pair<int, int>> parseIdPercentList(const std::string& csv);

struct ResistInputs
{
    long long damage = 0;                   // `DamageParam::getDamage()` -- what `calcAttack`/`calcMagic` stored
    std::vector<int> attackerDmgTypes;      // A: `getActDmgTypeCsv` (1 = physical, 2 = magic)
    std::vector<int> targetDmgResist;       // A: `getDefDmgResistCsv`, per type
    std::vector<int> attackerTribeAtk;      // B: `getActTribeAtkCsv`
    std::vector<int> targetTribe;           // B: `getDefTribeCsv` -- damage TAKEN per tribe id
    std::vector<int> specificMonsterBonus;  // C: `getSpecificMonsterBonus(target)` (the killer family)
    std::vector<int> attackerTribes;        // D: `getActTribeCsv` -- the attacker's own ids
    std::vector<int> targetTribeResist;     // D: `getDefTribe{Atk,Magic}ResistCsv`, by `getActTribeAttackType`
    std::vector<int> badStateUp;            // E: target `isBadState(id)` x attacker slot 0xb10, values only
    std::vector<int> debuffUp;              // E: the target's buff ids x attacker slot 0xb20, values only
    std::vector<int> attackerElems;         // F: `getActElemsCsv` -- the element mask, index 0 = element 1
    std::vector<int> targetElemResist;      // F: `getDefElemsResistCsv` -- same index base
    std::vector<int> attackerElemAtkUp;     // F: `getActElemAtkUp{Physics,Magic,PhysicsAndMagic}Csv`
    std::vector<int> targetWeekElemUp;      // F: `getDefaultWeekElemDmgUpCsv(attacker)`
    // G: ids 5/6 by the attack's type, 7 when none is listed, times `specialResistCount` (the wrapper's p13).
    std::vector<std::pair<int, int>> specialResist;  // `getSpecialDamageResist(5..7)`
    int specialResistCount = 1;
};

struct ResistResult
{
    long long damage   = 0;
    int dispSize       = 1;      // `setDamageDispSize`: 1 = never written (the client's default)
    bool notZero       = false;  // `setNotZeroFlg` -- the "a hit is never 0" floor fired
    bool physicsResist = false, magicResist = false, elemResist = false;
    bool tribeResist = false, tribeSp = false;
    std::vector<int> weakTribeIds;  // `addWeaknessAttackInfo(1, id)`
    std::vector<int> weakElems;     // `addWeaknessAttackInfo(0, element)`
    std::vector<int> resistElems;   // `addResistElemAttackInfo` -- a > 99% resist
};

// The client's post-formula arithmetic, in the worker's instruction order; each block cites its own range.
ResistResult damageCalcResist(const ResistInputs& in);

// `DamageParam::decDamagePer(vector<int>)` 0x1b2be3c -- the CUT list: each percent applies to the RUNNING value
// (truncated toward zero), the list is skipped at damage <= 1, and the result floors at 0.
long long damageDecPer(long long damage, const std::vector<int>& cuts);

// `DamageParam::incDamagePer(int)` 0x1b2bc80 -- an ADDITIVE percent: the delta is computed in double, narrowed to
// float32, truncated to int, added, then `SafeDoubeToSInt64`.
long long damageIncPer(long long damage, int percent);

/**
 * The number's cap -- `clampDamage(long long)` 0x1b2b8bc: `min(max(v,0), 9,999,999,999)`. The client calls it from
 * `BattleScene::checkDamage` 0x1e46578 (AFTER the crit +50 %) and again from `decHp` 0x1bd0f24. It is its own
 * function here so `tools/damage_oracle.py --mode clamp` tests it instruction-for-instruction.
 */
long long clampDamage(long long damage);
