// GachaEffectScreen -- the gacha effect screen (client GachaEffectScene 703), Pilot C Stage 5 wave 3.
// Contract docs/gacha_pull.md: PUBLIC API locked (§2f.1); the sequence and the tap gates are §2a (P1
// lock); idiomatic host UI (UiScene + the staged .efkefc through the Effekseer renderer), NOT a literal
// initialize/playAnime transcription. BMB is never staged; the System SE cues are wired (§2a: start 33,
// tap 64, fade/stop); movies and the VC arm are named gaps/deferrals. Not modelled: the notice scene
// (the error line stands in), reroll, multi, step-up.

#pragma once

#include "core/UiScreenRouter.h"

#include <functional>
#include <string>
#include <vector>

class UiScene;
namespace efk
{
class EffectManager;
class EffectEmitter;
}  // namespace efk

struct GachaEffectParams
{
    int gachaId     = 1;
    int patternId   = 1;
    int resultCount = 1;
    bool isGetUnit  = true;
};

class GachaEffectScreen : public UiScreen
{
public:
    explicit GachaEffectScreen(GachaEffectParams params);
    std::function<void()> onFinished;  // sequence exhausted -> result tail (detail/700 sub-router)
    std::function<void()> onUnitGet;   // decision A: isGetUnit && resultCount==1 -> UnitGetScreen
    const char* debugName() const override { return "gacha-effect"; }
    int sceneId() const override { return 703; }
    void build(UiSlotHost& host) override;
    void teardown(UiSlotHost& host) override;
    void setInputEnabled(bool on) override;
    UiScene* ui() const { return _ui; }
    // Additive host hooks (beyond the locked API): the route drives the sequence clock and the
    // manager's render pass per frame, from MainScene::update / MainScene::visit.
    void tick(float dt);
    void beginPass(const ax::SceneRenderState& state, float globalZOrder);
    void endPass(const ax::SceneRenderState& state, float globalZOrder);

private:
    struct Block
    {
        int blockId = 0;
        std::string stem;
        int playType                = 0;
        int skipType                = 0;
        int seId                    = 0;
        efk::EffectEmitter* emitter = nullptr;  // child of _ui; one-shot, never removed on stop
    };
    GachaEffectParams _params;
    UiScene* _ui            = nullptr;
    efk::EffectManager* _fx = nullptr;  // owned (ref 1 from create); released in teardown
    std::vector<Block> _blocks;
    int _idx       = 0;  // the current block (the client's +0x600)
    bool _finished = false;

    void onActivateRow(const std::string& row);
    void loadBlocks();
    void playBlock(int idx);
    bool setNextAnime();
    void finish();
    // The effect SE track (§2a): the client's single SE channel -- the start cue plays at sequence start,
    // a tap on the first block fades it out (500 ms, tick), a later tap stops it and plays cue 64.
    int _seId       = -1;    // the tracked AudioEngine id (-1 = none)
    int _seFadeId   = -1;    // the id a pending fade-out belongs to
    float _seFadeMs = 0.0f;  // remaining fade-out ms (onTap index 0 -> fadeOutSe(500))
    void playSequenceSe();   // the first entry's System SE (playAnime 0x21255dc)
    void stopSe();           // stop the tracked effect SE (single-channel semantics)
    void fadeOutSe(float ms);
    void tickSeFade(float dt);
};
