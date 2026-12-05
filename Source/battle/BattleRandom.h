// BattleRandom.h -- the client's ONE battle generator, ported whole.
//
// `FUN_1f44618` 0x1f44618 is a Marsaglia xorshift128 over the four words behind `[unit+0xe58]`, reached only through
// `BattleUnit::getRandom(int, int)` 0x1bb78f4 (`ldr x0,[x0,#0xe58] ; b 0x1f44618`): every draw in a battle, per unit,
// and no global `rand()` behind it. This module is the generator alone -- the SEED is not here, because the client's
// seeding site is still unread and `BattleUnitState::rngState` carries the host's declared stand-in.
#pragma once

#include "BattleState.h"

namespace battleRandom
{
// @re[0x1bb78f4] BattleUnit::getRandom -> 0x1f44618
// One draw over [lo, hi], INCLUSIVE at both ends, advancing `u.rngState` in place. `hi < lo` is the client's own
// span wraparound rather than a range this port repairs.
int draw(BattleUnitState& u, int lo, int hi);
}  // namespace battleRandom
