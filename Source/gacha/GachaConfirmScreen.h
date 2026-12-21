// GachaConfirmScreen -- the gacha confirm screen (client GachaConfirmScene, NO client scene id) for the
// Pilot C Stage 5 wave 2 slice. Contract: docs/gacha_pull.md §2e.1 (locked public API) + §2b (P0 confirm
// lock: default GameScene ground, sub-header slot 101 y=151 with the banner name + Back -2000, shared
// footer, the confirm CSV anchored at detail's `gacha_conf_offset` row (x, y-150), the window rows, the
// ONE confirm button id 0x2c, judgeExe's box-limit / friend-point refusals). The PUBLIC API below is
// locked; the private tail is implementation state only. Deferred (§2e): multi / pay / step-up / exchange.
// gacha-polish: pushScene(confirm, false) is a MODAL over Detail -- setOverlay(true) adds only its own nodes.

#pragma once

#include "core/UiScreenRouter.h"
#include "gacha/GachaData.h"

#include <functional>
#include <string>
#include <vector>

class UiScene;

class GachaConfirmScreen : public UiScreen
{
public:
    explicit GachaConfirmScreen(gacha::GachaBannerRow row);
    std::function<void()> onBack;                       // Back -2000 -> backScene
    std::function<void(int)> onConfirm;                 // button 0x2c after judgeExe passes
    std::function<void(const std::string&)> onRefused;  // judgeExe refusal reason
    const char* debugName() const override { return "gacha-confirm"; }
    int sceneId() const override { return 0; }  // no client scene id; host probe-local
    void build(UiSlotHost& host) override;
    void teardown(UiSlotHost& host) override;
    void setInputEnabled(bool on) override;
    UiScene* ui() const { return _ui; }
    // gacha-polish (additive): the modal arm -- set before build(); the screen adds only its own rows
    // above the live Detail and removes only those on teardown.
    void setOverlay(bool on) { _overlay = on; }
    UiScene* confirmSub() const { return _sub; }  // the overlay's replica sub-header (Back affordance)

private:
    UiScene* _ui      = nullptr;
    UiScene* _sub     = nullptr;  // legacy sub-header (banner name + Back): slot 101 route / slot 3 overlay
    ax::Node* _moogle = nullptr;  // the staged SS5 moogle over the gacha_conf_mog row (lost mog_rare.png)
    // gacha-polish: this screen's setMask dim keys (one per band); teardown removes only these.
    std::vector<std::string> _maskKeys;
    gacha::GachaBannerRow _row;
    bool _overlay = false;  // pushScene(confirm, false) modal over Detail (gacha-polish)

    void onActivateRow(const std::string& row);
    void buildMoogle();
    void buildSystemWindow();  // gacha-polish: §2b setLayout's windowR.png 9-slice panel behind the rows
    void buildCostWidget();    // currency matrix §3.1: icon+price over the confirm button rect, by cost kind
    bool judgeExe();           // §2b 0x2132000 order: box limit first, then the §3.1 cost matrix
};