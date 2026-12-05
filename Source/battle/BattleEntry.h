// BattleEntry.h -- the client's battle ENTRY machine (scene field `BattleScene+0x5e4`), read from
// `BattleScene::updateEvent` 0x1e3e110: state 1 `initBattle` -> 3 `readyBattle` -> 4 `checkTurnEvent` ->
// 0x5d/0x5e the season/boss/parade gates -> 5 the `+0x5ec` settle countdown -> 6 `startBattle` -> 0x5f -> 8.
// The host builds the scene at state 1 and does not run the turn machine until state 8 opens the input.
#pragma once

#include <functional>

class BattleEntry
{
public:
    enum class State
    {
        Init      = 1,
        Ready     = 3,
        CheckTurn = 4,
        Season    = 0x5d,
        BlueMagic = 0x5e,
        Settle    = 5,
        Start     = 6,
        Running   = 8
    };

    BattleEntry() = default;
    void tick();
    /** A new battle in the same scene (a wave): back to state 1, the client's `loopWaveBattleRadty` -> 1. */
    void restart()
    {
        _state        = State::Init;
        _settleFrames = 0;
    }
    bool running() const { return _state == State::Running; }
    const char* stateName() const;
    // State 1's own action, supplied by the scene (the BGM lives there): called once, at the first tick.
    void setOnInit(std::function<void()> fn) { _onInit = std::move(fn); }
    // State 3 `readyBattle` 0x1e3ec50 is where `BattleScriptList::getStartEvent` is consulted -- the scene's hook.
    void setOnReady(std::function<void()> fn) { _onReady = std::move(fn); }

private:
    // The client's `+0x5ec`: 10 frames only when a season / boss / parade event fires. Our content has none.
    State _state      = State::Init;
    int _settleFrames = 0;
    std::function<void()> _onInit;
    std::function<void()> _onReady;
};
