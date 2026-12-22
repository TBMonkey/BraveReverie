// MainScene -- the probe router: `PROBE_MODE` selects the screen, `PROBE_EFFECT` the effect path, and every
// stage prints what it consulted, so a capture is readable without a debugger.
// Why its own module: it owns the app's `init`/`update`, the capture cadence and the mode table.
// The mode list and each mode's own protocol are documented at the switch below.
// Not yet wired: the client scene manager (UiScreenRouter exists; the mode table stands in), screen logic.
// Assets resolve through the search paths; the effect's own directory is added, which is what makes its
// relative refs (`effect_resource/...`, `../textures/...`, `../models/...`) resolve.
// OURS: the capture protocol, the frame ceiling and the capture default.

#include "MainScene.h"

#include <chrono>   // PROBE_FPS: the wall clock per window
#include <cstring>  // `environ` dump: which PROBE_* this process can see
#include "AppPaths.h"
#include "ClientText.h"
#include "core/Log.h"
#include "core/UiInputSurface.h"
#include "core/UiChrome.h"
#include "core/UiScreenRouter.h"
#include "core/SharedChrome.h"
#include "res/ResourceProvider.h"  // the face + the client's text metrics
#include "UiScene.h"
#include "RuntimeProbe.h"
#include "IntroPages.h"  // the tester build's opening pages (ours, not the client's baked-art tutorial)
#include "VortexFlow.h"  // PROBE_MODE=vortex: the Dimensional Vortex chain, plain rows  // PROBE_MODE=runtime: the slot rack + the transition runner (the screen runtime)
#include "party/UnitTopScene.h"     // Manage Party (200): PROBE_MODE=unittop + the play walk's Home->Units
#include "party/UnitMenuScene.h"    // the filled-slot submenu pushed from Manage Party (AX-240a)
#include "unit/UnitDetailScreen.h"  // the pushed unit detail page (Status view)
#include "VideoNode.h"              // PROBE_MODE=video: the two-stream VP9 video probe
#include "ss5/Ss5Gate.h"
#include "ss5/SS5Player.h"           // the vendored SpriteStudio player, now built on 3.x
#include "EdgeAnimePlayer.h"         // the unit/monster sprite player (EdgeAnime)
#include "BattleBg.h"                // the shared battle-background SS5 startup (one home, two callers)
#include "BattleTouch.h"             // the battle's own touch rule (the manager's tile hold/flick)
#include "BattleFlickNavi.h"         // the long-press command overlay (the recovered flick navi)
#include "BattleActionIcons.h"       // the per-unit cued-action icon (balloon + static icon)
#include "BattleFooterIndicators.h"  // the footer's AUTO / REPEAT on-indicators (the client's two SS5 players)
#include "BattleActors.h"            // the field-unit animation bridge (tile input -> the unit's CGS)
#include "BattleEffects.h"           // the battle's skill-effect layer (the LB's own chain on an issue)
#include "DevFxPanel.h"              // the A/B viewer's two buttons (dev only; D-11)
#include "FxAbViewer.h"              // the effect A/B split view, isolation screen (dev only; D-12)
#include "BattleDamageDisplay.h"     // the floating damage number (the client's DamageData display half)
#include "BattleFieldEffects.h"      // the field-effect area (its reader + the singleton)
#include "BattlePassives.h"          // the passive model + its fixture loader
#include "BattleItemMenu.h"          // the LEFT flick's item menu (the client's own slide + empty state)
#include "BattleAbilityMenu.h"       // the RIGHT flick's ability menu (the same shape, mirrored slide)
#include "BattleLbCrystal.h"         // the LB crystal's pop, hang and flight
#include "BattleInputs.h"            // the handover record (the battle's one input)
#include "BattleChest.h"             // the kill-time box
#include "BattleClearBanner.h"       // `battle_win`, the quest-cleared composite
#include "BattleContent.h"
#include "BattleLoot.h"        // the death-time drop roll (DEPARTURES U-10)
#include "BattleState.h"       // the battle's own state -- both parties built once, one config
#include "BattleHpBar.h"       // the enemy's HP bar (the client's UnitHpBar, code-built)
#include "BattleStartQueue.h"  // the pre-turn battle-start phase (arm + drain, made observable)
#include "BattleAi.h"          // the AI term census (PROBE_AI_CENSUS)
#include "BattleTurn.h"
#include "BattleScript.h"      // the phase's script: dialogue / wait / AI-flag commands
#include "BattleWave.h"        // the mission's phase chain (WaveBattleScene): the wave boundary
#include "BattleTurnResult.h"  // the seed + the turn alternation (observable)
#include "DamageCalc.h"        // the client's damage arithmetic, ported (BattleCalc)
#include "BmbEffect.h"         // the client's own Bishamon runtime (the A/B pair for the Effekseer path)
#include "fx/UiEffectLayer.h"  // looping UI effect layers (the result pages' top light)
#include "UnitDisplay.h"       // the display-mode component over EdgeAnimePlayer
#include "UnitView.h"          // the instance view (master + the player's own row)
#include "UnitAbilities.h"     // the learned-skill list (the shipped half of the client's ability builder)
#include "UnitInfoList.h"      // PROBE_MODE=unitlist: the roster container's fixture
#include "UnitDetailFold.h"    // PROBE_MODE=unitdetailfold: the overlay fold's selfcheck
#include "party/PrepState.h"   // the departure page's loadout: the battle's extrinsic inputs
#include "results/BattleResultFlow.h"
#include "results/BattleResultPage.h"
#include "results/BattleResultProbe.h"  // PROBE_MODE=result: the result forms and their pack state
#include "equip/EquipSelfCheck.h"       // PROBE_MODE=equipcheck: the gear record + store fixture
#include "gacha/GachaSelfCheck.h"       // PROBE_MODE=gachacheck: the gacha banner fixture + parser selfcheck
#include "gacha/GachaTopScreen.h"       // PROBE_MODE=gacha: GachaTopScene (700) banner list screen
#include "gacha/GachaDetailScreen.h"    // PROBE_MODE=gachadetail: base GachaDetailScene (no client scene id)
#include "gacha/GachaConfirmScreen.h"   // PROBE_MODE=gachaconfirm: base GachaConfirmScene (no client scene id)
#include "gacha/GachaEffectScreen.h"    // PROBE_MODE=gachaeffect: GachaEffectScene (703) effect screen
#include "gacha/GachaUnitGetScreen.h"   // PROBE_MODE=gachaunitget: UnitGetScene reveal screen (§2g)
#include "gacha/GachaData.h"            // Stage 5 route: load the labelled gacha fixture app-side
#include "gacha/GachaPull.h"            // PROBE_MODE=gachapull: banner-1 pull pure logic (Stage 4)
#include "gacha/GachaFlow.h"            // PROBE_MODE=gachaflow: the wave-5 flow session (§2h)
#include "state/Wallet.h"               // gacha flow's slot resolver (PROBE_GACHA_SAVE -> PROBE_SLOT_DIR)
#include "core/UiNavSelfCheck.h"        // PROBE_MODE=navcheck: the screen-runtime spine's fixture
#include "results/BattleResultReply.h"
#include "HostData.h"     // the data layer: session, player state, UI text, unit index, party
#include "HomeScene.h"    // the home hub (client scene id 100)
#include "TitleFormat.h"  // D-6: the authored, swappable title format
// The includes below stay outside every line guard: a guarded include drops the declaration while the uses
// remain.
#include "Resolution.h"  // the resolution model: probeResH(), layoutFamilyCsv()

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <map>
#include <random>
#include <sstream>
#include <sstream>
#include <string>
#include <vector>

using namespace ax;

// The scene that DEPARTED into the current battle; `exitResult` returns here (file-scope, as the client's
// scene stack holds it across the in-place router transition).
static std::string g_battleCaller;
static SlotTransition modeFadeTransition();
// DEPARTURE, sanctioned: no calling scene recorded -> the nexus, loudly. The client always knows its
// caller; this host cannot, and "leave the results screen up" is the worse failure (DEPARTURES 2).
constexpr const char* kNexusMode = "vortex";  // the list-shaped selector
// Guards against a double tap starting two title fade sheets; reset when the title is built/routed.
static bool s_titleLeaving = false;

static UiScene* makeTitleUi(MainScene* self);
static std::vector<UnitTopSlot> resolveUnitTopSlots(int& deckNoOut);
static bool unitTopMixAutoVisible();

// `UiScene` owns the row hit walk; its `_inputEnabled` gate is what a screen transition flips on every screen node.
static void setSceneInputRecursive(ax::Node* root, bool on)
{
    if (root == nullptr)
        return;
    if (auto* ui = dynamic_cast<UiScene*>(root))
        ui->setInputEnabled(on);
    for (auto* child : root->getChildren())
        setSceneInputRecursive(child, on);
}

// Above the constructor, not down with the adapters: MSVC instantiates member destructors at the ctor's
// first reference, so the unique_ptr must see ProbeDrive complete there (C2027/C2338 on windows).
struct MainScene::ProbeDrive
{
    std::vector<layout::LayoutPoint> seq;
    std::vector<int> at;  // PROBE_TOUCH_AT frames; empty = 12 + 2*i
    int idx     = -1;
    bool parsed = false;
};

// Defined out-of-line: `_battleActors` is a `std::unique_ptr` to a type the header only forward-declares, so
// this is the one TU that sees the complete type.
MainScene::MainScene() : _input(std::make_unique<UiInputSurface>(this)), _router(std::make_unique<UiScreenRouter>(this))
{
    _input->attach(&_router->host());
    _input->setInitialized(false);
    _input->setTouchEnableCallback(
        [this] { return _router != nullptr && !_router->isTransitioning() && !_transitioning; });
}
MainScene::~MainScene()
{
    _router.reset();  // owned result pages reference _resultFlow; tear them down before members do
}

// Defined next to `battleRepeatOff()` (the reload pair's own option); forward-declared because the footer's
// press handler and enable pass both read it and they sit far above that block.
static bool battleRepeatSetting();

static std::string effectPath()
{
    if (const char* p = std::getenv("PROBE_EFFECT"))
        return p;
    return res::path("fx/ab_work/wm_1007_cure2_front/effekseer/wm_1007_cure2_front.efkefc");
}

// `GameScene::setMainCanvasOffset` (0x1e86b78): reads the family's `main_canvas` row and offsets the screen's
// main canvas by it. Only battle carries one; false when absent.
static bool readMainCanvasRow(const std::string& csv, float& x, float& y, float& w, float& h)
{
    std::ifstream in(csv);
    if (!in)
        return false;
    std::string line;
    while (std::getline(in, line))
    {
        if (line.empty() || line[0] == '#')
            continue;
        std::vector<std::string> f;
        std::string cur;
        for (char c : line)
        {
            if (c == ',')
            {
                f.push_back(cur);
                cur.clear();
            }
            else
                cur.push_back(c);
        }
        f.push_back(cur);
        if (f.size() > 6 && f[5] == "main_canvas")
        {
            x = static_cast<float>(std::atof(f[0].c_str()));
            y = static_cast<float>(std::atof(f[1].c_str()));
            w = static_cast<float>(std::atof(f[2].c_str()));
            h = static_cast<float>(std::atof(f[3].c_str()));
            return true;
        }
    }
    return false;
}

// ---- title BGM: `TitleScene::initialize` 0x1e58964 calls `playBgm("la001_prelude.acb")` (0x1e58a14, the
// literal 0x2f5bb59). The vintage prefixes `Ver3_`; the OGG is a transcode (tools/transcode_acb.sh).
static std::string titleBgmPath()
{
    if (const char* p = std::getenv("PROBE_BGM"))
        return p;
    // The DERIVATIVE's own theme (D-6). 1-2 are dev overrides; 3 is the shipped route (content/owned/ -> pack).
    // 1. goes through FileUtils, i.e. whichever checkout the binary runs from; it misses when the root is elsewhere.
    auto& fu              = *FileUtils::getInstance();
    const std::string own = fu.fullPathForFilename("reveries.ogg");
    if (!own.empty())
        return own;
    // 2. beside the executable, true regardless of cwd (`build/bin/.../Content` is a SYMLINK to the source tree).
    //    A copy here is a local dev override; the tracked theme lives in content/owned/, not the app tree.
    const std::string beside = apppaths::contentDir() + "reveries.ogg";
    if (fu.isFileExist(beside))
        return beside;
    // 3. the pack: the derivative's own theme is authored content, staged as app/reveries.ogg.
    if (res::Provider::instance().exists("app/reveries.ogg"))
        return res::path("app/reveries.ogg");
    // Else the client's cue's transcode. Transcoded artifacts live OUTSIDE the repo, like the probe captures and
    // the engines: 191 MB of OGG + spectrograms is not source.
    return res::path("audio/la001_prelude.ogg");
}

// ---- master volume: the client's per-cue levels (getBgmVolPer()/getSeVolPer()) live in shared_prefs, unrecovered,
// so this is CHOSEN, not evidence. 1.0 = no attenuation (0.5 sat too quiet). PROBE_VOLUME overrides.
static float s_masterVolume = 1.0f;

// Everything that is NOT the title's own theme. Above-unity gain is not a usable boost here (a 2.0 cue measured no
// louder), so the SEs and the other screens' music come down instead. CHOSEN; PROBE_OTHER_GAIN overrides.
static float s_otherGain = 0.6f;

static float otherGain()
{
    if (const char* env = std::getenv("PROBE_OTHER_GAIN"); env && *env)
    {
        char* end     = nullptr;
        const float v = std::strtof(env, &end);
        if (end != env && *end == '\0' && v >= 0.0f && v <= 1.0f)
            return v;
        printf("AUDIO: PROBE_OTHER_GAIN='%s' is not a number in 0..1 -- ignored, using %.2f\n", env, s_otherGain);
    }
    return s_otherGain;
}

static float masterVolume()
{
    if (const char* env = std::getenv("PROBE_VOLUME"); env && *env)
    {
        char* end     = nullptr;
        const float v = std::strtof(env, &end);
        if (end != env && *end == '\0' && v >= 0.0f && v <= 1.0f)
            return v;
        printf("AUDIO: PROBE_VOLUME='%s' is not a number in 0..1 -- ignored, using %.2f\n", env, s_masterVolume);
    }
    return s_masterVolume;
}

// Per-cue gain -- the host's own mix, not evidence: the client's levels live in shared_prefs and are
// unrecovered, so the balance is ours; `PROBE_SE_GAIN=<cue>:<v>` tunes it live (se_menu_reel_slide_1 = 3).
float seGain(const char* cue)
{
    if (cue == nullptr || *cue == '\0')
        return 1.0f;
    if (const char* env = std::getenv("PROBE_SE_GAIN"); env && *env)
    {
        std::istringstream in(env);
        std::string pair;
        while (std::getline(in, pair, ','))
        {
            const auto c = pair.find(':');
            if (c == std::string::npos)
                continue;
            if (pair.substr(0, c) == cue)
            {
                char* end     = nullptr;
                const float v = std::strtof(pair.c_str() + c + 1, &end);
                if (end != pair.c_str() + c + 1 && v >= 0.0f && v <= 4.0f)
                    return v;
                printf("AUDIO: PROBE_SE_GAIN entry '%s' is not <cue>:<0..4> -- ignored\n", pair.c_str());
            }
        }
    }
    static const std::map<std::string, float> kBase = {{"se_menu_reel_slide_1", 0.55f}};
    const auto it                                   = kBase.find(cue);
    return it == kBase.end() ? 1.0f : it->second;
}

// The BGM currently playing, so a screen change can stop it. One slot: this host plays one cue at a time,
// which is what the client does too (`LapSoundPlayer::shared()->playBgm`).
static ax::AudioId s_bgm = ax::AudioEngine::INVALID_AUDIO_ID;
static float s_bgmVolume = 1.0f;  // the cue's own level, so a handover knows what it is fading FROM

// Start a BGM, reporting the outcome rather than assuming it: in a headless run there may be no audio device
// at all, and a silently missing file must not read as "wired".
static void startBgm(const std::string& bgm, const char* what, const char* provenance, float gain = 1.0f)
{
    if (!FileUtils::getInstance()->isFileExist(bgm))
    {
        if (logx::once(bgm))
            logx::emit(logx::Cat::Audio, logx::Level::Warn, "audio.missing",
                       logx::fmt("BGM:    MISSING for %s: %s  (the ACB needs transcoding)", what, bgm.c_str()),
                       {{"cue", what}, {"kind", "bgm"}});
        return;
    }
    // Stop the outgoing cue. The client's `playBgm` replaces rather than layers, and leaving the title's
    // prelude under the home theme is two BGMs at once.
    if (s_bgm != ax::AudioEngine::INVALID_AUDIO_ID)
    {
        ax::AudioEngine::stop(s_bgm);
        s_bgm = ax::AudioEngine::INVALID_AUDIO_ID;
    }
    // `gain` is PER CUE and is the lever for a cue that has to sit above the rest; it multiplies the master. The
    // engine passes the product straight to `alSourcef(AL_GAIN)` (no clamp), so >1 amplifies and can clip.
    const float vol = masterVolume() * gain;
    // A CRI cue loops an INTRO once then its BODY: `tools/bgm_loop_split.py` cuts the ACB at its own loop points
    // beside the plain transcode, and the pair is chained here. Missing pair = the whole file repeats (old path).
    const std::string base =
        bgm.size() > 4 && bgm.compare(bgm.size() - 4, 4, ".ogg") == 0 ? bgm.substr(0, bgm.size() - 4) : bgm;
    // `base` is already resolved (a Content-dir theme, PROBE_BGM, or res::path output), so there is no directory to
    // hand the provider: the pair is a suffix on whatever was resolved above.
    const std::string intro = base + "_intro.ogg";  // dir-site-exempt: a suffix on an already-resolved path
    const std::string body  = base + "_loop.ogg";   // dir-site-exempt: same base as `intro` above
    if (FileUtils::getInstance()->isFileExist(intro) && FileUtils::getInstance()->isFileExist(body))
    {
        s_bgm                     = ax::AudioEngine::play2d(intro, false, vol);
        const ax::AudioId introId = s_bgm;
        ax::AudioEngine::setFinishCallback(introId, [body, vol, introId](ax::AudioId id, std::string_view) {
            if (id != introId || s_bgm != introId)
                return;  // a newer cue started while the intro played
            s_bgm = ax::AudioEngine::play2d(body, true, vol);
            printf("BGM:    intro done -> loop body %s (looped)\n", body.c_str());
            fflush(stdout);
        });
        s_bgmVolume = vol;
        printf("BGM:    %s -> %s + %s (intro then loop, volume %.2f = master %.2f x cue %.2f) - %s\n", what,
               intro.c_str(), body.c_str(), vol, masterVolume(), gain, provenance);
        fflush(stdout);
        return;
    }
    s_bgm       = ax::AudioEngine::play2d(bgm, true /* loop */, vol);
    s_bgmVolume = vol;
    printf("BGM:    %s -> %s (looped whole file, volume %.2f = master %.2f x cue %.2f) - %s\n", what, bgm.c_str(), vol,
           masterVolume(), gain, provenance);
    fflush(stdout);
}

// ---- the win BGM's handover: `playLocalBgm(name, 10, 10, 0, 0)` 0x205031c QUEUES a `SoundRequest`;
// `SoundRequest::process` 0x1f1e158 runs next tick: fadeOutBgm(166 ms), hold 10 frames, stopBgm, play + fadeInBgm.
struct PendingBgm
{
    std::string path;
    int hold   = 0;  // `+0x54` fadeOut: frames held silent
    int rampMs = 0;  // `+0x58` fadeIn scaled to ms
    int wait   = 0;  // `+0x50` waitFrame
    int phase  = 0;  // 0 idle · 1 wait · 2 fade out · 3 hold · 4 fade in · 5 done
    int frames = 0;
    float from = 1.0f;
    float to   = 1.0f;
} s_pendingBgm;

void MainScene::requestVictoryBgm(const std::string& acbName)
{
    const std::string path = resolveBgmOgg(acbName);
    if (path.empty())
    {
        printf(
            "BGM:    WIN - '%s' has no transcode beside the audio pack (playLocalBgm 0x205031c); the battle cue "
            "keeps playing\n",
            acbName.c_str());
        fflush(stdout);
        return;
    }
    // The client's arguments: fadeOut 10 (the HOLD), fadeIn 10 (the RAMP, 10/60 s = 166 ms), wait 0.
    s_pendingBgm        = PendingBgm{};
    s_pendingBgm.path   = path;
    s_pendingBgm.hold   = 10;
    s_pendingBgm.rampMs = 166;
    s_pendingBgm.wait   = 0;
    s_pendingBgm.phase  = 1;
    s_pendingBgm.frames = 0;
    s_pendingBgm.from   = s_bgmVolume;
    printf(
        "BGM:    WIN - playLocalBgm('%s', fadeOut 10, fadeIn 10, wait 0, 0) 0x205031c -> %s; handover on the "
        "next tick (166 ms out, 10 frames held, 166 ms in)\n",
        acbName.c_str(), path.c_str());
    fflush(stdout);
}

void MainScene::tickPendingBgm(float dt)
{
    if (s_pendingBgm.phase == 0 || s_pendingBgm.phase == 5)
        return;
    const float ms = dt * 1000.0f;
    if (s_pendingBgm.phase == 1)
    {
        if (++s_pendingBgm.frames > s_pendingBgm.wait)
        {
            s_pendingBgm.phase  = 2;
            s_pendingBgm.frames = 0;
            printf("BGM:    WIN handover - fadeOutBgm(%d ms) on the outgoing cue\n", s_pendingBgm.rampMs);
        }
        return;
    }
    if (s_pendingBgm.phase == 2)
    {
        s_pendingBgm.frames += (int)ms;
        const float k = s_pendingBgm.rampMs > 0 ? (float)s_pendingBgm.frames / (float)s_pendingBgm.rampMs : 1.0f;
        if (s_bgm != ax::AudioEngine::INVALID_AUDIO_ID)
            ax::AudioEngine::setVolume(s_bgm, s_pendingBgm.from * (1.0f - std::min(1.0f, k)));
        if (k >= 1.0f)
        {
            s_pendingBgm.phase  = 3;
            s_pendingBgm.frames = 0;
        }
        return;
    }
    if (s_pendingBgm.phase == 3)
    {
        if (++s_pendingBgm.frames <= s_pendingBgm.hold)
            return;
        // `stopBgm(true)` then the new cue at 0 volume, ramped in.
        startBgm(s_pendingBgm.path, "win", "initWaveBattleClear 0x205031c -> playLocalBgm('la009_battleend.acb')",
                 otherGain());
        s_pendingBgm.to = masterVolume() * otherGain();
        if (s_bgm != ax::AudioEngine::INVALID_AUDIO_ID)
            ax::AudioEngine::setVolume(s_bgm, 0.0f);
        s_pendingBgm.phase  = 4;
        s_pendingBgm.frames = 0;
        printf("BGM:    WIN handover - held %d frame(s), now fadeInBgm(%d ms)\n", s_pendingBgm.hold,
               s_pendingBgm.rampMs);
        return;
    }
    if (s_pendingBgm.phase == 4)
    {
        s_pendingBgm.frames += (int)ms;
        const float k = s_pendingBgm.rampMs > 0 ? (float)s_pendingBgm.frames / (float)s_pendingBgm.rampMs : 1.0f;
        if (s_bgm != ax::AudioEngine::INVALID_AUDIO_ID)
            ax::AudioEngine::setVolume(s_bgm, s_pendingBgm.to * std::min(1.0f, k));
        if (k >= 1.0f)
        {
            s_pendingBgm.phase = 5;
            s_bgmVolume        = s_pendingBgm.to;
            printf("BGM:    WIN handover complete at full volume (%.2f)\n", s_pendingBgm.to);
            fflush(stdout);
        }
    }
}

static void startTitleBgm()
{
    // Two cases, and the trace must say which: the client's cue (0x1e58a14) or the derivative's own theme (D-6 puts
    // the title's format in our hands, and its music with it).
    const std::string path = titleBgmPath();
    const bool own         = path.find("reveries.ogg") != std::string::npos;
    // The own cue is mixed by ear; it keeps unity while everything else is attenuated (`otherGain`), since a boost
    // above 1.0 measured no louder. `PROBE_TITLE_GAIN=0..1` trims it down.
    float gain = 1.0f;
    if (own)
    {
        gain = 1.0f;
        if (const char* g = std::getenv("PROBE_TITLE_GAIN"); g && *g)
        {
            char* end     = nullptr;
            const float v = std::strtof(g, &end);
            if (end != g && *end == '\0' && v >= 0.0f && v <= 1.0f)
                gain = v;
            else
                printf("AUDIO: PROBE_TITLE_GAIN='%s' is not a number in 0..1 -- ignored, using %.2f\n", g, gain);
        }
    }
    startBgm(path, "title",
             own ? "the derivative's own theme (D-6)"
                 : "recovered cue 'la001_prelude.acb' at TitleScene::initialize 0x1e58a14",
             gain);
}

// ---- home BGM: `HomeUtil::playHomeBgm` 0x1a2bdc0, called from `HomeScene::initialize` (0x1e49cd4): the
// fallback `la003_mypage_normal1.acb` at 0x1a2bf60; the ornament VC or the schedule (played at 0x1a2bf38) wins.
static std::string homeBgmPath()
{
    if (const char* p = std::getenv("PROBE_HOME_BGM"))
        return std::string(p);
    return res::path("audio/Ver3_la003_mypage_normal1.ogg");
}

static void startHomeBgm()
{
    startBgm(homeBgmPath(), "home",
             "cue 'la003_mypage_normal1.acb' at HomeUtil::playHomeNormalBgm 0x1a2bf60 (recovered; the "
             "schedule/ornament overrides are master data we do not hold)",
             otherGain());
}

// ---- vortex BGM: `GateScene::initialize` 0x2195ab8 plays `la207_town_differentworld1.acb`. The OGG is a
// transcode of the CDN overlay's Ver9 cue (`tools/transcode_acb.sh`); absent audio is reported, never faked.
static std::string vortexBgmPath()
{
    if (const char* p = std::getenv("PROBE_VORTEX_BGM"))
        return p;
    return res::path("audio/Ver9_la207_town_differentworld1.ogg");
}

static void startVortexBgm()
{
    startBgm(vortexBgmPath(), "vortex", "cue 'la207_town_differentworld1.acb' at GateScene::initialize 0x2195ab8",
             otherGain());
}

// ---- battle BGM: `BattleScene::initBattle` 0x1e410c4 hands the name at `BattleState+0x88` to
// `SoundRequestList::playLocalBgm(name, 10, 30, 0, 0)`; the phase row's id resolves through `F_RESOURCE_MST`.
static std::string battleBgmPath(int resourceId)
{
    if (const char* p = std::getenv("PROBE_BATTLE_BGM"))
        return std::string(p);
    const BgmResourceRow row = bgmResourceRow(resourceId);
    return row.found ? resolveBgmOgg(row.fileName) : std::string();
}

static void startBattleBgm(int resourceId)
{
    const BgmResourceRow row = bgmResourceRow(resourceId);
    if (!row.found)
    {
        printf("BGM:    BATTLE - resource id %d has no F_RESOURCE_MST row; the outgoing cue keeps playing\n",
               resourceId);
        return;
    }
    const std::string path = battleBgmPath(resourceId);
    if (path.empty())
    {
        printf("BGM:    BATTLE - id %d -> %s/%s, but no `_%s.ogg` transcode beside the corpus\n", resourceId,
               row.dir.c_str(), row.fileName.c_str(), row.fileName.c_str());
        return;
    }
    const std::string why = "phase bgm id " + std::to_string(resourceId) + " -> F_RESOURCE_MST " + row.dir + "/" +
                            row.fileName + " -> playLocalBgm(name, 10, 30, 0, 0) at BattleScene::initBattle 0x1e410c4";
    startBgm(path, "battle", why.c_str(), otherGain());
}

static std::string dirOf(const std::string& path)
{
    const auto slash = path.find_last_of('/');
    return slash == std::string::npos ? std::string("./") : path.substr(0, slash + 1);
}

// Resolve the witness sprite through FileUtils' search paths: the Effekseer workspace keeps `effect_resource/`
// BESIDE the effect, the corpus keeps it a SIBLING, so a concatenated path resolves on one tree only.
static std::string resolveWitness(const std::string& dir)
{
    auto fu = FileUtils::getInstance();
    if (const char* w = std::getenv("PROBE_WITNESS"))
    {
        auto p = fu->fullPathForFilename(w);
        if (!p.empty() && fu->isFileExist(p))
            return p;
    }
    for (const char* cand : {"effect_resource/glow_011.png", "../effect_resource/glow_011.png"})
    {
        auto p = fu->fullPathForFilename(cand);
        if (!p.empty() && fu->isFileExist(p))
            return p;
    }
    const std::string fallback = res::file(dir, "effect_resource/glow_011.png");
    return fu->isFileExist(fallback) ? fallback : std::string();
}

// The binary version of an `.efkefc`'s body, or 0: `EFKE` at 0, then a `BIN_` chunk and the int32 after `SKFE`.
// A version gate turns 2.x's loader SIGSEGV on an over-version file into a legible refusal.
static int probeEffectBinaryVersion(const std::string& path)
{
    auto data       = FileUtils::getInstance()->getDataFromFile(path);
    const auto size = data.getSize();
    if (data.isNull() || size < 16)
        return 0;
    const auto* b = static_cast<const unsigned char*>(data.getBytes());
    const auto n  = static_cast<std::size_t>(size);
    for (std::size_t i = 0; i + 16 <= n; ++i)
    {
        if (b[i] == 'B' && b[i + 1] == 'I' && b[i + 2] == 'N' && b[i + 3] == '_' && b[i + 8] == 'S' &&
            b[i + 9] == 'K' && b[i + 10] == 'F' && b[i + 11] == 'E')
        {
            const unsigned v = (unsigned)b[i + 12] | ((unsigned)b[i + 13] << 8) | ((unsigned)b[i + 14] << 16) |
                               ((unsigned)b[i + 15] << 24);
            return (int)v;
        }
    }
    return 0;
}

// Captures land outside the repo, and `PROBE_OUT` keeps the two tracks apart -- a shared dir
// would let one run overwrite the other and make "which line produced this?" unanswerable.
static std::string captureDir()
{
    if (const char* d = std::getenv("PROBE_OUT"))
        return std::string(d) + (d[std::string(d).size() - 1] == '/' ? "" : "/");
    // Beside the executable, so a package writes inside its own folder and no absolute path ties a run to a checkout.
    return apppaths::exeDir() + "captures/";
}

static void capture(int frame)
{
    auto path = captureDir() + "frame" + std::to_string(frame) + ".png";

    // NOT `captureScreen(cb, filename)`: on 2.11.4 that overload calls `saveToFile` on a job thread with no null
    // check and readPixels legitimately yields a null Image, so it SIGSEGVs. Take the Image and decide.
    utils::captureScreen([path](RefPtr<Image> image) {
        if (!image)
        {
            printf("PROBE_CAPTURE: %s ok=no (readPixels returned no image)\n", path.c_str());
            fflush(stdout);
            return;
        }
        const bool ok = image->saveToFile(path);
        printf("PROBE_CAPTURE: %s ok=%s\n", path.c_str(), ok ? "yes" : "no");
        fflush(stdout);
    });
}

// The probe is deterministic: a fixed frame count at a fixed delta, never wall-clock. The
// scheduler's delta IS wall-clock, so it is discarded; otherwise two runs of one effect differ.
static constexpr float kFixedDelta = 1.0f / 60.0f;

// `label_ver`: the client assembles `getProjectVersion() + "(" + APP_VERSION + ")"`. Ours carries the DERIVATIVE's
// version (D-6); build 0 = no suffix.
static constexpr const char* kAppVersionName = "0.1";
static constexpr int kAppVersionBuild        = 0;

// Cadence 5/90: the reference timeline spans the effect's whole life (content 1..58, peak 24 on cure2_front),
// so a 10-frame stride cannot resolve where OUR fade lands. EVERY = stride; MAX = capture COUNT cap (§2h).
static constexpr int kCaptureEvery = 5;
static constexpr int kCaptureMax   = 90;

// The battle UI's tier slide: `BattleUtils::slideMenuLayerLeft/Right` 0x1b42f30/0x1b4344c run
// `MoveBy(0.1 s, ∓screenWidth)`; the pick wiring waits exactly this long.
constexpr float kTierSlide = 0.1f;

// A long COMPOSITION needs both raised: the boot chain runs ~11 s (three logos) before the title appears, far
// past the 90-frame default, so without the overrides every capture shows the first logo.
static int captureEvery()
{
    if (const char* v = std::getenv("PROBE_CAPTURE_EVERY"))
        return std::max(1, std::atoi(v));
    return kCaptureEvery;
}

static int captureMax()
{
    if (const char* v = std::getenv("PROBE_CAPTURE_MAX"))
        return std::atoi(v);
    return kCaptureMax;
}

// Fixed steps before exit. PROBE_LIVE=1 is the HUMAN mode: no ceiling (the window stays up until closed) and
// no captures, so a look never litters the output root; never wrap it in `xvfb-run`, which hides the display.
static bool liveMode()
{
    if (const char* v = std::getenv("PROBE_LIVE"))
        return *v && std::string(v) != "0";
    return false;
}

// ---- effect invocation: GameUtils::playEffectWithGroupID 0x19f3944 looks the id up in EFFECT_MST and parses
// its 8-field effectFrame + a scale % (effect_invocation.md); PROBE_INVOKE / PROBE_EFFECT_SCALE feed both.
struct InvokeRecord
{
    int frameOffset = 0;
    int effectId    = 0;
    int effectIdSub = 0;
    int unused      = 0;  // field 3 is parsed by the client and then discarded
    int anchorX     = 4;
    int anchorY     = 4;
    int offsetX     = 0;
    int offsetY     = 0;
    bool suppressed = false;  // field 1 == "none"
    bool valid      = false;
};

// Anchor arms (0x19f464c-0x19f46ec): s8 is a CONSTANT 0.5 (fmov at 0x19f3f20), so arms 2/5 are the rect
// MIDPOINT; arms 1/4 both resolve to the origin; the ±8 jitter is only above anchor 3 (csel 0x19f46a8/0x19f46fc).
static float resolveAnchor(int anchor, float origin, float size)
{
    // One home for the rule: `HostData::effectAnchorValue` (the peer note's corrected table). The
    // isolation probe and the battle effect layer both resolve anchors through it.
    return effectAnchorValue(anchor, origin, size);
}

// The client's getRandom(-8,8) pair, applied only when the anchor is > 3. See the note above.
static float anchorJitter(int anchor, std::mt19937& rng)
{
    if (!effectAnchorJitters(anchor))
        return 0.0f;
    return static_cast<float>(std::uniform_int_distribution<int>(-8, 8)(rng));
}

static std::mt19937& invokeRng()
{
    static std::mt19937 rng(0x5EED1CEu);  // fixed seed, so captures are reproducible
    return rng;
}

// LB damage-up 0x1b27550 (type 6, additive) · coef family 0x1bf86f0/0x1bf8a9c · type field 0x1bc4a74/0x1bbf710
// field elem 0x1c2fafc · field-up 0x1bcaef0/0x1bcaf28 · category 0x1bcf160/0x1b451b4
static int fieldDamageUpPer(bool isPlayer, int category)
{
    if (category == 3)
    {
        const int p = BattleFieldEffectList::shared().dmgUpPer(isPlayer, /*magic=*/false);
        const int m = BattleFieldEffectList::shared().dmgUpPer(isPlayer, /*magic=*/true);
        return (std::max(0, p) + std::max(0, m)) / 2;
    }
    if (category == 2)
        return BattleFieldEffectList::shared().dmgUpPer(isPlayer, /*magic=*/true);
    if (category == 1)
        return BattleFieldEffectList::shared().dmgUpPer(isPlayer, /*magic=*/false);
    return 0;
}

// The break pair's category (`BattleUnit::getBreakDamageUpPer` 0x1c14a94) from the skill's attack type: both 3,
// physics 1, magic 2, else 4 -- a missing column maps to 4 too, the safe direction, and the caller logs it.
static battleCounter::DamageCategory damageCategory(int attackType, bool known)
{
    // The strong type is the seam guard: an effect record's `type` (also 1/2) cannot reach a category parameter.
    using battleCounter::DamageCategory;
    if (!known)
        return DamageCategory::Other;
    if (attackType == 1)
        return DamageCategory::Physical;
    if (attackType == 2)
        return DamageCategory::Magic;
    if (attackType == 3)
        return DamageCategory::Both;
    return DamageCategory::Other;
}

static int fieldElementCoefficient(const std::vector<int>& elems, bool isPlayer, bool magic)
{
    int coef = 0, cnt = 0;
    for (int e : elems)
    {
        const int slot = e - 1;  // the mask carries element NUMBERS, the field tables are keyed by SLOT
        const float v  = BattleFieldEffectList::shared().elemDmgUpPer(slot, isPlayer, magic);
        coef           = static_cast<int>(static_cast<float>(coef) + v);  // `fcvtzs` truncates toward zero
        ++cnt;
    }
    if (cnt > 1)
        coef /= cnt;  // `sdiv`
    return coef;
}

/** The skill's own element CSV (`Jn6BbR2P` -> `SkillMstBase+0x150`) as element NUMBERS: eight 0/1 fields,
 *  position i = element i+1 -- the same shape the equipment column `elementMaskOf` already parses. */
static std::vector<int> elementMaskFromCsv(const std::string& csv)
{
    std::vector<int> out;
    int idx       = 1;
    std::size_t p = 0;
    while (p <= csv.size() && idx <= 8)
    {
        const auto c          = csv.find(',', p);
        const std::string tok = csv.substr(p, c == std::string::npos ? std::string::npos : c - p);
        if (std::atoi(tok.c_str()) != 0)
            out.push_back(idx);
        ++idx;
        if (c == std::string::npos)
            break;
        p = c + 1;
    }
    return out;
}

// `BattleUnit::getActElemsCsv()` 0x1befbf4: types 1/3 MERGE the action's CSV over the base (equipment + buff
// add-elements), type 2 and others return the action CSV ALONE; a record LACKING the column keeps the base.
static std::vector<int> actElemMask(const std::vector<int>& base, const std::string& csv, bool haveCsv, int attackType)
{
    if (!haveCsv)
        return base;
    const std::vector<int> skill = elementMaskFromCsv(csv);
    if (attackType != 1 && attackType != 3)
        return skill;
    std::vector<int> out = base;
    for (int e : skill)
        if (std::find(out.begin(), out.end(), e) == out.end())
            out.push_back(e);
    std::sort(out.begin(), out.end());
    return out;
}

/** The equipment the passive getters read: `UnitView.equip`'s owned slots with a master row. Monsters have
 *  none (the guard stays here); the reader itself is shared -- BattlePassives.h's `equipForPassive(UnitView)`. */
static std::vector<EquipForPassive> equipForPassive(const BattleUnitState& u)
{
    if (u.enemy)
        return {};
    return equipForPassive(unitView(u.unitId));
}

// Calculation formula (0x1b277b0; `G5HbL0vM` on MonsterPartsMst+0x2e8) = <mode>:<base>,<a>[,<b>] -- mode 1 only
// (0x1b27954 split), base float 185.0 (0x1b27a98), a=5; single logf(M+5), dual logf(M/2+30), floor 0x1e2b694.
static long long monsterDamageOverride(long long dmg, const BattleUnitState& atk, const BattleUnitState& tgt)
{
    if (!tgt.enemy || tgt.damageFormula.empty())
        return dmg;
    const std::size_t colon = tgt.damageFormula.find(':');
    if (std::atoi(tgt.damageFormula.substr(0, colon).c_str()) != 1)
        return dmg;

    // the parameter CSV `<base>,<a>[,<b>]`; with no ':' the client's parameter list is empty and every
    // field takes its default (0x1b2799c sets the begin/end pair equal)
    std::vector<std::string> tok;
    if (colon != std::string::npos)
    {
        const std::string csv = tgt.damageFormula.substr(colon + 1);
        std::size_t pos       = 0;
        while (true)
        {
            const std::size_t comma = csv.find(',', pos);
            tok.push_back(csv.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos));
            if (comma == std::string::npos)
                break;
            pos = comma + 1;
        }
    }
    const float base = tok.empty() ? 185.0f : std::strtof(tok[0].c_str(), nullptr);
    const int a      = tok.size() > 1 ? std::atoi(tok[1].c_str()) : 5;

    const UnitView v = unitView(atk.unitId);
    float m          = 0.0f;
    bool anyHand     = false;
    for (std::size_t i = 0; i < v.equip.size() && i < 2; ++i)  // slots 1/2 = the two hands
        if (v.equip[i].item != nullptr && v.equip[i].owned)
        {
            m += static_cast<float>(v.equip[i].item->atk);
            anyHand = true;
        }
    if (!anyHand)
        return dmg;

    const bool dual = atk.passives.exist(14);
    int b           = 0;  // single-wield: the client never reads the third token
    if (dual)
    {
        m *= 0.5f;  // float32 halving (0x1b27a30), NOT integer division
        b = tok.size() > 2 ? std::atoi(tok[2].c_str()) : 25;
    }
    // (M + a) + b in float32, the client's own order; logf both sides, multiply in float32, floor
    const float f  = std::log((m + static_cast<float>(a)) + static_cast<float>(b)) / std::log(base);
    const auto out = static_cast<long long>(std::floor(static_cast<double>(static_cast<float>(dmg) * f)));
    printf(
        "BATTLEDMG: monster override (G5HbL0vM '%s') -- base %.1f a %d b %d, M %.1f%s, factor %.4f: "
        "%lld -> %lld\n",
        tgt.damageFormula.c_str(), static_cast<double>(base), a, b, static_cast<double>(m),
        dual ? " (dual-wield halved)" : "", static_cast<double>(f), dmg, out);
    return out;
}

// `BattleCalc::calcDamageResist` 0x1b29080/0x1b29e88 over one instance: the target's own resist lists against
// the action's damage type and element mask. Inputs the host cannot produce are named in the trace, not guessed.
static long long applyPostFormula(long long total,
                                  const BattleUnitState& atk,
                                  const BattleUnitState& tgt,
                                  const std::vector<int>& atkElems,
                                  int damageType,
                                  bool damageTypeKnown,
                                  int atkDmgUpPer,
                                  bool tgtGuards,
                                  const char* what)
{
    ResistInputs ri;
    ri.damage = total;
    if (damageTypeKnown)
    {
        if (damageType == 1)
            ri.attackerDmgTypes = {1};
        else if (damageType == 2)
            ri.attackerDmgTypes = {2};
        else if (damageType == 3)
            ri.attackerDmgTypes = {1, 2};
    }
    // `getActElemsCsv`'s shape is the 0/1 mask (element e at slot e-1); the host's masks are id lists.
    ri.attackerElems.assign(8, 0);
    for (int e : atkElems)
        if (e >= 1 && e <= 8)
            ri.attackerElems[static_cast<std::size_t>(e - 1)] = 1;
    ri.targetElemResist   = parseListInts(tgt.elemResist);
    ri.specialResist      = parseIdPercentList(tgt.damageResists);
    const ResistResult rr = damageCalcResist(ri);
    // The CUT list (0x1bac4bc -> 0x1b2be3c): `isGuard()` (+0x3ad) contributes the client's own 50 (0x32);
    // the host's flag is `BattleUnitState::guarding` -- set at the accepted guard, cleared at `initTurn`.
    std::vector<int> cuts;
    if (tgtGuards)
        cuts.push_back(50);
    const long long cut    = damageDecPer(rr.damage, cuts);
    const long long mapped = damageIncPer(cut, atkDmgUpPer);  // the attacker's buff 62 (0x1bac94c)
    if (!ri.targetElemResist.empty() || !ri.specialResist.empty() || mapped != total || rr.notZero)
        printf(
            "BATTLERESIST: %s %s (type %s, %zu element(s), resist list %zu) %lld -> %lld -> cut %lld -> "
            "dmgUp %lld%s%s\n",
            what, atk.name.c_str(), ri.attackerDmgTypes.empty() ? "unknown" : "known", atkElems.size(),
            ri.targetElemResist.size(), total, rr.damage, cut, mapped, rr.notZero ? " notZero->1" : "",
            rr.dispSize == 2 ? " disp2" : "");
    return mapped;
}

static void applyCoefficientFamily(DamageInputs& di,
                                   const BattleUnitBuffList& buffs,
                                   const BattleUnitPassiveList& passives,
                                   int skillId,
                                   int processType,
                                   int attackType,
                                   bool attackTypeKnown,
                                   bool isLb)
{
    if (isLb)
    {
        // the LB pair: `getLBCoefficientUp` reads buff 384 and only fires when `[+0x330] == 6` (exactly this
        // branch), so its token gate is the whole story here
        const int lbBuff   = buffs.coefficientUpGated(384, /*moraleForm=*/false, skillId, processType, attackType,
                                                      /*isLb=*/true, /*b2=*/false, attackTypeKnown);
        const int lbMora   = buffs.coefficientUpGated(5011, /*moraleForm=*/true, skillId, processType, attackType,
                                                      /*isLb=*/true, /*b2=*/false, attackTypeKnown);
        di.lbCoefficientUp = lbBuff;
        di.lbCoefficientUpByMorale = lbMora;
        printf("BATTLEDMG: the LB coefficient family -- buff 384 = %d, Morale 5011 = %d\n", lbBuff, lbMora);
        return;
    }
    const int passPer =
        passives.coefficientUp(skillId, processType, attackType, /*isLb=*/false, /*b2=*/false, attackTypeKnown);
    // ... and the buff half (id 219), token-gated -- plus the Morale pair (5010, the AND form), whose unknown
    // attack type refuses the whole term, which is the safe direction and what the reader's note says.
    const int buffPer        = buffs.coefficientUpGated(219, /*moraleForm=*/false, skillId, processType, attackType,
                                                        /*isLb=*/false, /*b2=*/false, attackTypeKnown);
    di.coefficientUpByMorale = buffs.coefficientUpGated(5010, /*moraleForm=*/true, skillId, processType, attackType,
                                                        /*isLb=*/false, /*b2=*/false, attackTypeKnown);
    di.coefficientUp         = passPer + buffPer;
    if (buffPer != 0)
        printf("BATTLEDMG: the coefficient family's buff half (id 219) = %d\n", buffPer);
    if (passPer != 0)
        printf(
            "BATTLEDMG: coefficientUp's passive half = %d (list 73, gated; the attack-type test runs only "
            "when the record carries one)\n",
            passPer);
}

static void applyLbDamageUpPer(DamageInputs& di,
                               const BattleUnitBuffList& buffs,
                               const BattleUnitPassiveList& passives,
                               bool isPlayer,
                               int cuedCmd,
                               int unitReserveCmd)
{
    // `getLbDamageUpPer` 0x1b28df8 sums three parts: the buff half (id 221), the passive third
    // (`getTotalParam(68,0,-1)`; caps read at 0x1a7cc24 and 0x1a7cc08 (0x270f)) plus the FIELD third -- rule unread.
    const int lbBuffPer  = std::max(-100, std::min(9999, buffs.lbDamageUpPer()));
    const int lbPassPer  = std::max(-100, std::min(300, passives.totalParam(0x44, 0, -1)));
    const int lbFieldPer = BattleFieldEffectList::shared().lbDmgUpPer(isPlayer);
    const int lbPer      = lbBuffPer + lbPassPer + lbFieldPer;
    if (lbPer == 0)
        return;
    printf(
        "BATTLEDMG: lbDamageUpPer -- buff %d + passive %d + field %d (the caps [-100,9999] and [-100,300] are "
        "the client's own)\n",
        lbBuffPer, lbPassPer, lbFieldPer);
    if (cuedCmd == 6)
    {
        di.lbDamageUpPer = lbPer;
        printf("BATTLEDMG: lbDamageUpPer %d applied -- the unit's cued reserve command is 6 (an LB action)\n", lbPer);
    }
    else
        printf(
            "BATTLEDMG: lbDamageUpPer %d is NOT applied -- the cued reserve command is %d (the unit's own "
            "`reserveCmd` field reads %d; the host's cue lives on `BattleActionIcons`, where the tile's LB "
            "writes it)\n",
            lbPer, cuedCmd, unitReserveCmd);
}

// The client's disease term: all four `getTotalUnit*` subtract 10 from the percent pile while bad state 7 is
// present (Atk 0x1bd4fa0, Def 0x1bd53f0, Intl 0x1bd57ec, Mnd 0x1bd5bb4).
static float badStatePer(const BattleUnitState& u)
{
    return u.hasBadState(7) ? -10.0f : 0.0f;
}

// The four bases the stat total reads: a broken monster with a break row uses its `MonsterPartsBreakMst`
// values (`MonsterUnit::getAtk` 0x1b65f74); everything else uses the normal base.
static long long statBase(const BattleUnitState& u, int which)
{
    const bool b = u.broken && u.hasBreak;
    switch (which)
    {
    case 0:
        return b ? u.breakAtk : u.atkBase;
    case 1:
        return b ? u.breakDef : u.defBase;
    case 2:
        return b ? u.breakMag : u.magBase;
    default:
        return b ? u.breakSpr : u.sprBase;
    }
}

// The two viewing probes: `PROBE_BREAK` marks every enemy broken (the break passives + a loaded break row);
// `PROBE_BADSTATE=P1,7;E1,7` fills the client's bad-state list, the only consumer being disease's -10.
static void applyBattleProbes(BattleState& st)
{
    if (const char* e = std::getenv("PROBE_BADSTATE"))
    {
        const std::string s(e);
        std::size_t pos = 0;
        while (pos < s.size())
        {
            const std::size_t semi  = s.find(';', pos);
            const std::string item  = s.substr(pos, semi == std::string::npos ? std::string::npos : semi - pos);
            const std::size_t comma = item.find(',');
            if (item.size() >= 4 && (item[0] == 'P' || item[0] == 'E') && comma != std::string::npos)
            {
                const int slot     = std::atoi(item.substr(1, comma - 1).c_str());
                const int id       = std::atoi(item.substr(comma + 1).c_str());
                BattleUnitState* u = item[0] == 'E' ? st.enemySlot(slot) : st.playerSlot(slot);
                if (u != nullptr)
                {
                    u->badStates.push_back(id);
                    printf("BATTLE: PROBE_BADSTATE -> %c%d bad state %d\n", item[0], slot, id);
                }
            }
            if (semi == std::string::npos)
                break;
            pos = semi + 1;
        }
    }
    if (std::getenv("PROBE_BREAK") != nullptr)
        for (BattleUnitState& u : st.enemiesRef())
        {
            u.broken = true;
            printf("BATTLE: PROBE_BREAK -> enemy slot %d broken; break row %s\n", u.slot,
                   u.hasBreak ? "loaded" : "MISSING (normal stats stand)");
        }
}

static float invokeScale()
{
    if (const char* v = std::getenv("PROBE_EFFECT_SCALE"))
    {
        const float pct = static_cast<float>(std::atof(v));
        if (pct > 0.0f)
            return pct / 100.0f;
    }
    return 1.0f;
}

static InvokeRecord parseInvoke()
{
    InvokeRecord r;
    const char* p = std::getenv("PROBE_INVOKE");
    if (!p || !*p)
        return r;
    std::vector<std::string> f;
    std::string cur;
    for (const char* c = p;; ++c)
    {
        if (*c == ',' || *c == '\0')
        {
            f.push_back(cur);
            cur.clear();
            if (*c == '\0')
                break;
        }
        else
        {
            cur.push_back(*c);
        }
    }
    if (f.size() != 8)
    {
        printf("PROBE_INVOKE: expected 8 comma-separated fields, got %d -- ignoring\n", (int)f.size());
        fflush(stdout);
        return r;
    }
    r.frameOffset = std::atoi(f[0].c_str());
    r.suppressed  = (f[1] == "none");
    r.effectId    = r.suppressed ? 0 : std::atoi(f[1].c_str());
    r.effectIdSub = std::atoi(f[2].c_str());
    r.unused      = std::atoi(f[3].c_str());
    r.anchorX     = std::atoi(f[4].c_str());
    r.anchorY     = std::atoi(f[5].c_str());
    r.offsetX     = std::atoi(f[6].c_str());
    r.offsetY     = std::atoi(f[7].c_str());
    r.valid       = true;
    return r;
}

static int maxFrames(bool ui)
{
    if (const char* v = std::getenv("PROBE_FRAMES"))
        return std::atoi(v);
    if (liveMode())
        return 1000000000;  // until the window is closed
    // UI mode is meant to be watchable/clickable in a real window: ~10 min at 60fps. The effect
    // probe keeps its short deterministic run (the acceptance gate advances a fixed frame count).
    return ui ? 36000 : 150;
}

// ---- the press SE: GameScene::playOkSe 0x1e7c5c8 -> playOk 0x1f1ab68 -> playBuiltInSe 0x1f1ac64, whose int
// IS the cue id in `Builtin.acb` (0x2f6cd3f; version-independent, 0 ok 1 no; touchEnded 0x1e5e2c8).
static std::string seDir()
{
    static const std::string d = [] {
        const char* e = std::getenv("PROBE_SE_DIR");
        return e && *e ? std::string(e) : res::dir("audio/apk_se");
    }();
    return d;
}

// `cue` empty = the cue is not sourced yet; the recovered route is still printed, and nothing is faked.
// Declared in MainScene.h: the battle UI's cued-command change is its second consumer (cue 86).
ax::AudioId playRecoveredSe(const char* button, const char* cue, const char* chain)
{
    const char* env     = std::getenv("PROBE_SE");
    const std::string f = (env && *env) ? std::string(env)
                                        : (cue && *cue ? res::file(seDir(), std::string(cue) + ".ogg") : std::string());
    if (!f.empty() && FileUtils::getInstance()->isFileExist(f))
    {
        const float gain     = masterVolume() * otherGain() * seGain(cue);
        const ax::AudioId id = ax::AudioEngine::play2d(f, false, gain);
        printf("SE:     %-18s %-24s %s  -> %s (volume %.2f = master %.2f x others %.2f x cue %.2f)\n", button, cue,
               chain, f.c_str(), gain, masterVolume(), otherGain(), seGain(cue));
        return id;
    }
    printf("SE:     %-18s %-24s %s  -> %s\n", button, cue && *cue ? cue : "(no cue)", chain,
           f.empty() ? "not sourced" : (f + " not found").c_str());
    return ax::AudioEngine::INVALID_AUDIO_ID;
}

void stopRecoveredSe(ax::AudioId id)
{
    if (id != ax::AudioEngine::INVALID_AUDIO_ID)
        ax::AudioEngine::stop(id);
}

// The decide SE, read at the branch: MissionBattleManager::touchEndedChild 0x1afabbc tests the touched element's
// reserve command -- 6 (the limit burst) takes `mov w1, #0x2d` at 0x1afb0fc, every other decide #0x2a at 0x1afb514.
void playBattleDecideSe(int reserveCmd)
{
    if (reserveCmd == 6)
        playRecoveredSe("battle decide", "se_battle_limitopen_1",
                        "MissionBattleManager::touchEndedChild 0x1afabbc -> playSystemSe(0x2d) [LB crystal]");
    else
        playRecoveredSe("battle decide", "se_battle_decide_1",
                        "MissionBattleManager::touchEndedChild 0x1afabbc -> playSystemSe(0x2a) [decide]");
}

// ---- title-family background: `TitleScene::setTitle`'s custom branch draws the MST image through
// createGameSpriteByImage(..., `ffbe_bg`) (0x1e58f2c, overload 0x1a4624c), so the `ffbe_bg` row positions it.
static ax::Node* addTitleBackground(UiScene* ui, const std::string& imagePath, bool fade)
{
    const auto rect = ui->resolveRowRect("ffbe_bg", {});
    if (!rect)
        return nullptr;
    auto* bg = Sprite::create(imagePath);
    if (!bg)
        return nullptr;
    // The client puts the node at the row's TOP-LEFT (`Vec2::ANCHOR_TOP_LEFT`); `placeNode` does the flip.
    layout::placeNode(bg, ui->frame(), rect->topLeft(), layout::drawnSize(bg), {0.0f, 1.0f});
    // The FADE belongs to the title only: `setTitle` fades the background in (this+0x5e8), while
    // `TitleUtils::setLayoutBackground` 0x1a1c450 draws `ffbe_bg` unconditionally -- replaying it washed every menu.
    if (fade)
    {
        bg->setOpacity(0);
        bg->runAction(FadeIn::create(1.0f));
    }
    ui->addChild(bg, -1);  // behind every layout row
    const ax::Vec2 top = layout::toScenePoint(rect->topLeft(), ui->frame());
    printf(
        "TITLEBG: '%s' at the `ffbe_bg` row's top-left (%.0f,%.0f), ANCHOR_TOP_LEFT, %s "
        "[createGameSpriteByImage 0x1a4624c]\n",
        imagePath.c_str(), top.x, top.y,
        fade ? "setOpacity(0) + FadeIn(1.0)" : "drawn immediately (setLayoutBackground, no fade)");
    return bg;
}

// The TitleInfoScene overlay, when open. One at a time; the client pushes a scene, this host stacks a node.
static UiScene* s_titleInfoUi = nullptr;
// The title's chosen background PERSISTS into the menu screens it opens (user decision): set by
// `makeTitleUi()` from `PROBE_TITLE_VARIANT`, read by `makeTitleInfoUi()` -- a deliberate departure.
static bool s_titleWhiteField = true;
// The MST-driven background image (`F_DEFINE_MST ENABLE_TITLE_CUSTOM_BG`), so the info screen can draw the
// SAME art at the SAME rect instead of re-deriving it.
static std::string s_titleBgPath;
static UiScene* makeTitleInfoUi(UiScene* title);
static void closeTitleInfo(UiScene* title);

// Tag 100 -> `getGameScene(6)` -> TitleInfoScene, an OVERLAY: `initialize` (0x25975dc) loads
// `layout/title/layout_title_info` AND `layout_title` on layers 0/1 (0x2598710), so the title stays underneath.
static void openTitleInfo(UiScene* title)
{
    if (s_titleInfoUi || !title)
        return;
    UiScene* info = makeTitleInfoUi(title);
    if (!info)
        return;
    if (Node* parent = title->getParent())
    {
        info->setLocalZOrder(title->getLocalZOrder() + 10);
        parent->addChild(info);
    }
    s_titleInfoUi = info;
    // The client CHANGES SCENE, so the title is not on screen at all -- no buttons, no logo, no version
    // label. The one thing that survives is the `ffbe_bg` key art.
    title->setVisible(false);
    title->setInputEnabled(false);
    printf("TITLEINFO: opened (TitleInfoScene, id 6) - the title is hidden underneath\n");
    fflush(stdout);
}

static void closeTitleInfo(UiScene* title)
{
    if (!s_titleInfoUi)
        return;
    s_titleInfoUi->removeFromParent();
    s_titleInfoUi = nullptr;
    if (title)
    {
        title->setVisible(true);
        title->setInputEnabled(true);
    }
    printf("TITLEINFO: closed -> back to the title (tag -2000 -> TitleInfoScene::backScene)\n");
    fflush(stdout);
}

// ---- file-scope state used by both lines -- hoisted out of the 2.x guard on purpose: their uses sit
// outside it, and a guarded declaration with an unguarded use breaks the build.
static bool s_playMode = false;  // PROBE_MODE=play. FILE-SCOPE, not a member: the title's
                                 // `onActivate` lambda lives in the free `makeTitleUi()` and
                                 // cannot see a MainScene member.
static float kPlayHold = 0.0f;   // 0 = WAIT FOR A CLICK (the default; see the advance below)

// Unit-route transition times from the binary: scrim fade +0x39c = 0.2 s (BaseScene ctor);
// push delay +0x458 = 0.1 s (pushScene 0x1e7b314); pop delay +0x3da3d70a = 0.08 s (popScene 0x1e7b398).
static constexpr float kUnitScrimFade      = 0.200f;
static constexpr float kUnitMenuOpenDelay  = 0.100f;
static constexpr float kUnitMenuCloseDelay = 0.080f;

// ---- the home screen's one builder, OUTSIDE both line guards. `UiScreenRouter` owns the top-level screens;
// these two adapters keep the existing layout builders while routing Title/Home/Vortex/UnitTop through it.
MainScene::ProbeDrive& MainScene::probeDrive()
{
    if (_probeDrive == nullptr)
        _probeDrive = std::make_unique<ProbeDrive>();
    return *_probeDrive;
}

struct MainScene::RouterScreen : public UiScreen
{
    MainScene* _owner;
    RouteScreen _kind;
    bool _showIntro;
    bool _startBgm;
    UiScene* _ui    = nullptr;
    ax::Node* _flow = nullptr;
    std::unique_ptr<UnitTopScreen> _unitTopScreen;
    std::unique_ptr<GachaTopScreen> _gachaTopScreen;  // RouteScreen::Gacha: GachaTopScene (700)
    std::unique_ptr<GachaDetailScreen>
        _gachaDetailScreen;  // RouteScreen::GachaDetail: base detail (no client scene id)
    std::unique_ptr<GachaConfirmScreen>
        _gachaConfirmOverlay;                 // the MODAL confirm over Detail (gacha-polish); open/close add/remove it
    UiSlotHost* _gachaConfirmHost = nullptr;  // the rack pointer, stable for the route's lifetime
    bool _pendingConfirmClose     = false;    // Back requested inside the modal's callback: defer to tick()
    std::unique_ptr<GachaEffectScreen> _gachaEffectScreen;    // RouteScreen::GachaEffect: GachaEffectScene (703), §2f
    std::unique_ptr<GachaUnitGetScreen> _gachaUnitGetScreen;  // RouteScreen::GachaUnitGet: UnitGetScene reveal, §2g
    std::unique_ptr<UnitMenuScreen> _unitMenuScreen;          // the pushed submenu, when open
    std::unique_ptr<UnitDetailScreen> _unitDetailScreen;      // the pushed detail page, when open
    UiSlotHost* _unitMenuHost = nullptr;
    // Unit-route transitions: menu open/close are fixed-delay cuts; detail open/back are the client's
    // changeScene scrim (layer-107 black rect, 0.2 s in/out, swap under full cover). Not a per-slot fade.
    enum class ScrimPhase
    {
        None,
        In,
        Countdown,
        Out
    };
    ScrimPhase _scrimPhase = ScrimPhase::None;
    bool _scrimToDetail    = false;    // true = menu->detail; false = detail back to a fresh UnitTop
    float _scrimElapsed    = 0.0f;     // seconds accumulated in the current In/Out phase
    int _scrimCounter      = 0;        // the client's +0x55c gate counter
    ax::Node* _scrim       = nullptr;  // the layer-107 rect, created on demand
    // The menu open delay (pushScene 0x1e7b314 arms DelayTime +0x458 = 0.1 s when zero): the request is
    // stored at press; tick() builds the menu once the delay has run.
    bool _pendingScrimCut  = false;  // scrim allocation failed: cut on the next tick, never inside a callback
    bool _pendingMenuOpen  = false;
    float _menuOpenElapsed = 0.0f;
    int _menuSlot          = -1;
    UnitView _menuView;
    bool _menuLeader = false;
    layout::LayoutRect _menuStandRect;
    int _menuDeckNo = -1;
    // Menu close delay (popScene 0x1e7b398: DelayTime +0x458 = 0.08 s): cancel SE at press, then a 0.08 s
    // wait and an immediate unfaded pop -- no scrim, the page beneath stays.
    bool _pendingMenuClose  = false;
    float _menuCloseElapsed = 0.0f;
    // PROBE_TOUCH drive state lives on MainScene::probeDrive() (survives route changes, §2h).
    bool _allowInput      = true;
    bool _introOpen       = false;
    ax::Node* _introPages = nullptr;

    RouterScreen(MainScene* owner, RouteScreen kind, bool showIntro, bool startBgm)
        : _owner(owner), _kind(kind), _showIntro(showIntro), _startBgm(startBgm)
    {}

    const char* debugName() const override
    {
        switch (_kind)
        {
        case RouteScreen::Title:
            return "title";
        case RouteScreen::Home:
            return "home";
        case RouteScreen::Vortex:
            return "vortex";
        case RouteScreen::UnitTop:
            return "unit-top";
        case RouteScreen::Gacha:
            return "gacha";
        case RouteScreen::GachaDetail:
            return "gacha-detail";
        case RouteScreen::GachaEffect:
            return "gacha-effect";
        case RouteScreen::GachaUnitGet:
            return "gacha-unitget";
        }
        return "route";
    }
    int sceneId() const override
    {
        switch (_kind)
        {
        case RouteScreen::Title:
            return 4;
        case RouteScreen::Home:
            return 100;
        case RouteScreen::Vortex:
            return 601;
        case RouteScreen::UnitTop:
            return 200;
        case RouteScreen::Gacha:
            return 700;
        case RouteScreen::GachaDetail:
            return 0;  // no client scene id; host probe-local (§2d.1)
        case RouteScreen::GachaEffect:
            return 703;  // GachaEffectScene (§2a/§2f)
        case RouteScreen::GachaUnitGet:
            return 0;  // no client scene id; host probe-local (§2g.1)
        }
        return 0;
    }

    void build(UiSlotHost& host) override
    {
        // Top-level routes compose chrome on the shared rack (Home/Title/UnitTop) or own an inner rack
        // (Vortex); GateScene::onSceneVisible 0x2199648 slides the shared bar out.
        if (_kind == RouteScreen::Vortex)
        {
            host.chrome().clearTicker();
            host.chrome().slideOutHeader();
            host.chrome().slideOutFooter();
        }
        else if (_kind == RouteScreen::UnitTop || _kind == RouteScreen::Gacha || _kind == RouteScreen::GachaDetail)
        {
            // UnitTop/Gacha update the existing shared header/footer (setHeader/update + setFooter) rather than
            // rebuilding them; all that leaves Home here is the ticker.
            host.chrome().clearTicker();
        }
        else
        {
            host.chrome().clearHeader();
            host.chrome().clearFooter();
            host.chrome().clearTicker();
        }
        // A top-level screen paints in the work band so the router's slide moves the page; Home and UnitTop
        // keep their ground in slot 1 (client base layer, outside the 2..98 slide band); Vortex owns its rack.
        ax::Node* layer = host.slot(3);
        switch (_kind)
        {
        case RouteScreen::Title:
            s_titleLeaving = false;
            _ui            = makeTitleUi(_owner);
            if (_ui != nullptr)
            {
                layer->addChild(_ui);
                _ui->useInputSurface(_owner->_input.get());
                _owner->_input->setInitialized(true);
                _owner->_ui = _ui;
                startTitleBgm();
            }
            break;
        case RouteScreen::Home:
            _ui = _owner->buildHomeInto(host, _startBgm);
            if (_ui != nullptr)
            {
                _ui->useInputSurface(_owner->_input.get());
                _owner->_input->setInitialized(true);
            }
            if (_ui != nullptr && _showIntro && intro::shouldShow())
            {
                UiScene* home = _ui;
                if (ax::Node* pages = intro::makePages([this, home]() {
                    intro::markSeen();
                    _introOpen  = false;
                    _introPages = nullptr;
                    if (_allowInput)
                        setInputEnabled(true);
                }))
                {
                    _introOpen  = true;
                    _introPages = pages;
                    home->setInputEnabled(false);
                    if (UiScene* h = host.chrome().header())
                        h->setInputEnabled(false);
                    if (UiScene* f = host.chrome().footer())
                        f->setInputEnabled(false);
                    _owner->addChild(pages, 1500);
                }
            }
            break;
        case RouteScreen::Vortex:
            _flow = makeVortexFlow([owner = _owner]() { owner->returnFromVortex(); }, [owner = _owner]() {
                g_battleCaller = "vortex";
                owner->requestSceneMode("battle");
            });
            if (_flow != nullptr)
            {
                layer->addChild(_flow);
                _owner->_vortex = _flow;
                _owner->_input->setInitialized(false);
                startVortexBgm();
            }
            break;
        case RouteScreen::UnitTop:
            buildUnitTop(host);
            _owner->_input->setInitialized(true);
            break;
        case RouteScreen::Gacha:
            buildGachaRoute(host);
            _owner->_input->setInitialized(true);
            break;
        case RouteScreen::GachaDetail:
            buildGachaDetailRoute(host);
            _owner->_input->setInitialized(true);
            break;
        case RouteScreen::GachaEffect:
            buildGachaEffectRoute(host);
            _owner->_input->setInitialized(true);
            break;
        case RouteScreen::GachaUnitGet:
            buildGachaUnitGetRoute(host);
            _owner->_input->setInitialized(true);
            break;
        }
    }

    void teardown(UiSlotHost& host) override
    {
        // Mid-scrim teardown: the cover goes with the route (the client's change takes the scrim with the
        // outgoing scene); slot 107 is left empty and the machine resets.
        _scrim = nullptr;
        host.clearSlot(107);
        _scrimPhase   = ScrimPhase::None;
        _scrimElapsed = 0.0f;
        _scrimCounter = 0;
        if (_unitDetailScreen != nullptr && _unitMenuHost != nullptr)
        {
            _unitDetailScreen->teardown(*_unitMenuHost);
            _unitDetailScreen.reset();
        }
        if (_unitMenuScreen != nullptr && _unitMenuHost != nullptr)
        {
            _unitMenuScreen->teardown(*_unitMenuHost);
            _unitMenuScreen.reset();
            _unitMenuHost = nullptr;
        }
        if (_unitTopScreen != nullptr)
        {
            _unitTopScreen->teardown(host);
            _unitTopScreen.reset();
        }
        if (_gachaTopScreen != nullptr)
        {
            _gachaTopScreen->teardown(host);
            _gachaTopScreen.reset();
        }
        if (_gachaDetailScreen != nullptr)
        {
            _gachaDetailScreen->teardown(host);
            _gachaDetailScreen.reset();
        }
        if (_gachaConfirmOverlay != nullptr)
        {
            _gachaConfirmOverlay->teardown(host);
            _gachaConfirmOverlay.reset();
        }
        _pendingConfirmClose = false;
        if (_gachaEffectScreen != nullptr)
        {
            _gachaEffectScreen->teardown(host);
            _gachaEffectScreen.reset();
        }
        if (_gachaUnitGetScreen != nullptr)
        {
            _gachaUnitGetScreen->teardown(host);
            _gachaUnitGetScreen.reset();
        }
        if (_kind == RouteScreen::UnitTop && _owner->_unitTop == host.peek(3))
            _owner->_unitTop = nullptr;
        if (_introPages != nullptr)
        {
            _introPages->removeFromParent();
            _introPages = nullptr;
        }
        if (_kind == RouteScreen::Title && s_titleInfoUi != nullptr)
        {
            s_titleInfoUi->removeFromParent();
            s_titleInfoUi = nullptr;
        }
        if (_ui != nullptr)
        {
            _ui->removeFromParent();
            if (_owner->_ui == _ui)
                _owner->_ui = nullptr;
            _ui = nullptr;
        }
        if (_flow != nullptr)
        {
            ax::Node* flow = _flow;
            _flow          = nullptr;
            if (_owner->_vortex == flow)
                _owner->_vortex = nullptr;
            if (_owner->_unitTop == flow)
                _owner->_unitTop = nullptr;
            flow->removeFromParent();
        }
        _introOpen        = false;
        _allowInput       = true;
        _pendingScrimCut  = false;
        _pendingMenuOpen  = false;  // a route swap cancels any pending menu open/close with it
        _menuOpenElapsed  = 0.0f;
        _pendingMenuClose = false;
        _menuCloseElapsed = 0.0f;
    }

    UiSlideFlags slideFlags() const override
    {
        switch (_kind)
        {
        case RouteScreen::Home:
            // HomeScene::onSceneVisible 0x1e4b40c writes strh wzr, +0x450: no outgoing work/sub-header slide
            // (the router's per-slot 20-step fade applies instead).
            return {false, false};
        case RouteScreen::UnitTop:
            // UnitTopScene::onSceneVisible 0x26e77f8 writes 0x101 (+0x450/+0x451): work band from the right
            // and the sub-header pair from the left, over the static ground.
            return {true, true};
        case RouteScreen::Vortex:
            // GateScene::onSceneVisible 0x2199668 writes 0x101 (+0x450/+0x451).
            return {true, true};
        case RouteScreen::Title:
            return {true, true};
        }
        return {true, true};
    }

    void setInputEnabled(bool on) override
    {
        _allowInput          = on;
        const bool effective = on && !(_kind == RouteScreen::Home && _introOpen);
        // gacha-polish: while the confirm modal is open it owns the input; Detail and the footer stay gated.
        const bool modalOpen = _gachaConfirmOverlay != nullptr || _pendingConfirmClose;
        if (_owner->_router != nullptr)
        {
            UiChrome& chrome = _owner->_router->host().chrome();
            if (chrome.header() != nullptr)
                chrome.header()->setInputEnabled(effective);
            if (chrome.footer() != nullptr)
                chrome.footer()->setInputEnabled(effective && !modalOpen);
        }
        if (_kind == RouteScreen::Home)
        {
            if (_ui != nullptr)
                _ui->setInputEnabled(effective);
            return;
        }
        if (_ui != nullptr)
            _ui->setInputEnabled(on);
        if (_unitTopScreen != nullptr)
            _unitTopScreen->setInputEnabled(effective);
        if (_gachaTopScreen != nullptr)
            _gachaTopScreen->setInputEnabled(effective);
        if (_gachaDetailScreen != nullptr)
            _gachaDetailScreen->setInputEnabled(effective && !modalOpen);
        if (_gachaConfirmOverlay != nullptr)
            _gachaConfirmOverlay->setInputEnabled(effective);
        if (_gachaEffectScreen != nullptr)
            _gachaEffectScreen->setInputEnabled(effective);
        if (_gachaUnitGetScreen != nullptr)
            _gachaUnitGetScreen->setInputEnabled(effective);
        if (_unitDetailScreen != nullptr)
            _unitDetailScreen->setInputEnabled(on);
        if (_flow != nullptr)
            setSceneInputRecursive(_flow, on);
    }

    // RouteScreen::Gacha: load the fixture app-side and show GachaTopScreen (700); absence is content.missing.
    void buildGachaRoute(UiSlotHost& host)
    {
        gacha::GachaBannerList banners;
        std::string err;
        const std::string fixturePath = envStr("PROBE_GACHA_FIXTURE", hostDir() + "/gacha/banner_fixture.tsv");
        if (!gacha::loadGachaFixture(fixturePath, banners, err))
        {
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("gacha fixture: %s", err.c_str()),
                       {{"logical", fixturePath}, {"kind", "gacha_fixture"}});
        }
        else
        {
            int shipped = 0, authored = 0, mixed = 0;
            for (const gacha::GachaBannerRow& r : banners.rows)
            {
                if (r.provenance == gacha::Provenance::Shipped)
                    ++shipped;
                else if (r.provenance == gacha::Provenance::Authored)
                    ++authored;
                else
                    ++mixed;
            }
            logx::emit(logx::Cat::Ui, logx::Level::Info, "ui.gacha.fixture", "gacha fixture loaded",
                       {{"rows", std::to_string(banners.rows.size())},
                        {"shipped", std::to_string(shipped)},
                        {"authored", std::to_string(authored)},
                        {"mixed", std::to_string(mixed)},
                        {"source", fixturePath}});
        }
        const int firstBannerId  = banners.rows.empty() ? 0 : banners.rows.front().gachaId;
        gacha::GachaTab entryTab = gacha::GachaTab::Default;
        for (const gacha::GachaBannerRow& r : banners.rows)
        {
            if (r.gachaId != firstBannerId)
                continue;
            const gacha::GachaMstMirror mst{r.type};
            entryTab = mst.isFreeType()       ? gacha::GachaTab::Free
                       : mst.isExchangeType() ? gacha::GachaTab::Exchange
                       : mst.isLimitedType()  ? gacha::GachaTab::Limited
                                              : gacha::GachaTab::Default;
            break;
        }
        _gachaTopScreen = std::make_unique<GachaTopScreen>(std::move(banners));
        _gachaTopScreen->setSelectedBannerId(firstBannerId);
        _gachaTopScreen->setTab(entryTab);
        _gachaTopScreen->onBack       = [owner = _owner]() { owner->routeTo(RouteScreen::Home, true); };
        _gachaTopScreen->onOpenDetail = [owner = _owner](int) { owner->gachaFlowOpenDetail(); };
        _gachaTopScreen->build(host);
        if (UiScene* g = _gachaTopScreen->ui())
            g->useInputSurface(_owner->_input.get());
    }

    // RouteScreen::GachaDetail (§2d/§2h): the base detail screen from fixture ROW 0; the summon tap
    // routes to Confirm, back to Gacha; the rates panel stays the U-19 gap.
    void buildGachaDetailRoute(UiSlotHost& host)
    {
        gacha::GachaBannerList banners;
        std::string err;
        const std::string fixturePath = envStr("PROBE_GACHA_FIXTURE", hostDir() + "/gacha/banner_fixture.tsv");
        if (!gacha::loadGachaFixture(fixturePath, banners, err) || banners.rows.empty())
        {
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("gacha detail fixture: %s", err.c_str()),
                       {{"logical", fixturePath}, {"kind", "gacha_fixture"}});
            return;
        }
        const gacha::GachaBannerRow row    = banners.rows.front();  // §2d: row 0, gachaId 1 / detailId 10011
        _gachaDetailScreen                 = std::make_unique<GachaDetailScreen>(row);
        _gachaDetailScreen->onBack         = [owner = _owner]() { owner->routeTo(RouteScreen::Gacha, true); };
        _gachaDetailScreen->onSingleSummon = [owner = _owner](int gachaId) { owner->gachaFlowOpenConfirm(gachaId); };
        _gachaDetailScreen->build(host);
        _gachaConfirmHost = &host;  // gacha-polish: the rack the confirm modal rides (stable for the route)
        if (UiScene* g = _gachaDetailScreen->ui())
            g->useInputSurface(_owner->_input.get());
    }

    // gacha-polish: the client's GachaDetailScene::touchEnded 0xa pushScene(confirm, false) -- an unanimated
    // MODAL over the live Detail. Detail keeps ground/banner/moogle/chrome; its input is gated while open.
    bool openGachaConfirm(int gachaId)
    {
        if (_kind != RouteScreen::GachaDetail || _gachaConfirmOverlay != nullptr || _pendingConfirmClose ||
            _gachaConfirmHost == nullptr || _gachaDetailScreen == nullptr)
            return false;
        gacha::GachaFlow& flow = _owner->gachaFlow();
        if (!flow.hasRow)
            return false;
        _gachaConfirmOverlay = std::make_unique<GachaConfirmScreen>(flow.row);
        _gachaConfirmOverlay->setOverlay(true);
        MainScene* owner                = _owner;
        _gachaConfirmOverlay->onBack    = [this] { requestGachaConfirmClose(); };
        _gachaConfirmOverlay->onConfirm = [owner](int gachaId) { owner->gachaFlowPull(gachaId); };
        _gachaConfirmOverlay->build(*_gachaConfirmHost);
        _gachaConfirmOverlay->setInputEnabled(true);
        _gachaDetailScreen->setInputEnabled(false);
        if (UiScene* f = _gachaConfirmHost->chrome().footer())
            f->setInputEnabled(false);  // the footer rides Detail's chrome: unchanged visually, inert here
        return true;
    }

    // Back -2000 -> backScene popScene(false, true): unanimated. The request arrives inside the modal's own
    // callback, so the teardown is deferred to tick() (the unit-menu rule).
    void requestGachaConfirmClose()
    {
        if (_pendingConfirmClose || _gachaConfirmOverlay == nullptr)
            return;
        _pendingConfirmClose = true;
        _gachaConfirmOverlay->setInputEnabled(false);
    }

    void finishGachaConfirmClose()
    {
        if (_gachaConfirmOverlay == nullptr || _gachaConfirmHost == nullptr)
            return;
        _gachaConfirmOverlay->teardown(*_gachaConfirmHost);
        _gachaConfirmOverlay.reset();
        if (_gachaDetailScreen != nullptr)
            _gachaDetailScreen->setInputEnabled(true);
        if (UiScene* f = _gachaConfirmHost->chrome().footer())
            f->setInputEnabled(true);
    }

    // RouteScreen::GachaEffect (§2f/§2h): scene 703; params from the session's report when a pull ran
    // (patternId/draws/isGetUnit), else the locked env probe defaults. The flow arms route on.
    void buildGachaEffectRoute(UiSlotHost& host)
    {
        GachaEffectParams params;
        gacha::GachaFlow& flow = _owner->gachaFlow();
        if (flow.hasReport)
        {
            params.gachaId     = flow.row.gachaId;
            params.patternId   = flow.report.effectPatternId;
            params.resultCount = flow.report.draws;
            params.isGetUnit   = !flow.report.awards.empty();
        }
        else
        {
            params.patternId = std::atoi(envStr("PROBE_GACHA_PATTERN", "1").c_str());
        }
        _gachaEffectScreen            = std::make_unique<GachaEffectScreen>(params);
        _gachaEffectScreen->onUnitGet = [owner = _owner]() {
            gacha::GachaFlow& f = owner->gachaFlow();
            int unitId          = 0;
            int rarity          = 1;
            bool isNew          = false;
            if (f.hasReport && !f.report.awards.empty())
            {
                unitId = f.report.awards[0].masterId;
                rarity = f.report.awards[0].grantedRarity;
                for (int id : f.report.newIds)
                    if (id == unitId)
                        isNew = true;
            }
            printf("GACHA_FLOW: effect -> unitget unit=%d rare=%d new=%d\n", unitId, rarity, isNew ? 1 : 0);
            fflush(stdout);
            owner->routeTo(RouteScreen::GachaUnitGet, true);
        };
        _gachaEffectScreen->onFinished = [owner = _owner]() {
            printf("GACHA_FLOW: effect -> detail\n");
            fflush(stdout);
            owner->routeTo(RouteScreen::GachaDetail, true);
        };
        _gachaEffectScreen->build(host);
        if (UiScene* g = _gachaEffectScreen->ui())
            g->useInputSurface(_owner->_input.get());
    }

    // RouteScreen::GachaUnitGet (§2g/§2h): chromeless reveal; params from the session's report when a
    // pull ran (award 0), else the locked env probe defaults. The flow exits route to Detail.
    void buildGachaUnitGetRoute(UiSlotHost& host)
    {
        GachaUnitGetParams params;
        gacha::GachaFlow& flow = _owner->gachaFlow();
        if (flow.hasReport && !flow.report.awards.empty())
        {
            params.unitId = flow.report.awards[0].masterId;
            params.rarity = flow.report.awards[0].grantedRarity;
            for (int id : flow.report.newIds)
                if (id == params.unitId)
                    params.isNew = true;
        }
        else
        {
            params.unitId = std::atoi(envStr("PROBE_GACHA_UNIT", "100000901").c_str());
            params.rarity = std::atoi(envStr("PROBE_GACHA_UNIT_RARITY", "1").c_str());
            params.isNew  = envStr("PROBE_GACHA_UNIT_NEW", "1") == "1";
        }
        _gachaUnitGetScreen            = std::make_unique<GachaUnitGetScreen>(params);
        _gachaUnitGetScreen->onNewUnit = [owner = _owner](int) {
            printf("GACHA_FLOW: unitget -> detail (new unit gap)\n");
            fflush(stdout);
            owner->routeTo(RouteScreen::GachaDetail, true);
        };
        _gachaUnitGetScreen->onExit = [owner = _owner]() {
            printf("GACHA_FLOW: unitget -> detail\n");
            fflush(stdout);
            owner->routeTo(RouteScreen::GachaDetail, true);
        };
        _gachaUnitGetScreen->build(host);
        if (UiScene* g = _gachaUnitGetScreen->ui())
            g->useInputSurface(_owner->_input.get());
    }

    // The effect screen's own Effekseer pass: MainScene::visit wraps Scene::visit with it (§2f).
    void beginEffectPass(const ax::SceneRenderState& state, float globalZOrder)
    {
        if (_gachaEffectScreen != nullptr)
            _gachaEffectScreen->beginPass(state, globalZOrder);
    }
    void endEffectPass(const ax::SceneRenderState& state, float globalZOrder)
    {
        if (_gachaEffectScreen != nullptr)
            _gachaEffectScreen->endPass(state, globalZOrder);
    }

    // The route's one Manage Party builder: build() entry AND the detail-back swap, which rebuilds a FRESH
    // UnitTop (changeSceneWithSceneID(200) constructs a new scene; the old one died with the menu push).
    void buildUnitTop(UiSlotHost& host)
    {
        int deckNo             = -1;
        auto slots             = resolveUnitTopSlots(deckNo);
        _unitTopScreen         = std::make_unique<UnitTopScreen>(std::move(slots), deckNo, unitTopMixAutoVisible());
        _unitTopScreen->onBack = [owner = _owner]() { owner->returnHomeFromUnitTop(); };
        _unitTopScreen->build(host);
        _unitMenuHost                  = &host;
        _unitTopScreen->onOpenUnitMenu = [this, deckNo](int slot, const UnitView& view, bool leader,
                                                        layout::LayoutRect standRect) {
            requestUnitMenu(slot, view, leader, standRect, deckNo);
        };
        if (_owner != nullptr)
            _owner->_unitTop = host.slot(3);
    }

    // onSelectedUnit 0x26e89d8's filled-slot branch: pushScene(menu, false) arms DelayTime +0x458 = 0.1 s
    // when zero -- the build waits out the delay in tick(), then the menu appears as a cut (no fade).
    void requestUnitMenu(int slot, const UnitView& view, bool leader, layout::LayoutRect standRect, int deckNo)
    {
        if (_pendingMenuOpen || _pendingMenuClose || _scrimPhase != ScrimPhase::None || _unitMenuScreen != nullptr)
            return;
        _menuSlot        = slot;
        _menuView        = view;
        _menuLeader      = leader;
        _menuStandRect   = standRect;
        _menuDeckNo      = deckNo;
        _pendingMenuOpen = true;
        _menuOpenElapsed = 0.0f;
        playRecoveredSe("unit menu open", "se_system_common_ok_1",
                        "UnitTopScene::onSelectedUnit 0x26e89d8 -> pushScene 0x1e7b314 -> DelayTime 0.1s "
                        "-> UnitMenuScene (no fade)");
    }

    // The delayed build, from tick(): mask slot 9, page slot 10, sub-header 101. The footer does NOT slide
    // out in this flow (contract item 6): onSceneVisible 0x26a8fcc only disables it (setFooterIsEnable(0)).
    void buildUnitMenuNow()
    {
        if (_unitMenuScreen != nullptr || _unitMenuHost == nullptr || _unitTopScreen == nullptr)
            return;
        _unitMenuScreen =
            std::make_unique<UnitMenuScreen>(_menuSlot, _menuView, _menuLeader, _menuStandRect, _menuDeckNo);
        _unitMenuScreen->onClose      = [this] { closeUnitMenu(); };
        _unitMenuScreen->onOpenDetail = [this] { openUnitDetail(); };
        _unitMenuScreen->build(*_unitMenuHost);
        _unitTopScreen->setMenuOpen(true);
        _unitTopScreen->setInputEnabled(false);
        // setFooterIsEnable(0) -> setEnableFooterButton(false) -> setEnableTouch(false) -> each button
        // setIsEnable(false) = tint (100,100,100). Grey the six tab rows; the footer stays VISIBLE.
        if (UiScene* f = _unitMenuHost->chrome().footer())
        {
            for (const char* r :
                 {"footer_home", "footer_unit", "footer_item", "footer_shop", "footer_gacha", "footer_friend"})
                f->setRowTint(r, 100, 100, 100);
            f->setInputEnabled(false);
        }
    }

    // The delayed pop, from tick(): an immediate unfaded cut back to the paused UnitTop beneath.
    void finishMenuClose()
    {
        if (_unitMenuScreen == nullptr || _unitMenuHost == nullptr)
            return;
        _unitMenuScreen->teardown(*_unitMenuHost);
        _unitMenuScreen.reset();
        // _unitMenuHost is the RACK pointer (stable for the route's lifetime) and stays: the next open
        // dereferences it. The _unitMenuScreen == nullptr guard prevents a double teardown.
        if (_unitTopScreen != nullptr)
        {
            // The pop restores the page + sub-header; the footer is NOT slid (onSceneInvisible's
            // slideInFooter is gated like the slide-out) -- restore the tab tints and the input instead.
            _unitTopScreen->setMenuOpen(false);
            _unitTopScreen->setInputEnabled(true);
        }
        if (UiScene* f = _unitMenuHost->chrome().footer())
        {
            for (const char* r :
                 {"footer_home", "footer_unit", "footer_item", "footer_shop", "footer_gacha", "footer_friend"})
                f->setRowTint(r, 255, 255, 255);
            f->setInputEnabled(true);
        }
    }

    // backScene 0x26aa96c: playCancelSe then tail popScene(false, true) 0x1e7b398: DelayTime 0.08 s, no
    // scrim. The request arrives INSIDE the menu's callback: teardown is DEFERRED to tick() (UB otherwise).
    void closeUnitMenu()
    {
        if (_pendingMenuClose || _scrimPhase != ScrimPhase::None || _unitMenuScreen == nullptr ||
            _unitMenuHost == nullptr)
            return;
        _pendingMenuClose = true;
        _menuCloseElapsed = 0.0f;
        // Silence the menu's input for the request->tick window: a second tap must not re-fire the close.
        _unitMenuScreen->setInputGated(true);
        playRecoveredSe("unit menu close", "se_system_common_no_1",
                        "UnitMenuScene::backScene 0x26aa96c -> playCancelSe -> popScene 0x1e7b398 (0.08s)");
    }

    // touchEnded 0x26a9840 -> changeUnitDetailScene 0x26a9554: +0x399=1 + changeScene(detail, true) --
    // the 0.2 s scrim crossfade, NOT the per-slot fade. The swap waits for full cover inside the machine.
    void openUnitDetail()
    {
        if (_scrimPhase != ScrimPhase::None || _unitMenuScreen == nullptr || _unitMenuHost == nullptr)
            return;
        _scrimToDetail = true;
        _unitMenuScreen->setInputGated(true);  // the menu sits under the rising scrim; no taps through
        playRecoveredSe("unit detail open", "se_system_common_ok_1",
                        "UnitMenuScene::touchEnded 0x26a9840 -> playOkSe -> changeUnitDetailScene 0x26a9554 "
                        "[0.2s scrim]");
        if (!beginScrim(scrimWhat()))
        {
            // No scrim node: cut, but defer the swap to tick() -- destroying the menu from its own
            // activate callback is UB (the deferred-close rule).
            _pendingScrimCut = true;
            setInputEnabled(false);
        }
    }

    // backScene 0x25cc81c -> onTouchHeaderBack 0x25cc990: flowType=0 + topSceneId=200 ->
    // changeSceneWithSceneID(200, true): a FRESH UnitTop, same 0.2 s scrim. The menu is NOT restored.
    void closeUnitDetail()
    {
        if (_scrimPhase != ScrimPhase::None || _unitDetailScreen == nullptr || _unitMenuHost == nullptr)
            return;
        _scrimToDetail = false;
        playRecoveredSe("unit detail close", "se_system_common_no_1",
                        "UnitDetailCommonScene::backScene 0x25cc81c -> onTouchHeaderBack 0x25cc990 -> "
                        "changeSceneWithSceneID(200) [0.2s scrim]");
        if (!beginScrim(scrimWhat()))
        {
            _pendingScrimCut = true;  // deferred like the menu-open fallback
            setInputEnabled(false);
        }
    }

    const char* scrimWhat() const { return _scrimToDetail ? "menu->detail" : "detail->UnitTop"; }

    // The client's scrim (onSceneChange 0x1e79258's +0x399 branch): a full-screen black rect on client
    // layer 107 at opacity 0, faded to 255 over 0.2 s. False = no node: the caller cuts instead.
    bool beginScrim(const char* what)
    {
        if (_scrimPhase != ScrimPhase::None || _unitMenuHost == nullptr)
            return false;
        if (_scrim == nullptr)
        {
            auto* layer = ax::LayerColor::create(ax::Color32(0, 0, 0, 255), probeResW(), probeResH());
            if (layer == nullptr)
            {
                printf("UNITROUTE: scrim LayerColor create FAILED (%s) -- cutting without the fade\n", what);
                fflush(stdout);
                return false;
            }
            layer->setAnchorPoint({0.0f, 0.0f});
            layer->setPosition({0.0f, 0.0f});
            layer->setOpacity(0);
            ax::Node* rack = _unitMenuHost->slot(107);
            if (rack == nullptr)
            {
                layer->removeFromParent();
                return false;
            }
            rack->addChild(layer);
            _scrim = layer;
        }
        _scrim->setOpacity(0);
        _scrimElapsed = 0.0f;
        _scrimPhase   = ScrimPhase::In;
        // Input is gated for the whole scrim window; the fade-out end re-enables the active screen.
        setInputEnabled(false);
        printf("UNITROUTE: scrim in 0.2s (%s)\n", what);
        fflush(stdout);
        return true;
    }

    // The swap, under full cover (isChangeScene 0x1e87750 swaps while the cover is opaque).
    void doScrimSwap()
    {
        if (_scrimToDetail)
        {
            // menu -> detail: changeUnitDetailScene uses replaceScene -- the UnitMenu scene is DESTROYED
            // (contract item 8: clearWork removes the UnitTop work layers too).
            if (_unitDetailScreen == nullptr && _unitMenuScreen != nullptr && _unitMenuHost != nullptr)
            {
                _unitDetailScreen         = std::make_unique<UnitDetailScreen>(_menuSlot, _menuView, _menuDeckNo);
                _unitDetailScreen->onBack = [this] { closeUnitDetail(); };
                _unitDetailScreen->build(*_unitMenuHost);
                _unitDetailScreen->setInputEnabled(false);  // the fade-out end re-enables it
                _unitMenuScreen->teardown(*_unitMenuHost);
                _unitMenuScreen.reset();
                // The UnitTop page goes with the replace (clearWork clears its work layers); the pointer is
                // cleared here and re-set when the detail-back rebuilds a fresh UnitTop.
                if (_unitTopScreen != nullptr)
                {
                    _unitTopScreen->teardown(*_unitMenuHost);
                    _unitTopScreen.reset();
                }
                if (_owner != nullptr)
                    _owner->_unitTop = nullptr;
                // The detail's onSceneVisible 0x25d5c0c slides the footer out (contract item 6).
                _unitMenuHost->chrome().slideOutFooter();
                if (UiScene* f = _unitMenuHost->chrome().footer())
                    f->setInputEnabled(false);
                printf("UNITROUTE: swap done (menu->detail) -- the page is up under full cover\n");
                fflush(stdout);
            }
        }
        else
        {
            // detail -> back: tear the detail down and rebuild a FRESH UnitTop (scene id 200).
            if (_unitDetailScreen != nullptr && _unitMenuHost != nullptr)
            {
                _unitDetailScreen->teardown(*_unitMenuHost);
                _unitDetailScreen.reset();
            }
            if (_unitTopScreen == nullptr && _unitMenuHost != nullptr)
                buildUnitTop(*_unitMenuHost);
            printf("UNITROUTE: swap done (detail->UnitTop) -- a fresh Manage Party under full cover\n");
            fflush(stdout);
        }
        // The screen built / switched under the cover stays gated until endScrim() re-enables it.
        setInputEnabled(false);
    }

    // The fade-out end: the cover is gone, the active screen takes input again (host convention: no
    // tap-through), and the machine resets. Slot 107 is left empty.
    void endScrim()
    {
        if (_unitMenuHost != nullptr)
            _unitMenuHost->clearSlot(107);
        _scrim        = nullptr;
        _scrimPhase   = ScrimPhase::None;
        _scrimElapsed = 0.0f;
        _scrimCounter = 0;
        setInputEnabled(true);
        if (_scrimToDetail)
        {
            // The footer stays slid out AND silent (the detail's own state, contract item 6).
            if (_unitMenuHost != nullptr)
                if (UiScene* f = _unitMenuHost->chrome().footer())
                    f->setInputEnabled(false);
        }
        printf("UNITROUTE: scrim end -- the page is interactive\n");
        fflush(stdout);
    }

    // The deferred halves + the transition steppers, called from MainScene::update every frame (before the
    // probe's click drive), outside any screen callback; each accumulates kFixedDelta, the probe's step.
    void tick()
    {
        if (_gachaEffectScreen != nullptr)
            _gachaEffectScreen->tick(kFixedDelta);
        if (_gachaUnitGetScreen != nullptr)
            _gachaUnitGetScreen->tick();
        if (_pendingConfirmClose)
        {
            _pendingConfirmClose = false;
            finishGachaConfirmClose();
        }
        if (_pendingMenuOpen)
        {
            _menuOpenElapsed += kFixedDelta;
            if (_menuOpenElapsed >= kUnitMenuOpenDelay)
            {
                _pendingMenuOpen = false;
                printf("UNITROUTE: menu open delay done (%.3fs) -> build UnitMenu (no fade)\n", kUnitMenuOpenDelay);
                fflush(stdout);
                buildUnitMenuNow();
            }
            return;
        }
        if (_pendingScrimCut)
        {
            _pendingScrimCut = false;
            doScrimSwap();
            endScrim();
            return;
        }
        if (_pendingMenuClose)
        {
            _menuCloseElapsed += kFixedDelta;
            if (_menuCloseElapsed >= kUnitMenuCloseDelay)
            {
                _pendingMenuClose = false;
                printf("UNITROUTE: menu close delay done (%.3fs) -> pop UnitTop (no fade)\n", kUnitMenuCloseDelay);
                fflush(stdout);
                finishMenuClose();
            }
            return;
        }
        if (_scrimPhase == ScrimPhase::In)
        {
            _scrimElapsed += kFixedDelta;
            const float p = std::min(_scrimElapsed / kUnitScrimFade, 1.0f);
            if (_scrim != nullptr)
                _scrim->setOpacity(static_cast<unsigned char>(255.0f * p + 0.5f));
            if (p < 1.0f)
                return;
            if (_scrim != nullptr)
                _scrim->setOpacity(255);
            // Full cover: the client's gate counter (+0x55c = 3), one decrement per update after the action
            // ends -- the swap lands on the 4th update (isChangeScene 0x1e87750).
            _scrimCounter = 3;
            _scrimPhase   = ScrimPhase::Countdown;
            printf("UNITROUTE: scrim cover (%s) -> countdown\n", scrimWhat());
            fflush(stdout);
            return;
        }
        if (_scrimPhase == ScrimPhase::Countdown)
        {
            if (_scrimCounter-- > 0)
                return;
            doScrimSwap();
            _scrimElapsed = 0.0f;
            _scrimPhase   = ScrimPhase::Out;
            printf("UNITROUTE: scrim out 0.2s (%s)\n", scrimWhat());
            fflush(stdout);
            return;
        }
        if (_scrimPhase == ScrimPhase::Out)
        {
            _scrimElapsed += kFixedDelta;
            const float p = std::min(_scrimElapsed / kUnitScrimFade, 1.0f);
            if (_scrim != nullptr)
                _scrim->setOpacity(static_cast<unsigned char>(255.0f * (1.0f - p) + 0.5f));
            if (p >= 1.0f)
                endScrim();
        }
    }

    // The probe's click drive: PROBE_TOUCH "x,y" at frame 12, an optional ";x,y" two frames later (the
    // pushed menu is open by then). LAYOUT space; the menu takes the click while it is open.
    void probeTouchStep(int frame)
    {
        ProbeDrive& pd = _owner->probeDrive();
        if (!pd.parsed)
        {
            pd.parsed = true;
            if (const char* pt = std::getenv("PROBE_TOUCH"))
            {
                const std::string s(pt);
                std::size_t p = 0;
                while (p <= s.size())
                {
                    const std::size_t c     = s.find(';', p);
                    const std::string e     = s.substr(p, c == std::string::npos ? std::string::npos : c - p);
                    const std::size_t comma = e.find(',');
                    if (!e.empty() && comma != std::string::npos)
                        pd.seq.push_back({(float)std::atof(e.substr(0, comma).c_str()),
                                          (float)std::atof(e.substr(comma + 1).c_str())});
                    if (c == std::string::npos)
                        break;
                    p = c + 1;
                }
                pd.idx = 0;
            }
            // §2h PROBE_TOUCH_AT: comma-separated absolute frames, one per PROBE_TOUCH point.
            if (const char* at = std::getenv("PROBE_TOUCH_AT"))
            {
                const std::string s(at);
                std::size_t p = 0;
                while (p <= s.size())
                {
                    const std::size_t c = s.find(',', p);
                    const std::string e = s.substr(p, c == std::string::npos ? std::string::npos : c - p);
                    if (!e.empty())
                        pd.at.push_back(std::atoi(e.c_str()));
                    if (c == std::string::npos)
                        break;
                    p = c + 1;
                }
            }
        }
        // A scrim transition or a pending open/close delay is in flight: do NOT consume the point; the
        // frame gate retries it on a later frame, so the probe waits out the delay/fade.
        if (_scrimPhase != ScrimPhase::None || _pendingMenuOpen || _pendingMenuClose || _pendingScrimCut ||
            _pendingConfirmClose)
            return;
        if (pd.idx < 0 || pd.idx >= static_cast<int>(pd.seq.size()))
            return;
        // §2h: a point fires at its PROBE_TOUCH_AT frame when set; else the legacy 12 + 2*i default.
        const int due = pd.idx < static_cast<int>(pd.at.size()) ? pd.at[pd.idx] : 12 + pd.idx * 2;
        if (frame < due)
            return;
        const layout::LayoutPoint tp = pd.seq[pd.idx++];
        std::string took;
        if (_unitDetailScreen != nullptr && _unitDetailScreen->ui() != nullptr)
        {
            UiScene* d = _unitDetailScreen->ui();
            took       = d->handleTouchAt(tp);
            d->handlePointerUp(tp);
        }
        else if (_unitMenuScreen != nullptr && _unitMenuScreen->ui() != nullptr)
        {
            UiScene* m = _unitMenuScreen->ui();
            took       = m->handleTouchAt(tp);
            m->handlePointerUp(tp);
        }
        else if (_unitTopScreen != nullptr)
            took = _unitTopScreen->probeClick(tp);
        else if (_gachaTopScreen != nullptr && _gachaTopScreen->ui() != nullptr)
        {
            UiScene* g = _gachaTopScreen->ui();
            took       = g->handleTouchAt(tp);
            g->handlePointerUp(tp);
        }
        else if (_gachaConfirmOverlay != nullptr)
        {
            // gacha-polish: the modal rides above Detail; its replica sub-header is a second scene, tried first
            // (forward order puts it above the window rows).
            if (UiScene* s = _gachaConfirmOverlay->confirmSub())
            {
                took = s->handleTouchAt(tp);
                s->handlePointerUp(tp);
            }
            if (took.empty() && _gachaConfirmOverlay->ui() != nullptr)
            {
                took = _gachaConfirmOverlay->ui()->handleTouchAt(tp);
                _gachaConfirmOverlay->ui()->handlePointerUp(tp);
            }
        }
        else if (_gachaDetailScreen != nullptr && _gachaDetailScreen->ui() != nullptr)
        {
            // The legacy sub-header is a second scene, tried first (Back above the work rows).
            UiScene* d = _gachaDetailScreen->ui();
            if (UiScene* s = _gachaDetailScreen->detailSub())
            {
                took = s->handleTouchAt(tp);
                s->handlePointerUp(tp);
            }
            if (took.empty())
            {
                took = d->handleTouchAt(tp);
                d->handlePointerUp(tp);
            }
        }
        else if (_gachaEffectScreen != nullptr && _gachaEffectScreen->ui() != nullptr)
        {
            UiScene* e = _gachaEffectScreen->ui();
            took       = e->handleTouchAt(tp);
            e->handlePointerUp(tp);
        }
        else if (_gachaUnitGetScreen != nullptr && _gachaUnitGetScreen->ui() != nullptr)
        {
            UiScene* g = _gachaUnitGetScreen->ui();
            took       = g->handleTouchAt(tp);
            g->handlePointerUp(tp);
        }
        printf("PROBE_TOUCH: (%.0f,%.0f) -> %s\n", tp.x, tp.y, took.empty() ? "(nothing consumed it)" : took.c_str());
        fflush(stdout);
    }
};

// The battle screen as a routed rack screen: content fills slot 10 (canvas) + slot 35 (info overlay), so
// Change slides/fades it like the client's BattleScene instead of replacing the whole MainScene.
struct MainScene::BattleScreen : public UiScreen
{
    MainScene* _owner;
    bool _built = false;

    explicit BattleScreen(MainScene* owner) : _owner(owner) {}

    const char* debugName() const override { return "battle"; }
    UiSlideFlags slideFlags() const override { return {}; }  // BattleScene does not set +0x450/+0x451

    void build(UiSlotHost& host) override
    {
        _built = true;
        _owner->buildBattleScreen(host);
    }
    void teardown(UiSlotHost& host) override
    {
        if (_built)
        {
            _built = false;
            _owner->teardownBattleScreen(host);
        }
    }
    void setInputEnabled(bool on) override { _owner->setBattleInputEnabled(on); }
};

UiScene* MainScene::buildHomeInto(UiSlotHost& host, bool startBgm)
{
    // The title fills the client's screen WHITE (`makeTitleUi` sets the clear colour); one host scene would
    // carry it under every later screen, showing through the home's semi-transparent plates and a slot fade.
    Director::getInstance()->setClearColor(Color(0, 0, 0, 1));
    // HomeScene::initialize 0x1e49790 calls GameScene::setBaseLayer(this, 0) -> the base layer is the
    // shared ground on slot 1; redraw it so a prior screen's ground cannot bleed through the plates.
    drawCommonGround(host, {probeResW(), probeResH()});
    UiScene* ui = makeHomeUi(host);
    if (!ui)
        return nullptr;
    host.slot(3)->addChild(ui);
    _ui = ui;
    // A click that hit NO control rebuilds the screen so the entry animation replays -- host tooling, not
    // the client; the footer's HOME tab is the honest stand-in while home is the only built screen.
    const auto inner = ui->activateHandler();  // copy: setOnActivate overwrites the stored handler
    auto homeHandler = [this, ui, inner](const std::string& row) {
        if (row == kHomeVortexTileHit)
        {
            leaveHomeToVortex(ui);
            return;
        }
        if (row == "footer_unit")
        {
            leaveHomeToUnitTop(ui);
            return;
        }
        if (row == "footer_gacha")
        {
            leaveHomeToGacha(ui);
            return;
        }
        if (row != "footer_home")
        {
            if (inner)
                inner(row);
            return;
        }
        if (_ui != ui || _transitioning || (_router && _router->isTransitioning()))
            return;
        ui->setInputEnabled(false);
        if (buildHomeScreen())  // routes a fresh home screen, repoints `_ui`, installs its OWN wrapper
            printf("PROBE_HOME: home REBUILT (footer HOME; host affordance for hot comparison)\n");
        else
        {
            ui->setInputEnabled(true);
            printf("PROBE_HOME: home rebuild FAILED; the old screen stays up\n");
        }
        fflush(stdout);
    };
    ui->setOnActivate(homeHandler);
    if (host.chrome().header() != nullptr)
        host.chrome().header()->setOnActivate(homeHandler);
    if (host.chrome().footer() != nullptr)
        host.chrome().footer()->setOnActivate(homeHandler);
    if (startBgm)
        startHomeBgm();
    return ui;
}

UiScene* MainScene::buildHomeScreen()
{
    routeTo(RouteScreen::Home, false);
    return _ui;
}

bool MainScene::routeTo(RouteScreen kind, bool animate, bool showIntro, bool startBgm)
{
    if (_router == nullptr || _transitioning || _router->isTransitioning())
        return false;
    return _router->changeScreenOwned(std::make_unique<RouterScreen>(this, kind, showIntro, startBgm), animate);
}

// The wave-5 flow session (§2h): lazy-loaded once -- banner fixture row 0 + the env-selected inputs.
gacha::GachaFlow& MainScene::gachaFlow()
{
    if (_gachaFlow == nullptr)
    {
        _gachaFlow             = std::make_unique<gacha::GachaFlow>();
        gacha::GachaFlow& flow = *_gachaFlow;
        // gacha-fonts: the live-slot fallback -- PROBE_GACHA_SAVE else PROBE_SLOT_DIR (live_run.sh's slot).
        flow.slotDir = state::resolveSlotDir();
        // Commit default: PROBE_GACHA_COMMIT when set (atoi != 0), else PROBE_LIVE (human mode: a
        // purchase persists to the current slot), else false.
        const char* commitEnv = std::getenv("PROBE_GACHA_COMMIT");
        const char* liveEnv   = std::getenv("PROBE_LIVE");
        const bool liveOn     = liveEnv != nullptr && *liveEnv != '\0' && std::string(liveEnv) != "0";
        flow.commit           = commitEnv != nullptr ? std::atoi(commitEnv) != 0 : liveOn;
        const char* seedEnv   = std::getenv("PROBE_GACHA_SEED");
        flow.seed             = (seedEnv && *seedEnv) ? seedEnv : "1";
        flow.poolPath         = envStr("PROBE_GACHA_POOL", hostDir() + "/gacha/pool_fixture.tsv");
        flow.patternsPath     = envStr("PROBE_GACHA_PATTERNS", hostDir() + "/gacha/pattern_fixture.tsv");
        gacha::GachaBannerList banners;
        std::string err;
        const std::string fixturePath = envStr("PROBE_GACHA_FIXTURE", hostDir() + "/gacha/banner_fixture.tsv");
        if (!gacha::loadGachaFixture(fixturePath, banners, err) || banners.rows.empty())
        {
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("gacha flow fixture: %s", err.c_str()),
                       {{"logical", fixturePath}, {"kind", "gacha_fixture"}});
        }
        else
        {
            flow.row    = banners.rows.front();
            flow.hasRow = true;
        }
    }
    return *_gachaFlow;
}

void MainScene::gachaFlowOpenDetail()
{
    gachaFlow();  // the session's banner row is the pull's detailId/cost source (§2h)
    routeTo(RouteScreen::GachaDetail, true);
}

void MainScene::gachaFlowOpenConfirm(int gachaId)
{
    printf("GACHA_FLOW: detail -> confirm (banner %d)\n", gachaId);
    fflush(stdout);
    gachaFlow();
    // gacha-polish: the client's touchEnded 0xa pushScene(confirm, false) -- the modal opens OVER the live
    // Detail route (kept, input gated); no route change, so Detail is never rebuilt.
    auto* route = _router != nullptr ? dynamic_cast<RouterScreen*>(_router->currentMutable()) : nullptr;
    if (route != nullptr && route->_kind == RouteScreen::GachaDetail && route->openGachaConfirm(gachaId))
    {
        printf("GACHA_FLOW: confirm overlay pushed (detail kept)\n");
        fflush(stdout);
        return;
    }
    printf("GACHA_FLOW: refused -- detail route not current\n");
    fflush(stdout);
}

void MainScene::gachaFlowPull(int gachaId)
{
    gacha::GachaFlow& flow = gachaFlow();
    printf("GACHA_FLOW: confirm -> pull gacha=%d seed=%s\n", gachaId, flow.seed.c_str());
    fflush(stdout);
    if (!gacha::gachaFlowPull(flow))
        return;  // refused: stay on Confirm; the refusal line is GachaFlow.cpp's
    printf("GACHA_FLOW: pull -> effect pattern=%d\n", flow.report.effectPatternId);
    fflush(stdout);
    routeTo(RouteScreen::GachaEffect, true);
}

void MainScene::leaveHomeToVortex(UiScene* home)
{
    if (_transitioning || home == nullptr || home != _ui || (_router && _router->isTransitioning()))
        return;
    // `HomeScene::touchEnded` tag 13: `playOkSe(1)`, then (no unit/item over) `changeSceneWithSceneID(604)`;
    // that loader's `onDownloadEnded` sets 0x259 = 601. SystemSe decode is open, so the Builtin OK cue stands in.
    playRecoveredSe("vortex tile", "se_system_common_ok_1",
                    "tag 13 -> playOkSe(1) [SystemSe bank; Builtin cue 0 is the stand-in] -> 604 GateEntryScene -> "
                    "601 GateScene");
    printf("PROBE_HOME: ROUTE -> GateEntryScene (604) -> GateScene (601) [tag 13; isUnitOver/isItemOver not over]\n");
    fflush(stdout);
    routeTo(RouteScreen::Vortex, true);
}

// Manage Party's deck slots (addObject 0x26d0668's getObjectWithOrder chain), resolved app-side so the
// party domain includes no HostData: sorted by dispOrder into slots, leader by memberType.
static std::vector<UnitTopSlot> resolveUnitTopSlots(int& deckNoOut)
{
    std::vector<UnitTopSlot> slots(5);
    deckNoOut                                = activeDeckNo();
    const std::vector<PartyDeckMember>& deck = partyDeck();
    if (deckNoOut < 0 && !deck.empty())
        deckNoOut = deck.front().deckId;  // the projection emits one (party type, deck) pair; its row names it
    std::vector<PartyDeckMember> rows;
    for (const PartyDeckMember& m : deck)
        if (m.deckId == deckNoOut)
            rows.push_back(m);
    std::sort(rows.begin(), rows.end(),
              [](const PartyDeckMember& a, const PartyDeckMember& b) { return a.dispOrder < b.dispOrder; });
    for (std::size_t i = 0; i < rows.size() && i < slots.size(); ++i)
    {
        UnitTopSlot& s = slots[i];
        s.filled       = rows[i].unitId > 0;
        s.leader       = rows[i].memberType == 0;
        if (s.filled)
            s.view = unitView(rows[i].unitId);
    }
    return slots;
}

// DefineMst::getValue<int>("UNIT_SYNTHESIZE_ALL_FLG", 0) != 0 (Top setLayout's sixth-button gate).
static bool unitTopMixAutoVisible()
{
    const std::string v = mstDefine("UNIT_SYNTHESIZE_ALL_FLG");
    return !v.empty() && std::atoi(v.c_str()) != 0;
}

void MainScene::leaveHomeToUnitTop(UiScene* home)
{
    if (_transitioning || home == nullptr || home != _ui || (_router && _router->isTransitioning()))
        return;
    // The footer's Units button: `HomeScene::checkTouchFooter` -> object-route change into UnitTopScene
    // (200) "Manage Party" (divined live with agent-apk; the button SE is the generic cue here).
    playRecoveredSe("units footer", "se_system_common_ok_1",
                    "footer_unit -> UnitTopScene (200) Manage Party [object-route change]");
    printf("PROBE_HOME: ROUTE -> UnitTopScene (200) Manage Party [footer_unit]\n");
    fflush(stdout);
    routeTo(RouteScreen::UnitTop, true);
}

void MainScene::returnHomeFromUnitTop()
{
    if (_transitioning || _unitTop == nullptr || (_router && _router->isTransitioning()))
        return;
    routeTo(RouteScreen::Home, true);
}

void MainScene::leaveHomeToGacha(UiScene* home)
{
    if (_transitioning || home == nullptr || home != _ui || (_router && _router->isTransitioning()))
        return;
    // Client footer_gacha -> GachaEntryScene (706) -> GachaTopScene (700); offline STAND-IN for the entry request.
    playRecoveredSe(
        "gacha footer", "se_system_common_ok_1",
        "footer_gacha -> GachaEntryScene(706) -> GachaTopScene(700) [STAND-IN: offline entry request/download]");
    logx::emit(
        logx::Cat::Ui, logx::Level::Info, "ui.gacha.standin",
        "gacha entry STAND-IN: no GachaEntryRequest/download in an offline host; route directly to GachaTopScreen",
        {{"surface", "footer_gacha"}, {"reason", "offline host; server entry request not modelled"}});
    printf("PROBE_HOME: ROUTE -> GachaTopScene (700) [footer_gacha; STAND-IN for GachaEntryRequest/download]\n");
    fflush(stdout);
    routeTo(RouteScreen::Gacha, true);
}

void MainScene::requestSceneMode(const char* mode)
{
    if (mode == nullptr || *mode == 0)
        return;
    const std::string m(mode);
    if (m == "battle")
    {
        if (_router == nullptr || _router->isTransitioning() || _transitioning)
            return;
        if (dynamic_cast<BattleScreen*>(_router->currentMutable()) != nullptr)
            return;
        if (_input != nullptr)
            _input->setInitialized(true);
        _router->setTransition(modeFadeTransition());
        printf("PROBE: scene mode -> battle (router per-slot fade)\n");
        fflush(stdout);
        if (!_router->changeScreenOwned(std::make_unique<BattleScreen>(this), true))
            printf("PROBE: scene mode -> battle REFUSED (router busy)\n");
        return;
    }
    if (m == "vortex" || m == "nexus")
    {
        returnToMissionSelect();
        return;
    }
    printf("PROBE: scene mode -> %s has no routed screen (ignored)\n", mode);
}

// The result sequence's end: `exitResult` returns to the scene that departed into the battle, carried in
// `g_battleCaller`; with none recorded, the sanctioned departure is the nexus, loudly.
void MainScene::returnToMissionSelect()
{
    _resultProbeAuto = false;
    std::string mode = g_battleCaller;
    g_battleCaller.clear();
    if (mode.empty())
    {
        mode = kNexusMode;
        std::printf(
            "HANDOVER: EXIT -- NO CALLING SCENE was recorded for this battle. FALLING BACK to the nexus ('%s'), "
            "which is a DEPARTURE from the client: a battle must be entered through a selector that sets the caller.\n",
            mode.c_str());
    }
    else
        std::printf("HANDOVER: sequence complete -- back to the calling scene ('%s')\n", mode.c_str());
    if (_router == nullptr || _router->isTransitioning() || _transitioning)
        return;
    if (mode != "vortex" && mode != "nexus")
        mode = kNexusMode;
    _router->setTransition(modeFadeTransition());
    if (_input != nullptr)
        _input->setInitialized(true);
    printf("PROBE: scene mode -> %s (router per-slot fade)\n", mode.c_str());
    fflush(stdout);
    if (routeTo(RouteScreen::Vortex, true))
        _pendingResultExitCleanup = true;
    else
        printf("HANDOVER: router refused the route to the selector\n");
}

void MainScene::returnFromVortex()
{
    if (_transitioning || _vortex == nullptr || (_router && _router->isTransitioning()))
        return;
    routeTo(RouteScreen::Home, true, false, true);
}
// ---- the authored title's row actions: the faded sheet, OURS (see MainScene.h -- the client's title path
// has no TransitionFade to match). Two beats: the fade TO black, then the slower fade from black to home.
static const float kTitleFadeOutSeconds = 0.35f;  // title -> black
static const float kHomeFadeInSeconds   = 0.70f;  // black -> home (2x, by request)
void MainScene::titleInstall(UiScene* ui)
{
    if (!ui)
        return;
    _ui = ui;  // so PROBE_TOUCH / PROBE_UI_ACT can drive this screen headlessly
    ui->setOnActivate([this, ui](const std::string& row) { titleActivateRow(ui, row); });
}

void MainScene::titleActivateRow(UiScene* title, const std::string& row)
{
    // **The row is `touch_area_start`, NOT `touch_start`** (50,122,540,741 vs -2,805,640,100): the bigger rect
    // is built later, so the reverse walk hits it first; `PROBE_TOUCH=318,281` proves it.
    if (row == "touch_area_start" || row == "touch_start")
    {
        // Tag 105 is the ONLY row that leaves this screen: `touchEnded` 0x1e5e0f8 -> `changeSceneWithSceneID(2)`.
        // ONE sound, not two -- a departure: cue 2 (`se_title_game_start_1`) is by ear, not a read.
        playRecoveredSe("touch_start", "se_title_game_start_1",
                        "startGame() 0x1e59ffc -> playBuiltInSe(2) [cue id 2: identified BY EAR by the "
                        "user 2026-10-04; the id itself is still unread]");
        titleFadeToHome(title);
        return;
    }
    // The rest report their recovered route and play what is sourced. Their SCREENS are not modelled on
    // this line yet (`btn_info`'s is - see below) - printed rather than silently swallowed.
    if (row == "btn_info")
    {
        playRecoveredSe("btn_info", "se_system_common_ok_1", "tag 100 -> playOkSe(0) -> Builtin.acb cue 0");
        openTitleInfo(title);
    }
    else if (row == "btn_support")
        playRecoveredSe("btn_support", "", "tag 107 -> playOkSe(1) -> SystemSe bank + delayHelpShift()");
    else if (row == "btn_restore")
        playRecoveredSe("btn_restore", "se_system_common_ok_1",
                        "tag 101 -> playOkSe(0) -> getGameScene(5) TitleRecoverScene (not modelled)");
    else if (row == "btn_delete_account")
        playRecoveredSe("btn_delete_account", "se_system_common_ok_1",
                        "tag 109 -> SG_DELETE_ACCOUNT_WARN_* confirm (not modelled)");
    else if (row == "btn_login_options")
        playRecoveredSe("btn_login_options", "",
                        "tag 106 -> playOkSe(1) -> LoginServicePopup (not modelled; offline file)");
    else if (row == "btn_sqex")
        playRecoveredSe("btn_sqex", "", "tag 103 -> CommonUtils::openUrl(sqex-bridge.jp) (not modelled)");
}

void MainScene::titleFadeToHome(UiScene* title)
{
    if (s_titleLeaving)
        return;
    s_titleLeaving = true;

#if AX_PROBE_LINE == 3
    const Color32 blackSheet(0, 0, 0, 255);
#else
    const Color4B blackSheet(0, 0, 0, 255);
#endif
    // The arrival, in ONE place. The home is built BEHIND the black sheet through the router, so no
    // un-composited frame shows; the intro overlay (when due) is built by the Home screen adapter.
    (void)title;
    auto arrive = [this]() {
        routeTo(RouteScreen::Home, false, /*showIntro=*/true, /*startBgm=*/true);
        s_titleLeaving = false;
    };

    // Covers the whole design and everything on it: the motions sit at z 100/255, so the sheet goes above.
    auto* sheet = LayerColor::create(blackSheet, probeResW(), probeResH());
    if (!sheet)
    {
        printf("TITLE: fade sheet could not be created - the home screen is built immediately\n");
        arrive();
        return;
    }
    sheet->setAnchorPoint(Vec2(0.0f, 0.0f));
    sheet->setPosition(Vec2(0.0f, 0.0f));  // Vec2::ZERO is not a member on 3.x
    sheet->setOpacity(0);
    addChild(sheet, 1000);

    printf(
        "TITLE: tap-to-start -> fade to black over %.2fs, then the home screen fades up out of it over "
        "%.2fs (the fades are ours, not recovered)\n",
        kTitleFadeOutSeconds, kHomeFadeInSeconds);
    fflush(stdout);

    sheet->runAction(Sequence::create(
        FadeIn::create(kTitleFadeOutSeconds), CallFunc::create([arrive]() {
        arrive();
        printf("TITLE: screen is black; the title is torn down and the home screen is built\n");
        fflush(stdout);
    }),
        FadeOut::create(kHomeFadeInSeconds), RemoveSelf::create(),
        CallFunc::create([]() { printf("TITLE: home screen reached (the fade sheet is gone)\n"); }), nullptr));
}

static UiScene* makeTitleUi(MainScene* self)
{
    const std::string RL =
        res::dir("cpk_extract/common_lang/resources/Ver101_resources_common_pretutorial/layout/title") + "/";
    const std::string RI =
        res::dir("cpk_extract/common_lang/resources/Ver101_resources_common_pretutorial/image/ui/title") + "/";
    // The RESOURCE ROOT must be a search path too: a row may name its image as a path
    // (`image/ui/title/title_bg_8th.png`), which a leaf-only search path would double-prefix.
    const std::string RR  = res::dir("cpk_extract/common_lang/resources/Ver101_resources_common_pretutorial") + "/";
    const std::string RAT = res::dir("cpk_extract/apk/en__sd__resources__resources_pretutorial/image/ui/title") + "/";
    const std::string RAG =
        res::dir("cpk_extract/apk/en__sd__resources__resources_pretutorial/image/ui/googleid") + "/";
    const std::string RAC = res::dir("cpk_extract/apk/common/image/ui/common") + "/";
    const std::string RAF =
        res::dir("cpk_extract/common_lang/resources/Ver273_resources_common/image/ui/fbinvite") + "/";
    // The EN locale overlay atlas is listed FIRST: `insertFrame` does not overwrite a name
    // (`SpriteFrameCache.cpp:327`), so the cache is first-wins and `middlebutton_label_return.png` renders 戻る.
    const std::string RAEC = res::dir("cpk_extract/apk/en__sd__resources__resources_pretutorial/image/ui/common") + "/";

    UiLayoutConfig cfg;
    cfg.tag = "PROBE_TITLE";
    // `titleLayoutH` is the height of the CSV we ACTUALLY loaded, and it is what `designH` must be -- see
    // `layoutFamilyCsv`'s header for the measured consequence of getting this wrong.
    cfg.csvs = {layoutFamilyCsv(RL, "layout_title")};
    // The drawn labels use the locale default font (`ClientText::defaultFontPath()`): `setLayout` passes
    // `getDefaultFont()` at every label site (0x1e5bfb4 et al.), measured as the platform sans.
    cfg.fontPath  = ClientText::defaultFontPath();
    cfg.assetDirs = {RI, RR, RAT, RAG, RAC, RAF, RAEC};
    cfg.atlases   = {{"common_ext2.plist", "common_ext2.png"},
                     {"title.plist", "title.png"},
                     {"common.plist", "common.png"},
                     {"fb_invite.plist", "fb_invite.png"},
                     {"googleID.plist", "googleID.png"}};
    cfg.designH   = probeResH();
    // The shipped csv lists its full-screen key art LAST, so csv-order painting hid every button, the logo
    // and all labels behind it. Named host ordering -- see UiScene.h `backmost`.
    cfg.backmost = {"ffbe_bg", "title_image"};

    // ---- what `TitleScene::setLayout()` actually builds: exactly 13 of this layout's 24 rows; the rest are
    // this vintage's superset (the anniversary art is aliased to `image/ui/title/title.png`; `btn_fb` is not built).
    cfg.frameAliases["image/ui/title/title_bg_8th.png"] = "image/ui/title/title.png";
    // NOTE: `title_image` is NOT in this list -- it is the MST-driven background row and the branch decides it
    // (see the variant block below). `ffbe_bg` is pushed there too.
    cfg.hidden = {
        "btn_fb", "icon_fb", "Label_login", "btn_recover", "Label_login_options", "label_user_account_color",
        // NOTE: `ffbe_logo` / `touch_start` are NOT here -- `hidden` skips a row's registration entirely and
        // their rects are needed. Their NODES are hidden instead, because the client replaces what they draw.
    };

    // ---- what the client builds LATE: `setLayout()` runs only after the logo's FadeIn(1.0) (0x1e5a8b4) and is
    // the only builder of these rows plus both SS5 players, so they are built here hidden.

    cfg.texts["Label_info"]    = uiText("BTN_INFO");
    cfg.texts["Label_support"] = uiText("BTN_SUPPORT");
    // `Label_recover` carries the RECOVER loc key: the row belongs to `btn_restore` (`BTN_RESTORE`), and
    // the legacy `btn_recover` row beside it in the csv is not built by the client.
    cfg.texts["Label_recover"] = uiText("BTN_RESTORE");
    cfg.texts["Label_delete"]  = uiText("SG_DELETE_BUTTON_LABEL");

    // ---- the four mini labels (`setBtnWithLocKey`): the client's literal 0x12 = 18 is small against a 64 px button;
    // the size is OURS (D-6), PROBE_TITLE_FONT (6..72).
    float miniSize = 24.0f;
    if (const char* f = std::getenv("PROBE_TITLE_FONT"); f && *f)
    {
        char* end     = nullptr;
        const float v = std::strtof(f, &end);
        if (end != f && *end == '\0' && v >= 6.0f && v <= 72.0f)
            miniSize = v;
        else
            printf("TITLE: PROBE_TITLE_FONT='%s' is not a size in 6..72 -- ignored, using %.0f\n", f, miniSize);
    }
    {
        auto miniLabel = [miniSize](const char* refRow, bool boxFromRefRow) {
            UiLayoutConfig::LabelSpec sp;
            sp.ax    = 0.5f;
            sp.ay    = 0.5f;  // the reference point = the BUTTON row's centre
            sp.align = 5;     // RECOVERED, and INFORMATIONAL here: the `tightContent` path
                              // does not consume it (centring comes from ax/ay + the anchor)
            sp.refRow        = refRow;
            sp.boxFromRefRow = boxFromRefRow;
            sp.tightContent  = true;
            sp.hasFontSize   = true;      // ours, not the client's 18 (see above); the row's own size is unused by it
            sp.pointSize     = miniSize;  // `PROBE_TITLE_FONT`
            sp.hasColor      = true;
            sp.r             = 255;
            sp.g             = 255;
            sp.b             = 255;
            return sp;
        };
        cfg.labelSpecs["Label_info"]    = miniLabel("btn_info", true);
        cfg.labelSpecs["Label_support"] = miniLabel("btn_support", true);
        cfg.labelSpecs["Label_recover"] = miniLabel("btn_restore", true);
        cfg.labelSpecs["Label_delete"]  = miniLabel("btn_delete_account", false);
    }
    // The two frames are built in CODE (`prefix + "1.png"` / `+ "2.png"`) rather than read from the row's
    // frame field (they agree for the normal state): 1 = normal, 2 = pressed, the battle bar's convention.
    cfg.buttons = {
        {"btn_info", "title_button_mini1.png", "title_button_mini2.png"},
        {"btn_support", "title_button_mini1.png", "title_button_mini2.png"},
        {"btn_restore", "title_button_mini1.png", "title_button_mini2.png"},
        {"btn_delete_account", "title_button_mini1.png", "title_button_mini2.png"},
    };

    // A LIVE run stamps its build ON SCREEN: a held-open window keeps the code it was launched with, so a
    // screenshot cannot otherwise say whether it shows the binary just built or an older process.
    if (liveMode() || std::getenv("PROBE_STAMP"))  // PROBE_STAMP forces it into a capture, to test the stamp
        if (auto* stamp = ClientText::createLabel(std::string("build ") + __DATE__ + " " + __TIME__, 12,
                                                  ax::Color32(150, 150, 150, 220)))
        {
            // 6 px below the design's top edge, centred: top-centre anchor at the layout point, flipped by
            // `placeNodeAnchor`.
            layout::placeNodeAnchor(stamp, layout::LayoutFrame::root(probeResH()), {probeResW() * 0.5f, 6.0f},
                                    {0.5f, 1.0f});
            stamp->setLocalZOrder(200);
            self->addChild(stamp, 200);
        }
    // ---- `label_ver`: the client's own assembly, `getProjectVersion() + "(" + IntToString(APP_VERSION) + ")"`.
    // The NAME is Java's (JNI `()Ljava/lang/String;`), so `9.0.0` is our label; BUILD = 0x39758b8 -> 0x2f44344, 1166.
    {
        char ver[64] = {0};
        if (kAppVersionBuild > 0)
            std::snprintf(ver, sizeof ver, "ver.%s(%d)", kAppVersionName, kAppVersionBuild);
        else
            std::snprintf(ver, sizeof ver, "ver.%s", kAppVersionName);
        cfg.texts["label_ver"] = ver;
        // PRINTED so a live run says which build it is and what sizes it drew: a screenshot cannot, and a
        // stale process vs a rebuilt binary is otherwise invisible.
        printf("TITLE: label_ver='%s' mini-label size=%.0f (PROBE_TITLE_FONT), design=%.0fx%.0f, build '%s %s'\n", ver,
               miniSize, probeResW(), probeResH(), __DATE__, __TIME__);
        // Every PROBE_* this process can see: an exported override is otherwise invisible in a screenshot, and
        // three rounds of "still different" turned on exactly that.
        {
            std::string seen;
            for (char** e = environ; e != nullptr && *e != nullptr; ++e)
                if (std::strncmp(*e, "PROBE_", 6) == 0)
                {
                    seen += ' ';
                    seen += *e;
                }
            printf("TITLE: PROBE_* in this process:%s\n", seen.empty() ? " (none)" : seen.c_str());
        }
    }
    // ---- the login state, which the client branches on (`isLoggedIn()`, ~5x): the GATE is recovered, the row
    // grouping is INFERRED from the row names -- logged in -> `label_user_account`, else the platform login button.
    const bool loggedIn = session().str("loginService", "NONE") != "NONE";
    // ---- which title variant: TWO ship, and the DEFAULT is the white field (a TESTING choice, not a finding);
    // `PROBE_TITLE_VARIANT=anniversary` adds the key art. `setTitle` branches on `DefineMst` (0x1e58f4c) -- OPEN.
    const std::string customBg = mstDefine("ENABLE_TITLE_CUSTOM_BG");
    const char* variantEnv     = std::getenv("PROBE_TITLE_VARIANT");
    const std::string variant  = variantEnv ? variantEnv : "";
    // Default follows the RUNNING CLIENT'S SCREEN for comparison purposes; `anniversary`/`custom` opts into the
    // key art. Deliberately NOT driven by the define value -- that question is open, not answered.
    const bool useCustom  = (variant == "anniversary" || variant == "custom") && !customBg.empty();
    const bool whiteField = !useCustom;
    // Both layout background ROWS must still be BUILT -- `addTitleBackground` reads `ffbe_bg`'s rect -- but their
    // NODES are hidden: `ffbe_bg`'s frame is another art (`title_bg_8th.png`) and `title_image`'s crop is wrong.
    s_titleWhiteField = whiteField;  // the menu screens this scene opens inherit this choice
    s_titleBgPath     = customBg;
    printf(
        "PROBE_TITLE_VARIANT: %s%s (F_DEFINE_MST ENABLE_TITLE_CUSTOM_BG='%s' -- present in the served "
        "v225; which branch the client takes is OPEN, and the default here is a testing choice)\n",
        useCustom ? "anniversary key art (Lapis7th.png)"
                  : "WHITE FIELD -- the default, matching the live client's screen",
        variantEnv ? "" : " [default]", customBg.c_str());
    // ONLY the fallback branch defers the UI: `this+0x5e8` is set there and not in the custom branch, and
    // `updateEvent` opens its gate when it is null (0x1e5a654 `cbz x0, 0x1e5a8b4`), so our data builds on frame 1.
    if (whiteField)
        cfg.deferred = {"img_copyright",    "btn_sqex",           "touch_start",        "label_ver",
                        "touch_area_start", "btn_info",           "btn_support",        "btn_login_options",
                        "btn_restore",      "label_user_account", "btn_delete_account", "Label_delete"};
    else
        printf(
            "TITLE: custom-background branch -- +0x5e8 is not set, so updateEvent's gate opens on frame 1 "
            "and the UI is built immediately (only the background fades)\n");
    // The clear colour is the client's own `fillRect` colour -- WHITE in BOTH branches (0x3a4a734), because the
    // fill is unconditional and the custom art is drawn over it; the SS5 cover is only 640x656 of 960.
    Director::getInstance()->setClearColor(Color(1, 1, 1, 1));
    // The Player-ID line is not drawn at all: the derivative's title carries no account id (D-6), so the row is
    // hidden in BOTH login states -- the client's thousands-separated FriendID has no reader here.
    cfg.hidden.push_back("label_user_account");
    if (loggedIn)
        cfg.hidden.push_back("btn_login_options");
    // ---- the client's own label presentation (`setLayout`): `label_ver` is
    // align 6 / size 18 (124,168,172); `label_user_account` is drawn twice -- its black (+2,+2) copy was missing.
    {
        UiLayoutConfig::LabelSpec ver;
        ver.ax                      = 1.0f;
        ver.ay                      = 0.5f;
        ver.align                   = 6;
        ver.hasFontSize             = true;
        ver.pointSize               = 18;
        ver.hasColor                = true;
        ver.r                       = 124;
        ver.g                       = 168;
        ver.b                       = 172;
        cfg.labelSpecs["label_ver"] = ver;

        UiLayoutConfig::LabelSpec acct;
        acct.ax                              = 0.0f;
        acct.ay                              = 0.0f;
        acct.align                           = 5;
        acct.hasColor                        = true;
        acct.r                               = 211;
        acct.g                               = 211;
        acct.b                               = 211;
        acct.hasShadow                       = true;
        acct.shx                             = 2;
        acct.shy                             = 2;
        acct.sr                              = 0;
        acct.sg                              = 0;
        acct.sb                              = 0;
        cfg.labelSpecs["label_user_account"] = acct;
    }

    UiScene* ui = UiScene::create(cfg);
    // D-6: the title's FORMAT is ours -- the white field is a converted SpriteStudio pack, chosen by name, not
    // recovered; the 2.x reconstruction path is gone.
#if AX_PROBE_LINE == 3
    if (whiteField)
    {
        buildAuthoredTitleFormat(ui);
        // The authored format draws; the ROW ACTIONS stay here because they need the SE bank and the scene --
        // on 3.x nothing was wired before, since the `setOnActivate` handler sits inside the 2.x block.
        self->titleInstall(ui);
    }
#endif
    return ui;
}

// ---- TitleInfoScene (id 6): tag 100 -> `getGameScene(6)`; `setButtonLayout` 0x2598798 builds the four oblong
// buttons, labels at align 5 / size 0x34 = 52 (0x2597b84); the Back button is the SUB-HEADER's, not the csv's.
static UiScene* makeTitleInfoUi(UiScene* title)
{
    const std::string RL =
        res::dir("cpk_extract/common_lang/resources/Ver101_resources_common_pretutorial/layout/title") + "/";
    const std::string RI =
        res::dir("cpk_extract/common_lang/resources/Ver101_resources_common_pretutorial/image/ui/title") + "/";
    const std::string RR  = res::dir("cpk_extract/common_lang/resources/Ver101_resources_common_pretutorial") + "/";
    const std::string RAT = res::dir("cpk_extract/apk/en__sd__resources__resources_pretutorial/image/ui/title") + "/";
    const std::string RAC = res::dir("cpk_extract/apk/common/image/ui/common") + "/";

    UiLayoutConfig cfg;
    cfg.tag = "PROBE_TITLEINFO";
    // THREE layouts: `layout_title` (only `ffbe_bg`), `layout_title_info` (the buttons) and the sub-header via
    // `setSubHeaderUi` 0x1e7f674 -> `layout/header/layout_header`, not `layout_common_subheader` (0x1e7f408).
    const std::string RH = RR + "layout/header/";
    // NOTE: this reads `s_titleWhiteField`, set by `makeTitleUi()`.
    cfg.csvs     = {layoutFamilyCsv(RL, "layout_title"), layoutFamilyCsv(RL, "layout_title_info"),
                    layoutFamilyCsv(RH, "layout_header")};
    cfg.fontPath = ClientText::defaultFontPath();  // the same face as the title's labels (see makeTitleUi)
    // The oblong buttons live in the TITLE atlas; the sub-header package (`button_middle1/2.png`,
    // `middlebutton_label_return.png`, `pagetitlebg.png`) lives in common -- `layout_header` names `common.plist`.
    const std::string RAPK = res::dir("cpk_extract/apk/common") + "/";
    // The EN overlay again, for the back button: its frame is the literal `middlebutton_label_return.png`
    // (`setSubHeaderUiBtn` 0x1e8061c/0x1e80668), so the overlay's precedence localises it (SpriteFrameCache.cpp:327).
    const std::string RAEC = res::dir("cpk_extract/apk/en__sd__resources__resources_pretutorial/image/ui/common") + "/";
    cfg.assetDirs          = {RI, RR, RAT, RAC, RAPK, RAEC};
    cfg.atlases            = {
        {"common_ext2.plist", "common_ext2.png"}, {"title.plist", "title.png"}, {"common.plist", "common.png"}};
    cfg.designH = probeResH();
    // ---- the background that PERSISTS (user decision): the client's info scene draws `ffbe_bg` unconditionally
    // (`setLayoutBackground` 0x1a1c450); we carry `PROBE_TITLE_VARIANT`'s choice over instead.
    cfg.backmost = {};
    // `_on` rows carry the SAME rect as their `_off` twin; the host's control swaps FRAMES, so building them
    // would leave the pressed graphic sitting on top permanently. `return_button_*` are the leftovers.
    cfg.hidden = {"button_1_on", "button_2_on", "button_3_on", "button_4_on", "return_button_off", "return_button_on",
                  "return_button_label",
                  // every other row of layout_title - the client's info SCENE builds none of them. The two
                  // background rows are NOT here: they are decided by the persisted-background rule below.
                  "ffbe_logo", "img_copyright", "btn_sqex", "touch_start", "label_ver", "touch_area_start", "btn_info",
                  "Label_info", "btn_support", "Label_support", "btn_login_options", "Label_login_options",
                  "btn_recover", "btn_restore", "Label_recover", "btn_fb", "icon_fb", "Label_login",
                  "label_user_account", "label_user_account_color", "btn_delete_account", "Label_delete"};
    // The ONE background the family shares: the MST image at the `ffbe_bg` rect, added by `addTitleBackground`
    // below. The four labels are TEXT from the client's loc keys; `titlebutton_label_takeover.png` is a frame.
    cfg.forceLabel            = {"button_1_txt", "button_2_txt", "button_3_txt", "button_4_txt"};
    cfg.texts["button_1_txt"] = uiText("INFORMATION");
    cfg.texts["button_2_txt"] = uiText("MENUTOP_SYSTEM_CONTACT");
    cfg.texts["button_3_txt"] = uiText("MENUTOP_SYSTEM_WHATSNEWS");
    cfg.texts["button_4_txt"] = uiText("MENUSETTING_LANG_TOP");
    for (const char* r : {"button_1_txt", "button_2_txt", "button_3_txt", "button_4_txt"})
    {
        UiLayoutConfig::LabelSpec sp;
        sp.ax             = 0.5f;
        sp.ay             = 0.5f;  // centred in the row (the client passes the row's whole rect + align 5)
        sp.align          = 5;
        sp.hasFontSize    = true;
        sp.pointSize      = 52;  // RECOVERED: w5 = 0x34 at 0x2597b88
        sp.tightContent   = true;
        sp.hasColor       = true;
        sp.r              = 255;
        sp.g              = 255;
        sp.b              = 255;
        cfg.labelSpecs[r] = sp;
    }
    // The sub-header's title label: `initSubHeader` -> `getText("TITLE_INFO")` = "Info", on `sub_header_label`
    // (already a label: no frame, fontSize 26); the banner is `sub_header` (`pagetitlebg.png`).
    cfg.texts["sub_header_label"] = uiText("TITLE_INFO");
    // `header_offset` is NOT part of this screen's header: `setSubHeaderUi` 0x1e7f674 fetches four rows only, and
    // the sole `header_offset` site (0x1e7e194, range 0x1e7e000..0x1e81000) is the home's `mypage_header.png`.
    cfg.hidden.push_back("header_offset");
    cfg.hidden.push_back("sub_header_logo");
    cfg.hidden.push_back("sub_header_result_label");
    cfg.hidden.push_back("sub_header_dvtimer");
    cfg.backmost.push_back("sub_header");

    // The sub-header is positioned RELATIVE to `sub_header_back_btn`, plus `setSubHeaderUi` 0x1e7f674's float
    // argument: y = row.y - back_btn.y + v1 (v1 = 13.0 from `initSubHeader` 0x2598610), so 960 gives -106.
    for (const char* r : {"sub_header", "sub_header_back_btn", "sub_header_back_btn_label", "sub_header_label"})
        cfg.rowYOffset[r] = -106.0f;

    // The back button's label, placed as the client does it: `setSubHeaderUiBtn` 0x1e804c4 builds it from the
    // `sub_header_back_btn` row with w = h = -1 (the frame's own size); the `_label` row is never read.
    cfg.spriteSpecs["sub_header_back_btn_label"] = {"sub_header_back_btn", /*naturalSize=*/true,
                                                    /*centreOnRefRow=*/true};

    cfg.buttons = {
        {"button_1_off", "title_button_oblong1.png", "title_button_oblong2.png"},
        {"button_2_off", "title_button_oblong1.png", "title_button_oblong2.png"},
        {"button_3_off", "title_button_oblong1.png", "title_button_oblong2.png"},
        {"button_4_off", "title_button_oblong1.png", "title_button_oblong2.png"},
        // The Back button: a SQUARE `button_middle1.png` top-left, tag -2000 via `setSubHeader`'s 4th argument
        // (`0x2598668`). Its `middlebutton_label_return.png` label is a separate baked sprite row.
        {"sub_header_back_btn", "button_middle1.png", "button_middle2.png"},
    };

    UiScene* ui = UiScene::create(cfg);
    // The SAME background sprite, at the SAME `ffbe_bg` rect, as the title drew - the invariant is one
    // background for the family rather than a different art per screen.
    if (ui)
        for (const char* bgRow : {"ffbe_bg", "title_image"})
            if (ax::Node* n = ui->firstNode(bgRow))
                n->setVisible(false);
    if (ui && !s_titleWhiteField)
        addTitleBackground(ui, s_titleBgPath, /*fade=*/false);
    if (ui)
        ui->setOnActivate([ui, title](const std::string& row) {
            if (row == "sub_header_back_btn")
            {
                // `backScene` (0x2598af8) plays the SE itself and then constructs a fresh TitleScene; this
                // host re-enables the title it kept underneath instead of rebuilding it.
                playRecoveredSe("subheader_back", "se_system_common_no_1",
                                "tag -2000 (setSubHeader arg 4) -> backScene() -> playBuiltInSe(1)");
                closeTitleInfo(title);
            }
            else if (row == "button_1_off")
                playRecoveredSe("button_1_off", "se_system_common_ok_1",
                                "INFORMATION -> playOkSe(0) + NoticeUpdateRequest (network; not modelled)");
            else if (row == "button_2_off")
                playRecoveredSe("button_2_off", "se_system_common_ok_1",
                                "CONTACT -> playOkSe(0) + CommonUtils::openContactURL() (not modelled)");
            else if (row == "button_3_off")
                playRecoveredSe("button_3_off", "se_system_common_ok_1",
                                "WHATSNEWS -> playOkSe(0) + TitleNewsScene (id 9; not modelled)");
            else if (row == "button_4_off")
                playRecoveredSe("button_4_off", "se_system_common_ok_1",
                                "LANGUAGE -> playOkSe(0) + LanguageSelectPopup (not modelled)");
        });
    return ui;
}

static void printTitleWiring()
{
    // The FULL tag -> action table, read out of `TitleScene::touchEnded` (0x1e5e0f8), which dispatches by BUTTON
    // TAG -- the `w3` that `setLayout` passes to setBtn / setBtnWithLocKey.
    printf("TITLE: recovered wiring -- `TitleScene::touchEnded` dispatches by TAG\n");
    printf("TITLE:   tag 100 btn_info            -> getGameScene(6)  TitleInfoScene\n");
    printf("TITLE:   tag 101 btn_restore         -> getGameScene(5)  TitleRecoverScene\n");
    printf("TITLE:   tag 103 btn_sqex            -> CommonUtils::openUrl(\"http://sqex-bridge.jp\")\n");
    printf("TITLE:   tag 105 touch_area_start    -> writes this+0x5f8/+0x5fc = (0,1) -- the tap-to-start request\n");
    printf("TITLE:   tag 106 btn_login_options   -> LoginServicePopup (only built when NOT logged in)\n");
    printf("TITLE:   tag 107 btn_support         -> playOkSe(1) + delayHelpShift()\n");
    printf("TITLE:   tag 109 btn_delete_account  -> confirm: SG_DELETE_ACCOUNT_WARN_TITLE/_MESSAGE\n");
    printf(
        "TITLE:   named: startGame() -> 2 InitializeScene; onTouchInfoButton -> 6; "
        "onTouchRecoverButton -> 5\n");
    printf(
        "TITLE:   not built by the client (legacy superset rows): btn_fb, icon_fb, Label_login, "
        "btn_recover, Label_login_options\n");
    printf(
        "TITLE:   wired in this host: btn_info -> the info screen (and `sub_header_back_btn` -> back); "
        "the rest are pressable but inert\n");
    // The session the title's account cluster would read. Nothing is injected into a label yet: which row
    // shows which field is NOT recovered, and guessing it would be dressing it up.
    printSession("TITLE");
}

// ---- line-agnostic view/camera helpers: a 640x960 portrait viewport and a matched orthographic camera. 3.x
// spells them `RenderView::setWindowSize`/`getRenderSize` + `Camera::configureOrthographicView`; 2.x differs.
static void probeSetWindow(float w, float h)
{
    auto rv = Director::getInstance()->getRenderView();
#if AX_PROBE_LINE == 3
    rv->setWindowSize(w, h);
#else
    rv->setFrameSize(w, h);
#endif
}

static Vec2 probeWindowSize()
{
    auto rv = Director::getInstance()->getRenderView();
#if AX_PROBE_LINE == 3
    return rv->getWindowSize();
#else
    return rv->getFrameSize();
#endif
}

static Vec2 probeRenderSize()
{
    auto rv = Director::getInstance()->getRenderView();
#if AX_PROBE_LINE == 3
    return rv->getRenderSize();
#else
    return rv->getFrameSize();  // 2.x has no separate render size
#endif
}

static Rect probeViewportRect()
{
    auto rv = Director::getInstance()->getRenderView();
#if AX_PROBE_LINE == 3
    return rv->getViewportRect();
#else
    return rv->getViewPortRect();  // 2.x spells it with a capital P
#endif
}

static void probeConfigOrthoCamera(Camera* cam, const Vec2& size, float nearPlane, float farPlane)
{
#if AX_PROBE_LINE == 3
    cam->configureOrthographicView(size, nearPlane, farPlane);
#else
    cam->initOrthographic(size.width, size.height, nearPlane, farPlane);
    cam->setPosition3D(Vec3(size.width * 0.5f, size.height * 0.5f, 0.0f));
    cam->setRotation3D(Vec3(0.0f, 0.0f, 0.0f));
#endif
}

// ---- the resolution home: TWO SPACES, NOT ONE. DESIGN 640x1136 (the client's, from the device aspect) when
// reproducing what is on screen; LAYOUT 640x960 (the `_640x960` CSVs) when reading coordinates. PROBE_RES=WxH.
static float g_probeResW = 640.0f;
static float g_probeResH = 1136.0f;  // DESIGN space (the client's). NOT the layout height -- that is 960.

float probeResW()
{
    return g_probeResW;
}
float probeResH()
{
    return g_probeResH;
}

// The TITLE family is composed by size: `loadFiles` 0x1e5879c -> `loadDispLayoutFromFileLoader` 0x1e7e020 ->
// `getLayoutCsvFileName` 0x1e869f8 appends the suffix from `initResolution` 0x1ad68b0's 0x2f3bcc8 table, not 0x2f3b9a0.

static int g_titleLayoutSize = 960;

// ---- the layout FAMILY resolver, generalised from the title to every screen that ships a per-size family:
// the client's bucket table says a hardcoded `_640x960` is wrong on a modern frame; fallback stays `_640x960`.
std::string layoutFamilyCsv(const std::string& dir, const std::string& stem)
{
    const std::string p = res::file(dir, stem + "_640x" + std::to_string(g_titleLayoutSize) + ".csv");
    if (!p.empty())
        return p;
    return res::file(dir, stem + "_640x960.csv");
}

// The FRAME is a THIRD number: DESIGN 640x1136 vs FRAME 720x1344 (insets after the guest's 720x1440), so the
// aspects differ and SHOW_ALL letterboxes ~33 px. `PROBE_FRAME` restores it; `PROBE_FRAME=design` gives 1:1.
static float g_probeFrameW = 0.0f;  // 0 = "same as the design" (the default; see applyProbeResolution)
static float g_probeFrameH = 0.0f;

// The CONTENT SCALE FACTOR is the text-resolution lever (TTF rasterises at fontSize * CSF, FontAtlasCache.cpp:67).
// The client sets it from the device; ours stays 1.0. `PROBE_CSF=0` restores, `PROBE_CSF=<v>` forces.
static void applyContentScaleFactor()
{
    const auto f  = probeWindowSize();
    const float s = std::min(f.width / g_probeResW, f.height / g_probeResH);
    // DEFAULT 1.0: `Texture2D::getContentSize()` is `pixels / CSF` (Texture2D.cpp:167), so raising it shrinks
    // every sprite (479 -> 263 px at 1.688). The corpus is the SD pack, as the live install is.
    float csf = 1.0f;
    if (const char* e = std::getenv("PROBE_CSF"))
    {
        const float forced = static_cast<float>(std::atof(e));
        if (forced > 0.0f)
            csf = forced;
    }
    (void)s;  // the design->frame scale is deliberately NOT used; see the note above
    Director::getInstance()->setContentScaleFactor(csf);
    printf("PROBE_CSF: contentScaleFactor=%.3f (design->frame %.3f, frame %.0fx%.0f, design %.0fx%.0f)\n", csf, s,
           f.width, f.height, g_probeResW, g_probeResH);
}

static void applyProbeResolution()
{
    if (const char* r = std::getenv("PROBE_RES"))
    {
        const std::string spec(r);
        const std::size_t x = spec.find('x');
        if (x != std::string::npos)
        {
            const float w = (float)std::atof(spec.substr(0, x).c_str());
            const float h = (float)std::atof(spec.substr(x + 1).c_str());
            if (w > 0.0f && h > 0.0f)
            {
                g_probeResW = w;
                g_probeResH = h;
            }
        }
    }
    // WINDOW vs DESIGN are separate: the frame is the window, the design is what the layout is authored in, and
    // SHOW_ALL letterboxes the second inside the first, as the client does; `PROBE_FRAME=design` collapses to 1:1.
    bool frameIsDesign = (g_probeFrameW <= 0.0f || g_probeFrameH <= 0.0f);
    if (const char* fr = std::getenv("PROBE_FRAME"))
    {
        const std::string spec(fr);
        if (spec == "design" || spec == "0")
            frameIsDesign = true;
        else
        {
            const std::size_t x = spec.find('x');
            if (x != std::string::npos)
            {
                const float w = (float)std::atof(spec.substr(0, x).c_str());
                const float h = (float)std::atof(spec.substr(x + 1).c_str());
                if (w > 0.0f && h > 0.0f)
                {
                    g_probeFrameW = w;
                    g_probeFrameH = h;
                    frameIsDesign = false;
                }
            }
        }
    }
    const float winW = frameIsDesign ? g_probeResW : g_probeFrameW;
    const float winH = frameIsDesign ? g_probeResH : g_probeFrameH;
    probeSetWindow(winW, winH);
    Director::getInstance()->getRenderView()->setDesignResolutionSize(
        g_probeResW, g_probeResH, frameIsDesign ? ResolutionPolicy::EXACT_FIT : ResolutionPolicy::SHOW_ALL);
    applyContentScaleFactor();
    // The title layout suffix is selected by the client's OWN link-1 cascade, from the aspect ratio, so it
    // tracks the design height (see `layoutFamilyCsv`'s header for the chain). `PROBE_TITLE_SIZE` forces one.
    g_titleLayoutSize = 960;
    if (g_probeResH == 960.0f || g_probeResH == 1024.0f || g_probeResH == 1136.0f)
        g_titleLayoutSize = (int)g_probeResH;
    if (const char* ts = std::getenv("PROBE_TITLE_SIZE"))
    {
        const int v = std::atoi(ts);
        if (v == 960 || v == 1024 || v == 1136)
            g_titleLayoutSize = v;
    }
}

// The scale between a design pixel and a window pixel -- THE number for any comparison against the APK:
// at 1.000 the two are comparable, anything else invalidates it (RE_VERIFICATION_IDIOMS B7); it prints at frame 1.
static void printProbeResolution()
{
    const Vec2 win      = probeWindowSize();
    const float s       = std::min(win.width / g_probeResW, win.height / g_probeResH);
    const bool oneToOne = s > 0.999f && s < 1.001f;
    // What the letterbox costs, in whole pixels, so "a bit taller" is a number rather than an impression.
    const float barX = std::max(0.0f, (win.width - g_probeResW * s) * 0.5f);
    const float barY = std::max(0.0f, (win.height - g_probeResH * s) * 0.5f);
    printf(
        "PROBE_RES: DESIGN=%.0fx%.0f FRAME=%.0fx%.0f policy=%s design_to_frame=%.3f "
        "letterbox=%.0f,%.0f%s\n"
        "           | LAYOUT CSVs are a THIRD axis (bucket family = %d, resolved by layoutFamilyCsv) "
        "-- independent of the frame\n",
        g_probeResW, g_probeResH, win.width, win.height, oneToOne ? "EXACT_FIT" : "SHOW_ALL", s, barX, barY,
        oneToOne ? "  (1:1, content to the edges)" : "  (design letterboxed & centred in the frame)",
        g_titleLayoutSize);
    fflush(stdout);
}

// The enemy party's sprites, one per battle unit at its own home -- the wave boundary re-runs this. The art comes
// from the STATE so the sprite, the anchor and the unit the damage lands on cannot disagree.
void MainScene::spawnEnemySprites()
{
    if (_battleFieldNode == nullptr || _battleState == nullptr)
        return;
    const std::string monsterDirOverride = envStr("PROBE_MONSTER_DIR", "");
    for (const BattleUnitState& e : _battleState->enemies())
    {
        const std::string artDir = monsterDirOverride.empty() ? resolveMonsterArtDir(e.artId) : monsterDirOverride;
        if (artDir.empty())
        {
            printf(
                "BATTLE: enemy sprite slot %d art=%d -- NO pack under common_lang/monster carries "
                "monster_anime_%d.png; the unit stays in the state and is NOT drawn\n",
                e.slot, e.artId, e.artId);
            continue;
        }
        if (auto* m = EdgeAnimePlayer::create(e.artId, "idle", artDir))
        {
            m->setScale(_battleUnitScale);
            m->setPosition(e.home);
            _battleFieldNode->addChild(m, 0);
            // `MonsterUnit::fadeIn` 0x1b653ac: opacity 0, then a 0.5 s FadeIn.
            m->fadeTo(0.0f, 0.0f);
            m->fadeTo(0.5f, 1.0f);
            _enemySprites.emplace_back(e.slot, m);
            printf("BATTLE: enemy sprite slot %d art=%d '%s' at (%.0f,%.0f) <- %s\n", e.slot, e.artId, e.name.c_str(),
                   e.home.x, e.home.y, artDir.c_str());
        }
        else
            printf("BATTLE: enemy sprite FAILED: slot %d art=%d dir=%s\n", e.slot, e.artId, artDir.c_str());
    }
    if (_battleState->enemies().size() > 1)
        printf("BATTLE: %zu enemy units; the name label is bound to slot 1\n", _battleState->enemies().size());
    if (!_battleState->enemies().empty())
        printf("BATTLE: the enemies fade in over 0.5 s (`MonsterUnit::fadeIn` 0x1b653ac)\n");
}

bool MainScene::waveContinue()
{
    BattleWave::Advance step = _battleWave->afterClear();
    for (int guard = 0; guard < 8 && step.step == BattleWave::Step::Scene; ++guard)
    {
        printf("WAVEBATTLE: %s\n", step.why.c_str());
        step = _battleWave->afterClear();
    }
    if (step.step == BattleWave::Step::Battle)
    {
        startNextWave(step.phase);
        return true;
    }
    if (step.step == BattleWave::Step::Blocked)
        printf("WAVEBATTLE: the walk GUARD tripped -- %s\n", step.why.c_str());
    printf("WAVEBATTLE: the chain ends at phase %d (%s) -- the scene's end path runs\n", step.phase, step.why.c_str());
    return false;
}

void MainScene::startNextWave(int phase)
{
    // `WaveBattleScene::switchWaveBattleProgress` 0x2050590: `playSystemSe(0x46)`, `setDefaultPosition`,
    // `clearBattle(true)`, `removeMask`, `animationWaveBattle` 0x20505f8 -- the animation is NOT built here.
    printf(
        "WAVEBATTLE: switchWaveBattleProgress 0x2050590 -> phase %d -- cue 0x46 (not staged by name), "
        "`clearBattle(true)`; `setDefaultPosition` and the wave animation are NOT applied (the actors return "
        "home on their own action end)\n",
        phase);
    if (_battleActors)
        _battleActors->removeTargets();
    for (const auto& [slot, sprite] : _enemySprites)
        if (sprite != nullptr)
            sprite->removeFromParent();
    _enemySprites.clear();

    _battleState->resetForNextWave();
    _battleInputs->phase  = phase;
    _battleInputs->battle = resolveBattle(_battleInputs->missionId, phase, _battleInputs->contentSeed);
    if (!_battleInputs->battle.ok)
    {
        // The fixture is a SLICE, so the phase the walk asks for may not be the row we hold. Retry once at the
        // lowest phase we do hold, and say so -- refusing a fight we could run is worse than naming the fallback.
        const int first = firstPhaseOf(_battleInputs->missionId);
        if (first > 0 && first != phase)
        {
            logx::emit(logx::Cat::Content, logx::Level::Warn, "content.missing",
                       "the phase the walk asked for is not in the fixture; resolving the lowest row we hold",
                       {logx::Field{"mission", std::to_string(_battleInputs->missionId)},
                        logx::Field{"phase", std::to_string(phase)}, logx::Field{"resolved", std::to_string(first)}});
            _battleInputs->phase  = first;
            _battleInputs->battle = resolveBattle(_battleInputs->missionId, first, _battleInputs->contentSeed);
        }
    }
    const int spawned = _battleState->buildEnemyParty(*_battleInputs, _battleCanvasH);
    // A fresh battle: a fresh roll stream and no unit pre-rolled. Without this a second battle in the same process
    // would reuse the first one's stamps (the `isBattleEnd` grace taught that lesson).
    battleloot::seed(0x9e3779b9u ^ static_cast<unsigned>(_battleState->enemies().size() * 2654435761u));
    // Reset, do NOT infer from hpMax: the party was just built and `hpMax` is not filled yet, so `hpMax <= 0`
    // marked every enemy ended and no kill produced loot. The three death fields return to their ctor values.
    for (BattleUnitState& e : _battleState->enemies())
    {
        e.state           = 0;
        e.badStateFrames  = 0;
        e.deadStateFrames = 0;
    }
    // The phase-derived configuration is per-phase (`BattleState`'s identity block): rebuild it with the party
    // and bag provenance kept, or the new wave would fight under the previous phase's bgm/limit/surprise.
    _battleState->applyWaveSetup(*_battleInputs);
    logBattleKind();
    _battleState->setWavePhase(phase);
    _battleState->setWaveOrder(_battleWave->order());
    _battleState->setBattleResult(0);
    _battleEndHandled = false;
    _winScriptTried   = false;
    _scriptPageShown.clear();
    if (_battleScript != nullptr)
        _battleScript->abort();
    if (!_scriptPageShown.empty() && _skillBanner != nullptr)
        _skillBanner->setVisible(false);
    _scriptPageShown.clear();
    _lastTurnDamage = 0;
    _lastTurnChain  = 0;
    if (spawned <= 0)
    {
        // An empty enemy party reads as "the enemy ended" in `BattleParty::isEndBattle`, which would hand the chain
        // a free win -- so it sets NO result at all. The turn then refuses with this reason instead of inventing one.
        _battleContentUnresolved = true;
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   "the phase resolved 0 enemy unit(s); the battle is unresolved, not won",
                   {logx::Field{"mission", std::to_string(_battleInputs->missionId)},
                    logx::Field{"phase", std::to_string(phase)}});
        _battleEndHandled = true;
        _winScriptTried   = true;
        return;
    }
    _battleContentUnresolved = false;
    // A wave is a battle: `initBattle` re-seeds the counters and the entry machine runs states 1..8 again.
    BattleTurn::setStartBattle(false);
    BattleTurn::seed(*_battleState, _battleState->setup().unawares,
                     "the wave's own phase row (`WaveBattleScene` re-runs `BattleScene::initBattle`)", false);
    _battleEntry.restart();
    spawnEnemySprites();
    if (_turnResult != nullptr)
        _turnResult->dismiss();
    if (_ui != nullptr && !_battleState->enemies().empty())
        _ui->setRowText("monster_name", _battleState->enemies()[0].name);
    if (!_preTurnFixture.empty())
    {
        const int armed = BattleStartQueue::arm(*_battleState, _preTurnFixture);
        printf("WAVEBATTLE: the pre-turn queue re-armed for the new battle -- %d instance(s)\n", armed);
    }
    if (_battleActors)
        for (const auto& [slot, sprite] : _enemySprites)
        {
            const BattleUnitState* es = _battleState->enemySlot(slot);
            _battleActors->addTarget(slot, sprite, es && !es->name.empty() ? es->name.c_str() : "enemy",
                                     es ? es->attackMoveType : 1, es ? es->moveSpeed : 0,
                                     es ? es->moveOffset : std::string());
        }
    if (_enemyHpBar != nullptr)
        if (const BattleUnitState* e = _battleState->enemySlot(1))
            static_cast<BattleHpBar*>(_enemyHpBar)
                ->setPercent(e->hpMax > 0 ? (float)e->hp / (float)e->hpMax : 0.0f, false);
    fflush(stdout);
}

void MainScene::startScript(int event)
{
    if (_battleScript == nullptr || _battleInputs == nullptr)
        return;
    const std::string& sid = _battleInputs->battle.phase.scriptId;
    _scriptPageShown.clear();
    if (sid.empty())
    {
        printf("BATTLESCRIPT: the phase carries no `V2mCH5UR` -- no script for event %d (`getScript` returns null)\n",
               event);
        return;
    }
    printf("BATTLESCRIPT: script %s, event %d (`getStartEvent`/`getWinEvent` -> `getScript`)\n", sid.c_str(), event);
    if (_battleScript->load(std::atoll(sid.c_str()), event))
        _battleScript->begin();
}

static constexpr int kBattleContentSlot = 10;  // client wave-battle content band
static constexpr int kBattleOverlaySlot = 35;  // battle info/menu overlay band

// Per-slot 20-step fade (13 updates each way), the battle entry/exit pair (battle architecture §5).
static SlotTransition modeFadeTransition()
{
    SlotTransition t;
    t.slideWork      = false;
    t.slideSubHeader = false;
    t.fadeStep       = 20;
    return t;
}

void MainScene::buildBattleScreen(UiSlotHost& host)
{
    _battleMode = true;
    _partyUnitIds.clear();
    _enemySprites.clear();
    _battleItems.clear();
    _dropResults.clear();
    _pickedCmd.clear();
    _pickedSkillId.clear();
    _battleEntry    = BattleEntry{};
    _winScriptTried = false;
    _scriptPageShown.clear();
    _battleContentUnresolved = false;
    _battleEndHandled        = false;
    _waveClearFrames         = -1;
    _celebrationFrames       = -1;
    _actionDamage            = 0;
    _actionElements.clear();
    _auxSkillId            = 0;
    _actionAttackType      = 1;
    _actionAttackTypeKnown = true;
    _auxActionType         = 0;
    _auxCasterEnemy        = false;
    _skillBannerFrames     = 0;
    _lastTurnDamage        = 0;
    _lastTurnChain         = 0;
    _abilitySlot           = 0;
    _reserveSlot           = 0;
    _censusEvery           = 0;
    _censusNext            = 0;
    _preTurnFixture.clear();
    _battleUnitScale = 1.7f;
    _battleCanvasH   = 960.0f;
    // Portrait design (640x960/1024/1136), like the game and UI probe; policy REPORTED (EXACT_FIT vs SHOW_ALL).
    const float sBattle = std::min(probeWindowSize().width / probeResW(), probeWindowSize().height / probeResH());
    printf("BATTLE: window=%.0fx%.0f design=%.0fx%.0f %s (view scale %.3f)\n", probeWindowSize().width,
           probeWindowSize().height, probeResW(), probeResH(),
           (sBattle > 0.999f && sBattle < 1.001f) ? "EXACT_FIT" : "SHOW_ALL", sBattle);
    // Position in the FIXED design space, not `getVisibleSize()`: the scene is not running yet, so the
    // camera still holds the startup canvas (measured: 1280x720, which pushed the enemy off-screen).
    const float W = probeResW(), H = probeResH();
    // The battle rows' OWN space is 960 tall, whatever the design is: the shared layout is authored
    // once and the family file then offsets it (below). Keep the two apart.
    constexpr float LH = 960.0f;

    // ---- the battle canvas: the family file's authored `main_canvas` row (`setMainCanvasOffset` 0x1e86b78,
    // the canvas offset), read from the client's own family choice (`layoutFamilyCsv`).
    float canvasX = 0, canvasY = 0, canvasW = 640, canvasH = LH;
    {
        const std::string family =
            layoutFamilyCsv(res::dir("cpk_extract/apk/layout/layout/battle") + "/", "layout_battle");
        if (readMainCanvasRow(family, canvasX, canvasY, canvasW, canvasH))
            printf("BATTLE: main_canvas %s -> (%.0f,%.0f) %.0fx%.0f\n", family.c_str(), canvasX, canvasY, canvasW,
                   canvasH);
        else
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("BATTLE: main_canvas row NOT FOUND in %s -- canvas at (0,0)", family.c_str()),
                       {{"logical", family}, {"kind", "layout_row"}});
    }
    auto* battleCanvas = Node::create();
    _battleCanvasNode  = battleCanvas;
    // The row is a TOP-LEFT rect: the canvas node's anchor is bottom-left (0,0), so its layout placement
    // point is the row's BOTTOM-left corner; `placeNodeAnchor` flips y.
    layout::placeNodeAnchor(battleCanvas, layout::LayoutFrame::root(H), {canvasX, canvasY + canvasH}, {0.0f, 0.0f});
    battleCanvas->setCascadeOpacityEnabled(true);
    host.slot(kBattleContentSlot)->addChild(battleCanvas);
    printf("BATTLE: canvas at (%.0f,%.0f) in a %.0fx%.0f design\n", battleCanvas->getPositionX(),
           battleCanvas->getPositionY(), W, H);

    // The theater vs the UI: the shake moves only the FIELD -- background, units, effects -- not the bars or
    // tiles. `GameUtils::shakeLayer` moves `GameLayer::getLayer(2..5)`; this node is the host's equivalent.
    auto* battleField = Node::create();
    battleCanvas->addChild(battleField, 0);
    _battleFieldNode = battleField;
    _battleCanvasH   = canvasH;

    // The per-turn result banner: the ordinary `BattleScene::showTurnResult` path -- the DmgRank SS5 motion
    // is event-only (`getBattleType() == 5`). Field rect `BattleManager::getFieldRect` = (0,0,640,526).
    {
        const std::string mokujinDir =
            res::dir("cpk_extract/en/resources/Ver202_resources/spritestudio/battle_mokujin_animation");
        const std::string anitxtAtlas =
            res::path("cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/quest/quest_ext3.plist");
        _turnResult = BattleTurnResult::create(mokujinDir, anitxtAtlas, BattleTurnResult::Mode::Ordinary);
        if (_turnResult != nullptr)
        {
            _turnResult->setFieldRect(canvasW, 526.0f, canvasH);
            battleField->addChild(_turnResult, 5);  // the client's composite is on GameLayer, z 5
        }
        else
            printf("BATTLE: the turn-result banner could not be built (see BATTLETURNRESULT above)\n");
    }
    // The quest-cleared composite: `initWaveBattleClear` 0x204fe04 -> `addPlayer` 0x20501ac on layer 5.
    _clearBanner = BattleClearBanner::create(battleField);

    // The enemy's field scale: the recovered dot-mode value (1.7f, `HomeScene::setUnitDot` 0x1e54c44). The
    // monster art is authored smaller, so the same scale reads correctly smaller.
    const float us   = (float)std::atof(envStr("PROBE_UNIT_SCALE", "1.7").c_str());
    _battleUnitScale = us;

    // ---- the handover record, resolved before anything renders: one input, every probe named (BattleInputs.h).
    // The party's precedence is `resolveParty`'s: probe -> departure loadout -> the save's deck -> the fixture.
    const int actedSlot = std::atoi(envStr("PROBE_ACTED_SLOT", "0").c_str());
    _battleInputs       = std::make_unique<BattleInputs>(resolveBattleInputs(actedSlot));
    _battleInputs->print("BATTLEINPUTS");
    const std::vector<BattleUnitInput>& party = _battleInputs->units;
    // The battle's own state, built here from the record -- the client configures a battle before anything
    // renders (`initializeChild` 0x1aefd94 -> `PlayerParty::entry` 0x1ae5bf4 -> `initializeStatus` 0x1c22a4c).
    _battleState      = std::make_unique<BattleState>();
    _lastTurnDamage   = 0;
    _lastTurnChain    = 0;
    _battleEndHandled = false;
    _battleState->buildPlayerParty(*_battleInputs);
    // The mission's phase chain: `WaveBattleScene` builds the list at initialize and `initWaveBattleParams`
    // 0x1c3b654 zeroes the counters; this battle is the phase the record selected.
    _battleWave   = std::make_unique<BattleWave>();
    _battleScript = std::make_unique<BattleScript>();
    // `setAiFlg(dispOrder, index, 1)` 0x1beee10 -> `[unit+0xb38 + index*4] = 1`; the walker only decides.
    _battleScript->setAiFlgHook([this](int dispOrder, int index) {
        if (_battleState == nullptr)
            return;
        BattleUnitState* u = _battleState->enemySlot(dispOrder);
        if (u == nullptr || index < 0 || index >= static_cast<int>(u->aiFlags.size()))
        {
            printf("BATTLESCRIPT: cmd 17 setAiFlg(%d, %d) is out of range -- NOT written\n", dispOrder, index);
            return;
        }
        u->aiFlags[static_cast<std::size_t>(index)] = 1;
        printf("BATTLESCRIPT: cmd 17 -- enemy dispOrder %d aiFlags[%d] = 1 (the client's `+0xb38` write)\n", dispOrder,
               index);
    });
    const BattleWave::Step waveStart = _battleWave->init(_battleInputs->missionId, _battleInputs->phase);
    _battleState->setWavePhase(_battleWave->phase());
    _battleState->setWaveOrder(_battleWave->order());
    if (waveStart != BattleWave::Step::Battle)
        printf(
            "WAVEBATTLE: the walk from phase %d ended in step %d BEFORE a battle (End=%d, Blocked=%d) -- the "
            "enemy content has nothing to resolve\n",
            _battleInputs->phase, static_cast<int>(waveStart), static_cast<int>(BattleWave::Step::End),
            static_cast<int>(BattleWave::Step::Blocked));
    // Only a BATTLE step re-reads the walk's phase. On End/Blocked `phase()` is past the list (or the refused
    // row); re-resolving it replaced a valid phase with the default bg and no enemies.
    if (waveStart == BattleWave::Step::Battle && _battleWave->phase() != _battleInputs->phase)
    {
        printf(
            "WAVEBATTLE: the selected phase %d is a scene -- the first BATTLE is phase %d; the enemy content "
            "resolves from there\n",
            _battleInputs->phase, _battleWave->phase());
        _battleInputs->phase = _battleWave->phase();
        _battleInputs->battle =
            resolveBattle(_battleInputs->missionId, _battleInputs->phase, _battleInputs->contentSeed);
    }
    // The battle's own touch rule (BattleTouch.h) -- the flick. Created before the UI so `cfg.onPointer` can
    // capture it; its surface is the unit TILES, registered from the loaded layout (tags 100..105).
    auto battleTouch = std::make_shared<BattleTouch>();
    // the per-slot picked skill (0 = none) -- a menu pick records the row's id + reserved command
    // here, and the action's invocation reads them. Sized before any slot can be picked.
    _pickedCmd.assign(party.size() + 1, 0);
    _pickedSkillId.assign(party.size() + 1, 0);
    std::vector<BattleTouch::Unit> battleUnits;
    for (std::size_t i = 0; i < party.size(); ++i)
    {
        _partyUnitIds.push_back(party[i].masterId);  // slot i+1 -> unit id, for the right flick's menu
        printf("BATTLE: party %zu id=%d inst=%lld lv=%d name=%s%s · limit burst %d/%d · learned %zu\n", i + 1,
               party[i].masterId, party[i].instanceId, party[i].level, party[i].name.c_str(),
               party[i].acted ? " [acted]" : "", party[i].lbId, party[i].lbLevel, party[i].learned.size());
    }

    // ---- the enemy party: `MissionPhaseMst.BattleGroupID -> BattleGroupMst -> MonsterMst -> MonsterPartsMst`
    // (`entry` 0x1ae2308), resolved by the record; the art pack stays a probe (a vintage choice, not state).
    if (_battleState != nullptr)
        _battleState->buildEnemyParty(*_battleInputs, canvasH);
    logBattleKind();
    if (_battleState != nullptr)
        applyBattleProbes(*_battleState);
    // `PROBE_AI_CENSUS=1` -- every `F_AI_MST` row through the shipping term evaluator, once, then the run
    // continues normally. The numbers it prints are the coverage claim, so no doc has to carry one.
    if (const char* e = std::getenv("PROBE_AI_CENSUS"))
    {
        if (*e != '\0' && std::string(e) != "0" && _battleState != nullptr)
        {
            printf(
                "AICENSUS: walking every `F_AI_MST` row through the term evaluator (state: %zu player(s), "
                "%zu enemy unit(s))\n",
                _battleState->party().size(), _battleState->enemies().size());
            battleAiCensus(*_battleState);
        }
    }
    // `PROBE_AI_CENSUS_EVERY=<frames>`: the same walk again as the battle's own state moves (damage, buffs,
    // flags). Every state it runs in is one the game produced, so a diff between snapshots is evidence.
    if (const char* e = std::getenv("PROBE_AI_CENSUS_EVERY"))
    {
        const int every = std::atoi(e);
        if (every > 0 && _battleState != nullptr)
        {
            _censusEvery = every;
            _censusNext  = every;
        }
    }
    // `PROBE_LB_ROW=<lbId>,<level>` (viewing only) prints the row the LB ACTION reads -- the base row's
    // effect/damage tokens with `F_LIMITBURST_LV_MST`'s per-level param and cost overlaid.
    if (const char* e = std::getenv("PROBE_LB_ROW"))
    {
        const std::string spec  = e;
        const std::size_t comma = spec.find(',');
        const long long id      = std::atoll(spec.substr(0, comma).c_str());
        const int lv            = comma == std::string::npos ? 1 : std::atoi(spec.c_str() + comma + 1);
        const SkillEffectRow r  = limitBurstEffectRow(id, lv);
        printf(
            "PROBE_LB_ROW: id %lld level %d found=%s param='%s' cost=%d lbLevel=%d effect='%s' damage='%s'"
            " | %s\n",
            id, lv, r.found ? "yes" : "NO", r.paramCsv.c_str(), r.lbCost, r.lbLevel, r.raw.c_str(), r.damageRaw.c_str(),
            r.why.c_str());
    }
    // The configuration record the state was built with (`BattleState`'s identity block), printed with every
    // extrinsic value's source named. One input: the record above.
    if (_battleState != nullptr)
    {
        _battleState->setup().print("BATTLESETUP");
        printf(
            "BATTLESETUP: mission/phase/content-seed <- %s; `BattleState` is a singleton (0x1c3ae9c) whose "
            "+0xb8/+0x70/+0xf4 block this record mirrors\n",
            _battleInputs->missionSource.c_str());
    }
    // ---- the background: `MissionBattleManager::setBackGround` 0x1af8774 draws the row's `BgImage` as a
    // top-left plate at y = canvasOffY - 336, then `BattleBgUtil::setBattleBgEffect(spec, z=2, ...)`; PROBE_BG.
    const std::string bgOverride = envStr("PROBE_BG", "");
    // The PHASE ROW's bg id (`DYTx1Is3` -> F_BATTLE_BG_MST), not the 100022 fallback: the vortex trial carries
    // 100741 -> `battle_bg_0074_01.jpg`, and the default row is a different plate.
    const int phaseBgId     = _battleInputs != nullptr ? _battleInputs->battle.phase.bg : 0;
    const BattleBgRow bgRow = battleBgRow(phaseBgId);
    std::string bgPath      = bgOverride;
    if (bgPath.empty() && bgRow.found)
        bgPath = resolveBattleBgFile(bgRow.image);
    const float bgTopY = H + 336.0f - canvasY;  // the client's (canvasOffY − 336), flipped to y-up
    if (auto* bg = bgPath.empty() ? nullptr : Sprite::create(bgPath))
    {
        const Size tex    = bg->getTexture()->getContentSize();
        const float cropW = std::min(tex.width, W);
        bg->setTextureRect(Rect((tex.width - cropW) * 0.5f, 0.0f, cropW, tex.height));
        bg->setAnchorPoint(Vec2(0, 0));
        bg->setPosition(Vec2(0, bgTopY - bg->getContentSize().height));
        battleField->addChild(bg, -10);
        printf("BATTLE: bg plate=%s tex=%.0fx%.0f -> %.0fx%.0f top=%.0f (client y=%+.0f)\n", bgPath.c_str(), tex.width,
               tex.height, bg->getContentSize().width, bg->getContentSize().height, bgTopY, canvasY - 336.0f);
        if (bgOverride.empty() && bgRow.found && !bgRow.effectInfo.empty())
            // The module's anchor is the layer's top edge (world = anchor - texH/2 - yOffset), reproducing
            // the client's setPosition; z is NEGATIVE so the backdrop sits under the field actors.
            BattleBg::startLayers("BATTLE", battleField, W, bgTopY, bg->getContentSize().height, bgRow.effectInfo, -9);
        printf("BATTLE: bg row %lld (phase id %d)%s\n", bgRow.rowId, phaseBgId,
               bgRow.found ? "" : " -- NOT FOUND, the plate above is the probe/default");
    }
    else
        printf("BATTLE: bg FAILED: %s\n", bgPath.c_str());
    // The entry's state 1 owns the client's BGM call (`initBattle` 0x1e410c4 -> `playLocalBgm`).
    _battleEntry.setOnInit([this]() {
        if (_battleState != nullptr)
            startBattleBgm(_battleState->setup().battleBgmId);
    });
    // `readyBattle` 0x1e3ec50 -> `BattleScriptList::getStartEvent()`: the phase's script, event 1.
    _battleEntry.setOnReady([this]() { startScript(1); });
    spawnEnemySprites();

    // PROBE (viewing aids, NOT battle logic): `PROBE_HP=<slot>:<hp>[,...]` seeds the party's current HP and
    // `PROBE_ENEMY_HP=<hp>` the enemy's; the state is the only place they write.
    if (_battleState != nullptr && std::getenv("PROBE_HP") != nullptr)
    {
        std::istringstream in(std::getenv("PROBE_HP"));
        std::string item;
        while (std::getline(in, item, ','))
        {
            const std::size_t colon = item.find(':');
            if (colon == std::string::npos)
            {
                printf("PROBE_HP: '%s' is not slot:hp -- ignored\n", item.c_str());
                continue;
            }
            const int slot    = std::atoi(item.substr(0, colon).c_str());
            const long long v = std::atoll(item.substr(colon + 1).c_str());
            if (auto* u = _battleState->playerSlot(slot))
            {
                u->hp = v;
                printf("BATTLE: PROBE_HP slot %d -> %lld/%lld\n", slot, u->hp, u->hpMax);
            }
            else
                printf("PROBE_HP: slot %d is out of range -- ignored\n", slot);
        }
    }
    // `PROBE_MP=<slot>:<mp>[,...]` -- the same viewing aid for MP, which is what the ability menu's
    // `lack_mp` gate reads (`isUseMagic` order 5 compares it against the skill's own cost).
    if (_battleState != nullptr && std::getenv("PROBE_MP") != nullptr)
    {
        std::istringstream in(std::getenv("PROBE_MP"));
        std::string item;
        while (std::getline(in, item, ','))
        {
            const std::size_t colon = item.find(':');
            if (colon == std::string::npos)
            {
                printf("PROBE_MP: '%s' is not slot:mp -- ignored\n", item.c_str());
                continue;
            }
            const int slot    = std::atoi(item.substr(0, colon).c_str());
            const long long v = std::atoll(item.substr(colon + 1).c_str());
            if (auto* u = _battleState->playerSlot(slot))
            {
                u->mp = v;
                printf("BATTLE: PROBE_MP slot %d -> %d/%d\n", slot, u->mp, u->mpMax);
            }
            else
                printf("PROBE_MP: slot %d is out of range -- ignored\n", slot);
        }
    }
    if (_battleState != nullptr && std::getenv("PROBE_ENEMY_HP") != nullptr)
    {
        // `PROBE_ENEMY_HP=<hp>[,<slot>]` -- the slot defaults to 1 (the original form). Setting an enemy BELOW
        // its maximum is what makes a DRAIN observable: the caster heals itself, so its bar has to have room.
        const std::string spec  = std::getenv("PROBE_ENEMY_HP");
        const std::size_t comma = spec.find(',');
        const long long hp      = std::atoll(spec.substr(0, comma).c_str());
        const int slot          = comma == std::string::npos ? 1 : std::atoi(spec.substr(comma + 1).c_str());
        if (auto* e = _battleState->enemySlot(slot))
        {
            // The MAX travels with the HP: `decHp` caps at `hpMax` (`decHp(long long)` 0x1bd24b0), so writing
            // hp alone snapped every hit back to the old maximum (`30000 -> 100`, capped at 100).
            e->hp = hp;
            if (hp > e->hpMax)
                e->hpMax = hp;
            printf("BATTLE: PROBE_ENEMY_HP -> enemy slot %d: %lld/%lld\n", slot, e->hp, e->hpMax);
        }
        else
            printf("PROBE_ENEMY_HP: no enemy state at slot %d to write\n", slot);
    }
    // `PROBE_DUMMY=<slot>` -- the client's OWN dummy mechanism: `isDmgRankTarget()` (vtable slot 457,
    // `DmgRankMonsterUnit` 0x1c321b8) makes `decHp` subtract 0 (0x1bd12c0) while the counters still accrue.
    if (_battleState != nullptr && std::getenv("PROBE_DUMMY") != nullptr)
    {
        const int slot = std::atoi(std::getenv("PROBE_DUMMY"));
        if (auto* e = _battleState->enemySlot(slot))
        {
            e->dmgRankTarget = true;
            printf(
                "BATTLE: PROBE_DUMMY -> enemy slot %d '%s' is a DmgRankTarget: HP held, damage counters "
                "accrue (the client's own 0x1bd12a8 branch)\n",
                slot, e->name.c_str());
        }
        else
            printf("PROBE_DUMMY: no enemy state at slot %d to mark\n", slot);
    }

    // The pre-turn phase and the turn machine, observable before either is drivable: the client seeds the
    // side in `initBattle`, drains the battle-start queues, then turn 1 (`PROBE_PRETURN`, `PROBE_TURN`).
    if (_battleState != nullptr)
    {
        const bool surprise = _battleState->setup().unawares;  // `BattleState+0x85`, the real field
        const bool verbose  = std::getenv("PROBE_TURN") != nullptr || std::getenv("PROBE_TURN_LIVE") != nullptr ||
                              std::getenv("PROBE_PRETURN") != nullptr;
        BattleTurn::seed(
            *_battleState, surprise,
            surprise ? "`BattleState+0x85` (`getScenarioBattleUnawaresFlg`) set by PROBE_SURPRISE=1 -- **AUTHORED "
                       "for this run**: the value was generated server-side and exists in no client artifact "
                       "(mechanics_research/turn_order_re.md §7.14)"
                     : "`BattleState+0x85` (`getScenarioBattleUnawaresFlg`) is 0 (PROBE_SURPRISE absent or 0) -- so "
                       "`setStartTurn` (`setNowTurn(1)`, 0x1b0ae98-a4) is the last word and `nowTurn` stays 1. "
                       "Named, not concluded: the client's OR also reads the scene's vcall 0x948 and the phase "
                       "row carries its own `UnawaresFlg` (+0xa4); the host reads neither "
                       "(state_inventory.md §2.2)",
            verbose);
    }

    // `PROBE_PRETURN=1` arms each unit's battle-start queue from the authored fixture and drains it, printing
    // every value consulted; `BattleStartQueue.h` carries the rules, `PROBE_PRETURN_ARM_ONLY=1` stops at the arm.
    if (_battleState != nullptr)
        loadPassiveFixture(*_battleState, envStr("PROBE_PASSIVE_FIXTURE", hostDir() + "/passive_fixture.tsv"));
    // the AUTHENTIC assignment, separate from the probe's arm -- an enemy whose part carries a
    // passive set (`MonsterPartsMst` `jmKe42Yg`) gains exactly the passives the tables name.
    const int authPassives = loadMonsterPassives(*_battleState);
    if (authPassives > 0)
        printf("PASSIVE: %d authentic monster passive instance(s) from the parts' own sets\n", authPassives);
    // The player half: the learned special abilities whose command type is 1, through
    // `setEquipPassive`'s own route (the equipment/materia share is named in the declaration).
    const int playerPassives = loadPlayerPassives(*_battleState);
    if (playerPassives > 0)
        printf(
            "PASSIVE: %d player passive instance(s) from the learned, equipment and vision-card routes "
            "(command type 1)\n",
            playerPassives);
    // The equip percents, resolved once (the list is complete at battle start): perA =
    // `getOneHandOrTwoHandsStatsuUpPer(3, 1)` 0x1c2c058 (list 13); perB = list 69, not modelled, so 0 (0x1c2bab4).
    if (_battleState != nullptr)
    {
        for (int slot = 1; slot <= 8; ++slot)
        {
            BattleUnitState* u = _battleState->playerSlot(slot);
            if (u == nullptr)
                continue;
            const int per   = u->passives.equipAtkUpPer(equipForPassive(*u));
            u->atkEquipPer  = per;
            u->atkEquipPer2 = 0;
            if (per != 0)
                printf(
                    "BATTLE: unit %d '%s' equip ATK +%d%% on the %lld equipment ATK (the client's list-13 "
                    "both-hands term, `getBothHandsUpPer`)\n",
                    u->unitId, u->name.c_str(), per, u->atkEquip);
            if (u->passives.exist(14))
                printf(
                    "BATTLE: unit %d '%s' carries a DUAL-WIELD passive -- `getDualWieldStatusupPer` (list 69) is "
                    "not modelled, so its equip percent stays 0 and the ATK total is LOW\n",
                    u->unitId, u->name.c_str());
        }
    }

    // `PROBE_FIELD=<fieldID>[,<fieldType>]` -- instantiate a field-effect area from `F_FIELD_EFFECT_MST` through
    // the same reader the summon-beast and script writers use. ADDED ONCE: a per-frame add resets `restTurn`.
    static bool fieldParsed = false;
    if (!fieldParsed && std::getenv("PROBE_FIELD") != nullptr)
    {
        fieldParsed   = true;
        const char* e = std::getenv("PROBE_FIELD");
        const std::string spec(e);
        const std::size_t comma = spec.find(',');
        const int fieldId       = std::atoi(spec.substr(0, comma).c_str());
        const int fieldType     = comma == std::string::npos ? 0 : std::atoi(spec.c_str() + comma + 1);
        BattleFieldEffectArea area;
        std::string why;
        if (loadFieldEffectRow(fieldId, fieldType, &area, &why))
        {
            const BattleFieldEffectArea* added = BattleFieldEffectList::shared().add(area);
            printf("PROBE_FIELD: fieldID %d (type %d, restTurn %d, %zu proc entr%s) %s\n", fieldId, fieldType,
                   area.restTurn, area.params.size(), area.params.size() == 1 ? "y" : "ies",
                   added != nullptr ? "added" : "REFUSED (no proc entries)");
            for (const BattleFieldEffectParam& p : area.params)
                printf("PROBE_FIELD:   proc %d, %zu slot(s), slot0 player/enemy = %d/%d\n", p.procId, p.slots.size(),
                       p.param(0, 0), p.param(0, 1));
        }
        else
            printf("PROBE_FIELD: %s\n", why.c_str());
    }

    if (_battleState != nullptr && std::getenv("PROBE_PRETURN") != nullptr)
    {
        const std::string fixture = envStr("PROBE_PRETURN_FIXTURE", hostDir() + "/passive_fixture.tsv");
        _preTurnFixture           = fixture;
        const std::string order   = envStr("PROBE_PRETURN_ORDER", "block");
        const unsigned seed       = static_cast<unsigned>(std::atoi(envStr("PROBE_PRETURN_SEED", "1").c_str()));
        if (order != "block" && order != "alternate")
            printf("TURNQUEUE: PROBE_PRETURN_ORDER='%s' is not block|alternate -- using block\n", order.c_str());
        const int armed = BattleStartQueue::arm(*_battleState, fixture);
        if (std::getenv("PROBE_PRETURN_ARM_ONLY") != nullptr)
            printf(
                "TURNQUEUE: armed only (%d) -- the drain is SKIPPED so the turn gate has something to "
                "refuse (PROBE_PRETURN_ARM_ONLY)\n",
                armed);
        else
        {
            const int fired = BattleStartQueue::run(*_battleState, order != "alternate", seed);
            printf("TURNQUEUE: %d instance(s) armed, %d fired\n", armed, fired);
        }
    }

    // `PROBE_TURN=<n>` walks n turn transitions with the client's own order and gate (`BattleTurn.h`): with
    // `PROBE_PRETURN` set the walk runs AFTER the drain; without it the gate passes on the empty queue.
    if (_battleState != nullptr && std::getenv("PROBE_TURN") != nullptr)
    {
        const int turns = std::atoi(envStr("PROBE_TURN", "4").c_str());
        BattleTurn::run(*_battleState, turns > 0 ? turns : 4);
    }

    // ---- a real Bishamon effect, from the 2x corpus -- OPT-IN: the slice default is a static screen.
    // `PROBE_EFFECT=<path>` brings back the integration (UI data + EdgeAnime units + the effect in one scene).
    const std::string efkPath = envStr("PROBE_EFFECT", "");
    if (!efkPath.empty())
    {
        FileUtils::getInstance()->addSearchPath(dirOf(efkPath));
        FileUtils::getInstance()->addSearchPath(dirOf(efkPath) + "../");  // corpus: sibling effect_resource
        Effekseer::SetLogger([](Effekseer::LogType t, const std::string& m) {
            printf("EFK_LOG[%d]: %s\n", (int)t, m.c_str());
            fflush(stdout);
        });
        const int efkV = probeEffectBinaryVersion(efkPath);
        if (efkV > 0 && efkV > AX_PROBE_EFFECT_MAX_VERSION)
            printf("BATTLE: effect REFUSED (body %d > ceiling %d)\n", efkV, AX_PROBE_EFFECT_MAX_VERSION);
        else if (auto effect = efk::Effect::create(efkPath, 1.0f))
        {
            _manager = efk::EffectManager::create(Vec2(W, H));
            _manager->setIsDistortionEnabled(true);
            _emitter = efk::EffectEmitter::create(_manager);
            _emitter->setEffect(effect);
            _emitter->setPlayOnEnter(true);
            _emitter->setIsLooping(true);
            // Anchored to the FIRST enemy's own placement: the state's `home` is the value the sprite
            // stands on, and the invocation record's target side stages targeting out (S-6).
            const Vec2 enemyAnchor = (_battleState != nullptr && !_battleState->enemies().empty())
                                         ? _battleState->enemies()[0].home
                                         : Vec2(0.0f, 0.0f);
            _emitter->setPosition(enemyAnchor);
            battleField->addChild(_emitter, 1);
            printf("BATTLE: effect=%s body=%d OK\n", efkPath.c_str(), efkV);
        }
        else
            printf("BATTLE: effect FAILED: %s\n", efkPath.c_str());
    }
    else
        printf("BATTLE: effect=OFF (static slice; set PROBE_EFFECT=<path> for the integration)\n");

    // ---- battle UI scaffold: the shipped battle layout, on top of the live scene. `layout_battle_common.csv`
    // is the whole screen (field_area, unit_panel1..6, the footer buttons).
    if (std::atoi(envStr("PROBE_BATTLE_UI", "1").c_str()))
    {
        const std::string LB = res::dir("cpk_extract/apk/layout/layout/battle") + "/";
        UiLayoutConfig cfg;
        cfg.tag = "PROBE_BATTLE";
        // ONLY the shared layout here. The info csv is SCREEN-anchored and gets its own UiScene: its rows are
        // authored against the screen top, not the offset canvas (mixing them put the plate 140 px low).
        cfg.csvs      = {res::file(LB, "layout_battle_common.csv")};
        cfg.fontPath  = ClientText::defaultFontPath();
        cfg.assetDirs = {
            res::dir("cpk_extract/en/resources/Ver162_resources_tutorial/image/battle") + "/",
            res::dir("cpk_extract/common_lang/resources/Ver273_resources_common/image/battle") + "/",
            res::dir("cpk_extract/en/resources/Ver202_resources/image/battle") + "/",
        };
        cfg.atlases = {{"battle.plist", "battle.png"},
                       {"battle_ext2.plist", "battle_ext2.png"},
                       {"battle_buff.plist", "battle_buff.png"}};
        cfg.designH = LH;  // the shared layout's own 960 space; `main_canvas` offsets the canvas node
        // The shipped layout is a superset of battle states: default view = no dialogue, no
        // break/raid monster bars (all three monster-bar variants would otherwise stack).
        cfg.hidden = {
            // A PC key-hint widget (`battle_pckey_q.png`, at (145,528)): a development/PC-port overlay,
            // not part of the game's phone UI. the user saw it as a mysterious "Q".
            "pc_key_icon",
            // `field_effect_btn`'s CSV frame is the AUTO button, a layout-editor placeholder the client
            // overwrites in code; hidden here, rebuilt with the field-effects state.
            "field_effect_btn",
            // The command wheel's four rows: authored off-canvas, so a static draw never showed them -- the item
            // menu's tier slide drags `item_btn` (851,385) into view at x=211.
            "attack_btn",
            "special_btn",
            "magic_btn",
            "item_btn",
            "talk_window",
            "talk_name",
            "talk_msg",
            "talk_cursor",
            "talk_thum",
            "monster_name_base_break",
            "monster_hp_gage_break",
            "monster_name_break",
            "monster_break_gage_back",
            "monster_break_gage",
            "monster_break",
            "monster_name_base_raid",
            "monster_name_raid",
            "monster_hp_base_raid",
            "monster_hp_bar_raid",
            "monster_hp_gauge_raid",
            "monster_raid_lv_label",
            "monster_raid_lv_param",
            // the unit-tile detail template -- cloned per member by cfg.panels. Two MECHANISMS, not
            // interchangeable: `hidden` skips the row's build; the PANEL GROUP builds `templateRows` regardless.
            "unit_thum",
            "unit_name",
            "unit_hp_gage",
            "unit_mp_gage",
            "unit_limit_gage",
            "unit_hp_now",
            "unit_hp_max",
            "unit_hp_slash",
            "unit_mp_now",
            "unit_barrier_gage",
            // The enemy's status-icon strip: only while the enemy holds buffs. The four `_num` rows have no
            // frame; an unresolved row with no text paints its own name, a placeholder for "other state".
            "enemy_buff_disp_atk",
            "enemy_buff_disp_def",
            "enemy_buff_disp_int",
            "enemy_buff_disp_mnd",
            "enemy_buff_disp_dmg_cut",
            "enemy_debuff_disp_atk",
            "enemy_debuff_disp_def",
            "enemy_debuff_disp_int",
            "enemy_debuff_disp_mnd",
            "enemy_debuff_disp_atk_num",
            "enemy_debuff_disp_def_num",
            "enemy_debuff_disp_int_num",
            "enemy_debuff_disp_mnd_num",
        };

        // The six party members: ONE template tile cloned per member, its icon and name taken from
        // the resolved party. Nothing here names a unit, an id or a path.
        PanelGroup g;
        g.anchor       = "unit_panel1";
        g.templateRows = {"unit_thum",   "unit_name",   "unit_hp_gage",  "unit_mp_gage", "unit_limit_gage",
                          "unit_hp_now", "unit_hp_max", "unit_hp_slash", "unit_mp_now",  "unit_barrier_gage"};
        g.iconRow      = "unit_thum";
        g.nameRow      = "unit_name";
        // SIX tiles always (`setUnitPanelNothing` 0x1af4cac draws an absent member's tile too); building only
        // the filled slots left `unit_panel6` out of `panelRows()`, so the tier slide left it on screen.
        constexpr std::size_t kBattleSlots = 6;
        const std::size_t slotCount        = party.size() < kBattleSlots ? kBattleSlots : party.size();
        for (std::size_t i = 0; i < slotCount; ++i)
        {
            PanelMember m;
            m.panelRow = "unit_panel" + std::to_string(i + 1);
            if (i >= party.size())
            {
                m.empty = true;  // no unit in this slot: the tile and the dim overlay, nothing else
                g.members.push_back(m);
                continue;
            }
            // The tile's numbers and fills read the BATTLE STATE (no value re-derived here): `max` is the unit's
            // max AT ITS LEVEL (a lv-10 Lasswell reads 581/581), not the maxLv endpoint; now == max until damage.
            const auto& st     = _battleState->party()[i];
            const long long hp = st.hp, hpMax = st.hpMax;
            const long long mp = st.mp, mpMax = st.mpMax;
            m.icon  = party[i].dir + "unit_icon_" + std::to_string(party[i].masterId) + ".png";
            m.name  = party[i].name;
            m.acted = st.acted;
            if (hp >= 0 && hpMax > 0)
            {
                m.texts["unit_hp_now"]   = std::to_string(hp);
                m.texts["unit_hp_slash"] = "/";
                m.texts["unit_hp_max"]   = std::to_string(hpMax);
                // bar1 = green (bar2 yellow / bar3 red -- the percent bands are not yet read from
                // `UnitHpBar`; the client's own bands land with the damage work).
                m.bars.push_back({"unit_hp_gage", "battle_unit_hp_bar1.png", (float)((double)hp / (double)hpMax)});
            }
            if (mp >= 0 && mpMax > 0)
            {
                m.texts["unit_mp_now"] = std::to_string(mp);
                m.bars.push_back({"unit_mp_gage", "battle_unit_mp_bar.png", (float)((double)mp / (double)mpMax)});
            }
            if (st.lbpMax > 0)
            {
                // The LB gauge's runtime fill: `unit_limit_gage` is drawn by the template, and this is its fill --
                // `battle_unit_limit_bar.png` / the `_full` pair, scaled on X like the HP/MP bars.
                m.bars.push_back(
                    {"unit_limit_gage", "battle_unit_limit_bar.png", (float)((double)st.lbp / (double)st.lbpMax)});
            }
            g.members.push_back(m);
        }
        cfg.panels = {g};
        // One template row is STATE-owned: the barrier gauge is built per unit and shown only while a barrier is
        // up (`BattleUnit::getBarrierDurable` / `updateUnitBarrierGage` 0x1b01724). Declared, not hidden by hand.
        cfg.stateRows["unit_barrier_gage"] =
            "the barrier pool (BattleUnit::getBarrierDurable / updateUnitBarrierGage 0x1b01724)";
        // The real `battle_com_reset_btn1/2.png` is absent from the extracted atlas; `battle_com_reload_btn1/2`
        // is the same family (165x80) and its label is RELOAD, the control the user identified as live.
        cfg.frameAliases = {{"battle_com_reset_btn1.png", "battle_com_reload_btn1.png"},
                            {"battle_com_reset_btn2.png", "battle_com_reload_btn2.png"}};
        // The enemy's name is runtime data; the layout row carries none, so `cfg.texts` replaces the
        // placeholder as the tile names do. `forceLabel`: the client draws TEXT there; the frame is a placeholder.
        cfg.forceLabel = {"monster_name"};
        // The name is runtime data (the client writes it from the monster row). It comes from the battle
        // state; the literal is only the fallback when the fixture has no row.
        const std::string enemyName = (_battleState != nullptr && !_battleState->enemies().empty())
                                          ? _battleState->enemies()[0].name
                                          : "Dire Rat";
        cfg.texts                   = {{"monster_name", enemyName}};
        // The command wheel's rows are authored OFF-CANVAS (`attack_btn` at (974,712), `magic_btn` at (-457,222)),
        // so a static frame draws none; they are hidden until the wheel's rest geometry is recovered.
        printf("BATTLE: command wheel off-canvas at rest (client-rotated); bottom bar is on-canvas\n");
        cfg.buttons = {
            {"auto_btn", "battle_com_auto_btn1.png", "battle_com_auto_btn2.png"},
            {"memory_btn", "battle_com_memory_btn1.png", "battle_com_memory_btn2.png"},
            {"reset_btn", "battle_com_reload_btn1.png", "battle_com_reload_btn2.png"},
            {"menu_btn", "battle_com_menu_btn1.png", "battle_com_menu_btn2.png"},
        };
        // the battle's own activation handler: the four bottom controls ship `_btn1`/`_btn2` pairs, and
        // this routes the RELEASE (down selects, up fires).
        cfg.onActivate = [this](const std::string& row) {
            // 0x1afabbc whole: `+0x548` latch (our down/up matches) and `isScript()` slot 0x968 (NAMED GAP)
            // gate every press; `setIsEnable(0)` hides the button's own +0x380, so a dark one never gets here.
            const bool enabled = row == "auto_btn"     ? _footerAutoEnabled
                                 : row == "memory_btn" ? _footerRepeatEnabled
                                 : row == "reset_btn"  ? _footerReloadEnabled
                                                       : true;  // menu_btn has no enable
            if (!enabled)
            {
                printf("BATTLE_ACT: %-10s released while GREY -- ignored (the client's touch node is hidden)\n",
                       row.c_str());
                fflush(stdout);
                return;
            }
            // AUTO and REPEAT are the client's own handler bodies (0x1afabbc): auto flips `isAutoBattle()` +
            // `setAutoBattleFlg`; repeat has TWO handlers (toggle 0x1afadb4 / one-shot 0x1afaf6c).
            if (row == "auto_btn" || row == "memory_btn")
            {
                if (_battleState == nullptr)
                {
                    printf("BATTLE_ACT: %s released -- no battle state, nothing toggled\n", row.c_str());
                    fflush(stdout);
                    return;
                }
                BattleState& st          = *_battleState;
                const bool repeat        = row == "memory_btn";
                const bool repeatSetting = battleRepeatSetting();  // `UserConfigInfo+0x114 != 0`
                // `playOk(true)` -> `AdxPlayer::play(loadSystemSeAcb(), cue 0)`: the SystemSe bank's cue 0 is
                // `se_system_common_ok_1` (1349 ms, se_hunt.py length-matched) -- every menu OK in the game.
                playRecoveredSe("battle footer", "se_system_common_ok_1",
                                "MissionBattleManager::touchEndedChild -> LapisSoundPlayer::playOk(true) -> "
                                "AdxPlayer::play(System.acb, cue 0)");
                // `BattleParty::clearPartyAttackTarget()` (party vcall 0x28) -- the host has no party attack
                // target at all (the attack-only mode is unmodelled), so the call has nothing to clear.
                printf(
                    "BATTLE_ACT: %-10s  party->clearPartyAttackTarget() (BattleParty vcall 0x28) has no host "
                    "equivalent -- no party attack target exists\n",
                    row.c_str());
                // `SpriteButton::playAnime()` = `anime(false)` 0x1f32534, a button-TYPE switch over a 0.1 s
                // scale/colour tween. Our footer controls carry the `_btn1`/`_btn2` pair and no type -- named.
                printf(
                    "BATTLE_ACT: %-10s  SpriteButton::playAnime() (anime(false) 0x1f32534) not modelled -- "
                    "the host button is a plain sprite pair\n",
                    row.c_str());
                if (repeat)
                {
                    if (repeatSetting || st.autoRepeatBattle())
                    {
                        // THE TOGGLE (0x1afadd4..0x1afae18) -- the MODE, only with the setting on (or the
                        // mode already on, so it can always be switched off).
                        const bool on = !st.autoRepeatBattle();
                        st.setIsAutoRepeatBattle(on);
                        st.setIsUserAutoRepeatBattle(on);
                        printf(
                            "BATTLE_ACT: memory_btn released -> REPEAT MODE %s (BattleState+0x12c/+0x12d = "
                            "%d; the toggle path, `isEnableBattleAutoRepeat()` = %d)\n",
                            on ? "ON" : "off", on ? 1 : 0, repeatSetting ? 1 : 0);
                        if (_footerIndicators)
                            _footerIndicators->updateAutoRepeatButton(st);
                        applyFooterEnable();
                    }
                    else
                    {
                        // ONE-SHOT lane: gated on `isStartBattle()` (161) and `+0x401` (167); with either clear
                        // the press is INERT. `+0x401` is a NAMED GAP, so this can fire where the client would not.
                        int issued = 0;
                        if (BattleTurn::inputOpen(st))
                        {
                            for (const BattleUnitState& u : st.party())
                            {
                                if (!u.alive() || u.acted)
                                    continue;
                                if (reloadReserveCmd(/*repeat=*/true, u.slot))
                                    ++issued;
                            }
                        }
                        if (issued > 0)
                            refreshPartyTiles();
                        printf(
                            "BATTLE_ACT: memory_btn released -> ONE-SHOT REPEAT: %d slot(s) re-issued, NO mode "
                            "(the `isEnableBattleAutoRepeat()`-off path, `touchEndedChild` 0x1afb4f4: "
                            "`repeatReserveCmd(i)` per slot; +0x12c untouched = %d)\n",
                            issued, st.autoRepeatBattle() ? 1 : 0);
                    }
                }
                else
                {
                    const bool on = !st.autoBattle();
                    st.setAutoBattleFlg(on);
                    st.setUserAutoBattleFlg(on);
                    printf("BATTLE_ACT: auto_btn   released -> AUTO %s (BattleState+0x64/+0x65 = %d)\n",
                           on ? "ON" : "off", on ? 1 : 0);
                    if (_footerIndicators)
                        _footerIndicators->updateAutoBtn(st);
                    applyFooterEnable();
                }
                fflush(stdout);
                return;
            }
            if (row == "reset_btn")
            {
                // `touchEndedChild` 0x84a: `playOk` (170) then `reloadReserveCmd(false,i)` per slot; it QUEUES.
                playRecoveredSe("battle footer", "se_system_common_ok_1",
                                "MissionBattleManager::touchEndedChild -> playOk(true) -> SystemSe cue 0");
                if (_battleState != nullptr)
                {
                    int restored = 0;
                    for (int i = 0; i < (int)_battleState->party().size(); ++i)
                        if (reloadReserveCmd(/*repeat=*/false, i + 1))
                            ++restored;
                    printf(
                        "BATTLE_ACT: reset_btn released -> RELOAD: %d of %zu slot(s) re-queued from the "
                        "ORIGINAL command (`reloadReserveCmd(false,i)` per slot; nothing issued)\n",
                        restored, _battleState->party().size());
                    fflush(stdout);
                }
                return;
            }
            // `touchEndedChild` 1000 (MENU): `playOk` (150) then `setPause` + the menu scene (152). Navigation
            // stays a named gap; the cue is the client's own and is played here.
            playRecoveredSe("battle footer", "se_system_common_ok_1",
                            "MissionBattleManager::touchEndedChild -> playOk(true) -> SystemSe cue 0");
            const char* what =
                row == "menu_btn" ? "open BattleMenuScene (navigation not wired yet)" : "(unmapped battle row)";
            printf("BATTLE_ACT: %-10s released -> %s\n", row.c_str(), what);
            fflush(stdout);
        };
        // the battle's own touch rule (BattleTouch.h) -- the recovered flick. The loader's walk runs first;
        // this sees the same local stream the client does. The TILES are the surface, and the press is CLAIMED.
        cfg.onPointer = [this, battleTouch](PointerPhase phase, float x, float y) -> bool {
            // While the item menu is open it owns the screen (the client is in another SCENE,
            // `BattleItemMenuScene`): the tile rule must not keep firing under it.
            if ((_itemMenu != nullptr && _itemMenu->isOpen()) || (_abilityMenu != nullptr && _abilityMenu->isOpen()))
                return false;
            const BattleTouch::Phase bp = phase == PointerPhase::Down   ? BattleTouch::Phase::Down
                                          : phase == PointerPhase::Move ? BattleTouch::Phase::Move
                                                                        : BattleTouch::Phase::Up;
            battleTouchApply(battleTouch->onPointer(bp, x, y));
            return bp == BattleTouch::Phase::Down && battleTouch->armedSlot() != 0;
        };
        if (auto* ui = UiScene::create(cfg))
        {
            // the battle UI's own tier, in ONE container so it can slide as the client's slide layers do
            // (`slideMenuLayerLeft` 0x1b42f30: -screenWidth, 0, in 0.1 s); the backdrop and info overlay stay put.
            _uiLayer = ax::Node::create();
            battleCanvas->addChild(_uiLayer, 5);
            _uiLayer->addChild(ui, 0);
            // The skill-name banner: `setSkillNameDisp` 0x1e44e64 -> `setSystemMsg(name, 0, 60, enemy)`. The
            // `skill_name` row is layout_battle_info.csv's (0,11 640x80); the art is the side's red plate.
            _skillBanner = ax::Node::create();
            _skillBanner->setPosition({0.0f, canvasH - 11.0f - 80.0f});
            battleCanvas->addChild(_skillBanner, 100);
            _skillBannerArt = ax::Sprite::createWithSpriteFrameName("battle_skill_ally.png");
            if (_skillBannerArt != nullptr)
            {
                _skillBannerArt->setAnchorPoint({0.0f, 0.0f});
                _skillBanner->addChild(_skillBannerArt, 0);
            }
            _skillBannerLabel = ClientText::createLabel("", 23, ax::Color32(255, 255, 255, 255));
            if (_skillBannerLabel != nullptr)
            {
                _skillBannerLabel->setAnchorPoint({0.5f, 0.5f});
                _skillBannerLabel->setPosition({320.0f, 40.0f});
                _skillBanner->addChild(_skillBannerLabel, 1);
            }
            _skillBanner->setVisible(false);
            _ui = ui;  // so PROBE_UI_ACT / PROBE_UI_PRESS can drive it headlessly
            ui->useInputSurface(_input.get(), 0);
            _input->setInitialized(true);
            applyFooterEnable();  // the client's own initial enable pass (`updateFooterBtn` runs every frame)
            // the flick rule's surface is the unit TILE -- tags 100..105 registered by `setUnitPanel`
            // (0x1af4fa0..0x1af4fb8) from each tile's own LayoutCache rect, so rule and drawn tile cannot disagree.
            for (std::size_t i = 0; i < party.size(); ++i)
            {
                const std::string row = "unit_panel" + std::to_string(i + 1);
                if (const auto r = ui->resolveRowRect(row, {}))
                {
                    // BattleTouch reads battle-canvas-local y-up rects: the layout rect crosses at the boundary.
                    const ax::Rect sr = layout::toSceneRect(*r, ui->frame());
                    battleUnits.push_back({(int)(i + 1), sr, party[i].name});
                    printf("BATTLE: slot %d tile '%s' rect=(%.0f,%.0f %.0fx%.0f) is the touch surface\n", (int)(i + 1),
                           row.c_str(), sr.origin.x, sr.origin.y, sr.size.width, sr.size.height);
                }
                else
                    printf("BATTLE_TOUCH: tile row '%s' not in the layout -- slot %d has no input\n", row.c_str(),
                           (int)(i + 1));
            }
            battleTouch->setUnits(std::move(battleUnits));
            // `touchBeganChild` 0x1afa55c arms only a unit where `isActionEnable()` (0x1afa628) holds, so a
            // dead/erased/ineligible unit has no slide at all -- the client's own gate, not a UI convenience.
            battleTouch->setArmGate([this](int slot) {
                if (_battleState == nullptr)
                    return false;
                const BattleUnitState* u = _battleState->playerSlot(slot);
                if (u == nullptr)
                    return false;
                // `touchBeganChild` 0x1afa55c needs the dim overlay (`getUnitSprite(1,pos)`) INVISIBLE.
                return !tileShouldDim(*u);
            });
            printf(
                "BATTLE_TOUCH: rule armed with %zu tile(s) -- tap: nothing; hold 400 ms: flick navi; "
                "flick >= 80 px: up attack / down guard / right ability / left item; a dark/uneligible "
                "unit does not ARM (isActionEnable 0x1afa628)\n",
                battleTouch->unitCount());
            _battleTouch = battleTouch;
            // the per-unit action icons: the client clones the layout's `cmd_baloon`/`cmd_mini` pair onto
            // every unit; the rows are a POSITION TEMPLATE for slot 1, read then hidden (0x1af6330..0x1af63bc).
            const auto balloonR     = ui->resolveRowRect("cmd_baloon", {});
            const auto panel1R      = ui->resolveRowRect("unit_panel1", {});
            const auto miniR        = ui->resolveRowRect("cmd_mini", {});
            const bool haveTemplate = balloonR && panel1R && miniR;
            if (haveTemplate)
            {
                // BattleActionIcons is a battle widget: y-up offsets and tile rects, converted at the boundary.
                const ax::Vec2 balloonBottom = layout::toScenePoint(balloonR->bottomLeft(), ui->frame());
                const ax::Vec2 panel1Bottom  = layout::toScenePoint(panel1R->bottomLeft(), ui->frame());
                const ax::Vec2 off(balloonBottom.x - panel1Bottom.x, balloonBottom.y - panel1Bottom.y);
                // The SS5 change layer's template is the ICON row and its position is a POINT -- the row's
                // top-left in the y-down space, so the y term uses `cmd_mini`'s TOP (0x1b03038..0x1b030b8).
                const ax::Vec2 miniTop = layout::toScenePoint(miniR->topLeft(), ui->frame());
                const ax::Vec2 offMini(miniTop.x - panel1Bottom.x, miniTop.y - panel1Bottom.y);
                ui->setRowVisible("cmd_baloon", false);
                ui->setRowVisible("cmd_mini", false);
                _actionIcons = BattleActionIcons::create();
                if (_actionIcons)
                {
                    // Only the slots that HOLD a unit: `setUnitPanel` 0x1af5150 tests `PlayerUnit*` and a null
                    // one branches to 0x1af6e20 (the epilogue), skipping the icon block at 0x1af6300 outright.
                    std::vector<ax::Rect> tiles;
                    for (std::size_t s = 0; s < party.size(); ++s)
                        if (const auto tr = ui->resolveRowRect("unit_panel" + std::to_string(s + 1), {}))
                            tiles.push_back(layout::toSceneRect(*tr, ui->frame()));
                    battleCanvas->addChild(_actionIcons, 8);
                    _actionIcons->layout(tiles, off, offMini);
                    printf(
                        "ACTIONICONS: template offset (%.0f,%.0f) from cmd_baloon - unit_panel1; "
                        "SS5 layer offset (%.0f,%.0f) from cmd_mini(top) - unit_panel1\n",
                        off.x, off.y, offMini.x, offMini.y);
                }
            }
            else
                printf("ACTIONICONS: 'cmd_baloon'/'unit_panel1' not in the layout -- no per-unit icons\n");
            // the flick navi, built after the UI's atlases (`battle_ext2.plist` / `battle.plist`) and hidden
            // until a 400 ms hold. z 20 is above the UI (the client adds it at layer 0x16 = 22).
            _flickNavi = BattleFlickNavi::create();
            if (_flickNavi)
                battleCanvas->addChild(_flickNavi, 20);

            // The footer's on-indicators: `initializeChild` 0x1aefd94 adds two SpriteStudio players over
            // the buttons at layer 0x16, the auto one nudged 2 px left (literal, 0x1af1558), at the row's TOP-left.
            const auto autoR   = ui->resolveRowRect("auto_btn", {});
            const auto memoryR = ui->resolveRowRect("memory_btn", {});
            if (autoR && memoryR)
            {
                _footerIndicators = BattleFooterIndicators::create();
                if (_footerIndicators != nullptr)
                {
                    battleCanvas->addChild(_footerIndicators, 21);  // the client's layer 0x16 = 22; 21 keeps it
                                                                    // under the flick navi and over the UI
                    const ax::Vec2 autoAt   = layout::toScenePoint({autoR->x - 2.0f, autoR->y}, ui->frame());
                    const ax::Vec2 repeatAt = layout::toScenePoint(memoryR->topLeft(), ui->frame());
                    const int n             = _footerIndicators->layout(autoAt, repeatAt);
                    printf(
                        "FOOTER: %d of 2 on-indicators laid out -- auto at (%.0f,%.0f) = auto_btn.x-2 its top, "
                        "repeat at (%.0f,%.0f) = memory_btn.x its top (MissionBattleManager::initializeChild "
                        "0x1af14e8/0x1af15b4)\n",
                        n, autoAt.x, autoAt.y, repeatAt.x, repeatAt.y);
                }
            }
            else
                printf("FOOTER: auto_btn/memory_btn are not in the layout -- no on-indicators are possible\n");
        }

        // the LEFT flick's item menu: its own UiScene on `layout_battle_item_menu.csv`, closed one screen
        // width right and slid in by `slideInItemMenuLayer`; `ITEM_NOTHING` when empty. The RIGHT flick mirrors it.
        _abilityMenu = BattleAbilityMenu::create(W);
        if (_abilityMenu)
        {
            battleCanvas->addChild(_abilityMenu, 31);
            if (auto* menuUi = _abilityMenu->uiScene())
                menuUi->useInputSurface(_input.get(), 31);
            _abilityMenu->setOnClosed([this]() { battleSlideTier(-1.0f); });
            // The pick path: a row's kind carries the reserved command (LB 6 / magic 2 / special 3) and
            // `changeReadyAnime`'s pose. The slot comes from the MENU; an unusable row is refused at the tap.
            _abilityMenu->setOnPick([this](int slot, int reserveCmd, int skillId, const std::string& name) {
                _abilitySlot = slot;  // the menu's own unit, so the record below cannot drift
                printf("BATTLE_TOUCH: ability '%s' (id %d) picked for slot %d -> reserved command %d\n", name.c_str(),
                       skillId, slot, reserveCmd);
                // record the row's own id for the action's invocation. The LB row carries id 0
                // by design -- its record is the unit's `F_LIMITBURST_MST` row, read at issue time.
                if (_abilitySlot >= 1 && static_cast<std::size_t>(_abilitySlot) < _pickedSkillId.size())
                {
                    _pickedSkillId[static_cast<std::size_t>(_abilitySlot)] = skillId;
                    _pickedCmd[static_cast<std::size_t>(_abilitySlot)]     = reserveCmd;
                }
                // The unit this pick belongs to, captured HERE because the reserve response runs later (at the
                // screen's return) and `_abilitySlot` is the live "which menu is open".
                _reserveSlot = _abilitySlot;
                // NOT the icon/pop/halo/SE or the pose HERE: in the client those are the RESERVE's response, not
                // the row press's (only `playOk` and the flash). `setOnCommit` runs the change on return.
                printf(
                    "BATTLE_TOUCH: slot %d pick recorded -- the icon/pop/halo/cue-86 + pose run on the "
                    "commit (the screen's return)\n",
                    _abilitySlot);
            });
            // The reserve response, at the client's own moment: the icon change + field pop + SS5 halo + cue 86
            // (`changeReserveCmdIcon` 0x1b02e48) and the charging pose (`changeReadyAnime` 0x1bba56c).
            _abilityMenu->setOnCommit([this](int slot, int reserveCmd, int skillId) {
                _reserveSlot = slot;
                printf(
                    "BATTLE: reserve response for slot %d -- command %d (skill %d): icon + pop + halo + "
                    "cue 86 + the pose (client changeReserveCmdIcon 0x1b02e48, at the target confirm)\n",
                    slot, reserveCmd, skillId);
                runAction(Sequence::create(DelayTime::create(kTierSlide), CallFunc::create([this, slot, reserveCmd]() {
                    if (_actionIcons)
                        _actionIcons->setCommand(slot, reserveCmd);
                    if (_battleActors)
                        _battleActors->playReady(slot, reserveCmd);
                }),
                                           nullptr));
            });
            printf("ABILITYMENU: ready -- a RIGHT flick opens it (z 31, closed at x=%.0f)\n", -W);
        }
        _itemMenu = BattleItemMenu::create(W, _battleInputs ? _battleInputs->bag : std::vector<BattleItemInput>{});
        if (_itemMenu)
        {
            _battleW = W;
            battleCanvas->addChild(_itemMenu, 30);
            if (auto* menuUi = _itemMenu->uiScene())
                menuUi->useInputSurface(_input.get(), 30);
            _itemMenu->setOnClosed([this]() { battleSlideTier(1.0f); });
            printf("ITEMMENU: ready -- a LEFT flick opens it (z 30, closed at x=%.0f)\n", W);
        }

        // `layout_battle_info.csv` is a SCREEN-anchored overlay: its rows are authored against the screen top
        // (the `info_canvas` region), NOT the `main_canvas` canvas, so it needs its own UiScene at design height.
        UiLayoutConfig info;
        info.tag       = "PROBE_BATTLE_INFO";
        info.csvs      = {res::file(LB, "layout_battle_info.csv")};
        info.fontPath  = cfg.fontPath;
        info.assetDirs = cfg.assetDirs;
        info.atlases   = cfg.atlases;
        info.designH   = H;
        info.hidden    = {// Transient: it pops in with a skill message and pops out; the default state has no message.
                          "skill_name",  "talk_window", "talk_name",  "talk_msg",
                          "talk_cursor", "talk_thum",   "pause_base", "pause_label"};
        if (auto* infoUi = UiScene::create(info))
        {
            _battleInfoUi = infoUi;
            host.slot(kBattleOverlaySlot)->addChild(infoUi);
            infoUi->useInputSurface(_input.get(), -1);
        }
    }

    // ---- party formation: the six `unit_dot1..6` rows ARE the field anchors:
    // feet at the dot rect's bottom-centre, scale 1.7 (`setUnitDot` 0x1e54c44).
    const float fscale = (float)std::atof(envStr("PROBE_FORMATION_SCALE", "1.7").c_str());
    std::vector<ax::Vec2> fieldFeet;  // the field anchor per slot, for the cued-change icon pop
    // The field unit per slot, kept for the animation bridge (BattleActors): the flick and the ability
    // pick need the pointer, and the loop below used to drop it on the floor.
    std::vector<std::pair<int, EdgeAnimePlayer*>> fieldUnitPtrs;
    for (std::size_t i = 0; i < party.size(); ++i)
    {
        auto* u = EdgeAnimePlayer::create(party[i].masterId, envStr("PROBE_UNIT_ACTION", "idle"), party[i].dir);
        if (!u)
            continue;
        fieldUnitPtrs.push_back({(int)(i + 1), u});
        const std::string key                     = "unit_dot" + std::to_string(i + 1);
        const std::optional<layout::LayoutRect> r = _ui ? _ui->resolveRowRect(key, {}) : std::nullopt;
        const bool have                           = r.has_value();
        const float px                            = have ? r->x + r->w * 0.5f : W * 0.5f;
        // The feet sit at the row's LAYOUT bottom edge; the field is battle-canvas space (y-up), so the corner
        // crosses through `toScenePoint` against the UI's own frame.
        const float py = have ? layout::toScenePoint(r->bottomLeft(), _ui->frame()).y : H * 0.38f;
        // NO mirror: the atlas is authored FACING LEFT (verified on `unit_anime_100000202.png`) and the party
        // stands on the right, so the art's own direction is the game's; a negative-x scale mirrored it again.
        u->setScale(fscale);
        u->setPosition(Vec2(px, py));
        battleField->addChild(u, 0);
        // the cued-change pop's anchor is the unit's CENTRE, half-height from the ACTIVE cgs's geometry:
        // `getAnimeHeight` 0x1ba99d0 = `EdgeAnime::getSize(1)`, the union bbox; sampled once, as the client does.
        const ax::Vec2 body = u->animeSize();
        fieldFeet.push_back(ax::Vec2(px, py + body.y * 0.5f));
        printf("BATTLE: slot %d cgs size = %.0fx%.0f (sampled once) -> pop anchor (%.0f,%.0f)\n", (int)(i + 1), body.x,
               body.y, px, py + body.y * 0.5f);
        printf("BATTLE: slot %d -> %s at (%.0f,%.0f)%s\n", (int)(i + 1), key.c_str(), px, py,
               have ? "" : " [no layout row -- fallback]");
    }
    // now that the party stands on the field, hand the action icons their per-slot field anchors --
    // the cued-change icon pop is placed over the UNIT (the client's `getUnitSprite` + 5x->1x shrink).
    if (_actionIcons)
        _actionIcons->setUnitAnchors(fieldFeet);

    // ---- the enemy's HP bar: built in code by `createEnemyHpBar` 0x1b02284 from the `monster_hp_gage` row
    // (its caller 0x1af96c4 reads getX/getY + (15,8)); a UI node on GameLayer 14, which the shake does not move.
    if (_ui != nullptr)
    {
        if (const auto gauge = _ui->resolveRowRect("monster_hp_gage", {}))
        {
            // BattleHpBar is a battle widget: y-up rect, converted at the boundary.
            _enemyHpBar = BattleHpBar::create(layout::toSceneRect(*gauge, _ui->frame()));
            if (_enemyHpBar != nullptr)
            {
                battleCanvas->addChild(_enemyHpBar, 6);
                if (const BattleUnitState* e = _battleState ? _battleState->enemySlot(1) : nullptr)
                {
                    const float frac = e->hpMax > 0 ? (float)e->hp / (float)e->hpMax : 0.0f;
                    static_cast<BattleHpBar*>(_enemyHpBar)->setPercent(frac, false);
                    printf("BATTLEHPBAR: enemy slot 1 %lld/%lld -> fill %.3f\n", e->hp, e->hpMax, frac);
                }
            }
        }
        else
            printf("BATTLEHPBAR: the layout has no `monster_hp_gage` row -- the enemy HP bar is not built\n");
    }
    // The field actors: the tile input's animation bridge, given the field units this build just made. The
    // client side is `BattleCharacter` over an `EdgeAnime`; `BattleActors.h` has the mapping and the staged rule.
    _battleActors = std::make_unique<BattleActors>();
    for (const auto& entry : fieldUnitPtrs)
        _battleActors->addActor(entry.first, entry.second, party[(std::size_t)entry.first - 1].name,
                                party[(std::size_t)entry.first - 1].masterId);
    // The dash's reference: every enemy actor built earlier in this branch is registered, so an issued action
    // has a destination (`getAttackMovePosition`); `firstTarget()` skips the dead.
    for (const auto& [slot, sprite] : _enemySprites)
    {
        // The move data comes from the STATE -- the one home the parts row's columns reach.
        const BattleUnitState* es = _battleState ? _battleState->enemySlot(slot) : nullptr;
        _battleActors->addTarget(slot, sprite, es && !es->name.empty() ? es->name.c_str() : "enemy",
                                 es ? es->attackMoveType : 1, es ? es->moveSpeed : 0,
                                 es ? es->moveOffset : std::string());
    }
    printf("BATTLEACTOR: %zu field unit(s) registered -- attack flicks and ability picks drive their CGS\n",
           _battleActors->count());
    // The client's death SEs (0x2f/0x30 on the enemy fade, 103 on the boss-dead flash).
    _battleActors->setSoundHook(
        [this](const char* cue, const char* chain) { playRecoveredSe("battle death", cue, chain); });
    // The boss-dead screen flash: the converted `battle_boss_dead_bg.efkefc` on the full field rect.
    _battleActors->setEffectHook([this](const std::string& stem, const char* tag) {
        if (_battleEffects != nullptr)
            _battleEffects->playStemOnField(stem, tag);
    });
    // The client's state 0x30 waits the effect's own end (`BishamonData::getEndFlg()` 0x1e3e4d4); the flash
    // reports its end so the host never has to guess a duration. No flash -> ended, so it cannot stall.
    _battleActors->setEffectEndedHook(
        [this] { return _battleEffects == nullptr || _battleEffects->bossDeadEffectEnded(); });

    // The skill-effect layer and its first consumer -- Rain's LB: the callback fires when the ISSUED action's
    // CGS starts; the walk is the client's (`F_LIMITBURST_MST` `5A8SmwyC` -> group -> segments -> `F_EFFECT_MST`).
    _battleEffects = std::make_unique<BattleEffects>();
    _battleEffects->setCanvas(battleField);  // the SHAKE offsets this node: the theater, not the UI
    _battleEffects->setDesignSize(W, H);
    // Placement 2's rects: the client's switch uses the TARGET side's half of `BattleManager::getFieldRect`
    // (`getPlayerFieldRect`/`getEnemyFieldRect`); the layout's `field_area` is that base, and the enemy is left.
    if (_ui != nullptr)
    {
        if (const auto fr = _ui->resolveRowRect("field_area", {}))
        {
            // The client's field rect is NOT the row: `initializeChild` 0x1af20e4 stores `Rect(0, 0, w, y + h)`
            // from the y-down row -- scene origin = the row's layout bottom, height = `y + h`; halves split on x.
            const ax::Vec2 origin = layout::toScenePoint({0.0f, fr->y + fr->h}, _ui->frame());
            const ax::Rect full(origin.x, origin.y, fr->w, fr->y + fr->h);
            ax::Rect enemyUnit;
            const float fullMidX = full.origin.x + full.size.width * 0.5f;
            const bool enemyLeft = _battleActors != nullptr && _battleActors->targetRect(1, true, enemyUnit) &&
                                   (enemyUnit.origin.x + enemyUnit.size.width * 0.5f) < fullMidX;
            const float halfW    = full.size.width * 0.5f;
            const ax::Rect enemy(enemyLeft ? full.origin.x : full.origin.x + halfW, full.origin.y, halfW,
                                 full.size.height);
            const ax::Rect ally(enemyLeft ? full.origin.x + halfW : full.origin.x, full.origin.y, halfW,
                                full.size.height);
            _battleEffects->setFieldRects(full, enemy, ally);
            printf("BATTLEFX: the target (enemy) is on the layout's %s half\n", enemyLeft ? "LEFT" : "RIGHT");
        }
        else
            printf(
                "BATTLEFX: the battle layout has no resolvable `field_area` row -- placement-2 effects stay "
                "skipped\n");
    }

    // The views' bridges, wired HERE because they need the actors: `BattleTurn` announces, the actors own
    // positions and the pipeline. The gate is `checkTurn`'s pending-VFX/damage term (0x1bab314's repair).
    if (_battleActors)
    {
        BattleTurn::setActionGate([this](int side) { return _battleActors->actionsSettled(side); });
        // The pin: a dead enemy stands while hits are still scheduled for it (operator-observed).
        BattleActors::PendingForFn pin = [this](bool enemy, int slot) {
            return _battleEffects ? _battleEffects->pendingHitsFor(enemy, slot) : 0;
        };
        _battleActors->setPendingHitsFor(std::move(pin));
        // The ordinary per-turn banner at the player turn's end: `exitTurn(2)` tail-calls `showTurnResult(0,0)`,
        // and the chain count is 0 until the chain model lands, so the damage-only banner shows.
        BattleTurn::setTurnResultHook([this]() {
            if (_battleState == nullptr)
                return;
            // Preserve the last turn's result for the battle-end path; the per-turn show resets the accumulator
            // immediately after (the client's ArchieveTurnMaxResultInfo is the battle-end source).
            _lastTurnDamage = _battleState->turnDamage();
            _lastTurnChain  = 0;
            if (_turnResult != nullptr && _lastTurnDamage > 0)
                _turnResult->show(_lastTurnDamage, _lastTurnChain);
            _battleState->resetTurnDamage();
        });
        BattleTurn::setTurnInit([this](int side) {
            if (_battleActors)
                _battleActors->turnInit(side);
            // `initTurn` also clears the per-turn command state, so the DIMMED tiles un-dim here -- the
            // client's own reset point (`MissionBattleManager::updateUnitPanel(bool)` runs after it).
            refreshPartyTiles();
        });
        // The end gates: `isBattleEnd` 0x1b0ac7c reads the playing-VFX count (`BishamonDataList::getCount(true)`),
        // the damage count (`DamageList::getCount()`) and the live item count (`BattleItemList::getCount()`).
        BattleTurn::CountFn vfx, dmg;
        if (_battleEffects)
        {
            vfx = [this] { return _battleEffects->pendingEffectCount(); };
            dmg = [this] { return _battleEffects->pendingHitCount(); };
        }
        BattleTurn::setPendingGates(std::move(vfx), std::move(dmg), [this] {
            int live = 0;
            for (const BattleChest* box : _battleItems)
                if (box != nullptr && box->isEnable())
                    ++live;
            return live;
        });
        // The AI's decision, ISSUED: `skill` 3, `attack` 0, `guard` 1. An enemy guard is NOT an AI action --
        // `F_AI_MST` has no `guard`; it is the fallback `setDefaultAction` 0x1bf4238 (AT 1 when it cannot attack).
        BattleTurn::setEnemyIssue([this](int enemySlot, const std::string& action, long long skillId, int targetSlot) {
            if (!_battleActors)
                return false;
            // `getActiveBattleStartAbility()` (vcall `+0x1530`) collapses `MonsterUnit::getActionWait` to 1.
            bool startAbility = false;
            for (const BattleUnitState& e : _battleState->enemies())
                if (e.slot == enemySlot)
                    startAbility = e.battleStartActive;
            if (action == "attack")
                return _battleActors->issueEnemy(enemySlot, 0, targetSlot, 0, startAbility);
            if (action == "skill")
                return _battleActors->issueEnemy(enemySlot, 3, targetSlot, skillId, startAbility);
            else if (action == "guard")
            {
                // `BattleUnit+0x3ad` on the enemy side: the AI's guard is its `initAction`.
                for (BattleUnitState& e : _battleState->enemiesRef())
                    if (e.slot == enemySlot)
                        e.guarding = true;
                return _battleActors->issueEnemy(enemySlot, 1, targetSlot, 0, startAbility);
            }
            else
                printf(
                    "TURN:   the AI chose `%s` -- no actor path for it (the client's states 9/10 are the "
                    "unit's own wait/turn-end; the host's actors have no such action)\n",
                    action.c_str());
            return false;  // no actor path for this action name: the caller must not wait on a pipeline
        });
        printf(
            "TURN: view bridges wired -- the action-pipeline gate (`actionsSettled`) and the turn-init "
            "repair (`checkPosition` 0x1bab314)\n");
    }
    _battleEffects->prepare();  // load the chosen runtime now, not on the first LB
    // The A/B viewer's two buttons (D-11, dev only): one subject, one spawn point, one clock. OFF BY DEFAULT --
    // a dev instrument must be asked for; it defaulted to "1" once and then sat on every battle screen.
    if (std::atoi(envStr("PROBE_DEVFX", "0").c_str()) != 0)
    {
        _devFx = DevFxPanel::create(_battleEffects.get(), battleCanvas, W, LH,
                                    envStr("PROBE_FX_STEM", "wm_1007_cure2_front"));
        // The canvas owns it (it draws in the canvas's 960-tall space), so the scene graph holds it.
        if (_devFx != nullptr)
            battleCanvas->addChild(_devFx, 60);
    }
    // The headless trigger, the panel's own `PROBE_UI_ACT`: `PROBE_DEVFX_FIRE=<frame>:<arm>`
    // (1 = BMB, 2 = EFK) so one run fires exactly one arm and a capture pair diffs the two.
    if (_devFx != nullptr)
        if (const char* d = std::getenv("PROBE_DEVFX_FIRE"))
        {
            int f = 0, arm = 0;
            if (std::sscanf(d, "%d:%d", &f, &arm) == 2)
            {
                _devFx->fireAtFrame(f * 1000 + arm);
                printf("DEVFX: scheduled frame %d -> arm %d (%s)\n", f, arm, arm == 1 ? "BMB" : "EFK");
            }
            else
                printf("DEVFX: PROBE_DEVFX_FIRE '%s' is not <frame>:<arm> -- ignored\n", d);
            fflush(stdout);
        }
    // The guard's effect (`initAction` case 1, 0x1bbbbc8): group 9000170 on its own rect, SIDE-AGNOSTIC --
    // neither `initAction` nor `initMove` is overridden by any class, so a monster's AT 1 runs this block too.
    _battleActors->onGuardEffect = [this](int slot, bool isEnemy, const ax::Rect& rect) {
        if (_battleEffects == nullptr)
            return;
        const int n = _battleEffects->playGroupOnRect(9000170, rect, isEnemy ? "guard (enemy)" : "guard");
        printf("BATTLE: %s %d guard effect -- group 9000170 ('Gard') on its own rect (%d segment(s))\n",
               isEnemy ? "enemy" : "slot", slot, n);
        fflush(stdout);
    };
    _battleActors->onActionStart = [this](bool casterIsEnemy, int slot, long long skillId, int reserveCmd,
                                          int /*cgsId*/, int phase, bool targetIsEnemy, int targetSlot,
                                          const ax::Rect& casterRect, const ax::Rect& targetRect) {
        if (_battleEffects == nullptr)
            return;
        // This callback fires ONCE PER `@` PHASE (the actor replays its CGS per phase), so the phase goes to the
        // effect layer and only that phase's segments and damage divisions are scheduled.
        _battleEffects->setActivePhase(phase);
        if (!casterIsEnemy && (slot < 1 || static_cast<std::size_t>(slot) > _partyUnitIds.size()))
            return;
        // The damage record needs the skill's attack type and element mask; the hit callback carries no skill id,
        // so the action start stamps them for the hits that follow.
        _auxSkillId     = skillId;
        _auxCasterEnemy = casterIsEnemy;
        _auxActionType  = reserveCmd;  // the record's `getActionType()` (6 = the limit command)
        // `BattleUnit::addReceivedActionInfo` 0x1bca790, called per target from `procCommand`: the TARGET records
        // what it received (attacker, action type, the skill's `skillType`). Once per action, not per phase.
        if (phase == 0 && _battleState != nullptr)
        {
            BattleUnitState* rec =
                targetIsEnemy ? _battleState->enemySlot(targetSlot) : _battleState->playerSlot(targetSlot);
            if (rec != nullptr)
            {
                const MonsterSkillRow ms = monsterSkillRow(skillId);
                const int family         = casterIsEnemy ? 3 : (reserveCmd >= 0 && reserveCmd <= 6 ? reserveCmd : 0);
                // A player's skill is not a monster row: the same `yjY4GK3X` column lives on the magic/ability
                // rows. The basic attack (skill 0) is the attack kind by definition.
                int kind = ms.found ? ms.skillType : (skillId == 0 ? 1 : 0);
                if (!casterIsEnemy && !ms.found && skillId != 0)
                {
                    const SkillEffectRow pe = reserveCmd == 2 ? magicEffectRow(skillId) : abilityEffectRow(skillId);
                    if (pe.found)
                        kind = pe.skillType;
                }
                rec->receivedActions.push_back(BattleUnitState::ReceivedAction{family, kind, skillId});
                printf("BATTLEAI: received action recorded on %s %d: family %d, skillType %d, skill %lld\n",
                       targetIsEnemy ? "enemy" : "party", targetSlot, family, kind, skillId);
            }
        }
        // ---- an enemy's action: the same pipeline the player's takes (dash -> action CGS -> this callback),
        // with the skill EFFECT (`5A8SmwyC`) and the hit SCHEDULE built below in this same block.
        if (casterIsEnemy)
        {
            const BattleUnitState* atk = _battleState ? _battleState->enemySlot(slot) : nullptr;
            const BattleUnitState* tgt = _battleState ? _battleState->playerSlot(targetSlot) : nullptr;
            // A SELF/ally action (`targetSlot == 0`, the AI's actTarget 1/4): no party destination. The skill's
            // effect plays at the caster and a pt=3 row applies its status tokens to the CASTER.
            if (atk != nullptr && targetSlot == 0 && skillId != 0)
            {
                const MonsterSkillRow ms = monsterSkillRow(skillId);
                if (!ms.found)
                {
                    printf("BATTLEDMG: the enemy's self action names skill %lld, which has NO fixture row\n", skillId);
                    return;
                }
                if (ms.processType == 3)
                {
                    const std::vector<std::string> toks = clientdata::splitOn(ms.param, ',');
                    const int applied = applyStatusTokens(_battleState->buffs(true, slot), toks, 0, false, slot);
                    printf("BATTLEBUFF: SELF cast %lld '%s' applied %d status term(s) to the caster\n", ms.id,
                           ms.nameJp.c_str(), applied);
                    _battleState->refreshVitals();
                }
                showSkillBanner(ms.nameJp, true);
                const SkillEffectRow fx =
                    parseSkillEffectRecord(ms.id, atk->name, ms.effectFrame, ms.damageFrame, std::string(),
                                           std::to_string(ms.processType), ms.param, "self action");
                const int scheduled = _battleEffects->playMonsterSkill(fx, "self action " + std::to_string(ms.id),
                                                                       casterRect, casterRect, 0, 0,
                                                                       /*casterIsEnemy=*/true, slot, 0);
                printf("BATTLEFX: %d effect(s) scheduled for the self action at the caster\n", scheduled);
                return;
            }
            if (atk == nullptr || tgt == nullptr)
            {
                if (logx::once(std::string("battle_state_slot_") + std::to_string(slot) + "_" +
                               std::to_string(targetSlot)))
                    logx::emit(
                        logx::Cat::Content, logx::Level::Error, "content.missing",
                        logx::fmt("BATTLEDMG: enemy slot %d or party slot %d is not in the state -- "
                                  "no damage",
                                  slot, targetSlot),
                        {{"logical", std::to_string(slot)}, {"target", std::to_string(targetSlot)}, {"kind", "slot"}});
                return;
            }
            // ---- which record: a monster's basic ATTACK does not go through a skill row -- its effect and damage
            // sit on `F_MONSTER_PARTS_MST` (0x1b65968 / 0x1b657cc), coefficient 100.0f; skills use their own table.
            std::string effectFrame, damageFrame, coefTok = "100", skillParam, what;
            int processType    = 1;
            long long recordId = 0;
            // The drain (pt=25) -- the row's own shape (`HostData::drainParams`): absorb %, coefficient, a 1..100
            // chance. The arm computes `calcAttack` and `calcMagic` and picks on vtable +0x15f8; we use ATTACK.
            int drainAbsorb = 0;  // > 0 makes the hit a drain (the caster heals this % of the damage)
            // The action's attack type (`Isb1GDe2`): `getCalcDmgType` 0x1b451b4 maps 1 -> {1}, 2 -> {2}, 3 ->
            // {1,2}, else {}. The basic attack is action type 0, whose constant is {1}, so it starts known.
            int actionAttackType       = 1;
            bool actionAttackTypeKnown = true;
            // the skill row's OWN element CSV, so the enemy's mask follows `getActElemsCsv`
            // exactly as the player's does. The no-skill basic has no row and keeps the base mask.
            std::string enemyElementCsv;
            bool enemyHaveElementCsv = false;
            if (skillId == 0)
            {
                _actionAttackType      = 1;  // the no-skill basic is physical (`actionAttackType`'s own default)
                _actionAttackTypeKnown = true;
                effectFrame            = atk->attackEffectFrame;
                damageFrame            = atk->attackDamageFrame;
                recordId               = atk->unitId;
                what                   = "its unit's own attack record (`MonsterPartsMst` 5A8SmwyC / a9DvZ70c)";
                printf(
                    "BATTLEDMG: enemy slot %d '%s' ATTACK (no skill) -- %s = '%s' / '%s'; coefficient: the "
                    "client's attack default 100.0f (`getDefaultAttackCoefficient`), no skill row involved\n",
                    slot, atk->name.c_str(), what.c_str(), effectFrame.c_str(), damageFrame.c_str());
            }
            else
            {
                const MonsterSkillRow ms = monsterSkillRow(skillId);
                if (!ms.found)
                {
                    printf(
                        "BATTLEDMG: enemy slot %d '%s' acted with skill %lld, which has NO fixture row -- the "
                        "value stays uncomputed\n",
                        slot, atk->name.c_str(), skillId);
                    return;
                }
                actionAttackType       = ms.attackType;  // the generated column is always emitted; an absent
                _actionAttackType      = actionAttackType;
                _actionAttackTypeKnown = true;
                // value reads 0, which maps to category 4 like the client
                enemyElementCsv     = ms.elementCsv;
                enemyHaveElementCsv = ms.haveElementCsv;
                if (ms.processType != 1 && ms.processType != 25)
                {
                    printf(
                        "BATTLEDMG: enemy skill %lld '%s' is process type %d -- the host implements pt=1 and "
                        "pt=25 (the drain) (`battle_ui.md`), so the value stays uncomputed (and with it the "
                        "whole schedule: the effect and the hits are one call)\n",
                        ms.id, ms.nameJp.c_str(), ms.processType);
                    return;
                }
                if (ms.processType == 25)
                {
                    // The drain. The arm (pt=25 entry 0x1b90f14) rolls 1..100 against token[2] and, on a pass,
                    // uses token[1] as the coefficient; it picks ATK vs MAGIC on vtable +0x15f8 -- we take ATTACK.
                    int absorb = 0, chance = 100;
                    float dcoef = 100.0f;
                    std::string dnote;
                    if (!drainParams(ms.param, absorb, dcoef, chance, dnote))
                    {
                        printf("BATTLEDMG: enemy skill %lld '%s' is pt=25 but %s -- nothing computed\n", ms.id,
                               ms.nameJp.c_str(), dnote.c_str());
                        return;
                    }
                    const int roll = damageDraw1To100();
                    printf(
                        "BATTLEDMG: enemy skill %lld '%s' is the DRAIN (pt=25): %s; roll %d vs chance %d "
                        "-> %s (spine: ATTACK -- the client's own selector is a virtual the host does not "
                        "read)\n",
                        ms.id, ms.nameJp.c_str(), dnote.c_str(), roll, chance, roll <= chance ? "PASS" : "NO EFFECT");
                    drainAbsorb = roll <= chance ? absorb : 0;
                    if (drainAbsorb > 0)
                    {
                        // The coefficient rides the ordinary `di`/`coefTok` path below.
                        coefTok = std::to_string(dcoef);
                    }
                    else
                    {
                        printf(
                            "BATTLEDMG: the drain's roll failed -- the value stays 0 (the record's effect "
                            "still plays)\n");
                        coefTok = "0";
                    }
                }
                effectFrame = ms.effectFrame;
                damageFrame = ms.damageFrame;
                processType = ms.processType;
                skillParam  = ms.param;
                recordId    = ms.id;
                what        = "skill " + std::to_string(ms.id) + " '" + ms.nameJp + "'";
                showSkillBanner(ms.nameJp, true);  // the enemy's name plate (`battle_skill_enemy.png`)
            }
            if (!skillParam.empty())  // a skill's token[6]; a basic attack keeps its default 100
            {
                std::size_t start = 0;
                for (int n = 0; n <= 6 && start <= skillParam.size(); ++n)
                {
                    const std::size_t comma = skillParam.find(',', start);
                    const std::string piece =
                        skillParam.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
                    if (n == 6)
                    {
                        coefTok = piece;
                        break;
                    }
                    if (comma == std::string::npos)
                        break;
                    start = comma + 1;
                }
            }
            DamageInputs di;
            // The status terms, through the one helper whose shape is read (BattleBuffs.h):
            // `getTotalUnitAtk` 0x1bd4e34 reads the attacker's buff percent; `calcMagic` 0x1b27f50 the defender's.
            di.atk = statTotalWithBuffs(
                statBase(*atk, 0), statBase(*atk, 0),
                static_cast<float>(_battleState->buffs(atk->enemy, atk->slot).atkUpPer()) + atk->reviseAtkPer +
                    // The stat total's passive terms (`statUpPer`, BattlePassives.h): list 1 is the stat
                    // percent; the EQUIP/tribe/element terms and the NVP floor are named, not built.
                    atk->passives.passiveStatTotal(0, atk->tribeCsv, atk->nvType, equipForPassive(*atk)),
                _battleState->buffs(atk->enemy, atk->slot).atkUp(), static_cast<long long>(atk->reviseAtkAdd),
                // The equipment term the client adds OUTSIDE this getter, and the two percents on its flat
                // (`getOneHandOrTwoHandsStatsuUpPer(3,1)`, `getDualWieldStatusupPer(3,1)`; BattleBuffs.h).
                atk->atkEquip, static_cast<float>(atk->atkEquipPer), static_cast<float>(atk->atkEquipPer2),
                badStatePer(*atk));
            di.def = statTotalWithBuffs(
                statBase(*tgt, 1), statBase(*tgt, 1),
                static_cast<float>(_battleState->buffs(tgt->enemy, tgt->slot).defUpPer()) + tgt->reviseAtkPer +
                    tgt->passives.passiveStatTotal(1, tgt->tribeCsv, tgt->nvType, equipForPassive(*tgt)),
                _battleState->buffs(tgt->enemy, tgt->slot).defUp(), static_cast<long long>(tgt->reviseAtkAdd),
                tgt->defEquip,
                badStatePer(*tgt));  // DEF takes only the client's list-99 equip percent, which is unmodelled
            di.ignoreDefPer    = atk->reviseDefDownPer;  // the ACTING (monster) unit's action status
            di.isIgnoreDef     = atk->ignoreDefAction;   // pt=21's arm only (see BattleState.h)
            di.reviseDamagePer = atk->reviseDamagePer;
            // `BattleUnit::getDamageUpPer()` 0x1bcaebc: buff + passive + FIELD, but the first two are 8-byte
            // stubs returning 0.0f (0x1b87408 / 0x1c1b760), so FIELD is the only nonzero input -- physics here.
            di.damageUpPer = fieldDamageUpPer(
                /*isPlayer=*/!atk->enemy, static_cast<int>(damageCategory(actionAttackType, actionAttackTypeKnown)));
            if (di.damageUpPer != 0)
                printf(
                    "BATTLEDMG: damageUpPer %d -- the FIELD's own term (its buff/passive halves are 0.0f "
                    "stubs in this build)\n",
                    di.damageUpPer);
            // the mask merges (types 1/3) or replaces (type 2/other) with the SKILL ROW's own CSV; the
            // no-skill basic has no row and keeps the base. The FAMILY follows its type.
            const std::vector<int> atkElems =
                actElemMask(elementMaskOf(*atk, _battleState->buffs(atk->enemy, atk->slot)), enemyElementCsv,
                            enemyHaveElementCsv, actionAttackTypeKnown ? actionAttackType : 1);
            const int enemyElemType = actionAttackTypeKnown ? actionAttackType : 1;
            _actionElements         = atkElems;
            // Element resist: the buff half (`getAddElements`, ids 86+e) merged with the skill's CSV by
            // `actElemMask`; the EQUIPMENT half is absent because an enemy has none (`getActElemsCsv` 0x1befbf4).
            {
                di.elementResistPer =
                    elementResistPer(atkElems, enemyElemType, _battleState->buffs(tgt->enemy, tgt->slot));
                // The enemy SKILL path's element trace (the basic one above prints only non-zero too): without
                // this a zero resist is indistinguishable from "no element reached the calculation".
                if (enemyHaveElementCsv)
                    printf(
                        "BATTLEDMG: enemy skill element csv '%s' -> %zu element(s) (type %d); target %s%d "
                        "resist %d\n",
                        enemyElementCsv.c_str(), atkElems.size(), enemyElemType, tgt->enemy ? "enemy " : "party slot ",
                        tgt->slot, di.elementResistPer);
                if (di.elementResistPer != 0)
                    printf(
                        "BATTLEDMG: elementResistPer %d over %zu attacker element(s) (type %d) -- a resistance is "
                        "NEGATIVE\n",
                        di.elementResistPer, atkElems.size(), enemyElemType);
                // The element coefficient: buff third (ids 279/287/295/303 (+5032/5040)) and passive third
                // (lists 91-94), by `elementCoefficientPer` (BattleBuffs.h); FIELD third and overdrive are named.
                di.elementCoefficientPer =
                    elementCoefficientPer(atkElems, enemyElemType, _battleState->buffs(atk->enemy, atk->slot),
                                          atk->passives) +
                    fieldElementCoefficient(atkElems, /*isPlayer=*/!atk->enemy,
                                            /*magic=*/enemyElemType == 2);
                if (di.elementCoefficientPer != 0)
                    printf("BATTLEDMG: elementCoefficientPer %d over %zu element(s), attack type %d\n",
                           di.elementCoefficientPer, atkElems.size(), enemyElemType);
            }
            di.coefficient = static_cast<float>(std::atof(coefTok.c_str()));
            di.weapon      = weaponFluctuation(*atk);  // the equipped item's own fluctuation range
            // `BattleCalc::applyLbDamageUp` 0x1b27550 gates on the ACTION TYPE 6 (or the active skill's +0x40)
            // and applies the percent ADDITIVELY; the host's LB test is its cued command 6 (`_pickedCmd`).
            const int cuedCmd = _actionIcons ? _actionIcons->command(slot) : 0;
            applyLbDamageUpPer(di, _battleState->buffs(atk->enemy, atk->slot), atk->passives,
                               /*isPlayer=*/!atk->enemy, cuedCmd, atk->reserveCmd);
            // Break pair -- lists 95/96, only if `targetIsBreak()` (+0x6f0/+0x6f4/+0x6f8, vtable+0x8b0) -- a PROBE.
            {
                const int cat            = static_cast<int>(damageCategory(actionAttackType, actionAttackTypeKnown));
                di.breakDamageUpPer      = atk->passives.breakDamageUpPer(cat);
                di.breakTakenDamageUpPer = tgt->passives.breakTakenDamageUpPer(cat);
                di.targetIsBreak         = tgt->broken;
                // The passive model's coefficient gate -- computed and PRINTED, not applied: the family it
                // feeds needs the host's action-type model; it would be 0.
                {
                    const int passCoef = atk->passives.coefficientUp(
                        /*skillId=*/reserveCmd == 0 ? 0 : 0, /*processType=*/processType, /*attackType=*/0,
                        /*isLb=*/cuedCmd == 6, /*b2=*/false, /*attackTypeKnown=*/false);
                    if (passCoef != 0)
                        printf(
                            "BATTLEDMG: the passive model's coefficient gate yields %d for this action -- "
                            "COMPUTED, not applied (the coefficient family waits on the host's action type)\n",
                            passCoef);
                }
                if (di.breakDamageUpPer || di.breakTakenDamageUpPer)
                    printf(
                        "BATTLEDMG: break terms -- attacker up %d + target taken %d (category %d); the "
                        "client's `targetIsBreak` gate is a PROBE (its gauge is unmodelled) -> %s\n",
                        di.breakDamageUpPer, di.breakTakenDamageUpPer, cat,
                        di.targetIsBreak ? "APPLIED" : "not applied");
            }
            // `equipDamageChangePer` -- the target's equip-damage buffs, MEANED over the attacker's weapon
            // categories (see BattleState.h). 0 for any enemy attacker, by the client's own stub.
            di.equipDamageChangePer = equipDamageChangePer(*atk, _battleState->buffs(tgt->enemy, tgt->slot));
            if (di.equipDamageChangePer != 0)
                printf(
                    "BATTLEDMG: equipDamageChangePer %d (the target's equip-damage buffs, meaned over the "
                    "attacker's weapon categories)\n",
                    di.equipDamageChangePer);
            di.level = atk->level;
            applyCoefficientFamily(di, _battleState->buffs(atk->enemy, atk->slot), atk->passives, /*skillId=*/0,
                                   processType, /*attackType=*/0, /*attackTypeKnown=*/false, cuedCmd == 6);
            // The crit rider -- `procAttack` rolls once per (action,target) BEFORE the formula:
            // `getRandom(1,100) <= getTotalCriticalPer(target)` (0x1bc3d90); only the basic attack takes it.
            const int critChance = static_cast<int>(criticalChancePer(atk->passives, atk->reviseCritical));
            if (skillId == 0 && critChance != kBaseCriticalChance)
                printf("BATTLEDMG: critical chance %d (base %d + reviseCritical %.2f + passives %d, cap 70)\n",
                       critChance, kBaseCriticalChance, atk->reviseCritical, atk->passives.criticalUpPer());
            const bool critical = skillId == 0 && damageDraw1To100() <= critChance;
            // The target's guard comes from the ICONS' cue -- `BattleUnitState::reserveCmd` has no writer.
            const bool tgtGuards = tgt->guarding;  // `BattleUnit+0x3ad` -- see BattleState.h
            long long total =
                applyPostFormula(damageCalc(di), *atk, *tgt, atkElems, enemyElemType, actionAttackTypeKnown,
                                 _battleState->buffs(atk->enemy, atk->slot).dmgUpPer(), tgtGuards, "action");
            if (critical)
            {
                total = criticalDamage(total);
                printf("BATTLEDMG: CRIT (roll <= %d, procAttack 0x1bc3d90) -> %lld\n", critChance, total);
            }
            printf(
                "BATTLEDMG: enemy slot %d '%s' -- %s (pt=%d, coefficient %s) -> %lld against party slot "
                "%d '%s'\n",
                slot, atk->name.c_str(), what.c_str(), processType, coefTok.c_str(), total, targetSlot,
                tgt->name.c_str());
            // The record, through the SAME driver: the fixture's monster-skill columns are the skill tables'
            // shape (`5A8SmwyC` / `a9DvZ70c` / process type / param CSV), so `parseSkillEffectRecord` reads them.
            const SkillEffectRow fx =
                parseSkillEffectRecord(recordId, atk->name, effectFrame, damageFrame, std::string(),
                                       std::to_string(processType), skillParam, what);
            printf("BATTLEFX: %s -> %s\n", what.c_str(), fx.why.c_str());
            // The value goes WITH the schedule: the shared `_actionDamage` is the player's action-start
            // window and is not touched here -- two same-side actions each hand their own total to their hits.
            const std::string tag =
                skillId == 0 ? std::string("enemy attack (parts row)") : ("monster skill " + std::to_string(recordId));
            const int scheduled = _battleEffects->playMonsterSkill(fx, tag, casterRect, targetRect, targetSlot, total,
                                                                   /*casterIsEnemy=*/true, /*casterSlot=*/slot,
                                                                   /*absorbPercent=*/drainAbsorb, _actionElements);
            printf(
                "BATTLEFX: %d effect(s) scheduled for the monster's action; its hits land on party slot %d "
                "on the record's own frames (a9DvZ70c='%s')\n",
                scheduled, targetSlot, damageFrame.c_str());
            return;  // the player-side block below owns the player's commands only
        }
        // The damage value is computed at the action's start from the state's own ATK/DEF by the client's
        // arithmetic (`DamageCalc`, wrapper 0x1b27118); each division then splits it by the record's percentages.
        _actionDamage = 0;
        _actionElements.clear();
        const BattleUnitState* atk = _battleState ? _battleState->playerSlot(slot) : nullptr;
        const BattleUnitState* tgt = _battleState ? _battleState->enemySlot(1) : nullptr;
        // The coefficient, per process type, from the row's `Ha9G5sCS` column: pt 1 (physical, and the LB
        // family) -> token[6]. Others are mapped but not ported; pt 2 is a RECOVER path (0x1b910c8).
        if (atk == nullptr || tgt == nullptr)
        {
            printf("BATTLEDMG: no battle state for slot %d or the enemy -- the damage stays the fixture\n", slot);
        }
        else
        {
            DamageInputs di;
            // The status terms (see the enemy-side block above for the read).
            di.atk = statTotalWithBuffs(
                statBase(*atk, 0), statBase(*atk, 0),
                static_cast<float>(_battleState->buffs(atk->enemy, atk->slot).atkUpPer()) + atk->reviseAtkPer +
                    // the stat-up list-1 term -- the reader's full note sits at the enemy site
                    atk->passives.passiveStatTotal(0, atk->tribeCsv, atk->nvType, equipForPassive(*atk)),
                _battleState->buffs(atk->enemy, atk->slot).atkUp(), static_cast<long long>(atk->reviseAtkAdd),
                // The equipment flat + its two percents; the reader sits at the enemy site.
                atk->atkEquip, static_cast<float>(atk->atkEquipPer), static_cast<float>(atk->atkEquipPer2),
                badStatePer(*atk));
            di.def = statTotalWithBuffs(
                statBase(*tgt, 1), statBase(*tgt, 1),
                static_cast<float>(_battleState->buffs(tgt->enemy, tgt->slot).defUpPer()) + tgt->reviseAtkPer +
                    tgt->passives.passiveStatTotal(1, tgt->tribeCsv, tgt->nvType, equipForPassive(*tgt)),
                _battleState->buffs(tgt->enemy, tgt->slot).defUp(), static_cast<long long>(tgt->reviseAtkAdd),
                tgt->defEquip, badStatePer(*tgt));  // DEF's list-99 equip percent is unmodelled
            // `getIgnoreDefPer()` forwards to `BattleActionStatus::getReviseDefDownPer()` (0x1beec3c ->
            // [[unit+0x5e0]]->vtable+0x90 -> 0x1b7cecc, `+0x98`), so it is the ACTING unit's action-status field.
            di.ignoreDefPer    = atk->reviseDefDownPer;  // the ACTING unit's action status (the forwarder's target)
            di.isIgnoreDef     = atk->ignoreDefAction;   // pt=21's arm only (see BattleState.h)
            di.reviseDamagePer = atk->reviseDamagePer;   // `getReviseDamagePer`, additive (DamageCalc.cpp)
            // `BattleUnit::getDamageUpPer()` 0x1bcaebc: buff + passive + FIELD, but the first two are 8-byte
            // stubs returning 0.0f (0x1b87408 / 0x1c1b760), so FIELD is the only nonzero input -- physics here.
            di.damageUpPer = fieldDamageUpPer(/*isPlayer=*/!atk->enemy, /*category=*/1);
            if (reserveCmd == 0 && di.damageUpPer != 0)  // skills re-compute this below with their own
                                                         // category; only the basic path owns this value
                printf(
                    "BATTLEDMG: damageUpPer %d -- the FIELD's own term (its buff/passive halves are 0.0f "
                    "stubs in this build)\n",
                    di.damageUpPer);
            // Element resist: the buff half (`getAddElements`, ids 86+e); this BASIC path has no skill row, so
            // no CSV is merged -- the equipment half is absent because an enemy has no equipment.
            const std::vector<int> atkElems = elementMaskOf(*atk, _battleState->buffs(atk->enemy, atk->slot));
            _actionElements                 = atkElems;
            {
                di.elementResistPer = elementResistPer(atkElems, 1, _battleState->buffs(tgt->enemy, tgt->slot));
                if (di.elementResistPer != 0)
                    printf(
                        "BATTLEDMG: elementResistPer %d over %zu attacker element(s) (type 1) -- a resistance is "
                        "NEGATIVE\n",
                        di.elementResistPer, atkElems.size());
                // The element coefficient: buff third (ids 279/287/295/303 (+5032/5040)) and passive third
                // (lists 91-94) via `elementCoefficientPer` (BattleBuffs.h); its FIELD third is named there.
                di.elementCoefficientPer =
                    elementCoefficientPer(atkElems, 1, _battleState->buffs(atk->enemy, atk->slot), atk->passives) +
                    fieldElementCoefficient(atkElems, /*isPlayer=*/!atk->enemy, /*magic=*/false);
                if (di.elementCoefficientPer != 0)
                    printf("BATTLEDMG: elementCoefficientPer %d over %zu element(s), attack type 1\n",
                           di.elementCoefficientPer, atkElems.size());
            }

            if (di.ignoreDefPer != 0)
                printf("BATTLEDMG: ignoreDefPer %d -- the acting unit's action status (getReviseDefDownPer)\n",
                       di.ignoreDefPer);
            // the weapon term: `getWeaponFluctuation` -- the equipped item's `hitRange` bounds
            // (`min + rand % (max-min+1)`), or 100 when none carries one; the jump twin is a `mov w0,#100` stub.
            di.weapon         = weaponFluctuation(*atk);
            const int cuedCmd = _actionIcons ? _actionIcons->command(slot) : 0;
            applyLbDamageUpPer(di, _battleState->buffs(atk->enemy, atk->slot), atk->passives,
                               /*isPlayer=*/!atk->enemy, cuedCmd, atk->reserveCmd);
            // Break pair -- lists 95/96, only if `targetIsBreak()` (+0x6f0/+0x6f4/+0x6f8, byte +0x1045) -- a PROBE.
            {
                const int cat            = 1;
                di.breakDamageUpPer      = atk->passives.breakDamageUpPer(cat);
                di.breakTakenDamageUpPer = tgt->passives.breakTakenDamageUpPer(cat);
                di.targetIsBreak         = tgt->broken;
                if (reserveCmd == 0 &&
                    (di.breakDamageUpPer || di.breakTakenDamageUpPer))  // skills re-compute with their own category
                    printf(
                        "BATTLEDMG: break terms -- attacker up %d + target taken %d (category %d); the "
                        "client's `targetIsBreak` gate is a PROBE (its gauge is unmodelled) -> %s\n",
                        di.breakDamageUpPer, di.breakTakenDamageUpPer, cat,
                        di.targetIsBreak ? "APPLIED" : "not applied");
            }
            di.equipDamageChangePer = equipDamageChangePer(*atk, _battleState->buffs(tgt->enemy, tgt->slot));
            di.level                = atk->level;
            di.limitExLv            = atk->limitExLv;  // `getUnitLimitExLv` (BattleUnit+0x370) -- the
                                                       // instance's EX level (re-stats)
            if (reserveCmd == 0)
            {
                // the basic attack has no skill row, so its process type is 0 -- the gate's all-"0" fallback
                // form is the one path that does not depend on it.
                applyCoefficientFamily(di, _battleState->buffs(atk->enemy, atk->slot), atk->passives, /*skillId=*/0,
                                       /*processType=*/0, /*attackType=*/0,
                                       /*attackTypeKnown=*/false, cuedCmd == 6);
                di.coefficient = 100.0f;  // the basic attack's own coefficient (0x1b27118)
                // The crit rider (see DamageCalc.h): v9.0.0 rolls it in `procAttack` 0x1bc3d90, once per
                // (action,target), BEFORE the formula's own 85..100 draw; `procCommand` skills do not.
                const int critChance = static_cast<int>(criticalChancePer(atk->passives, atk->reviseCritical));
                if (critChance != kBaseCriticalChance)
                    printf("BATTLEDMG: critical chance %d (base %d + reviseCritical %.2f + passives %d, cap 70)\n",
                           critChance, kBaseCriticalChance, atk->reviseCritical, atk->passives.criticalUpPer());
                const bool critical  = damageDraw1To100() <= critChance;
                const bool tgtGuards = tgt->guarding;
                _actionDamage =
                    applyPostFormula(monsterDamageOverride(damageCalc(di), *atk, *tgt), *atk, *tgt, atkElems, 1, true,
                                     _battleState->buffs(atk->enemy, atk->slot).dmgUpPer(), tgtGuards, "basic attack");
                if (critical)
                {
                    _actionDamage = criticalDamage(_actionDamage);
                    printf("BATTLEDMG: CRIT (roll <= %d, procAttack 0x1bc3d90) -> %lld\n", critChance, _actionDamage);
                }
                printf(
                    "BATTLEDMG: computed %lld for slot %d vs the enemy (basic attack, coefficient 100 [the "
                    "client's own]; modifiers 0 -- none is modelled yet)\n",
                    _actionDamage, slot);
            }
            else
            {
                const long long s = slot;
                long long rowId   = 0;
                SkillEffectRow row;
                if (reserveCmd == 6)
                {
                    const UnitView casterV = unitView(_partyUnitIds[static_cast<std::size_t>(slot - 1)]);
                    rowId                  = casterV.master.limitBurstId;
                    // the coefficient is per (LB id, LB level) -- `F_LIMITBURST_LV_MST`.
                    row = limitBurstEffectRow(rowId, casterV.inst.lbLv);
                }
                else if ((reserveCmd == 2 || reserveCmd == 3) && s < (long long)_pickedSkillId.size())
                {
                    rowId = _pickedSkillId[static_cast<std::size_t>(slot)];
                    row   = reserveCmd == 2 ? magicEffectRow(rowId) : abilityEffectRow(rowId);
                }
                // The row's `@` phase count is the action's length in phase-units -- the actor
                // replays its CGS that many times and this callback fires once per replay.
                if (_battleActors != nullptr)
                    _battleActors->setActionPhases(casterIsEnemy, slot, row.found ? row.phaseCount : 1);
                const int pt = row.processTypeRaw.empty() ? 0 : std::atoi(row.processTypeRaw.c_str());
                float coef   = 0.0f;
                std::string note;
                // The magic arms first (a magic row's phase is one of the mapped magic types), then the
                // physical family -- each with its own FORMULA, so a magic total never uses the attack arithmetic.
                const bool isMagic = row.found && magicCoefficient(row, coef, note);
                const bool isPhys  = !isMagic && row.found && physicalCoefficient(row, coef, note);
                // pt=102 supplies the NUMERATOR as a `long long` (0x1b26b44 reads no ATK at all), so its base
                // is passed as `di.atk` -- the field's meaning inverted, deliberately, and named in the log line.
                long long armBase = 0;
                // The arm's own `getTotalDef(1,1,1)` runs on the ATTACKER (x22 = `procCommand`'s first unit
                // argument), a DIFFERENT unit from the `def` the formula divides by.
                const bool isPt102 =
                    !isMagic && !isPhys && row.found && attackParamsPt102(row, atk->def, armBase, coef, note);
                // the two scripted action-status arms: pt=21 is the attack family (numerator from
                // `getTotalAtk(1, actionType==6)`, flag `+0xe8c`); pt=70 reads token[3] as ignore-MDEF.
                float pt21Coef = 0.0f, pt70Coef = 0.0f, pt113Coef = 0.0f;
                int pt21AtkPer = 0, pt21AtkAdd = 0, pt21DefDown = 0;
                int pt70IntlPer = 0, pt70IntlAdd = 0, pt70IgnMdef = 0, pt113IgnMdef = 0;
                const bool isPt21  = !isMagic && !isPhys && !isPt102 && row.found &&
                                     attackParamsPt21(row, pt21Coef, pt21AtkPer, pt21AtkAdd, pt21DefDown, note);
                const bool isPt70  = !isMagic && !isPhys && !isPt102 && !isPt21 && row.found &&
                                     attackParamsPt70(row, pt70Coef, pt70IntlPer, pt70IntlAdd, pt70IgnMdef, note);
                const bool isPt113 = !isMagic && !isPhys && !isPt102 && !isPt21 && !isPt70 && row.found &&
                                     attackParamsPt113(row, pt113Coef, pt113IgnMdef, note);
                // The action's element list, published BEFORE the arm dispatch: `getActElemsCsv` is the record's
                // own list whatever the process type, and the hit carries it (the absorb gate reads it).
                const int actionElemType = row.haveAttackType ? row.attackType : (isMagic ? 2 : 1);
                _actionElements          = actElemMask(elementMaskOf(*atk, _battleState->buffs(atk->enemy, atk->slot)),
                                                       row.elementCsv, row.haveElementCsv, actionElemType);
                if (isMagic || isPhys || isPt102 || isPt21 || isPt70 || isPt113)
                {
                    di.coefficient = isPt21 ? pt21Coef : (isPt70 ? pt70Coef : (isPt113 ? pt113Coef : coef));
                    if (isPt102)
                        di.atk = armBase;
                    const BattleUnitBuffList& ab = _battleState->buffs(atk->enemy, atk->slot);
                    const BattleUnitBuffList& tb = _battleState->buffs(tgt->enemy, tgt->slot);
                    di.intl                      = statTotalWithBuffs(
                        statBase(*atk, 2), statBase(*atk, 2),
                        static_cast<float>(ab.intlUpPer()) + atk->reviseAtkPer +
                            atk->passives.passiveStatTotal(2, atk->tribeCsv, atk->nvType, equipForPassive(*atk)),
                        ab.intlUp(),
                        0,  // the astat's INTL add is not in the host's action-status model (named)
                        atk->magEquip, badStatePer(*atk));
                    di.mnd = statTotalWithBuffs(
                        statBase(*tgt, 3), statBase(*tgt, 3),
                        tb.mndUpPer() + tgt->reviseAtkPer +
                            tgt->passives.passiveStatTotal(3, tgt->tribeCsv, tgt->nvType, equipForPassive(*tgt)),
                        tb.mndUp(),
                        0,                                  // ... nor its MND add
                        tgt->sprEquip, badStatePer(*tgt));  // the client's list-99 equip percent is unmodelled
                    di.mdefUpPer       = static_cast<int>(tb.mdefUpPer());  // the client's own float getter
                    di.reviseDamagePer = atk->reviseDamagePer;
                    // `BattleUnit::getDamageUpPer()` 0x1bcaebc: buff + passive + FIELD, but the first two
                    // are 8-byte stubs (0x1b87408 / 0x1c1b760); the FORM follows the damage-type CSV (0x1bcaf28).
                    const int actionCat = static_cast<int>(damageCategory(row.attackType, row.haveAttackType));
                    if (!row.haveAttackType)
                        printf(
                            "BATTLEDMG: this row's attack type is absent from our record -- the break "
                            "category and the damageUpPer form take the client's unset-value fallback "
                            "(category 4)\n");
                    // the skill's own element CSV shapes the mask through `actElemMask`.
                    printf("BATTLEDMG: the skill's own element CSV (Jn6BbR2P -> SkillMstBase+0x150) = '%s'%s\n",
                           row.elementCsv.c_str(),
                           row.haveElementCsv ? ""
                                              : " (absent from the record; the "
                                                "mask stays buff+equipment)");
                    di.damageUpPer = fieldDamageUpPer(/*isPlayer=*/!atk->enemy, actionCat);
                    if (di.damageUpPer != 0)
                        printf(
                            "BATTLEDMG: damageUpPer %d -- the FIELD's own term (its buff/passive halves "
                            "are 0.0f stubs in this build)\n",
                            di.damageUpPer);
                    di.ignoreDefPer = atk->reviseDefDownPer;
                    di.isIgnoreDef  = atk->ignoreDefAction;  // pt=21's arm only (see BattleState.h)
                    // `getIgnoreMdefPer` -- the ATTACKER's own field (`[unit+0x930]`), read by `calcMagic`
                    // 0x1b27f04: `mnd -= mnd*per/100` for per >= 1; `PROBE_REVISE` field 5 exercises it.
                    di.ignoreMdefPer = atk->ignoreMdefPer;
                    if (di.ignoreMdefPer != 0)
                        printf("BATTLEDMG: ignoreMdefPer %d (the acting unit's own field; magic only)\n",
                               di.ignoreMdefPer);
                    // The arms' own tokens, applied after the defaults so they win.
                    if (isPt21)
                    {
                        // The arm's tokens JOIN the accumulator the default block built -- `getTotalUnitAtk` sums
                        // every percent source (0x1bd4f04) and the equipment flat is added outside it (0x1bcbf60).
                        const std::vector<EquipForPassive> atkEquipV = equipForPassive(*atk);
                        const int passivePer = atk->passives.passiveStatTotal(0, atk->tribeCsv, atk->nvType, atkEquipV);
                        const float atkPer   = ab.atkUpPer() + atk->reviseAtkPer + static_cast<float>(pt21AtkPer) +
                                               static_cast<float>(passivePer);
                        const long long atkAdd = static_cast<long long>(atk->reviseAtkAdd) + pt21AtkAdd;
                        di.atk = statTotalWithBuffs(statBase(*atk, 0), statBase(*atk, 0), atkPer, ab.atkUp(), atkAdd,
                                                    atk->atkEquip, static_cast<float>(atk->atkEquipPer),
                                                    static_cast<float>(atk->atkEquipPer2), badStatePer(*atk));
                        printf(
                            "BATTLEDMG: atk = base %lld + %lld x %.2f%% (buff %d + revise %d + arm %d + "
                            "passive %d [list1 %d + tribe %d + list6 %d + list74 %d + list10004 %d]) + equip "
                            "%lld + %lld x %d%% / %d%% + flat %lld (reviseAdd %lld) -> %lld\n",
                            statBase(*atk, 0), statBase(*atk, 0), atkPer, static_cast<int>(ab.atkUpPer()),
                            static_cast<int>(atk->reviseAtkPer), pt21AtkPer, passivePer, atk->passives.statUpPer(0),
                            atk->passives.tribeStatUpPer(0, atk->tribeCsv),
                            atk->passives.equipCategoryStatUpPer(1, atkEquipV),
                            atk->passives.equipIdStatUpPer(1, atkEquipV),
                            atk->passives.elementWeaponStatUpPer(3, atkEquipV), atk->atkEquip, atk->atkEquip,
                            atk->atkEquipPer, atk->atkEquipPer2, ab.atkUp(), atkAdd, di.atk);
                        di.isIgnoreDef  = true;
                        di.ignoreDefPer = pt21DefDown;
                        printf(
                            "BATTLEDMG: pt=21 arm -- reviseAtkPer %d, reviseAtkAdd %d, reviseDefDownPer %d, "
                            "ignoreDef ON (0x1b92528)\n",
                            pt21AtkPer, pt21AtkAdd, pt21DefDown);
                    }
                    if (isPt70)
                    {
                        di.intl = statTotalWithBuffs(
                            statBase(*atk, 2), statBase(*atk, 2),
                            static_cast<float>(ab.intlUpPer()) + atk->reviseAtkPer + static_cast<float>(pt70IntlPer) +
                                atk->passives.passiveStatTotal(2, atk->tribeCsv, atk->nvType, equipForPassive(*atk)),
                            ab.intlUp(), static_cast<long long>(pt70IntlAdd), atk->magEquip, badStatePer(*atk));
                        di.ignoreMdefPer = pt70IgnMdef;
                        printf(
                            "BATTLEDMG: pt=70 arm -- reviseIntlPer %d, reviseIntlAdd %d, ignoreMdefPer %d "
                            "(0x1b96a88)\n",
                            pt70IntlPer, pt70IntlAdd, pt70IgnMdef);
                    }
                    if (isPt113)
                    {
                        // the pt=113 arm reads token[1]/token[2] as CHANCE GATES, not an intl pair, so
                        // the stat total keeps the state's own revision; only the MDEF percent moves.
                        di.ignoreMdefPer = pt113IgnMdef;
                        printf("BATTLEDMG: pt=113 arm -- coefficient %.2f (token[0], FLOAT), ignoreMdefPer %d\n",
                               di.coefficient, pt113IgnMdef);
                    }
                    // `di.ignoreMdefPer` is the acting unit's own field (`getIgnoreMdefPer`, slot 0x11f0 / +0x930);
                    // the pt=70/113 arms override it from token[3]. The two element values come from above.
                    const int elemType              = actionElemType;
                    const std::vector<int> atkElems = _actionElements;
                    {
                        const int cuedCmd = _actionIcons ? _actionIcons->command(slot) : 0;
                        applyLbDamageUpPer(di, _battleState->buffs(atk->enemy, atk->slot), atk->passives,
                                           /*isPlayer=*/!atk->enemy, cuedCmd, atk->reserveCmd);
                        // Break pair -- lists 95/96, only if `targetIsBreak()` (+0x6f0/+0x6f4/+0x6f8) -- a PROBE.
                        {
                            const int cat            = actionCat;
                            di.breakDamageUpPer      = atk->passives.breakDamageUpPer(cat);
                            di.breakTakenDamageUpPer = tgt->passives.breakTakenDamageUpPer(cat);
                            di.targetIsBreak         = tgt->broken;
                            if (di.breakDamageUpPer || di.breakTakenDamageUpPer)
                                printf(
                                    "BATTLEDMG: break terms -- attacker up %d + target taken %d (category %d); the "
                                    "client's `targetIsBreak` gate is a PROBE (its gauge is unmodelled) -> %s\n",
                                    di.breakDamageUpPer, di.breakTakenDamageUpPer, cat,
                                    di.targetIsBreak ? "APPLIED" : "not applied");
                        }
                        di.equipDamageChangePer =
                            equipDamageChangePer(*atk, _battleState->buffs(tgt->enemy, tgt->slot));
                        di.elementResistPer =
                            elementResistPer(atkElems, elemType, _battleState->buffs(tgt->enemy, tgt->slot));
                        if (di.elementResistPer != 0)
                            printf(
                                "BATTLEDMG: elementResistPer %d over %zu attacker element(s) (type %d) -- a "
                                "resistance is NEGATIVE\n",
                                di.elementResistPer, atkElems.size(), elemType);
                        di.elementCoefficientPer =
                            elementCoefficientPer(atkElems, elemType, _battleState->buffs(atk->enemy, atk->slot),
                                                  atk->passives) +
                            fieldElementCoefficient(atkElems, /*isPlayer=*/!atk->enemy, /*magic=*/isMagic);
                        if (di.elementCoefficientPer != 0)
                            printf("BATTLEDMG: elementCoefficientPer %d over %zu element(s), attack type %d\n",
                                   di.elementCoefficientPer, atkElems.size(), elemType);
                    }

                    // the row's own attack type, when its record carried one (the gate's `L1` test)
                    applyCoefficientFamily(di, _battleState->buffs(atk->enemy, atk->slot), atk->passives,
                                           /*skillId=*/0, pt, row.attackType, row.haveAttackType, cuedCmd == 6);
                    // No crit rider: `procCommand` arms attach no critical flag; only `procAttack` rolls one.
                    const bool tgtGuards = tgt->guarding;
                    _actionDamage        = applyPostFormula(
                        monsterDamageOverride((isMagic || isPt70 || isPt113) ? damageCalcMagic(di) : damageCalc(di),
                                              *atk, *tgt),
                        *atk, *tgt, atkElems, elemType, true, _battleState->buffs(atk->enemy, atk->slot).dmgUpPer(),
                        tgtGuards, "skill");
                    printf(
                        "BATTLEDMG: computed %lld for slot %d vs the enemy (cmd %d, %s formula, %s; "
                        "modifiers 0 -- none is modelled yet)\n",
                        _actionDamage, slot, reserveCmd, (isMagic || isPt70 || isPt113) ? "MAGIC" : "attack",
                        note.c_str());
                }
                else if (pt == 2)
                {
                    // The heal: `calcMagicRecover` 0x1b2847c rides the SAME `_actionDamage` channel;
                    // what it MEANS is decided by the sides at the hit (ally heals / enemy damages).
                    long long flatAdd = 0;
                    float recCoef     = 100.0f;
                    std::string rnote;
                    if (recoverParams(row, flatAdd, recCoef, rnote))
                    {
                        RecoverInputs ri;
                        // `calcMagicRecover` 0x1b2847c calls `getTotalIntl(1,1,1)`/`getTotalMnd(1,1,1)` on the
                        // CASTER (0x1b284ac / 0x1b284c4) -- the buff-wrapped totals, not the raw `atk->mag`/`spr`.
                        const BattleUnitBuffList& ab = _battleState->buffs(atk->enemy, atk->slot);
                        ri.intl                      = statTotalWithBuffs(
                            statBase(*atk, 2), statBase(*atk, 2),
                            ab.intlUpPer() + atk->reviseAtkPer +
                                atk->passives.passiveStatTotal(2, atk->tribeCsv, atk->nvType, equipForPassive(*atk)),
                            ab.intlUp(),
                            0,  // the astat's INTL add is not in the host's model
                            atk->magEquip, badStatePer(*atk));
                        ri.mnd = statTotalWithBuffs(
                            statBase(*atk, 3), statBase(*atk, 3),
                            ab.mndUpPer() + atk->reviseAtkPer +
                                atk->passives.passiveStatTotal(3, atk->tribeCsv, atk->nvType, equipForPassive(*atk)),
                            ab.mndUp(),
                            0,  // ... nor its MND add
                            atk->sprEquip, badStatePer(*atk));
                        ri.coefficient = recCoef;
                        ri.flatAdd     = flatAdd;
                        // The four coefficient getters (0x1b284fc-0x1b28550) -- asked with (isLb,b2) = (1,1),
                        // (1,1), (1) and (1,0): a heal is not an LB, but these are the getters' own arguments.
                        ri.coefficientUp =
                            atk->passives.coefficientUp(/*skillId=*/0, pt, row.attackType,
                                                        /*isLb=*/true, /*b2=*/true, row.haveAttackType) +
                            ab.coefficientUpGated(219, /*moraleForm=*/false, /*skillId=*/0, pt, row.attackType,
                                                  /*isLb=*/true, /*b2=*/true, row.haveAttackType);
                        ri.lbCoefficientUp =
                            ab.coefficientUpGated(384, /*moraleForm=*/false, /*skillId=*/0, pt, row.attackType,
                                                  /*isLb=*/true, /*b2=*/true, row.haveAttackType);
                        ri.coefficientUpByMorale   = ab.coefficientUpGated(5010, /*moraleForm=*/true, /*skillId=*/0, pt,
                                                                           row.attackType, /*isLb=*/true,
                                                                           /*b2=*/false, row.haveAttackType);
                        ri.lbCoefficientUpByMorale = ab.coefficientUpGated(5011, /*moraleForm=*/true, /*skillId=*/0, pt,
                                                                           row.attackType, /*isLb=*/true,
                                                                           /*b2=*/false, row.haveAttackType);
                        _actionDamage              = damageCalcRecover(ri);
                        printf(
                            "BATTLEDMG: cmd %d row %lld is process type 2 -- the RECOVER path: %s -> a heal of "
                            "%lld on the ally side\n",
                            reserveCmd, rowId, rnote.c_str(), _actionDamage);
                    }
                    else
                        printf("BATTLEDMG: cmd %d row %lld is process type 2 (a HEAL) but %s -- nothing computed\n",
                               reserveCmd, rowId, rnote.c_str());
                }
                else
                    printf(
                        "BATTLEDMG: cmd %d row %lld: no computed value -- %s (pt=%d; the arm table maps the "
                        "other process types' tokens, but their FORMULA is not ported)\n",
                        reserveCmd, rowId, note.c_str(), pt);
            }
        }
        // a picked MAGIC (2) or SPECIAL ability (3) row -- the same data-driven schedule as the LB,
        // sourced from `F_MAGIC_MST` / `F_ABILITY_MST` by the row's own id (recorded by the menu's `setOnPick`).
        if (reserveCmd == 2 || reserveCmd == 3)
        {
            const std::size_t s     = static_cast<std::size_t>(slot);
            const long long skillId = s < _pickedSkillId.size() ? _pickedSkillId[s] : 0;
            if (skillId <= 0 || _pickedCmd[s] != reserveCmd)
            {
                printf(
                    "BATTLEFX: slot %d issued reserved command %d but no %s row is picked (a cue change "
                    "clears it) -- no effect\n",
                    slot, reserveCmd, reserveCmd == 2 ? "magic" : "special");
                return;
            }
            if (reserveCmd == 2)
                _battleEffects->playMagic(skillId, casterRect, targetRect, _actionDamage > 0 ? _actionDamage : -1,
                                          targetSlot, slot, _actionElements);
            else
                _battleEffects->playAbility(skillId, casterRect, targetRect, _actionDamage > 0 ? _actionDamage : -1,
                                            targetSlot, slot, _actionElements);
            return;
        }
        if (reserveCmd == 0)
        {
            // the BASIC ATTACK's record is the ATTACKER'S OWN `F_UNIT_MST` row -- `procAttack` 0x1bc3cdc
            // fetches virtual slot 0xf18 (`UnitMst+0x158`) at 0x1bc3f80 -- NOT the learned `F_ABILITY_MST` row.
            _battleEffects->playAttack(_partyUnitIds[static_cast<std::size_t>(slot - 1)], casterRect, targetRect,
                                       _actionDamage, targetSlot, slot, _actionElements);
            return;
        }
        if (reserveCmd != 6)
        {
            // guard (1) and the beast/item families have no invoker yet -- their execution paths are
            // unread (the reserve commands themselves are known; the effect half is not).
            printf("BATTLEFX: slot %d reserved command %d -- no effect invoker (guard/beast/item unread)\n", slot,
                   reserveCmd);
            return;
        }
        const long long lbId = unitView(_partyUnitIds[static_cast<std::size_t>(slot - 1)]).master.limitBurstId;
        if (lbId <= 0)
        {
            printf("BATTLEFX: slot %d has no limit-burst id in its master row -- no effect\n", slot);
            return;
        }
        // THE SPEND -- `BattleUnit::initAction` 0x1bbbee0 subtracts the burst's cost when the action executes
        // (`isFullLbp() && isEnableLimitBurst()` is the client's issue gate; ours is the menu row and this line).
        if (BattleUnitState* caster = _battleState ? _battleState->playerSlot(slot) : nullptr)
        {
            if (!caster->lbFull())
            {
                printf(
                    "BATTLEFX: slot %d issued its LB with lbp %d/%d -- NOT full; the menu pick gate refuses "
                    "this (S-2), so this is a probe path. `isUseLimitBurst` 0x1b3e8fc would refuse it too.\n",
                    slot, caster->lbp, caster->lbpMax);
            }
            else
                _battleState->spendLb(*caster);
        }
        _battleEffects->playLimitBurst(lbId, unitView(_partyUnitIds[static_cast<std::size_t>(slot - 1)]).inst.lbLv,
                                       casterRect, targetRect, _actionDamage > 0 ? _actionDamage : -1, slot,
                                       _actionElements);
    };
    // The damage division's clock (STAGED): the LB row's own `a9DvZ70c`, the record the client's
    // `getDamageList` reads -- frames 3/59, split 20%/80%; the VALUE is a fixture (`PROBE_HIT_TOTAL`, CHOSEN).
    const int hitTotal = (int)std::strtol(envStr("PROBE_HIT_TOTAL", "10000").c_str(), nullptr, 10);
    // Font 50 = `battle_damage_physics`. The kind dispatch's fallback is 27, and which branch THIS LB takes
    // is UNRESOLVED (`DamageDivData` pos 3 / type 2 consumers unread); `PROBE_HIT_FONT` is an instrument.
    const int hitFont = (int)std::strtol(envStr("PROBE_HIT_FONT", "50").c_str(), nullptr, 10);
    // Value-dependent in the client: `DamageParam+0x28` defaults to 1 (the ctor's `0x100000000` store) and
    // `calcDamageResist` switches it to 0 or 2 by its comparisons; 2 -> scale 0.5 is the emulator A/B.
    const int hitSize = (int)std::strtol(envStr("PROBE_HIT_DISPSIZE", "2").c_str(), nullptr, 10);
    // The chain SE's real gate does not exist yet: `se_battle_chain_*` is FFBE's chain feedback and
    // `decHp` gates it on `isEnableChain` + a count >= 1 + a NEW attacker. Off; `PROBE_CHAIN_SE=1` restores.
    const bool chainSe    = envStr("PROBE_CHAIN_SE", "0") != "0";
    _battleEffects->onHit = [this, hitTotal, hitFont, hitSize, chainSe, battleField](
                                bool targetIsEnemy, int targetSlot, int ordinal, int percent, int pos, int type,
                                long long actionTotal, bool casterIsEnemy, int casterSlot, int absorbPercent,
                                const std::vector<int>& actionElements) {
        // The value is the computed total when the calculator sourced this action, else the fixture -- and
        // the line says WHICH. `-1` means "no computed value", so a computed ZERO stays distinguishable.
        if (!targetIsEnemy && !casterIsEnemy)
        {
            // The RECOVER path: the action's value (`actionTotal`) is the heal the calculator computed from the
            // row's own tokens; the division's percent splits it as it splits damage, and `heal` clamps at hpMax.
            if (actionTotal <= 0)
            {
                printf(
                    "BATTLEDMG: an ally-side record from a PLAYER caster with NO computed heal (%lld) -- the "
                    "division is not applied\n",
                    actionTotal);
                fflush(stdout);
                return;
            }
            const long long healValue = actionTotal * percent / 100;
            if (_battleState != nullptr)
            {
                if (BattleUnitState* who = _battleState->playerSlot(targetSlot))
                {
                    const long long before  = who->hp;
                    const long long applied = _battleState->heal(*who, healValue);
                    printf(
                        "BATTLEDMG: HEAL %lld -> party %d '%s' HP %lld -> %lld (applied %lld, clamped at "
                        "hpMax %lld; setRecover 0x1bc4624 via calcMagicRecover 0x1b2847c)\n",
                        healValue, targetSlot, who->name.c_str(), before, who->hp, applied, who->hpMax);
                    refreshPartyTiles();
                    ax::Rect numRect;
                    if (_battleActors != nullptr && _battleActors->targetRect(targetSlot, /*enemy=*/false, numRect))
                        // `FONT_RESOURCE_PATH`'s `[0x1c]` = `font/battle_recover` (id 28 in `fontPath`): a heal
                        // draws the RECOVER font, not the damage font the hit used.
                        BattleDamageDisplay::spawn(battleField, numRect, healValue, 28, hitSize, 3);
                }
            }
            fflush(stdout);
            return;
        }
        // `addReceivedDamageInfo` 0x1bcebd8: each landed hit appends to the target's `+0x1110` list with the
        // damage type (the `setDamage` sites pass 1 physical / 2 magic) and the skill's element CSV.
        std::vector<int> hitElements;  // the element NUMBERS this hit carries (the absorb gate reads them)
        if (_battleState != nullptr)
        {
            BattleUnitState* hitTarget =
                targetIsEnemy ? _battleState->enemySlot(targetSlot) : _battleState->playerSlot(targetSlot);
            if (hitTarget != nullptr)
            {
                const MonsterSkillRow ms = monsterSkillRow(_auxSkillId);
                const SkillEffectRow pe  = _auxCasterEnemy
                                               ? SkillEffectRow{}
                                               : (_auxSkillId == 0 ? SkillEffectRow{} : abilityEffectRow(_auxSkillId));
                const int attackType     = ms.found ? ms.attackType : (pe.found ? pe.attackType : 0);
                const std::string& elems = ms.found ? ms.elementCsv : pe.elementCsv;
                int mask                 = 0;
                hitElements              = actionElements;  // the ACTION's list, as the damage calc used it
                for (int e : hitElements)
                    mask |= 1 << e;
                std::size_t start = 0;
                for (int i = 1; i <= 8; ++i)
                {
                    const std::size_t comma = elems.find(',', start);
                    const std::string bit =
                        elems.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
                    if (!bit.empty() && bit != "0")
                    {
                        mask |= 1 << i;
                        if (std::find(hitElements.begin(), hitElements.end(), i) == hitElements.end())
                            hitElements.push_back(i);  // the element NUMBERS, for the absorb gate
                    }
                    if (comma == std::string::npos)
                        break;
                    start = comma + 1;
                }
                // `getCalcDmgType` 0x1b451b4 expands attack type 3 ("both") to `1,2`, so the client's three
                // `setDamage` branches create a type-1 and a type-2 record; the host mirrors that pair.
                const int types[2] = {attackType == 3 ? 1 : attackType, attackType == 3 ? 2 : 0};
                for (int i = 0; i < 2; ++i)
                    if (types[i] != 0)
                        hitTarget->receivedDamages.push_back(
                            BattleUnitState::ReceivedDamage{types[i], mask, _auxActionType, attackType});
            }
        }
        const long long total = actionTotal >= 0 ? actionTotal : static_cast<long long>(hitTotal);
        const long long value = total * percent / 100;
        printf("BATTLEDMG: hit %d -> %lld HP (%d%% of the %s total %lld; record pos %d type %d)\n", ordinal, value,
               percent, actionTotal >= 0 ? "COMPUTED" : "fixture", total, pos, type);
        // The HP write-back: `clampDamage` then the client's `decHp` floor/cap (`BattleState::decHp`), and the
        // bar follows with its lagging white tail (`UnitHpBar::updateBarAnime`).
        if (_battleState != nullptr)
        {
            // The hit lands on WHATEVER the record's side says -- the party's units are the
            // target of an enemy's action, and their display is the panel tiles made re-readable.
            if (BattleUnitState* tgt =
                    targetIsEnemy ? _battleState->enemySlot(targetSlot) : _battleState->playerSlot(targetSlot))
            {
                // ELEMENT ABSORPTION (proc 42): the client re-labels the record Proc 1 -> 2 in
                // `DamageData::initialize` 0x1b2c98c, so `update` heals by `getDamage()` and `decHp` never runs.
                if (_battleState->absorbsElement(*tgt, hitElements))
                {
                    const long long before = tgt->hp;
                    const long long healed = _battleState->heal(*tgt, value);
                    printf(
                        "BATTLEDMG: ABSORBED (element absorption: passive 42 and/or buff 5001+e; element(s) %s) -- "
                        "as the client's Proc-2 relabel would, "
                        "this HEALS instead of decHp: %s %d '%s' HP %lld -> %lld (+%lld of %lld); "
                        "the LB-crystal roll and the drain are NOT applied (named)\n",
                        [&] {
                        std::string e;
                        for (int v : hitElements)
                            e += (e.empty() ? "" : ",") + std::to_string(v);
                        return e;
                    }().c_str(), targetIsEnemy ? "enemy" : "party", targetSlot, tgt->name.c_str(), before, tgt->hp,
                        healed, value);
                    if (targetIsEnemy)
                    {
                        if (_enemyHpBar != nullptr)
                            static_cast<BattleHpBar*>(_enemyHpBar)
                                ->setPercent(tgt->hpMax > 0 ? (float)tgt->hp / (float)tgt->hpMax : 0.0f, true);
                    }
                    else
                        refreshPartyTiles();
                    // The number: Proc 2's `w21 = 0x1c` is a BITMAP-FONT index (`FONT_RESOURCE_PATH[0x1c]` =
                    // `font/battle_recover`), so the font carries the colour; `spawn`'s last argument is zOrder.
                    {
                        // The client's Proc-2 kind is `0x1c` = `font/battle_recover` (id 28); the VALUE is the
                        // record's own `+0x318`, which `update` never writes back, so it is NOT the HP clamp.
                        ax::Rect numRect;
                        if (_battleActors != nullptr && _battleActors->targetRect(targetSlot, targetIsEnemy, numRect))
                            BattleDamageDisplay::spawn(battleField, numRect, value, 28, hitSize, 3);
                    }
                    return;
                }
                const long long before = tgt->hp;
                // The damage RECORD's own accumulator (`BattleUnit+0x9b8`), before the HP clamp -- written
                // inside `decHp(DamageData*)`; it returns the RECORDED value (capped at hp-1) the popup takes.
                const long long rec = _battleState->noteReceivedDamage(*tgt, value);
                // The HP write keeps the RAW value: `decHp(DamageData*)` leaves hp-1 and a separate pass kills,
                // while the host's `decHp(long long)` floors at 0 -- a named divergence (no checkDead pass).
                const bool alive = _battleState->decHp(*tgt, value);
                // The counter decision (`setDamage` 0x1bac520); the CATEGORY is `getCategory()`, from the
                // ACTION's attack type (3 makes a 1 and a 2, `getCalcDmgType`), never the record's `type`.
                using battleCounter::DamageCategory;
                const DamageCategory catFirst = damageCategory(_actionAttackType, _actionAttackTypeKnown);
                const DamageCategory cats[2] = {_actionAttackType == 3 ? DamageCategory::Physical : catFirst,
                                                _actionAttackType == 3 ? DamageCategory::Magic : DamageCategory::Other};
                const bool haveSecond        = _actionAttackType == 3;
                if (BattleUnitState* act =
                        casterIsEnemy ? _battleState->enemySlot(casterSlot) : _battleState->playerSlot(casterSlot))
                    for (int i = 0; i < 2; ++i)
                        if (i == 0 || haveSecond)
                            battleCounter::noteDamageLanded(*_battleState, *act, *tgt, value, cats[i],
                                                            /*isReserve=*/false);
                if (targetIsEnemy && _battleState != nullptr)
                    _battleState->addTurnDamage(rec);  // the per-turn popup's total, the same recorded value
                const float afterPct = tgt->hpMax > 0 ? (float)tgt->hp / (float)tgt->hpMax : 0.0f;
                printf(
                    "BATTLEDMG: %s %d '%s' HP %lld -> %lld (clampDamage 0..9,999,999,999 then "
                    "floor(0)/cap(%lld); alive=%s; totalDamage(+0x9b8)=%lld, recorded=%lld)\n",
                    targetIsEnemy ? "enemy" : "party", targetSlot, tgt->name.c_str(), before, tgt->hp, tgt->hpMax,
                    alive ? "yes" : "NO", tgt->totalDamage, rec);
                if (targetIsEnemy)
                {
                    // No hit-side AI write: `initTurn` zeroes the per-turn half of the block (flags 11..20,
                    // 31..35) for the side whose turn opens, which is what used to look like a "wake" here.
                    if (_enemyHpBar != nullptr)
                        static_cast<BattleHpBar*>(_enemyHpBar)->setPercent(afterPct, true);
                }
                else
                    refreshPartyTiles();
                // The LB-crystal drop: rolled in `DamageData::update` ONCE PER DAMAGE RECORD (the host's `onHit`
                // is per division, so `ordinal == 1`), with the ATTACKER's check count (`UnitMst+0x170`: 6), 35%.
                if (targetIsEnemy && !casterIsEnemy && ordinal == 1)
                {
                    const bool overkill          = value > before;  // the target's overkill predicate (vcall 0x1380)
                    const BattleUnitState* atk   = _battleState->playerSlot(casterSlot);
                    const int checks             = atk != nullptr ? atk->dropCheckCnt : 1;
                    const std::vector<int> slots = _battleState->rollLbCrystals(*tgt, overkill, checks);
                    ax::Rect fromRect;
                    if (!slots.empty() && _battleActors != nullptr &&
                        _battleActors->targetRect(targetSlot, /*enemy=*/true, fromRect))
                    {
                        // The spawn point is the rect's BOTTOM-centre, not its middle: the client passes the
                        // damage rect (centre at the feet); this host's rect is the whole sprite.
                        const ax::Vec2 from(fromRect.getMidX(), fromRect.getMinY());
                        for (int dstSlot : slots)
                        {
                            BattleLbCrystal::spawn(
                                battleField, from,
                                // Resolved at LAUNCH (after the hang), as the client's `getDestPoint` does.
                                [this, dstSlot]() {
                                ax::Rect r;
                                if (_battleActors != nullptr && _battleActors->targetRect(dstSlot, false, r))
                                    return ax::Vec2(r.getMidX(), r.getMidY());
                                return ax::Vec2(0.0f, 0.0f);
                            }, [this, dstSlot]() {
                                if (_battleState != nullptr)
                                    if (BattleUnitState* u = _battleState->playerSlot(dstSlot))
                                        _battleState->addLimitBurstCrystal(*u);
                                refreshPartyTiles();
                            });
                        }
                    }
                }
                if (!alive)
                {
                    // Who dies how: an ENEMY fades (`MonsterUnit::deadFadeOut`, `3t7pZM5V`), only AFTER the
                    // action's last hit + `+0xf70`'s 10 frames; a PLAYER plays 6 dying -> 7 dead.
                    if (_battleActors)
                    {
                        if (targetIsEnemy)
                            _battleActors->noteEnemyDead(targetSlot, tgt->deadEffect);
                        else
                            _battleActors->playDeath(targetSlot, /*enemy=*/false, tgt->deadEffect);
                    }
                    else
                        printf(
                            "BATTLEDMG: HP 0 but no actor layer is attached -- the death sheets (cgs 6/7) "
                            "cannot be played\n");
                }
            }
        }
        // The hit SE: `decHp`'s chain branch plays `playSystemSe(cue)` under chain state -- `isEnableChain`,
        // a count >= 1 and a NEW attacker (`BattleUnit+0xf28`; 66 chain, 67 element, 68 spark) -- unmodelled.
        if (ordinal == 1)
        {
            if (chainSe)
                playRecoveredSe("battle hit", "se_battle_chain_normal",
                                "decHp 0x1bd0fb4 -> playSystemSe(0x42): new-attacker chain SE (hit 2 same "
                                "attacker -> reset + skip; staged rule, PROBE_CHAIN_SE=1)");
            else
                printf(
                    "BATTLEDMG: chain SE SUPPRESSED -- `se_battle_chain_*` is chain feedback and its gate "
                    "(isEnableChain + chain count >= 1 + a new attacker) is not modelled; the LB's own SE "
                    "is unaffected. PROBE_CHAIN_SE=1 restores the staged hit-1 rule\n");
        }
        // The drain (pt=25): the caster takes back a share of the damage it dealt -- the user's observation
        // of the original is the acceptance; the share is token[0] (`drainParams`), applied after the hit.
        if (absorbPercent > 0 && casterSlot >= 1)
        {
            const long long drained  = value * absorbPercent / 100;
            BattleUnitState* drainer = casterIsEnemy ? (_battleState ? _battleState->enemySlot(casterSlot) : nullptr)
                                                     : (_battleState ? _battleState->playerSlot(casterSlot) : nullptr);
            if (drainer != nullptr && _battleState != nullptr)
            {
                const long long before  = drainer->hp;
                const long long applied = _battleState->heal(*drainer, drained);
                printf(
                    "BATTLEDMG: DRAIN %d%% of %lld = %lld -> the caster (%s %d '%s') HP %lld -> %lld (applied "
                    "%lld, clamped at hpMax %lld)\n",
                    absorbPercent, value, drained, casterIsEnemy ? "enemy" : "party", casterSlot, drainer->name.c_str(),
                    before, drainer->hp, applied, drainer->hpMax);
                if (casterIsEnemy)
                {
                    // The single `_enemyHpBar` is SLOT 1's; a second enemy's HP has no bar, so a drain by it
                    // would move the wrong one -- the log line is the evidence until per-slot bars exist.
                    if (casterSlot == 1 && _enemyHpBar != nullptr)
                        static_cast<BattleHpBar*>(_enemyHpBar)
                            ->setPercent(drainer->hpMax > 0 ? (float)drainer->hp / (float)drainer->hpMax : 0.0f, true);
                    else if (casterSlot != 1)
                        printf(
                            "BATTLEDMG: DRAIN's caster is enemy slot %d -- the screen has only slot 1's HP bar, "
                            "so no bar follows this one (the state above is the value)\n",
                            casterSlot);
                }
                else
                    refreshPartyTiles();
            }
        }
        if (_battleActors)
        {
            _battleActors->vibeTarget(targetSlot, targetIsEnemy);  // `setVibe`, once per damage division
            // The number -- `DamageData::update`'s display half, in the SHAKEN theater: the label is on
            // GameLayer 3 and `shakeLayer(2,5,...)` moves 2..5, so it moves with the enemy; z 3 is above units.
            ax::Rect numRect;
            if (_battleActors->targetRect(targetSlot, targetIsEnemy, numRect))
                BattleDamageDisplay::spawn(battleField, numRect, value, hitFont, hitSize, 3);
        }
        fflush(stdout);
    };
    printf(
        "BATTLEFX: ready -- an LB issue walks F_LIMITBURST_MST -> F_EFFECT_GROUP_MST -> F_EFFECT_MST "
        "(PROBE_FX_IMPL=bishamon for the client's own runtime)\n");

    printf("PROBE: begin\nPROBE: mode        = battle\n");
    printf("PROBE: fixed delta = %.6f (deterministic)\n", kFixedDelta);
    fflush(stdout);
}

void MainScene::teardownBattleScreen(UiSlotHost&)
{
    _battleMode = false;
    if (_battleCanvasNode != nullptr)
        setSceneInputRecursive(_battleCanvasNode, false);
    if (_battleInfoUi != nullptr)
        _battleInfoUi->setInputEnabled(false);
    _battleTouch.reset();
    _flickNavi           = nullptr;
    _actionIcons         = nullptr;
    _footerIndicators    = nullptr;
    _footerAutoEnabled   = true;
    _footerRepeatEnabled = true;
    _footerReloadEnabled = true;
    _battleActors.reset();
    _battleEffects.reset();
    _devFx   = nullptr;
    _manager = nullptr;
    _emitter = nullptr;
    _ui      = nullptr;
    _battleState.reset();
    _battleInputs.reset();
    _battleWave.reset();
    _battleScript.reset();
    _battleEntry    = BattleEntry{};
    _winScriptTried = false;
    _scriptPageShown.clear();
    _battleFieldNode  = nullptr;
    _battleCanvasNode = nullptr;
    _battleInfoUi     = nullptr;
    _preTurnFixture.clear();
    _battleUnitScale = 1.7f;
    _battleCanvasH   = 960.0f;
    _enemySprites.clear();
    _turnResult              = nullptr;
    _skillBanner             = nullptr;
    _skillBannerArt          = nullptr;
    _skillBannerLabel        = nullptr;
    _auxSkillId              = 0;
    _actionAttackType        = 1;
    _actionAttackTypeKnown   = true;
    _auxActionType           = 0;
    _auxCasterEnemy          = false;
    _skillBannerFrames       = 0;
    _lastTurnDamage          = 0;
    _lastTurnChain           = 0;
    _battleContentUnresolved = false;
    _battleEndHandled        = false;
    _waveClearFrames         = -1;
    _celebrationFrames       = -1;
    _clearBanner             = nullptr;
    _enemyHpBar              = nullptr;
    _battleItems.clear();
    _dropResults.clear();
    _actionDamage = 0;
    _actionElements.clear();
    _abilitySlot = 0;
    _reserveSlot = 0;
    _pickedCmd.clear();
    _pickedSkillId.clear();
    _uiLayer     = nullptr;
    _itemMenu    = nullptr;
    _abilityMenu = nullptr;
    _partyUnitIds.clear();
    _battleW     = 640.0f;
    _censusEvery = 0;
    _censusNext  = 0;
}

void MainScene::setBattleInputEnabled(bool on)
{
    if (_battleCanvasNode != nullptr)
        setSceneInputRecursive(_battleCanvasNode, on);
    if (_battleInfoUi != nullptr)
        _battleInfoUi->setInputEnabled(on);
}

bool MainScene::init()
{
    if (!Scene::init())
        return false;

    _director->setStatsDisplay(false);  // ON in the scaffold; it draws over every frame and contaminates a diff.

    // The resolution, once, for EVERY mode (see applyProbeResolution's header for why it lives there).
    applyProbeResolution();

    // Mode switch: PROBE_MODE=ui builds the shipped-screen UI probe; anything else (or unset) is
    // today's Effekseer effect path, unchanged.
    const char* mode = std::getenv("PROBE_MODE");
    // A SHIPPED launch passes no mode: start at the beginning (`play` = splash -> title -> home). Every probe
    // names its mode, so "unset" can only mean a player double-clicked the binary.
    if (mode == nullptr || *mode == '\0')
        mode = "play";
    // The MODE FACT: a capability run is only evidence for the mode it actually ran, and a mode nobody walked must
    // not be silently "covered" by a log that came from somewhere else. This is the one event every run emits.
    logx::emit(logx::Cat::App, logx::Level::Info, "app.mode", "probe mode resolved", {{"mode", mode}});
    _uiMode = mode && std::string(mode) == "ui";

    // PROBE_LIVE=1: announce it up front, before any mode builds -- every screen mode returns from here, so
    // a banner placed later is never reached (which is how the first version of this landed in dead code).
    if (liveMode())
        printf(
            "PROBE_LIVE: human mode - window held open, captures OFF. Close the window (or Ctrl-C) to "
            "exit. Do NOT wrap this in xvfb-run (that is an invisible virtual framebuffer).\n");

    _uiMode = mode && std::string(mode) == "ui";

    // ---- PROBE_MODE=video: one two-stream VP9 Matroska (colour + alpha) over a checkerboard; the video probe ----
    if (std::string(mode ? mode : "") == "video")
    {
        const auto videoSize = _director->getVisibleSize();
        auto* bg             = DrawNode::create();
        const float cell     = 64.0f;
        for (float y = 0; y < videoSize.height; y += cell)
        {
            for (float x = 0; x < videoSize.width; x += cell)
            {
                const bool dark = (static_cast<int>(x / cell) + static_cast<int>(y / cell)) & 1;
                const float x1  = std::min(x + cell, videoSize.width);
                const float y1  = std::min(y + cell, videoSize.height);
                bg->drawSolidRect(Vec2(x, y), Vec2(x1, y1),
                                  dark ? Color(0.20f, 0.20f, 0.20f, 1.0f) : Color(0.30f, 0.30f, 0.30f, 1.0f));
            }
        }
        addChild(bg, 1000);
        printf("VIDEO: visible %.0fx%.0f\n", videoSize.width, videoSize.height);

        const char* videoPath = std::getenv("PROBE_VIDEO");
        if (videoPath == nullptr || *videoPath == 0)
        {
            printf("VIDEO: PROBE_VIDEO is required (a two-stream MKV, e.g. tmp/video_samples/alpha28.mkv)\n");
        }
        else
        {
            auto* video = VideoNode::create(videoPath);
            if (video != nullptr)
            {
                const auto s = video->getContentSize();
                video->setPosition((videoSize.width - s.width) * 0.5f, (videoSize.height - s.height) * 0.5f);
                printf("VIDEO: node %.0fx%.0f at %.0f,%.0f\n", s.width, s.height, video->getPositionX(),
                       video->getPositionY());
                addChild(video, 1001);
            }
            else
            {
                printf("VIDEO: could not open %s\n", videoPath);
            }
        }
        // The default camera can still hold the AppDelegate's startup canvas when this mode returns early;
        // re-apply the ortho view for the probe's design size, as the shipped-screen modes do on frame 1.
        if (auto* cam = getDefaultCamera())
            probeConfigOrthoCamera(cam, Vec2(videoSize.width, videoSize.height), -1024.0f, 1024.0f);

        printf("PROBE: begin\nPROBE: mode        = video\n");
        fflush(stdout);
        scheduleUpdate();
        return true;
    }

    // ---- PROBE_MODE=vortex: the Dimensional Vortex chain (five tabs, the chamber list), plain rows -----
    if (std::string(mode ? mode : "") == "vortex")
    {
        routeTo(RouteScreen::Vortex, false);
        printf("PROBE: begin\nPROBE: mode        = vortex\n");
        fflush(stdout);
        scheduleUpdate();  // every other mode does: without it `_frames` never advances, so capture and the
                           // `_frames == N` gates (the battle probe's cadence) are dead in this mode.
        return true;
    }

    // ---- PROBE_MODE=runtime: the screen runtime's first artifact -- the 186-slot rack and the transition
    // runner, driven as a deterministic sequence so the LOG proves the persistence and teardown rules.
    if (std::string(mode ? mode : "") == "runtime")
    {
        printf("PROBE: begin\nPROBE: mode        = runtime\n");
        fflush(stdout);
        addChild(makeRuntimeProbe());
        return true;
    }

    // ---- PROBE_MODE=result: the result sequence's FORM table, and whether each form's layouts are packed
    if (std::string(mode ? mode : "") == "result")
    {
        const int missing = result::runFormProbe();
        std::printf("PROBE: result forms missing=%d\n", missing);
        fflush(stdout);
        _director->end();
        return true;
    }

    // ---- PROBE_MODE=resultpage: build a form's FIRST result page (the summary) and hold it for a capture;
    // `PROBE_RESULT_FORM` picks the form (unset = the default). Its row score says what the tier carries.
    const std::string resultPageMode = mode ? mode : "";
    if (resultPageMode == "resultpage")
    {
        // The mode line FIRST: `run_probe.py --mode resultpage` asserts it, and a mode that never announces
        // itself turns a good run into "WRONG RUN" -- which is what happened the first time it was used.
        printf("PROBE: begin\nPROBE: mode        = resultpage\n");
        fflush(stdout);
        _uiMode             = true;  // a SCREEN: lets the frame loop behave as a UI screen (captures included)
        const char* formKey = std::getenv("PROBE_RESULT_FORM");
        const int rows      = result::runPageProbe(this, formKey);
        std::printf("PROBE: resultpage form=%s rows=%d\n", formKey ? formKey : "(default)", rows);
        fflush(stdout);
        // The mode IS the frame loop: without it the scene draws once with the startup camera (a shrunken
        // picture, black margins) and no page tick runs, so the exp countdown and motion are dead.
        scheduleUpdate();
        return true;
    }

    // ---- PROBE_MODE=battleroute: the in-place Vortex -> BattleScreen -> Result -> Vortex walk ----
    if (resultPageMode == "battleroute")
    {
        printf("PROBE: begin\nPROBE: mode        = battleroute\n");
        fflush(stdout);
        _uiMode        = true;
        _modeFlowStage = 0;
        _modeFlowAt    = _frames + 4;
        routeTo(RouteScreen::Vortex, false);
        scheduleUpdate();
        return true;
    }

    // ---- PROBE_MODE=resultlive: the LIVE Result sequence via MainScene's UiScreenRouter (no probe host) ----
    if (resultPageMode == "resultlive")
    {
        printf("PROBE: begin\nPROBE: mode        = resultlive\n");
        fflush(stdout);
        _uiMode          = true;
        _battleMode      = true;  // beginResultSequence's guard; no battle state is built in this mode
        _resultProbeAuto = true;
        beginResultSequence();
        scheduleUpdate();
        return true;
    }

    // ---- PROBE_MODE=navcheck: the screen-runtime spine's contract fixture (slots, stack, transitions) ----
    // Runs and exits -- no scene is built; the spine runs on plain nodes, so no pixels are involved.
    if (std::string(mode ? mode : "") == "navcheck")
    {
        printf("PROBE: begin\nPROBE: mode        = navcheck\n");
        const int rc = navSelfCheck();
        printf("PROBE: navcheck rc=%d\n", rc);
        fflush(stdout);
        _director->end();
        if (rc)
            std::exit(rc > 0 ? 1 : 0);  // a failing fixture must fail the RUN, not only print
        return true;
    }

    // ---- PROBE_MODE=equipcheck: the gear record + store fixture (the test the evidence ledger asks for) ----
    // Runs and exits -- no scene is built; every check encodes a graded claim from design/units_and_loadouts.md.
    if (std::string(mode ? mode : "") == "equipcheck")
    {
        printf("PROBE: begin\nPROBE: mode        = equipcheck\n");
        const int rc = equipSelfCheck();
        printf("PROBE: equipcheck rc=%d\n", rc);
        fflush(stdout);
        _director->end();
        if (rc)
            std::exit(rc > 0 ? 1 : 0);  // a failing fixture must fail the RUN, not only print
        return true;
    }

    // ---- PROBE_MODE=gachacheck: the gacha banner fixture + parser selfcheck (Stage 4 fixture gate) ----
    // Runs and exits -- no scene is built; encodes the locked Stage 3 contract grammars and predicates.
    if (std::string(mode ? mode : "") == "gachacheck")
    {
        printf("PROBE: begin\nPROBE: mode        = gachacheck\n");
        const char* bfEnv    = std::getenv("PROBE_GACHA_FIXTURE");
        const char* rfEnv    = std::getenv("PROBE_GACHA_RATES");
        const std::string bf = (bfEnv && *bfEnv) ? std::string(bfEnv) : hostDir() + "/gacha/banner_fixture.tsv";
        const std::string rf = (rfEnv && *rfEnv) ? std::string(rfEnv) : hostDir() + "/gacha/rate_fixture.tsv";
        const int rc         = gacha::gachaSelfCheck(bf, rf);
        printf("PROBE: gachacheck rc=%d\n", rc);
        fflush(stdout);
        _director->end();
        if (rc)
            std::exit(rc > 0 ? 1 : 0);
        return true;
    }

    // ---- PROBE_MODE=gachapull: banner-1 pull pure logic -- pool fixture -> draw -> Authority commit ----
    // Runs and exits -- no scene is built; the pool/patterns/slot are all env-selected (contract section 3).
    if (std::string(mode ? mode : "") == "gachapull")
    {
        printf("PROBE: begin\nPROBE: mode        = gachapull\n");
        const std::string pool     = envStr("PROBE_GACHA_POOL", hostDir() + "/gacha/pool_fixture.tsv");
        const std::string patterns = envStr("PROBE_GACHA_PATTERNS", hostDir() + "/gacha/pattern_fixture.tsv");
        const int rc               = gacha::gachaPullProbe(pool, patterns);
        printf("PROBE: gachapull rc=%d\n", rc);
        fflush(stdout);
        _director->end();
        if (rc)
            std::exit(rc > 0 ? 1 : 0);  // a failing fixture must fail the RUN, not only print
        return true;
    }

    // ---- PROBE_MODE=unitlist: the roster container's fixture. The fixture shipped with no mode running it,
    // so its check count was a number nothing reproduced; the mode is what makes that number a run.
    if (std::string(mode ? mode : "") == "unitlist")
    {
        printf("PROBE: begin\nPROBE: mode        = unitlist\n");
        const int rc = unitListSelfCheck();
        printf("PROBE: unitlist rc=%d\n", rc);
        fflush(stdout);
        _director->end();
        if (rc)
            std::exit(rc > 0 ? 1 : 0);  // a failing fixture must fail the RUN, not only print
        return true;
    }

    // ---- PROBE_MODE=unitfilter: the roster consumer over the live projection (the sort/filter
    // family's first observational check; not hermetic -- it reads the real roster rows).
    if (std::string(mode ? mode : "") == "unitfilter")
    {
        printf("PROBE: begin\nPROBE: mode        = unitfilter\n");
        const int rc = unitFilterCheck();
        printf("PROBE: unitfilter rc=%d\n", rc);
        fflush(stdout);
        _director->end();
        if (rc)
            std::exit(rc > 0 ? 1 : 0);  // a failing fixture must fail the RUN, not only print
        return true;
    }

    // ---- PROBE_MODE=ss5check: the decoder gate for the vendored SS5 player -----
    // Runs and exits -- no scene is built.
    if (std::string(mode ? mode : "") == "ss5check")
    {
        printf("PROBE: begin\nPROBE: mode        = ss5check\n");
        fflush(stdout);
        const char* rootEnv    = std::getenv("PROBE_SS5_ROOT");
        const std::string root = rootEnv ? std::string(rootEnv) : apppaths::dataPath("ffbe/cpk_extract/common_lang");
        const char* dec        = std::getenv("PROBE_SS5_DECODE_MAX");
        const char* expP       = std::getenv("PROBE_SS5_EXPECT_PACKS");
        const char* expA       = std::getenv("PROBE_SS5_EXPECT_ANIMS");
        const char* expR       = std::getenv("PROBE_SS5_EXPECT_PARTS");
        const char* expF       = std::getenv("PROBE_SS5_EXPECT_FRAMES");
        // Defaults are tools/ss5_inspect.py --sweep cpk_extract/common_lang's own totals; the
        // caller passes them through so the two implementations are compared, not one asserted.
        const long long eP = expP ? std::atoll(expP) : 9372;
        const long long eA = expA ? std::atoll(expA) : 9372;
        const long long eR = expR ? std::atoll(expR) : 79129;
        const long long eF = expF ? std::atoll(expF) : 4191503;
        const int dMax     = dec ? std::atoi(dec) : 12;
        // Quiet by default -- the per-pack trace is ~1000 lines for 12 files. PROBE_SS5_VERBOSE=1.
        const bool verbose = std::getenv("PROBE_SS5_VERBOSE") != nullptr;

        const int rc = ss5gate::run(root, eP, eA, eR, eF, dMax, verbose);
        std::printf("PROBE: ss5check rc=%d\n", rc);
        fflush(stdout);
        _director->end();
        return true;
    }

    if (_uiMode)
    {
        // The layout CSV is authored in a 640x960 (iPP) top-left space, so the window and the
        // design resolution are both 640x960 and layout units map 1:1 (the policy is EXACT_FIT).
        printf("PROBE_UI: window=%.0fx%.0f design=%.0fx%.0f EXACT_FIT\n", probeWindowSize().width,
               probeWindowSize().height, probeResW(), probeResH());

        auto ui = UiScene::create();
        if (ui)
        {
            addChild(ui, 0);
            _ui = ui;
            ui->useInputSurface(_input.get(), 0);
            _input->setInitialized(true);
        }

        {
            const auto vp = probeViewportRect();
            const auto rs = probeRenderSize();
            const auto ds = _director->getRenderView()->getDesignResolutionSize();
            printf(
                "PROBE_UI_VIEW: window=%.0fx%.0f renderSize=%.0fx%.0f design=%.0fx%.0f "
                "viewport=(%.0f,%.0f,%.0fx%.0f)\n",
                probeWindowSize().width, probeWindowSize().height, rs.width, rs.height, ds.width, ds.height,
                vp.origin.x, vp.origin.y, vp.size.width, vp.size.height);
        }

        // Witness sprite: small, corner-parked, Axmol-drawn.
        // sq_check1.png is loaded by UiScene's atlas pass, so it doubles as a load check.
        auto witness = Sprite::createWithSpriteFrameName("sq_check1.png");
        if (witness && !std::getenv("PROBE_NO_SPRITE"))
        {
            const float kSpriteScale = 0.25f;
            witness->setPosition(Vec2(16, 16));
            witness->setScale(kSpriteScale);
            addChild(witness, 10);
            const auto sz = witness->getContentSize();
            printf("PROBE_SPRITE_BBOX: x=[0,%.0f] y_top=[0,%.0f] (bottom-left corner)\n",
                   16 + sz.width * kSpriteScale * 0.5f, 16 + sz.height * kSpriteScale * 0.5f);
        }
        else if (!witness)
        {
            printf("PROBE_SPRITE: witness frame sq_check1.png NULL (atlas not loaded?)\n");
        }

        printf("PROBE: begin\n");
        printf("PROBE: mode        = ui\n");
        printf("PROBE: fixed delta = %.6f (deterministic)\n", kFixedDelta);
        fflush(stdout);

        scheduleUpdate();
        return true;
    }  // if (_uiMode)

    // ---- PROBE_MODE=unit: a real unit/monster sprite animation (EdgeAnime), from the game's own data.
    if (std::string(mode ? mode : "") == "unit")
    {
        _unitMode                = true;
        const int unitId         = std::atoi(envStr("PROBE_UNIT_ID", "100000315").c_str());
        const std::string action = envStr("PROBE_UNIT_ACTION", "idle");
        const float scale        = (float)std::atof(envStr("PROBE_UNIT_SCALE", "2").c_str());

        auto player = EdgeAnimePlayer::create(unitId, action);
        if (player)
        {
            const auto vs = _director->getVisibleSize();
            player->setPosition(Vec2(vs.width * 0.5f, vs.height * 0.5f));
            player->setScale(scale);
            addChild(player, 0);
        }
        printf("PROBE: begin\n");
        printf("PROBE: mode        = unit\n");

        // The unit's real identity, from the game's own data.
        const auto ident = lookupUnit(unitId);
        if (ident.found)
        {
            printf("PROBE: unit.nameJp = %s\n", ident.nameJp.c_str());
            printf("PROBE: unit.nameEn = %s\n", ident.hasEn ? ident.nameEn.c_str() : "(none)");
            printf("PROBE: unit.rarity = %d\n", ident.rarity);
            printf("PROBE: unit.series = %s\n", ident.series.c_str());
            // The two master enums the roster counts and the ability gate read (see UnitIdentity's comments).
            printf("PROBE: unit.useType = %d\n", ident.useType);
            printf("PROBE: unit.nvType = %d\n", ident.nvType);
            printf("PROBE: unit.equipCategories = %s\n", ident.equipCategories.c_str());
            // Acceptance here is observational, not a spec reading: the identity must be *visible*.
            const auto vv = _director->getVisibleSize();
            auto label    = Label::createWithSystemFont(ident.hasEn ? ident.nameEn : ident.nameJp, "Arial", 40);
            label->setPosition(Vec2(vv.width * 0.5f, vv.height * 0.93f));
            addChild(label, 20);
        }
        else
        {
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("PROBE: unit.ident  = NOT FOUND (id %d)", unitId),
                       {{"logical", std::to_string(unitId)}, {"kind", "unit"}});
        }
        printf("PROBE: unit        = id=%d action=%s scale=%.1f\n", unitId, action.c_str(), scale);
        printf("PROBE: fixed delta = %.6f (deterministic)\n", kFixedDelta);
        fflush(stdout);
        scheduleUpdate();
        return true;
    }

    // ---- PROBE_MODE=battle: the battle screen routed through the rack (slot 10 + info 35) ----
    if (std::string(mode ? mode : "") == "battle")
    {
        _router->setTransition(SlotTransition{});
        _router->changeScreenOwned(std::make_unique<BattleScreen>(this), false);
        scheduleUpdate();
        return true;
    }

    // ---- PROBE_MODE=unitdetail: the shipped unit detail screen -- four layouts, each in its own local space:
    // the outer (family-selected), `layout_unit_detail_header.csv`, `_common.csv` and `layout_unit_status.csv`.
    if (std::string(mode ? mode : "") == "unitdetail")
    {
        _unitDetailMode = true;

        const int uid = std::atoi(envStr("PROBE_UNIT_ID", "100000315").c_str());
        // The composition is the canonical builder in unit/UnitDetailScreen.cpp -- this probe and the pushed
        // screen share ONE artifact; the env knobs below are probe-only (`PROBE_UNIT_LEVEL` lives in UnitView).
        const long long instance = std::atoll(envStr("PROBE_UNIT_INSTANCE", "0").c_str());
        const UnitView v         = instance != 0 ? unitView(uid, instance) : unitView(uid);
        UnitDetailPageOptions opts;
        opts.badge                = envStr("PROBE_UNIT_BADGE", "");
        opts.charaScale           = (float)std::atof(envStr("PROBE_CHARA_SCALE", "1.8").c_str());
        opts.action               = envStr("PROBE_UNIT_ACTION", "idle");
        opts.overlay              = envStr("PROBE_OVERLAY", "closed");
        const UnitDetailPage page = buildUnitDetailPage(v, opts);
        if (page.ui != nullptr)
        {
            addChild(page.ui, 5);
            _ui = page.ui;
            page.ui->useInputSurface(_input.get(), 0);
            _input->setInitialized(true);
        }
        printf("PROBE: begin\nPROBE: mode        = unitdetail\n");
        fflush(stdout);
        scheduleUpdate();
        return true;
    }

    // ---- PROBE_MODE=unitdetailfold: the overlay fold's pure-logic selfcheck (Stage 4) ----
    // Runs and exits -- no scene is built; the two acceptance fixtures print line-for-line.
    if (std::string(mode ? mode : "") == "unitdetailfold")
    {
        printf("PROBE: begin\nPROBE: mode        = unitdetailfold\n");
        const int rc = runUnitDetailFoldSelfCheck();
        printf("PROBE: unitdetailfold rc=%d\n", rc);
        fflush(stdout);
        _director->end();
        if (rc)
            std::exit(rc > 0 ? 1 : 0);  // a failing fixture must fail the RUN, not only print
        return true;
    }

    // ---- PROBE_MODE=card: the unit-list card -- `UnitUI::setLayout` 0x1ac6d98 composes it in code (no layout
    // rows), audited. Knobs: PROBE_CARD_ID/INDEX/NO/STARS/SKIP/SCALE/ACTIVE/AT.
    if (mode && std::string(mode) == "card")
    {
        const int uid     = std::atoi(envStr("PROBE_CARD_ID", envStr("PROBE_UNIT_ID", "100000315")).c_str());
        const int index   = std::atoi(envStr("PROBE_CARD_INDEX", "1").c_str());
        const float scale = (float)std::atof(envStr("PROBE_CARD_SCALE", "1").c_str());
        const bool active = std::atoi(envStr("PROBE_CARD_ACTIVE", "0").c_str()) != 0;
        float atX = 160.0f, atY = 900.0f;
        {
            const std::string at = envStr("PROBE_CARD_AT", "");
            const auto comma     = at.find(',');
            if (comma != std::string::npos)
            {
                atX = (float)std::atof(at.substr(0, comma).c_str());
                atY = (float)std::atof(at.substr(comma + 1).c_str());
            }
        }
        const std::string UIU = res::dir("cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/unit") + "/";
        const std::string UIS =
            res::dir("cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/image/ui/unit") + "/";
        const std::string UID =
            res::dir("cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/dictionary") + "/";
        auto fu = FileUtils::getInstance();
        fu->addSearchPath(UIU);
        fu->addSearchPath(UIS);
        fu->addSearchPath(UID);
        auto sfc = SpriteFrameCache::getInstance();
        // Resolved through the provider (`res::file`), not by concatenating a physical directory: the provider
        // picks the mount that WINS (an overlay in a higher-priority pack is found) and the read is traced.
        for (const auto& [dir, stem] :
             {std::pair{UIS, "unit_charastand"}, std::pair{UIU, "unit_ext3"}, std::pair{UID, "dictionary"}})
        {
            const std::string plist = res::file(dir, std::string(stem) + ".plist");
            const std::string png   = res::file(dir, std::string(stem) + ".png");
            if (plist.empty() || png.empty())
                continue;  // logged by the provider as a `file` miss; the screen then draws its placeholder
            sfc->addSpriteFramesWithFile(plist, png);
        }
        const UnitView v = unitView(uid);
        // PROBE_CARD_AT is a scene-space point (the card hangs below it); the card API takes a LAYOUT point,
        // so it crosses through `fromScenePoint` -- the exact inverse of the placement flip.
        const layout::LayoutFrame cardFrame = layout::LayoutFrame::root(probeResH());
        if (auto* card = UnitDisplay::createCard(v, index, cardFrame, layout::fromScenePoint(Vec2(atX, atY), cardFrame),
                                                 scale, active))
            addChild(card);
        printf("PROBE: begin\nPROBE: mode        = card\n");
        fflush(stdout);
        scheduleUpdate();
        return true;
    }

    // ---- PROBE_MODE=gacha: GachaTopScene (700) shown directly, fixture-fed, bypassing the title walk.
    if (std::string(mode ? mode : "") == "gacha")
    {
        routeTo(RouteScreen::Gacha, false);
        printf("GACHA: GachaTopScene (700) shown directly (PROBE_MODE=gacha)\n");
        printf("PROBE: begin\nPROBE: mode        = gacha\n");
        fflush(stdout);
        scheduleUpdate();
        return true;
    }

    // ---- PROBE_MODE=gachadetail: the base GachaDetailScreen from fixture row 0 (§2d); no client scene id.
    if (std::string(mode ? mode : "") == "gachadetail")
    {
        routeTo(RouteScreen::GachaDetail, false);
        printf("GACHA_DETAIL: detail screen shown directly (PROBE_MODE=gachadetail)\n");
        printf("PROBE: begin\nPROBE: mode        = gachadetail\n");
        fflush(stdout);
        scheduleUpdate();
        return true;
    }

    // ---- PROBE_MODE=gachaconfirm: the base GachaConfirmScreen as a MODAL over the Detail backdrop (§2e;
    // gacha-polish: the client's pushScene(confirm, false) over GachaDetailScene). judgeExe reads the slot.
    if (std::string(mode ? mode : "") == "gachaconfirm")
    {
        gachaFlow();  // the session's banner row feeds the modal (fixture row 0)
        routeTo(RouteScreen::GachaDetail, false);
        auto* route = dynamic_cast<RouterScreen*>(_router->currentMutable());
        if (route != nullptr)
            route->openGachaConfirm(gachaFlow().row.gachaId);
        printf("GACHA_CONFIRM: confirm modal over the detail backdrop (PROBE_MODE=gachaconfirm)\n");
        printf("PROBE: begin\nPROBE: mode        = gachaconfirm\n");
        fflush(stdout);
        scheduleUpdate();
        return true;
    }

    // ---- PROBE_MODE=gachaeffect: GachaEffectScreen (703), §2f params; the flow arms route (§2h).
    if (std::string(mode ? mode : "") == "gachaeffect")
    {
        routeTo(RouteScreen::GachaEffect, false);
        printf("GACHA_EFFECT: effect screen shown directly (PROBE_MODE=gachaeffect)\n");
        printf("PROBE: begin\nPROBE: mode        = gachaeffect\n");
        fflush(stdout);
        scheduleUpdate();
        return true;
    }

    // ---- PROBE_MODE=gachaunitget: GachaUnitGetScreen (§2g), §2c reveal; the flow exits route (§2h).
    if (std::string(mode ? mode : "") == "gachaunitget")
    {
        routeTo(RouteScreen::GachaUnitGet, false);
        printf("GACHA_UNITGET: unitget screen shown directly (PROBE_MODE=gachaunitget)\n");
        printf("PROBE: begin\nPROBE: mode        = gachaunitget\n");
        fflush(stdout);
        scheduleUpdate();
        return true;
    }

    // ---- PROBE_MODE=gachaflow: the end-to-end flow (§2h, §2i.4) -- starts on the Gacha route (Top), session
    // loaded (banner row 0; env slot/seed/commit); the first tap opens Detail via the banner arm.
    if (std::string(mode ? mode : "") == "gachaflow")
    {
        gachaFlow();
        routeTo(RouteScreen::Gacha, false);
        printf("PROBE: begin\nPROBE: mode        = gachaflow\n");
        fflush(stdout);
        scheduleUpdate();
        return true;
    }

    // ---- PROBE_MODE=unittop: Manage Party (200) shown directly, bypassing the title walk.
    if (std::string(mode ? mode : "") == "unittop")
    {
        routeTo(RouteScreen::UnitTop, false);
        printf("UNITTOP: Manage Party (200) shown directly (PROBE_MODE=unittop)\n");
        printf("PROBE: begin\nPROBE: mode        = unittop\n");
        fflush(stdout);
        scheduleUpdate();
        return true;
    }

    // ---- PROBE_MODE=home: the shipped home screen (id 100). Waiving the account flow and the download
    // handshake (`Title(4) -> Initialize(2) -> Login(3) -> Home(100)`), this is where the play loop lands.
    if (std::string(mode ? mode : "") == "home")
    {
        _homeMode = true;
        if (buildHomeScreen())
        {
            printf("HOME: outer = %s + 9 anchored sections + layout_home_icons.csv at the root\n",
                   "layout_home_640x<bucket>.csv");
            printf("HOME: `HomeScene::setLayout` 0x1e49e34; anchors are the outer's `*_offset` rows\n");
            printf(
                "HOME: unresolved frames are the absent base `mypage_*` atlas + server banner art -- not "
                "substituted\n");
        }
        printf("PROBE: begin\nPROBE: mode        = home\n");
        fflush(stdout);
        scheduleUpdate();
        return true;
    }

    // ---- PROBE_MODE=title: the shipped title / start screen. Shown directly; `PROBE_MODE=boot` reaches
    // the same screen through the client's own chain, and the builder is shared so the two cannot drift.
    if (std::string(mode ? mode : "") == "title")
    {
        _titleMode = true;
        routeTo(RouteScreen::Title, false);
        printTitleWiring();
        printf("PROBE: begin\nPROBE: mode        = title\n");
        fflush(stdout);
        scheduleUpdate();
        return true;
    }

    // ---- PROBE_MODE=intro: the tester build's opening pages on their own, no marker written (the A/B view of the
    // copy; the live path shows them once, before the home, in `titleFadeToHome`).
    if (std::string(mode ? mode : "") == "intro")
    {
        addChild(ax::LayerColor::create(ax::Color32(10, 14, 24, 255), probeResW(), probeResH()));
        if (ax::Node* pages =
                intro::makePages([] { std::printf("INTRO: last page -- the live path would mark it seen\n"); }))
            addChild(pages, 10);
        printf("PROBE: begin\nPROBE: mode        = intro\n");
        fflush(stdout);
        scheduleUpdate();
        return true;
    }

    // ---- PROBE_MODE=splash: `StartupScene`'s logos, code-built (no CSV): `sq_logo.png`, `alim_logo.png`,
    // `middleware.png`, each advanced when no action is left running; then `PostStartupScene`'s login check.
    if (mode && (std::string(mode) == "splash" || std::string(mode) == "boot" || std::string(mode) == "play"))
    {
        _splashMode = true;
        _bootMode   = (std::string(mode) == "boot");
        s_playMode  = (std::string(mode) == "play");
        // 0 (the default) = wait for a CLICK on the title's `touch_start` (tag 105); a positive value is the
        // headless fallback, so `PROBE_PLAY_HOLD=N` gets the same chain without a mouse.
        kPlayHold = 0.0f;
        if (const char* h = std::getenv("PROBE_PLAY_HOLD"))
            kPlayHold = (float)std::atof(h);

        // The RESOURCE ROOT goes on the search path, not the leaf dir: these image fields are paths
        // (`image/ui/title/...`), the same trap the title screen hit.
        const std::string RR = res::dir("cpk_extract/common_lang/resources/Ver101_resources_common_pretutorial") + "/";
        FileUtils::getInstance()->addSearchPath(RR);

        // The client fills the window with a colour (`StartupScene::setBGER` -> `GraphicUtils::fillRect`, layer 2);
        // a black LayerColor is this probe's equivalent, and black is a deliberately named placeholder.
#if AX_PROBE_LINE == 3
        const Color32 bgc(0, 0, 0, 255);  // 3.x renamed the RGBA byte type
#else
        const Color4B bgc(0, 0, 0, 255);  // 2.x has no Color32
#endif
        if (auto* bg = LayerColor::create(bgc, 640.0f, 960.0f))
        {
            bg->setAnchorPoint(Vec2(0, 0));
            bg->setPosition(Vec2(0, 0));
            addChild(bg, 0);
            _splashBg = bg;  // the boot phase advance has to remove this; see startSplashLogo()
        }

        _splashAssets = {"image/ui/title/sq_logo.png", "image/ui/title/alim_logo.png", "image/ui/title/middleware.png"};
        printf("SPLASH: %d logos, recovered from StartupScene (code-built; no layout csv)\n",
               (int)_splashAssets.size());
        printf("SPLASH:   sq_logo.png      Delay(0.5) FadeIn(1.0) Delay(2.0) FadeOut(1.0)\n");
        printf("SPLASH:   alim_logo.png    FadeIn(1.0) Delay(2.0) FadeOut(1.0)\n");
        printf("SPLASH:   middleware.png   FadeIn(1.0) Delay(2.0) FadeOut(1.0)\n");
        printf("SPLASH:   advance gate = the client's: Node::getNumberOfRunningActions() == 0\n");
        printSession("SPLASH");
        if (const char* st = std::getenv("PROBE_SPLASH_TOUCH"))
        {
            std::stringstream ss(st);
            std::string item;
            while (std::getline(ss, item, ','))
                if (!item.empty())
                    _splashTouchFrames.push_back(std::atoi(item.c_str()));
            printf("SPLASH: PROBE_SPLASH_TOUCH %zu frame(s)\n", _splashTouchFrames.size());
        }
        // The splash is clickable: `StartupScene::touchEnded` 0x1e48a10; one splash per click (the user's
        // ruling). The listener returns false once the title is up, so the title's own controls still route.
        auto* splashPtr          = ax::PointerEventListener::create();
        splashPtr->onPointerDown = [this](ax::PointerEvent*) { return _splashSprite != nullptr; };
        splashPtr->onPointerUp   = [this](ax::PointerEvent*) {
            if (_splashSprite != nullptr)
                skipSplash();
        };
        _eventDispatcher->addEventListenerWithSceneGraphPriority(splashPtr, this);
        printf("PROBE: begin\nPROBE: mode        = %s\n", mode);
        fflush(stdout);
        startSplashLogo(0);
        scheduleUpdate();
        return true;
    }

    // ---- the subject: PROBE_FX_ID (the client's `F_EFFECT_MST` join) or PROBE_EFFECT (a path). `PROBE_FX_ID=0`
    // is the BASELINE -- no subject, the other half `frame_diff.py` compares; PROBE_EFFECT wins when both are set.
    const std::string modeStr = mode ? mode : "";
    const bool isolation      = modeStr == "effect";
    EffectRow fxRow;
    std::string path = effectPath();
    if (std::getenv("PROBE_EFFECT") == nullptr)
    {
        const char* fxIdEnv = std::getenv("PROBE_FX_ID");
        if (fxIdEnv && *fxIdEnv)
        {
            const long long fxId = std::atoll(fxIdEnv);
            if (fxId == 0)
            {
                path.clear();
                fxRow.why = "PROBE_FX_ID=0 -- the baseline: no subject at all";
            }
            else
            {
                path = resolveEffectAsset(fxId, &fxRow);
            }
        }
    }
    else if (std::getenv("PROBE_FX_ID") != nullptr)
        printf("PROBE_FX: both PROBE_EFFECT and PROBE_FX_ID are set -- PROBE_EFFECT (the direct path) wins\n");

    const auto dir   = path.empty() ? std::string() : dirOf(path);
    auto visibleSize = _director->getVisibleSize();

    // The flat backdrop: the isolation screen's CONSTANT, so a diff can only be the effect. Unset keeps the
    // scene's own clear (black), also constant, which is what every pre-existing recipe captured.
    if (const char* bgEnv = std::getenv("PROBE_FX_BG"))
    {
        int r = 0, g = 0, b = 0;
        if (std::sscanf(bgEnv, "%d,%d,%d", &r, &g, &b) == 3)
        {
            auto* plate = LayerColor::create(
                Color32(static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b), 255),
                visibleSize.width, visibleSize.height);
            plate->setPosition(Vec2(0.0f, 0.0f));
            addChild(plate, -1);
            printf("PROBE_FX_BG: flat backdrop rgb(%d,%d,%d) at z=-1\n", r, g, b);
        }
        else
            printf("PROBE_FX_BG: '%s' is not r,g,b -- ignored\n", bgEnv);
    }

    // Loop default differs by how the mode was named: the CLIENT plays a skill effect ONE-SHOT, so the named
    // isolation mode does too; the legacy fallthrough keeps looping, so no old recipe changes meaning.
    bool loop = !isolation;
    if (const char* v = std::getenv("PROBE_FX_LOOP"))
        loop = *v && std::string(v) != "0";

    // SCALE: `PROBE_EFFECT_SCALE` (percent, the existing knob) overrides; else the ROW's own percent,
    // which is what `GameUtils::playEffect` divides by 100 on the node; else 1.0.
    float scl = invokeScale();
    if (std::getenv("PROBE_EFFECT_SCALE") == nullptr && fxRow.found && fxRow.scalePct > 0)
        scl = static_cast<float>(fxRow.scalePct) / 100.0f;

    // PLACEMENT: explicit `PROBE_FX_POS=x,y` first, then the invocation record's anchor/offset math
    // (unchanged), else the visible centre.
    Vec2 pos(visibleSize.width * 0.5f, visibleSize.height * 0.5f);
    bool havePos = false;
    if (const char* p = std::getenv("PROBE_FX_POS"))
    {
        float x = 0.0f, y = 0.0f;
        if (std::sscanf(p, "%f,%f", &x, &y) == 2)
        {
            pos     = Vec2(x, y);
            havePos = true;
            printf("PROBE_FX_POS: emitter at (%.1f, %.1f)\n", pos.x, pos.y);
        }
        else
            printf("PROBE_FX_POS: '%s' is not x,y -- using the centre\n", p);
    }

    // The witness root: a scene with NO Axmol-drawn node captures NOTHING (every frame `ok=no (readPixels
    // returned no image)`, measured on 3.x), so the no-subject run carries the SAME witness as the subject run.
    const std::string fxRoot     = envStr("PROBE_FX_ROOT", apppaths::dataPath("FFBE_Corpus/converted/battle_effect/"));
    const std::string witnessDir = dir.empty() ? (fxRoot.back() == '/' ? fxRoot : fxRoot + "/") : dir;

    printf("PROBE: begin\n");
    if (modeStr.empty() || isolation)
        printf("PROBE: mode        = effect\n");
    else
        printf("PROBE: mode        = %s (UNKNOWN MODE -> the effect path)\n", modeStr.c_str());
    printf("PROBE: effect path = %s\n", path.empty() ? "<none: the no-subject baseline>" : path.c_str());
    if (!dir.empty())
        printf("PROBE: asset root  = %s\n", dir.c_str());
    printf("PROBE: capture dir = %s\n", captureDir().c_str());
    printf("PROBE_FX: loop=%d scale=%.3f visible=(%.0fx%.0f)\n", loop ? 1 : 0, scl, visibleSize.width,
           visibleSize.height);
    if (!fxRow.why.empty())
        printf("PROBE_FX: %s\n", fxRow.why.c_str());
    fflush(stdout);

    // The extension hands effect-relative refs to FileUtils, which searches *search paths*, so the effect's own
    // directory is added; the parent covers the corpus's sibling tree (`../effect_resource/...`) with no symlinks.
    auto fu = FileUtils::getInstance();
    fu->addSearchPath(witnessDir);
    fu->addSearchPath(witnessDir + "../");

    // Diagnostic: can Axmol's OWN pipeline read and draw one of the effect's textures?
    // If this sprite shows, the file+texture path works and the fault is inside Effekseer's loader/renderer.
    const std::string witnessPath = resolveWitness(witnessDir);
    auto probeData                = witnessPath.empty() ? Data() : fu->getDataFromFile(witnessPath);
    printf("PROBE_READ: witness '%s' size=%zu\n", witnessPath.empty() ? "<unresolved>" : witnessPath.c_str(),
           (size_t)probeData.getSize());
    auto probeSprite = witnessPath.empty() ? nullptr : Sprite::create(witnessPath);
    printf("PROBE_SPRITE: %s\n", probeSprite ? "OK" : "NULL");
    fflush(stdout);
    // The witness sprite is not (only) a diagnostic: without an Axmol-drawn node the read-back comes back empty
    // on EVERY frame (8/8 `ok=no`), so it is kept SMALL and corner-parked -- the printed bbox is the mask to exclude.
    if (probeSprite && !std::getenv("PROBE_NO_SPRITE"))
    {
        const float kSpriteScale = 0.25f;
        probeSprite->setPosition(Vec2(16, 16));
        probeSprite->setScale(kSpriteScale);
        addChild(probeSprite, 10);
        const auto sz  = probeSprite->getContentSize();
        const float hw = sz.width * kSpriteScale * 0.5f, hh = sz.height * kSpriteScale * 0.5f;
        printf("PROBE_SPRITE_BBOX: x=[0,%.0f] y_top=[%.0f,720] (exclude this when analysing)\n", 16 + hw,
               720 - (16 + hh));
        fflush(stdout);
    }

    // ---- the Bishamon half of the A/B: `PROBE_FX_IMPL=bishamon` plays the SOURCE `.bmb` with the client's own
    // runtime (`tools/bmbhost`) instead of the converted `.efkefc`, so the two runs compare frame for frame.
    if (const char* implEnv = std::getenv("PROBE_FX_IMPL"); implEnv && std::string(implEnv) == "bishamon")
    {
        // `PROBE_BMB` is the direct-file escape hatch (synthetic fixtures); otherwise the row's own `params` first
        // field names the `.bmb` under the pre-convert corpus root, so the row path needs no converted asset.
        std::string bmbPath = envStr("PROBE_BMB", "");
        if (bmbPath.empty() && fxRow.found && !fxRow.params.empty())
        {
            std::string file       = fxRow.params.substr(0, fxRow.params.find(':'));
            const auto dot         = file.rfind('.');
            const std::string stem = dot == std::string::npos ? file : file.substr(0, dot);
            std::string root = envStr("PROBE_BMB_ROOT", apppaths::dataPath("FFBE_Corpus/pre_convert/battle_effect/"));
            if (!root.empty() && root.back() != '/')
                root += '/';
            bmbPath = root + stem + ".bmb";
        }
        if (!bmbPath.empty())
        {
            _bmbEmitter = BmbEffectEmitter::create(bmbPath, static_cast<int>(visibleSize.width),
                                                   static_cast<int>(visibleSize.height));
            printf("PROBE_LOAD: result=%s (bishamon runtime, source .bmb)\n", _bmbEmitter ? "OK" : "FAIL");
            if (_bmbEmitter)
            {
                if (havePos)
                    _bmbEmitter->setEffectPosition(pos.x, pos.y);
                addChild(_bmbEmitter, 0);
                printf("PROBE_FX_IMPL: bishamon path=%s%s\n", bmbPath.c_str(),
                       std::getenv("PROBE_EFFECT_SCALE")
                           ? " (PROBE_EFFECT_SCALE ignored: the client's own field scale is applied)"
                           : "");
            }
            printf("PROBE: fixed delta = %.6f (deterministic)\n", kFixedDelta);
            fflush(stdout);
            scheduleUpdate();
            return true;
        }
        printf("PROBE_FX_IMPL: bishamon set but no .bmb resolved (set PROBE_BMB or PROBE_FX_ID)\n");
    }

    // ---- the no-subject baseline: `PROBE_FX_ID=0`, or an id that does not resolve. This runs AFTER the witness
    // on purpose: returned before it, the read-back is empty and the baseline would capture nothing.
    if (path.empty())
    {
        printf("PROBE_LOAD: result=NONE (no subject)\n");
        printf("PROBE: fixed delta = %.6f (deterministic)\n", kFixedDelta);
        fflush(stdout);
        scheduleUpdate();
        return true;
    }

    // Effekseer fails silently otherwise (its FileInterface returns nullptr with no message).
    Effekseer::SetLogger([](Effekseer::LogType type, const std::string& message) {
        printf("EFK_LOG[%d]: %s\n", static_cast<int>(type), message.c_str());
        fflush(stdout);
    });

    // ---- the A/B split view (D-12, dev only): the SAME subject on BOTH runtimes in one frame. The stem comes
    // from `PROBE_FX_AB_STEM`, else the subject file's own basename; `PROBE_FX_AB=0` keeps the old single view.
    if (isolation && !(std::getenv("PROBE_FX_AB") && std::string(std::getenv("PROBE_FX_AB")) == "0"))
    {
        std::string stem = envStr("PROBE_FX_AB_STEM", "");
        if (stem.empty() && !path.empty())
        {
            const auto slash = path.rfind('/');
            stem             = path.substr(slash == std::string::npos ? 0 : slash + 1);
            const auto dot   = stem.rfind('.');
            if (dot != std::string::npos)
                stem.resize(dot);
        }
        if (!stem.empty())
        {
            _fxAb = FxAbViewer::create(visibleSize.width, visibleSize.height, stem);
            if (_fxAb != nullptr)
            {
                addChild(_fxAb, 100);
                printf("FXAB: viewer up (PROBE_FX_AB=0 returns to the single-subject screen)\n");
                printf("PROBE: fixed delta = %.6f (deterministic)\n", kFixedDelta);
                fflush(stdout);
                scheduleUpdate();
                return true;
            }
            printf("FXAB: viewer did not start -- falling through to the single-subject screen\n");
        }
    }

    // ---- Gate 1: does this line's Effekseer runtime accept the file? 3.x returns null on an over-version file,
    // 2.x's 1.7 crashes inside the loader, so checking first turns a SIGSEGV into a diagnostic.
    const int fileVersion = probeEffectBinaryVersion(path);
    if (fileVersion > 0 && fileVersion > AX_PROBE_EFFECT_MAX_VERSION)
    {
        printf("PROBE_LOAD: result=REFUSED (effect body version %d > this line's ceiling %d)\n", fileVersion,
               AX_PROBE_EFFECT_MAX_VERSION);
        printf("PROBE_LOAD: Axmol %s (Effekseer %s) cannot load it. NOT calling Effect::create -- on the\n",
               AX_PROBE_LINE_STR, AX_PROBE_EFFEKSEER);
        printf("PROBE_LOAD: 2.x line that is a SIGSEGV rather than a null return. Rebuild the effect at\n");
        printf("PROBE_LOAD: <= %d, or run the other track (acceptance.md, Gate 1).\n", AX_PROBE_EFFECT_MAX_VERSION);
        fflush(stdout);
        scheduleUpdate();
        return true;
    }

    auto effect = efk::Effect::create(path, 1.0f);
    printf("PROBE_LOAD: result=%s (body version %d, ceiling %d)\n", effect ? "OK" : "FAIL", fileVersion,
           AX_PROBE_EFFECT_MAX_VERSION);
    fflush(stdout);

    if (effect)
    {
        // ---- Gate 2: spawn it, framed at the visible centre (Axmol's 2D origin is bottom-left) ----
        _manager = efk::EffectManager::create(visibleSize);
        // Distortion-material primitives (Texture_Material_Distortion_*) need this; the engine's own
        // EffekseerTest turns it on explicitly.
        _manager->setIsDistortionEnabled(true);

        _emitter = efk::EffectEmitter::create(_manager);
        _emitter->setEffect(effect);
        _emitter->setPlayOnEnter(true);
        _emitter->setIsLooping(loop);

        // Placement is DATA, through the invocation layer above -- the same shape the original reads
        // out of an MST row. Unset keeps the previous centre framing exactly, so old recipes are intact.
        const auto inv = parseInvoke();
        if (!havePos && inv.valid)
        {
            // The rect is the visible area, so its origin is (0,0) -- but pass it through rather
            // than assuming, because the client anchors against `Rect.origin` and the two differ.
            const float ox = 0.0f, oy = 0.0f;
            pos = Vec2(resolveAnchor(inv.anchorX, ox, visibleSize.width) + static_cast<float>(inv.offsetX) +
                           anchorJitter(inv.anchorX, invokeRng()),
                       resolveAnchor(inv.anchorY, oy, visibleSize.height) + static_cast<float>(inv.offsetY) +
                           anchorJitter(inv.anchorY, invokeRng()));
            if (inv.suppressed)
            {
                // field 1 == "none": the client parses it and plays no visual.
                _emitter->setEffect(nullptr);
            }
            printf("PROBE_INVOKE: frame=%d id=%d sub=%d unused=%d anchors=(%d,%d) offsets=(%d,%d)%s\n", inv.frameOffset,
                   inv.effectId, inv.effectIdSub, inv.unused, inv.anchorX, inv.anchorY, inv.offsetX, inv.offsetY,
                   inv.suppressed ? " SUPPRESSED" : "");
        }
        _emitter->setScale(scl);
        _emitter->setPosition(pos);
        addChild(_emitter, 0);

        printf("PROBE: emitter at (%.1f, %.1f), scale=%.3f, visibleSize=(%.1f, %.1f)\n", pos.x, pos.y, scl,
               visibleSize.width, visibleSize.height);
        printf("PROBE: fixed delta = %.6f (deterministic)\n", kFixedDelta);
        fflush(stdout);
    }

    scheduleUpdate();
    return true;
}

void MainScene::startSplashLogo(int index, bool immediate)
{
    _splashState     = index;
    _splashImmediate = immediate;
    if (index >= (int)_splashAssets.size())
    {
        // The client's way out of the splashes: `updateEvent()` constructs `PostStartupScene` directly -- not
        // through the factory, hence no registry row -- which asks `isLoggedIn()` and then `changeSceneTitle() -> 4`.
        printf(
            "BOOT: splash -> PostStartupScene (headless: processCheckLogin -> LoginServiceManager::"
            "isLoggedIn -> changeSceneTitle() -> 4)\n");
        printf(
            "BOOT: connect substituted by the session fixture. A synthetic server is LIVE now, not "
            "gated on us: FFBE_SERVER_CONTRACT.md §6 owns what it takes and APK_emulator_work/ does the work\n");
        if (_bootMode || s_playMode)
        {
            // The client CHANGES SCENE here (`changeSceneTitle() -> 4`) and the splash backdrop dies with it;
            // this host is ONE scene with phases, so a black `LayerColor` left in place painted bands under the title.
            if (_splashBg)
            {
                _splashBg->removeFromParent();
                _splashBg = nullptr;
                printf(
                    "BOOT: splash backdrop removed with the phase (the client's changeSceneTitle destroys "
                    "that scene)\n");
            }
            routeTo(RouteScreen::Title, false);
            printTitleWiring();
            printf("BOOT: now showing the title screen (id 4) -- the client's own destination\n");
            if (s_playMode)
                printf(kPlayHold > 0.0f
                           ? "PLAY: title reached; it will auto-advance to home after %.1fs "
                             "(PROBE_PLAY_HOLD). Scenes 2 and 3 are STOOD IN FOR and will say so.\n"
                           : "PLAY: title reached -- CLICK it (the `touch_area_start` row, tag 105) to go to "
                             "the main screen. Scenes 2 and 3 will be STOOD IN FOR and will say so. "
                             "Headless? PROBE_TOUCH=318,281 drives the same walk a click does, or "
                             "PROBE_PLAY_HOLD=N for a timer.\n",
                       kPlayHold);
        }
        fflush(stdout);
        return;
    }

    auto* sp = Sprite::create(_splashAssets[(size_t)index]);
    if (!sp)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("SPLASH: [%d] %s UNRESOLVED -- skipping", index, _splashAssets[(size_t)index].c_str()),
                   {{"logical", _splashAssets[(size_t)index]}, {"index", std::to_string(index)}, {"kind", "splash"}});
        fflush(stdout);
        startSplashLogo(index + 1);
        return;
    }
    // Centred on the window: `BaseScene::getScreenWidth()/2`, `getScreenHeight()/2`. START TRANSPARENT --
    // `Sprite::create` builds at opacity 255; a CLICK's next logo skips the FadeIn and starts visible.
    sp->setOpacity(immediate ? 255 : 0);
    // Centred on the DESIGN space, which IS the client's screen: 320,480 was the 960 design's centre, so at
    // the 1136 default every splash sat 88 px low -- the same bug class as a hand-picked size (D-5).
    const Vec2 splashCentre(probeResW() * 0.5f, probeResH() * 0.5f);
    sp->setPosition(splashCentre);
    addChild(sp, 3);  // GameLayer::addChild(layer 3, z 3, sprite)

    // The recovered per-logo sequence. Only the Square Enix logo carries the leading 0.5 s hold. The click's
    // next logo skips its FadeIn (the client's `setAlimLogo(true)` path); the normal path keeps it.
    ax::Action* seq = nullptr;
    if (index == 0)
        seq = Sequence::create(DelayTime::create(0.5f), FadeIn::create(1.0f), DelayTime::create(2.0f),
                               FadeOut::create(1.0f), nullptr);
    else if (immediate)
        seq = Sequence::create(DelayTime::create(2.0f), FadeOut::create(1.0f), nullptr);
    else
        seq = Sequence::create(FadeIn::create(1.0f), DelayTime::create(2.0f), FadeOut::create(1.0f), nullptr);
    sp->runAction(seq);

    _splashStartFrame = _frames;
    _splashSprite     = sp;
    printf("SPLASH: [%d/%d] %s centred at (%.0f,%.0f) in the %gx%g design (was the 960 centre 320,480)%s\n", index + 1,
           (int)_splashAssets.size(), _splashAssets[(size_t)index].c_str(), splashCentre.x, splashCentre.y, probeResW(),
           probeResH(), immediate ? " - click path, no FadeIn" : "");
    fflush(stdout);
}

// `StartupScene::touchEnded` 0x1e48a10 stops the logo's actions and changes the image; the user's ruling is
// ONE splash per click (the client's later-state branch reads as a title jump), next logo without its FadeIn.
void MainScene::skipSplash()
{
    if (_splashSprite == nullptr)
        return;
    auto* done    = _splashSprite;
    _splashSprite = nullptr;
    done->stopAllActions();
    done->removeFromParent();
    const int next = _splashState + 1;
    if (next < (int)_splashAssets.size())
    {
        printf("SPLASH: click -> [%d/%d] %s immediately (one splash per click)\n", next + 1, (int)_splashAssets.size(),
               _splashAssets[(size_t)next].c_str());
        startSplashLogo(next, true);
    }
    else
    {
        printf("SPLASH: click -> title (the last splash)\n");
        startSplashLogo((int)_splashAssets.size());
    }
    fflush(stdout);
}

// The battle UI's slide, corrected against the client's LAYER MAP: it moves eight `GameLayer` ids -- 0xf/0x10
// and the item triple 0x1a/0x1b/0x1c by `MoveBy(0.1 s, -screenWidth)` (0x1b42f30/0x1b4344c); the rest stays put.
void MainScene::battleSlideTier(float dir)
{
    if (_ui == nullptr)
        return;
    const float dx = dir * _battleW;
    // The party unit panels: the row set comes from the screen's own PANEL GROUP (`UiScene::panelRows`) rather
    // than a list copied here -- the first version omitted `unit_thum` and the gauges, and the portraits popped.
    const std::vector<std::string> partyPanel = _ui->panelRows();
    _ui->moveRows(partyPanel, dx, kTierSlide);
    if (_actionIcons)
    {
        _actionIcons->stopAllActions();
        _actionIcons->runAction(ax::MoveBy::create(kTierSlide, ax::Vec2(dx, 0.0f)));
    }
    printf(
        "BATTLE: party panel + action icons slide %s by %.0f px in 0.1 s (client layers 0xf/0x10; the enemy "
        "bar 0xe, footer 0x13 and navi 0x16 stay put)\n",
        dir < 0.0f ? "LEFT" : "RIGHT", _battleW);
    fflush(stdout);
}

// The one application point -- the flick navi's show/hide and the four commands. THE FLASH: the flicked
// panel is lit full, then `playPanelAnime` 0x1b400d8 = DelayTime(0.1) + FadeOut(0.1), and `pushScene` delays 0.1 s.
constexpr float kFlickPanelHold = 0.1f;  // playPanelAnime's DelayTime
constexpr float kFlickPanelFade = 0.1f;  // ... and its FadeOut
constexpr float kFlickPushDelay = 0.1f;  // pushScene's own DelayTime

void MainScene::battleFlashTile(int slot)
{
    const std::string row = "unit_panel" + std::to_string(slot);
    const std::optional<layout::LayoutRect> tile =
        (_uiLayer != nullptr && _ui != nullptr) ? _ui->resolveRowRect(row, {}) : std::nullopt;
    if (!tile)
    {
        printf("BATTLE_TOUCH: slot %d flash -- %s is not resolvable, no highlight\n", slot, row.c_str());
        return;
    }
    auto* flash = Sprite::createWithSpriteFrameName("battle_unit_active.png");
    if (flash == nullptr)
    {
        if (logx::once("battle_unit_active.png"))
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("BATTLE_TOUCH: battle_unit_active.png did not resolve -- no highlight"),
                       {{"logical", "battle_unit_active.png"}, {"kind", "sprite"}});
        return;
    }
    // The flash takes over the tile's BACKGROUND only: `battle_unit_active.png` is a fully OPAQUE 336x132 panel,
    // so it is a CHILD of the tile sprite -- over the tile's art, under every member, as the client arranges it.
    auto* tileNode = _ui->firstNode(row);
    if (tileNode == nullptr)
    {
        printf("BATTLE_TOUCH: slot %d flash -- %s has no node, no highlight\n", slot, row.c_str());
        return;
    }
    flash->setAnchorPoint(Vec2(0.0f, 0.0f));
    // centred on the tile, in the TILE's own space (the overhang is 8 px a side)
    flash->setPosition(
        Vec2(-(flash->getContentSize().width - tile->w) * 0.5f, -(flash->getContentSize().height - tile->h) * 0.5f));
    tileNode->addChild(flash, 0);
    flash->setOpacity(255);
    // `playPanelAnime`'s own timeline: full opacity for 0.1 s, then out over 0.1 s. The client keeps a cached
    // sprite at opacity 0; this host makes one per flick and removes it when the fade ends.
    flash->runAction(Sequence::create(DelayTime::create(kFlickPanelHold), FadeOut::create(kFlickPanelFade),
                                      RemoveSelf::create(), nullptr));
    printf("BATTLE_TOUCH: slot %d panel lit for %.1f s then faded over %.1f s (playPanelAnime 0x1b400d8)\n", slot,
           kFlickPanelHold, kFlickPanelFade);
}

void MainScene::battleTouchApply(const BattleTouchResult& r)
{
    if (r.kind == BattleTouchResult::Kind::ShowNavi)
    {
        const std::string row = "unit_panel" + std::to_string(r.slot);
        const std::optional<layout::LayoutRect> tile =
            (_flickNavi && _ui) ? _ui->resolveRowRect(row, {}) : std::nullopt;
        if (tile)
            // BattleFlickNavi is a battle widget: y-up rect, converted at the boundary.
            _flickNavi->show(layout::toSceneRect(*tile, _ui->frame()), r.slot);
        else
            printf("FLICKNAVI: hold fired for slot %d but %s is not resolvable -- nothing shown\n", r.slot,
                   row.c_str());
    }
    else if (r.kind == BattleTouchResult::Kind::AbilityMenu)
    {
        // the RIGHT flick opens the ABILITY menu (`BattleAbilityMenuScene`, pushed by
        // `BattleScene::pushAbilityMenuScene` 0x1e44540 and slid the other way); the unit is the flicked TILE's slot.
        const int slot = r.slot;
        _abilitySlot   = slot;  // a row pick targets this slot (the menu's own callback carries only the kind)
        const int unit = (slot >= 1 && static_cast<std::size_t>(slot) <= _partyUnitIds.size())
                             ? _partyUnitIds[static_cast<std::size_t>(slot - 1)]
                             : 0;
        if (_abilityMenu && !_abilityMenu->isOpen())
        {
            // The row's affordability gate needs the ACTING unit's own state (`isUseMagic` order 5 compares MP
            // against the skill's cost; `isUseLimitBurst` order 3 wants `!isFullLbp()`). The slot is 1-based.
            const auto& st =
                (_battleState != nullptr && slot >= 1 && static_cast<std::size_t>(slot) <= _battleState->party().size())
                    ? _battleState->party()[static_cast<std::size_t>(slot - 1)]
                    : BattleUnitState{};
            _abilityMenu->setUnit(slot, unit, static_cast<int>(st.mp), static_cast<int>(st.lbp),
                                  static_cast<int>(st.lbpMax));
            // The client's own beat: light the panel, let `pushScene`'s 0.1 s delay pass, then slide -- both
            // the menu and the tier move at that moment, which is when `slideInAbilityMenuLayer` (and cue 3) run.
            battleFlashTile(r.slot);
            runAction(Sequence::create(DelayTime::create(kFlickPushDelay), CallFunc::create([this]() {
                if (_abilityMenu)
                    _abilityMenu->open(nullptr);
                battleSlideTier(1.0f);
            }),
                                       nullptr));
        }
        printf("BATTLE_TOUCH: slot %d -> ability menu (flick right), unit %d\n", r.slot, unit);
    }
    else if (r.kind == BattleTouchResult::Kind::ItemMenu)
    {
        // the LEFT flick opens the ITEM menu -- `pushItemMenuScene` 0x1e44498 pushes `BattleItemMenuScene` and
        // `slideInItemMenuLayer` 0x1b43948 slides; we slide the tier by the same -screenWidth.
        if (_itemMenu && !_itemMenu->isOpen())
        {
            battleFlashTile(r.slot);
            runAction(Sequence::create(DelayTime::create(kFlickPushDelay), CallFunc::create([this]() {
                if (_itemMenu)
                    _itemMenu->open(nullptr);
                battleSlideTier(-1.0f);
            }),
                                       nullptr));
        }
        printf("BATTLE_TOUCH: slot %d -> item menu (flick left)\n", r.slot);
    }
    else if (r.kind == BattleTouchResult::Kind::ReserveAttack)
    {
        // the up flick CUES attack -- `reserveAttackAction` 0x1c33d78 is `setReserveCmdID(0)` +
        // `changeIdleAnimeEbb(1, 0)`, exactly the guard's shape (0x1c33e38, command 1); the idle swap is not modelled.
        if (_actionIcons)
            _actionIcons->setCommand(r.slot, 0);
        // a cued attack REPLACES the reserve command, so any earlier ability pick is stale -- clear
        // it so `onActionStart` cannot invoke a skill the player no longer has selected.
        if (r.slot >= 1 && static_cast<std::size_t>(r.slot) < _pickedSkillId.size())
        {
            _pickedSkillId[static_cast<std::size_t>(r.slot)] = 0;
            _pickedCmd[static_cast<std::size_t>(r.slot)]     = 0;
        }
        // CUE ONLY -- no unit animation: `reserveAttackAction` plays no clip, and the ACTION animation belongs
        // to execution -- it plays on the tile's ISSUE (a tap), the staged stand-in for the turn engine (S-8).
        printf("BATTLE_TOUCH: slot %d -> reserve attack (flick up): cue + icon; the issue is the tile tap\n", r.slot);
    }
    else if (r.kind == BattleTouchResult::Kind::Issue)
    {
        // Host staging (the user's call): the TILE TAP issues the command cued on the slot. The reserve's home
        // is the PICK's own record (`_pickedCmd`) when a skill was picked, else the icon -- the commit waits for it.
        int cmd = 0;
        if (r.slot >= 1 && static_cast<std::size_t>(r.slot) < _pickedCmd.size() &&
            _pickedCmd[static_cast<std::size_t>(r.slot)] != 0)
            cmd = _pickedCmd[static_cast<std::size_t>(r.slot)];
        else
            cmd = _actionIcons ? _actionIcons->command(r.slot) : 0;
        // The turn AUTHORISES the action: the tap is input inside the acting side's window, not a free trigger.
        // The machine checks `isCmdInputEnable` 0x1bd29bc (acting side, alive, not finished) and names the refusal.
        if (_battleState == nullptr || BattleTurn::requestIssue(*_battleState, r.slot, cmd))
        {
            printf("BATTLE_TOUCH: slot %d tile TAP -> issue reserved command %d (the turn's input window)\n", r.slot,
                   cmd);
            playBattleDecideSe(cmd);  // the client's own touch SE (touchEndedChild: decide, or limitopen at cmd 6)
            refreshPartyTiles();      // the reserved command dims the tile (the client's own overlay, same frame)
            if (_battleActors)
                _battleActors->issue(r.slot, cmd);
        }
    }
    else if (r.kind == BattleTouchResult::Kind::ReserveGuard)
    {
        // the down flick CUES guard -- `PlayerUnit::reserveGuardAction` (0x1c33e38) stores the unit's
        // reserve command (`setReserveCmdID(1)`), and the per-unit icon follows (cmd id 1 = guard).
        if (_actionIcons)
            _actionIcons->setCommand(r.slot, 1);
        // the same staleness rule as the attack cue -- guard replaces the reserve command.
        if (r.slot >= 1 && static_cast<std::size_t>(r.slot) < _pickedSkillId.size())
        {
            _pickedSkillId[static_cast<std::size_t>(r.slot)] = 0;
            _pickedCmd[static_cast<std::size_t>(r.slot)]     = 0;
        }
        // NO unit animation: `reserveGuardAction` 0x1c33e38 calls `changeIdleAnimeEbb(1, 0)`, which for a live unit
        // runs only its bitset gate and `checkDying`. The guard POSE needs a caller that does not exist.
        printf(
            "BATTLE_TOUCH: slot %d -> reserve guard (flick down), cue + icon (no unit animation -- the "
            "client plays none for guard)\n",
            r.slot);
    }
    if (r.hideNavi)
    {
        if (_flickNavi)
            _flickNavi->hide();
        printf("BATTLE_TOUCH: flick navi OFF\n");
    }
    if (r.kind != BattleTouchResult::Kind::None || r.hideNavi)
        fflush(stdout);
}

// `UserConfigInfo::isBattleRepeatOff()` 0x1d5c0a0 -- the user option `getLastCmdId` consults. Not modelled as a
// setting; a probe stands in and the log says so wherever it changes the answer.
static bool battleRepeatOff()
{
    static const bool off = [] {
        const char* e = std::getenv("PROBE_BATTLE_REPEAT_OFF");
        return e && *e && std::atoi(e) != 0;
    }();
    return off;
}

// `isEnableBattleAutoRepeat()` 0x1d5c090 -- `UserConfigInfo+0x114 != 0`, a SAVED OPTION: it selects which of
// REPEAT's two handlers runs, not a grey-out. STUB: a probe stands in until the battle meta-state lands.
static bool battleRepeatSetting()
{
    static const bool on = [] {
        const char* e = std::getenv("PROBE_AUTO_REPEAT_ENABLE");
        return (e && *e) && std::atoi(e) != 0;
    }();
    return on;
}

bool MainScene::reloadReserveCmd(bool repeat, int slot)
{
    if (_battleState == nullptr)
        return false;
    BattleUnitState* u = _battleState->playerSlot(slot);
    if (u == nullptr)
    {
        printf("RELOAD: slot %d has no player unit\n", slot);
        return false;
    }
    // The client's entrance gates, one per line (`reloadReserveCmd` 0x1b04178): not acting (`isStartAction`
    // 0x1bbf86c), alive, not ending its action (`isEndAction` 0x1bc5b60), not in state 0xb. Our `acted` mirrors it.
    if (!u->alive())
    {
        printf("RELOAD: %s P%d refused -- the unit is down\n", repeat ? "repeat" : "reload", slot);
        return false;
    }
    if (u->acted)
    {
        printf("RELOAD: %s P%d refused -- the unit already issued this turn's command and is acting\n",
               repeat ? "repeat" : "reload", slot);
        return false;
    }
    // The two sources, exactly as the client splits them.
    const bool useOriginal = !repeat || battleRepeatOff();
    const int cmd          = useOriginal ? u->originalCmd : u->lastCmd;
    const char* source     = useOriginal ? "original (+0x6bc, getOriginalLastCmdId)" : "last (+0x128c, getLastCmdId)";
    // The restore is SILENT: neither `reloadReserveCmd` 0x1b04178 nor `repeatReserveCmd` 0x1b04068 calls
    // `changeReserveCmdIcon` 0x1b02e48; repeat ends in `touch`'s tail `updateReserveIcon` 0x1b00048 -- frame only.
    if (_actionIcons)
        _actionIcons->setCommandSilent(slot, cmd);
    u->reserveCmd = cmd;
    printf("RELOAD: %s P%d <- cmd %d from the %s%s\n", repeat ? "repeat" : "reload", slot, cmd, source,
           battleRepeatOff() ? " [PROBE_BATTLE_REPEAT_OFF=1: getLastCmdId reads the original]" : "");
    if (!repeat)
        return true;  // RELOAD queues and stops here: issuing is the player's (or repeat/auto's) job
    // REPEAT re-applies the reserve AND executes it (`repeatReserveCmd` 0x1b04068 = reload + the issue path).
    // The tile refresh is the caller's -- one pass for the whole party, since every slot is issued in one frame.
    if (!BattleTurn::requestIssue(*_battleState, slot, cmd))
        return false;
    if (_battleActors)
        _battleActors->issue(slot, cmd);  // repeat's wait is `+0x1284` (unmodelled): the manual path, +10
    return true;
}

void MainScene::repeatIssueStep()
{
    if (_battleState == nullptr || !_battleState->autoRepeatBattle() || _battleState->battleOver())
        return;
    if (!BattleTurn::inputOpen(*_battleState))
        return;
    // The same per-unit loop as AUTO: `checkCmdInput` 0x1c327f4 is ONE function with an auto arm and a repeat
    // arm (0x1c32954), called per unit per frame; a unit that is mid-action refuses itself (`isStartAction`).
    int issued = 0;
    for (const BattleUnitState& u : _battleState->party())
    {
        if (!u.alive() || u.acted)
            continue;
        if (reloadReserveCmd(/*repeat=*/true, u.slot))
            ++issued;
    }
    if (issued > 0)
    {
        refreshPartyTiles();
        printf(
            "REPEAT: %d unit(s) re-issued in ONE frame -- the same per-unit loop as AUTO (`checkCmdInput`'s "
            "repeat arm 0x1c32954); the stagger is each unit's own pre-move wait\n",
            issued);
        fflush(stdout);
    }
}

void MainScene::autoIssueStep()
{
    if (_battleState == nullptr || !_battleState->autoBattle() || _battleState->battleOver())
        return;
    // The client's conditions, in its own order (`checkCmdInput` 0x1c327f4): the acting side is the player and
    // the input is open, the unit is eligible (`isCmdInputEnable`), and its action is not reserved yet.
    if (!BattleTurn::inputOpen(*_battleState))
        return;
    // NOT a party-level "next unit": `BattleUnit::update`'s idle case TAIL-CALLS `checkCmdInput` for every
    // unit (`br x1`, 0x1bbf628 -- an `ldr; blr` scan misses it); the ordering is the per-unit `getActionWait`.
    int issued = 0;
    for (const BattleUnitState& u : _battleState->party())
    {
        if (!u.alive() || u.acted)
            continue;
        const int slot = u.slot;
        // ATTACK -- the auto arm's first branch, taken at turn start even when a reserve is set: the condition is
        // `getReserveCmdID() == -1 || +0x1279 != 0`, and `reserveDefaultAction` 0x1c33d18 sets `+0x1279 = 1`.
        const int cmd = 0;
        if (!BattleTurn::requestIssue(*_battleState, slot, cmd))
            continue;
        // The icon is SILENT: the auto arm calls `touch(0)`, whose tail is `updateReserveIcon` 0x1b00048 (frame only).
        // `changeReserveCmdIcon`'s pop + halo + cue 86 is the SWIPE's; calling `setCommand` replayed it under AUTO.
        if (_actionIcons)
            _actionIcons->setCommandSilent(slot, cmd);
        if (_battleActors)
            _battleActors->issue(slot, cmd, /*autoBattle=*/true);
        printf("AUTO: P%d issued cmd=%d (auto-battle's default action; `PlayerUnit::checkCmdInput` 0x1c327f4)\n", slot,
               cmd);
        ++issued;
    }
    if (issued > 0)
    {
        refreshPartyTiles();  // the tile dims on the issue, exactly as a tap does (one pass for the batch)
        printf(
            "AUTO: %d unit(s) issued in ONE frame (the client's per-unit loop); the cascade is each unit's own "
            "pre-move wait (state 3 `getActionWait` = actionOrder*10 + getRandom(-2,2), then state 5's `+0xe4c` "
            "= 10)\n",
            issued);
        fflush(stdout);
    }
}

int MainScene::battlePhase() const
{
    // `WaveBattleScene`'s phase byte `scene+0x5e4`: `loopBattle` is 8, the boss-dead machine writes 46..50.
    if (_battleActors != nullptr && _battleActors->bossDeadActive())
        return _battleActors->bossDeadState() != 0 ? _battleActors->bossDeadState() : 46;
    return 8;
}

bool MainScene::tileShouldDim(const BattleUnitState& u) const
{
    // `updateUnitPanel(PlayerUnit*, bool)` 0x1affa9c ORs six terms; `isBattleEnd` is the one whose absence left
    // every tile lit after the enemy died. The host evaluates these four and names the rest.
    if (_battleState == nullptr)
        return u.acted;
    const BattleState& st = *_battleState;
    // NOT `reserveCmd != -1`: the client's field is -1 when unset, OURS defaults to 0 (0 = attack), so that
    // test is always true here and dimmed the whole party on frame one (caught by the TILEDIM line).
    return u.acted || st.battleOver() || st.nowTurn() != 1;
}

void MainScene::applyTileDim()
{
    if (_ui == nullptr || _battleState == nullptr)
        return;
    const std::vector<BattleUnitState>& party = _battleState->party();
    static unsigned lastMask                  = ~0u;
    unsigned mask                             = 0;
    for (std::size_t i = 0; i < party.size(); ++i)
        if (party[i].hpMax > 0 && tileShouldDim(party[i]))
            mask |= 1u << i;
    if (mask != lastMask)
    {
        lastMask = mask;
        printf("TILEDIM: mask=0x%x -- battleOver=%d phase=%d turn=%d\n", mask, _battleState->battleOver() ? 1 : 0,
               battlePhase(), _battleState->nowTurn());
        fflush(stdout);
    }
    for (std::size_t i = 0; i < party.size(); ++i)
    {
        if (party[i].hpMax <= 0)
            continue;
        _ui->setPanelActed("unit_panel" + std::to_string(i + 1), tileShouldDim(party[i]));
    }
}

void MainScene::scanDeaths()
{
    if (_battleState == nullptr)
        return;

    // `+0xfa0`: `BattleUnit::update` 0x1bb1384 increments it while bad state 8 is held (`setBadState` zeroes it),
    // and `isEndBattle` 0x1bd44a8 ends a dead CHARACTER at `> 0x78` -- the enemy arm reads state 0xe instead.
    for (BattleUnitState& u : _battleState->partyRef())
        if (!u.alive())
            ++u.badStateFrames;

    std::vector<BattleUnitState>& enemies = _battleState->enemiesRef();
    for (BattleUnitState& e : enemies)
    {
        if (e.alive())
            continue;
        ++e.badStateFrames;
        // State 0xd -- `initDead` 0x1bbca20. `exitErase` 0x1bc5088 is called from the DEATH FADE's completion
        // CallFunc (the client's `$_0`/`$_1` lambdas), so this is after the animation, and a frame before 0xe.
        if (e.state != 0xd && e.state != 0xe && _battleActors != nullptr && _battleActors->eraseFinished(e.slot))
        {
            e.state           = 0xd;
            e.deadStateFrames = 0;  // `+0xf34 = 0` at the top of `initDead`
            noteEnemyLoot(e);
            continue;  // `loopDead` runs from the NEXT update, as the client's loop does
        }
        // `loopDead` 0x1bb2e8c: count `+0xf34`; negative -> `changeState(0xe)`, the erased state the enemy arm reads.
        if (e.state == 0xd && --e.deadStateFrames < 0)
        {
            e.state = 0xe;
            printf(
                "BATTLESTATE: enemy %d '%s' -- `loopDead` `+0xf34` expired at frame %d -> state 0xe (erased; "
                "`BattleUnit::isEndBattle` now true)\n",
                e.slot, e.name.c_str(), _frames);
            fflush(stdout);
        }
    }
}

void MainScene::noteEnemyLoot(const BattleUnitState& enemy)
{
    // The client never rolls (`getMissionDropItemInfo` 0x19f7c28 discards the rate at 0x19f7ce4), so the host plays
    // the server here -- settled at state 0xd, before anything renders (DEPARTURES U-10). `unitId` = MonsterPartId.
    const battleloot::Candidates cand           = battleloot::candidatesForPart(enemy.unitId, "drop_fixture.tsv");
    const std::vector<battleloot::Drop> settled = battleloot::roll(cand);
    printf("LOOT (frame %d): part %d '%s' -- %zu drop(s): %s (settled here; the render path never sees a rate)\n",
           _frames, enemy.unitId, enemy.name.c_str(), settled.size(), battleloot::describe(settled).c_str());
    fflush(stdout);
    // `initDead`'s own order (0x1bbcb2c..0x1bbcbb0): unit drops, then the box, then `addItemDropResult`. The box
    // is a BATTLE ITEM: `isEnable` is what `BattleItemList::getCount` sums, so it must enter the list here.
    for (const battleloot::Drop& d : settled)
        _dropResults.push_back(d);
    printf("DROPRESULT: %zu item drop(s) recorded (`addItemDropResult`); the result screen reads this list\n",
           _dropResults.size());
    fflush(stdout);
    // `initDead` guards both item calls (`0 < count`): an enemy with nothing to drop gets NO box, so no
    // `BattleItemList` entry and no delay on the end.
    if (settled.empty())
    {
        printf(
            "CHEST: no drop for this unit -- `setTreasureBox` is not called (`0 < count` guard), no item enters "
            "`BattleItemList`\n");
        fflush(stdout);
        return;
    }
    // `setTreasureBox` 0x1b34728 places it at the unit's `getEffectDispRect(false)`, the host's `effectRectForSlot`.
    BattleChest* box = BattleChest::create(_battleFieldNode);  // layer 2: above actors, below the UI
    if (box == nullptr)
    {
        printf("CHEST: the box could not be built -- `BattleItemList::getCount()` gets no entry from it\n");
        fflush(stdout);
        return;
    }
    const ax::Rect r = _battleActors != nullptr ? _battleActors->effectRectForSlot(enemy.slot) : ax::Rect();
    // `initItem` 0x1b32628..0x1b32718: Y = min(rect bottom - 16, fieldBottom - 128); the rect is the unit box,
    // so this is 16 px above the feet. Field 640x526 inside the battle canvas, not the window (176 px too high).
    const float fieldBottom = _battleCanvasH - 526.0f;  // 960-526; the canvas node's own size is 0
    const float bx          = std::max(r.getMidX(), 72.0f);
    const float by          = std::max(r.origin.y + 16.0f, fieldBottom + 128.0f);  // min() in y-down == max() in y-up
    box->registerItem(ax::Vec2(bx, by), settled);
    _battleItems.push_back(box);
}

void MainScene::logBattleKind()
{
    // The end-of-battle registration: `missionType` picks the SCENE, `afterEffectType` gates the win anime.
    const BattlePhaseRow& pr = _battleInputs->battle.phase;
    const int afterEffect    = pr.afterEffect;
    const int phaseType      = pr.type;
    const char* kind         = _battleInputs->missionType == 1 ? "wave" : "other";
    const bool plays         = !(_battleInputs->missionType == 1 && afterEffect == 3);
    if (pr.phase == 0 || phaseType == 0)
        printf("BATTLE: kind=%s(missionType %d) phase row NOT resolved at build -> winAnime=UNKNOWN\n", kind,
               _battleInputs->missionType);
    else
        printf("BATTLE: kind=%s(missionType %d) phase=%d phaseType=%d(%s) afterEffect=%d -> winAnime=%s, hold=%d\n",
               kind, _battleInputs->missionType, pr.phase, phaseType, phaseType == 2 ? "battle" : "scene", afterEffect,
               plays ? "on" : "off", _battleInputs->missionType == 1 ? 120 : 60);
    fflush(stdout);
}

void MainScene::applyFooterEnable()
{
    if (_ui == nullptr || _battleState == nullptr)
        return;
    const BattleState& st = *_battleState;

    // The footer's terms (`updateFooterBtn` 0x1aff014): auto = isAutoBtnActive() && !repeatMode; reload = bigAND &&
    // !repeatMode; repeat = isRepeatBtnActive() && (autoOn ? bigAND : setting || mode || bigAND); bigAND = 0x1aed58c.
    const bool window   = BattleTurn::commandWindow(st);
    const bool repeatOn = st.autoRepeatBattle();
    const bool autoOn   = st.autoBattle();

    // The SCENE PHASE (`scene+0x5e4`) is the term that was missing: `loopBattle` is 8, the boss-dead machine
    // writes 46..50, and the wave-clear states are 63..65. REPEAT needs 63..65, RELOAD needs exactly 8.
    const int phase = battlePhase();
    // UNSIGNED, as the client computes it (`sub w8,w8,#0x3f; cmp w8,#3; b.hs/b.hi`): with signed math phase 8
    // gives -55, which makes "inside 63..65" TRUE and sends REPEAT down the setting arm -- grey forever.
    const unsigned phd       = static_cast<unsigned>(phase) - 0x3fu;
    const bool phaseCmd      = phd < 3;                           // 63..65
    const bool menuActive    = phd >= 3 && (phase & ~1) != 0x42;  // isMenuBtnActive 0x2051ef4
    const bool autoBtnActive = phaseCmd || menuActive;            // isAutoBtnActive 0x2051f48
    // 0x2051fa8: phase 63..65 -> the repeat setting; ELSE the `isMenuBtnActive` tail call at 0x2052008, which
    // is what lights REPEAT in an ordinary battle. Reading only the 63..65 arm left it grey forever.
    const bool repeatBtnActive   = phaseCmd ? (battleRepeatSetting() || st.autoRepeatBattle()) : menuActive;
    const bool repeatResetActive = phase == 8;  // 0x1e45914
    const bool autoEnabled       = autoBtnActive && !repeatOn;
    const bool repeatEnabled     = repeatBtnActive && (autoOn ? window : (battleRepeatSetting() || repeatOn || window));
    const bool reloadEnabled     = repeatResetActive && window && !repeatOn;

    _footerAutoEnabled   = autoEnabled;
    _footerRepeatEnabled = repeatEnabled;
    _footerReloadEnabled = reloadEnabled;

    // Only touch the display on a CHANGE -- the client calls `updateFooterBtn` every frame, and this host's
    // tint helper logs every write.
    static int last = -1;
    const int now   = (autoEnabled ? 1 : 0) | (repeatEnabled ? 2 : 0) | (reloadEnabled ? 4 : 0);
    if (now == last)
        return;
    last = now;

    // `SpriteButton::setIsEnable(false)` -> `GameSprite::setMask()` = `setColor(100,100,100)`; true ->
    // `clearMask()` = white. The art carries the label, so the label greys with it, as the client's does.
    const auto tint = [this](const char* row, bool enabled) {
        const int v = enabled ? 255 : 100;
        _ui->setRowTint(row, v, v, v);
    };
    tint("auto_btn", autoEnabled);
    tint("memory_btn", repeatEnabled);
    tint("reset_btn", reloadEnabled);
    printf(
        "FOOTER: updateFooterBtn 0x1aff014 -> auto %s, repeat %s, reload %s (auto on=%d, repeat on=%d, command "
        "window=%s, setting=%d, phase=%d, battleOver=%d). Unmodelled: +0x610, +0x908, script 0x23/0x27\n",
        autoEnabled ? "enabled" : "GREY", repeatEnabled ? "enabled" : "GREY", reloadEnabled ? "enabled" : "GREY",
        autoOn ? 1 : 0, repeatOn ? 1 : 0, window ? "open" : "closed", battleRepeatSetting() ? 1 : 0, phase,
        st.battleOver() ? 1 : 0);
}

void MainScene::refreshPartyTiles()
{
    if (_ui == nullptr || _battleState == nullptr)
        return;
    const std::vector<BattleUnitState>& party = _battleState->party();
    for (std::size_t i = 0; i < party.size(); ++i)
    {
        const BattleUnitState& st = party[i];
        const std::string panel   = "unit_panel" + std::to_string(i + 1);
        if (st.hpMax <= 0)
            continue;
        _ui->setPanelText(panel, "unit_hp_now", std::to_string(st.hp));
        _ui->setPanelBar(panel, "unit_hp_gage", static_cast<float>(static_cast<double>(st.hp) / st.hpMax));
        if (st.mpMax > 0)
            _ui->setPanelBar(panel, "unit_mp_gage", static_cast<float>(static_cast<double>(st.mp) / st.mpMax));
        // The limit-burst gauge -- the tile row the layout already carries (`unit_limit_gage`, 104x32,
        // `battle_unit_limit_gauge.png`), filled from `getLbp()`; a unit with no cost row keeps it EMPTY.
        if (st.lbpMax > 0)
            _ui->setPanelBar(panel, "unit_limit_gage",
                             std::min(1.0f, static_cast<float>(static_cast<double>(st.lbp) / st.lbpMax)));
        // The dimmed tile, from the state: `updateUnitPanel(PlayerUnit*, bool)` 0x1affa9c reads the unit's state
        // every frame and toggles `battle_unit_off.png`; the host's `acted` flag is the term it can evaluate.
        _ui->setPanelActed(panel, tileShouldDim(st));
    }
    printf("BATTLEHP: party tiles refreshed from the state -- %zu member(s)\n", party.size());
}

// `setSkillNameDisp` 0x1e44e64 -> `setSystemMsg(name, 0, 60, enemy)`; `updateSystemMsgDisp` 0x1e3e8a0 draws the
// `skill_name` row with the side's plate for its 60-frame life.
void MainScene::showSkillBanner(const std::string& text, bool enemy)
{
    if (_skillBanner == nullptr || text.empty())
        return;
    if (_skillBannerArt != nullptr)
        if (auto sf = ax::SpriteFrameCache::getInstance()->getSpriteFrameByName(enemy ? "battle_skill_enemy.png"
                                                                                      : "battle_skill_ally.png"))
            _skillBannerArt->setSpriteFrame(sf);
    if (_skillBannerLabel != nullptr)
        _skillBannerLabel->setString(text);
    _skillBanner->setVisible(true);
    _skillBannerFrames = 60;  // the call's third argument
    printf("BATTLEMSG: '%s' on the %s plate, 60 frames (setSkillNameDisp 0x1e44e64 -> setSystemMsg)\n", text.c_str(),
           enemy ? "enemy" : "ally");
}

void MainScene::update(float delta)
{
    if (_modeFlowStage == 0 && _frames >= _modeFlowAt)
    {
        _modeFlowStage = 1;
        g_battleCaller = "vortex";
        requestSceneMode("battle");
    }
    else if (_modeFlowStage == 1 && _router != nullptr && !_router->isTransitioning() &&
             dynamic_cast<BattleScreen*>(_router->currentMutable()) != nullptr)
    {
        printf("BATTLEROUTE: BattleScreen routed; opening the result sequence\n");
        fflush(stdout);
        _resultProbeAuto = true;
        beginResultSequence();
        _modeFlowStage = 3;
    }
    else if (_modeFlowStage == 3 && _router != nullptr && !_router->isTransitioning() &&
             _router->current() != nullptr && !_resultFlow && std::string(_router->current()->debugName()) == "vortex")
    {
        _modeFlowStage = 4;
        printf("BATTLEROUTE: complete -- Vortex -> BattleScreen -> result -> Vortex\n");
        fflush(stdout);
    }
    if (_pendingVortexExit)
    {
        _pendingVortexExit = false;
        if (_router)
            _router->update(kFixedDelta);
        returnToMissionSelect();
        return;
    }
    if (_pendingResultAdvance && _resultFlow != nullptr && _router != nullptr && !_router->isTransitioning() &&
        !_transitioning)
    {
        _pendingResultAdvance              = false;
        std::unique_ptr<result::Page> next = _resultFlow->advanceOwned();
        if (!next)
        {
            // The client's `exitResult` returns to the screen the battle was entered from -- here the mission
            // selector, via the mode carrier; the page stays until that replaces the scene.
            _pendingVortexExit = true;
        }
        else
        {
            next->setNextAction([this] { _pendingResultAdvance = true; });
            // scrimFade transition set at beginResultSequence; a refused route is reported, never left pending.
            if (!_router->changeScreenOwned(std::move(next), true))
                std::printf("HANDOVER: router refused the result advance (busy transition)\n");
            else
                _pendingResultLog = true;
        }
    }
    // The client recomputes the footer enables and the unit panels EVERY frame (`updateFooterBtn` 0x1aff014,
    // `updateUnitPanel` 0x1affa9c). Without this the state only moved when a button was pressed.
    applyFooterEnable();
    applyTileDim();
    // The drops, once per enemy: the client's side effects hang off `initDead` 0x1bbca20, which `changeState`
    // 0x1b8f0c8 enters ONCE from state 0xd; every HP write goes through `decHp`, so the flagged scan is equivalent.
    scanDeaths();
    // The battle items' own frame (`BattleItem::update` 0x1b320cc): each one arms, plays and leaves the list on
    // its own counters -- the battle end is gated on that list, so the tick is not cosmetic.
    for (BattleChest* box : _battleItems)
        if (box != nullptr)
            box->tick();
    // The client recomputes the footer's enables EVERY frame (`updateFooterBtn` 0x1aff014, vslot 211), so the
    // dark/grey state can never disagree with the turn. Ours early-returns unless the triple actually changed.
    applyFooterEnable();

    // `PROBE_FPS=<n>`: the wall clock per n frames, so a run's cost can be attributed to a PHASE instead of guessed.
    // A measure, not battle logic: the client's clock is `+0x110`, a frame counter (`tickBattleTimer`).
    {
        static const int every = std::atoi(envStr("PROBE_FPS", "0").c_str());
        static int lastFrame   = 0;
        static auto lastAt     = std::chrono::steady_clock::now();
        if (every > 0 && _frames > 0 && _frames % every == 0)
        {
            const auto now = std::chrono::steady_clock::now();
            const double s = std::chrono::duration<double>(now - lastAt).count();
            printf("PROBE_FPS: frames %d..%d: %.2f s, %.1f fps (result %d, entry %s)\n", lastFrame, _frames, s,
                   every / (s > 0.0 ? s : 1.0), _battleState != nullptr ? _battleState->battleResult() : -1,
                   _battleEntry.running() ? "running" : "entry");
            lastFrame = _frames;
            lastAt    = now;
        }
    }
    (void)delta;  // determinism: see kFixedDelta
    if (_router)
        _router->update(kFixedDelta);
    if (_pendingResultExitCleanup && _router != nullptr && !_router->isTransitioning())
    {
        _pendingResultExitCleanup = false;
        _resultFlow.reset();
        _battleMode           = false;
        _resultPageRows       = -1;
        _pendingResultAdvance = false;
        _pendingResultLog     = false;
        _resultProbeAuto      = false;
        _resultProbeTicks     = 0;
    }
    if (_pendingResultLog && _router != nullptr && !_router->isTransitioning())
    {
        auto* page = dynamic_cast<result::Page*>(_router->currentMutable());
        if (page != nullptr)
        {
            _resultPageRows   = page->rowsBuilt();
            _pendingResultLog = false;
            std::printf("HANDOVER: advanced to '%s' (%d rows)\n", _resultFlow->currentPageName(), page->rowsBuilt());
        }
    }
    if (_resultProbeAuto && _router != nullptr && !_router->isTransitioning() && !_transitioning &&
        !_pendingResultAdvance && !_pendingVortexExit)
    {
        if (++_resultProbeTicks >= 18)
        {
            _resultProbeTicks = 0;
            if (auto* page = dynamic_cast<result::Page*>(_router->currentMutable()))
            {
                std::printf("RESULTLIVE: Next on '%s'\n", page->debugName());
                page->pressNext();
            }
        }
    }
    tickPendingBgm(kFixedDelta);
    if (_skillBannerFrames > 0 && --_skillBannerFrames == 0 && _skillBanner != nullptr)
        _skillBanner->setVisible(false);
    if (_manager)
        _manager->update(kFixedDelta);
    // the Bishamon runtime runs on the same fixed delta, so an A/B capture pair advances the
    // effect identically whether it is the client's own player or the converted Effekseer file.
    if (_bmbEmitter)
        _bmbEmitter->step(kFixedDelta);
    // the isolation screen's A/B split view drives BOTH its arms on this same clock
    if (_fxAb != nullptr)
        _fxAb->tick(kFixedDelta);
    // the UI effect layers (the result pages' top light, `setGradation`)
    fx::UiEffectLayer::tickLive(kFixedDelta);
    // the battle's skill-effect schedule and its emitters. BEFORE the touch/actor ticks, so a schedule created
    // later in this update waits its full frame count (created at frame N with wait F, it fires on N+F).
    if (_battleEffects)
        _battleEffects->tick(kFixedDelta);
    // the dev panel's own headless trigger (a no-op unless PROBE_DEVFX_FIRE armed it)
    if (_devFx != nullptr)
        _devFx->tickFire();

    // the battle rule's HOLD clock: a stationary press raises the flick navi at 400 ms and produces no pointer
    // event, so the tick lives here. Fixed delta, so 400 ms = 24 updates at 60 Hz and a probe run repeats.
    if (_battleTouch)
        battleTouchApply(_battleTouch->tick(kFixedDelta));

    // The field actors: a finished one-shot (the attack) returns the unit to its idle CGS. The end of the
    // CGS stands in for the client's action end while the turn engine does not exist (BattleActors.h).
    if (_battleActors)
        // The fade is NOT gated on the player's input: `checkDead` has no input term -- a dead enemy fades ~11
        // frames after its last death hit, held only by queued DAMAGE. The corpse stays TARGETABLE (BT-050).
        _battleActors->tick(kFixedDelta, _battleEffects != nullptr && _battleEffects->pendingHitCount() > 0);

    // `PROBE_DEMO_CHANGE=<slot>[,seconds]` (viewing only) -- a cued-command change on a timer, so a live run can
    // watch it repeat without dragging. It drives the SAME `setCommand` the flick routes to; the trigger is ours.
    if (_actionIcons != nullptr)
    {
        static int demoSlot    = 0;
        static float demoSecs  = 2.0f;
        static float demoAcc   = 0.0f;
        static int demoState   = 0;
        static bool demoParsed = false;
        if (!demoParsed)
        {
            demoParsed = true;
            if (const char* e = std::getenv("PROBE_DEMO_CHANGE"))
            {
                const std::string s(e);
                const auto comma = s.find(',');
                demoSlot         = std::atoi(s.substr(0, comma).c_str());
                if (comma != std::string::npos)
                    demoSecs = std::max(0.25f, (float)std::atof(s.substr(comma + 1).c_str()));
                if (demoSlot >= 1)
                    printf(
                        "PROBE_DEMO_CHANGE: slot %d every %.2f s (attack <-> guard) -- a VIEWING aid, not the "
                        "client's behaviour\n",
                        demoSlot, demoSecs);
            }
        }
        if (demoSlot >= 1)
        {
            demoAcc += kFixedDelta;
            if (demoAcc >= demoSecs)
            {
                demoAcc   = 0.0f;
                demoState = demoState ? 0 : 1;
                printf("PROBE_DEMO_CHANGE: slot %d -> cmd %d\n", demoSlot, demoState);
                _actionIcons->setCommand(demoSlot, demoState);
                fflush(stdout);
            }
        }
    }

    // `PROBE_READY=<slot>[,reserveCmd][,frame]` (viewing only) -- fire an ability's charging pose directly
    // (`playReady`), so a run can watch `magic_standby` / `standby` without the menu; default command 2, one shot.
    if (_battleActors)
    {
        static bool readyParsed = false;
        static int readySlot = 0, readyCmd = 2, readyFrame = 20;
        if (!readyParsed)
        {
            readyParsed = true;
            if (const char* e = std::getenv("PROBE_READY"))
            {
                std::vector<int> v;
                const std::string s(e);
                std::size_t p = 0;
                while (p <= s.size())
                {
                    const auto c          = s.find(',', p);
                    const std::string tok = s.substr(p, c == std::string::npos ? std::string::npos : c - p);
                    if (!tok.empty())
                        v.push_back(std::atoi(tok.c_str()));
                    if (c == std::string::npos)
                        break;
                    p = c + 1;
                }
                if (!v.empty())
                    readySlot = v[0];
                if (v.size() > 1)
                    readyCmd = v[1];
                if (v.size() > 2)
                    readyFrame = v[2];
                printf(
                    "PROBE_READY: slot %d reserve command %d at frame %d -- a VIEWING aid (the pick is the "
                    "real trigger)\n",
                    readySlot, readyCmd, readyFrame);
            }
        }
        if (readySlot >= 1 && _frames == readyFrame)
            _battleActors->playReady(readySlot, readyCmd);
    }

    // The turn machine runs on EVERY battle: it used to be gated on `PROBE_TURN_LIVE=1`, and a tap then issued
    // into a stopped machine. `PROBE_TURN` suppresses it. The clock `updateCommon` 0x1b0a230 ticks `+0x110` per update.
    if (_battleState != nullptr)
        _battleState->tickBattleTimer();
    // `BattleScene::loopBattleScript` 0x1e40524 runs the script, and the client's state machine WAITS on it (a
    // talk window takes the touch flag). So the script is ticked first and the entry/turn machine is held.
    bool scriptOwnsScene = false;
    if (_battleScript != nullptr && _battleScript->active())
    {
        _battleScript->tick(_frames, /*tapped=*/false);
        std::string who, text;
        if (_battleScript->page(who, text))
        {
            const std::string page = who + ": " + text;
            if (page != _scriptPageShown)
            {
                _scriptPageShown = page;
                // The client draws this through `BattleScene::setTalkWindow`; the host's message plate stands
                // in for the talk window (named, not a silent substitution).
                showSkillBanner(page, false);
            }
        }
        else if (!_scriptPageShown.empty())
        {
            // cmd 2 / a cleared page: the plate goes with it (`setTalkWindowVisible(0)`), or it would linger.
            _scriptPageShown.clear();
            if (_skillBanner != nullptr)
                _skillBanner->setVisible(false);
        }
        scriptOwnsScene = _battleScript->active();
        if (!scriptOwnsScene)
            printf("BATTLESCRIPT: the batch ended -- the state machine may proceed\n");
    }
    if (_battleState != nullptr && !scriptOwnsScene)
    {
        // The client's `updateEvent` entry states, one per frame: 1 initBattle -> 3 -> 4 -> 0x5d -> 0x5e ->
        // 5 -> 6 startBattle -> 8. Only state 8 opens the input, so the turn machine runs behind it.
        _battleEntry.tick();
        if (_battleEntry.running() && !BattleTurn::startBattle())
            BattleTurn::setStartBattle(true);  // `BattleManager::startBattle` 0x1b0af4c
        // `PROBE_TURN` suppresses the LIVE machine, not the entry: a probe still issues through `PROBE_ISSUE`.
        if (std::getenv("PROBE_TURN") == nullptr && _battleEntry.running())
        {
            static int liveDelay = -1;
            if (liveDelay < 0)
            {
                liveDelay = std::atoi(envStr("PROBE_TURN_DELAY", "0").c_str());
                printf(
                    "TURN: live walk - the entry machine's state 8 owns the settle; PROBE_TURN_DELAY=%d is "
                    "an EXTRA viewing delay, not the client's timing\n",
                    liveDelay);
            }
            BattleTurn::tickLive(*_battleState, _frames, liveDelay);
            // AUTO drives the turn from the window a tap would use.
            autoIssueStep();
            repeatIssueStep();
        }
        // `updateFooterBtn` runs EVERY frame, entry included (its `bigAND` reads `isStartBattle`).
        applyFooterEnable();
    }

    // `loopWaveBattleClear` 0x204f590: the 120 frames are a FLOOR, then the clear anime/result transition runs.
    if (_celebrationFrames > 0 && --_celebrationFrames == 0)
    {
        printf("WAVEBATTLE: the clear floor (`+0x5ec = 0x78`, 120 frames) has passed -- handing over to the result\n");
        if (_battleActors != nullptr)
            _battleActors->onClearFloor();
        beginResultSequence();
        fflush(stdout);
    }

    // The wave-clear countdown (`checkBattleEnd` 0x1e420cc sets `+0x5ec = 0x1e`, then `initWaveBattleClear`
    // 0x204fe04 sets `+0x5ec = 0x78` at the win). It runs AFTER the end is handled.
    if (_waveClearFrames > 0 && --_waveClearFrames == 0)
    {
        const BattlePhaseRow& pr = _battleInputs->battle.phase;
        // Two gates: `+0x8f8` = the celebration (off only for afterEffect 3), `+0x8f9` = the composite + BGM
        // (off for 2 and 3) -- `progressWaveBattlePhase`'s strh table.
        const bool celebrates = _battleInputs->missionType == 1 && pr.afterEffect != 3;
        const bool clearAnim  = pr.afterEffect != 2 && pr.afterEffect != 3;
        // The client's `rect.y + rect.h * (1/3)` is y-DOWN from the field's top (getFieldRect = 0,0,640,526),
        // and `addPlayer`'s position goes through the (x, H - y) flip: one third DOWN from the top.
        const float fieldTop = _battleCanvasH;  // the field is 640x526 inside a 960 canvas, at the top
        const float clearY   = fieldTop - 526.0f / 3.0f;
        printf(
            "WAVEBATTLE: clear -- celebration=%s (afterEffect=%d), clear anime 'battle_congrats' at (%.0f,%.0f), "
            "BGM 'la009_battleend', clear state 0x41 = 120 frames\n",
            celebrates ? "win_before -> win on each unit (in place)" : "skipped", pr.afterEffect, 320.0f, clearY);
        // The client's order: `changeWinAnime` (0x204fe94) -> the composite (0x20501ac) -> the BGM (0x205031c),
        // all in one frame; the handover and the composite's lead-in are what make them look staggered.
        if (celebrates && _battleActors != nullptr)
            _battleActors->playWinAnime();
        if (clearAnim)
        {
            // The anime is the mission-kind branch's: a non-survival mission (ours) takes `battle_congrats` at
            // 0x205009c; raid/equipgrow take `battle_win`, survival `battle_congrats`/`battle_tothenextstage`.
            if (_clearBanner != nullptr)
                _clearBanner->playAt(ax::Vec2(320.0f, clearY), "battle_congrats/anime");
            requestVictoryBgm("la009_battleend.acb");
        }
        _celebrationFrames = 120;  // `+0x5ec = 0x78`, set when the win starts
        fflush(stdout);
    }

    // The battle-end path: the client's `BattleScene::exitBattle` and the wave/alliance `removeTurnResult`
    // 0x1e3c664; the result screen is still open work. A boss-dead machine holds the end until it finishes.
    if (_battleState != nullptr && _battleState->battleOver() && !_battleEndHandled &&
        (_battleActors == nullptr || !_battleActors->bossDeadActive()))
    {
        // `checkBattleEnd` -> `getWinEvent()`: the phase's script on event 2 runs BEFORE the result.
        if (!_winScriptTried && (_battleScript == nullptr || !_battleScript->active()))
        {
            _winScriptTried = true;
            startScript(2);
        }
        // NO `return` before the frame's own `++_frames` (a frozen counter stalls every `_frames == N` gate, the
        // page hold included, and repeats this block forever). The tick is the top block's; this one only starts.
        bool waitForScript = _battleScript != nullptr && _battleScript->active();
        bool nextWave      = false;
        if (!waitForScript)
        {
            _battleEndHandled = true;
            nextWave          = _battleState->battleResult() == 1 && _battleWave != nullptr && waveContinue();
        }
        const int result = _battleState->battleResult();
        // The per-turn hook resets `turnDamage`; the final turn may be decided by the end poll before the hook
        // fires, leaving the value on the state. `_lastTurnDamage` is the capture; the state is the fallback.
        if (!waitForScript && !nextWave)
        {
            const long long lastDamage = _lastTurnDamage > 0 ? _lastTurnDamage : _battleState->turnDamage();
            printf(
                "BATTLEEND: result %d -- the scene transition/result screen is not built; `exitBattle` takes the "
                "last turn result (%lld) and the wave/alliance end removes the turn-result banner "
                "(`BattleScene::removeTurnResult` 0x1e3c664)\n",
                result, lastDamage);
            if (result == 1 && _waveClearFrames < 0)
                _waveClearFrames = 30;  // `checkBattleEnd` 0x1e420cc: `+0x5ec = 0x1e` from the accepted end
            _battleState->report();     // the state an evaluator reads: result, counters, per-unit `totalDamage`
            if (_turnResult != nullptr)
            {
                if (!_turnResult->isVisible() && lastDamage > 0)
                    _turnResult->show(lastDamage, _lastTurnChain);
                _turnResult->dismiss();
            }
            fflush(stdout);
        }
    }

    // `PROBE_PARTY_DAMAGE=<slot>,<amount>[,<frame>]` (viewing only) -- apply the client's own `decHp` to a
    // PARTY unit and refresh its tile, the same call an enemy's hit makes, so the write-back is verifiable early.
    if (_battleState != nullptr && _battleState->playerSlot(1) != nullptr)
    {
        static bool pdParsed = false;
        static int pdSlot = 0, pdFrame = 60;
        static long long pdAmount = 0;
        if (!pdParsed)
        {
            pdParsed = true;
            if (const char* e = std::getenv("PROBE_PARTY_DAMAGE"))
            {
                std::vector<long long> v;
                const std::string sArg(e);
                std::size_t pos = 0;
                while (pos <= sArg.size())
                {
                    const auto c          = sArg.find(',', pos);
                    const std::string tok = sArg.substr(pos, c == std::string::npos ? std::string::npos : c - pos);
                    if (!tok.empty())
                        v.push_back(std::atoll(tok.c_str()));
                    if (c == std::string::npos)
                        break;
                    pos = c + 1;
                }
                if (v.size() >= 2)
                {
                    pdSlot   = static_cast<int>(v[0]);
                    pdAmount = v[1];
                    if (v.size() > 2)
                        pdFrame = static_cast<int>(v[2]);
                }
            }
        }
        if (pdSlot >= 1 && pdAmount > 0 && _frames == pdFrame)
        {
            if (BattleUnitState* u = _battleState->playerSlot(pdSlot))
            {
                const long long before = u->hp;
                const long long rec    = _battleState->noteReceivedDamage(*u, pdAmount);  // `+0x9b8`, as a hit
                const bool alive       = _battleState->decHp(*u, pdAmount);
                printf(
                    "BATTLEHP: `decHp` 0x1bd24b0 on PARTY slot %d '%s': %lld -> %lld (clampDamage 0.."
                    "9,999,999,999 then floor(0)/cap(%lld); alive=%s; totalDamage(+0x9b8)=%lld, recorded=%lld) -- "
                    "an enemy hit makes this same call\n",
                    pdSlot, u->name.c_str(), before, u->hp, u->hpMax, alive ? "yes" : "NO", u->totalDamage, rec);
                refreshPartyTiles();
            }
        }
    }

    // `PROBE_REPORT=<frame>` (viewing only) prints `BattleState::report()` -- the state an evaluator reads
    // (result, turn counters, per-unit `totalDamage`); the real call is at the battle end (`BATTLEEND`).
    if (_battleState != nullptr)
    {
        static bool repParsed = false;
        static int repFrame   = -1;
        if (!repParsed)
        {
            repParsed = true;
            if (const char* e = std::getenv("PROBE_REPORT"))
                repFrame = std::atoi(e);
        }
        if (_frames == repFrame)
            _battleState->report();
    }

    // `PROBE_LBP=<slot>,<value>[,<frame>]` (viewing only) sets a party unit's limit-burst gauge and refreshes
    // the tile, so the fill is observable before the drop rule is wired. It writes that field and nothing else.
    if (_battleState != nullptr)
    {
        static bool lbpParsed = false;
        static int lbpSlot = 0, lbpFrame = 20;
        static int lbpValue = 0;
        if (!lbpParsed)
        {
            lbpParsed = true;
            if (const char* e = std::getenv("PROBE_LBP"))
            {
                std::string spec = e;
                std::size_t c    = spec.find(',');
                lbpSlot          = std::atoi(spec.substr(0, c).c_str());
                if (c != std::string::npos)
                {
                    const std::string rest = spec.substr(c + 1);
                    const std::size_t c2   = rest.find(',');
                    lbpValue               = std::atoi(rest.substr(0, c2).c_str());
                    if (c2 != std::string::npos)
                        lbpFrame = std::atoi(rest.c_str() + c2 + 1);
                }
                printf("PROBE_LBP: slot %d lbp %d at frame %d (VIEWING aid: the drop rule is the real source)\n",
                       lbpSlot, lbpValue, lbpFrame);
            }
        }
        if (lbpSlot >= 1 && _frames == lbpFrame)
        {
            if (BattleUnitState* u = _battleState->playerSlot(lbpSlot))
            {
                u->lbp = lbpValue;
                const bool filled =
                    u->lbpMax > 0 && _ui != nullptr
                        ? _ui->setPanelBar("unit_panel" + std::to_string(lbpSlot), "unit_limit_gage",
                                           std::min(1.0f, static_cast<float>(u->lbp) / static_cast<float>(u->lbpMax)))
                        : false;
                printf("PROBE_LBP: party slot %d lbp=%d/%d -- gauge fill %s\n", lbpSlot, u->lbp, u->lbpMax,
                       filled ? "applied" : "NOT applied (no cost row, or the row is missing)");
            }
            else
                printf("PROBE_LBP: no party slot %d\n", lbpSlot);
        }
    }

    // `PROBE_LB_CRYSTAL=<enemySlot>,<n>[,<frame>]` (viewing only) runs n drop checks through the same
    // `rollLbCrystal` the hit path calls, so the roll, the destination and the gauge gain are observable.
    if (_battleState != nullptr)
    {
        static bool lcParsed = false;
        static int lcSlot = 0, lcCount = 0, lcFrame = 22;
        if (!lcParsed)
        {
            lcParsed = true;
            if (const char* e = std::getenv("PROBE_LB_CRYSTAL"))
            {
                std::string spec       = e;
                std::size_t c          = spec.find(',');
                lcSlot                 = std::atoi(spec.substr(0, c).c_str());
                const std::string rest = c == std::string::npos ? std::string() : spec.substr(c + 1);
                const std::size_t c2   = rest.find(',');
                lcCount                = std::atoi(rest.substr(0, c2).c_str());
                if (c2 != std::string::npos)
                    lcFrame = std::atoi(rest.c_str() + c2 + 1);
                printf("PROBE_LB_CRYSTAL: %d check(s) on enemy slot %d at frame %d\n", lcCount, lcSlot, lcFrame);
            }
        }
        if (lcSlot >= 1 && lcCount > 0 && _frames == lcFrame)
        {
            if (BattleUnitState* e = _battleState->enemySlot(lcSlot))
            {
                int got = 0;
                for (int i = 0; i < lcCount; ++i)
                {
                    // Headless: the roll AND the landing, with no crystal to watch (the probe drives the state, the
                    // real path spawns the visual).
                    const std::vector<int> slots = _battleState->rollLbCrystals(*e, /*overkill=*/false, /*checks=*/1);
                    for (int slot : slots)
                    {
                        ++got;
                        if (BattleUnitState* u = _battleState->playerSlot(slot))
                            _battleState->addLimitBurstCrystal(*u);
                    }
                }
                printf("PROBE_LB_CRYSTAL: %d check(s) -> %d crystal(s); party:", lcCount, got);
                for (const BattleUnitState& u : _battleState->party())
                    printf(" [%d lbp=%d/%d]", u.slot, u.lbp, u.lbpMax);
                printf("\n");
                refreshPartyTiles();
            }
        }
    }

    // `PROBE_PICK=<slot>,<cmd>,<skillId>` (viewing only) records a picked skill row exactly as the menu's pick
    // does; `PROBE_BUFF=<P|E><slot>,<id>,...` applies a status through `BattleUnitBuffList::set` (viewing only).
    if (_battleState)
    {
        static bool buffParsed = false;
        if (!buffParsed)
        {
            buffParsed = true;
            if (const char* e = std::getenv("PROBE_BUFF"))
            {
                const std::string all(e);
                std::size_t start = 0;
                while (start <= all.size())
                {
                    const auto semi = all.find(';', start);
                    const std::string one =
                        all.substr(start, semi == std::string::npos ? std::string::npos : semi - start);
                    if (!one.empty())
                    {
                        std::vector<int> v;
                        std::string paramsCsv;  // A ':'-separated param list, when the caller wants one
                        const bool enemy = (one[0] == 'E' || one[0] == 'e');
                        const int slot   = std::atoi(one.c_str() + 1);
                        std::size_t p2   = one.find(',');
                        int fieldIdx     = 0;
                        while (p2 != std::string::npos)
                        {
                            const auto c2 = one.find(',', p2 + 1);
                            const std::string tok =
                                one.substr(p2 + 1, c2 == std::string::npos ? std::string::npos : c2 - p2 - 1);
                            if (!tok.empty())
                            {
                                if (fieldIdx == 2 && tok.find(':') != std::string::npos)
                                {
                                    // The params list: ':'-separated in the probe, ',' in `setParamsCsv`; `&` becomes
                                    // `#` as `procCommand` rewrites it (0x1b9e428), so a buff carries the gate tokens.
                                    paramsCsv = tok;
                                    for (char& c : paramsCsv)
                                    {
                                        if (c == ':')
                                            c = ',';
                                        else if (c == '&')
                                            c = '#';
                                    }
                                    v.push_back(0);
                                }
                                else
                                    v.push_back(std::atoi(tok.c_str()));
                            }
                            ++fieldIdx;
                            p2 = c2;
                        }
                        if (v.size() >= 5)
                        {
                            BattleUnitBuffList& list = _battleState->buffs(enemy, slot);
                            printf(
                                "PROBE_BUFF: applying id %d (type %d, param %d, restTurn %d, line %d, resist "
                                "gate %s) to %s%d through the client's own `BattleUnitBuffList::set`\n",
                                v[0], v[1], v[2], v[3], v[4], (v.size() > 5 && v[5]) ? "ON" : "OFF",
                                enemy ? "enemy " : "party slot ", slot);
                            BattleUnitBuff* b =
                                paramsCsv.empty()
                                    ? list.setInts(v[0], v[1], v[2], v[3], /*dispIconTimer=*/0, v[4],
                                                   /*runResistChecks=*/v.size() > 5 && v[5] != 0, /*actorSlot=*/slot)
                                    : list.set(v[0], v[1], paramsCsv, v[3], /*dispIconTimer=*/0, v[4],
                                               /*runResistChecks=*/v.size() > 5 && v[5] != 0, /*actorSlot=*/slot);
                            printf("PROBE_BUFF: `set` returned %s\n", b ? "the new buff" : "NULL (refused)");
                            list.dump("after PROBE_BUFF");
                            _battleState->refreshVitals();
                        }
                        else
                            printf("PROBE_BUFF: '%s' needs at least id,type,param,restTurn,line\n", one.c_str());
                    }
                    if (semi == std::string::npos)
                        break;
                    start = semi + 1;
                }
                // `PROBE_BUFF_TICK=1` advances the turn machine ONCE after the applications, so the client's own
                // expiry point runs (`checkTurn`'s tail -> `exitTurn` -> `decTurn`), which is how a buff ages here.
                if (std::getenv("PROBE_BUFF_TICK") != nullptr)
                {
                    printf(
                        "PROBE_BUFF_TICK: advancing the turn machine so the client's own expiry point runs "
                        "(BattleTurn::advance -> the acting party's decTurn)\n");
                    const int side = BattleTurn::advance(*_battleState);
                    printf("PROBE_BUFF_TICK: advance -> side %d now acts (%s)\n", side,
                           side == 0 ? "refused by a gate" : "the flip happened");
                    for (int s = 1; s <= 2; ++s)
                    {
                        const bool en = (s != 1);
                        const int n   = en ? static_cast<int>(_battleState->enemies().size())
                                           : static_cast<int>(_battleState->party().size());
                        for (int i = 1; i <= n; ++i)
                            _battleState->buffs(en, i).dump("after the turn boundary");
                    }
                }
            }
        }
    }

    // `PROBE_STATUS=<P|E><slot>,<t0>..<t5>[,<overdrive>]` (viewing only) runs the pt=3 arm's own applier
    // (`setStatusBuff`), so a row's real token shape drives the list: sign picks up (1..4) / down (5..8) ids.
    if (_battleState)
    {
        static bool statusParsed = false;
        if (!statusParsed)
        {
            statusParsed = true;
            if (const char* e = std::getenv("PROBE_STATUS"))
            {
                const std::string one(e);
                const bool enemy = (one[0] == 'E' || one[0] == 'e');
                const int slot   = std::atoi(one.c_str() + 1);
                std::vector<std::string> tokens;
                std::size_t p2 = one.find(',');
                while (p2 != std::string::npos)
                {
                    const auto c2 = one.find(',', p2 + 1);
                    tokens.push_back(one.substr(p2 + 1, c2 == std::string::npos ? std::string::npos : c2 - p2 - 1));
                    p2 = c2;
                }
                const bool overdrive = tokens.size() > 6 && std::atoi(tokens[6].c_str()) != 0;
                printf("PROBE_STATUS: the pt=3 applier over %s%d with %zu token(s)%s\n",
                       enemy ? "enemy " : "party slot ", slot, tokens.size(),
                       overdrive ? " (the overdrive block, actionType==12's own bool)" : "");
                BattleUnitBuffList& list = _battleState->buffs(enemy, slot);
                const int applied        = applyStatusTokens(list, tokens, /*type=*/0, overdrive, slot);
                printf("PROBE_STATUS: %d buff(s) constructed\n", applied);
                list.dump("after PROBE_STATUS");
                _battleState->refreshVitals();
            }
        }
    }

    // `PROBE_REVISE=<P|E><slot>,<atkPer>,<atkAdd>` (viewing only) -- the pt=21 arm's pair
    // (`setReviseAtkPer`/`setReviseAtkAdd` 0x1b924c4), which `getTotalUnitAtk` folds in (0x1bd4eac-0x1bd4ecc).
    if (_battleState)
    {
        static bool reviseParsed = false;
        if (!reviseParsed)
        {
            reviseParsed = true;
            if (const char* e = std::getenv("PROBE_REVISE"))
            {
                const std::string one(e);
                const bool enemy = (one[0] == 'E' || one[0] == 'e');
                const int slot   = std::atoi(one.c_str() + 1);
                std::vector<std::string> f;
                std::size_t p2 = one.find(',');
                while (p2 != std::string::npos)
                {
                    const auto c2 = one.find(',', p2 + 1);
                    f.push_back(one.substr(p2 + 1, c2 == std::string::npos ? std::string::npos : c2 - p2 - 1));
                    p2 = c2;
                }
                if (f.size() >= 2)
                {
                    BattleUnitState* u = enemy ? _battleState->enemySlot(slot) : _battleState->playerSlot(slot);
                    if (u != nullptr)
                    {
                        u->reviseAtkPer = static_cast<float>(std::atof(f[0].c_str()));
                        u->reviseAtkAdd = static_cast<float>(std::atof(f[1].c_str()));
                        if (f.size() > 2)
                            u->reviseDefDownPer = std::atoi(f[2].c_str());
                        if (f.size() > 3)
                            u->reviseDamagePer = static_cast<float>(std::atof(f[3].c_str()));
                        if (f.size() > 4)
                            u->ignoreMdefPer = std::atoi(f[4].c_str());
                        // field 6: the pt=21 arm's OWN flag, `isIgnoreDef` -- set by the arm that sets
                        // `reviseDefDownPer` (0x1b92520 vs the vcall at 0x1b9251c), which makes the formula invert.
                        if (f.size() > 5)
                            u->ignoreDefAction = std::atoi(f[5].c_str()) != 0;
                        // field 7: the action-status `reviseCritical` (`+0x30`), the crit chance's own term
                        if (f.size() > 6)
                            u->reviseCritical = static_cast<float>(std::atof(f[6].c_str()));
                        printf(
                            "PROBE_REVISE: %s%d action status -- reviseAtkPer %.2f, reviseAtkAdd %.2f (the pt=21 "
                            "pair; getTotalUnitAtk folds them into the percent accumulator and the flat total)\n",
                            enemy ? "enemy " : "party slot ", slot, u->reviseAtkPer, u->reviseAtkAdd);
                    }
                }
                else
                    printf("PROBE_REVISE: '%s' needs <atkPer>,<atkAdd>\n", one.c_str());
            }
        }
    }

    // `PROBE_REMOVE=<P|E><slot>,byId:<id>` / `,byType:<type>` / `,dead` (viewing only) -- the client's own
    // removal API (removeById 0x1b88490 rebuilds; removeByType 0x1b88520 sets the stale byte; removeByDead 0x1b888c4).
    if (_battleState)
    {
        static bool removeParsed = false;
        if (!removeParsed)
        {
            removeParsed = true;
            if (const char* e = std::getenv("PROBE_REMOVE"))
            {
                const std::string one(e);
                const bool enemy         = (one[0] == 'E' || one[0] == 'e');
                const int slot           = std::atoi(one.c_str() + 1);
                const auto comma         = one.find(',');
                const std::string how    = comma == std::string::npos ? std::string() : one.substr(comma + 1);
                BattleUnitBuffList& list = _battleState->buffs(enemy, slot);
                int removed              = 0;
                if (how.rfind("byId:", 0) == 0)
                    removed = list.removeById(std::atoi(how.c_str() + 5));
                else if (how.rfind("byType:", 0) == 0)
                    removed = list.removeByType(std::atoi(how.c_str() + 7), slot);
                else if (how == "dead")
                    removed = list.removeByDead();
                else
                    printf("PROBE_REMOVE: '%s' -- use byId:<id>, byType:<type> or dead\n", how.c_str());
                printf("PROBE_REMOVE: %d buff(s) removed\n", removed);
                list.update();  // the client's own lazy refresh (removeByType only flags)
                list.dump("after PROBE_REMOVE");
                _battleState->refreshVitals();
            }
        }
    }

    {
        static bool pickParsed = false;
        if (!pickParsed)
        {
            pickParsed = true;
            if (const char* e = std::getenv("PROBE_PICK"))
            {
                std::vector<long long> v;
                const std::string s(e);
                std::size_t p = 0;
                while (p <= s.size())
                {
                    const auto c          = s.find(',', p);
                    const std::string tok = s.substr(p, c == std::string::npos ? std::string::npos : c - p);
                    if (!tok.empty())
                        v.push_back(std::atoll(tok.c_str()));
                    if (c == std::string::npos)
                        break;
                    p = c + 1;
                }
                if (v.size() >= 3 && v[0] >= 1 && static_cast<std::size_t>(v[0]) < _pickedSkillId.size())
                {
                    _pickedSkillId[static_cast<std::size_t>(v[0])] = v[2];
                    _pickedCmd[static_cast<std::size_t>(v[0])]     = static_cast<int>(v[1]);
                    printf(
                        "PROBE_PICK: slot %lld cued command %lld with row %lld (the menu's own two fields) -- a "
                        "VIEWING aid\n",
                        v[0], v[1], v[2]);
                }
            }
        }
    }

    // `PROBE_ISSUE=<slot>[,frame[,cmd[,every]]][;<entry>...]` (viewing only) -- issue the slot's cued command at
    // `frame`, exactly what a tile tap does; several entries let a whole party be commanded (a guard needs all 5).
    if (_battleActors)
    {
        struct IssueEntry
        {
            int slot = 0, frame = 40, cmd = -1, every = 0;
        };
        static std::vector<IssueEntry> issues;
        static bool issueParsed = false;
        if (!issueParsed)
        {
            issueParsed = true;
            if (const char* e = std::getenv("PROBE_ISSUE"))
            {
                const std::string all(e);
                std::size_t start = 0;
                while (start <= all.size())
                {
                    const std::size_t semi = all.find(';', start);
                    const std::string seg =
                        all.substr(start, semi == std::string::npos ? std::string::npos : semi - start);
                    std::vector<int> v;
                    std::size_t p = 0;
                    while (p <= seg.size())
                    {
                        const auto c          = seg.find(',', p);
                        const std::string tok = seg.substr(p, c == std::string::npos ? std::string::npos : c - p);
                        if (!tok.empty())
                            v.push_back(std::atoi(tok.c_str()));
                        if (c == std::string::npos)
                            break;
                        p = c + 1;
                    }
                    if (!v.empty())
                    {
                        IssueEntry en;
                        en.slot = v[0];
                        if (v.size() > 1)
                            en.frame = v[1];
                        if (v.size() > 2)
                            en.cmd = v[2];  // cue a command first (the ability pick's own `setCommand`)
                        if (v.size() > 3)
                            en.every = std::max(0, v[3]);  // re-issue every N frames (0 = once)
                        issues.push_back(en);
                        printf(
                            "PROBE_ISSUE: slot %d at frame %d%s%s -- a VIEWING aid (the tile tap is the real "
                            "trigger)\n",
                            en.slot, en.frame, en.cmd >= 0 ? (" cued command " + std::to_string(en.cmd)).c_str() : "",
                            en.every > 0 ? (" and every " + std::to_string(en.every) + " frames").c_str() : "");
                    }
                    if (semi == std::string::npos)
                        break;
                    start = semi + 1;
                }
            }
        }
        // `PROBE_ABILITY=<slot>[,frame]` (viewing only) -- the RIGHT flick's path, headlessly: the slash report
        // needs the ability menu open, and a probe cannot flick (one down/up per PROBE_TOUCH point).
        static bool abilityParsed = false;
        static int abilitySlot = 0, abilityFrame = 0;
        if (!abilityParsed)
        {
            abilityParsed = true;
            if (const char* e = std::getenv("PROBE_ABILITY"))
            {
                int slot = 0, frame = 30;
                if (std::sscanf(e, "%d,%d", &slot, &frame) >= 1)
                {
                    abilitySlot  = slot;
                    abilityFrame = std::max(1, frame);
                    printf("PROBE_ABILITY: slot %d at frame %d -- a VIEWING aid (the flick is the real trigger)\n",
                           abilitySlot, abilityFrame);
                }
            }
        }
        if (abilitySlot > 0 && _frames == abilityFrame && _abilityMenu != nullptr && !_abilityMenu->isOpen())
        {
            BattleTouchResult r;
            r.kind = BattleTouchResult::Kind::AbilityMenu;
            r.slot = abilitySlot;
            battleTouchApply(r);
        }
        // `PROBE_AUTO=<frame>` -- the footer's AUTO row, headlessly: `PROBE_UI_ACT=<f>:auto_btn` already reaches
        // it through the real handler, and this is the one-liner a long-fight observation needs.
        static bool autoParsed = false;
        static int autoFrame   = -1;
        if (!autoParsed)
        {
            autoParsed = true;
            if (const char* e = std::getenv("PROBE_AUTO"))
                autoFrame = std::max(1, std::atoi(e));
        }
        if (autoFrame > 0 && _frames == autoFrame && _battleState != nullptr)
        {
            _battleState->setAutoBattleFlg(true);
            applyFooterEnable();
            printf("PROBE_AUTO: AUTO ON at frame %d (`setAutoBattleFlg` 0x1c3b5fc, BattleState+0x64)\n", _frames);
        }
        // `issueEvery` re-fires on the interval; `BattleActors::issue`'s own mid-move gate refuses a repeat
        // that arrives while the previous action is still running, so a too-fast interval is harmless.
        for (const IssueEntry& en : issues)
        {
            if (en.slot < 1 ||
                !(_frames == en.frame || (en.every > 0 && _frames > en.frame && (_frames - en.frame) % en.every == 0)))
                continue;
            // the optional third field cues a reserved command first, as the ability menu's pick does
            if (en.cmd >= 0 && _actionIcons)
            {
                _actionIcons->setCommand(en.slot, en.cmd);
                printf("PROBE_ISSUE: cued reserved command %d on slot %d\n", en.cmd, en.slot);
            }
            const int probeCmd = _actionIcons ? _actionIcons->command(en.slot) : 0;
            // The probe simulates the TAP, so it goes through the machine exactly as the tap does.
            if (_battleState == nullptr || BattleTurn::requestIssue(*_battleState, en.slot, probeCmd))
            {
                playBattleDecideSe(probeCmd);  // the tap's SE (it only fires when the issue is accepted)
                refreshPartyTiles();           // the reserved command dims the tile, exactly as the tap does
                _battleActors->issue(en.slot, probeCmd);
            }
        }
    }

    // `PROBE_TURN_RESULT=<total>[,chain[,frame]]` (viewing only) -- show the per-turn banner without waiting for
    // a turn to end (the fixture's enemies die to one action), playing the same `show()` the turn-end hook calls.
    if (_turnResult != nullptr)
    {
        static bool once = false;
        if (!once)
        {
            once = true;
            if (const char* e = std::getenv("PROBE_TURN_RESULT"))
            {
                long long total = 0;
                int chain = 0, frame = 60;
                const std::string v(e);
                std::sscanf(v.c_str(), "%lld,%d,%d", &total, &chain, &frame);
                printf("PROBE_TURN_RESULT: %lld damage, %d chain at frame %d -- a VIEWING aid\n", total, chain, frame);
                scheduleOnce([this, total, chain](float) { _turnResult->show(total, chain); }, frame / 60.0f,
                             "probe_turn_result");
            }
        }
    }

    // The animation showcase (viewing only): `PROBE_CGS=<slot>,<cgsId>[,frame]` plays any CGS the unit owns
    // (ids 1..24, `getAnimeActionName`); `PROBE_CGS_CYCLE` walks the set, so the multi-hit family (Cloud) plays.
    if (_battleActors)
    {
        static bool showcaseParsed = false;
        static int cgsSlot = 0, cgsId = 0, cgsFrame = 20;
        static int cycleSlot = 0, cycleFrame = 20;
        static float cycleSecs = 2.5f;
        if (!showcaseParsed)
        {
            showcaseParsed         = true;
            const auto parseFloats = [](const char* env, std::vector<float>& v) {
                const std::string s(env);
                std::size_t p = 0;
                while (p <= s.size())
                {
                    const auto c          = s.find(',', p);
                    const std::string tok = s.substr(p, c == std::string::npos ? std::string::npos : c - p);
                    if (!tok.empty())
                        v.push_back((float)std::atof(tok.c_str()));
                    if (c == std::string::npos)
                        break;
                    p = c + 1;
                }
            };
            if (const char* e = std::getenv("PROBE_CGS"))
            {
                std::vector<float> v;
                parseFloats(e, v);
                if (!v.empty())
                    cgsSlot = (int)v[0];
                if (v.size() > 1)
                    cgsId = (int)v[1];
                if (v.size() > 2)
                    cgsFrame = (int)v[2];
                printf("PROBE_CGS: slot %d cgs %d at frame %d -- a VIEWING aid (any trigger will call playCgs)\n",
                       cgsSlot, cgsId, cgsFrame);
            }
            if (const char* e = std::getenv("PROBE_CGS_CYCLE"))
            {
                std::vector<float> v;
                parseFloats(e, v);
                if (!v.empty())
                    cycleSlot = (int)v[0];
                if (v.size() > 1)
                    cycleSecs = v[1];
                if (v.size() > 2)
                    cycleFrame = (int)v[2];
                printf("PROBE_CGS_CYCLE: slot %d at %.1f s per CGS, starting frame %d -- a VIEWING aid\n", cycleSlot,
                       cycleSecs, cycleFrame);
            }
        }
        if (cgsSlot >= 1 && _frames == cgsFrame)
            _battleActors->playCgs(cgsSlot, cgsId);
        if (cycleSlot >= 1 && _frames == cycleFrame)
            _battleActors->startCycle(cycleSlot, cycleSecs);
    }

#if AX_PROBE_LINE == 3
    // D-6: the authored title's phase gate (the 3.x counterpart of the block below), in TitleFormat.cpp on
    // purpose -- MainScene's title statics are inside the 2.x guard. It is 3.x's only `revealDeferred()` caller.
    tickAuthoredTitle(delta);
#endif

    if (_censusEvery > 0 && _battleState != nullptr && _frames >= _censusNext)
    {
        _censusNext += _censusEvery;
        long long partyHp = 0;
        for (const BattleUnitState& p : _battleState->party())
            partyHp += p.hp;
        printf("AICENSUS: snapshot at frame %d (party HP %lld, %zu enemy unit(s))\n", _frames, partyHp,
               _battleState->enemies().size());
        battleAiCensus(*_battleState);
    }
    ++_frames;
    if ((_uiMode || _battleMode || _unitDetailMode || _titleMode || _splashMode || _unitMode || _homeMode) &&
        _frames == 1)
    {
        auto rv       = _director->getRenderView();
        const auto vp = probeViewportRect();
        const auto rs = probeRenderSize();
        const auto ds = rv->getDesignResolutionSize();
        printf(
            "PROBE_UI_VIEW[frame1]: window=%.0fx%.0f renderSize=%.0fx%.0f design=%.0fx%.0f "
            "viewport=(%.0f,%.0f,%.0fx%.0f)\n",
            probeWindowSize().width, probeWindowSize().height, rs.width, rs.height, ds.width, ds.height, vp.origin.x,
            vp.origin.y, vp.size.width, vp.size.height);
        // The default camera is created before the scene runs and may hold the AppDelegate's startup canvas;
        // re-apply the ortho view now, from the resolution home (a literal could half-apply with PROBE_RES).
        if (auto* cam = getDefaultCamera())
            probeConfigOrthoCamera(cam, Vec2(probeResW(), probeResH()), -1024.0f, 1024.0f);
        printProbeResolution();
        fflush(stdout);
    }

    // Headless interaction: `PROBE_UI_ACT` fires the same handlers a click would. An entry is `frame:row`
    // (scheduled) or a bare `row` at `PROBE_ACT_FRAME`. The title's controls only exist from its phase-2 gate.
    {
        static bool parsed = false;
        static std::vector<std::pair<int, std::string>> acts;
        static int defFrame = 12;
        if (!parsed && _ui)
        {
            parsed = true;
            if (const char* f = std::getenv("PROBE_ACT_FRAME"))
                defFrame = std::atoi(f);
            if (const char* env = std::getenv("PROBE_UI_ACT"))
            {
                const std::string s(env);
                std::size_t p = 0;
                while (p <= s.size())
                {
                    const auto c = s.find(',', p);
                    const auto e = s.substr(p, c == std::string::npos ? std::string::npos : c - p);
                    if (!e.empty())
                    {
                        const auto colon = e.find(':');
                        if (colon != std::string::npos)
                            acts.emplace_back(std::atoi(e.substr(0, colon).c_str()), e.substr(colon + 1));
                        else
                            acts.emplace_back(defFrame, e);
                    }
                    if (c == std::string::npos)
                        break;
                    p = c + 1;
                }
            }
            for (const auto& a : acts)
                printf("PROBE_UI_ACT: scheduled frame %d -> '%s'\n", a.first, a.second.c_str());
            fflush(stdout);
        }
        if (_ui)
        {
            // The press goes to the TOP screen -- the ability menu when it is open (a pushed scene in the
            // client, whose cells are real controls), else the info overlay, else the base screen.
            UiScene* target = (_abilityMenu && _abilityMenu->isOpen() && _abilityMenu->uiScene() != nullptr)
                                  ? _abilityMenu->uiScene()
                              : s_titleInfoUi ? s_titleInfoUi
                                              : _ui;
            for (const auto& a : acts)
                if (a.first == _frames)
                {
                    printf(
                        "PROBE_UI_ACT: frame %d -> activate('%s') on %s\n", _frames, a.second.c_str(),
                        target == _ui ? "the base screen" : (s_titleInfoUi ? "the info screen" : "the ability menu"));
                    fflush(stdout);
                    bool activated = target->activate(a.second);
                    if (!activated && _router != nullptr)
                    {
                        UiChrome& chrome = _router->host().chrome();
                        if (chrome.header() != nullptr)
                            activated = chrome.header()->activate(a.second);
                        if (!activated && chrome.footer() != nullptr)
                            activated = chrome.footer()->activate(a.second);
                    }
                    (void)activated;
                }
            // The player state is a TABLE, not a constant: `PROBE_PLAYER_RELOAD=<frame>` re-reads it mid-run, so an
            // edit reaches the screen without a rebuild -- the change -> observe loop a dev console needs.
            if (const char* rl = std::getenv("PROBE_PLAYER_RELOAD"))
                if (_frames == std::atoi(rl))
                {
                    playerState().reload();
                    UiScene* headerUi = _router != nullptr ? _router->host().chrome().header() : nullptr;
                    if (headerUi == nullptr)
                        headerUi = _ui;
                    if (headerUi)
                    {
                        for (const auto& t : headerPlayerTexts())
                            printf("PROBE: header reload %-22s -> '%s'%s\n", t.first.c_str(), t.second.c_str(),
                                   headerUi->setRowText(t.first, t.second) ? "" : " (row has no label)");
                        headerUi->setRowFill("header_stamina_bar", staminaRate());
                        headerUi->setRowFill("header_exp_bar", expRate());
                    }
                }
            if (_frames == defFrame)
            {
                // Hold a control so a capture shows its pressed (`_btn2`) graphic.
                if (const char* pr = std::getenv("PROBE_UI_PRESS"))
                    _ui->press(pr, true);
                // Drive the REAL touch walk at a LAYOUT-space point (top-left, y-down) - the instrument for a
                // hit-test finding (an inert label's rect used to swallow the button underneath its centre).
                if (const char* pt = std::getenv("PROBE_TOUCH"))
                {
                    const std::string s2(pt);
                    const auto comma = s2.find(',');
                    const float tx   = (float)std::atof(s2.substr(0, comma).c_str());
                    const float ty   = (float)std::atof(s2.substr(comma + 1).c_str());
                    const layout::LayoutPoint tp{tx, ty};  // LAYOUT top-left y-down: the walk's own space
                    UiScene* touchScene = target;
                    std::string took    = touchScene->handleTouchAt(tp);
                    if (took.empty() && _router != nullptr)
                    {
                        UiChrome& chrome = _router->host().chrome();
                        for (UiScene* alt : {chrome.header(), chrome.footer()})
                            if (alt != nullptr && alt != touchScene)
                            {
                                took = alt->handleTouchAt(tp);
                                if (!took.empty())
                                {
                                    touchScene = alt;
                                    break;
                                }
                            }
                    }
                    // the probe runs a COMPLETE click: `handleTouchAt` is the down phase only, and the release is
                    // where the trigger fires, so the probe goes through `handlePointerUp` like a real pointer.
                    touchScene->handlePointerUp(tp);
                    printf("PROBE_TOUCH: (%.0f,%.0f) -> %s\n", tx, ty,
                           took.empty() ? "(nothing consumed it)" : took.c_str());
                    fflush(stdout);
                }
            }
            // `PROBE_SWIPE` -- gesture instrument: down (x1,y1), `frames` moves, up (x2,y2) with EXPLICIT ms, all
            // LAYOUT top-left y-down. Format `x1,y1,x2,y2[,frames[,ms]]`, defaults 6 frames / 200 ms.
            static bool swipeParsed  = false;
            static bool swipeEnabled = false;
            static bool swipeActive  = false;
            static float sw[4]       = {0, 0, 0, 0};
            static int swipeSteps    = 6;
            static int swipeStart    = 0;
            static float swipeMs     = 200.0f;
            if (!swipeParsed)
            {
                swipeParsed = true;
                if (const char* env = std::getenv("PROBE_SWIPE"))
                {
                    std::vector<float> v;
                    const std::string sv(env);
                    std::size_t p = 0;
                    while (p <= sv.size())
                    {
                        const auto c          = sv.find(',', p);
                        const std::string tok = sv.substr(p, c == std::string::npos ? std::string::npos : c - p);
                        if (!tok.empty())
                            v.push_back((float)std::atof(tok.c_str()));
                        if (c == std::string::npos)
                            break;
                        p = c + 1;
                    }
                    if (v.size() >= 4)
                    {
                        sw[0] = v[0];
                        sw[1] = v[1];
                        sw[2] = v[2];
                        sw[3] = v[3];
                        if (v.size() >= 5)
                            swipeSteps = std::max(1, (int)v[4]);
                        if (v.size() >= 6)
                            swipeMs = v[5];
                        swipeEnabled = true;
                        printf("PROBE_SWIPE: (%.0f,%.0f) -> (%.0f,%.0f) over %d frame(s), %.0f ms\n", sw[0], sw[1],
                               sw[2], sw[3], swipeSteps, swipeMs);
                        fflush(stdout);
                    }
                    else
                        printf("PROBE_SWIPE: expected x1,y1,x2,y2[,frames[,ms]] -- got '%s' (ignored)\n", env);
                }
            }
            if (swipeEnabled)
            {
                if (!swipeActive && _frames == defFrame)
                {
                    swipeActive           = true;
                    swipeStart            = _frames;
                    const std::string tok = target->handleTouchAt(layout::LayoutPoint{sw[0], sw[1]});
                    printf("PROBE_SWIPE: down (%.0f,%.0f) -> %s\n", sw[0], sw[1],
                           tok.empty() ? "(nothing consumed it)" : tok.c_str());
                    fflush(stdout);
                }
                else if (swipeActive)
                {
                    const int step = _frames - swipeStart;
                    if (step >= 1 && step <= swipeSteps)
                    {
                        const float t = (float)step / (float)swipeSteps;  // interpolate the move stream
                        target->handlePointerMove(
                            layout::LayoutPoint{sw[0] + (sw[2] - sw[0]) * t, sw[1] + (sw[3] - sw[1]) * t});
                    }
                    else if (step > swipeSteps)
                    {
                        swipeActive = false;
                        target->handlePointerUp(layout::LayoutPoint{sw[2], sw[3]}, swipeMs);
                        printf("PROBE_SWIPE: up (%.0f,%.0f) after %d frame(s)\n", sw[2], sw[3], step);
                        fflush(stdout);
                    }
                }
            }
            // `PROBE_HOLD` -- press at (x,y) LAYOUT top-left y-down, hold `frames` updates with NO movement, then
            // release: the hold clock lives in `MainScene::update` (`BattleTouch::tick`). Default 30.
            static bool holdParsed  = false;
            static bool holdEnabled = false;
            static bool holdActive  = false;
            static float hx = 0.0f, hy = 0.0f;
            static int holdFrames = 30;
            static int holdStart  = 0;
            if (!holdParsed)
            {
                holdParsed = true;
                if (const char* env = std::getenv("PROBE_HOLD"))
                {
                    const std::string hv(env);
                    const auto c1 = hv.find(',');
                    const auto c2 = c1 == std::string::npos ? std::string::npos : hv.find(',', c1 + 1);
                    if (c1 != std::string::npos)
                    {
                        hx = (float)std::atof(hv.substr(0, c1).c_str());
                        hy = (float)std::atof(
                            hv.substr(c1 + 1, c2 == std::string::npos ? std::string::npos : c2 - c1 - 1).c_str());
                        if (c2 != std::string::npos)
                            holdFrames = std::max(1, std::atoi(hv.substr(c2 + 1).c_str()));
                        holdEnabled = true;
                        printf("PROBE_HOLD: (%.0f,%.0f) held for %d update(s)\n", hx, hy, holdFrames);
                        fflush(stdout);
                    }
                    else
                        printf("PROBE_HOLD: expected x,y[,frames] -- got '%s' (ignored)\n", env);
                }
            }
            if (holdEnabled)
            {
                if (!holdActive && _frames == defFrame)
                {
                    holdActive           = true;
                    holdStart            = _frames;
                    const std::string tk = target->handleTouchAt(layout::LayoutPoint{hx, hy});
                    printf("PROBE_HOLD: down (%.0f,%.0f) -> %s\n", hx, hy,
                           tk.empty() ? "(nothing consumed it)" : tk.c_str());
                    fflush(stdout);
                }
                else if (holdActive && _frames - holdStart >= holdFrames)
                {
                    holdActive = false;
                    target->handlePointerUp(layout::LayoutPoint{hx, hy});
                    printf("PROBE_HOLD: up (%.0f,%.0f) after %d update(s)\n", hx, hy, _frames - holdStart);
                    fflush(stdout);
                }
            }
        }
    }
    if (!liveMode() && _frames % captureEvery() == 0 && _capturesTaken < captureMax())
    {
        capture(_frames);
        _capturesTaken++;
    }

    // The unit-top route's screens are UiScreens under the rack, not `_ui`: PROBE_TOUCH drives them through
    // the route (the pushed unit menu takes the click while it is open).
    if (_router != nullptr)
        if (auto* rs = dynamic_cast<RouterScreen*>(_router->currentMutable()))
        {
            rs->tick();  // the deferred unit-menu close lands OUTSIDE the menu's own callback
            rs->probeTouchStep(_frames);
        }

    // The splash's headless clicks; then the advance gate. The client polls `getNumberOfRunningActions()`
    // (`StartupScene::updateEvent`), and a click short-circuits it (`skipSplash`).
    for (int f : _splashTouchFrames)
        if (f == _frames)
            skipSplash();
    if (_splashMode && _splashSprite && _splashSprite->getNumberOfRunningActions() == 0)
    {
        auto* done    = _splashSprite;
        _splashSprite = nullptr;
        done->removeFromParent();
        // Duration check: the sequence is seconds of real time, so at ~60 fps logo 1 lasts (0.5+1+2+1) = 270
        // frames and the others 240. A handful of frames means a delta swallowed the fade entirely.
        const int want = (_splashState == 0 ? 270 : (_splashImmediate ? 180 : 240));
        const int got  = _frames - _splashStartFrame;
        printf("SPLASH: [%d] finished after %d frame(s); recovered duration ~%d frames at 60fps%s\n", _splashState + 1,
               got, want, got < want / 4 ? "  <-- delta swallowed the fade" : "");
        fflush(stdout);
        startSplashLogo(_splashState + 1);
    }

    if (_frames >=
        maxFrames(_uiMode || _battleMode || _unitDetailMode || _titleMode || _splashMode || _resultFlow != nullptr))
    {
        printf("PROBE: advanced %d frames, exiting\n", _frames);
        fflush(stdout);
        _director->end();
    }
}

void MainScene::visit(AxRenderArg renderState, const ax::Mat4& parentTransform, uint32_t parentFlags)
{
    if (_manager)
        _manager->begin(renderState, _globalZOrder);
    // the battle layer's own EffectManager needs the same pass -- its `begin` is what runs
    // Effekseer's per-frame `Compute()`, without which every emitter it owns simulates and draws nothing.
    if (_battleEffects)
        _battleEffects->beginPass(renderState, _globalZOrder);
    // the isolation screen's A/B split view runs its own EffectManager on the same pass
    if (_fxAb != nullptr)
        _fxAb->beginPass(renderState, _globalZOrder);
    // The effect screen's own Effekseer manager runs the same render pass as the others (§2f).
    if (_router != nullptr)
        if (auto* rs = dynamic_cast<RouterScreen*>(_router->currentMutable()))
            rs->beginEffectPass(renderState, _globalZOrder);
    // the UI effect layers' managers (the result pages' top light)
    fx::UiEffectLayer::beginLivePass(renderState, _globalZOrder);
    Scene::visit(renderState, parentTransform, parentFlags);
    fx::UiEffectLayer::endLivePass(renderState, _globalZOrder);
    if (_router != nullptr)
        if (auto* rs = dynamic_cast<RouterScreen*>(_router->currentMutable()))
            rs->endEffectPass(renderState, _globalZOrder);
    if (_battleEffects)
        _battleEffects->endPass(renderState, _globalZOrder);
    if (_fxAb != nullptr)
        _fxAb->endPass(renderState, _globalZOrder);
    if (_manager)
        _manager->end(renderState, _globalZOrder);
}

// The hand-over. The client's `MissionEndScene` (10012) is art-less: request, pick the summary, build it. The host has
// no scene stack, so that step runs inline; no transition art is invented, because the client's draws none.
void MainScene::beginResultSequence()
{
    if (_resultFlow != nullptr || !_battleMode)
        return;
    _resultFlow          = std::make_unique<result::Flow>();
    result::Model& model = _resultFlow->model();
    model.reset();
    model.setMission(_battleInputs != nullptr ? _battleInputs->missionId : 0, 0, false, true);
    // The mission NAME is localised (`MST_MISSION_NAME_<id>`); the MST row's `G4L0YIB2` is the base/JP column.
    std::string missionName =
        _battleInputs != nullptr ? result::missionNameFromText(_battleInputs->missionId) : std::string();
    if (missionName.empty() && _battleInputs != nullptr)
        missionName = _battleInputs->missionName;
    model.setMissionName(missionName);
    // The party that fought, in deck order -- the unit-EXP cards fall back to it when the reply's instance ids are the
    // server's own (they usually are: a serve-side roster need not match this save).
    if (_battleInputs != nullptr)
    {
        std::vector<long long> party;
        for (const BattleUnitInput& u : _battleInputs->units)
            party.push_back(u.instanceId);
        model.setPartyInstances(std::move(party));
    }
    if (const char* replyPath = std::getenv("PROBE_REPLY"))
    {
        const std::string body      = FileUtils::getInstance()->getStringFromFile(replyPath);
        const result::ReplyStats st = result::parseReply(body, model);
        std::printf("HANDOVER: reply %s -- envelope=%d tokens=%d unitRows=%d credited=%d gil=%lld\n", replyPath,
                    st.hasEnvelope ? 1 : 0, st.tokens, st.unitRows, model.partyExpCredited(), model.gil());
    }
    else
    {
        // TEMPORARY STUB: a run with no PROBE_REPLY still hands over a COMPLETED mission, so the mission result
        // sequence and its objectives page land with real rows. Replace with the game state's mission when it exists.
        model.setMission(8991101, 0, false, true);
        model.setMissionName("Complete the quest");
        result::addChallenges(8991101, "89911010,89911013", model);
        // The party that FOUGHT, one level each, so the unit-EXP page builds: its gate is credited EXP / a moved
        // limit gauge / a trust delta, and with none the page self-skips. Same curve as the probe's fixture.
        if (_battleInputs != nullptr)
            for (const BattleUnitInput& u : _battleInputs->units)
            {
                if (u.instanceId == 0)
                    continue;
                const UnitView v = unitView(u.masterId, u.instanceId);
                if (!v.found)
                    continue;
                const int oneLevel = needUnitExpByUnitId(v.id, v.inst.lv + 1);
                result::UnitGain g;
                g.instanceId  = u.instanceId;
                g.unitId      = v.id;
                g.exp         = oneLevel > 0 ? oneLevel : 1;
                g.levelBefore = v.inst.lv;
                g.levelAfter  = v.inst.lv + (oneLevel > 0 && v.inst.lv < v.master.maxLv ? 1 : 0);
                if (g.levelAfter > g.levelBefore)
                {
                    UnitView after = v;
                    after.inst.lv  = g.levelAfter;
                    for (int k = 0; k < 6; ++k)
                        g.stats[k] = unitTotalStat(after, k);
                    g.hasStats = true;
                }
                g.limitAfter = v.inst.lbLv;
                model.addUnitGain(g);
            }
        std::printf(
            "HANDOVER: STUB mission 8991101 'Complete the quest' -- %zu objective(s), 2 just completed, "
            "%zu unit gain(s)\n",
            model.challenges().size(), model.unitGains().size());
    }
    if (_router == nullptr)
        return;
    SlotTransition spec;
    spec.slideWork      = false;
    spec.slideSubHeader = false;
    spec.fadeStep       = 0;
    spec.scrimFade      = 0.12f;
    _router->setTransition(spec);
    if (_input != nullptr)
        _input->setInitialized(true);
    std::unique_ptr<result::Page> page = _resultFlow->startOwned();
    if (!page)
    {
        std::printf("HANDOVER: form %s declares no page\n", _resultFlow->form().key);
        return;
    }
    result::Page* raw = page.get();
    raw->setNextAction([this] { _pendingResultAdvance = true; });
    if (!_router->changeScreenOwned(std::move(page), false))
    {
        std::printf("HANDOVER: router refused the result page (busy transition)\n");
        return;
    }
    if (_battleCanvasNode != nullptr)
    {
        setSceneInputRecursive(_battleCanvasNode, false);
        _battleCanvasNode->setVisible(false);
    }
    if (_battleInfoUi != nullptr)
    {
        _battleInfoUi->setInputEnabled(false);
        _battleInfoUi->setVisible(false);
    }
    if (_ui != nullptr)
        _ui->setInputEnabled(false);
    _resultPageRows = raw->rowsBuilt();
    std::printf("HANDOVER: form=%s page=%s rows=%d/%d -- the battle canvas is hidden, the page owns the screen\n",
                _resultFlow->form().key, _resultFlow->currentPageName(), raw->rowsBuilt(), raw->rowsAsked());
    std::fflush(stdout);
}
