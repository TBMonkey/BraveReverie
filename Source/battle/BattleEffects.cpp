// BattleEffects.cpp -- the data walk, the 60 fps schedule and the two runtime adapters of the battle
// screen's skill-effect layer (its contract, derivation and addresses are the header's). Why its own
// module: the schedulers are data structures, not scene code -- no field, no units, no action queue,
// no damage calculator. Not modelled here: a phase's own action queue (every phase plays on this
// action's clock), mode-2 shake (`createEasing`/`shakeLayer2`), and the damage VALUE (the caller's
// fixture until the calculator exists). Client facts and the cue join's traps: `notes/ax30_audio.md`
// §the battle-bank join.

#include "BattleEffects.h"
#include "core/Log.h"

#include "AppPaths.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <sstream>

#include "BmbEffect.h"
#include "HostData.h"
#include "res/ResourceProvider.h"

namespace
{
// One fixed-seed generator for everything random the invocation data asks for (anchor jitter, shake
// amplitudes), so a capture pair is reproducible -- the client's values are unobservable randomness.
std::mt19937& invokeRng()
{
    static std::mt19937 rng(0x5EED1CEu);
    return rng;
}

// The sourced battle cues: `scripts/se_cue_table.py` walks each `F_EFFECT_GROUP_MST` `1fVZ3rKd` and stages the
// `(cue, kind)` join via `harness/se_hunt.py` (`notes/ax30_audio.md` §the battle-bank join); a miss: "not sourced".
struct SeCue
{
    int cue  = 0;
    int kind = 0;  // 1 = Common bank (`Ver36_SE.acb`), 2 = System bank (`Ver15_System.acb`)
    std::string bank;
    std::string name;
    std::string note;  // `exact` / `seq±Nms` (playback trim) / `no-subsong` / `not-in-bank`
};

std::vector<std::string> splitTabs(const std::string& s)
{
    std::vector<std::string> out;
    std::size_t p = 0;
    while (p <= s.size())
    {
        const auto c = s.find('\t', p);
        out.push_back(s.substr(p, c == std::string::npos ? std::string::npos : c - p));
        if (c == std::string::npos)
            break;
        p = c + 1;
    }
    return out;
}

// Read once (`PROBE_SE_CUES` overrides); the emitted table is 813 rows, a few KB.
const std::vector<SeCue>& seCueTable()
{
    static const std::vector<SeCue> table = [] {
        std::vector<SeCue> rows;
        const std::string path = res::envPath("PROBE_SE_CUES", "ffbe/se_cue_table.tsv");
        std::istringstream in(ax::FileUtils::getInstance()->getStringFromFile(path));
        if (in.str().empty())
        {
            printf(
                "BATTLEFX: the generated cue table %s is absent/empty -- every scheduled group sound will "
                "report \"not sourced\" (run scripts/se_cue_table.py --emit)\n",
                path.c_str());
            return rows;
        }
        std::string line;
        while (std::getline(in, line))
        {
            if (line.empty() || line[0] == '#' || line.rfind("cue_id\t", 0) == 0)
                continue;
            const auto f = splitTabs(line);
            if (f.size() < 7)
                continue;
            SeCue c;
            c.cue  = std::atoi(f[0].c_str());
            c.kind = std::atoi(f[1].c_str());
            c.bank = f[2];
            c.name = f[4];
            c.note = f[6];
            rows.push_back(std::move(c));
        }
        printf("BATTLEFX: cue table %s -- %zu row(s)\n", path.c_str(), rows.size());
        return rows;
    }();
    return table;
}

const SeCue* battleCueLookup(int cue, int kind)
{
    for (const SeCue& r : seCueTable())
        if (r.cue == cue && r.kind == kind)
            return &r;
    return nullptr;
}

// `GameUtils::playEffectWithGroupID`'s jitter: `CommonUtils::getRandom(-8, 8)` twice, applied only when
// the anchor is > 3 (0x19f4628/0x19f4638 with the `csel` gate at 0x19f46a8/0x19f46fc).
float anchorJitter(int anchor)
{
    if (!effectAnchorJitters(anchor))
        return 0.0f;
    return static_cast<float>(std::uniform_int_distribution<int>(-8, 8)(invokeRng()));
}

// `CommonUtils::getRandom(lo, hi)`, the shake amplitude draw: `getRandom(range/2, range)` in `shakeLayer`.
// `range == 0` draws 0 (the client's getRandom with lo == hi is that value).
float shakeAmplitude(int range)
{
    if (range == 0)
        return 0.0f;
    const int lo = range / 2;
    const int hi = range;
    const int v  = lo <= hi ? std::uniform_int_distribution<int>(lo, hi)(invokeRng())
                            : std::uniform_int_distribution<int>(hi, lo)(invokeRng());
    // `judgePercent(50.0f)` twice in `shakeLayer` -> each axis takes a random sign.
    const bool negative = std::uniform_int_distribution<int>(0, 1)(invokeRng()) != 0;
    return static_cast<float>(negative ? -v : v);
}

// The record is in the client's y-DOWN field space and the host rects are those regions in a y-UP canvas, so y
// transposes: arm 1/4 (top) is the far edge, 3/6 (feet) the origin, 2/5 the midpoint, and +y subtracts.
int flipYArm(int anchor)
{
    switch (anchor)
    {
    case 1:
        return 3;
    case 4:
        return 6;
    case 2:
        return 2;
    case 5:
        return 5;
    case 3:
        return 1;
    case 6:
        return 4;
    default:
        return anchor;  // not a value the game emits; `effectAnchorValue` returns 0 for it
    }
}
}  // namespace

BattleEffects::BattleEffects()
{
    // Effekseer is the default: it is the production path, and BMB is a dev-only oracle a build may not contain
    // (AX_ENABLE_BMB default OFF). Inverted until today, so a stock build-b ran the battle with no effects.
    const char* impl = std::getenv("PROBE_FX_IMPL");
    _useBishamon     = impl != nullptr && (std::string(impl) == "bishamon" || std::string(impl) == "bmb");
}

BattleEffects::~BattleEffects() = default;

void BattleEffects::setDesignSize(float w, float h)
{
    _designW = w;
    _designH = h;
    // `BishamonDataList::Initialize` 0x1edcd10: 1136 / min(screenW, screenH) -- 1.775 at 640x1136
    // (`EFFECT_MST.scale` multiplies on top; rule BT-028).
    _fieldScale = (w > 0.0f && h > 0.0f) ? 1136.0f / std::min(w, h) : 1.0f;
    printf("BATTLEFX: field scale %.4f (1136/min(%.0f,%.0f), BT-028) runtime=%s\n", _fieldScale, w, h,
           _useBishamon ? "bishamon (.bmb)" : "effekseer (.efkefc)");
}

void BattleEffects::setFieldRects(const ax::Rect& full, const ax::Rect& enemySide, const ax::Rect& allySide)
{
    _fieldFull     = full;
    _fieldEnemy    = enemySide;
    _fieldAlly     = allySide;
    _hasFieldRects = true;
    printf(
        "BATTLEFX: field rect (%.0f,%.0f %.0fx%.0f) = Rect(0,0,field_area.w, field_area.y+field_area.h) "
        "(MissionBattleManager::initializeChild 0x1af20e4); enemy half (%.0f,%.0f %.0fx%.0f), ally half "
        "(%.0f,%.0f %.0fx%.0f) -- placement 2\n",
        full.origin.x, full.origin.y, full.size.width, full.size.height, enemySide.origin.x, enemySide.origin.y,
        enemySide.size.width, enemySide.size.height, allySide.origin.x, allySide.origin.y, allySide.size.width,
        allySide.size.height);
}

void BattleEffects::prepare()
{
    if (!_useBishamon || _canvas == nullptr || _designW <= 0.0f)
        return;
    _bmbRuntime = BmbEffectEmitter::createEmpty(static_cast<int>(_designW), static_cast<int>(_designH));
    if (_bmbRuntime == nullptr || !_bmbRuntime->ok())
    {
        printf("BATTLEFX: bishamon runtime FAILED to load -- falling back to the converted .efkefc\n");
        _useBishamon = false;
        return;
    }
    _canvas->addChild(_bmbRuntime, 1);
    printf("BATTLEFX: bishamon runtime ready (one guest scene; each effect is an animation slot)\n");
}

void BattleEffects::prepareDev()
{
    _devPrepared = true;
    // The A/B viewer fires EITHER arm at any time, so the Bishamon runtime must exist even when the env var
    // chose Effekseer as the default -- `prepare()`'s early-out is the one-arm case only.
    if (_bmbRuntime == nullptr && _canvas != nullptr && _designW > 0.0f)
    {
        _bmbRuntime = BmbEffectEmitter::createEmpty(static_cast<int>(_designW), static_cast<int>(_designH));
        if (_bmbRuntime == nullptr || !_bmbRuntime->ok())
        {
            printf("DEVFX: bishamon runtime FAILED to load -- the BMB button will report it (the EFK arm stands)\n");
            _bmbRuntime = nullptr;
        }
        else
        {
            _canvas->addChild(_bmbRuntime, 1);
            printf("DEVFX: bishamon runtime ready (one guest scene; each effect is an animation slot)\n");
        }
    }
}

bool BattleEffects::playDevSubject(DevArm arm,
                                   const std::string& efkPath,
                                   const std::string& bmbPath,
                                   const ax::Vec2& pos,
                                   int scalePct)
{
    if (_canvas == nullptr)
    {
        printf("DEVFX: no canvas -- nothing to spawn on\n");
        return false;
    }
    Pending p;
    p.framesLeft = 0;  // the dev trigger has no schedule: fire on the next tick
    p.effectId   = 0;
    p.pos        = pos;
    p.scalePct   = scalePct > 0 ? scalePct : 100;
    if (arm == DevArm::Bmb)
    {
        p.bmbPath = bmbPath;
        p.origin  = "dev trigger (BMB)";
    }
    else
    {
        p.efkPath = efkPath;
        p.origin  = "dev trigger (EFK)";
    }
    printf("DEVFX: fire %s at (%.1f,%.1f) scale %d%% -- bmb='%s' efk='%s'\n", arm == DevArm::Bmb ? "BMB" : "EFK", pos.x,
           pos.y, p.scalePct, bmbPath.c_str(), efkPath.c_str());
    fflush(stdout);
    // Straight to `emit`, not `emitBmb`/`emitEfk`: the arm is the BUTTON's choice, and `emit` would re-read
    // `PROBE_FX_IMPL` and could quietly run the other runtime.
    emit(p);
    return true;
}

int BattleEffects::playLimitBurst(long long lbId,
                                  int lbLevel,
                                  const ax::Rect& casterRect,
                                  const ax::Rect& targetRect,
                                  long long total,
                                  int casterSlot,
                                  const std::vector<int>& elements)
{
    const SkillEffectRow lb = limitBurstEffectRow(lbId, lbLevel);
    printf("BATTLEFX: LB %lld -- %s\n", lbId, lb.why.c_str());
    if (!lb.found)
        return 0;
    // The target side (BT-033): the case-2 rect is the TARGET's field half; an LB's target list is not modelled.
    // `skillTargetIsAlly` reads TARGET codes (`a4hXTIm0` -> `setTarget` +0x70, not process types): 0.91% error.
    const TargetSide side = skillTargetIsAlly(lb) ? TargetSide::Ally : TargetSide::Enemy;
    printf("BATTLEFX:   target side %s (target codes '%s' -- HOST READING, run text-validated)\n",
           side == TargetSide::Ally ? "ALLY" : "enemy", lb.targetCodes.c_str());
    return scheduleSkill(lb, "LB " + std::to_string(lbId), casterRect, targetRect, side, /*targetSlot=*/1, total,
                         /*casterIsEnemy=*/false, casterSlot, /*absorbPercent=*/0, elements);
}

int BattleEffects::playMagic(long long magicId,
                             const ax::Rect& casterRect,
                             const ax::Rect& targetRect,
                             long long total,
                             int targetSlot,
                             int casterSlot,
                             const std::vector<int>& elements)
{
    const SkillEffectRow row = magicEffectRow(magicId);
    printf("BATTLEFX: magic %lld -- %s\n", magicId, row.why.c_str());
    if (!row.found)
        return 0;
    // The record's own side (BT-035): the host's staged target is the enemy, so a placement-2 ally effect (Cura, a
    // party buff) would otherwise land on the enemy field. 0.00% error over the 215 labelled placement-2 rows.
    const TargetSide side = skillTargetIsAlly(row) ? TargetSide::Ally : TargetSide::Enemy;
    printf("BATTLEFX:   target side %s (target codes '%s' -- HOST READING, description-validated)\n",
           side == TargetSide::Ally ? "ALLY" : "enemy", row.targetCodes.c_str());
    return scheduleSkill(row, "magic " + std::to_string(magicId), casterRect, targetRect, side, targetSlot, total,
                         /*casterIsEnemy=*/false, casterSlot, /*absorbPercent=*/0, elements);
}

int BattleEffects::playAbility(long long abilityId,
                               const ax::Rect& casterRect,
                               const ax::Rect& targetRect,
                               long long total,
                               int targetSlot,
                               int casterSlot,
                               const std::vector<int>& elements)
{
    const SkillEffectRow row = abilityEffectRow(abilityId);
    printf("BATTLEFX: ability %lld -- %s\n", abilityId, row.why.c_str());
    if (!row.found)
        return 0;
    // The same record-side rule (ability 0.10% error over 3,088 labelled placement-2 rows).
    const TargetSide side = skillTargetIsAlly(row) ? TargetSide::Ally : TargetSide::Enemy;
    printf("BATTLEFX:   target side %s (target codes '%s' -- HOST READING, description-validated)\n",
           side == TargetSide::Ally ? "ALLY" : "enemy", row.targetCodes.c_str());
    return scheduleSkill(row, "ability " + std::to_string(abilityId), casterRect, targetRect, side, targetSlot, total,
                         /*casterIsEnemy=*/false, casterSlot, /*absorbPercent=*/0, elements);
}

int BattleEffects::playMonsterSkill(const SkillEffectRow& skill,
                                    const std::string& originTag,
                                    const ax::Rect& casterRect,
                                    const ax::Rect& targetRect,
                                    int targetSlot,
                                    long long total,
                                    bool casterIsEnemy,
                                    int casterSlot,
                                    int absorbPercent,
                                    const std::vector<int>& elements)
{
    // The row came from the fixture rather than a table (`parseSkillEffectRecord`), which is the only difference:
    // the grammar, the placement and the division schedule below are the shared ones.
    return scheduleSkill(skill, originTag, casterRect, targetRect, TargetSide::Ally, targetSlot, total, casterIsEnemy,
                         casterSlot, absorbPercent);
}

int BattleEffects::playAttack(long long unitId,
                              const ax::Rect& casterRect,
                              const ax::Rect& targetRect,
                              long long total,
                              int targetSlot,
                              int casterSlot,
                              const std::vector<int>& elements)
{
    const SkillEffectRow row = unitEffectRow(unitId);
    printf("BATTLEFX: attack unit %lld -- %s\n", unitId, row.why.c_str());
    if (!row.found)
        return 0;
    // The basic ATTACK is definitionally enemy-targeted, and `F_UNIT_MST` carries no placement-2 segment at
    // all (corpus check), so no record-side rule is needed here.
    return scheduleSkill(row, "attack unit " + std::to_string(unitId), casterRect, targetRect, TargetSide::Enemy,
                         targetSlot, total, /*casterIsEnemy=*/false, casterSlot, /*absorbPercent=*/0, elements);
}

// A bare group on one rect (`playEffectWithGroupID` 0x19f3944): the guard case 0x1bbbbc8, group 9000170,
// on the unit's own rect. A one-segment synthetic row keeps the ONE emitter.
int BattleEffects::playGroupOnRect(long long groupId, const ax::Rect& rect, const char* originTag)
{
    SkillEffectRow row;
    row.found = true;
    row.id    = groupId;
    row.name  = originTag != nullptr ? originTag : "group";
    SkillEffectSegment seg;
    seg.phase     = 0;
    seg.frame     = 0;
    seg.groupId   = groupId;
    seg.field2    = 1;
    seg.placement = 3;  // the client's placement code for the CASTER's rect (`playBattleEffect` cases 3/7)
    row.segments.push_back(seg);
    row.phaseCount = 1;
    return scheduleSkill(row, row.name, rect, rect, TargetSide::Ally, 1, -1, false, 1, 0, {});
}

int BattleEffects::playStemOnRect(const std::string& stem, const ax::Rect& rect, const char* originTag)
{
    const std::string logical = "ffbe_corpus/converted/battle_effect/" + stem + ".efkefc";
    if (!res::Provider::instance().exists(logical))
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("BATTLEFX: boss-dead flash %s is MISSING -- no .efkefc in the pack", logical.c_str()),
                   {{"logical", logical}, {"kind", "effect_asset"}});
        fflush(stdout);
        return 0;
    }
    Pending p;
    p.efkPath    = res::path(logical);
    p.pos        = ax::Vec2(rect.getMidX(), rect.getMidY());
    p.scalePct   = 100;
    p.origin     = originTag != nullptr ? originTag : "stem";
    p.observeEnd = true;  // the boss-dead flash is waited on, so its emitter must outlive its own end
    _pending.push_back(p);
    printf("BATTLEFX: queued the boss-dead flash %s at (%.0f,%.0f) -- layer 5 z 0xff\n", logical.c_str(), p.pos.x,
           p.pos.y);
    fflush(stdout);
    return 1;
}

int BattleEffects::playStemOnField(const std::string& stem, const char* originTag)
{
    if (!_hasFieldRects)
    {
        printf("BATTLEFX: boss-dead flash %s -- no field rect (setFieldRects was not called)\n", stem.c_str());
        return 0;
    }
    return playStemOnRect(stem, _fieldFull, originTag);
}

bool BattleEffects::bossDeadEffectEnded()
{
    if (_observed == nullptr)
        return true;  // never created, or already reaped: nothing left to wait for
    if (_observed->isPlaying())
        return false;
    // `setRemoveOnStop(false)` kept it alive past its end; reap it so the canvas does not accumulate dead
    // emitters (the client's list drops a finished entry the same way).
    _observed->removeFromParent();
    _observed = nullptr;
    return true;
}

int BattleEffects::scheduleSkill(const SkillEffectRow& skill,
                                 const std::string& originTag,
                                 const ax::Rect& casterRect,
                                 const ax::Rect& targetRect,
                                 TargetSide side,
                                 int targetSlot,
                                 long long total,
                                 bool casterIsEnemy,
                                 int casterSlot,
                                 int absorbPercent,
                                 const std::vector<int>& elements)
{
    // The damage schedule (STAGED S-9): the row's own `a9DvZ70c` divisions, one hit each -- Rain's LB at frames 3
    // and 59 (effects 2/57). `setDamage` 0x1bad170 -> `decHp` 0x1bd0768; TIMING/SPLIT the record's, VALUE the caller's.
    for (std::size_t h = 0; h < skill.damageDivisions.size(); ++h)
    {
        const DamageDivision& d = skill.damageDivisions[h];
        // The same filter for the DAMAGE schedule: a phase's divisions land on its own clock, so an action that
        // plays phase k must not schedule phases 0..n-1's hits again.
        if (_activePhase >= 0 && d.phase != _activePhase)
            continue;
        PendingHit hit;
        // A negative frame would never decrement past 0 (`> 0` guard) and would sit pending forever, silently --
        // clamp to 0 (fires next tick, the client's wait-count <=0 gate) and say so.
        hit.framesLeft = std::max(0, d.frame);
        if (d.frame < 0)
            printf("BATTLEFX:   hit %zu has frame %d < 0 -- clamped to 0 (the client's wait gate fires at <= 0)\n",
                   h + 1, d.frame);
        hit.ordinal = (int)(h + 1);
        hit.percent = d.percent;
        hit.pos     = d.pos;
        hit.type    = d.type;
        hit.origin  = originTag;
        // The hit carries its own destination: the side the effect targets is the side the damage lands on
        // (`TargetSide::Enemy` = the player's action, `Ally` = the enemy's).
        hit.targetIsEnemy = side == TargetSide::Enemy;
        hit.targetSlot    = targetSlot;
        hit.casterIsEnemy = casterIsEnemy;
        hit.casterSlot    = casterSlot;
        hit.absorbPercent = absorbPercent;
        hit.total         = total;     // the action's own value, captured here (the audit's cross-contamination fix)
        hit.elements      = elements;  // the ACTION's element list (`DamageData`'s own, read by the absorb gate)
        printf("BATTLEFX:   hit %zu scheduled in %d frame(s): %d%% of the total (pos %d type %d) -- %s\n", h + 1,
               hit.framesLeft, hit.percent, hit.pos, hit.type, hit.origin.c_str());
        _hitPending.push_back(std::move(hit));
    }
    if (skill.damagePhaseCount > 0)
        printf(
            "BATTLEFX:   the damageFrame carries %d `@` part(s) -- the client splits it per phase "
            "(`BattleUtils::getDmgDivCnt` 0x1b40b0c reads literal `@`); the host schedules all %zu division(s) "
            "on this action's clock (the per-phase queue is not modelled)\n",
            skill.damagePhaseCount, skill.damageDivisions.size());
    if (skill.damageSeparatorUnread)
        printf(
            "BATTLEFX:   the skill row's damageFrame carries `&` -- UNREAD: the divisions below are the "
            "HOST's reading of the `-`/`@` parts, not the client's\n");

    int scheduled = 0;
    // The `@` phases: the client splits the effectFrame at `setEffectFrame` 0x1b6f40c into one PHASE per `@` and
    // `readySkill` 0x1bc7414 queues one action each; the host has no queue, so all play on this action's clock.
    if (skill.phasedQueueUnread)
        printf(
            "BATTLEFX:   the effectFrame carries %d `@` phases -- the client queues one action per phase "
            "(BattleUnitSkill::setEffectFrame -> readySkill); AX-111 (a) plays them SEQUENTIALLY: each phase's own "
            "rows are scheduled when that phase's action starts (this call schedules phase %d of the %zu segment(s))\n",
            skill.phaseCount, _activePhase, skill.segments.size(), skill.phaseCount, skill.segments.size());
    for (std::size_t s = 0; s < skill.segments.size(); ++s)
    {
        const SkillEffectSegment& seg = skill.segments[s];
        // A phase's segments are scheduled by THAT phase's own action, so skip the others. `-1` (nothing set)
        // keeps the pre-change behaviour -- every phase on this action's clock.
        if (_activePhase >= 0 && seg.phase != _activePhase)
            continue;
        // The per-skill clock: `BattleUnit::playBattleEffect` passes `frame = f0 + base` (base 0 in the
        // procSkill call at 0x1bb35f4 where w5 = 0); this is that f0.
        const int baseFrame = std::max(0, seg.frame);
        // Placement -- the record's own code, `playBattleEffect`'s switch 0x1ba88d0..0x1ba892c: 1 -> the target's
        // `getEffectDispRect(0)`, 3/7 -> the caster's, 2 -> the side's field rect; 4/5/6/8/9 logged, not guessed.
        const ax::Rect* rect = nullptr;
        const char* rectName = nullptr;
        switch (seg.placement)
        {
        case 1:
            rect     = &targetRect;
            rectName = "target";
            break;
        case 2:
            // The target side's field rect (BT-033): the rect prepared at 0x1ba86e0-0x1ba8744, `+0x8b0`'s `getType()`
            // picking 0x1b0b298/0x1b0b370 (half of `getFieldRect`); else Black Hole and Cecil's buff were skipped.
            if (!_hasFieldRects)
            {
                printf(
                    "BATTLEFX:   segment %zu (phase %d) placement 2 needs the field rect, and `setFieldRects` "
                    "was not called (the layout's field_area did not resolve) -- segment SKIPPED\n",
                    s + 1, seg.phase);
                continue;
            }
            rect     = side == TargetSide::Ally ? &_fieldAlly : &_fieldEnemy;
            rectName = side == TargetSide::Ally ? "ally field" : "enemy field";
            break;
        case 3:
        case 7:
            rect     = &casterRect;
            rectName = "caster";
            break;
        default:
            printf(
                "BATTLEFX:   segment %zu (phase %d) placement %d is not modelled yet (the client's switch: "
                "4 = `Rect(0,0,fieldW,fieldH)`, 5/6/8/9 = AnimeMoveParams between the units) -- segment "
                "SKIPPED, not re-aimed\n",
                s + 1, seg.phase, seg.placement);
            continue;
        }
        const EffectGroupRow group = effectGroupRow(seg.groupId);
        printf("BATTLEFX:   segment %zu (phase %d): frame %d group %lld placement %d (%s) field2 %d -- %s\n", s + 1,
               seg.phase, seg.frame, seg.groupId, seg.placement, rectName, seg.field2, group.why.c_str());
        if (!group.found)
            continue;
        // The group's sounds: row-level, not segment-level, on the effects' clock (`playSEWithGroupID` adds the
        // parsed frame to the caller's, `add w2, w27, w20` @0x19f5000), scheduled before the empty-segments check.
        for (const SoundCue& sc : group.sounds)
        {
            PendingSound ps;
            ps.framesLeft = baseFrame + sc.frame;
            ps.cue        = sc.cue;
            ps.kind       = sc.kind;
            ps.origin     = originTag + " -> group " + std::to_string(seg.groupId);
            printf("BATTLEFX:   sound scheduled in %d frame(s): cue %d kind %d -- %s\n", ps.framesLeft, ps.cue, ps.kind,
                   ps.origin.c_str());
            _soundPending.push_back(std::move(ps));
        }
        // The screen shake: mode 1 is `BattleShakeEffect::create` -> `shakeLayer`; mode 2 (`createEasing` ->
        // `shakeLayer2`) is NOT modelled -- logged, never fitted. A zero amplitude or count is the client's no-op.
        if (group.shake.present)
        {
            if (group.shake.mode != 1)
                printf("BATTLEFX:   shake mode %d (createEasing/shakeLayer2) is not modelled -- SKIPPED\n",
                       group.shake.mode);
            else if (group.shake.count <= 0 || (group.shake.rangeX == 0 && group.shake.rangeY == 0))
                printf("BATTLEFX:   shake record is the client's no-op (count %d, range %d,%d)\n", group.shake.count,
                       group.shake.rangeX, group.shake.rangeY);
            else
            {
                PendingShake sh;
                sh.framesLeft = baseFrame + group.shake.frame;
                sh.mode       = group.shake.mode;
                sh.rangeX     = group.shake.rangeX;
                sh.rangeY     = group.shake.rangeY;
                sh.count      = group.shake.count;
                sh.time       = group.shake.time;
                sh.time2      = group.shake.time2;
                sh.origin     = originTag + " -> group " + std::to_string(seg.groupId);
                printf("BATTLEFX:   shake scheduled in %d frame(s): range (%d,%d) count %d leg %.4fs (from %s)\n",
                       sh.framesLeft, sh.rangeX, sh.rangeY, sh.count, sh.time * 0.5f, sh.origin.c_str());
                _shakePending.push_back(std::move(sh));
            }
        }
        if (group.segments.empty())
            continue;  // the sound/shake above still stood (the client processes the row, not only its effects)
        for (std::size_t g = 0; g < group.segments.size(); ++g)
        {
            const EffectGroupSegment& gs = group.segments[g];
            Pending p;
            p.framesLeft = baseFrame + gs.frame;  // 0x19f471c: `frame = segment frame + caller's frame`
            p.effectId   = gs.effectId;
            // The rect is the unit the record's placement code names (case 1 = the target); anchor + offset
            // are the record's, transposed into the canvas's y-up space (`flipYArm`).
            p.pos = ax::Vec2(effectAnchorValue(gs.anchorX, rect->origin.x, rect->size.width) +
                                 static_cast<float>(gs.offsetX) + anchorJitter(gs.anchorX),
                             effectAnchorValue(flipYArm(gs.anchorY), rect->origin.y, rect->size.height) -
                                 static_cast<float>(gs.offsetY) - anchorJitter(gs.anchorY));

            EffectRow er;
            p.efkPath  = resolveEffectAsset(gs.effectId, &er);
            p.scalePct = er.found && er.scalePct > 0 ? er.scalePct : 100;
            // The source `.bmb` for the Bishamon runtime: `params` field 0, `.bmb` under the pre-convert
            // corpus root (the same file the Bishamon conversion consumed).
            if (er.found && !er.params.empty())
            {
                std::string file       = er.params.substr(0, er.params.find(':'));
                const auto dot         = file.rfind('.');
                const std::string stem = dot == std::string::npos ? file : file.substr(0, dot);
                std::string root =
                    envStr("PROBE_BMB_ROOT", apppaths::dataPath("FFBE_Corpus/pre_convert/battle_effect/"));
                if (!root.empty() && root.back() != '/')
                    root += '/';
                const std::string path = root + stem + ".bmb";
                if (ax::FileUtils::getInstance()->isFileExist(path))
                    p.bmbPath = path;
            }
            p.origin = originTag + " -> group " + std::to_string(seg.groupId) + " segment " + std::to_string(g + 1) +
                       " @" + rectName;
            // Viewing aid (mirrors `PROBE_FX_POS` on the isolation screen): force the spawn point in canvas space,
            // so one run tells a placement bug from an emitter bug. The record's own placement stays the default.
            if (const char* o = std::getenv("PROBE_LB_POS"))
            {
                float ox = 0.0f, oy = 0.0f;
                if (std::sscanf(o, "%f,%f", &ox, &oy) == 2)
                {
                    p.pos = ax::Vec2(ox, oy);
                    p.origin += " [PROBE_LB_POS override]";
                }
            }
            printf(
                "BATTLEFX:   group segment %zu: frame %d effect %lld anchor (%d,%d) offset (%d,%d) -> "
                "efk='%s' bmb='%s' scale %d%% -- %s\n",
                g + 1, gs.frame, gs.effectId, gs.anchorX, gs.anchorY, gs.offsetX, gs.offsetY,
                p.efkPath.empty() ? "(none)" : p.efkPath.c_str(), p.bmbPath.empty() ? "(none)" : p.bmbPath.c_str(),
                p.scalePct, er.why.c_str());
            if (p.efkPath.empty() && p.bmbPath.empty())
            {
                printf("BATTLEFX:   segment %zu effect %lld: no asset on disk -- NOT substituting\n", g + 1,
                       gs.effectId);
                continue;
            }
            printf("BATTLEFX:   scheduled effect %lld in %d frame(s) at (%.1f,%.1f) [%s rect %.0f,%.0f %.0fx%.0f]\n",
                   gs.effectId, p.framesLeft, p.pos.x, p.pos.y, rectName, rect->origin.x, rect->origin.y,
                   rect->size.width, rect->size.height);
            _pending.push_back(std::move(p));
            ++scheduled;
        }
    }
    fflush(stdout);
    return scheduled;
}

void BattleEffects::tick(float dtSeconds)
{
    ++_ticks;
    if (_manager != nullptr)
        _manager->update(dtSeconds);
    // The Bishamon runtime steps every animation slot it holds; a one-shot that has ended is skipped.
    if (_bmbRuntime != nullptr)
        _bmbRuntime->step(dtSeconds);

    // The schedule counts the client's 60 fps frames (`dt * 60`, the adapter's own conversion). The clock ALWAYS
    // advances: consuming only when an entry was pending banked idle frames and drained them in one tick.
    _frameAcc += dtSeconds * 60.0f;
    while (_frameAcc >= 1.0f)
    {
        _frameAcc -= 1.0f;
        for (std::size_t i = 0; i < _pending.size();)
        {
            if (_pending[i].framesLeft > 0)
                --_pending[i].framesLeft;
            if (_pending[i].framesLeft == 0)
            {
                emit(_pending[i]);
                _pending.erase(_pending.begin() + static_cast<std::ptrdiff_t>(i));
            }
            else
                ++i;
        }
        // The shakes wait on the same frame clock as the effects they belong to.
        for (std::size_t i = 0; i < _shakePending.size();)
        {
            if (_shakePending[i].framesLeft > 0)
                --_shakePending[i].framesLeft;
            if (_shakePending[i].framesLeft == 0)
            {
                startShake(_shakePending[i]);
                _shakePending.erase(_shakePending.begin() + static_cast<std::ptrdiff_t>(i));
            }
            else
                ++i;
        }
        // The damage divisions wait on the same clock: at zero `decHp` runs in the client and the host's callback
        // stands in for the battle-flow engine (STAGED S-9).
        for (std::size_t i = 0; i < _hitPending.size();)
        {
            if (_hitPending[i].framesLeft > 0)
                --_hitPending[i].framesLeft;
            if (_hitPending[i].framesLeft == 0)
            {
                const PendingHit h = _hitPending[i];
                // The tick is here so the hit's own clock is not inferred from line order: schedule +42 = tick 232
                // against a SPAWN at tick 230. The spawn line has printed its tick all along.
                printf("BATTLEFX:   HIT %d fires: %d%% of the total (pos %d type %d) -- %s (tick %lld)\n", h.ordinal,
                       h.percent, h.pos, h.type, h.origin.c_str(), _ticks);
                if (onHit)
                    onHit(h.targetIsEnemy, h.targetSlot, h.ordinal, h.percent, h.pos, h.type, h.total, h.casterIsEnemy,
                          h.casterSlot, h.absorbPercent, h.elements);
                _hitPending.erase(_hitPending.begin() + static_cast<std::ptrdiff_t>(i));
            }
            else
                ++i;
        }
        // The group sounds wait on the same clock: at zero the cue plays through the recovered-file convention --
        // an unsourced cue prints "not sourced" and plays nothing.
        for (std::size_t i = 0; i < _soundPending.size();)
        {
            if (_soundPending[i].framesLeft > 0)
                --_soundPending[i].framesLeft;
            if (_soundPending[i].framesLeft == 0)
            {
                const PendingSound s = _soundPending[i];
                const SeCue* cue     = battleCueLookup(s.cue, s.kind);
                std::string chain = s.origin + " soundFrame -> playSEWithGroupID (kind " + std::to_string(s.kind) + ")";
                if (cue == nullptr)
                    chain += " [cue not in the generated table -- not sourced]";
                else if (!cue->note.empty() && cue->note != "exact")
                    chain += " [cue note " + cue->note + " -- the host plays the whole waveform; no trim/loop policy]";
                printf("BATTLEFX:   SOUND fires: cue %d kind %d -- %s\n", s.cue, s.kind, s.origin.c_str());
                playRecoveredSe("battle hit", cue != nullptr ? cue->name.c_str() : nullptr, chain.c_str());
                _soundPending.erase(_soundPending.begin() + static_cast<std::ptrdiff_t>(i));
            }
            else
                ++i;
        }
    }
    tickShake(dtSeconds);
}

void BattleEffects::startShake(const PendingShake& s)
{
    if (_canvas == nullptr)
        return;
    if (_shake.active)
        printf(
            "BATTLEFX: SHAKE -- a previous shake was still running; the client runs both actions on the "
            "layer, the host replaces (never observed to overlap in the LB data)\n");
    _shake.active = true;
    _shake.rangeX = s.rangeX;
    _shake.rangeY = s.rangeY;
    _shake.count  = s.count;
    // `shakeLayer`'s `fmul s8, s0, #0.5`: every MoveBy leg lasts time/2. A zero time would loop forever in
    // the leg machine, so it floors at one frame -- the client's zero-duration MoveBy is instant either way.
    _shake.legSeconds = s.time * 0.5f;
    if (_shake.legSeconds <= 0.0f)
        _shake.legSeconds = 1.0f / 60.0f;
    _shake.elapsed = 0.0f;
    _shake.leg     = 0;
    _shake.dx      = shakeAmplitude(s.rangeX);
    _shake.dy      = shakeAmplitude(s.rangeY);
    _canvas->setPosition(_canvasBase);
    printf(
        "BATTLEFX: SHAKE start -- offset (%.1f,%.1f) px, %d repetition(s), leg %.4fs (%.1f frames), %d legs "
        "total (from %s)\n",
        _shake.dx, _shake.dy, _shake.count, _shake.legSeconds, _shake.legSeconds * 60.0f, _shake.count * 5,
        s.origin.c_str());
    fflush(stdout);
}

void BattleEffects::tickShake(float dtSeconds)
{
    if (!_shake.active || _canvas == nullptr)
        return;
    const int legs = _shake.count * 5;
    _shake.elapsed += dtSeconds;
    while (_shake.elapsed >= _shake.legSeconds)
    {
        _shake.elapsed -= _shake.legSeconds;
        if (++_shake.leg >= legs)
            break;
    }
    if (_shake.leg >= legs)
    {
        _canvas->setPosition(_canvasBase);
        _shake.active = false;
        printf("BATTLEFX: SHAKE end -- canvas back at (%.0f,%.0f)\n", _canvasBase.x, _canvasBase.y);
        fflush(stdout);
        return;
    }
    const float p = std::min(1.0f, _shake.elapsed / _shake.legSeconds);
    ax::Vec2 off(0.0f, 0.0f);
    switch (_shake.leg % 5)
    {
    case 0:
        off.x = _shake.dx * p;  // MoveBy(time/2, (+dx, 0))
        break;
    case 1:
        off.x = _shake.dx * (1.0f - p);  // MoveBy(time/2, (-dx, 0)) -- back to the base
        break;
    case 2:
        off.y = _shake.dy * p;  // MoveBy(time/2, (0, +dy))
        break;
    case 3:
        off.y = _shake.dy * (1.0f - p);  // MoveBy(time/2, (0, -dy))
        break;
    default:
        break;  // the DelayTime(time/2) hold
    }
    _canvas->setPosition(_canvasBase + off);
}

void BattleEffects::beginPass(AxRenderArg state, float globalZOrder)
{
    if (_manager)
        _manager->begin(state, globalZOrder);
}

void BattleEffects::endPass(AxRenderArg state, float globalZOrder)
{
    if (_manager)
        _manager->end(state, globalZOrder);
}

void BattleEffects::emit(const Pending& p)
{
    // Viewing aid -- the battle twin of the isolation screen's `PROBE_FX_ID=0` baseline: the sequence runs unchanged
    // (dash, action CGS, damage numbers) with every effect suppressed, so a capture pair isolates its pixels.
    if (std::getenv("PROBE_FX_OFF") != nullptr)
    {
        printf("BATTLEFX: effect %lld suppressed (PROBE_FX_OFF) at (%.1f,%.1f) [%s]\n", p.effectId, p.pos.x, p.pos.y,
               p.origin.c_str());
        fflush(stdout);
        return;
    }
    // The toggle is the extension's (`PROBE_FX_IMPL`), mirrored from the isolation screen: bishamon plays
    // the client's own runtime from the source `.bmb`; anything else the converted `.efkefc`.
    if (_useBishamon && !p.bmbPath.empty())
    {
        if (emitBmb(p))
            return;
        printf("BATTLEFX: bishamon emit failed for %s -- trying the converted asset\n", p.bmbPath.c_str());
    }
    if (!p.efkPath.empty() && emitEfk(p))
        return;
    printf("BATTLEFX: effect %lld could not be emitted (%s)\n", p.effectId, p.origin.c_str());
}

bool BattleEffects::emitEfk(const Pending& p)
{
    if (_canvas == nullptr)
        return false;
    // The effect's own directory must be an asset search path or its relative refs (`effect_resource/...`,
    // `../textures/...`) cannot resolve: `.efkefc` in `battle_effect/` references the sibling, and `PROBE_EFFECT` too.
    const auto slash      = p.efkPath.rfind('/');
    const std::string dir = slash == std::string::npos ? std::string() : p.efkPath.substr(0, slash + 1);
    if (!dir.empty() && std::find(_fxPaths.begin(), _fxPaths.end(), dir) == _fxPaths.end())
    {
        ax::FileUtils::getInstance()->addSearchPath(dir);
        ax::FileUtils::getInstance()->addSearchPath(dir + "../");
        _fxPaths.push_back(dir);
        printf("BATTLEFX:   asset search paths += '%s', '%s../'\n", dir.c_str(), dir.c_str());
    }
    if (!_loggerSet)
    {
        // Effekseer fails silently otherwise (its FileInterface returns nullptr with no message): 3.x returns a live
        // Effect whose textures are simply absent, so the isolation screen's diagnostic is set here too.
        _loggerSet = true;
        Effekseer::SetLogger([](Effekseer::LogType t, const std::string& m) {
            printf("EFK_LOG[%d]: %s\n", (int)t, m.c_str());
            fflush(stdout);
        });
    }
    if (_manager == nullptr)
    {
        _manager = efk::EffectManager::create(ax::Size(_designW, _designH));
        if (_manager == nullptr)
            return false;
        _manager->setIsDistortionEnabled(true);
    }
    auto effect = efk::Effect::create(p.efkPath, 1.0f);
    if (!effect)
    {
        printf("BATTLEFX: Effect::create FAILED for %s\n", p.efkPath.c_str());
        return false;
    }
    efk::EffectEmitter* emitter = efk::EffectEmitter::create(_manager);
    if (emitter == nullptr)
        return false;
    emitter->setEffect(effect);
    emitter->setPlayOnEnter(true);
    emitter->setIsLooping(false);  // the client plays a skill effect one-shot
    // The boss-dead flash is waited on, not timed: state 0x30 polls `BishamonData::getEndFlg()`, so the emitter
    // must SURVIVE its own end. Every other effect keeps the engine's default of removing itself on stop.
    if (p.observeEnd)
    {
        emitter->setRemoveOnStop(false);
        _observed = emitter;
    }
    // The client multiplies BOTH: `EFFECT_MST.scale/100` on the node and the field scale on the Bishamon
    // channels (BT-028). The converted `.efkefc` has neither baked in, so the two multiply here.
    emitter->setScale(static_cast<float>(p.scalePct) / 100.0f * _fieldScale);
    emitter->setPosition(p.pos);
    _canvas->addChild(emitter, 1);
    logSpawn(p, "effekseer", p.efkPath.c_str());
    return true;
}

bool BattleEffects::emitBmb(const Pending& p)
{
    if (_canvas == nullptr || _designW <= 0.0f || _designH <= 0.0f)
        return false;
    if (_bmbRuntime == nullptr)
    {
        // `prepare()` normally builds this at battle build time; reaching here means it was not called or
        // the load failed and the caller deliberately kept the flag -- say so rather than silently skip.
        printf("BATTLEFX: bishamon runtime is not ready -- cannot play %s\n", p.bmbPath.c_str());
        return false;
    }
    // The adapter ignores the node transform (its guest pass draws with its own camera), so the position
    // must be the DESIGN-space point: the canvas-local spawn plus the canvas's own origin.
    const ax::Vec2 world = _canvas->convertToWorldSpace(p.pos);
    // ONE instance: `addAnimation` APPENDS a slot and the guest draws every live one, so a second press stacks a
    // copy and additive blending compounds into seams. The client's list removes a finished entry; a trigger shows ONE.
    if (std::getenv("PROBE_DEVFX") != nullptr || p.origin.rfind("dev trigger", 0) == 0)
        _bmbRuntime->clearAnimations();
    if (_bmbRuntime->addAnimation(p.bmbPath, world.x, world.y) < 0)
        return false;
    if (p.scalePct != 100)
        printf(
            "BATTLEFX: NOTE effect %lld carries EFFECT_MST.scale=%d%% -- the Bishamon adapter does not "
            "apply the row percent yet (its field scale only)\n",
            p.effectId, p.scalePct);
    logSpawn(p, "bishamon", p.bmbPath.c_str());
    return true;
}

void BattleEffects::logSpawn(const Pending& p, const char* runtime, const char* path) const
{
    printf("BATTLEFX: SPAWN effect %lld (%s) at (%.1f,%.1f) z=1 [%s] from %s (tick %lld)\n", p.effectId, path, p.pos.x,
           p.pos.y, runtime, p.origin.c_str(), _ticks);
    fflush(stdout);
}
