// BattleAbilityMenu.h -- the RIGHT flick's ability menu, the sibling of BattleItemMenu, built the same way. The client
// pushes `BattleAbilityMenuScene` (`pushAbilityMenuScene` 0x1e44540) and slides with the same
// `slideMenuLayerLeft/Right` pair (`playSystemSe(3)`); the rest position is one screen width LEFT
// (`resetMenuLayerPosition` 0x1b42ce0), so it opens by moving RIGHT. Layout `layout_battle_magic_menu.csv` (23 rows):
// `magic_menu_panel1..6` (2 columns x 3 rows of 306x108), the per-entry `magic_icon`/`magic_name`/`magic_mp`, the
// scroll pair and the unit-status/shift/target controls. Row order (`setSkillData` 0x200d1d8): limit burst,
// overdrive, beast, magic, specials. Affordability greys are the client's (S-2); still not drawn: the other greys,
// the scroll (S-3), TTF not bitmap numbers (S-7), the missing rows (S-6).

#pragma once

#include "MainScene.h"  // the Axmol umbrella + the AX_PROBE_LINE selection (the project convention)

#include <functional>
#include <string>
#include <vector>

class UiScene;

class BattleAbilityMenu : public ax::Node
{
public:
    /** Build from the ability menu's own layout, closed one screen width to the LEFT (the client's rest). */
    static BattleAbilityMenu* create(float designW);
    /** Releases the pressed-row overlay we retain (the client retains its shared sprite too, `Ref::retain` at
     *  0x200cc10) -- it can be parentless or attached to a row, so it does not reliably die with this tree. */
    ~BattleAbilityMenu() override;

    /** The 1-based party slot and unit whose list is shown, plus the state for the affordability gate; rebuilds the
     *  rows. The slot is CARRIED on the pick and the commit: the client's scene knows its own unit, and a caller-side
     *  "current slot" went stale and painted another unit's icon. `mp`/`lbp`/`lbpMax` < 0 = "unknown" (row enabled). */
    void setUnit(int slot, int unitId, int mp = -1, int lbp = -1, int lbpMax = -1);

    /** Slide in (`MoveBy(+designW, 0.1 s)` + the slide SE) and report when the move has finished. */
    void open(const std::function<void()>& onOpened);
    /** Slide back out (the return button or the return drag) and report when finished. */
    void close(const std::function<void()>& onClosed);
    bool isOpen() const { return _open; }

    void setOnClosed(const std::function<void()>& f) { _onClosed = f; }

    /**
     * The menu's own UiScene -- the top screen while it is open. Exposed so the input probe can drive the
     * menu's cells through the same walk a click uses (the probe sends its press to the top screen, exactly
     * as a real one is dispatched to the pushed scene).
     */
    UiScene* uiScene() const { return _menu; }
    /**
     * One entry row was picked: `reserveCmd` is the client's own value for the row's kind (6 LB, 2 magic, 3 special --
     * `reserveLimitBurstAction` 0x1c2e0f4 / `reserveMagicAction` 0x1c2ce50 / `reserveSpecialAction` 0x1c2cfc4) and
     * `changeReadyAnime` 0x1bba56c turns it into the charging pose. `skillId` is the row's own id (0 on the LB row).
     */
    void setOnPick(const std::function<void(int slot, int reserveCmd, int skillId, const std::string& name)>& f)
    {
        _onPick = f;
    }

    /**
     * The reserve response, at the client's own moment: the pick plays only the press SE (system cue 0) and the flash,
     * while the reserve command, tile icon, halo, cue 86 and pose run when the action is RESERVED (`callBackMagicMenu`
     * 0x1e44680). It fires at a COMMIT's slide-out end, never on a cancel (`backScene`, `+0x658` clear).
     */
    void setOnCommit(const std::function<void(int slot, int reserveCmd, int skillId)>& f) { _onCommit = f; }

    /** The return button's own row name, so a caller can log or test it. */
    static const char* returnRow() { return "magic_menu_return"; }

private:
    bool build(float designW);
    void rebuildRows();
    // The return button's own slide (it is not part of the panel's swipe -- see the definition).
    void slideReturnButton(float sign);
    // The pressed-row flash (BT-036): ONE shared overlay sprite (`scene+0x6d8`, from `button_item1.png`) that
    // `playPanelTouchAnime` 0x2013ffc re-points at the row's `<base>2.png`, places, shows and fades via
    // `playPanelAnime` 0x1b400d8. The row's own sprite is never swapped -- `slot` indexes `_rowPanels`.
    void playPickFlash(int slot, int reserveCmd);
    // The auto-slide-back (BT-037) at the client's own beat: the flash holds for `GameScene::pushScene`'s own
    // +0x458 delay (0.1 s), after which the client's target scene calls `slideInUnitPanelLayer` 0x1b439cc. The
    // host stages the target step out, so the close IS that slide-back.
    void closeAfterPick();

    // The runtime entry rows, one per built cell: the client builds its cells in the scene's own loop, so no layout
    // row names them; the menu registers the six authored panel rects as NON-layout touch targets so a press gets
    // the shared tap-distance rules, and this vector is what a picked slot resolves to.
    struct PickRow
    {
        int reserveCmd = 0;  // the client's reserved command for this row's kind (6 limit / 2 magic / 3 special)
        std::string name;
        int id = 0;  // the row's magic/ability id -- 0 on the limit-burst row (its record is the unit's own)
    };
    std::vector<PickRow> _pickRows;
    // One per `_pickRows` slot: the built row panel, so the flash can copy the row's OWN position (the client
    // does the same from `ItemFrameBase::getFrameSprite`). Null = that row did not build.
    std::vector<ax::Sprite*> _rowPanels;
    // Per-slot icon and reason-overlay sprites, so the enable pass can tint the icon and place the overlay at the
    // ICON's own position (the client copies the icon's position -- `setDisableReasonSprite` 0x20351a0 takes no
    // coords).
    std::vector<ax::Sprite*> _rowIcons;
    std::vector<ax::Sprite*> _rowReasons;
    std::vector<int> _rowCode;  // 0 = enabled; otherwise the reason code the row would draw
    int _slot = 0;              // the 1-based party slot this menu was built for
    // The acting unit's affordability state; -1 = not supplied, which disables the gate rather than guessing.
    int _mp = -1, _lbp = -1, _lbpMax = -1;
    // Grey the row and draw its reason, or restore it. Codes without art (0, 6, 13-16, 18-50, 54-60) draw nothing.
    void applyRowEnable(std::size_t slot, int code);
    // The shared pressed-row overlay (the client's `scene+0x6d8`): created in `build()` as the client creates it
    // in `initialize`, hidden, reused, and left at opacity 0 after each flash.
    ax::Sprite* _flash = nullptr;
    // The pick the CURRENT slide-out would commit. Set by a pick; cleared by the two cancel paths (the return
    // button and the return flick) -- the client's `backScene` with `+0x658` clear restores instead of reserving.
    bool _pickPending = false;
    int _pendingCmd   = 0;
    int _pendingId    = 0;
    std::function<void(int slot, int reserveCmd, int skillId)> _onCommit;
    std::function<void(int slot, int reserveCmd, int skillId, const std::string& name)> _onPick;
    // The return-drag tracker: Down records the x, a Move past the threshold fires, an Up only resets.
    bool _dragTracking = false;
    float _dragFromX   = 0.0f;

    UiScene* _menu        = nullptr;
    ax::Node* _returnNode = nullptr;  // the `magic_menu_return` sprite, counter-animated with the panel
    float _returnHomeX    = 0.0f;     // its authored local x -- the anchor both halves move from
    ax::Node* _rows       = nullptr;  // every per-entry node this module creates, so a rebuild is clean
    bool _open            = false;
    float _w              = 0.0f;
    int _unitId           = 0;
    int _built            = 0;  // rows created by the last rebuild (for the log line)
    std::function<void()> _onClosed;
};
