// The client's bonds-master plate (`BondsLearnAbilityObj` 0x2388fa0): the four `unit_bonds_master_*` rows,
// the plate frame, the item frame + the skill art, the caption/name and their static colours. Four scenes
// construct it and its layout is the unit family's -- a unit widget; the CONSUMER supplies the origin.
#pragma once

#include "axmol/axmol.h"

#include "UnitAbilities.h"

class UiScene;

// @re[0x2388fa0] BondsLearnAbilityObj::setLayout -> the four rows, the plate, the frame + skill art, the colours
struct UnitBondsLearnPlate
{
    // The card the layout is authored against (the `unit_lv_num`/stat rows' design height).
    static constexpr float kDesignH = 180.0f;
    // The plate row's top-down y in `layout_unit_bonds_master.csv` (136,-3,504,112): the client's chip node
    // sits one plate-row above the card's `unit_lv_num` row, and the consumer reproduces that anchor.
    static constexpr float kPlateRowY = -3.0f;
    // The node's lift above the source-derived anchor, measured on the A/B: the plate's top border reads y54
    // against the reference's y50 while the clip's ink is aligned, and the plate art is identical in
    // `quest_full` and `quest_ext2` (border rows 14/15, 96/97), so no atlas swap moves it.
    static constexpr float kMeasuredLift = 4.0f;

    // `origin` is the chip's REST position in the consumer's space; the caller animates from there.
    static UiScene* create(const LearnedAbility& learned, const ax::Vec2& origin);
};
