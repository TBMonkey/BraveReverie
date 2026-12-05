// BattleLbCrystal -- the client's `BattleItemLimitBurstCrystal` (`BattleItem` subclass, ctor 0x1b332f4, 0x370 B): the
// crystal that pops out of a damage target, hangs, then flies to a living party member and hands that unit's LB gauge
// its 100 points on arrival (`BattleUnit::addLimitBurstCrystal` 0x1becd4c) -- it carries NO amount of its own.
// Every timing is the client's (`docs/notes/battle_lb_crystals.md` §3): spawn `initItem` 0x1b33350 at the target's
// effect-rect centre ± `getRandom(-4,4)` per axis (0x1b33430..0x1b33490), z-order 1200 (0x1b33428); pop
// `getDropAction` 0x1b31564 (JumpBy/RotateBy, 0.30/0.20/0.10/0.05 s, jumps 30/20/10/5); idle `update` 0x1b320cc --
// 121 ticks (`cmp #0x79`); flight `getMoveAction` 0x1b31908 -- `DelayTime(0.1)` then `MoveTo(min(distance, 0.4 s))`
// under `EaseIn(1.2)` to the destination's CURRENT centre (`getDestPoint` 0x1b33714, resolved at launch). Cues 88/49.
#pragma once

#include "MainScene.h"  // the Axmol umbrella (the project convention)

#include <functional>
#include <string>

class BattleLbCrystal
{
public:
    /**
     * Pop one crystal at `from`; after the hang, ask `destination()` for the point to fly to (see the header --
     * the client re-resolves this at launch); call `onLand` on arrival. `parent` is the battle field layer.
     * A missing sprite still calls `onLand`, so a lost asset can never lose the gauge point.
     */
    static void spawn(ax::Node* parent,
                      const ax::Vec2& from,
                      const std::function<ax::Vec2()>& destination,
                      const std::function<void()>& onLand);

    /** The sprite's absolute path (the battle image dir's `battle_limit_crystal.png`), or empty when absent. */
    static const std::string& spritePath();
};
