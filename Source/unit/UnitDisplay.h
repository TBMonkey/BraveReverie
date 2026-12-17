// UnitDisplay -- one unit drawn on screen, in the client's own display modes.
// Why its own module: the client composes a unit's presence from pieces every scene re-assembled by hand -- the
// wait-anime factory (`GameUtils::getUnitWaitAnime` 0x19e6290 / 0x19e62a8), the action switch (`setUnitCgs` 0x19e61a0)
// and a scene-owned placement rule. `EdgeAnimePlayer` ports `EdgeAnime`; above it sits this layer, the one place a
// mode's constants and anchoring live, so two screens cannot disagree about a unit's feet (battle keeps its own until
// P4). Not modelled: the
// card's portrait, name frame, NV/EX, vision-card, skin, crown and badges.

#pragma once

#include "MainScene.h"
#include "UnitView.h"          // the instance view the card is built from
#include "core/UiPlacement.h"  // layout:: value types + the single y-flip boundary (LayoutFrame, placeNode*)

#include <string>

class EdgeAnimePlayer;

class UnitDisplay : public ax::Node
{
public:
    // The home dot, `HomeScene::setUnitDot` 0x1e54c44: feet at the row's LAYOUT bottom-centre
    // (`row.x + row.w*0.5`, `row.y + row.h`), scale 1.7, z from 0x2f5b758. `frame` = the parent page's frame.
    static UnitDisplay* createHomeDot(int unitId,
                                      const std::string& spriteDir,
                                      const layout::LayoutRect& row,
                                      layout::LayoutFrame frame,
                                      int slot);

    // The unit-detail stand, `setUnitAnime` 0x25c4980: rarity frame at `standRow` bottom-centre (scale 1.0,
    // added first) + wait anime at `charaRow` bottom-centre (scale `scale`); the CSV's standRow image is
    // not drawn by the client. `frame` = the parent page's frame.
    static UnitDisplay* createStand(int unitId,
                                    const std::string& spriteDir,
                                    const std::string& action,
                                    const layout::LayoutRect& standRow,
                                    const layout::LayoutRect& charaRow,
                                    layout::LayoutFrame frame,
                                    float scale,
                                    int rarity);

    // The party/list slot, `PartyUnitUI::setLayout` 0x1feec78: pedestal + `unit_ills` portrait + Lv trio + LEADER.
    // The node's origin is the row's LAYOUT top-left; card-local y grows DOWN in a top-origin frame
    // (`LayoutFrame{0.0f}`): layout `(u, v)` -> local scene `(u, -v)`; `frame` = the parent page's frame.
    static UnitDisplay* createStandThumb(const UnitView& view,
                                         const layout::LayoutRect& row,
                                         layout::LayoutFrame frame,
                                         float scale   = 1.0f,
                                         bool showLv   = true,
                                         bool isLeader = false);

    // The unit-list card, `UnitUI::setLayout` 0x1ac6d98 -- code, no CSV rows. `topLeft` = the card's TOP-LEFT as a
    // LAYOUT point against `frame` (the caller's page frame); card-local y grows DOWN in the same top-origin
    // frame as `createStandThumb`.
    static UnitDisplay* createCard(const UnitView& view,
                                   int listIndex,
                                   layout::LayoutFrame frame,
                                   layout::LayoutPoint topLeft,
                                   float scale,
                                   bool active);

    EdgeAnimePlayer* player() const { return _player; }
    const std::string& standFrame() const { return _standFrame; }
    // The card's Lv trio when `showLv` drew one -- the caller fades its GLYPHS against the unit name.
    ax::Node* lvNode() const { return _lv; }
    int phase() const { return _phase; }
    // The home dot's touch toggle: `HomeScene::touchEnded` (`0x1e50fc8`) reads `getActiveCgsID()`; if it is
    // idle (1) it switches the anime to standby (11), else back to idle. No screen change.
    void toggleStandby();
    bool armed() const;
    int unitId() const { return _unitId; }
    int slot() const { return _slot; }

private:
    bool initWithHomeDot(int unitId,
                         const std::string& spriteDir,
                         const layout::LayoutRect& row,
                         layout::LayoutFrame frame,
                         int slot);
    bool initWithStand(int unitId,
                       const std::string& spriteDir,
                       const std::string& action,
                       const layout::LayoutRect& standRow,
                       const layout::LayoutRect& charaRow,
                       layout::LayoutFrame frame,
                       float scale,
                       int rarity);
    bool initWithStandThumb(const UnitView& view,
                            const layout::LayoutRect& row,
                            layout::LayoutFrame frame,
                            float scale,
                            bool showLv,
                            bool isLeader);
    bool initWithCard(const UnitView& view,
                      int listIndex,
                      layout::LayoutFrame frame,
                      layout::LayoutPoint topLeft,
                      float scale,
                      bool active);
    static std::string standFrameName(int rarity);
    // `getUnitStandImageName`'s small family: `2` = `_small`, `3` = `_small_active` (dispatch byte table at
    // `0x2f38ce6`). The NV / NVP / master-card bases are the open extension.
    static std::string smallStandFrameName(int rarity, bool active);

    ax::Node* _lv            = nullptr;
    EdgeAnimePlayer* _player = nullptr;
    std::string _standFrame;
    int _phase  = 0;  // the home dot's setAnimeCounter stagger
    int _unitId = 0;
    int _slot   = -1;
};
