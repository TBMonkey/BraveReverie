// BattleFooterIndicators -- the AUTO and REPEAT "on" indicators of the battle footer. The client does NOT change the
// button art when a mode is on: it lays a second SpriteStudio player over the button, both built in
// `MissionBattleManager::initializeChild` 0x1aefd94 (`SS5PlayerList::addPlayer` for `battle_auto_btn/anime` and
// `battle_repeat_btn/anime`, in `spritestudio/battle/battle_animation.ssbp`), each starting hidden.
// Why its own module: the two players and their mutual-exclusion rule (`updateAutoBtn` 0x1af3098,
// `updateAutoRepeatButton` 0x1af3130) are one concern the footer owns.
// Neither player gets a loop count -- this runtime's default loops forever, so VISIBILITY is the only switch.
// Not modelled: the buttons' enable state (`SpriteButton::setIsEnable`; nothing here disables them).
#pragma once

#include "BattleState.h"
#include "MainScene.h"  // the Axmol umbrella + the AX_PROBE_LINE selection (the project convention)

namespace ss
{
class Player;  // the vendored SpriteStudio runtime (ss5/SS5Player.h), included by the .cpp
}

class BattleFooterIndicators : public ax::Node
{
public:
    static BattleFooterIndicators* create();
    bool init() override;
    /**
     * Place the two players: `autoPoint` / `repeatPoint` are battle-canvas local y-up and are the row's TOP-left point
     * (`auto_btn.x - 2, auto_btn.y` / `memory_btn.x, memory_btn.y` in the client's terms), the same convention the
     * cued-command halo's `cmd_mini` uses; both `battle_animation.ssbp` packs must exist. Returns how many resolved.
     */
    int layout(const ax::Vec2& autoPoint, const ax::Vec2& repeatPoint);
    /** The client's `updateAutoBtn` 0x1af3098 -- shows the auto indicator and clears the repeat mode. */
    void updateAutoBtn(BattleState& state);
    /** The client's `updateAutoRepeatButton` 0x1af3130 -- the mirror. */
    void updateAutoRepeatButton(BattleState& state);

    bool autoVisible() const;
    bool repeatVisible() const;

private:
    ss::Player* _auto   = nullptr;
    ss::Player* _repeat = nullptr;
    ax::Vec2 _autoPoint{0.0f, 0.0f};
    ax::Vec2 _repeatPoint{0.0f, 0.0f};
    bool _dataReady = false;
};
