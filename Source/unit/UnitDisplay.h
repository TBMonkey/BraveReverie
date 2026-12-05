// UnitDisplay -- one unit drawn on screen, in the client's own display modes.
// Why its own module: the client composes a unit's presence from pieces every scene re-assembled by hand -- the
// wait-anime factory (`GameUtils::getUnitWaitAnime` 0x19e6290 / 0x19e62a8), the action switch (`setUnitCgs` 0x19e61a0)
// and a scene-owned placement rule. `EdgeAnimePlayer` ports `EdgeAnime`; above it sits this layer, the one place a
// mode's constants and anchoring live, so two screens cannot disagree about a unit's feet (battle keeps its own until
// P4). Cites `unit_display.md`, `docs/analysis/FFBE_EDGEANIME_FORMAT.md` and `unit_data_layer.md`. Not modelled: the
// card's portrait, name frame, NV/EX, vision-card, skin, crown and badges (`unit_display.md` §6.3).

#pragma once

#include "MainScene.h"
#include "UnitView.h"  // the instance view the card is built from

#include <string>

class EdgeAnimePlayer;

class UnitDisplay : public ax::Node
{
public:
    // The home dot, from `HomeScene::setUnitDot` 0x1e54c44: feet at the row box's bottom-centre (`x + w*0.5`, `y + h`),
    // scale 1.7 (`fmov s2` of `0x3fd9999a`), per-slot draw order from its table at 0x2f5b758 = {1,3,11,2,10}. `row` is
    // Axmol space (`UiScene::layoutRect`), where `origin.y` IS the bottom edge.
    static UnitDisplay* createHomeDot(int unitId, const std::string& spriteDir, const ax::Rect& row, int slot);

    // The unit-detail stand, from `UnitDetailCommonScene::setUnitAnime(bool)` 0x25c4980: the stand frame
    // (`UnitRarityUtil::getUnitStandImageName` 0x1a84c68, arg 1 = large), `ANCHOR_MIDDLE_BOTTOM`, then the wait
    // anime at the row's bottom-centre; `scale` is the caller's (detail 1.8), `rarity` picks the frame (open for NV).
    static UnitDisplay* createStand(int unitId,
                                    const std::string& spriteDir,
                                    const std::string& action,
                                    const ax::Rect& row,
                                    float scale,
                                    int rarity);

    // The party/list slot, from `PartyUnitUI::setLayout` 0x1feec78 -> `UnitUI::setLayout` (the card): pedestal, the
    // STATIC `unit_ills_<id>.png` portrait, the Lv trio on the bottom rim (`setThumLv`) when `showLv` -- the
    // reinforcement portrait has none -- and `isLeader`'s wordmark at `W*0.5, H - 6` (`setThumLeaderIcon` 0x1feeea0).
    static UnitDisplay* createStandThumb(const UnitView& view,
                                         const ax::Rect& row,
                                         float scale   = 1.0f,
                                         bool showLv   = true,
                                         bool isLeader = false);

    // The unit-list card, from `UnitUI::setLayout` 0x1ac6d98 -- code, not a CSV row set (the client fetches no rows).
    // `topLeft` is the card's TOP-LEFT (= the stand's), card-space y growing DOWN; `listIndex` is the 1-based roster
    // position; the middle element is a VARIANT (status/Lv/No. -- `PROBE_CARD_NO=1`). See `unit_display.md` §6.3.
    static UnitDisplay* createCard(const UnitView& view,
                                   int listIndex,
                                   const ax::Vec2& topLeft,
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
    bool initWithHomeDot(int unitId, const std::string& spriteDir, const ax::Rect& row, int slot);
    bool initWithStand(int unitId,
                       const std::string& spriteDir,
                       const std::string& action,
                       const ax::Rect& row,
                       float scale,
                       int rarity);
    bool initWithStandThumb(const UnitView& view, const ax::Rect& row, float scale, bool showLv, bool isLeader);
    bool initWithCard(const UnitView& view, int listIndex, const ax::Vec2& topLeft, float scale, bool active);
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
