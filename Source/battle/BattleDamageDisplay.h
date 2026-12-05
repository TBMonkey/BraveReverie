// BattleDamageDisplay -- the floating damage number, the display half of the client's `DamageData`; the record half
// (which value, which target, which frame) is `BattleEffects`' schedule.
// The label: `DamageData::update` 0x1b2cdc8 calls `BitmapLabelUtil::createBitmapLabelEx` at 0x1b2d3d0; the FONT ID
// comes from `DamageData+0x328` (1 -> 50/51/52 by type, else 27; 2/4/6 -> 28; 5 -> 0; 0x65 -> 81; 0x66 -> 86) via
// `FONT_RESOURCE_PATH` 0x365d9c0; the scale from `+0x368` (0/1/2 -> 1.0/0.75/0.5, 0x1b2d3ac..0x1b2d3c0).
// Motion: three `JumpBy` hops in place, `DelayTime`, `FadeOut`, then self-remove. Critical does NOT change the number
// (not read on this path; `BattleCriticalEffect` has zero call sites).
// Staged (S-9): the placement (the target rect's BOTTOM-centre) and the VALUE (the caller's fixture).

#pragma once

#include "MainScene.h"  // the project umbrella (ax:: types), as BattleEffects.h and HostData.h do

#include <string>

class BattleDamageDisplay
{
public:
    /**
     * The absolute `.fnt` path for a font id, from `FONT_RESOURCE_PATH`'s table (0x365d9c0). An id the table does not
     * carry returns "" and is logged -- never substituted. The `5 -> 0` (`unit_num12`) is carried; `0x65 -> 81` and
     * `0x66 -> 86` are NOT (those files live in another pack, unreachable on the LB path).
     */
    static std::string fontPath(int fontId);

    /**
     * Spawn one floating number. `parent` is the shaken theater node (`battleField`): the client's label sits on
     * `GameLayer` 3, inside BT-030's `shakeLayer(2,5,...)` set, so it moves with the enemy, not with the UI layers.
     * `targetRect` is canvas-space (y-up), anchored at its BOTTOM-centre; `dispSize` picks the scale. Returns the node.
     */
    static ax::Node* spawn(ax::Node* parent,
                           const ax::Rect& targetRect,
                           long long value,
                           int fontId,
                           int dispSize,
                           int zOrder);

    /**
     * The label's string: thousands separators. `changeFormatNumberEx` is the client's formatter, its body unread; the
     * evidence is that the comma glyph ships in the four `battle_damage*` fonts and `battle_recover`, NOT in
     * `battle_chain*`, so a chain font here would drop the separator (MEDIUM). `battle_ui.md` §The hit/damage reaction.
     */
    static std::string format(long long value);
};
