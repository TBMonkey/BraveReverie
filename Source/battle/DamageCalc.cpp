// DamageCalc.cpp -- the client's damage arithmetic, op for op: `BattleCalc::calcAttack` 0x1b26b44 and `calcMagic`
// 0x1b27e10 (2-arg wrapper 0x1b2714c) only. NOT here: `clampDamage` (the scene applies it) and the crit rider
// (the caller's). Shape and citation map: DamageCalc.h; the full reading and the modifier sources:
// docs/battle_damage_model.md; verification: docs/design/battle/damage_verification.md. Read by hand
// (`disas_named.py 0x1b26b44 0x5d4`): weapon 0x1b26bbc-0x1b26c00, `atkTerm` 0x1b26c04-0x1b26c10/0x1b26c90
// (`fcvtzs` 0x1b26ce4, `min` INT_MAX 0x1b26d84), def 0x1b26c4c-0x1b26ccc (`getTotalDefE(1,1,1)`, ignore-DEF,
// `max(·,1)`), lvl 0x1b26c28-0x1b26ce8, roll 0x1b26cf0, `coefSum` 0x1b26d24, the assembly 0x1b26d94-0x1b26dc8,
// the modifiers 0x1b26de8-0x1b26f48 (two additive, the LB gate, four float32 factors, a negative -> 1.0).

#include "DamageCalc.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <random>

// `CommonUtils::calcPercent(double, float)`: `v*p/100` in double, `p == 100` short-circuited; declared in
// `DamageCalc.h` (not the anonymous namespace) so `HostData.cpp` calls the client's own rule instead of re-deriving it.
double calcPercent(double v, float p)
{
    if (p == 100.0f)
        return v;
    return v * (double)p / 100.0;
}

namespace
{
// One fixed-seed generator (the effect layer's rule: a draw is one sample of the distribution, and a capture
// pair must be reproducible). `PROBE_DMG_SEED` reseeds it for an A/B.
std::mt19937& dmgRng()
{
    static std::uint32_t seed = 0xD4A6E5u;
    static bool seeded        = false;
    static std::mt19937 rng(seed);
    if (!seeded)
    {
        if (const char* s = std::getenv("PROBE_DMG_SEED"))
        {
            std::uint32_t v = static_cast<std::uint32_t>(std::strtoul(s, nullptr, 0));
            rng.seed(v);
            printf("DAMAGECALC: PROBE_DMG_SEED -> %u\n", v);
        }
        seeded = true;
    }
    return rng;
}

// `CommonUtils::SafeDoubeToSInt64` 0x1e2b694 is `fcvtms` (executed bit-for-bit in `tools/damage_oracle.py`): FLOOR
// with ARM saturation -- NaN -> 0, >= 2^63 -> INT64_MAX, < -2^63 -> INT64_MIN; a `std::floor` cast is UB there.
long long safeDoubleToSInt64(double v)
{
    if (std::isnan(v))
        return 0;
    constexpr double kTwoPow63 = 9223372036854775808.0;  // exactly representable
    if (v >= kTwoPow63)
        return std::numeric_limits<long long>::max();
    if (v < -kTwoPow63)
        return std::numeric_limits<long long>::min();
    return static_cast<long long>(std::floor(v));
}
}  // namespace

int damageDraw1To100()
{
    return 1 + static_cast<int>(dmgRng()() % 100u);
}

int damageDraw85To100()
{
    // PROBE-ONLY (the corpus hook): `tools/damage_diff.py` runs the original code under `tools/damage_oracle.py`
    // and this host on the SAME vector, so both use the SAME drawn roll -- the client's xorshift is not modelled.
    if (const char* forced = std::getenv("PROBE_DMG_FORCE_RND"))
    {
        const int v = std::atoi(forced);
        if (v >= 85 && v <= 100)
            return v;
    }
    // `BattleUnit::getRandom(85,100)` 0x1b26cf0: `min + uint32(next) % (max-min+1)` (0x1f44618) -- inclusive, so
    // the multiplier is [0.85, 1.00], applied last; at 100 the float32 round-trip can add an ulp, and we keep it.
    return 85 + static_cast<int>(dmgRng()() % 16u);
}

int damageDrawInclusive(int lo, int hi)
{
    if (hi < lo)
        hi = lo;  // the client forces the range to >= 1 (`max-min+1` with a negative span collapses to 1)
    const unsigned span = static_cast<unsigned>(hi - lo) + 1u;
    return lo + static_cast<int>(dmgRng()() % span);
}

long long criticalDamage(long long damage)
{
    // `BattleUnit::setDamage` 0x1bac970-0x1bac9ac: the delta is `fcvtzs(calcPercent(damage, 50.0f))`, then
    // `DamageParam::incDamageEx` 0x1b2bcc8 adds as int64 (wrapping) and floors via `SafeDoubeToSInt64`.
    const long long delta = static_cast<long long>(calcPercent(static_cast<double>(damage), 50.0f));
    const long long sum =
        static_cast<long long>(static_cast<unsigned long long>(damage) + static_cast<unsigned long long>(delta));
    return safeDoubleToSInt64(static_cast<double>(sum));
}

long long clampDamage(long long damage)
{
    // `BattleCalc::clampDamage` 0x1b2b8bc: `bic x8,x0,x0,asr#63` (the negative guard) then `min(x8, 9,999,999,999)`.
    // The same constant is in `BattleState`'s callers; it has one home here so the oracle can run it.
    if (damage < 0)
        return 0;
    return damage > 9999999999LL ? 9999999999LL : damage;
}

long long damageCalc(const DamageInputs& in)
{
    // ---- the DEF term, with the client's two ignore-defence branches (they are separate `if`s) -----------
    long long def = in.def;
    if (in.ignoreDefPer >= 1)
        def = static_cast<long long>(static_cast<double>(def) -
                                     calcPercent(static_cast<double>(def), static_cast<float>(in.ignoreDefPer)));
    if (in.isIgnoreDef)
        def = static_cast<long long>(static_cast<double>(def) +
                                     calcPercent(static_cast<double>(def), static_cast<float>(in.ignoreDefPer)));
    if (def < 1)
        def = 1;

    // ---- the coefficient sum, the level term, the attack square, the roll ----
    // The base is guarded: `getCoefficient()` (vtable +0x10, 0x1b26d08) replaces the float argument at `>= 1`, unread.
    const float coefBase =
        (in.actionStatusCoefficient >= 1) ? static_cast<float>(in.actionStatusCoefficient) : in.coefficient;
    const float coefSum = coefBase + static_cast<float>(in.coefficientUp) + static_cast<float>(in.lbCoefficientUp) +
                          static_cast<float>(in.coefficientUpByMorale) + static_cast<float>(in.lbCoefficientUpByMorale);
    const float lvl     = 1.0f + static_cast<float>(in.level + in.limitExLv) / 100.0f;
    const long long atkC = in.atk < static_cast<long long>(std::numeric_limits<int>::max())
                               ? in.atk
                               : static_cast<long long>(std::numeric_limits<int>::max());
    const float atk2     = static_cast<float>(atkC * atkC);  // the int64 square, then float32 (lossy > 2^24)
    const int rnd        = damageDraw85To100();

    // ---- the assembly, op for op, in float32 -------------------------------------------------------------
    float s  = (coefSum / 100.0f) * atk2;
    s        = (in.weapon / 100.0f) * s;
    s        = lvl * s;
    s        = s / static_cast<float>(def);
    s        = s * static_cast<float>(rnd);
    s        = s / 100.0f;
    double d = static_cast<double>(s);

    // ---- the additive modifiers --------------------------------------------------------------------------
    d += calcPercent(d, in.reviseDamagePer);
    d += calcPercent(d, static_cast<float>(in.damageUpPer));
    if (in.lbDamageUpPer > 0)
        d += calcPercent(d, static_cast<float>(in.lbDamageUpPer));
    else if (in.lbDamageUpPer < 0)
        d -= calcPercent(d, static_cast<float>(-in.lbDamageUpPer));

    // ---- the multiplicative ones: `d ·= (1 + pct/100)`, a negative result -> 1.0 ----
    // The factor is FLOAT32 (`scvtf · fdiv 100 · fadd 1.0`), widened (`fcvt d0,s0`); in double the bit drifts.
    const auto mul = [](double v, int pct) {
        const float factor = 1.0f + static_cast<float>(pct) / 100.0f;
        const double r     = v * static_cast<double>(factor);
        return r < 0.0 ? 1.0 : r;
    };
    d = mul(d, in.elementCoefficientPer);
    d = mul(d, in.elementResistPer);
    d = mul(d, in.equipDamageChangePer);
    if (in.targetIsBreak)
        d = mul(d, in.breakDamageUpPer + in.breakTakenDamageUpPer);

    printf(
        "DAMAGECALC: atk=%lld def=%lld (raw, per=%d ignoreDef=%d) coefSum=%.4f (base %.2f [actionStatus %d, arg "
        "%.2f] + ups %d/%d/%d/%d) lvl=%.4f rnd=%d -> base %.4f -> d=%.4f -> %lld\n",
        in.atk, def, in.ignoreDefPer, in.isIgnoreDef ? 1 : 0, coefSum, coefBase, in.actionStatusCoefficient,
        in.coefficient, in.coefficientUp, in.lbCoefficientUp, in.coefficientUpByMorale, in.lbCoefficientUpByMorale, lvl,
        rnd, static_cast<double>(s), d, safeDoubleToSInt64(d));
    return safeDoubleToSInt64(d);
}

// ---- the magic twin: `calcMagic` 0x1b27e10, MND divisor, same spine, `intl` squared ----
// divisor 0x1b27f38-0x1b27f6c, coef 0x1b27f9c-0x1b27ffc, lvl 0x1b27ecc-0x1b27ef4, asm 0x1b28004-0x1b28030, 0x1b28058.
long long damageCalcRecover(const RecoverInputs& in)
{
    const int rnd = damageDraw85To100();
    // 0x1b284c8-0x1b284f0: `d9 = (double)intl * 0.1 + (double)mnd * 0.5` (the constant at 0x2f3dcd8).
    const double base = 0.1 * static_cast<double>(in.intl) + 0.5 * static_cast<double>(in.mnd);
    // 0x1b284fc-0x1b28560: the four ups accumulate in FLOAT32 on top of the float coefficient, then
    // `s0 / 100.0f` in float32 and widen (`fcvt d0,s0`).
    const float coefSum = in.coefficient + static_cast<float>(in.coefficientUp) +
                          static_cast<float>(in.lbCoefficientUp) + static_cast<float>(in.coefficientUpByMorale) +
                          static_cast<float>(in.lbCoefficientUpByMorale);
    const double s      = base * static_cast<double>(coefSum / 100.0f) + static_cast<double>(in.flatAdd);
    const double v      = s * static_cast<double>(rnd) / 100.0;
    printf(
        "RECOVERCALC: intl=%lld mnd=%lld (0.1*intl + 0.5*mnd = %.4f) coefSum=%.4f (base %.2f + ups "
        "%d/%d/%d/%d) flat=%lld rnd=%d -> %.4f -> %lld "
        "(calcMagicRecover 0x1b2847c; the TFA healing-percent modifier is unmodelled and the oracle skips it "
        "via isCurrentBattleTfa=0)\n",
        in.intl, in.mnd, base, coefSum, static_cast<double>(in.coefficient), in.coefficientUp, in.lbCoefficientUp,
        in.coefficientUpByMorale, in.lbCoefficientUpByMorale, in.flatAdd, rnd, v, safeDoubleToSInt64(v));
    return safeDoubleToSInt64(v);
}

long long damageCalcMagic(const DamageInputs& in)
{
    // ---- the MND term, with the twin's own two steps ------------------------------------------------------
    long long mnd = in.mnd;
    if (in.ignoreMdefPer >= 1)
        mnd = static_cast<long long>(static_cast<double>(mnd) -
                                     calcPercent(static_cast<double>(mnd), static_cast<float>(in.ignoreMdefPer)));
    if (in.mdefUpPer > 0)
        mnd = static_cast<long long>(static_cast<double>(mnd) +
                                     calcPercent(static_cast<double>(mnd), static_cast<float>(in.mdefUpPer)));
    if (mnd < 1)
        mnd = 1;

    // ---- the same spine as the attack twin, `intl` squared ----
    // No `getCoefficient` vcall (0x1b27e10 never touches vtable +0x10): `>= 1` is the attack twin's rule only.
    const float coefBase = in.coefficient;
    const float coefSum = coefBase + static_cast<float>(in.coefficientUp) + static_cast<float>(in.lbCoefficientUp) +
                          static_cast<float>(in.coefficientUpByMorale) + static_cast<float>(in.lbCoefficientUpByMorale);
    const float lvl     = 1.0f + static_cast<float>(in.level + in.limitExLv) / 100.0f;
    const long long intlC = in.intl < static_cast<long long>(std::numeric_limits<int>::max())
                                ? in.intl
                                : static_cast<long long>(std::numeric_limits<int>::max());
    const float intl2     = static_cast<float>(intlC * intlC);  // the int64 square, then float32 (lossy > 2^24)
    const int rnd         = damageDraw85To100();

    float s  = (coefSum / 100.0f) * intl2;
    s        = (in.weapon / 100.0f) * s;
    s        = lvl * s;
    s        = s / static_cast<float>(mnd);
    s        = s * static_cast<float>(rnd);
    s        = s / 100.0f;
    double d = static_cast<double>(s);

    // ---- the additive modifiers (identical to the attack path) --------------------------------------------
    d += calcPercent(d, in.reviseDamagePer);
    d += calcPercent(d, static_cast<float>(in.damageUpPer));
    if (in.lbDamageUpPer > 0)
        d += calcPercent(d, static_cast<float>(in.lbDamageUpPer));
    else if (in.lbDamageUpPer < 0)
        d -= calcPercent(d, static_cast<float>(-in.lbDamageUpPer));

    const auto mul = [](double v, int pct) {
        const float factor = 1.0f + static_cast<float>(pct) / 100.0f;
        const double r     = v * static_cast<double>(factor);
        return r < 0.0 ? 1.0 : r;
    };
    d = mul(d, in.elementCoefficientPer);
    d = mul(d, in.elementResistPer);
    d = mul(d, in.equipDamageChangePer);
    if (in.targetIsBreak)
        d = mul(d, in.breakDamageUpPer + in.breakTakenDamageUpPer);

    printf(
        "DAMAGECALC: MAGIC intl=%lld mnd=%lld (raw, ignoreMdef=%d mdefUp=%d) coefSum=%.4f (base %.2f "
        "[actionStatus %d, arg %.2f] + ups %d/%d/%d/%d) lvl=%.4f rnd=%d -> base %.4f -> d=%.4f -> %lld\n",
        in.intl, mnd, in.ignoreMdefPer, in.mdefUpPer, coefSum, coefBase, in.actionStatusCoefficient, in.coefficient,
        in.coefficientUp, in.lbCoefficientUp, in.coefficientUpByMorale, in.lbCoefficientUpByMorale, lvl, rnd,
        static_cast<double>(s), d, safeDoubleToSInt64(d));
    return safeDoubleToSInt64(d);
}

// `BattleCalc::calcDamageResist` worker 0x1b29e88 (5,024 bytes), read whole; the wrapper 0x1b29080 gathers its
// arguments (mapping: `battle_damage_model.md`). Blocks A..G below are the worker's, in its instruction order.

std::vector<int> parseListInts(const std::string& csv)
{
    // `CommonUtils::parseList(s, ",")` -> `StrToInt` per entry; an empty source is an EMPTY list, not {0}.
    std::vector<int> out;
    std::size_t i = 0;
    while (i < csv.size())
    {
        const std::size_t comma = csv.find(',', i);
        const std::string tok   = csv.substr(i, comma == std::string::npos ? std::string::npos : comma - i);
        if (!tok.empty())
            out.push_back(std::atoi(tok.c_str()));
        if (comma == std::string::npos)
            break;
        i = comma + 1;
    }
    return out;
}

std::vector<std::pair<int, int>> parseIdPercentList(const std::string& csv)
{
    // `setDamageResists`'s shape, "4:100,5:100"; a token without ':' is skipped.
    std::vector<std::pair<int, int>> out;
    std::size_t i = 0;
    while (i < csv.size())
    {
        const std::size_t comma = csv.find(',', i);
        const std::string tok   = csv.substr(i, comma == std::string::npos ? std::string::npos : comma - i);
        const std::size_t colon = tok.find(':');
        if (colon != std::string::npos)
            out.emplace_back(std::atoi(tok.substr(0, colon).c_str()), std::atoi(tok.substr(colon + 1).c_str()));
        if (comma == std::string::npos)
            break;
        i = comma + 1;
    }
    return out;
}

namespace
{
// `CommonUtils::getPercentEff` 0x1e2dbb8: `b / (a / 100)`, `b == 0` -> 0 and `a == b` -> 100, in float32.
float percentEff(float a, float b)
{
    if (b == 0.0f || a == b)
        return b == 0.0f ? 0.0f : 100.0f;
    return b / (a / 100.0f);
}

int specialResistOf(const std::vector<std::pair<int, int>>& map, int id)
{
    for (const auto& kv : map)
        if (kv.first == id)
            return kv.second;
    return 0;
}
}  // namespace

ResistResult damageCalcResist(const ResistInputs& in)
{
    ResistResult out;
    const double input = static_cast<double>(in.damage);
    double d           = input;
    bool heavyResist   = false;  // the worker's `bVar1`: a > 99% RESIST somewhere, which disables the floor

    // A (0x1b29f48) -- the damage-type resist: the attack's types index the target's list, the mean is an ADDITIVE
    // loss; type 1 = physical, 2 = magic and the two flags are the client's own.
    if (!in.attackerDmgTypes.empty())
    {
        int count = 0, sum = 0;
        for (int type : in.attackerDmgTypes)
        {
            if (type < 1 || type > static_cast<int>(in.targetDmgResist.size()))
                continue;
            const int r = in.targetDmgResist[static_cast<std::size_t>(type - 1)];
            ++count;
            sum += r;
            if (r > 0)
            {
                if (type == 2)
                    out.magicResist = true;
                else if (type == 1)
                    out.physicsResist = true;  // any other type sets NO flag (only 1/2 are compared)
            }
        }
        if (count > 0)
        {
            const int avg = sum / count;
            d -= calcPercent(d, static_cast<float>(avg));
            heavyResist = heavyResist || avg > 99;
        }
    }

    // B (0x1b2a0d4) -- the target's per-tribe damage TAKEN list, keyed by the attack's tribe ids; an ADDITIVE gain.
    if (!in.attackerTribeAtk.empty())
    {
        int count = 0, sum = 0;
        for (int id : in.attackerTribeAtk)
        {
            if (id < 1 || id > static_cast<int>(in.targetTribe.size()))
                continue;
            const int r = in.targetTribe[static_cast<std::size_t>(id - 1)];
            ++count;
            sum += r;
            if (r > 0)
            {
                out.tribeSp = true;
                out.weakTribeIds.push_back(id);  // addWeaknessAttackInfo(1, id)
            }
        }
        if (count > 0)
            d += calcPercent(d, static_cast<float>(sum / count));
    }

    // C (0x1b2a2b0) -- the killer family: the wrapper CSV-wraps `getSpecificMonsterBonus(target)` as one entry.
    for (int per : in.specificMonsterBonus)
        d += calcPercent(d, static_cast<float>(per));

    // D (0x1b2a390) -- the target's per-tribe resist, keyed by the ATTACKER's tribe ids (1..12); a percent loss.
    if (!in.attackerTribes.empty())
    {
        int count = 0, sum = 0;
        for (int id : in.attackerTribes)
        {
            if (id < 1 || id > 12 || static_cast<std::size_t>(id - 1) >= in.targetTribeResist.size())
                continue;
            const int r = in.targetTribeResist[static_cast<std::size_t>(id - 1)];
            ++count;
            sum += r;
            if (r > 0)
                out.tribeResist = true;
        }
        if (count > 0)
            d -= calcPercent(d, static_cast<float>(sum / count));
    }

    // E (0x1b2a49c) -- the bad-state and debuff maps: only the VALUES act, over BOTH maps' entry counts.
    {
        const int n = static_cast<int>(in.badStateUp.size() + in.debuffUp.size());
        if (n > 0)
        {
            int sum = 0;
            for (int v : in.badStateUp)
                sum += v;
            for (int v : in.debuffUp)
                sum += v;
            d += calcPercent(d, static_cast<float>(sum / n));
        }
    }

    // F (0x1b2a56c) -- the element block: the attack's mask gates element by element, the value is the target's
    // per-element resist (BOTH 0-based on element 1). A negative resist is a WEAKNESS and adds the week bonus.
    {
        int count = 0, sumResist = 0, sumBonus = 0;
        for (std::size_t i = 0; i < in.attackerElems.size(); ++i)
        {
            if (in.attackerElems[i] == 0 || i >= in.targetElemResist.size())
                continue;
            const int per = in.targetElemResist[i];
            ++count;
            sumResist += per;
            if (per <= 99)
            {
                if (i < in.attackerElemAtkUp.size())
                    sumBonus += in.attackerElemAtkUp[i];
                if (per < 1)
                {
                    if (per < 0)
                    {
                        out.weakElems.push_back(static_cast<int>(i) + 1);  // addWeaknessAttackInfo(0, element)
                        if (i < in.targetWeekElemUp.size())
                            sumResist += in.targetWeekElemUp[i];
                    }
                    continue;
                }
            }
            out.elemResist = true;
            if (per > 99)
                out.resistElems.push_back(static_cast<int>(i) + 1);
        }
        if (count > 0)
        {
            const double added   = d + calcPercent(d, static_cast<float>(sumBonus / count));
            const int resistMean = sumResist / count;
            d                    = added - calcPercent(added, static_cast<float>(resistMean));
            heavyResist          = heavyResist || resistMean > 99;
        }
    }

    // H (0x1b2a8dc) -- the element-NONE stage: an action with no element at all takes the target's NINTH
    // resist entry (the non-elemental slot), applied like an element. 787/17,147 parts carry it non-zero.
    if (std::none_of(in.attackerElems.begin(), in.attackerElems.end(), [](int e) { return e != 0; }) &&
        in.targetElemResist.size() >= 9)
    {
        const int per = in.targetElemResist[8];
        d -= calcPercent(d, static_cast<float>(per));
        if (per > 0)
            out.elemResist = true;
        heavyResist = heavyResist || per > 99;
    }

    // G (0x1b2a914) -- the special-damage-resist flat: ids 5/6 by the attack's type, or 7 when none is listed,
    // times the wrapper's own count (p13 -> `specialResistCount`, 1 for an ordinary call).
    {
        int flat = 0;
        if (!in.attackerDmgTypes.empty())
        {
            int sum = 0;
            for (int type : in.attackerDmgTypes)
            {
                const int id = type == 1 ? 5 : (type == 2 ? 6 : 0);
                if (id != 0)
                    sum += specialResistOf(in.specialResist, id) * in.specialResistCount;
            }
            flat = sum / static_cast<int>(in.attackerDmgTypes.size());
        }
        else
        {
            flat = specialResistOf(in.specialResist, 7) * in.specialResistCount;
        }
        d -= static_cast<double>(flat);
    }

    // The display size (0x1b2aab8) and the "a hit is never 0" floor -- `setNotZeroFlg` with a 1 damage.
    if (input < static_cast<double>(static_cast<long long>(d)))
        out.dispSize = 0;
    if (d <= 0.0)
        d = 0.0;
    if (static_cast<double>(static_cast<long long>(d)) < input && d > 0.0 &&
        static_cast<int>(percentEff(static_cast<float>(in.damage), static_cast<float>(d))) <= 50)
        out.dispSize = 2;
    if (in.damage == 0)
        out.dispSize = 2;

    out.damage = safeDoubleToSInt64(d);
    if (!heavyResist && out.damage == 0)
    {
        out.damage  = 1;
        out.notZero = true;
    }
    return out;
}

// `DamageParam::decDamagePer(vector<int>)` 0x1b2be3c and `decDamagePer(int)` 0x1b2bcf8 (the same body, a
// 1-element list). The guard is one entry in that list -- see `getDamageDecList` 0x1bcf424.
long long damageDecPer(long long damage, const std::vector<int>& cuts)
{
    if (damage <= 1)  // the client's own gate, read ONCE on the entry value
        return damage;
    for (int per : cuts)
        damage = static_cast<long long>(static_cast<double>(damage) -
                                        calcPercent(static_cast<double>(damage), static_cast<float>(per)));
    return damage < 0 ? 0 : damage;
}

long long damageIncPer(long long damage, int percent)
{
    // `DamageParam::incDamagePer` 0x1b2bc80: `calcPercent` in double, `CommonUtils::SafeFloatToInt` (0x1e2b634)
    // on the float32 narrowing, then the int64 sum through `SafeDoubeToSInt64`.
    const float delta = static_cast<float>(calcPercent(static_cast<double>(damage), static_cast<float>(percent)));
    int narrowed      = 0;
    if (!std::isnan(delta))
    {
        if (delta >= 2147483648.0f)
            narrowed = 2147483647;
        else if (delta <= -2147483648.0f)
            narrowed = std::numeric_limits<int>::min();
        else
            narrowed = static_cast<int>(delta);  // truncation toward zero
        if (delta > 0.0f && narrowed < 0)
            narrowed = 2147483647;  // the client's two overflow repairs
        else if (narrowed > 0 && delta < 0.0f)
            narrowed = std::numeric_limits<int>::min();
    }
    return safeDoubleToSInt64(static_cast<double>(damage + static_cast<long long>(narrowed)));
}
