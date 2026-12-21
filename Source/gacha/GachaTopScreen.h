// GachaTopScreen -- the gacha banner list screen (client GachaTopScene, scene 700) for the Pilot B slice.
// Contract: docs/gacha_banner.md §8 (locked API) / §10 (acceptance). Stage 5 (WP-G2): the
// layout-driven screen -- the five consumed rows (§5), the three tab widgets, the per-item banner art /
// overlay / cost / description / date, scroll restore keyed per tab (§7). The PUBLIC API below is LOCKED;
// the private tail is implementation state only.

#pragma once

#include "core/UiScrollList.h"
#include "core/UiScreenRouter.h"
#include "gacha/GachaData.h"

#include <functional>
#include <map>
#include <vector>

class UiScene;

class GachaTopScreen : public UiScreen
{
public:
    explicit GachaTopScreen(gacha::GachaBannerList banners);
    std::function<void()> onBack;
    std::function<void(int)> onOpenDetail;  // §2h: banner-1 tap -> Detail (row.gachaId)
    const char* debugName() const override { return "gacha-top"; }
    int sceneId() const override { return 700; }
    void build(UiSlotHost& host) override;
    void teardown(UiSlotHost& host) override;
    void setInputEnabled(bool on) override;
    void setTab(gacha::GachaTab tab);
    gacha::GachaTab tab() const { return _tab; }
    void setSelectedBannerId(int gachaId);
    int selectedBannerId() const { return _selectedBannerId; }
    UiScene* ui() const { return _ui; }

private:
    UiScene* _ui  = nullptr;
    UiScene* _sub = nullptr;  // legacy sub-header (title plate + Back) on slot 101
    gacha::GachaBannerList _banners;
    gacha::GachaTab _tab  = gacha::GachaTab::Free;
    int _selectedBannerId = 0;

    // ---- Stage 5 implementation state (private; the public signatures above are locked, contract §8) ----
    UiScrollList _scroll;               // the shared ScrlLayer port over the §5 clip/bar rows
    std::map<int, float> _scrollByTab;  // §7.11: the +0x638 branch's keying -- scroll offset per tab
    std::map<int, int> _ownedCost;      // gachaId -> owned cost units; EMPTY = unmodeled (default HAVE)
    std::vector<const gacha::GachaBannerRow*> _visible;  // current-tab rows, dispOrder ascending
    std::vector<ax::Node*> _items;                       // per-item containers (rebuilt on setTab)
    std::vector<ax::Node*> _pressOverlays;               // per-item light overlay (hidden; shown while pressed)
    std::vector<float> _rowHeights;                      // per-row height (mixed banner bands)
    int _pressIndex       = -1;
    float _rowH           = 0.0f;     // item pitch = the banner art's natural height (§5 stack)
    ax::Node* _emptyLabel = nullptr;  // the empty-tab label (§7.1/§7.2)
    void applyTabFrames();
    void buildItems();
    void placeItems();
    void setPressOverlay(int index, bool on);
    void onBannerTap(int itemIndex);
};
