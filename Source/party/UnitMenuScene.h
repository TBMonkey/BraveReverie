// UnitMenuScene -- the filled-slot submenu (the client pushes it from UnitTopScene::onSelectedUnit 0x26e89d8):
// dark mask + the clicked slot's card + the menu CSV's buttons + the status panel's six totals. Not modelled:
// LeaderSkill data, EXP/EX/NV rows, magic levels, the change/equip/powerup/classup routes -- named where they fire.

#pragma once

#include "core/UiPlacement.h"  // layout:: value types (the stand rect crosses this seam)
#include "core/UiScreenRouter.h"
#include "unit/UnitView.h"

#include <functional>

class UiScene;

class UnitMenuScreen : public UiScreen
{
public:
    UnitMenuScreen(int slot, UnitView view, bool leader, layout::LayoutRect standRect, int deckNo);
    // The client's `backScene` 0x26aa96c (cancel SE + pop); the owner wires this to its close sequence.
    std::function<void()> onClose;
    // A detail trigger fired (status panel / leader frame / the current card, `touchEnded` 0x26a9840):
    // the owner requests the push; the build itself is deferred to its tick().
    std::function<void()> onOpenDetail;

    const char* debugName() const override { return "unit-menu"; }
    void build(UiSlotHost& host) override;
    void teardown(UiSlotHost& host) override;
    // The close delay's input gate: blocks/restores the menu's ui AND sub-header together.
    void setInputGated(bool gated);
    // The menu page, for the probe's click drive (null before build / after teardown).
    UiScene* ui() const { return _ui; }

private:
    UiScene* _ui  = nullptr;
    UiScene* _sub = nullptr;  // the UNIT_MENU sub-header on the shared slot; removed at teardown
    UnitView _view;
    int _slot    = -1;
    int _deckNo  = -1;
    bool _leader = false;
    layout::LayoutRect _standRect;
};
