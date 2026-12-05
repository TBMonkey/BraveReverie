// BattleTouch -- the battle screen's own touch rule, recovered from the client. NOT the generic gesture layer
// (`UiScene`'s): `BattleScene` never uses `BaseScene::onSwipe`; every touch goes to the manager (`touchBegan`
// 0x1e43d08 / `touchMoved` 0x1e43e28 / `touchEnded` 0x1e43e44 -> `BattleManager::touch*`).
// Why its own module: the rule is the battle scene's, not the shared layer's, and it is the one place that scene
// retunes that layer's hold time (400 ms, `BattleScene` 0x1e3beec); `BattleTouchResult` is the single outcome type.
// Surface = the unit TILE, not the field sprite (`setUnitPanel` 0x1af4dac registers tags 100..105 from the tile's
// LayoutCache rect). A tap under 80 px does nothing; a 400 ms hold raises the flick navi; a flick resolves the command.
// Staged: the tile tap ISSUES the cued command (S-8, see `Kind::Issue`).
#pragma once

#include "MainScene.h"  // the Axmol umbrella + the AX_PROBE_LINE selection (the project convention)

#include <functional>
#include <string>
#include <vector>

struct BattleTouchResult
{
    enum class Kind
    {
        None,
        ShowNavi,       // the 400 ms hold fired -- raise the flick overlay
        AbilityMenu,    // flick right (fired on the MOVE, as the client pushes the scene there)
        ItemMenu,       // flick left
        ReserveAttack,  // flick up (on release)
        ReserveGuard,   // flick down (on release)
        // HOST STAGING: a TAP on a tile issues the command cued on it -- the action queue's execution trigger while the
        // battle-flow engine does not exist. The client resolves nothing under the 80 px threshold (a tap is not an
        // action), so this kind sits outside the recovered rule and is recorded in SCAFFOLDS S-8.
        Issue,
    };
    Kind kind     = Kind::None;
    int slot      = 0;      // 1-based party position this event concerns (0 = none)
    bool hideNavi = false;  // the overlay must drop (release, or a stale navi at press)
};

// The direction signs: the client's points are view space (y-DOWN -- `Touch::getLocationInView`, confirmed at the JNI
// entry); the host's are the battle canvas' y-UP space, so `flickAngle` uses `y1 - y0` where the client has `y0 - y1`.
// The 80 px threshold is view px; the host runs design 1:1 with the frame (EXACT_FIT), so design px == view px.
class BattleTouch
{
public:
    enum class Phase
    {
        Down,
        Move,
        Up,
    };
    struct Unit
    {
        int slot = 0;      // 1-based
        ax::Rect rect;     // the TILE's rect, battle-canvas local design space (y-up)
        std::string name;  // for the caller's log line
    };

    void setUnits(std::vector<Unit> units) { _units = std::move(units); }
    /**
     * `touchBeganChild` 0x1afa55c arms a unit only when `BattleUnit::isActionEnable()` (0x1afa628) holds -- the
     * slide must not start on a unit that cannot act. Unset = arm anything (the pre-gate behaviour).
     */
    void setArmGate(std::function<bool(int slot)> fn) { _armGate = std::move(fn); }
    std::size_t unitCount() const { return _units.size(); }
    // The name registered for a slot ("" when unknown) -- for the caller's log line.
    std::string nameOf(int slot) const
    {
        for (const auto& u : _units)
            if (u.slot == slot)
                return u.name;
        return std::string();
    }
    // The manager's pointer handlers, in one entry point; the caller applies the Result.
    BattleTouchResult onPointer(Phase phase, float x, float y);
    // The hold clock. Call once per frame; fires `ShowNavi` at 400 ms of a stationary press.
    BattleTouchResult tick(float dt);
    // The slot the open press armed (the client's `[manager+0x678]`), 0 = none. The caller claims the
    // press when this is non-zero, or the release never arrives (measured on the emulator).
    int armedSlot() const { return _armed; }

private:
    const Unit* unitAt(float x, float y) const;

    std::function<bool(int)> _armGate;

    std::vector<Unit> _units;
    int _armed = 0;  // the party position whose TILE took the down (1-based; 0 = none)
    ax::Vec2 _down{0.0f, 0.0f};
    int _dir        = 0;      // 0 none, 1 right, 2 down, 3 left, 4 up
    bool _menuFired = false;  // the menus fire on MOVE, once per press
    bool _moved     = false;  // a flick cancels the hold (the hold only fires while stationary)
    bool _naviShown = false;  // the overlay is up (ShowNavi emitted, not yet dropped)
    float _held     = 0.0f;   // seconds held without moving
};
