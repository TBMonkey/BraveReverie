// BattleEffects -- the battle screen's skill-effect layer: an action resolves its effect through the client's three
// data layers (`F_LIMITBURST_MST` `5A8SmwyC` 0x1ba8560 -> 0x1ba8b1c -> `F_EFFECT_GROUP_MST` 0x19f3944, +0x19f471c,
// anchor 0x19f464c..0x19f46ec -> `F_EFFECT_MST`, `HostData::effectRow`), schedules it on the action's 60 fps clock and
// spawns at the record's placement (0x1bed9c8/0x1c24874; z 2000+counter 0x1ba8af4..0x1ba8b04). OURS: the clock is the
// CGS's start, not `procSkill` state 5. `.bmb` default (BmbEffectEmitter, `ml::bm/ml::bmfw`); `PROBE_FX_IMPL=effekseer`
// -> `.efkefc` (efk::EffectEmitter), BT-028 field scale on `EFFECT_MST.scale/100`. ONE emitter: the scene is a
// BishamonData list, a second is outside the C ABI. LB 100000102 `0:8000000:1:1:0` -> "rein2_limit": lb_0001_01_lain2
// @2, lb_0001_02_lain2 @57. Not here: the field, the units, the end gates, the damage (the scene's).

#pragma once

#include <string>
#include <vector>

#include "MainScene.h"  // the project umbrella (the ax + Effekseer types on both lines), as HostData.h does

class BmbEffectEmitter;
struct SkillEffectRow;  // HostData.h -- the record `scheduleSkill` walks (defined where the tables are read)

class BattleEffects
{
public:
    BattleEffects();
    ~BattleEffects();

    /** The node every emitter is parented to (the battle canvas). Units live there at z 0. */
    void setCanvas(ax::Node* canvas)
    {
        _canvas = canvas;
        // The shake offsets this node RELATIVE to its authored position (`main_canvas`), so remember it.
        if (_canvas != nullptr)
            _canvasBase = _canvas->getPosition();
    }
    /** The design space the field scale is derived from (`1136 / min(w, h)`, rule BT-028). */
    void setDesignSize(float w, float h);

    /**
     * Load the chosen runtime up front (the Bishamon guest maps libgame and runs its ctors, ~0.3 s) so the
     * first LB does not hitch. A failure falls back to Effekseer and says so.
     */
    void prepare();

    // The field rects for placement code 2: `playBattleEffect`'s switch 0x1ba88d0 copies a rect made at
    // 0x1ba86e0-0x1ba8744 -- `getType()` picks `getPlayerFieldRect` 0x1b0b298 / `getEnemyFieldRect` 0x1b0b370,
    // each HALF of `getFieldRect` 0x1b0b28c, built by `initializeChild` 0x1af20e4-0x1af2154 (layout y-down).
    void setFieldRects(const ax::Rect& full, const ax::Rect& enemySide, const ax::Rect& allySide);

    /** Which side of the field a placement-2 record's target belongs to (the client's `getType()` check). */
    enum class TargetSide
    {
        Enemy,
        Ally,
    };

    /** A bare `F_EFFECT_GROUP_MST` row on one rect -- `GameUtils::playEffectWithGroupID` for a caller that is not an
     *  action (the guard's own group). No damage schedule; the group's own sounds still ride the clock. */
    int playGroupOnRect(long long groupId, const ax::Rect& rect, const char* originTag);

    /** A single converted effect by stem, centred on `rect` -- the boss-dead screen flash
     *  (`BattleScene::initBossDeadBgEffect` 0x1e3fed8: `addAnime("battle_boss_dead_bg.bmb", fieldRect.w/2,
     *  fieldRect.h/2, 5, 0xff, false, true)`). 1 = queued, 0 = the `.efkefc` is not in the pack. */
    int playStemOnRect(const std::string& stem, const ax::Rect& rect, const char* originTag);
    /** The same, centred on the stored full field rect. */
    int playStemOnField(const std::string& stem, const char* originTag);
    /** True once the boss-dead flash has ENDED -- the effect's own end, which is what the client's state 0x30
     *  waits on (`BishamonData::getEndFlg()` 0x1e3e4d4), not a duration the host chose. Also true when the
     *  flash never started (no asset, no emitter), so a caller can never stall on it. Reaps the emitter. */
    bool bossDeadEffectEnded();

    // The LB's whole effect chain, read from `F_LIMITBURST_MST` at call time (no caching) and handed to
    // `scheduleSkill`; `casterRect`/`targetRect` are the two units' display rects, the placement code
    // picking each anchor. Returns SCHEDULED (a miss is logged, never substituted; damage counted apart).
    int playLimitBurst(long long lbId,
                       int lbLevel,
                       const ax::Rect& casterRect,
                       const ax::Rect& targetRect,
                       long long total                  = -1,
                       int casterSlot                   = 1,
                       const std::vector<int>& elements = {});

    // The same schedule for a picked MAGIC (`F_MAGIC_MST`) or SPECIAL ability (`F_ABILITY_MST`) record: the
    // walk, the placement codes, the sounds, the shake and the clock are the LB's; only the source table and
    // the log's origin tag differ (`HostData` carries the wrappers). Returns SCHEDULED, each miss logged.
    int playMagic(long long magicId,
                  const ax::Rect& casterRect,
                  const ax::Rect& targetRect,
                  long long total                  = -1,
                  int targetSlot                   = 1,
                  int casterSlot                   = 1,
                  const std::vector<int>& elements = {});
    int playAbility(long long abilityId,
                    const ax::Rect& casterRect,
                    const ax::Rect& targetRect,
                    long long total                  = -1,
                    int targetSlot                   = 1,
                    int casterSlot                   = 1,
                    const std::vector<int>& elements = {});
    // The basic ATTACK, whose record is the attacker's own `F_UNIT_MST` row (`BattleUnit::procAttack`
    // 0x1bc3cdc -> slot 0xf18 -> `UnitMst+0x158`; `HostData::unitEffectRow` carries the trace). Rain's is
    // `13:1000320:1&34:1000320:1` -- two slash1(red) on the target at frames 13/34.
    int playAttack(long long unitId,
                   const ax::Rect& casterRect,
                   const ax::Rect& targetRect,
                   long long total                  = -1,
                   int targetSlot                   = 1,
                   int casterSlot                   = 1,
                   const std::vector<int>& elements = {});

    // An enemy's action. `F_MONSTER_SKILL_MST`'s row has the same columns the player's skill tables do, so an
    // effect row built from the fixture (`parseSkillEffectRecord`) plays through exactly this driver: the side
    // is the ALLY one (the party is what the monster hits) and `targetSlot` is the party unit the AI chose.
    int playMonsterSkill(const SkillEffectRow& skill,
                         const std::string& originTag,
                         const ax::Rect& casterRect,
                         const ax::Rect& targetRect,
                         int targetSlot,
                         long long total,
                         bool casterIsEnemy,
                         int casterSlot,
                         int absorbPercent,
                         const std::vector<int>& elements = {});

    // One scheduled DAMAGE DIVISION fired: the client's `DamageData` wait count reached zero and `decHp` ran
    // (STAGED S-9). The schedule and the split come from the record (`a9DvZ70c`); the VALUE is the caller's
    // fixture until the damage calculator exists. `pos`/`type` are `DamageDivData`'s, consumers still unread.
    std::function<void(bool targetIsEnemy,
                       int targetSlot,
                       int ordinal,
                       int percent,
                       int pos,
                       int type,
                       long long total,
                       bool casterIsEnemy,
                       int casterSlot,
                       int absorbPercent,
                       const std::vector<int>& elements)>
        onHit;

    /** Advance the schedule and both runtimes. Call once per frame from the scene's fixed-delta update. */
    void tick(float dtSeconds);

    /** Which arm a dev trigger plays: the client's own `.bmb` runtime, or the converted `.efkefc`. */
    enum class DevArm
    {
        Bmb,
        Efk,
    };

    /**
     * Load BOTH arms up front (the A/B viewer fires either at any time, so `prepare()`'s one-arm early-out
     * is not enough). Idempotent; a failure is reported and leaves that arm unusable, never fatal.
     */
    void prepareDev();

    /**
     * Fire ONE effect on one arm, at `pos`, with no schedule and no damage -- the dev trigger's whole call.
     * The caller's paths are used as given (the subject pair is the panel's), so the two buttons cannot
     * silently swap arms. Returns false when that arm has no runtime, no file or no canvas.
     */
    bool playDevSubject(DevArm arm,
                        const std::string& efkPath,
                        const std::string& bmbPath,
                        const ax::Vec2& pos,
                        int scalePct);

    // The battle-end gates' inputs: analogues of the counters `isBattleEnd` 0x1b0ac7c reads -- `pendingEffectCount()`
    // = `BishamonDataList::getCount(true)` 0x1b0ac90-0x1b0aca0 (a playing effect holds it open), `pendingHitCount()`
    // = `DamageList::getCount()` 0x1b0ace0/0x1b0ad84, i.e. `_hitPending`; the item counter has no counterpart.
    int pendingEffectCount() const { return static_cast<int>(_pending.size()); }
    int pendingHitCount() const { return static_cast<int>(_hitPending.size()); }
    // The pin: how many scheduled hits still land on one unit, the client's `checkDead` gate on the unit's
    // state (0xb/2) observed -- it returns to 2 only when the pipeline hitting it is done, so while hits are
    // still scheduled the corpse is pinned (a new action pins it again); the host runs the `+0xf70` countdown.
    int pendingHitsFor(bool enemy, int slot) const
    {
        int n = 0;
        for (const PendingHit& h : _hitPending)
            if (h.targetIsEnemy == enemy && h.targetSlot == slot)
                ++n;
        return n;
    }

    // The render-pass hooks its `EffectManager` needs: `begin` runs Effekseer's `Compute()` once per frame and
    // is what makes `GetShown(handle)` true -- a manager that never receives a pass simulates and NEVER DRAWS.
    // The scene calls these around its children's visit, as it does for its own managers.
    void beginPass(AxRenderArg state, float globalZOrder);
    void endPass(AxRenderArg state, float globalZOrder);

    // The `@` phase this call schedules: the client queues ONE ACTION per phase (`readySkill` 0x1bc7414 fills
    // `+0x618` with one `BattleCommandSkill` per phase), so each fires its OWN segments and damage divisions
    // when it starts. Set it before a play* wrapper; `-1` = every phase (a single-phase row behaves the same).
    void setActivePhase(int phase) { _activePhase = phase; }

private:
    int _activePhase  = -1;     // see setActivePhase
    bool _devPrepared = false;  // prepareDev() ran: the Bishamon arm exists even when `_useBishamon` is off

    struct Pending
    {
        int framesLeft     = 0;  // 60 fps frames until the effect spawns
        long long effectId = 0;
        ax::Vec2 pos;
        std::string efkPath;  // converted asset; "" when absent
        std::string bmbPath;  // source `.bmb`; "" when absent
        int scalePct = 100;
        std::string origin;       // "LB 100000102 -> group 8000000 segment 1" for the spawn log
        bool observeEnd = false;  // keep the emitter past its own end so `bossDeadEffectEnded` can see it
    };

    /**
     * The group row's shake, waiting on the same 60 fps clock. When it fires, the amplitudes are drawn and
     * the motion runs as legs (see `ActiveShake`).
     */
    struct PendingShake
    {
        int framesLeft = 0;
        int mode       = 0;  // 1 = create/shakeLayer (modelled); 2 = createEasing/shakeLayer2 (NOT yet)
        int rangeX = 0, rangeY = 0, count = 0;
        float time  = 0.0f;  // the record's f5/60 -- each leg lasts time/2, 5 legs per repetition
        float time2 = 0.0f;
        std::string origin;
    };

    /**
     * The running shake, mirroring `GameUtils::shakeLayer` 0x19f9768: per repetition `MoveBy(time/2, dx,0)`,
     * `MoveBy(time/2, -dx,0)`, then the same on y, then a `time/2` hold; the amplitudes are drawn once per
     * shake (`getRandom(range/2, range)` on each axis, random sign).
     */
    struct ActiveShake
    {
        bool active = false;
        int rangeX = 0, rangeY = 0, count = 0;
        float legSeconds = 0.0f;  // = time/2
        float elapsed    = 0.0f;
        int leg          = 0;  // 0..5*count-1; leg%5: 0 +x · 1 -x · 2 +y · 3 -y · 4 hold
        float dx = 0.0f, dy = 0.0f;
    };

    /**
     * A damage division waiting on the 60 fps clock (`DamageData::setWaitCount(division.frame)` in the
     * client). `decHp` is what fires at zero; the host's `onHit` stands in for it (STAGED S-9).
     */
    struct PendingHit
    {
        int framesLeft = 0;
        int ordinal    = 0;  // 1-based division index within the action
        int percent    = 0;  // the record's share of the total damage
        int pos        = 0;  // `DamageDivData::setPos` -- consumer unread
        int type       = 0;  // `DamageDivData::setType` -- consumer unread
        std::string origin;
        // WHERE the hit lands: until this, every scheduled hit was the enemy's by assumption (the callback
        // hardcoded `enemySlot(1)`); an enemy's action lands on the party, so the target travels with the hit
        // rather than being assumed at the callback.
        bool targetIsEnemy = true;
        int targetSlot     = 1;
        // ... and WHO cast it. Without this the callback cannot tell "the enemy hits the party" (damage,
        // correct) from "the player's record targets the ally side" (a HEAL -- Cure and the 10010/10020 family --
        // which must NOT be applied as damage; the host's RECOVER path is still open).
        bool casterIsEnemy = false;
        // The caster's own slot (so the callback can heal it) and the row's absorb percent (0 = not a drain).
        // Both travel with the hit for the same reason the total does: two actions can interleave.
        int casterSlot    = 0;
        int absorbPercent = 0;
        // The value travels with the hit: reading one `MainScene::_actionDamage` at FIRE time let two same-side
        // actions in one frame overwrite each other (mixed group 101001000+102001000, both at frame 42) and a
        // later monster hit read the player's total. `-1` = none: the fixture fallback stays, and a ZERO counts.
        long long total = -1;
        // The ACTION's element NUMBERS (`getActElemsCsv`'s result, as the damage calc used it). `DamageData`'s own
        // record carries this list and `isElement(i+1)` tests it, which is what the proc-42 absorb gate reads.
        std::vector<int> elements;
    };

    /**
     * One group-row SOUND waiting on the same 60 fps clock (`playSEWithGroupID` 0x19f4e7c adds the caller's
     * frame to the parsed one: `add w2, w27, w20` @0x19f5000). `kind` 1 selects the Common bank pair; the
     * cue id is joined to a staged name at play time (a miss says "not sourced", never substitutes).
     */
    struct PendingSound
    {
        int framesLeft = 0;
        int cue        = 0;
        int kind       = 0;
        std::string origin;
    };

    void emit(const Pending& p);
    /** The one schedule every skill table shares (AX-110): effects + group sounds + shake, on 60 fps. */
    int scheduleSkill(const SkillEffectRow& skill,
                      const std::string& originTag,
                      const ax::Rect& casterRect,
                      const ax::Rect& targetRect,
                      TargetSide side,
                      int targetSlot     = 1,      // whose slot the hits land on: 1 = the enemy (the player's commands)
                      long long total    = -1,     // the action's computed value, captured per hit (-1 = none)
                      bool casterIsEnemy = false,  // the enemy's own commands pass true (see PendingHit)
                      int casterSlot     = 0,      // the drain's caster (0 = none)
                      int absorbPercent  = 0,      // > 0 = a drain: heal the caster by this % of the damage
                      const std::vector<int>& elements = {});  // the action's element NUMBERS (absorb gate)

    ax::Rect _fieldFull;   // the layout-derived field rect (canvas-local, y-up)
    ax::Rect _fieldEnemy;  // its enemy-side half (the client's getEnemyFieldRect for our left-side enemy)
    ax::Rect _fieldAlly;   // its ally-side half
    bool _hasFieldRects = false;
    bool emitEfk(const Pending& p);
    bool emitBmb(const Pending& p);
    /** One spawn log line, so a run records what fired, where, and from which record. */
    void logSpawn(const Pending& p, const char* runtime, const char* path) const;
    /** Start a scheduled shake: draw the amplitudes and set the canvas up for the leg machine. */
    void startShake(const PendingShake& s);
    /** Advance the running shake; restores the canvas position when it ends. */
    void tickShake(float dtSeconds);
    ax::Node* _canvas = nullptr;
    ax::Vec2 _canvasBase;  // the battle canvas's own position, saved when the canvas is attached
    float _designW    = 0.0f;
    float _designH    = 0.0f;
    float _fieldScale = 1.0f;   // BT-028
    float _frameAcc   = 0.0f;   // the 60 fps schedule's fractional carry
    long long _ticks  = 0;      // tick calls, for the run log (the schedule's own clock)
    bool _useBishamon = false;  // PROBE_FX_IMPL=bishamon
    std::vector<Pending> _pending;
    std::vector<PendingShake> _shakePending;
    std::vector<PendingHit> _hitPending;
    std::vector<PendingSound> _soundPending;
    ActiveShake _shake;
    efk::EffectManager* _manager  = nullptr;
    efk::EffectEmitter* _observed = nullptr;  // the one effect whose end is waited on (the boss-dead flash)
    std::vector<std::string> _fxPaths;        // the effect dirs already registered as asset search paths
    BmbEffectEmitter* _bmbRuntime = nullptr;  // ONE guest runtime; every effect is a slot on it
    bool _loggerSet               = false;
};
