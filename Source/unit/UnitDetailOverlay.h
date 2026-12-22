// UnitDetailOverlay -- the canonical Status<->Detail overlay shared by the pushed UnitDetailScreen and
// PROBE_MODE=unitdetail: ONE in-scene overlay on the base page, two clear-and-rebuild pages, the fold as
// its ONLY data source. Formatting follows the contract's locked rules (fonts 0/1/2/6/0x2e; up/down/
// uplimit arrows; setLayoutStatusPer colours/caps; limit_max "/"+masterExt + optional "+overLimit"; the
// 28 px pitch; the stat mapping). Row usage hides/defers every unused CSV row.

#pragma once

#include "core/UiScene.h"  // UiScene + PointerPhase (the raw pointer stream the flick rule reads)
#include "unit/UnitDetailFold.h"
#include "unit/UnitView.h"

#include <string>
#include <vector>

namespace ss5
{
class Clip;
}

class UnitDetailOverlay : public ax::Node
{
public:
    enum class Page
    {
        Detail,
        Passive
    };

    // The fold is read ONCE here: every page font/arrow decision derives from it.
    static UnitDetailOverlay* create(const UnitView& view, const std::string& tag);

    /** Attach to the built base page: join its node tree above every base row, read the flick-area rect,
     *  register the overlay's touch targets, and apply `initial` ("" = closed; opens + logs otherwise). */
    void attach(UiScene* base, const std::string& initial);

    bool isOpen() const { return _open; }
    Page page() const { return _page; }

    /** The base page's activation handler delegates here; true = the overlay consumed the row. */
    bool handleActivate(const std::string& row);

    /** The base page's raw pointer rule (flick): true claims the DOWN so the move/up stream reaches it. */
    bool onPointer(PointerPhase phase, float sceneX, float sceneY);

    /** The `refreshLayout`/`onSceneVisible` equivalent: re-apply the active page from state. */
    void rebuild();

    void update(float dt) override;  // the SS5 arrow clip's clock (the facade owns it)

private:
    UnitDetailOverlay(const UnitView& view, std::string tag);
    void open(Page p);
    void close();
    bool goTo(Page p);
    void buildScene();
    void applyPageRows();
    void applyTitleSelection();
    void spawnArrowClip();
    static const char* pageName(Page p);

    UnitView _view;
    std::string _tag;
    UnitStatusBreakdown _bd;
    UiScene* _base              = nullptr;
    UiScene* _scene             = nullptr;  // owned by this node's tree; null until the first open
    float _anchorY              = 0.0f;     // base-layout `unit_detail_equip_resist_offset` y (loadFiles 0x25d5010)
    bool _anchorValid           = false;
    bool _open                  = false;
    Page _page                  = Page::Detail;
    bool _moreEnabled           = false;
    bool _clipTargetsRegistered = false;
    std::vector<ax::Node*> _detailNodes;   // code-built detail cells/arrows, page-scoped visibility
    std::vector<ax::Node*> _passiveNodes;  // code-built passive cells/arrows, page-scoped visibility
    // The flick rule's state (layout space; the rect comes from the base page's flick-area row).
    bool _flickDown = false;
    layout::LayoutRect _flickRect{};
    layout::LayoutPoint _flickStart{};
    layout::LayoutPoint _flickNow{};
    ax::RefPtr<ss5::Clip> _clip;
};