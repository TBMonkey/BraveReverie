// UiEffectLayer -- a looping Effekseer effect attached to one UI layer (the client's
// `BishamonDataList::addAnime` on a screen): owns the EffectManager/EffectEmitter for one converted
// `.efkefc`, with a process-wide live list so the scene ticks and renders every live layer. The result
// pages' top light is the first caller (`ResultBaseScene::setGradation` 0x2440230 -> `UI_bg_home_filter.bmb`).
#pragma once

#include <string>
#include <vector>

#include "axmol/axmol.h"

namespace efk
{
class EffectManager;
class EffectEmitter;
}  // namespace efk

namespace fx
{
class UiEffectLayer
{
public:
    /** Build the effect at `efkLogical` (a `res::path` logical name), positioned at `pos` (design pixels, y-up)
     *  with uniform `scale`, attached to `layer` (the slot node). Null and logged on failure; the caller owns it. */
    static UiEffectLayer* create(const std::string& efkLogical,
                                 ax::Node* layer,
                                 const ax::Vec2& pos,
                                 float scale,
                                 const ax::Size& designSize);

    ~UiEffectLayer();

    void tick(float dtSeconds);
    void beginPass(const ax::SceneRenderState& state, float globalZOrder);
    void endPass(const ax::SceneRenderState& state, float globalZOrder);

    /** Every live layer: MainScene's update and visit drive them (probe and live paths share the list). */
    static void tickLive(float dtSeconds);
    static void beginLivePass(const ax::SceneRenderState& state, float globalZOrder);
    static void endLivePass(const ax::SceneRenderState& state, float globalZOrder);

private:
    UiEffectLayer() = default;
    bool init(const std::string& efkLogical,
              ax::Node* layer,
              const ax::Vec2& pos,
              float scale,
              const ax::Size& designSize);

    efk::EffectEmitter* _emitter = nullptr;
};
}  // namespace fx
