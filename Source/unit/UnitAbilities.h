// UnitAbilities.h -- the unit's learned skill list (the shipped half of the client's ability builder),
// its own module because `setupUserUnitSkillIdList` 0x1a5c488 builds every unit's lists in one place
// from shipped data; gates: lowRare, level
// (first-get-rarity bypass, 0x1a5e058), nvType/nvExLv; party byte 0x1a5c684, null lookup 0x1a5c67c cbz.
// Not modelled (ours): equipment/materia grants and the beast/esper and vision lists.

#pragma once

#include <string>
#include <vector>

#include "UnitView.h"

struct LearnedAbility
{
    int id     = 0;           // the magic id, or the ability id
    int mpCost = 0;           // the row's MP cost (`magic_mp` shows it); 0 = free or none
    std::string iconFile;     // the icon texture (`ability_NN.png`), from `SkillMstBase+0x120` via F_ICON_MST
    int rank      = 0;        // magic only: the rank beside the type orb (`SkillMstBase+0x60`)
    int magicType = 0;        // magic only: 1..4 -> white/black/green/blue orb (`MagicMst+0x1bc`)
    std::string description;  // MST_(ABILITY|MAGIC)_SHORTDESCRIPTION_<id> -- the row's own explain text
    bool magic  = false;      // true = the client's magic vector, false = its special (ability) vector
    int level   = 0;          // the acquire row's level gate -- what unlocks it
    int lowRare = 0;          // the acquire row's rarity gate; `<= UnitMst.Rare` or the client skips the row
    std::string name;         // EN where the text table has one, else the MST's own name (JP)
};

// The list the client would build from shipped data alone: the unit's series acquire rows past the
// lowRare/level gates, minus non-NV rows and rows the client skips itself; menu ordering not modelled
// (`ability_data.md` §5). Equipment/materia grants not included -- this host has no equip rows (ours).
std::vector<LearnedAbility> unitLearnedAbilities(const UnitView& v);

/** The three ability-def fields `BattleCharacter::setEquipPassive` 0x1c2a9f4 reads: command type (`KosY4a18` ->
 *  `SkillMstBase+0x148`, `== 1`) and the `2kq0BpnD` (+0xa8) / `Ha9G5sCS` (+0xd8) pair; empty when the
 *  artifact predates the columns. */
struct AbilityPassiveFields
{
    bool found      = false;
    int commandType = 0;
    std::string procTypes;
    std::string params;
    // `F_ABILITY_MST.t5Q4wZ7v`, the ability's equip requirement list (`6@21:<itemId>@1, 6@22:
    // <materiaId>@1`; OR over the entries): a requirement gates the passive (bare Aranea folds 800188
    // alone, 227623 waits for the Stoss Spear or Skylancer). Empty when the ability has none.
    std::string equipRequirement;
};
AbilityPassiveFields abilityPassiveFields(int id);
