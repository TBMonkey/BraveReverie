#include "BattleTouch.h"

#include <cmath>

namespace
{
// `MissionBattleManager::touchMovedChild` 0x1afa800-810: `fcmp s0, s1` against 0x42a00000 = 80.0f. The
// same immediate is re-read in `touchEndedChild` (0x1afad00-10).
constexpr float kFlickThreshold = 80.0f;
// `BattleScene::BattleScene` 0x1e3beec: `InterfaceLayer::setHoldTime(0x190)` = 400. The battle is the
// only scene that changes the hold time; everywhere else the layer's default 500 ms stands.
constexpr float kHoldSeconds = 0.400f;
constexpr float kPi          = 3.14159265358979323846f;

// `BattleUtils::getFlickAngle` 0x1b3ffbc: `atan2(y0 - y1, x0 - x1) * 180/PI + 180`, in [0, 360); the client's
// points are view space (y-down), the host's y-up, so the y difference flips sign (see the header).
float flickAngle(float x0, float y0, float x1, float y1)
{
    const float a = std::atan2(y1 - y0, x0 - x1) * 180.0f / kPi + 180.0f;
    float r       = std::fmod(a, 360.0f);
    if (r < 0.0f)
        r += 360.0f;
    return r;
}

// The client's four range tests (`BattleUtils::isFlickRight` 0x1b4008c, `isFlickLeft`, `isFlickDown`,
// `isFlickUp`), as one mapping: 1 right, 2 down, 3 left, 4 up.
int directionOf(float angle)
{
    if (angle < 45.0f || angle >= 315.0f)
        return 1;  // right: [0,45) u [315,360)
    if (angle < 135.0f)
        return 2;  // down
    if (angle < 225.0f)
        return 3;  // left
    return 4;      // up: [225,315)
}
}  // namespace

const BattleTouch::Unit* BattleTouch::unitAt(float x, float y) const
{
    const ax::Vec2 p(x, y);
    for (const auto& u : _units)
        if (u.rect.containsPoint(p))
            return &u;
    return nullptr;
}

BattleTouchResult BattleTouch::onPointer(Phase phase, float x, float y)
{
    BattleTouchResult res;
    if (phase == Phase::Down)
    {
        // `touchBeganChild` 0x1afa55c: arm only when the down lands on a unit tile. A tap is NOT an
        // action, so nothing is selected here or on release.
        _armed     = 0;
        _dir       = 0;
        _menuFired = false;
        _moved     = false;
        _held      = 0.0f;
        if (_naviShown)
        {
            // A navi left up from the previous press (its release was outside our window) drops now.
            _naviShown   = false;
            res.hideNavi = true;
        }
        if (const Unit* u = unitAt(x, y))
        {
            // `touchBeganChild` 0x1afa55c -> `isActionEnable()` 0x1afa628: a unit that cannot act does not ARM,
            // so no slide starts from it (the client also requires `isStartAction` false -- same eligibility).
            if (_armGate && !_armGate(u->slot))
                return res;
            _armed = u->slot;
            _down  = ax::Vec2(x, y);
        }
        return res;
    }
    if (_armed == 0)
        return res;  // the client's `touchMovedChild`/`touchEndedChild` both bail without the armed unit

    const float dx   = x - _down.x;
    const float dy   = y - _down.y;
    const float dist = std::sqrt(dx * dx + dy * dy);

    if (phase == Phase::Move)
    {
        if (dist < kFlickThreshold)
            return res;  // 0x1afa800: under 80 px nothing happens
        _moved = true;   // a flick cancels the 400 ms hold -- `checkHold` requires a stationary touch
        _dir   = directionOf(flickAngle(_down.x, _down.y, x, y));
        if (!_menuFired && (_dir == 1 || _dir == 3))
        {
            _menuFired = true;
            res.kind   = _dir == 1 ? BattleTouchResult::Kind::AbilityMenu : BattleTouchResult::Kind::ItemMenu;
            res.slot   = _armed;
        }
        return res;
    }

    // Up -- `touchEndedChild` 0x1afabc resolves up/down against the release point; under 80 px it does
    // nothing (a tap is not an action). Releasing drops the navi if it was up.
    if (dist >= kFlickThreshold)
    {
        _dir = directionOf(flickAngle(_down.x, _down.y, x, y));
        if (_dir == 4)
        {
            res.kind = BattleTouchResult::Kind::ReserveAttack;
            res.slot = _armed;
        }
        else if (_dir == 2)
        {
            res.kind = BattleTouchResult::Kind::ReserveGuard;
            res.slot = _armed;
        }
    }
    else if (!_menuFired && !_naviShown)
    {
        // HOST STAGING: a TAP issues the command cued on it -- the action queue's trigger while the battle-flow
        // engine does not exist. Excluded: a HOLD (navi up) and a menu-flick released inside the threshold.
        res.kind = BattleTouchResult::Kind::Issue;
        res.slot = _armed;
    }
    if (_naviShown)
    {
        _naviShown   = false;
        res.hideNavi = true;
    }
    _armed     = 0;
    _dir       = 0;
    _menuFired = false;
    _moved     = false;
    _held      = 0.0f;
    return res;
}

BattleTouchResult BattleTouch::tick(float dt)
{
    BattleTouchResult res;
    if (_armed == 0 || _moved || _naviShown)
        return res;
    _held += dt;
    if (_held >= kHoldSeconds)
    {
        _naviShown = true;
        res.kind   = BattleTouchResult::Kind::ShowNavi;
        res.slot   = _armed;
    }
    return res;
}
