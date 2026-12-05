// FxAbViewer -- the A/B viewer for one effect, on the isolation screen.
// Two arms of the SAME subject at the SAME point, ONE visible at a time: the client's own Bishamon runtime
// (`.bmb`) and the converted `.efkefc` through Effekseer. Fire one, freeze a frame, fire the other, judge --
// observational match is the ground truth, and a percentage cannot say whether the SHAPE is right.
// OURS entirely; the client has no such comparison surface. `PROBE_MODE=effect` only.
// Why SWAP, not a side-by-side split: the Bishamon guest pass's camera covers the WHOLE design, so two arms
// in one frame overprint. (Attempted; see the session log.)

#pragma once

#include <string>

#include "MainScene.h"  // the project umbrella, as every module takes it

class BmbEffectEmitter;
namespace efk
{
class Effect;
class EffectEmitter;
class EffectManager;
}  // namespace efk

class FxAbViewer : public ax::Node
{
public:
    /** Which arm is on screen. */
    enum class Arm
    {
        Bmb,
        Efk,
    };

    /**
     * Build the viewer. `designW`/`designH` are the design size; `subjectStem` names the pair
     * (`pre_convert/<stem>.bmb` + `converted/<stem>.efkefc`). Null when NEITHER arm resolves.
     */
    static FxAbViewer* create(float designW, float designH, const std::string& subjectStem);

    FxAbViewer()           = default;
    ~FxAbViewer() override = default;

    /** Advance the live arm. A no-op while paused. */
    void tick(float dtSeconds);
    /** The scene's render pass, so Effekseer's manager simulates. */
    void beginPass(AxRenderArg state, float globalZOrder);
    void endPass(AxRenderArg state, float globalZOrder);

    bool ok() const { return _ok; }

private:
    bool initViewer(float designW, float designH, const std::string& subjectStem);
    /** Put `arm` on screen, restarting it on frame 0 so a swap compares the same instant. */
    void show(Arm arm);
    /** Restart the live arm from frame 0 (R). */
    void restart();
    /** Advance the live arm exactly one frame, whatever the pause state (COMMA / PERIOD). */
    void stepFrame();
    /** Capture one frame to `PROBE_EFFECT`/tmp -- the headless A/B path. */
    void captureFrame();
    /** Bind the keys -- from onEnter(), like the vortex flow's, so the node is already in the scene and the
     *  listener gets a real scene-graph priority. A listener bound in init() never receives an event. */
    void onEnter() override;
    /** The live arm's name, for the log and the banner. */
    const char* armName() const { return _arm == Arm::Bmb ? "BMB (client runtime)" : "EFK (Effekseer)"; }
    /** Push the arm name + frame number to the banner, the one place that text is written. */
    void stampBanner();

    BmbEffectEmitter* _bmb           = nullptr;
    efk::EffectManager* _mgr         = nullptr;
    efk::EffectEmitter* _emit        = nullptr;
    efk::Effect* _effect             = nullptr;
    ax::Label* _banner               = nullptr;
    ax::EventListenerKeyboard* _keys = nullptr;  // bound in onEnter(), see the header
    std::string _stem;
    std::string _bmbPath;
    std::string _efkPath;
    float _designW = 640.0f;
    float _designH = 1136.0f;
    float _scale   = 1.0f;
    Arm _arm       = Arm::Bmb;
    bool _ok       = false;
    bool _paused   = false;
    bool _headless = false;
    bool _hasBmb   = false;
    bool _hasEfk   = false;
    int _frames    = 0;  // frames the live arm has advanced
};

/** The paired corpus roots (the same two `BattleEffects` uses), so the viewer and the log agree. */
std::string fxBmbRoot();
std::string fxEfkRoot();