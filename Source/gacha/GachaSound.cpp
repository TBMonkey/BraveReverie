// GachaSound.cpp -- the cue table. Ver15_System.acb cue ids verified via se_hunt.py (the bank's own
// Cue table; CueId == row == CueIndex in this bank). The audio OGGs are staged by the parent in the
// audio pack (content/packs/audio/audio/apk_se); playRecoveredSe resolves them by name.

#include "gacha/GachaSound.h"

namespace gacha
{
const char* gachaSeName(int cueId)
{
    switch (cueId)
    {
    case 0:
        return "se_system_common_ok_1";
    case 1:
        return "se_system_common_no_1";
    case 3:
        return "se_menu_reel_slide_1";
    case 29:
        return "se_menu_result_1";
    case 30:
        return "se_menu_result_2";
    case 31:
        return "se_menu_result_3";
    case 32:
        return "se_menu_result_4";
    case 33:
        return "se_menu_start_1";
    case 64:
        return "se_menu_start_2";
    default:
        return nullptr;
    }
}

int gachaUnitGetSeId(int rarity)
{
    if (rarity == 1 || rarity == 2)
        return 29;
    if (rarity == 3)
        return 30;
    if (rarity == 4)
        return 31;
    return 32;
}
}  // namespace gacha
