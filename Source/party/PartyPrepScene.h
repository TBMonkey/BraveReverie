// PartyPrepScene -- the departure page (`ReadyForMissionScene`, id 10010): one screen, four panels, the last
// step before the fight. Layouts from loadLayout 0x2368c00 + UnitPartyCommon::loadLayout 0x26cb1b4.
// Why its own module: it is the only screen that WRITES the battle's loadout (prep::Loadout) and the only one
// that edits the party; the picker overlay inside is the authored stand-in for the unit list.
// Cites: design/battle_prep/README.md §3; the battle-prep design notes for the panels.
// Not modelled: decks/save-load, carried items, the boss panel, the unit-menu popup, equipment, and the
// client's drag-to-swap (a slot tap opens the authored picker instead).

#pragma once

#include "UiScreenRouter.h"
#include "party/PrepUi.h"

#include <functional>
#include <string>
#include <vector>

class PartyPrepScreen : public UiScreen
{
public:
    explicit PartyPrepScreen(prep::MissionContext mission);
    std::function<void()> onBack;
    std::function<void()> onDepart;
    std::function<void()> onPickCompanion;  // the friend panel -> the companion picker

    const char* debugName() const override { return "vortex-party-prep"; }
    const char* subHeaderKey() const override { return _key.c_str(); }
    void build(UiSlotHost& host) override;
    void teardown(UiSlotHost& host) override;
    // The companion picker's result: kept on the screen so a return from the picker keeps the choice.
    void setCompanion(int unitId, const std::string& name);
    // The probe's down/up walk, in design space: the picker first (when open), then the page, then the Back.
    void touchAt(float x, float y);

private:
    void buildStrip();
    void drawCompanionLabels();  // the friend panel's title/name/rank, drawn the way `setLayoutFriendInfo` does
    void openPicker(int slot);
    void closePicker();
    void assign(int unitId);
    void fillLoadout();
    void depart();
    prep::MissionContext _mission;
    std::string _key;
    UiScene* _sub                 = nullptr;
    UiScene* _header              = nullptr;
    UiScene* _page                = nullptr;
    ax::Node* _strip              = nullptr;
    ax::Node* _picker             = nullptr;
    ax::EventListener* _pickerTap = nullptr;
    int _picking                  = -1;
    int _pressedCard              = -1;
    std::vector<int> _slots;      // five unit ids; 0 = empty
    std::vector<int> _pickerIds;  // the picker's card order -> unit id
    int _companionId = 0;
    std::string _companionName;
    float _cardX[4]{};
    float _cardY[2]{};
};
