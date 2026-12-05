#pragma once

// EdgeAnimePlayer -- a host player for the game's unit/monster sprite animation, a `[FFBEWW]` format recovered from
// libgame.so (`docs/analysis/FFBE_EDGEANIME_FORMAT.md`): per unit id, `unit_anime_<id>.png` (atlas),
// `unit_cgg_<id>.csv` (poses), `unit_<action>_cgs_<id>.csv` (frames). Assets are READ-ONLY, by absolute path.

#include "MainScene.h"

#include <string>
#include <vector>

class EdgeAnimePlayer : public ax::Node
{
public:
    static EdgeAnimePlayer* create(int unitId, const std::string& action, const std::string& dir = std::string());
    bool initWith(int unitId, const std::string& action, const std::string& dir = std::string());

    // The VISION-CARD anime: same format, different naming and no action token -- `vc_vignette_anime_<id>.png` ·
    // `vc_cgg_<id>.csv` · `vc_cgs_<id>.csv` (`getVisionCardAnime` 0x1a1e7bc; one CGS, id 0: `addCgs` 0x1a1eba8,
    // `setActiveCgs` 0x1a1ebb8). The unit prefix scheme cannot compose those, so this factory names them itself.
    static EdgeAnimePlayer* createVisionCard(int vcId, const std::string& dir);
    bool initWithVisionCard(int vcId, const std::string& dir);

    void update(float delta) override;  // frame-locked: one tick per update (see the doc's timing model)

    bool loaded() const { return !_frames.empty() && !_groups.empty(); }
    int frameIndex() const { return _idx; }
    int frameCount() const { return (int)_frames.size(); }
    int groupCount() const { return (int)_groups.size(); }
    const std::string& dir() const { return _dir; }

    // ---- the client's CGS registry ---- it keeps every action's frames in a `cgsId -> EdgeAnimeCgs` dictionary
    // (`addCgs` 0x1ee7644) and switches the active one (`setActiveCgs` 0x1ee76f4); each CGS carries its `afterMode`
    // (`setAfterMode` 0x1eeb0b8) and `nextCgsId` (`setNextCgsID` 0x1eeb0c8). The action id IS the cgs id.
    bool addAction(const std::string& action, int cgsId, int afterMode = 0, int nextCgsId = 0);
    bool hasAction(int cgsId) const;
    bool activateAction(int cgsId);
    /**
     * `BattleUnit::changeAnime` 0x1bba3ec re-issues `setActiveCgs` even when the id is already active -- only the
     * `setAnimeSlow(1.0)` in front of it is gated. `activateAction` guards the same-id case, so a replay needs this
     * entry point: restart the active CGS from frame 0.
     */
    bool restartAction(int cgsId);
    /**
     * A one-shot CGS has run past its last frame -- afterMode 1 (hold last), 3 (stop) or mode 4's stop-without-chain;
     * cleared by every activation. The battle actor layer reads it to return a unit to its idle CGS (staged, see
     * `BattleActors`). A looping CGS (mode 0/2) never reports finished.
     */
    bool oneShotFinished() const { return _finished; }
    /** `EdgeAnime::pauseAnime` -- freeze the FRAME ADVANCE (the death overlay still fades/tints: the client's
     *  `deadFadeoutBoss` pauses the anime and runs the tint/fade on the render-texture copies). */
    void setPaused(bool p) { _paused = p; }
    // `EdgeAnime::setAnimeCounter` (`0x1ee91ec`) pre-loads the frame-advance accumulator with N ticks --
    // the client's per-unit phase stagger (`HomeScene::setUnitDot`: `getRandomEii(0, 10)`).
    void setAnimeCounter(int ticks);
    const std::string& activeAction() const { return _activeAction; }
    int activeCgsId() const { return _activeCgs; }  // the client's `EdgeAnime::getActiveCgsID` (0x1380030)

    /**
     * `EdgeAnime::getSize(1)` -- the union bounding box of the ACTIVE CGS sheet, which `getAnimeHeight` 0x1ba99d0
     * returns. Not a cached getter (0x1ee8bb0 takes the sheet from `+0x328` for the key): it walks every part of
     * every frame. Per-unit AND per-animation (a constant WILL drift), and O(frames × parts); see `unit_display.md`.
     */
    ax::Vec2 animeSize() const;
    /** The drawn body's bounds RELATIVE TO THE NODE, in canvas units and already scaled: x = minX*s,
     *  y = -maxY*s (the body hangs above the node), w/h = the data box. `animeSize()` alone cannot give this. */
    ax::Rect drawnBounds() const;

    // ---- the ENEMY DEATH is a FADE, not a sheet ---- `MonsterUnit::deadFadeOut` 0x1b6a6b0 (`BattleUnit`'s is a bare
    // `ret`): `deadFadeoutNormal(int,int,float)` 0x1b6a758 fades out a tinted RGB(183,45,214) COPY; `deadFadeoutBoss`
    // 0x1b6ad2c shakes and tints RED. The overlay lives HERE as a factor applied at build time -- see `fadeTo`.
    void fadeTo(float seconds, float alpha);           // 0..1; `seconds <= 0` applies at once
    void tintTo(float seconds, const ax::Color32& c);  // the client's `EdgeAnime::setColor`, tweened

private:
    struct Part
    {
        float posX = 0, posY = 0;
        int flip = 0, blend = 0, opacity = 100, rotate = 0;
        float imgX = 0, imgY = 0, imgW = 0, imgH = 0;
        int pageIdx = 0;
    };
    struct Group
    {
        std::vector<Part> parts;
    };
    struct Frame
    {
        int cggIndex = 0;
        float posX = 0, posY = 0;
        int delay = 1;
    };
    // One registered action. `frames` is the active copy's source; `_frames` below is the active set.
    struct Cgs
    {
        std::string action;
        int id        = 0;
        int afterMode = 0;  // 0 loop · 1 hold last · 2 chain · 3 stop · 4 repeat `playCount`
        int nextCgsId = 0;
        int playCount = 0;  // mode 4 only (the client's virtual `+0x10` count)
        std::vector<Frame> frames;
    };

    std::vector<Group> _groups;
    std::vector<Frame> _frames;
    ax::Texture2D* _atlas = nullptr;

    std::string _dir;
    std::string _prefix;  // `unit` (player units) or `monster` (monsters), auto-detected from the files
    int _unitId    = 0;
    int _idx       = 0;
    float _counter = 0;
    int _built     = -1;     // frame index currently instantiated (-1 = none)
    float _ySign   = -1.0f;  // layout y: see the doc §10.2 -- negated puts the unit upright on screen
    float _speed   = 1.0f;   // EdgeAnime::setAnimeSlow; 1.0 = authoring rate
    // The death-fade overlay (see the API above) -- applied in `buildFrame`, advanced in `update`.
    float _overlayAlpha = 1.0f;
    ax::Color32 _overlayTint{255, 255, 255};
    float _fadeDur = 0.0f, _fadeElapsed = 0.0f, _fadeFrom = 1.0f, _fadeTarget = 1.0f;
    float _tintDur = 0.0f, _tintElapsed = 0.0f;
    ax::Color32 _tintFrom{255, 255, 255};
    ax::Color32 _tintToColor{255, 255, 255};

    std::vector<Cgs> _cgss;     // the client's `+0x328` dictionary, as a list keyed by `id`
    int _activeCgs    = 0;      // client `+0x398`
    int _lastValidCgs = 0;      // client `+0x3f0` (the mode-2 fallback)
    bool _stopped     = false;  // mode 3 (the client clears its active byte `+0x365`)
    bool _paused      = false;  // `EdgeAnime::pauseAnime` -- the frame clock holds, the overlay still runs
    bool _finished    = false;  // a one-shot CGS held/stopped at its end (see `oneShotFinished`)
    int _plays        = 0;      // mode 4's completed plays
    std::string _activeAction;

    // ---- the parse-once caches ---- the same CGG/CGS file is parsed ONCE per process and later players copy the
    // immutable result. `hit` reports which path ran; `PROBE_ANIME_STATS=1` prints the cumulative counters -- the A/B's
    // metric. The pixels must not move (`unit_display.md` §7: byte-identical captures plus a metric delta).
    static const std::vector<Group>& cachedGroups(const std::string& path, bool& hit);
    static const std::vector<Frame>& cachedFrames(const std::string& path, bool& hit);

    void buildFrame();
    void advanceCgs();
    const Cgs* activeCgs() const;
    // Register one CGS from an EXPLICIT file (the unit path composes the name, the VC path does not).
    bool registerCgs(int cgsId, const std::string& action, int afterMode, int nextCgsId, const std::string& file);
};
