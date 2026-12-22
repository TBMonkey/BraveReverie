// UnitDetailScreen -- the unit detail page pushed from UnitMenu (slice 1: the Status view).
// Why its own module: the client pushes `UnitDetailScene` over the menu (changeUnitDetailScene 0x26a9554,
// animate=1) and pops it with `backScene` 0x25cc81c (playCancelSe + pop); the host mirror is this screen +
// the route's deferred open/close in MainScene.cpp's RouterScreen. The STATUS composition is ONE canonical
// builder (`buildUnitDetailPage`) that PROBE_MODE=unitdetail also calls -- one artifact, two consumers.
// The Status<->Detail overlay rides the same builder (unit/UnitDetailOverlay). Not modelled: the Equip view,
// the four sections below the status block, the unit paging arrows, the library route -- each prints deferred.

#pragma once

#include "core/UiScreenRouter.h"
#include "unit/UnitView.h"

#include <functional>
#include <string>

class UiScene;
class UnitDetailOverlay;

// The page's knobs. The defaults are the client's own; PROBE_MODE=unitdetail overrides from its env.
struct UnitDetailPageOptions
{
    std::string tag = "UNITDETAIL";  // the loader's log prefix
    std::string badge;               // "role" | "job" | "both"; "" = follow UNIT_ROLE_TYPE_FLG
    float charaScale    = 1.8f;      // setUnitAnime 0x25c4980's own constant
    std::string action  = "idle";
    std::string overlay = "closed";  // the overlay's initial state: closed | detail | passive
};

struct UnitDetailPage
{
    UiScene* ui = nullptr;                 // null = the build failed (logged by the loader)
    std::string badge;                     // the presentation actually drawn
    UnitDetailOverlay* overlay = nullptr;  // the canonical overlay, attached to `ui` (null on build failure)
};

// The four-csv Status page: outer family + header + common + status, each in its own local space
// (unit_detail_screen.md §"What composes it"). Decorations included: the rarity stars repeated per rarity,
// the stand at the client's scale, the role/job badge. Prints the UNITDETAIL diagnostic lines.
UnitDetailPage buildUnitDetailPage(const UnitView& view, const UnitDetailPageOptions& opts);

class UnitDetailScreen : public UiScreen
{
public:
    UnitDetailScreen(int slot, UnitView view, int deckNo);
    // The client's `backScene` 0x25cc81c (playCancelSe + pop); the owner wires this to its close sequence.
    std::function<void()> onBack;

    const char* debugName() const override { return "unit-detail"; }
    void build(UiSlotHost& host) override;
    void teardown(UiSlotHost& host) override;
    void setInputEnabled(bool on) override;
    // The page, for the probe's click drive (null before build / after teardown).
    UiScene* ui() const { return _ui; }

private:
    void commitFavoriteChange();
    UiScene* _ui                = nullptr;
    UnitDetailOverlay* _overlay = nullptr;
    UnitView _view;
    int _slot             = -1;
    int _deckNo           = -1;
    int _favoriteSnapshot = 0;
};
