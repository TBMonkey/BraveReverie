// ClientData.cpp -- the engine-free reader layer's implementation; the boundary, and every client rule's evidence,
// is `ClientData.h`'s. Std-only for the same reason: `tools/stat_runner.cpp` links it without the engine, and the
// file readers that DO need the engine's file layer (`skillEffectRow`, `limitBurstEffectRow`) stay in
// `HostData.cpp` and call in here.
// Here: the two splitters, `SkillEffectRow` parsing, the pt-arm coefficient readers and the growth-curve readers.
// OURS, not modelled: every phase plays on the ACTION's clock (no per-phase queue), pt=23 takes the client's
// default branch for want of tribe data, and `&` in `a9DvZ70c` stays unread.

#include "ClientData.h"

#include "AppPaths.h"

#include "DamageCalc.h"  // `calcPercent` -- the client's 0x1e2db8c, one home (pt=102's base reads it)

#include <cstdio>
#include <fstream>
#include <sstream>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace clientdata
{
// Both splitters, one grammar: comma separates segments, colon fields, every field an integer but the per-skill
// record's fifth (a string the client keeps). No regex, no JSON -- the table is NDJSON only in its outer shape.
std::vector<std::string> splitOn(const std::string& s, char sep)
{
    std::vector<std::string> out;
    std::size_t p = 0;
    while (p <= s.size())
    {
        const auto c = s.find(sep, p);
        out.push_back(s.substr(p, c == std::string::npos ? std::string::npos : c - p));
        if (c == std::string::npos)
            break;
        p = c + 1;
    }
    return out;
}

// `CommonUtils::parseList` drops empty segments (the corpus has `...&...@...` shapes) and the client loops over
// the split list, so an empty token is already gone by then. Mirror that: trim, then drop the empties.
std::vector<std::string> splitNonEmpty(const std::string& s, char sep)
{
    std::vector<std::string> out;
    for (auto& tok : splitOn(s, sep))
    {
        trimInPlace(tok);
        if (!tok.empty())
            out.push_back(tok);
    }
    return out;
}
}  // namespace clientdata

std::string envStr(const char* name, std::string fallback)
{
    if (const char* v = std::getenv(name))
        return v;
    return fallback;
}

// One slot of a 4-value stat tuple: 0 = Min (the value at Lv 1), 1 = Max (the value at `maxLv`),
// 2 = Ext, 3 = OverLimitMax. Returns -1 for a tuple too short to have that slot.
int statSlot(const std::string& tuple, int slot)
{
    std::size_t p = 0;
    for (int i = 0; i < slot; ++i)
    {
        const std::size_t c = tuple.find(',', p);
        if (c == std::string::npos)
            return -1;
        p = c + 1;
    }
    return p >= tuple.size() ? -1 : std::atoi(tuple.c_str() + p);
}

// Trim ASCII whitespace in place -- the splitters' helper (and `PlayerState`'s inline reader's).
void trimInPlace(std::string& s)
{
    const auto a = s.find_first_not_of(" \t\r\n");
    const auto b = s.find_last_not_of(" \t\r\n");
    s            = (a == std::string::npos) ? std::string() : s.substr(a, b - a + 1);
}

using clientdata::splitNonEmpty;
using clientdata::splitOn;

SkillEffectRow parseSkillEffectRecord(long long id,
                                      const std::string& name,
                                      const std::string& effectRaw,
                                      const std::string& damageRaw,
                                      const std::string& targetCodes,
                                      const std::string& processTypeRaw,
                                      const std::string& paramCsv,
                                      const std::string& source)
{
    SkillEffectRow out;
    out.id             = id;
    out.name           = name;
    out.raw            = effectRaw;
    out.damageRaw      = damageRaw;
    out.targetCodes    = targetCodes;
    out.processTypeRaw = processTypeRaw;
    out.paramCsv       = paramCsv;
    out.found          = true;
    //  An EMPTY effect column is not an ABSENT one and must not return: 83 `F_ABILITY_MST` rows carry an empty
    // `5A8SmwyC` with a populated `a9DvZ70c`, and `splitNonEmpty("")` already yields 0 segments and no divisions.
    const bool effectColumnEmpty = effectRaw.empty();
    // `@` is OUTER (`setEffectFrame` 0x1b6f40c, literal 0x2f39e85; `readySkill` 0x1bc7414 queues one action per
    // phase), `&` INNER (`divEffectFrames` 0x1b421e8, literal 0x309cc46); an empty phase is a no-op, not a miss.
    for (const std::string& phrase : splitNonEmpty(out.raw, '@'))
    {
        for (const std::string& seg : splitNonEmpty(phrase, '&'))
        {
            const auto f = splitOn(seg, ':');
            if (f.size() < 2)
            {
                out.why = source + " segment '" + seg + "' has fewer than 2 fields";
                continue;
            }
            SkillEffectSegment s;
            s.phase   = out.phaseCount;
            s.frame   = (int)std::strtol(f[0].c_str(), nullptr, 10);
            s.groupId = std::strtoll(f[1].c_str(), nullptr, 10);
            s.field2  = f.size() > 2 ? (int)std::strtol(f[2].c_str(), nullptr, 10) : 0;
            // A 3-field `F_UNIT_MST` form (`13:1000320:1`) has no f3: `placeBattleEffect`'s `StrToInt` on an absent
            // element yields 0, and the units' melee rows are the target -- the host's default 1, as `unitEffectRow`.
            s.placement = f.size() > 3 ? (int)std::strtol(f[3].c_str(), nullptr, 10) : 1;
            s.field4    = f.size() > 4 ? f[4] : std::string();
            out.segments.push_back(s);
        }
        ++out.phaseCount;
    }
    out.phasedQueueUnread = out.phaseCount > 1;
    const bool haveDf     = !out.damageRaw.empty();
    // Per-phase TARGET codes (`a4hXTIm0` = `setTarget` +0x70, NOT the process types `2kq0BpnD` -> +0xa8, unread
    // here) -- the host's target-side signal for LBs (`skillTargetIsAlly`); process type and param CSV are arguments.
    const bool haveProc  = !out.processTypeRaw.empty();
    const bool haveParam = !out.paramCsv.empty();
    std::string parseNotes;
    if (haveDf && !out.damageRaw.empty())
    {
        // Divisions on `-` (the LB form); a part may itself carry `@` phases (`getDmgDivCnt` 0x1b40b0c
        // reads literal `@`) -- flatten `-` then `@`, in order. `&` in this column is still unread.
        if (out.damageRaw.find('&') != std::string::npos)
            out.damageSeparatorUnread = true;
        if (out.damageRaw.find('@') != std::string::npos)
            out.damagePhaseCount = (int)splitNonEmpty(out.damageRaw, '@').size();
        for (const std::string& part : splitNonEmpty(out.damageRaw, '-'))
        {
            const std::vector<std::string> phased = splitNonEmpty(part, '@');
            for (std::size_t kPhase = 0; kPhase < phased.size(); ++kPhase)
            {
                const std::string& seg = phased[kPhase];
                const auto f           = splitOn(seg, ':');
                if (f.size() < 4)
                {
                    parseNotes += "; damageFrames segment '" + seg + "' has fewer than 4 fields";
                    continue;
                }
                DamageDivision d;
                d.frame   = (int)std::strtol(f[0].c_str(), nullptr, 10);
                d.percent = (int)std::strtol(f[1].c_str(), nullptr, 10);
                d.pos     = (int)std::strtol(f[2].c_str(), nullptr, 10);
                d.type    = (int)std::strtol(f[3].c_str(), nullptr, 10);
                d.phase   = (int)kPhase;  // which `@` phase this division belongs to
                out.damageDivisions.push_back(d);
            }
        }
    }
    out.why = source + " name='" + out.name + "' 5A8SmwyC='" + out.raw + "' -> " + std::to_string(out.segments.size()) +
              " segment(s) in " + std::to_string(out.phaseCount) + " phase(s)" +
              (effectColumnEmpty ? " (the effect column is present but EMPTY -- not a miss)" : "") +
              (out.name.empty() ? " (the NAME column is EMPTY)" : "");
    if (haveDf && !out.damageRaw.empty())
        if (haveProc || haveParam)
            parseNotes += "; 2kq0BpnD='" + out.processTypeRaw + "' Ha9G5sCS='" + out.paramCsv + "'";
    out.why += "; a9DvZ70c='" + out.damageRaw + "' -> " + std::to_string(out.damageDivisions.size()) +
               " damage division(s)" +
               (out.damagePhaseCount > 0 ? (" in " + std::to_string(out.damagePhaseCount) +
                                            " `@` part(s) -- the host schedules them "
                                            "all on the action's clock; the per-phase queue is not modelled")
                                         : "") +
               (out.damageSeparatorUnread ? " (`&` present in the damage string -- UNREAD; the values are the "
                                            "HOST's reading of the `-`/`@` parts)"
                                          : "");
    out.why += parseNotes;
    return out;
}

bool physicalCoefficient(const SkillEffectRow& row, float& out, std::string& note)
{
    out = 0.0f;
    if (row.processTypeRaw.empty())
    {
        note = "no `2kq0BpnD` column was read";
        return false;
    }
    const std::vector<std::string> pts  = splitNonEmpty(row.processTypeRaw, '@');
    const std::vector<std::string> pars = splitNonEmpty(row.paramCsv, '@');
    for (std::size_t i = 0; i < pts.size(); ++i)
    {
        if (std::atoi(pts[i].c_str()) != 1)
            continue;
        if (i >= pars.size())
        {
            note = "phase " + std::to_string(i) + " is pt=1 but the param column has only " +
                   std::to_string(pars.size()) + " phase(s)";
            return false;
        }
        const std::vector<std::string> tok = splitOn(pars[i], ',');
        if (tok.size() <= 6)
        {
            note = "pt=1 phase " + std::to_string(i) + " has " + std::to_string(tok.size()) +
                   " token(s) -- the coefficient is token[6]";
            return false;
        }
        out  = std::strtof(tok[6].c_str(), nullptr);
        note = "Ha9G5sCS[6]='" + tok[6] + "' of the pt=1 phase (phase " + std::to_string(i) + ")";
        return true;
    }
    note = "no phase is pt=1 (the column reads '" + row.processTypeRaw + "')";
    return false;
}

bool attackParamsPt102(const SkillEffectRow& row,
                       long long attackerDef,
                       long long& base,
                       float& coefficient,
                       std::string& note)
{
    base        = 0;
    coefficient = 0.0f;
    if (row.processTypeRaw.empty())
    {
        note = "no `2kq0BpnD` column was read";
        return false;
    }
    const std::vector<std::string> pts  = splitNonEmpty(row.processTypeRaw, '@');
    const std::vector<std::string> pars = splitNonEmpty(row.paramCsv, '@');
    for (std::size_t i = 0; i < pts.size(); ++i)
    {
        if (std::atoi(pts[i].c_str()) != 102)
            continue;
        if (i >= pars.size())
        {
            note = "phase " + std::to_string(i) + " is pt=102 but the param column has only " +
                   std::to_string(pars.size()) + " phase(s)";
            return false;
        }
        const std::vector<std::string> tok = splitOn(pars[i], ',');
        if (tok.size() <= 2)
        {
            note = "pt=102 phase " + std::to_string(i) + " has " + std::to_string(tok.size()) +
                   " token(s) -- the arm reads 3 (percent, base, coefficient)";
            return false;
        }
        // The arm's order: token[0] PERCENT (0x1b9ab00-04), token[1] the base (0x1b9ab0c), token[2] the coefficient
        // (0x1b9ab1c); the `csel` keeps the SMALLER of base and `calcPercent(ATTACKER def, tok[0])` (0x1b9ab4c-50).
        const long long rawBase = std::strtoll(tok[1].c_str(), nullptr, 10);
        const long long cap     = static_cast<long long>(
            calcPercent(static_cast<double>(attackerDef), static_cast<float>(std::atof(tok[0].c_str()))));
        base        = rawBase < cap ? rawBase : cap;
        coefficient = std::strtof(tok[2].c_str(), nullptr);
        note        = "pt=102 phase " + std::to_string(i) + ": token[0]='" + tok[0] +
                      "' (the arm's own percentage), token[1]='" + tok[1] + "' (the base), token[2]='" + tok[2] +
                      "' (the coefficient) -- base = min(" + tok[1] + ", trunc(calcPercent(ATTACKER def " +
                      std::to_string(attackerDef) + ", " + tok[0] + "))) = " + std::to_string(base) +
                      " (the divisor below is the TARGET's def -- a different unit)";
        return true;
    }
    note = "no phase is pt=102 (the column reads '" + row.processTypeRaw + "')";
    return false;
}

namespace
{
// 0x1b9b734 reads token[0] with StrToFloat and keeps it in v8 to the calcMagic call at 0x1b9bf3c -- so the
// COEFFICIENT is the FLOAT token, unlike pt=70's int token[2].
bool phaseTokensFor(const SkillEffectRow& row, int want, std::vector<std::string>& tok, std::string& why)
{
    const std::vector<std::string> pts  = splitNonEmpty(row.processTypeRaw, '@');
    const std::vector<std::string> pars = splitNonEmpty(row.paramCsv, '@');
    for (std::size_t i = 0; i < pts.size(); ++i)
    {
        if (std::atoi(pts[i].c_str()) != want)
            continue;
        if (i >= pars.size())
        {
            why = "phase " + std::to_string(i) + " is pt=" + std::to_string(want) + " but the param column has only " +
                  std::to_string(pars.size()) + " phase(s)";
            return false;
        }
        tok = splitOn(pars[i], ',');
        return true;
    }
    why = "no phase is pt=" + std::to_string(want) + " (the column reads '" + row.processTypeRaw + "')";
    return false;
}
}  // namespace

bool attackParamsPt21(const SkillEffectRow& row,
                      float& coefficient,
                      int& reviseAtkPer,
                      int& reviseAtkAdd,
                      int& ignoreDefPer,
                      std::string& note)
{
    coefficient  = 0.0f;
    reviseAtkPer = 0;
    reviseAtkAdd = 0;
    ignoreDefPer = 0;
    std::vector<std::string> tok;
    if (!phaseTokensFor(row, 21, tok, note))
        return false;
    const auto at = [&](std::size_t i) { return i < tok.size() ? std::atoi(tok[i].c_str()) : 0; };
    reviseAtkPer  = at(0);
    reviseAtkAdd  = at(1);
    coefficient   = static_cast<float>(at(2));
    ignoreDefPer  = at(3);
    note          = "pt=21 phase: token[0]='" + (tok.size() > 0 ? tok[0] : "") + "' (reviseAtkPer), token[1]='" +
                    (tok.size() > 1 ? tok[1] : "") + "' (reviseAtkAdd), token[2]='" + (tok.size() > 2 ? tok[2] : "") +
                    "' (coefficient), token[3]='" + (tok.size() > 3 ? tok[3] : "") + "' (reviseDefDownPer)";
    return true;
}

bool attackParamsPt70(const SkillEffectRow& row,
                      float& coefficient,
                      int& reviseIntlPer,
                      int& reviseIntlAdd,
                      int& ignoreMdefPer,
                      std::string& note)
{
    coefficient   = 0.0f;
    reviseIntlPer = 0;
    reviseIntlAdd = 0;
    ignoreMdefPer = 0;
    std::vector<std::string> tok;
    if (!phaseTokensFor(row, 70, tok, note))
        return false;
    const auto at = [&](std::size_t i) { return i < tok.size() ? std::atoi(tok[i].c_str()) : 0; };
    reviseIntlPer = at(0);
    reviseIntlAdd = at(1);
    coefficient   = static_cast<float>(at(2));
    ignoreMdefPer = at(3);
    note          = "pt=70 phase: token[0]='" + (tok.size() > 0 ? tok[0] : "") + "' (reviseIntlPer), token[1]='" +
                    (tok.size() > 1 ? tok[1] : "") + "' (reviseIntlAdd), token[2]='" + (tok.size() > 2 ? tok[2] : "") +
                    "' (coefficient), token[3]='" + (tok.size() > 3 ? tok[3] : "") + "' (ignoreMdefPer)";
    return true;
}

bool attackParamsPt113(const SkillEffectRow& row, float& coefficient, int& ignoreMdefPer, std::string& note)
{
    coefficient   = 0.0f;
    ignoreMdefPer = 0;
    std::vector<std::string> tok;
    if (!phaseTokensFor(row, 113, tok, note))
        return false;
    // 0x1b9b734 reads token[0] with StrToFloat and keeps it in v8 all the way to the calcMagic call at
    // 0x1b9bf3c (`mov v0.16b, v8.16b`) -- so the COEFFICIENT is the FLOAT token, unlike pt=70's int token[2].
    coefficient = tok.empty() ? 0.0f : std::strtof(tok[0].c_str(), nullptr);
    // the count test is `< 4` and falls to the `w23 = 0` path, so a short row leaves the percent 0
    if (tok.size() >= 4)
        ignoreMdefPer = std::atoi(tok[3].c_str());
    note = "pt=113 phase: token[0]='" + (tok.size() > 0 ? tok[0] : "") + "' (coefficient, FLOAT), token[1]='" +
           (tok.size() > 1 ? tok[1] : "") + "'/token[2]='" + (tok.size() > 2 ? tok[2] : "") +
           "' (the arm's two chance gates -- unmodelled), token[3]='" + (tok.size() > 3 ? tok[3] : "") +
           "' (ignoreMdefPer)";
    return true;
}

bool drainParams(const std::string& paramCsv,
                 int& absorbPercent,
                 float& coefficient,
                 int& chancePercent,
                 std::string& note)
{
    const std::string phase            = paramCsv.empty() ? std::string() : splitNonEmpty(paramCsv, '@')[0];
    const std::vector<std::string> tok = splitOn(phase, ',');
    if (tok.size() <= 2)
    {
        note = "Ha9G5sCS has " + std::to_string(tok.size()) + " token(s) -- fewer than the 3 the pt=25 arm reads";
        return false;
    }
    absorbPercent = std::atoi(tok[0].c_str());
    coefficient   = static_cast<float>(std::atof(tok[1].c_str()));
    chancePercent = std::atoi(tok[2].c_str());
    note          = "token[0] = " + tok[0] + " (the absorb %), token[1] = " + tok[1] +
                    " (the coefficient), token[2] = " + tok[2] + " (the 1..100 chance)";
    return true;
}

bool recoverParams(const SkillEffectRow& row, long long& flatAdd, float& coefficient, std::string& note)
{
    // The first `@` phase only: a per-phase queue is not modelled anywhere in this host yet, and a heal has never
    // been seen with more than one (the census prints what it found either way).
    const std::string phase            = row.paramCsv.empty() ? std::string() : splitNonEmpty(row.paramCsv, '@')[0];
    const std::vector<std::string> tok = splitOn(phase, ',');
    if (tok.size() <= 3)
    {
        note = "Ha9G5sCS has " + std::to_string(tok.size()) + " token(s) -- fewer than the 4 the pt=2 arm reads";
        return false;
    }
    flatAdd     = std::atoll(tok[2].c_str());
    coefficient = static_cast<float>(std::atof(tok[3].c_str()));
    note = "Ha9G5sCS first phase '" + phase + "': token[2] = " + tok[2] + " (the flat add), token[3] = " + tok[3] +
           " (the coefficient)";
    return true;
}

bool magicCoefficient(const SkillEffectRow& row, float& out, std::string& note)
{
    out = 0.0f;
    if (row.processTypeRaw.empty())
    {
        note = "no `2kq0BpnD` column was read";
        return false;
    }
    const std::vector<std::string> pts  = splitNonEmpty(row.processTypeRaw, '@');
    const std::vector<std::string> pars = splitNonEmpty(row.paramCsv, '@');
    for (std::size_t i = 0; i < pts.size(); ++i)
    {
        const int pt         = std::atoi(pts[i].c_str());
        std::size_t tokIndex = 0;
        const char* arm      = nullptr;
        bool asInt           = true;
        if (pt == 15)
        {
            tokIndex = 5;
            arm =
                "0x1b925ec (the -ga/-ja family: `mov w19,w0` of the token-5 `StrToInt`, then "
                "`scvtf(w19)` into `calcMagic(u,u,float,bool)` 0x1b926f4)";
        }
        else if (pt == 1016)
        {
            tokIndex = 0;
            arm      = "0x1ba21b8 (token[0]; the morale accumulator it adds is not modelled)";
        }
        else if (pt == 23)
        {
            // The tribe-guarded arm: token[3] applies only when `isTribe(token[0])` holds -- no tribe data in
            // the host, so the client's own default branch (100.0f) is the honest value.
            out = 100.0f;
            note =
                "pt=23 arm 0x1b92bd0: the coefficient is token[3] ONLY when `isTribe(token[0])` matches the "
                "target; with no tribe data the host takes the client's own default branch "
                "(`getDefaultMagicCoefficient()` = 100.0f)";
            return true;
        }
        else
            continue;
        if (i >= pars.size())
        {
            note = "phase " + std::to_string(i) + " is pt=" + std::to_string(pt) + " but the param column has only " +
                   std::to_string(pars.size()) + " phase(s)";
            return false;
        }
        const std::vector<std::string> tok = splitOn(pars[i], ',');
        if (tok.size() <= tokIndex)
        {
            note = "pt=" + std::to_string(pt) + " phase " + std::to_string(i) + " has " + std::to_string(tok.size()) +
                   " token(s) -- the coefficient is token[" + std::to_string(tokIndex) + "]";
            return false;
        }
        out =
            asInt ? static_cast<float>(std::atoi(tok[tokIndex].c_str())) : std::strtof(tok[tokIndex].c_str(), nullptr);
        note = std::string("Ha9G5sCS[") + std::to_string(tokIndex) + "]='" + tok[tokIndex] + "' via " + arm;
        return true;
    }
    note = "no phase is a mapped MAGIC type (the column reads '" + row.processTypeRaw + "')";
    return false;
}

bool skillTargetIsAlly(const SkillEffectRow& skill)
{
    // HOST READING (see the header): ally side only when EVERY `@` phase's TARGET code is non-1 -- the column IS
    // the target. Validated on the placement-2 rows (the only case that reads a field side): 0.00/0.10/0.91%.
    if (skill.targetCodes.empty())
        return false;
    int phases = 0;
    for (const std::string& phase : splitNonEmpty(skill.targetCodes, '@'))
    {
        ++phases;
        if (phase == "1")
            return false;
    }
    return phases > 0;
}

// One file into a string -- the readers below need the bytes, not the engine's asset search. Every path
// they take is absolute or env-supplied, so a plain ifstream is the same read `FileUtils` performed.
static std::string readFileToString(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return {};
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// ---- the shared growth curves (`unit_growth.tsv`) -----------------------------------------------------
// Parsed once, keyed (growthType, maxLv), percentage indexed by level-1 -- the host's `UnitGrowMst::getGrowthRate`.
namespace
{
struct GrowthCurves
{
    bool ok     = false;
    int rows    = 0;
    int skipped = 0;
    std::map<std::pair<int, int>, std::vector<int>> byKey;
};
}  // namespace

static const GrowthCurves& growthCurves()
{
    static const GrowthCurves g = [] {
        GrowthCurves out;
        // PHYSICAL, unlike the corpus defaults: the oracle harnesses link this engine-free file with no provider.
        // Rooted at FFBE_ROOT so this file has no machine of its own -- an unset root prints a relative miss.
        const std::string path = envStr("PROBE_UNIT_GROWTH", apppaths::dataPath("ffbe/unit_growth.tsv"));
        const std::string data = readFileToString(path);
        if (data.empty())
        {
            printf("PROBE: unit_growth = NOT READABLE (%s)\n", path.c_str());
            return out;
        }
        out.ok             = true;
        const auto integer = [](const std::string& s) {
            return !s.empty() && s.find_first_not_of("0123456789") == std::string::npos;
        };
        std::size_t pos = 0;
        while (pos < data.size())
        {
            std::size_t eol = data.find('\n', pos);
            if (eol == std::string::npos)
                eol = data.size();
            std::string line = data.substr(pos, eol - pos);
            pos              = eol + 1;
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (line.empty() || line[0] == '#')
                continue;
            // growthType \t maxLv \t level \t pct
            const auto f = splitOn(line, '\t');
            if (f.size() < 4 || !integer(f[0]) || !integer(f[1]) || !integer(f[2]) || !integer(f[3]))
            {
                ++out.skipped;
                continue;
            }
            const int type = std::atoi(f[0].c_str()), maxLv = std::atoi(f[1].c_str());
            const int lv = std::atoi(f[2].c_str()), pct = std::atoi(f[3].c_str());
            if (lv < 1)
            {
                ++out.skipped;
                continue;
            }
            auto& curve = out.byKey[{type, maxLv}];
            if ((int)curve.size() < lv)
                curve.resize(lv, -1);
            curve[lv - 1] = pct;
            ++out.rows;
        }
        printf("PROBE: unit_growth = %zu curve(s), %d row(s) (%d skipped)\n", out.byKey.size(), out.rows, out.skipped);
        return out;
    }();
    return g;
}

int unitGrowthPct(int growthType, int maxLv, int level)
{
    const auto& g = growthCurves();
    const auto it = g.byKey.find({growthType, maxLv});
    if (it == g.byKey.end() || level < 1 || level > (int)it->second.size())
        return -1;
    return it->second[level - 1];
}

int unitStatAt(const UnitIdentity& unit, int statIndex, int level)
{
    if (statIndex < 0 || statIndex >= 6)
        return -1;
    const int mn  = statSlot(unit.stats[statIndex], 0);
    const int mx  = statSlot(unit.stats[statIndex], 1);
    const int pct = unitGrowthPct(unit.growthType, unit.maxLv, level);
    if (mn < 0 || mx < 0 || pct < 0)
        return -1;
    return mn + (mx - mn) * pct / 100;  // the client's signed, truncating /100 (0x19f0530..0x19f0544)
}
