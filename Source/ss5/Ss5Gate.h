#pragma once
// Ss5Gate -- the decoder gate for the vendored SS5 player.
//
// Built on every line now (AX-85, 2026-10-05: the 2.x-only carve-out is gone and the player is ported
// to 3.x; `MainScene.cpp` calls the mode unconditionally).
//
// Two passes, because they prove different things:
//   pass 1  corpus-wide, no textures -- enumerate via the VENDORED SS5PlayerData.h structs and compare
//           the totals against tools/ss5_inspect.py, which is an independent implementation.  This is
//           the check that vendoring did not change the format reading.
//   pass 2  bounded -- drive the vendored runtime (ResourceManager + Player::update, the scheduled decode
//           path -- NOT setFrameNo, which only assigns `_playingFrame`) and check the instance
//           sub-players.  Rung-1: it proves decode state, not pixels.

#include <string>

namespace ss5gate
{
/// Returns 0 when the corpus enumeration matches `expect` and the decode pass completes.
int run(const std::string& root,
        long long expectPacks,
        long long expectAnims,
        long long expectParts,
        long long expectFrames,
        int decodeMaxFiles,
        bool verbose);
}  // namespace ss5gate
