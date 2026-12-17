// VisionCardUI -- the home ornament card, the equipped half of the `ornament_vc` block; `HomeScene` owns the state and
// this owns the art (`setOrnamentVisionCard` 0x1e52a74 -> `create*UI` -> `initialize` 0x26f011c).
// ILLUST: `isDispTypeIllust` 0x1c71d50 (`[+0x148] == 1`, token `8s9wNSpd`), one loose
// `vc_vignette_icon_s_<fileId>[_<explain+0xc0>].png` (`getTextureFileNameIconS` 0x1a1dbe8) via `createSmallImageUI` at
// `x+33, y+52`, SIZE_TYPE 1 = 192x256 (0x2fe4bc4/0x2fe4ba0). ANIME: the rest, `createHome1136AnimeUI` at `x-46, y-68`,
// SIZE_TYPE 9 = 346x461 via `getVisionCardAnime` 0x1a1e7bc -- an `EdgeAnime` scaled `(w/192, h/256)` at `(x, y+h)`, the
// card's bottom-left (CGG parts carry negative y), one CGS id 0. Anchor: `GameSprite::init` 0x1f206f4 sets `(0,1)`
// (0x2f31d90) and `setPosition` 0x1f20dec converts a layout TOP-LEFT (`convertPosition` 0x1e2c630). Bg/frame not drawn.
#pragma once

#include "MainScene.h"
#include "HostData.h"
#include "core/UiPlacement.h"  // layout:: value types + the single y-flip boundary (LayoutFrame, placeNode*)

#include <string>

class VisionCardUI : public ax::Node
{
public:
    // `objectRect` is the `home_ornament_vision_card_object` row in LAYOUT space (top-left origin, y-down);
    // `frame` is the parent page's frame (the single y-flip boundary). `dir` is the visioncard directory
    // holding the card's files (resolved by the caller; the corpus has four versioned ones).
    static VisionCardUI* create(const VisionCardState& vc,
                                const layout::LayoutRect& objectRect,
                                layout::LayoutFrame frame,
                                const std::string& dir);
    bool initWith(const VisionCardState& vc,
                  const layout::LayoutRect& objectRect,
                  layout::LayoutFrame frame,
                  const std::string& dir);

    // The card's drawn rect in LAYOUT space (top-left origin) -- the run log's proof line.
    const layout::LayoutRect& drawnRect() const { return _rect; }
    // True when the VC is the anime family (not built yet; the caller reports it).
    bool animeFamily() const { return _anime; }

private:
    bool buildIllust(const VisionCardState& vc,
                     const layout::LayoutRect& objectRect,
                     layout::LayoutFrame frame,
                     const std::string& dir);
    bool buildAnime(const VisionCardState& vc,
                    const layout::LayoutRect& objectRect,
                    layout::LayoutFrame frame,
                    const std::string& dir);

    layout::LayoutRect _rect;
    bool _anime = false;
};
