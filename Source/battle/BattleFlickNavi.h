// BattleFlickNavi -- the battle screen's long-press command overlay (the "flick navi"), recovered from
// `MissionBattleManager`: built once in `initializeChild`, driven per frame in `updateFlickNavi` 0x1b01b4c; the four
// buttons and the star show while the hold flag `[+0x398]` is set. The anchor is the acting unit's tile
// `unit_panel<slot>`, centred (`getX()+getWidth()/2`, `getY()+getHeight()/2`, 0x1b01d7c..0x1b01d9c), then nudged
// `pos < 3 ? cx + 16 : cx - 16` (toward the screen centre) and `pos == 2 || pos == 5 ? cy - 32 : cy` in the client's
// y-DOWN space (+32 here); `battle_flick_bg.png` (208x208) is centred there; the four 128x128 icons put their NEAR
// EDGE 52 px from that point (attack above, ability right, defense below, item left), each centre 116 px out
// (`SpriteButton::updatePositionEff` 0x1f321cc / `updatePosition` 0x1f322b0).
#pragma once

#include "MainScene.h"  // the Axmol umbrella + the AX_PROBE_LINE selection (the project convention)

class BattleFlickNavi : public ax::Node
{
public:
    static BattleFlickNavi* create();
    bool init() override;
    // Place for a party slot (1..6). `tile` is the tile's rect in the battle canvas' local space (y-up).
    void show(const ax::Rect& tile, int slot);
    void hide();

private:
    ax::Sprite* _bg      = nullptr;
    ax::Sprite* _attack  = nullptr;
    ax::Sprite* _ability = nullptr;
    ax::Sprite* _defense = nullptr;
    ax::Sprite* _item    = nullptr;
    // up, down, left, right -- the dead-in-9.0.0 chevrons, drawn by choice.
    ax::Sprite* _arrow[4] = {nullptr, nullptr, nullptr, nullptr};
};
