#include "ExampleTurnMachine.h"

#include <cstdio>

void ExampleTurnMachine::seed(bool surprise, bool verbose)
{
    // @re[0x1b0ae60] BattleManager::initBattle -> setStartTurn
    const int nowTurn = surprise ? 2 : 1;
    if (verbose)
        printf("EXAMTURN: seed @0x1b0ae60 surprise=%d -> side %d first\n", surprise ? 1 : 0, nowTurn);
}

int ExampleTurnMachine::nextSide(int nowTurn)
{
    return nowTurn == 2 ? 1 : 2;
}

int ExampleTurnMachine::advance(int nowTurn)
{
    // @re[0x1b0a9c0] BattleManager::changeNextTurn
    // Note: the client's changeTurn/initTurn are per-unit virtuals -- the caller owns them here.
    const int side = nextSide(nowTurn);
    printf("EXAMTURN: advance @0x1b0a9c0 -> side %d\n", side);
    return side;
}
