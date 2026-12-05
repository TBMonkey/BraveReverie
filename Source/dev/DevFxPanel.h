// DevFxPanel -- the A/B viewer: one button per effect runtime, each firing the SAME subject on the same spot.
// Its own module because the battle UI must not carry a probe affordance, and it is a dev-only departure
// (`DEPARTURES.md` D-11), not a shipped screen. The schedule, the clock and both emitters are NOT here --
// `BattleEffects` owns them; this file only chooses the arm and calls one `playDevSubject`.
// OURS entirely: the two buttons, the placement, the subject choice. The client has no such trigger.

#pragma once

#include <string>

#include "MainScene.h"  // the project umbrella, as every module takes it

class BattleEffects;

class DevFxPanel : public ax::Node
{
public:
    /**
     * The two buttons at the bottom of the battle canvas (`designW` x `designH`, canvas-local). `subject`
     * is the shared stem: the `.bmb` under the pre-convert root and the `.efkefc` under the converted
     * one, so the two buttons are the same effect by construction. Null on a null canvas or effect layer.
     */
    static DevFxPanel* create(BattleEffects* fx,
                              ax::Node* canvas,
                              float designW,
                              float designH,
                              const std::string& subject);

    /** One button fired. `bmb` selects the client's own runtime; otherwise the converted `.efkefc`. */
    void play(bool bmb);

    const std::string& subject() const { return _subject; }
    /** Canvas-local spawn point of the pair; the log line carries it, so a run records where it looked. */
    ax::Vec2 spawnPoint() const { return _spawn; }

    /** Headless trigger (a probe / the log): 1 = BMB, 2 = EFK. */
    void fireByIndex(int index) { play(index == 1); }
    /** `PROBE_DEVFX_FIRE=<frame>:<arm>` -- fire one arm at that update (the capture harness's trigger). */
    void fireAtFrame(int spec) { _fireFrame = spec > 0 ? spec : 0; }
    /** Consume `_fireFrame` when the scene's update reaches it; call once per frame from the scene. */
    void tickFire();
    /** Swap to the other arm, re-firing the same subject from its frame 0. `TAB` -- the A/B comparison key. */
    void swapArm();

private:
    bool initPanel(BattleEffects* fx, ax::Node* canvas, float designW, float designH, const std::string& subject);
    /** The current subject's two files, as a log line (which one is MISSING is the useful half). */
    void reportSubject() const;
    /** 0 = no button, 1 = BMB, 2 = EFK. */
    int hitTest(const ax::Vec2& canvasLocal) const;

    BattleEffects* _fx = nullptr;
    ax::Node* _canvas  = nullptr;
    std::string _subject;
    ax::Vec2 _spawn;
    int _pressed   = 0;  // the arm held by the current press (0 = none)
    int _fireFrame = 0;  // `PROBE_DEVFX_FIRE` as <frame>*1000+<arm>; 0 = never
    int _frames    = 0;  // updates this panel has seen (the headless fire's clock)
    int _liveArm   = 0;  // the arm last fired (0 = none, 1 = BMB, 2 = EFK) -- what TAB swaps from
};

/** The subject's file on one arm -- "" when it is absent. `bmb` picks the pre-convert root, else converted. */
std::string devFxSubjectPath(const std::string& stem, bool bmb);