// BattleActionIcons -- the per-unit action icon (the `cmd_mini` / `cmd_baloon` pair the client clones per party unit);
// recovered from `MissionBattleManager`; `setUnitPanel` 0x1af4dac builds it from the slot-1 TEMPLATE rows (position
// source, never drawn as-is). `updateReserveIcon` 0x1b00048 just swaps the cached frame (`battle_com_mini_*`),
// 2 px up/left of the balloon (0x1b0028c..0x1b002b4), tinted when disabled (turn state we do not have). Both anchor
// TOP-LEFT (0x2f31d90 = `(0.0f, 1.0f)` via 0x1f1ff0c); this host: bottom-left, y converted. `changeReserveCmdIcon`
// 0x1b02e48 is the CHANGE -- the one AUTO/REPEAT never reach; cue 86 `se_system_select_abirity` (changed branch only;
// user's eye: `battle_ui.md` §Input); `.bmb` trio beside `SLB_unit_buffeffect.bmb`. Command ids (getReserveCmdID,
// +0xe38): 0 attack · 1 guard · 2 magic · 3 special · 4 beast(summon) · 5 item · 6 limit

#pragma once

#include "MainScene.h"  // the Axmol umbrella + the AX_PROBE_LINE selection (the project convention)

#include <string>
#include <vector>

namespace ss
{
class Player;  // the vendored SpriteStudio runtime (ss5/SS5Player.h), included by the .cpp
}

class BattleActionIcons : public ax::Node
{
public:
    static BattleActionIcons* create();
    bool init() override;
    // Place the six pairs from their tiles (battle-canvas local, y-up, one rect per slot in order), as `setUnitPanel`
    // 0x1af4dac does: top-left at `unit_panel<slot>.pos + (cmd_baloon.pos - unit_panel1.pos)` (0x1af6330..0x1af63bc);
    // `templateOffset` = `cmd_baloon.origin - unit_panel1.origin`, `miniOffset` = `cmd_mini.top - unit_panel1.origin`.
    void layout(const std::vector<ax::Rect>& tiles, const ax::Vec2& templateOffset, const ax::Vec2& miniOffset);
    /**
     * The FIELD anchor per slot (`unit_dot<slot>`'s bottom-centre, where the feet stand): the client pops it
     * here on a cued CHANGE, from `changeReserveCmdIcon`'s CHANGED branch (0x1b03168+, `cmp w23,w21` at 0x1b02f44):
     * `getUnitSprite(type, pos)` = `UICacheList::getSprite("battle_ui_" + type, IntToString(pos))` (CACHED, not SS5).
     */
    void setUnitAnchors(const std::vector<ax::Vec2>& feetPerSlot);
    // Cue a command for a slot (1-based); a change swaps the frame and plays the SS5 `battle_com_set` halo + cue 86
    // SE (`$FFBE_ROOT/ffbe-audio/apk_se/`, from `harness/se_hunt.py`). The halo anim
    // (0x1b031d8..0x1b03290) runs on the SS5 player, not the icon -- this host does not apply it yet.
    void setCommand(int slot, int cmd);
    /**
     * The silent path -- `updateReserveIcon` 0x1b00048, `PlayerUnit::touch` 0x1c32544's tail (0x1c326d8, vcall 0x688):
     * it just swaps the frame -- no pop, no halo, no cue 86 (those are `changeReserveCmdIcon` 0x1b02e48's, skipped when
     * `isAutoAction()` 0x1afb7cc / 0x1afe4e4; AUTO/REPEAT reach only this path -- `checkCmdInput` calls `touch`).
     */
    void setCommandSilent(int slot, int cmd);  // unchanged = NO-OP; setCommand replays once idle (0x1b02f4c)
    int command(int slot) const;
    // The client's icon frame for a command id ("" = unknown); the `battle_com_icon_*` family (types 14..20 = cmd 0..6)
    // is in `battle_ext2.plist` (map decoded from the client's own cache keys). The client's ids are NOT the
    // art's order -- remap: `changeReserveCmdIcon` 0x1b02e48's jump table (.rodata 0x2f3bfbf) -> 14..20;
    static const char* frameForCommand(int cmd);  // attack/defense/summon/item/magic/special/limit; mini 6..12

private:
    void applyFrame(int slot);
    // The cued change's SS5 layer, one per slot: `battle_com_set` of `spritestudio/battle/battle_animation.ssbp` (7
    // parts / 30 frames), cache key `battle_ui_47`; resolved via `getUnitSsbpAnime(0x2f, getPartyPosition())`
    // (0x1b030cc..0x1b030d8), at `unit_panel<slot>.pos + (cmd_mini.pos - unit_panel1.pos)` (0x1b03038..0x1b030b8).
    void playChangeLayer(int slot);  // `play()` restarts at frame 0 -- exactly the client's `setPosition` + `replay`
    std::vector<ax::Sprite*> _balloon;
    std::vector<ax::Sprite*> _icon;
    std::vector<int> _cmd;
    std::vector<ax::Vec2> _anchor;          // the balloon position per slot (the icon is offset from it)
    std::vector<ss::Player*> _changeLayer;  // may be empty when the ssbp or a cell is unavailable
    std::vector<ax::Vec2> _miniAnchor;      // the SS5 layer's position per slot (a POINT, not a rect origin)
    ax::Vec2 _miniOffset{0.0f, 0.0f};
    // The FIELD pop -- one sprite per slot, showing `battle_com_icon_<cmd>.png` at the slot's field anchor (the
    // client's `getUnitSprite` + its 5x -> 1x shrink: `setScale(5.0)` + `Spawn(EaseIn(ScaleTo(0.1, 1.0), 0.6),
    // EaseIn(FadeIn(0.1), 0.6))` + `Sequence(DelayTime(0.5), FadeOut(0.1))`, the "centred shrink").
    void playUnitIconPop(int slot, int cmd);
    // The POP ANCHOR per slot: the unit centre, `feet + animeSize().y * 0.5`; the client places the pop at
    // `unit.getX(), unit.getY() - unit.getAnimeHeight()/2` with anchor `(0.5,0.5)`. Sampled once where the field party
    // is built (the client samples on a CGS change -- see `EdgeAnimePlayer::animeSize`).
    std::vector<ax::Vec2> _unitFeet;
    std::vector<ax::Sprite*> _unitIcon;  // the pop sprite per slot (lazily created)
};
