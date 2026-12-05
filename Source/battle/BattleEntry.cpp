#include "BattleEntry.h"

#include <cstdio>

const char* BattleEntry::stateName() const
{
    switch (_state)
    {
    case State::Init:
        return "1 initBattle";
    case State::Ready:
        return "3 readyBattle";
    case State::CheckTurn:
        return "4 checkTurnEvent";
    case State::Season:
        return "0x5d season event";
    case State::BlueMagic:
        return "0x5e boss/blue magic";
    case State::Settle:
        return "5 settle";
    case State::Start:
        return "6 startBattle";
    case State::Running:
        return "8 loopBattle";
    }
    return "(unknown)";
}

void BattleEntry::tick()
{
    switch (_state)
    {
    case State::Init:
        // `initBattle` 0x1b0ae60: the scene built the parties; the BGM is state 1's own call. The hook is NOT
        // consumed -- a wave re-enters state 1, and the client runs this work again.
        if (_onInit)
            _onInit();
        printf("BATTLEENTRY: state 1 initBattle - BGM, party/drops/initTurn; -> 3\n");
        _state = State::Ready;
        break;
    case State::Ready:
        // `readyBattle` 0x1e3ec50 consults `BattleScriptList::getStartEvent()` here; the scene supplies it.
        // Not consumed either: `readyBattle` consults the script on every battle, and a wave's phase has its own.
        if (_onReady)
            _onReady();
        printf("BATTLEENTRY: state 3 readyBattle - the start script (if any) was consulted; -> 4\n");
        _state = State::CheckTurn;
        break;
    case State::CheckTurn:
        // `checkTurnEvent` 0x1e41d1c: no hp / hp-percent / AI-flag / turn event in this content.
        printf("BATTLEENTRY: state 4 checkTurnEvent - no event; -> 0x5d\n");
        _state = State::Season;
        break;
    case State::Season:
        // `BattleParty::checkUnitSeasonEvent` sets `+0x5ec = 10` only when a season event exists.
        _settleFrames = 0;
        printf("BATTLEENTRY: state 0x5d season-event check - none (+0x5ec = 0); -> 0x5e\n");
        _state = State::BlueMagic;
        break;
    case State::BlueMagic:
        // `isBossBattle` + `BattleParty::checkBlueMagicLearnable`: 10 frames only when a blue magic is learnable.
        _settleFrames = 0;
        printf("BATTLEENTRY: state 0x5e boss/blue-magic check - nothing learnable (+0x5ec = 0); -> 5\n");
        _state = State::Settle;
        break;
    case State::Settle:
        // The client decrements `+0x5ec` every frame in state 5 and leaves when it goes below zero.
        if (_settleFrames > 0)
        {
            --_settleFrames;
            return;
        }
        printf("BATTLEENTRY: state 5 settle - +0x5ec is 0; -> 6\n");
        _state = State::Start;
        break;
    case State::Start:
        // `startBattle` 0x1e41f40: vtable 0x560 (`BattleManager::startBattle` sets +0x3ac), then state 0x5f -> 8.
        printf("BATTLEENTRY: state 6 startBattle - +0x3ac = 1, both parties `startBattle`; 0x5f -> 8 (input opens)\n");
        _state = State::Running;
        break;
    case State::Running:
        break;
    }
}
