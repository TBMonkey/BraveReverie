// BattleRandom.cpp -- `FUN_1f44618` transcribed from its own 68 bytes (0x1f44618..0x1f44658, 17 instructions),
// including the state layout the instruction ORDER fixes, which is not the textbook `x, y, z, w`.

#include "BattleRandom.h"

namespace battleRandom
{
int draw(BattleUnitState& u, int lo, int hi)
{
    unsigned* s = u.rngState;
    // 0x1f4461c-0x1f44628: the 11-shift runs on the SECOND word and the 64-bit `stur` moves `{s2,s3}` down one lane,
    // 0x1f4463c then stores the OLD `s0` into `s3` -- so the four words read `w, x, y, z`, newest first.
    const unsigned t = s[1] ^ (s[1] << 11);
    s[1]             = s[2];
    s[2]             = s[3];
    s[3]             = s[0];
    // 0x1f44630-0x1f44640: `t ^ t>>8` folded with `w` and `w>>19` -- the (11, 8, 19) triple, and the result is the new
    // `w`, which 0x1f44654 writes back to `s0` and 0x1f44650 returns.
    const unsigned n = t ^ (t >> 8) ^ s[0] ^ (s[0] >> 19);
    s[0]             = n;
    // 0x1f4462c-0x1f4464c: `sub w9,w2,w1 ; adds w9,w9,#1` is the span, and `csinv w9,w9,wzr,lo` turns a span that the
    // add wrapped to ZERO into `0xffffffff` before the `udiv`/`msub` pair takes the remainder.
    unsigned span = static_cast<unsigned>(hi) - static_cast<unsigned>(lo) + 1u;
    if (span == 0u)
        span = 0xffffffffu;
    return static_cast<int>(n % span) + lo;
}
}  // namespace battleRandom
