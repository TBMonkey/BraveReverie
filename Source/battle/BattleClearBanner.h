// BattleClearBanner -- the quest-cleared composite: `initWaveBattleClear` 0x204fe04 -> `addPlayer` 0x20501ac.
//
// The pack is `battle_animation`, layer 5, z -1, `addPlayer`'s loop 0 then `setLoop(1)` 0x2050218 (play once, hold
// the last frame). The ANIME is the mission-kind branch's: `0x2050084` sends a non-survival mission to
// `battle_congrats/anime` (90 frames) -- our scene; raid/equipgrow use `battle_win`, survival `battle_congrats`
// or `battle_tothenextstage`, a timer finish `Timer_clear`. Named in the caller.
#pragma once

#include "axmol/axmol.h"

namespace ss
{
class Player;
}

class BattleClearBanner
{
public:
    /** The item's `battle_animation` SS5 data, loaded once; the node is parented to `layer` (the field node). */
    static BattleClearBanner* create(ax::Node* layer);

    /** `addPlayer(pack, anime, layer 5, x, y, z -1, loop 0, 0)` + `setLoop(1)`: play from frame 0, once. */
    void playAt(const ax::Vec2& pos, const char* anime);

    /** The `setPlayEndCallback` the client installs at 0x20501e4 -- true once the 40-frame anime has ended. */
    bool ended() const { return _ended; }
    bool playing() const { return _playing; }

private:
    ss::Player* _player = nullptr;
    bool _playing       = false;
    bool _ended         = false;
};