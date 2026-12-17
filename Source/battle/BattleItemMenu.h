// BattleItemMenu -- the LEFT flick's menu, from the client's own code path. The flick pushes a SCENE:
// `BattleScene::pushItemMenuScene` 0x1e44498 constructs `BattleItemMenuScene` 0x1358640 and calls `setParams`;
// the RIGHT flick's sibling is `BattleAbilityMenuScene` 0x1378890, so left/right are two scenes of one shape.
// The transition is a layer slide (`slideInItemMenuLayer` 0x1b43948 -> `slideMenuLayerLeft` 0x1b42f30 /
// `slideMenuLayerRight` 0x1b4344c): `Sequence(MoveBy(0.1 s, (-screenWidth, 0)))` + `playSystemSe(3)` (cue 3 =
// `se_menu_reel_slide_1`), the menu's own layer starting one screen width right of the closed state.
// Layout: `layout_battle_item_menu.csv`; the per-entry templates are POSITION sources, not rows to draw.
// Ours: the empty state hides the template rows (the client builds none at zero items; `getText("ITEM_NOTHING")`).
#pragma once

#include "MainScene.h"     // the Axmol umbrella + the AX_PROBE_LINE selection (the project convention)
#include "BattleInputs.h"  // the handover record's bag rows -- the menu draws the save, never itself

#include <functional>
#include <string>

class UiScene;

class BattleItemMenu : public ax::Node
{
public:
    /**
     * Build the menu from its own layout, positioned one screen width to the right (the client's closed
     * state). Returns null, having said why, when the layout or a frame it needs does not resolve.
     */
    static BattleItemMenu* create(float designW, const std::vector<BattleItemInput>& bag);

    /** Slide in (`MoveBy(-designW, 0.1 s)` + the slide SE) and report when the move has finished. */
    void open(const std::function<void()>& onOpened);
    /** Slide back out and report when finished. Fired by the menu's own return button. */
    void close(const std::function<void()>& onClosed);
    bool isOpen() const { return _open; }

    /**
     * Called after the return button has slid the menu back out, so the caller can restore the battle UI's
     * own layers (the same `MoveBy(+screenWidth)` the client's `slideMenuLayerRight` applies).
     */
    void setOnClosed(const std::function<void()>& f) { _onClosed = f; }

    /** The return button's own row name, so a caller can log or test it. */
    static const char* returnRow() { return "item_menu_return"; }
    /** The menu's own UiScene -- the top screen while it is open (shared-surface direct target). */
    UiScene* uiScene() const { return _menu; }
    // The return button's own (asymmetric) slide -- see the definition in the .cpp.
    void slideReturnButton(float sign);

private:
    bool build(float designW, const std::vector<BattleItemInput>& bag);
    ax::Node* _returnNode = nullptr;  // `item_menu_return`, counter-animated with the panel
    float _returnHomeX    = 0.0f;
    UiScene* _menu        = nullptr;
    bool _open            = false;
    float _w              = 0.0f;
    std::function<void()> _onClosed;
};
