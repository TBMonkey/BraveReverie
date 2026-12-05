// BattleBg -- the battle-background SS5 startup, recovered from `BattleBgUtil::setBattleBgEffect` (0x1b30be8) and
// `SS5PlayerList::addPlayer` (0x1ee6a54). ONE home for the placement arithmetic, so the home backdrop and the battle
// field cannot drift apart; each caller supplies its own anchor. The EffectInfo grammar, from `F_BATTLE_BG_MST`:
//     `<file> # <cellmap> , <pack>/<anime> , <layer_offset> [ , <y_offset> ]`, layers joined by `&`
// `addResource(FILE)` runs once, then one player per `&` layer: `setData(CELLMAP)` -> `play(PACK/ANIME, 0, 0)` (loop
// forever from frame 0) -> `setPosition` -> z = caller's layer + LAYER_OFFSET. `Y_OFFSET` is ADDED to the caller's y --
// it is NOT a start frame (corrected against the disassembly).

#pragma once

#include "MainScene.h"

#include <cstddef>
#include <string>

namespace BattleBg
{
// Start every layer of an `F_BATTLE_BG_MST` EffectInfo spec as a child of `parent`: `canvasW` the design width,
// `anchorTopY` the anchor row's TOP edge in SCENE space (converted to parent-local), `texH` the static texture's
// height, `baseZ` the caller's layer (home 3, battle negative). Returns layers started; every line is logged.
std::size_t startLayers(const std::string& tag,
                        ax::Node* parent,
                        float canvasW,
                        float anchorTopY,
                        float texH,
                        const std::string& spec,
                        int baseZ);
}  // namespace BattleBg
