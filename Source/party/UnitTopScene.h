// UnitTopScene -- Manage Party (scene 200), reached from Home's Units footer icon. Construction read from
// UnitTopScene::loadFiles 0x26e7244 + UnitPartyCommon's loadLayout/setLayout family (PartyPrepScene renders
// a sibling substrate); the live chain was divined live with agent-apk (queue_detail AX-233b).
// Why its own module: the party screens' hub -- PartyPrepScene is the departure page, this manages the deck.
// Deck slots arrive resolved (layering keeps app's HostData out of this domain; MainScene resolves them).
// Not modelled: entry auto-pushes, picker taps, drag/swipe, party-type/slot-save-load, name edit, paging --
// each printed as deferred where it would have fired. A filled slot's submenu is UnitMenuScene.

#pragma once

#include "core/UiPlacement.h"
#include "core/UiScreenRouter.h"
#include "unit/UnitView.h"

#include <functional>
#include <vector>

// One display slot, resolved by the caller: getObject(deck) -> getObjectWithOrder(i) ->
// getObjectWithUserUnitID (addObject 0x26d0668), leader by memberType already applied.
struct UnitTopSlot
{
    UnitView view;
    bool filled = false;
    bool leader = false;
};

class UnitTopScreen : public UiScreen
{
public:
    UnitTopScreen(std::vector<UnitTopSlot> slots, int deckNo, bool mixAutoVisible);
    // Home (footer HOME tab or the sub-header Back): the play walk's return to the hub.
    std::function<void()> onBack;
    // A filled slot was tapped (the client's onSelectedUnit 0x26e89d8): the owner opens the unit menu
    // with the slot's index, resolved view, leader flag and stand rect (page layout space).
    std::function<void(int, const UnitView&, bool, layout::LayoutRect)> onOpenUnitMenu;

    const char* debugName() const override { return "unit-top"; }
    const char* subHeaderKey() const override { return "UNIT_TOP"; }
    void build(UiSlotHost& host) override;
    void teardown(UiSlotHost& host) override;
    void setInputEnabled(bool on) override;
    // The unit menu is up (AX-240a): the page + strip STAY visible behind the mask (the client keeps them;
    // only the legacy sub-header is replaced) and their input is gated by `_menuOpen`. The data is KEPT, not
    // destroyed -- the pop restores them via `setMenuOpen(false)`.
    void setMenuOpen(bool open);
    // The probe's walk, in design space: slots first, then the top buttons.
    void touchAt(float x, float y);
    // The probe's COMPLETE click at a LAYOUT-space point (top-left, y-down): the page's row walk, down
    // and up, exactly as PROBE_TOUCH drives `_ui`. Returns the row that consumed, "" when none.
    std::string probeClick(layout::LayoutPoint p);

private:
    void buildStrip();
    void buildBeastBoxes();  // the per-slot esper box, `PartyBeastUI::setLayout` 0x1fee17c
    UiScene* _sub    = nullptr;
    UiScene* _header = nullptr;
    UiScene* _page   = nullptr;
    ax::Node* _strip = nullptr;
    std::vector<UnitTopSlot> _slots;  // five display slots; resolved once, kept across teardowns
    int _deckNo          = -1;
    bool _mixAutoVisible = false;  // DefineMst UNIT_SYNTHESIZE_ALL_FLG (Top setLayout's sixth-button gate)
    bool _menuOpen       = false;  // the unit menu is up: page/sub input stays off even if the router toggles
};
