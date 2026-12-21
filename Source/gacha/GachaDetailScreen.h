// GachaDetailScreen -- the gacha detail screen (client GachaDetailScene, NO client scene id) for the
// Pilot C Stage 5 wave 1 slice. Contract: docs/gacha_pull.md §2d.1 (locked public API) + §2b (P0 detail
// lock: default GameScene ground, sub-header slot 101 y=151 with the banner name, shared footer, the
// detail rows, the ONE banner-1 summon button id 0xa, back -2000, rate 0x1a). The PUBLIC API below is
// LOCKED; the private tail is implementation state only. The step-up / multi / reroll / pay / ticket
// arms stay deferred (§2b), and lost frames are substituted, never reported missing (§2d).
// Stage 6 (§2i): the cost widget on the summon button + the 0xa unit-box guard.

#pragma once

#include "core/UiScreenRouter.h"
#include "gacha/GachaData.h"

#include <functional>
#include <string>

class UiScene;

class GachaDetailScreen : public UiScreen
{
public:
    explicit GachaDetailScreen(gacha::GachaBannerRow row);
    std::function<void()> onBack;             // Back -2000 -> closeScene
    std::function<void(int)> onSingleSummon;  // button 0xa after the unit-box guard
    const char* debugName() const override { return "gacha-detail"; }
    int sceneId() const override { return 0; }  // no client scene id; host probe-local
    void build(UiSlotHost& host) override;
    void teardown(UiSlotHost& host) override;
    void setInputEnabled(bool on) override;
    UiScene* ui() const { return _ui; }
    // gacha-polish (additive): the legacy sub-header (Back affordance), exposed so the probe driver
    // can try it first, as the confirm overlay's replica sub-header is.
    UiScene* detailSub() const { return _sub; }

private:
    UiScene* _ui      = nullptr;
    UiScene* _sub     = nullptr;  // legacy sub-header (banner name + Back) on slot 101
    ax::Node* _moogle = nullptr;  // the staged SS5 moogle over the gacha_mog row (lost mog_rare.png)
    gacha::GachaBannerRow _row;

    void onActivateRow(const std::string& row);
    void buildMoogle();
    void buildCostWidget();  // currency matrix §3.1: icon+price over the summon button rect + ticket-info held
};