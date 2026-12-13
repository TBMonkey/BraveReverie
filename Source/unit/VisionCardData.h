// VisionCardData -- the vision-card MASTER (`F_VISION_CARD_MST`): the resist arrays a unit's equipped
// card contributes to its totals (`BattleUnit::getEquipElemResist` 0x1bd668c ladder). The card joins
// by id (`BattleUnit+0x420` -> `UserVisionCardInfo::getMst()`, dict keyed by `5giCMUd2`). Data:
// `vision_card_index.tsv` (`tools/vision_card_index.py`); absence is reported, never guessed.
#pragma once

#include <array>
#include <string>

struct VisionCardItem
{
    int id = 0;  // `5giCMUd2` -- the master id and the `getMst()` dict key
    std::string nameJp;
    std::string elementResist;  // `hn42BL3Q`, the 8-value CSV
    std::string statusResist;   // `D9Nb7jgd`, the 8-value CSV
    std::string extraStatus;    // `zPu2iUK8`, the ":"-gated Death carrier (see below)
    std::string spResist;       // `Y9Vz8WNH` -- carried; its consumer is unread here
    // Parsed stores: CSV position k is getter element k+1 (`getElemResist` reads short[k] at +0x20+k*2).
    std::array<int, 8> elemResistArr{};
    std::array<int, 8> statusResistArr{};
    // Death resist short (+0x14a): flag 1 -> vec[1] or 100 when size < 2, else 0 (`setExtraStatusValue`
    // 0x1c71d60 -- the equip gate's twin, different dest; the ladder reads the short signed).
    int deathResist = 0;
};

/** Parse the CSVs into the arrays + death short (the client's setters, minus the wire). */
void parseVisionCardResistArrays(VisionCardItem& card);

/** The master row for a card id, or null when the table has no such card (or failed to load). */
const VisionCardItem* visionCardItem(int vcId);
