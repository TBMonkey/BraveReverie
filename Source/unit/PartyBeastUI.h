// PartyBeastUI -- one Manage Party slot's esper/beast box: the frame, the owned beast's portrait, its Lv
// caption and the rarity stars. Why its own module: the client builds ONE `PartyBeastUI` per party slot
// (`UnitPartyScrlObj::addObject` 0x26d0668, slot pitch 125) and `PartyBeastUI::setLayout` 0x1fee17c draws
// the whole box from it -- the frame plus the owned beast's portrait/Lv/stars, or the empty frame alone.
// Not modelled: the box's touch handling and the esper screen a tap opens.

#pragma once

#include "unit/UnitView.h"     // UnitView: the linked-beast half (beastId + the owned row it resolves to)
#include "core/UiPlacement.h"  // layout:: value types + the single y-flip boundary (LayoutFrame, placeNode*)

class PartyBeastUI : public ax::Node
{
public:
    // `box` is the slot's LAYOUT rect -- the CSV's `mission_start_beast_frame` row (96x96 off the
    // `party_bg_offset` anchor); the node's origin is the box's TOP-LEFT, its children a card-local
    // TOP-origin frame, as `UnitDisplay::initWithStandThumb` does.
    static PartyBeastUI* create(const UnitView& view, const layout::LayoutRect& box, layout::LayoutFrame frame);

private:
    bool initWith(const UnitView& view, const layout::LayoutRect& box, layout::LayoutFrame frame);
};
