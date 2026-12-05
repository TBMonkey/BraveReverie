// BattleActors -- the battle's FIELD UNIT actors, and the bridge from the tile input to a unit's own animation.
// The client's equivalent is `BattleCharacter`/`MonsterUnit` over an `EdgeAnime`; `EdgeAnimePlayer` already owns
// the CGS registry and the after-modes, so this layer only issues the client's switches and holds the reference.
// Why its own module: the per-slot animation/movement state machine, apart from `BattleTouch` (input) and
// `BattleEffects` (effect timing). Client rules and evidence: `battle_ui.md` §The MOVE phases (6/7/8, the cover
// slide, the CGS sets); `mechanics_research/turn_order_re.md` §7-9 for the turn side.
// Staged, and named at each site: the action TRIGGER (S-8), the cover TARGET (`PROBE_COVER_TARGET`), the target
// RECT, and the erase/fade model. The animation CHOICE stays the client's.

#pragma once

#include <algorithm>
#include <functional>
#include <string>
#include <vector>

#include "axmol/axmol.h"  // ax::Vec2 -- the actors' move state (home/destination, `battle_ui.md` §The MOVE phases)

class EdgeAnimePlayer;

class BattleActors
{
public:
    /** Register a field unit (slot 1-based; `unitId` reads `F_UNIT_MST`, 0 skips). `addTarget` registers an ENEMY:
     *  the dash's destination reference (slot <= 0), on the LEFT (`isDispFieldLeft()`), `moveType`/offset from the
     *  parts row's `rtw4F6hn`/`LBye01Wi` -- the client's `(type & ~4) == 0` and `existCgs(2)` gates. */
    void addActor(int slot, EdgeAnimePlayer* anime, const std::string& name, int unitId = 0);
    void addTarget(int index,
                   EdgeAnimePlayer* anime,
                   const std::string& name,
                   int moveType,
                   int moveSpeed,
                   const std::string& moveOffsetCsv);
    std::size_t count() const { return _actors.size(); }
    /** Drop every enemy destination reference -- the wave boundary replaces the party (`removeEnemyParty`). */
    void removeTargets()
    {
        _actors.erase(std::remove_if(_actors.begin(), _actors.end(), [](const Actor& a) { return a.isTarget; }),
                      _actors.end());
        // The wave boundary replaces the party: a pending boss-dead machine must not survive it (it would
        // wedge `bossDeadActive()` with no actor to find).
        _bossDeadState  = 0;
        _bossDeadTimer  = 0;
        _bossDeadEffect = 0.0f;
        _bossDeadFade   = 0.0f;
        _bossDeadSlot   = 0;
    }

    /** Issue a slot's reserved command. Staged TRIGGER (S-8): the client runs it at turn execution, the host on the
     *  tile input. Dash/action/return are `battle_ui.md` §The MOVE phases; the pose is chosen at execution by
     *  `changeActionAnime` 0x1bba914 (context unverified), so the host picks by RESERVED COMMAND and says so. */
    void issue(int slot, int reserveCmd, bool autoBattle = false);
    /** `PlayerParty::changeWinAnime` 0x1ae82fc -> `BattleUnit::initWinAnime` 0x1bc5174: every party unit plays
     *  CGS 9 (`win_before`) and is moved to CGS 10 (`win`) when ITS OWN 9 ends -- no stagger, in place. Dead units
     *  are skipped (state 0xe); alive ones get state 0x11, which stops the action machine (`stage`). */
    void playWinAnime();
    /** The 120-frame clear floor: report what each party unit is playing (the client then transitions to the
     *  result while CGS 10 loops; the host has no result scene yet). */
    void onClearFloor();

    /** A tap executes the command the unit already holds (Attack by default); what waits is the TURN'S END, gated by
     *  `BattleParty::isFinishedCommandInput` 0x1aeb5c0. `issueEnemy` is the same path for an enemy: the destination is
     *  the PLAYER it attacks and `skillId` is what the AI resolved (0 = none); the guard cover-slide is player-only. */
    bool issueEnemy(int enemyIndex,
                    int reserveCmd,
                    int targetPlayerSlot,
                    long long skillId,
                    bool battleStartActive = false);  // false = no actor; the caller must not wait

    /** The PLAYER-side death: `checkDying` 0x1bbae60 -> CGS 6 `dying` then 7 `dead` (`changeDeadAnime` 0x1b8f59c); a
     *  unit owning neither keeps its last sheet. `enemy=true` is refused -- the enemy path is `noteEnemyDead`, which
     *  enforces the `+0xf70` schedule, so the fade never starts on the killing hit. `true` when something played. */
    bool playDeath(int index, bool enemy, int deadEffect = 0);
    /** The enemy's HP hit 0, but the fade waits: `checkDead` 0x1bb4d64 runs every frame and returns while
     *  `+0xf70` (10 frames, reset by every death hit) has not run out; then `changeEraseState` 0x1bbf3c8 ->
     *  `BattleUnit::initErase` 0x1bc4f90 (a boss calls `requestBossDead` and returns instead). */
    void noteEnemyDead(int index, int deadEffect);
    /** The host's sound sink: the client plays SE 0x2f/0x30 on the enemy fade and SE 103 on the boss-dead
     *  flash. Unset = printed only. */
    void setSoundHook(std::function<void(const char* cue, const char* chain)> fn) { _sound = std::move(fn); }
    /** The boss-dead screen flash (`BattleScene::initBossDeadBgEffect`). Unset = printed only. */
    void setEffectHook(std::function<void(const std::string& stem, const char* tag)> fn) { _effect = std::move(fn); }
    /** True once that flash has ENDED (the effect's own end, the client's `getEndFlg()`). Unset = the caller
     *  falls back to the asset's own 120-frame life. */
    void setEffectEndedHook(std::function<bool()> fn) { _effectEnded = std::move(fn); }
    /** True while the boss-dead machine (0x2e..0x32) is running, OR a boss is dead but its `requestBossDead`
     *  has not fired yet -- the battle end must wait for both. */
    bool bossDeadActive() const
    {
        if (_bossDeadState != 0)
            return true;
        for (const Actor& a : _actors)
            if (a.isTarget && a.dying && a.deadEffect == 2 && !a.fadeStarted)
                return true;
        return false;
    }
    /** The scene phase the client keeps at `scene+0x5e4`: the boss-dead machine's own state (46..50, i.e. 0x2e..0x32)
     *  while it runs, else 0 (`battlePhase()` maps that to `loopBattle`'s 8). */
    int bossDeadState() const { return _bossDeadState; }
    /** Fired when an issued action's CGS starts (phase 7) for the effect layer: the record's placement code picks the
     *  CASTER's or the TARGET's rect (Rain's LB anchors to the enemy). Every side is carried: the player's path
     *  defaults to enemy slot 1, the enemy's takes the slot its AI chose. See `battle_ui.md` §The MOVE phases. */
    std::function<void(bool casterIsEnemy,
                       int casterSlot,
                       long long skillId,
                       int reserveCmd,
                       int cgsId,
                       int phase,
                       bool targetIsEnemy,
                       int targetSlot,
                       const ax::Rect& casterRect,
                       const ax::Rect& targetRect)>
        onActionStart;

    /** Staged trigger: play the pose `changeReadyAnime` gives this reserved command (the ability's charging animation).
     *  `reserveCmd` is the client's own value (2 magic, 3 special, 6 limit, 4 beast, 5 item), set by the reserve calls;
     *  `BattleAbilityMenu` maps a menu row to it (limit burst -> 6, magic -> 2, special -> 3). */
    void playReady(int slot, int reserveCmd);

    /** The target's hit reaction -- `setVibe(8.0f, 8.0f)` 0x1bd1b0c, called once per damage division (0x1bd167c): four
     *  `MoveBy` legs with a per-axis random sign, then home. It moves the sprite only; the host's node IS the sprite.
     *  The draws use a fixed seed so captures stay reproducible. `index` is the target's registration index. */
    bool vibeTarget(int index, bool enemy = true);

    /** The target's display rect in canvas space -- the damage number's anchor. False when the index is not registered
     *  (`out` untouched), so the caller skips the number instead of drawing at an empty rect's origin. */
    bool targetRect(int index, bool enemy, ax::Rect& out) const;

    /** Clock: call once per frame; a finished one-shot returns the unit to its idle CGS. `hitsPending`
     *  (`BattleEffects::pendingHitCount() > 0`, the client's `DamageList::getCount()`) is the evidence an action is
     *  still landing, which with `+0xf70` decides the erase -- see `noteEnemyDead`. */
    void tick(float dt, bool hitsPending = false);
    /** A guard's effect: group 9000170 on its own rect (`initAction` case 1, 0x1bbbbc8). */
    std::function<void(int slot, bool isEnemy, const ax::Rect& rect)> onGuardEffect;
    /** `(enemySide, slot) -> hits still scheduled for that unit` -- the operator's "the enemy is pinned while hits
     *  occur, then it fades". Unset = no pin (a build without the effect layer). */
    using PendingForFn = std::function<int(bool enemy, int slot)>;
    void setPendingHitsFor(PendingForFn fn);

    /** The client's `checkPosition` 0x1bab314 -- a SAFETY NET, not the return mechanism (that is state 8's `initBack`
     *  0x1bbc1b4): a unit AWAY from home at turn init with nothing owning it is returned unless a skill-jump is
     *  running, it is hidden (`+0xf38`), or a suspend term applies; the terms not consulted are printed. */
    void turnInit(int side);

    /** The client's `checkTurn` 0x1b0a7d8 refuses to end a turn while damage/VFX are pending; the host's analogue is
     *  the phase machine -- a side is settled when every actor is at stage 0, counting the pre-move WAIT (5), the dash
     *  (1), action (2), return (3) and the cover posture (4). */
    bool actionsSettled(int side) const;

    /** Play any CGS the unit owns by id, registering it on first use (`BattleCharacter::initAnime`'s set,
     *  `unit_<token>_cgs_<id>.csv`); the action token comes from `BattleUtils::getAnimeActionName` 0x1b44620. */
    bool playCgs(int slot, int cgsId);

    /** The issued action's phase count (the skill row's `phaseCount`), so `tick` replays the action CGS once per
     *  phase. Called from the action-start callback, which is where the row is resolved. */
    void setActionPhases(bool casterIsEnemy, int casterSlot, int phases);
    /** Showcase (viewer, not a client behaviour): play the unit's CGS in the client's registration order (`initAnime`),
     *  each for `seconds`, skipping the sheets the unit does not own -- so every animation gets an example without
     *  waiting for the battle-flow engine to trigger it. */
    void startCycle(int slot, float seconds);

    /** The same, addressed by 1-based enemy slot -- what the death hooks have. Empty rect = no actor. */
    /** The death sequence has run its course (`deathWait` `+0xf70` expired). The client's chest is built in state
     *  0xd (`initDead` 0x1bbca20, from `0x1b8f40c`), never at the killing hit. */
    bool deathSettled(int slot) const;

    /** True once `exitErase` has run -- the fade's completion CallFunc, which is what enters state 0xd and
     *  builds the chest. The same flag for the normal and the boss-dead paths. */
    bool eraseFinished(int slot) const;

    ax::Rect effectRectForSlot(int slot) const;

private:
    struct Actor
    {
        int slot               = 0;
        EdgeAnimePlayer* anime = nullptr;
        std::string name;
        // The move state (`battle_ui.md` §The MOVE phases). `home` is one field used by two recovered mechanisms whose
        // client pairs are DIFFERENT: the move code reads `+0x31c/+0x320`, `setVibe`'s return target reads
        // `+0x324/+0x328` (0x1bd1bc0). They agree for our fixture units; a divergence is unmeasured (host conflates).
        ax::Vec2 home{0.0f, 0.0f};          // the registration (feet) position
        int moveType = 1;                   // `F_UNIT_MST` `rtw4F6hn` (+0x122) -- picks the primitive
        ax::Vec2 moveOffset{0.0f, 0.0f};    // `F_UNIT_MST` `LBye01Wi` first pair (+0x190)
        ax::Vec2 moveOffsetLb{0.0f, 0.0f};  // its second pair (+0x198; the client swaps in at argument 6)
        ax::Vec2 moveDest{0.0f, 0.0f};      // where the current move intended to land (the arrival check)
        bool isTarget = false;              // an enemy actor: a dash destination reference, never issued to
        bool leftSide = false;              // the client's `isDispFieldLeft()` (the enemy stands on the left)
        int stage     = 0;                  // 0 none · 1 dash · 2 the action · 3 the return · 4 cover posture
                                            // · 5 the pre-move WAIT (the client's state 3, `getActionWait`)
        int queuedCmd    = 0;               // the reserve command held while stage 5 counts down
        bool queuedEnemy = false;           // stage 5 belongs to `issueEnemy` (the `issueCommon` entry)
        float waitLeft   = -1.0f;           // stage 5's seconds left -- (frames + 1) / 60 (client: `+0x5d8`)
        // The client queues ONE ACTION per `@` phase, so this actor replays its action CGS once per phase and the
        // effects layer schedules each phase's own rows (see BattleEffects::setActivePhase).
        int actionPhases = 1;  // the skill row's `phaseCount` (1 = the single-phase case)
        int phasesPlayed = 0;  // how many have played -- the phase the NEXT replay plays
        // Who this action is aimed at, and with what -- the player's path defaults to the enemy side's slot 1
        // (`firstTarget()`'s behaviour), the enemy's takes the party slot the AI chose.
        bool targetIsEnemy = true;
        int targetSlot     = 1;
        long long skillId  = 0;     // the AI's resolved skill (0 for every player command)
        int pendingCgs     = 0;     // the CGS phase 7 plays on arrival (0 = the cover posture)
        int issuedCmd      = 0;     // the reserve command `issue()` was called with (the effect hook)
        std::string pendingAction;  // its action token, for `ensureAction`
        // The unit is DYING/DEAD: `checkDying` 0x1bbae60 / `changeDeadAnime` 0x1b8f59c put it on CGS 6 `dying` then 7
        // `dead`; nothing else may touch its animation after that -- no dash/action/return phases, no bounce to idle.
        bool dying         = false;
        int deathCgsLogged = 0;  // the active id last reported, so the 6 -> 7 hand-over prints once
        // The erase schedule: `+0xf70` and the fade's one-shot flag. See `noteEnemyDead`.
        int deadEffect   = 0;   // the group member's `3t7pZM5V`, latched at the killing hit
        int deathWait    = -1;  // `+0xf70` -- 10 on the death hit, -1 while counting, < 0 = expired
        bool fadeStarted = false;
        // `exitErase` 0x1bc5088 has run: the fade's own CallFunc (the client's `$_0`/`$_1` lambdas at
        // 0x1b6dff8 / 0x1b6e08c) tail-calls slot 0x7f0, which is what reaches `changeState(0xd)`. The box is
        // built THERE, i.e. after the death animation, never when it starts.
        bool eraseFinished     = false;
        bool bossDeadRequested = false;  // `deadEffect == 2`: `checkDead` called `requestBossDead` and returned
    };

    /** The enemy half of `playDeath` (`MonsterUnit::deadFadeOut` 0x1b6a6b0) -- the fade variants above. */
    bool playEnemyFade(Actor& a, int deadEffect);
    /** `deadFadeoutBoss` 0x1b6ad2c -- hide the body and run the concurrent shake/tint/fade. */
    bool playBossFade(Actor& a);
    void requestBossDead(int enemyIndex);
    void tickBossDead(float dt);
    void playSe(const char* cue, const char* chain);

    Actor* actor(int slot, bool enemy = false);
    Actor* firstTarget();
    /** Stop the showcase cycle if it owns `slot` -- an issue/pose on that slot races its CGS restarts. */
    void stopCycleIfOwned(int slot);
    // The move helpers (the header's staged/ours line says which parts are the client's).
    bool startMove(Actor& a, const ax::Vec2& dest, int pendingCgs, const std::string& pendingAction);
    void startReturn(Actor& a);
    ax::Vec2 attackDestination(const Actor& attacker, const Actor& target) const;
    ax::Vec2 coverDestination(const Actor& cover, const Actor& ally) const;
    // Register a CGS on first use (the file is read once per process by `EdgeAnimePlayer`'s caches) and log
    // the outcome. False = the sheet is not on disk, so the caller plays nothing and says so.
    bool ensureAction(Actor& a, const char* action, int cgsId, int afterMode);
    // The next CGS in the showcase order that this unit owns; false when the list is exhausted.
    bool advanceCycle();
    /** Fire `onActionStart` for an issued action's CGS (phase 7) -- the one place the callback is called.
     *  Supplies the caster's and the target's display rects; the record's placement code picks the one. */
    void fireActionStart(Actor& a, int cgsId);
    /** The switch + the dash + the callback -- ONE home for both sides' issue paths. */
    void issueCommon(Actor& a, int reserveCmd, long long skillId);
    /** The client's state-3 wait, then the issue body. `waitFrames` frames become `waitFrames + 1` ticks:
     *  `loopWait` decrements `+0x5d8` and proceeds when the result goes negative. 0 still costs its frame. */
    void beginIssue(Actor& a, int reserveCmd, int waitFrames, bool enemyPath);
    /** The dispatch half of `issue` (the guard's cover slide + `issueCommon`), run at EXECUTION time now. */
    void dispatchQueued(Actor& a, int reserveCmd);
    /** The host's `BattleUnit::getEffectDispRect(false)`: the unit's display box in canvas space. */
    ax::Rect effectRect(const Actor& a) const;

    std::vector<Actor> _actors;
    PendingForFn _pendingHitsFor;  // the pin's query (see setPendingHitsFor)
    // The boss-dead scene machine (`BattleScene::updateEvent` 0x2e..0x32): 0 idle · 0x2e the request · 0x2f the
    // bg flash · 0x30 its run · 0x31 the erase · 0x32 waiting for the fade.
    int _bossDeadState    = 0;
    int _bossDeadTimer    = 0;     // 0x5ec -- 60 frames
    float _bossDeadEffect = 0.0f;  // the bg effect's run (120 frames @ 60 fps)
    float _bossDeadFade   = 0.0f;  // the body fade (4.0 s) -- state 0x32 waits for it
    int _bossDeadSlot     = 0;
    std::function<void(const char* cue, const char* chain)> _sound;
    std::function<void(const std::string& stem, const char* tag)> _effect;
    std::function<bool()> _effectEnded;
    // The showcase cycle state (one unit at a time).
    bool _cycling    = false;
    int _cycleSlot   = 0;
    int _cycleIndex  = 0;  // index into the kBattleCgs order (see the .cpp)
    float _cycleHold = 2.5f;
    float _cycleAcc  = 0.0f;
};
