// The acceptance probe: it replaces the Axmol template's MainScene, and the effect is
// REFERENCED by absolute path from the Effekseer workspace -- never copied in (one canonical artifact).
// One source, two lines ("the probe source is shared; only the scaffold and the build tree differ"). They
// differ in exactly two places, both absorbed here: the umbrella header (`axmol/axmol.h` vs
// `cocos2d.h`; `EffekseerAxmol.h` vs `EffekseerForCocos2d-x.h`) and `Scene::visit`'s first parameter (3.x a
// `SceneRenderState`, 2.x a `Renderer*`). The namespace is `ax` on both -- 2.x aliases `cocos2d`, core/cocos2d.h:57
// -- as are `_director`, `setStatsDisplay` and `utils::captureScreen` (core/base/Director.h, core/base/Utils.h).
// Selection is by header probe, not a build flag: 2.x ships no `axmol/` root, so `axmol/axmol.h` needs 3.x.

#pragma once

#include <functional>
#include <memory>

#include <utility>
#include <string>
#include <vector>

#include "BattleEntry.h"

#if defined(__has_include)
#    if __has_include("axmol/axmol.h")
#        include "axmol/axmol.h"
#        include "axmol/audio/AudioEngine.h"  // not in the umbrella on either line
#        include "EffekseerAxmol.h"
#        define AX_PROBE_LINE 3
// The Effekseer runtime this line vendors caps the SKFE body version it will accept.
// 3.x = Effekseer 1.80.6, `SupportBinaryVersion = Version18` (1810).
#        define AX_PROBE_EFFECT_MAX_VERSION 1810
#        define AX_PROBE_LINE_STR           "3"
// Human-readable runtime identity, for the probe's diagnostics.
#        define AX_PROBE_EFFEKSEER "1.80.6"
using AxRenderArg = const ax::SceneRenderState&;
#    endif
#endif

#ifndef AX_PROBE_LINE
#    include "cocos2d.h"
#    include "audio/AudioEngine.h"  // not in the umbrella on either line
#    include "EffekseerForCocos2d-x.h"
#    define AX_PROBE_LINE 2
// 2.x = Effekseer 1.7, `SupportBinaryVersion = Version17` (1710). Feeding this runtime a newer file
// does NOT return null -- it SEGFAULTS inside the loader (measured), which is why the probe
// version-checks before calling `Effect::create` instead of trusting the null contract.
#    define AX_PROBE_EFFECT_MAX_VERSION 1710
#    define AX_PROBE_LINE_STR           "2"
#    define AX_PROBE_EFFEKSEER          "1.7"
using AxRenderArg = ax::Renderer*;
#endif

class UiScene;     // the shipped-screen probe (UiScene.h); MainScene holds it for headless activation
class UiSlotHost;  // the client's layer rack (UiSlotHost.h) -- the result page builds into it
class UiScreen;    // screen-runtime contract (UiScreenRouter.h)
class UiScreenRouter;
class UiInputSurface;
namespace gacha
{
struct GachaFlow;  // the wave-5 flow session (gacha/GachaFlow.h); unique_ptr needs only the declaration
}
namespace result
{
class Flow;  // the result sequence (battle_results/BattleResultFlow.h)
class Page;  // one result screen
}  // namespace result
class BattleTouch;         // the battle's own touch rule (BattleTouch.h)
struct BattleTouchResult;  // its outcome, applied in one place
class BattleFlickNavi;     // the long-press command overlay (BattleFlickNavi.h)
class BattleActionIcons;   // the per-unit cued-action icon (BattleActionIcons.h)
class BattleActors;        // the field-unit animation bridge (BattleActors.h): tile input -> unit CGS
class BattleEffects;       // the battle's skill-effect layer (the data-driven spawn + schedule)
class BattleItemMenu;      // the LEFT flick's item menu (BattleItemMenu.h)
class BattleAbilityMenu;   // the RIGHT flick's ability menu (BattleAbilityMenu.h)
#include "BattleLoot.h"    // battleloot::Drop -- the recorded drop results

class BattleState;       // the battle's own state -- both parties, built once (BattleState.h)
struct BattleUnitState;  // one party member's live state (BattleState.h)
struct BattleInputs;     // the handover record the battle is built from (BattleInputs.h)
class BattleWave;        // the mission's phase chain (BattleWave.h)
class BattleScript;      // the phase's battle script (BattleScript.h)
class EdgeAnimePlayer;   // the effect/anime player the enemy sprites are (EdgeAnimePlayer.h)
class BmbEffectEmitter;  // the client's own Bishamon runtime (tools/bmbhost)
class DevFxPanel;        // the A/B viewer's two buttons (DevFxPanel.h; dev only, D-11)
class FxAbViewer;        // the effect A/B split view (FxAbViewer.h; dev only, D-12)

class MainScene : public ax::Scene
{
public:
    // The probe harness drives its own page sequence; its end is the SAME exit the live path runs (`exitResult`),
    // so `live_run.sh resultpage` finishes where the game does instead of parking on the results screen.
    void endResultSequence() { _pendingVortexExit = true; }

    // `axmol new -m 2d` adds this override; our screens are built and measured in the 640x1136 design space,
    // which is ORTHOGRAPHIC -- not decoration.
    ax::CameraMode getDefaultCameraMode() const override { return ax::CameraMode::Ortho; }

    bool init() override;
    // Out-of-line, like the destructor: `_battleActors` is a `unique_ptr` to a type forward-declared here, so an
    // implicit member would need the complete type in every TU (`AppDelegate.cpp` includes this header but not
    // `BattleActors.h`); the pimpl shape -- both declared here, both defined where the type is complete.
    MainScene();
    ~MainScene() override;
    void update(float delta) override;
    void visit(AxRenderArg renderState, const ax::Mat4& parentTransform, uint32_t parentFlags) override;

    // Build home through the screen router and install the hot-compare reload: one entry point for the three
    // sites (the reload must repoint `_ui`). The FOOTER HOME tab rebuilds so the entry animation replays -- OURS,
    // the client has no such behaviour -- and it is NOT in `makeHomeUi()`, whose rebuild would leave `_ui` dangling.
    UiScene* buildHomeScreen();

    // ---- the authored title's own actions (D-6) ----
    // On MainScene, not TitleFormat, because they need the SE bank (a static in MainScene.cpp) and the scene: the
    // caller is the FREE `makeTitleUi()`, and `_ui` must be set so PROBE_TOUCH / PROBE_UI_ACT can drive the screen.
    void titleInstall(UiScene* ui);
    /** One title row was activated. `title` is the UiScene the authored format built. */
    void titleActivateRow(UiScene* title, const std::string& row);
    // The user's spec for the tap: "it fades to black and then fades into main screen" -- a sheet fades in, the title
    // is torn down and home built behind it, then out. OURS, not recovered: no `TransitionFade` call in the client's
    // title path, and `playBuiltInSe(2)`'s cue id is unassigned in the audio note, so only the press SE plays.
    void titleFadeToHome(UiScene* title);
    // The vortex route (home tile tag 13): the client enters GateEntryScene (604) -> GateScene (601). Home and
    // the vortex flow go through the screen router (default work-band slide).
    void leaveHomeToVortex(UiScene* home);
    void returnFromVortex();
    // The Units route (home footer_unit): the client enters UnitTopScene (200) Manage Party by the object route.
    void leaveHomeToUnitTop(UiScene* home);
    void returnHomeFromUnitTop();
    // The Gacha route (home footer_gacha): the client enters GachaEntryScene (706) -> GachaTopScene (700);
    // the offline entry request/download is a logged STAND-IN and the fixture feeds GachaTopScreen directly.
    void leaveHomeToGacha(UiScene* home);
    // Switches modes through the router's slot transition (Vortex <-> BattleScreen) rather than replacing
    // the whole scene; `vortex`/`nexus` returns to the selector, `battle` enters BattleScreen.
    void requestSceneMode(const char* mode);

private:
    enum class RouteScreen
    {
        Title,
        Home,
        Vortex,
        UnitTop,
        Gacha,
        GachaDetail,
        GachaEffect,
        GachaUnitGet
    };
    bool routeTo(RouteScreen kind, bool animate, bool showIntro = false, bool startBgm = false);
    // The wave-5 flow hand-offs (§2h): the session lazy-loads banner row 0 + env; the pull step's
    // prints live in GachaFlow.cpp, the routing here.
    gacha::GachaFlow& gachaFlow();
    void gachaFlowOpenDetail();
    void gachaFlowOpenConfirm(int gachaId);
    void gachaFlowPull(int gachaId);
    UiScene* buildHomeInto(UiSlotHost& host, bool startBgm);
    struct RouterScreen;
    struct BattleScreen;
    void buildBattleScreen(UiSlotHost& host);
    void teardownBattleScreen(UiSlotHost& host);
    void setBattleInputEnabled(bool on);
    // `_input` is declared before `_router` so the router (and its slot children's onExit) is torn down while
    // the surface is still alive; the router owns its screens.
    std::unique_ptr<UiInputSurface> _input;
    std::unique_ptr<UiScreenRouter> _router;
    // The wave-5 gacha flow session (§2h): one session across the gacha routes; routeTo rebuilds
    // RouterScreen per route, so the session lives here, not on the route.
    std::unique_ptr<gacha::GachaFlow> _gachaFlow;
    // The probe's PROBE_TOUCH drive state (GACHA_FLOW §2h): holds across routes, because routeTo rebuilds
    // RouterScreen and PROBE_TOUCH_AT schedules scripted-flow taps at absolute frames.
    struct ProbeDrive;
    std::unique_ptr<ProbeDrive> _probeDrive;
    ProbeDrive& probeDrive();
    efk::EffectManager* _manager = nullptr;
    efk::EffectEmitter* _emitter = nullptr;
    // The A/B pair's other arm: `PROBE_FX_IMPL=bishamon` plays the SOURCE .bmb with the client's own runtime
    // instead of the converted .efkefc. At most one of the two is non-null.
    BmbEffectEmitter* _bmbEmitter = nullptr;
    int _frames                   = 0;
    int _capturesTaken            = 0;      // PROBE_CAPTURE_MAX caps the capture COUNT (§2h gate env)
    int _censusEvery              = 0;      // `PROBE_AI_CENSUS_EVERY=<frames>`: re-run the term census as the battle's
    int _censusNext               = 0;      // state changes, so a state-blocked arm is exercised by REAL state
    bool _uiMode                  = false;  // PROBE_MODE=ui: build the UI screen, skip Effekseer
    bool _battleMode              = false;  // PROBE_MODE=battle: the unit/bg composition
    bool _unitDetailMode          = false;  // PROBE_MODE=unitdetail: the unit detail screen
    bool _titleMode               = false;  // PROBE_MODE=title: the shipped title / start screen
    // PROBE_MODE=splash: the boot logo sequence. Each logo is advanced when the previous one has no
    // running actions left -- the client's own gate (`Node::getNumberOfRunningActions()` polled in
    // `StartupScene::updateEvent`), not a fixed timer.
    bool _splashMode = false;
    bool _unitMode   = false;  // PROBE_MODE=unit: one unit animation (EdgeAnime). Needs its
                               // own flag because the frame-1 ortho re-apply in update()
                               // cannot see init()'s local `mode` (a compile error).
    bool _homeMode = false;    // PROBE_MODE=home: home had NO mode flag,
                               // so it was the one screen mode silently excluded from the
                               // frame-1 ortho re-apply -- i.e. the one running with a camera
                               // still captured at the scaffold's 1280x720 startup canvas.
    bool _bootMode = false;    // PROBE_MODE=boot: splashes then the client's transition to the title
                               // (`PROBE_MODE=play` = the whole chain lives in the file-scope
                               // `s_playMode`, because the title's onActivate lambda is inside
                               // the free makeTitleUi() and cannot see a member.)
    int _splashState          = 0;
    int _splashStartFrame     = 0;      // for the per-logo duration check (frames vs the recovered seconds)
    bool _splashImmediate     = false;  // the click path skips the next logo's FadeIn
    ax::Sprite* _splashSprite = nullptr;
    std::vector<int> _splashTouchFrames;  // PROBE_SPLASH_TOUCH: headless clicks
    // The splash phase's full-screen backdrop. Kept so the boot phase advance can tear the splash phase down:
    // the client CHANGES SCENE out of the splashes, which destroys that whole scene, while this host is one
    // scene with phases (see the boot block in `startSplashLogo`).
    ax::Node* _splashBg = nullptr;
    std::vector<std::string> _splashAssets;  // the client's boot logos, in order
    // Show logo `index` (and, when `index == _splashAssets.size()`, report that the sequence is done).
    void startSplashLogo(int index, bool immediate = false);
    void skipSplash();
    UiScene* _ui        = nullptr;  // non-null in ui mode (PROBE_UI_ACT drives it)
    ax::Node* _vortex   = nullptr;  // PROBE_MODE=vortex's chain node when entered from home
    ax::Node* _unitTop  = nullptr;  // Manage Party route marker: the outer rack slot-3 node (play/unittop)
    bool _transitioning = false;    // a whole-scene mode change is in flight; refuse a second
    // The battle's touch rule, kept as a member because its 400 ms hold is clocked from `update()`
    // (a press's hold does not produce pointer events). Null outside battle mode.
    std::shared_ptr<BattleTouch> _battleTouch;
    // The flick navi (the long-press overlay). Null until the battle UI's atlases are loaded.
    BattleFlickNavi* _flickNavi = nullptr;
    // The per-unit action icons (the balloon + static icon pair, cloned per unit).
    BattleActionIcons* _actionIcons = nullptr;
    // The footer's AUTO / REPEAT on-indicators -- the client's two SpriteStudio players over the
    // buttons (BattleFooterIndicators.h carries the recovered creation, positions and toggle rule).
    class BattleFooterIndicators* _footerIndicators = nullptr;
    // The three footer enables, as `applyFooterEnable` last computed them. A darkened button must NOT respond:
    // `setIsEnable(0)` hides the button's own touch node, so the client's tag-based hit test fails and the
    // handler never runs (operator's emulator A/B). `menu_btn` has no enable and is never dark.
    bool _footerAutoEnabled   = true;
    bool _footerRepeatEnabled = true;
    bool _footerReloadEnabled = true;
    // The field-unit animation bridge: `MainScene` builds the field units, this holds their pointers and
    // issues the client's own CGS switches on the tile input (BattleActors.h carries the recovered-vs-staged
    // split). `_abilitySlot` is the slot whose ability menu is open, so a pick targets the right unit.
    std::unique_ptr<BattleActors> _battleActors;
    // The skill-effect layer -- the LB's effect chain on the issued action (BattleEffects.h).
    std::unique_ptr<BattleEffects> _battleEffects;
    // The A/B viewer's two buttons (DevFxPanel.h): dev only, `PROBE_DEVFX=0` leaves it null. A RAW pointer,
    // not a unique_ptr: the type is complete only in MainScene.cpp, and a unique_ptr member would need its
    // destructor there too. The panel is a CHILD of the battle canvas, so the scene graph owns it.
    DevFxPanel* _devFx = nullptr;
    // The effect A/B split view on the isolation screen (FxAbViewer.h): dev only, PROBE_FX_AB=0 leaves it null.
    // Raw pointer, like `_devFx`: the type is complete only in the .cpp, and the node is the scene graph's.
    FxAbViewer* _fxAb = nullptr;
    // The battle's own state -- the two parties and every unit's mutable fields (BattleState.h).
    // Built once at the battle config; the tiles, the enemy's name and the damage path read it.
    std::unique_ptr<BattleState> _battleState;
    // The client's scene ENTRY machine (`BattleScene+0x5e4`, BattleEntry.h): states 1..8 before the input opens.
    BattleEntry _battleEntry;
    // The handover record, resolved once before the battle config (BattleInputs.h). Held for the battle's
    // lifetime: the item menu reads its bag, and nothing else in the battle re-reads the save.
    std::unique_ptr<BattleInputs> _battleInputs;
    // The mission's phase chain (BattleWave.h): the phase/order counters and the gate after a wave clears.
    std::unique_ptr<BattleWave> _battleWave;
    // The phase's own script (`V2mCH5UR`): event 1 at readyBattle, event 2 at the win. One home, one walk.
    std::unique_ptr<BattleScript> _battleScript;
    bool _winScriptTried = false;
    std::string _scriptPageShown;  // the page already on the plate, so one page draws once
    void startScript(int event);
    // The wave's view half: the field node the enemy sprites live on, their scale, and the live pointers.
    ax::Node* _battleFieldNode  = nullptr;
    ax::Node* _battleCanvasNode = nullptr;  // the canvas the tiles/effects sit on; the chest parents here
    UiScene* _battleInfoUi      = nullptr;  // the screen-anchored battle info overlay (disabled with the battle)
    /** The hand-over: `MissionEndScene` 10012's job, done here because the host has no scene stack. */
    void beginResultSequence();

    // The result sequence: Flow owns the model and page factories; UiScreenRouter owns the live Page.
    std::unique_ptr<result::Flow> _resultFlow;
    bool _pendingResultAdvance     = false;  // Next was pressed; the router advance starts next frame
    bool _pendingResultLog         = false;  // log the routed page's row score after its transition builds it
    bool _pendingVortexExit        = false;  // the sequence ended: back to the mission selector, next frame
    bool _pendingResultExitCleanup = false;  // clear the result flow after the selector transition finishes
    int _modeFlowStage    = -1;  // PROBE_MODE=battleroute: the in-place Vortex -> battle -> result -> Vortex walk
    int _modeFlowAt       = 0;
    bool _resultProbeAuto = false;  // PROBE_MODE=resultlive: drive Next through the live router path
    int _resultProbeTicks = 0;
    void returnToMissionSelect();
    int _resultPageRows = -1;     // the page's own row score, logged once at the hand-over
    std::string _preTurnFixture;  // the pre-turn queue's source, re-armed per wave (the client rebuilds it)
    float _battleUnitScale = 1.7f;
    float _battleCanvasH   = 960.0f;
    std::vector<std::pair<int, EdgeAnimePlayer*>> _enemySprites;  // (enemy SLOT, sprite): a missing art keeps the key
    /** The enemy party's rebuild at the wave boundary: sprites out, the next phase's party in, no scene restart. */
    void startNextWave(int phase);
    void spawnEnemySprites();
    /** `loopWaveBattleClear`'s decision: true when a next battle started, false when the mission's chain ends. */
    bool waveContinue();
    // The per-turn banner (BattleTurnResult.h) -- the ordinary `BattleScene::showTurnResult`
    // at the player turn's end; the DmgRank SS5 motion is event-only (`DmgRankStartScene` -> type 5).
    class BattleTurnResult* _turnResult = nullptr;
    // The skill-name banner ("Drifting off..."): `setSkillNameDisp` 0x1e44e64 -> `setSystemMsg(name, 0, 60, enemy)`;
    // `updateSystemMsgDisp` draws the `skill_name` row (layout_battle_info.csv 0,11 640x80) for 60 frames.
    ax::Node* _skillBanner       = nullptr;
    ax::Sprite* _skillBannerArt  = nullptr;
    ax::Label* _skillBannerLabel = nullptr;
    // The acting skill, stamped at the action start for the hit callback (which carries no skill id).
    long long _auxSkillId = 0;
    // The action's attack type (1 physical / 2 magic / 3 both) and whether the row that carries it was found.
    // The counter's category is derived from this, NOT from an effect record's damage-entry type.
    int _actionAttackType       = 1;
    bool _actionAttackTypeKnown = true;
    int _auxActionType     = 0;  // the issuing command (0 attack .. 6 limit), for `ReceivedDamageInfo::getActionType()`
    bool _auxCasterEnemy   = false;
    int _skillBannerFrames = 0;
    void showSkillBanner(const std::string& text, bool enemy);
    // The `exitBattle`/removeTurnResult end path. `_lastTurnDamage`/`_lastTurnChain` preserve the
    // last turn's result after the per-turn hook resets `BattleState::turnDamage` (the client's
    // `ArchieveTurnMaxResultInfo`); `_battleEndHandled` makes the end path one-shot.
    long long _lastTurnDamage = 0;
    int _lastTurnChain        = 0;
    // A phase whose enemy party did not resolve: the battle is UNRESOLVED, never a free win (`isEndBattle` reads an
    // empty party as ended, so the content layer must not hand it that state).
    bool _battleContentUnresolved = false;
    bool _battleEndHandled        = false;
    // `BattleScene::checkBattleEnd` 0x1e420cc sets `+0x5ec = 0x1e` (30) from the accepted end; the wave's
    // `initWaveBattleClear` 0x204fe04 then sets `+0x5ec = 0x78` (120) when the win starts. -1 = not started.
    int _waveClearFrames   = -1;
    int _celebrationFrames = -1;  // the 120-frame clear state 0x41, counted from the win's start
    // The quest-cleared composite (`battle_win`) and the win BGM's handover -- both fired by
    // `initWaveBattleClear` 0x204fe04 after the party's celebration, and both +0x8f9-gated.
    class BattleClearBanner* _clearBanner = nullptr;
    void requestVictoryBgm(const std::string& acbName);
    void tickPendingBgm(float dt);
    // The enemy's HP bar: the client's code-built `UnitHpBar` for the enemy slot, owned by the
    // battle canvas (the scene graph). The hit path re-reads it to move the fill.
    ax::Node* _enemyHpBar = nullptr;
    // `_actionDamage`: the damage the CURRENT action computed (`DamageCalc`, at its start); 0 = not sourced, so the
    // fixture total stands. `refreshPartyTiles`: re-read the party's HP from `_battleState` into the built tiles,
    // never re-derived (`BitmapLabelEx::setString`, `UnitHpBar`'s fill) -- the client updates in place, ours one-shot.
    void refreshPartyTiles();
    // `updateFooterBtn` 0x1aff014 -> `setIsEnable` 0x1f323bc (`setMask`/`clearMask`): auto off when
    // `!isAutoBtnActive() || BattleState+0x12c != 0` (0x1aff1e8), reload `bigAND & (+0x12c == 0)` (0x1aff314).
    /** The once-per-frame death scan -- the host's `BattleUnit::update`/`initDead`/`loopDead` hook (U-10). */
    void scanDeaths();

    /** State 0xd's item work: the drop roll (the host plays the server; U-10) and the box. */
    void noteEnemyLoot(const BattleUnitState& enemy);

    // The client's `BattleItemList`: one box per dead unit; `isEnable` is what its `getCount` sums, and the
    // battle end waits on that sum.
    std::vector<class BattleChest*> _battleItems;
    // The client's `BattleManager::get/setDropItemResultList` (0x1aeefd0/0x1aeefd8): what the result screen reads.
    std::vector<battleloot::Drop> _dropResults;
    void applyFooterEnable();
    /** One line per battle: the scene kind, the phase type and the win-anime gate. */
    void logBattleKind();
    /** The scene phase the client keeps at `scene+0x5e4` -- see the definition for the values. */
    int battlePhase() const;
    /** `updateUnitPanel(PlayerUnit*, bool)` 0x1affa9c's OR -- `isBattleEnd` included. */
    bool tileShouldDim(const BattleUnitState& u) const;
    /** Re-apply that dim every frame; `setPanelActed` detects no-change. */
    void applyTileDim();
    // Auto: `PlayerUnit::checkCmdInput` 0x1c327f4 -> reserve 0 (attack) with `isAutoBattle()` and nothing reserved,
    // one frame for the party, not one unit (tail call 0x1bbf634, `BattleParty::update` 0x1aeb54c): waits are
    // per unit (`getActionWait`, `+0xe4c`); the icon is SILENT; the LB arm (vcall 0xbf8) is not modelled.
    void autoIssueStep();
    // REPEAT's arm of the same function: `isAutoRepeatBattle()` -> each eligible unit gets `repeatReserveCmd(slot)`
    // (0x1b04068) over its REMEMBERED command, in the same per-unit loop. Its wait is the repeat interval
    // (`+0x1284`, unmodelled), not `getActionWait`'s order cascade.
    void repeatIssueStep();
    // `MissionBattleManager::reloadReserveCmd(bool repeat, int slot)` 0x1b04178, true when a command was restored:
    // it refuses a down/executing unit, leaves the skill-id half (`+0x1290`/`+0xa18`) out, and takes the REPEAT pair
    // (`getLastCmdId` 0x1c373b8) re-applied AND issued; `!repeat` queues `+0x6bc` only, then `updateReserveIcon`.
    bool reloadReserveCmd(bool repeat, int slot);

    long long _actionDamage = 0;
    // The same action's ELEMENT NUMBERS (`getActElemsCsv`'s result, the very list the damage calc used). It travels
    // to the hit schedule because `DamageData`'s own record carries it and the proc-42 absorb gate tests it
    // (`DamageData::isElement`); derived at the hit instead, a buff/equipment element would be lost.
    std::vector<int> _actionElements;
    int _abilitySlot = 0;
    // The unit slot the LAST ability pick belonged to, captured at the pick because the reserve response runs
    // later (the commit, at the screen's return -- BT-037) and `_abilitySlot` is the live "which menu is open".
    int _reserveSlot = 0;
    // The per-slot picked skill (index = slot; parallel vectors filled at battle build). A pick
    // records the row's own id + its reserved command; `onActionStart` reads them, and a flick back to
    // attack/guard CLEARS the id so a pick cannot outlive the command it belonged to.
    std::vector<int> _pickedCmd;
    std::vector<long long> _pickedSkillId;
    // The menu tiers. `_uiLayer` is the battle UI's own container (rows + action icons + flick navi) so
    // the whole tier can slide as the client's slide layers do; `_itemMenu` is the left flick's menu scene.
    ax::Node* _uiLayer              = nullptr;
    BattleItemMenu* _itemMenu       = nullptr;
    BattleAbilityMenu* _abilityMenu = nullptr;  // the right flick's ability menu
    std::vector<int> _partyUnitIds;             // slot (1-based) -> unit id, filled at battle build
    float _battleW = 640.0f;                    // the design width the slide moves by (`probeResW()` at build time)
    // One place applies a rule outcome: the flick navi's show/hide and the four commands.
    void battleTouchApply(const BattleTouchResult& r);
    /** Slide the battle UI's tier by one screen width: -1 = the item menu opens, +1 = it returns. */
    void battleSlideTier(float dir);
    // The client's own flick feedback: light the unit's panel for one beat before the menu slides (see the
    // definition for the three call sites it is read from).
    void battleFlashTile(int slot);
};

// ---- the recovered-SE player ----
// `PROBE_SE`/`PROBE_SE_DIR` home; file `<seDir>/<cue>.ogg` (CRI ACB), absence prints "not sourced"; returns
// the AudioEngine id (INVALID when nothing played) -- `stopRecoveredSe` stops a tracked id (single channel).
ax::AudioId playRecoveredSe(const char* surface, const char* cue, const char* chain);
void stopRecoveredSe(ax::AudioId id);

// `MissionBattleManager::touchEndedChild` 0x1afabbc: reserve command 6 plays `se_battle_limitopen_1` (cue 45, the
// LB gate's id), every other decide `se_battle_decide_1` (cue 42). The host's tile tap and `PROBE_ISSUE` are the
// touch's analog, and both play it.
void playBattleDecideSe(int reserveCmd);
