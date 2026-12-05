// BattleChest -- the post-kill treasure box, lifted from `BattleItemTreasureBox`.
//
// The client creates it in state 0xd, not at the kill: `BattleUnit::initDead` 0x1bbca20 ->
// `BattleItemList::setTreasureBox` 0x1b34728. `BattleItemTreasureBox::initItem` 0x1b325f8 gives it its art:
// SS5 `spritestudio/treasure_animation/treasure_animation.ssbp`, key `treasure_animation`, anime
// `battle_treasure/anime`, scale 0.7 (0x3f333333) -- all four literals read from that function.
// It is a BATTLE ITEM: `BattleManager::isBattleEnd` 0x1b0ac7c refuses a victory while
// `BattleItemList::getCount()` 0x1b34b40 is non-zero; this item's `isEnable` orders loot before the win.
#pragma once

#include <string>
#include <vector>

#include "BattleLoot.h"
#include "axmol/axmol.h"  // ax::Node / ax::Vec2

namespace ss
{
class Player;
}

class BattleChest
{
public:
    /** One SS5 player, hidden, scale 0.7, parented to `canvas` -- the client's `initItem` row. */
    static BattleChest* create(ax::Node* canvas);

    /** `setTreasureBox` 0x1b34728 -> `BattleItem::init` 0x1b314e8: the item enters the list HERE (`isEnable`
     *  `+0x2f8`, `+0x350` age 0) and the box OPENS here -- `addPlayer` 0x1ee6a54 plays it. Called from state 0xd. */
    void registerItem(const ax::Vec2& fieldPos, std::vector<battleloot::Drop> drops);

    /** `BattleItem::update` 0x1b320cc, then `BattleItemTreasureBox::update` 0x1b32544. Once per frame. */
    void tick();

    /** `BattleItem::isEnable` 0x1b32198 (`+0x2f8`) -- what `BattleItemList::getCount` 0x1b34b40 sums. */
    bool isEnable() const { return _enable; }

    const std::vector<battleloot::Drop>& drops() const { return _drops; }

private:
    /** `initItem`'s icon row: one sprite per drop, at `(X, Y-28)`, with `getTreasureItemAction`'s timing. */
    void buildIconRow(const ax::Vec2& boxPos);
    /** `BattleItem::setEnable` 0x1b3218c -- the flag only (`setVisible` is the icon poll's). */
    void setEnabled(bool on) { _enable = on; }

    ss::Player* _player = nullptr;
    ax::Node* _canvas   = nullptr;
    ax::Vec2 _pos;
    std::vector<battleloot::Drop> _drops;
    // `initItem`'s per-drop sprites (`[drop+0x70]`), one per drop, parented to the canvas at z 1200.
    std::vector<ax::Node*> _icons;
    // `BattleItem`'s counters, read whole from `update` 0x1b320cc.
    int _armAge     = 0;      // `+0x350` age -> `+0x335` arm at 121
    int _playAge    = 0;      // `+0x34c` play age -> `+0x2f8` clear at 121
    bool _armed     = false;  // `+0x335`
    bool _playing   = false;  // `+0x334`
    bool _enable    = false;  // `+0x2f8`
    bool _iconsDone = false;  // the box's own poll fired once (0x1b32544)
};