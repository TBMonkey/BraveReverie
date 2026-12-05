// SupportSelectScene -- the companion picker (`SupportSelectScene`, id 10015): the list between the mission
// detail and the departure page. Composition read from setLayout 0x2276220 / loadFiles 0x2275b04.
// Why its own module: it is the prep chain's one list screen; the departure page owns the loadout record.
// Cites: design/battle_prep/README.md §2-§3; the battle-prep design notes for the rows.
// Not modelled: the five server tab lists are one served list here; the Sort/Filter button flips its own state
// (the setting scene behind it is unbuilt); the own-unit branch and the row's summon/vision-card art are not drawn.

#pragma once

#include "UiScreenRouter.h"
#include "UiScrollList.h"
#include "party/PrepUi.h"

#include <functional>
#include <string>
#include <vector>

class SupportSelectScreen : public UiScreen
{
public:
    explicit SupportSelectScreen(prep::MissionContext mission);
    // The chosen companion (unit id + display name); unitId 0 = depart without one.
    std::function<void(int unitId, const std::string& name)> onChosen;
    std::function<void()> onBack;

    const char* debugName() const override { return "vortex-companion"; }
    const char* subHeaderKey() const override { return _key.c_str(); }
    void build(UiSlotHost& host) override;
    void teardown(UiSlotHost& host) override;
    // The probe's down/up walk, in design space: the list gesture first, then the page's controls, then Back.
    void touchAt(float x, float y);
    // A scripted drag/flick for the probe (the client's own gesture, not a jump).
    void dragAt(float x1, float y1, float x2, float y2);
    void scrollBy(float d) { _scroll.scrollBy(d); }

private:
    void choose(int index);
    void setFiltered(bool on);
    void tapList(const ax::Vec2& p);
    prep::MissionContext _mission;
    std::string _key;
    UiScene* _sub    = nullptr;
    UiScene* _header = nullptr;
    UiScene* _page   = nullptr;
    ax::Node* _pad   = nullptr;  // the pointer surface the list gesture rides
    UiScrollList _scroll;
    ax::EventListener* _tap = nullptr;
    std::vector<UiScene*> _rows;
    std::vector<int> _ids;
    std::vector<std::string> _names;
    bool _ownTile = false;  // the gated "Select your own unit" row
    // The sort band: `updateSortFilterButton` 0x22798c8 re-points ONE button (`reinforce_sort_btn`) between the
    // Sort/Filter and Filtered pairs, and `updateSortTypeLabel` 0x2276bb8 draws the order value beside it.
    ax::Sprite* _sortLabel = nullptr;
    ax::Node* _sortLabels  = nullptr;  // the Order/value pair, above the sub-header plate
    bool _filtered         = false;  // no SortFilter setting scene yet: `PROBE_SUPPORT_FILTERED=1` shows the red state
};
