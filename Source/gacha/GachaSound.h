// GachaSound.h -- the gacha family's SE cue table: the System-bank cue ids the gacha scenes play
// (Ver15_System.acb, verified via se_hunt.py) and the UnitGetScene rarity -> reveal cue mapping.
// Pure lookup (content layer, no Axmol, no state): callers play via MainScene's playRecoveredSe.

#pragma once

namespace gacha
{
// The supported System cue id -> OGG stem name; nullptr = not a supported gacha cue (the client's
// existsSystemSeCueId false arm -- callers fall back, e.g. effect seId -> 33/64).
const char* gachaSeName(int cueId);

// UnitRarityUtil::getUnitGetAnimeSeId (binary table 0x2f397c4): rarity -> System cue id.
int gachaUnitGetSeId(int rarity);
}  // namespace gacha
