#include "party/SupportSelectScene.h"

#include "BitmapNumber.h"  // the client's BitmapLabelEx: the stats and the Lv digits
#include "ClientText.h"
#include "core/Log.h"
#include "HostData.h"    // session, playerState, unitView, companionRows
#include "Resolution.h"  // probeResW/H, layoutFamilyCsv
#include "core/UiChrome.h"
#include "core/UiPlacement.h"  // layout:: value types + the single y-flip boundary
#include "UnitDisplay.h"
#include "UnitView.h"
#include "res/ResourceProvider.h"

#include <algorithm>
#include <cstdio>
#include <sstream>

namespace
{
const char* kRowCsv =
    "cpk_extract/common_lang/resources/Ver273_resources_common/layout/reinforcement/layout_reinforcement_list.csv";
const char* kTabCsv =
    "cpk_extract/common_lang/resources/Ver273_resources_common/layout/reinforcement/layout_reinforcement_list_tab.csv";
// The window art the client's `ScrollBar::setLayout` 0x1f2e260 names (plain PNGs, not an atlas).
const res::Dir kBarArtDir("cpk_extract/apk/common/image/ui/window");
// The five tab arts, from the client's `TAB_IMAGE_NAME_TABLE` 0x3980360 (+"1.png" off / "2.png" on); tab 0 is
// the default selection (`SELECT_REINFORCEMENT_TAB_NO`), so it takes the "_2" frame.
const char* const kTabFrames[5] = {"quest_tab_favorite_2.png", "quest_tab_event1st_1.png", "quest_tab_event2nd_1.png",
                                   "quest_tab_enemy1st_1.png", "quest_tab_enemy2nd_1.png"};
constexpr float kRowPitch       = 168.0f;  // `ScrlObjectList::addObject` 0x22780a8: index × 168
// `BitmapLabelEx` fonts: `setThumLv` 0x19e2e98 asks for type 9 (`unit_num18_outline`) for the Lv digits; the stat
// rows carry 16 in the layout's font column, i.e. `unit_num16`.
const char* kLvNumFont   = unitNumberFontPath();
const char* kStatNumFont = "cpk_extract/apk/common/font/unit_num16.fnt";
const char* kFpNumFont   = "cpk_extract/apk/common/font/unit_num18.fnt";
const char* kRankNumFont = "cpk_extract/apk/common/font/common_num20.fnt";

// The CSV's own row box, top-left y. `UiScene` builds a node only for rows with art or text, so a bare text
// row (`view_order`) is not a built row query; the file still carries the box the client puts the label at.
bool csvRowRect(const std::string& path, const char* name, ax::Rect& out)
{
    std::istringstream in(ax::FileUtils::getInstance()->getStringFromFile(path));
    std::string line;
    while (std::getline(in, line))
    {
        if (line.empty())
            continue;
        std::vector<std::string> f;
        std::stringstream ss(line);
        std::string cell;
        while (std::getline(ss, cell, ','))
            f.push_back(cell);
        if (f.size() < 6 || f[5] != name)
            continue;
        out = ax::Rect(std::stof(f[0]), std::stof(f[1]), std::stof(f[2]), std::stof(f[3]));
        return true;
    }
    return false;
}
}  // namespace

SupportSelectScreen::SupportSelectScreen(prep::MissionContext mission) : _mission(std::move(mission))
{
    // The title the sub-header carries is `MISSION_SUPPORT_SELECT`, not the mission name: the router's key
    // compares the title AND the plate, so the mission -> companion trip is a title change (a 424 px slide).
    _key = uiText("MISSION_SUPPORT_SELECT") + "|map";
}

void SupportSelectScreen::build(UiSlotHost& host)
{
    prep::loadPrepAssets();
    for (int s : {1, 100})
        host.slot(s)->removeAllChildren();
    host.setOrigin({0.0f, 0.0f});
    const ax::Vec2 win = {probeResW(), probeResH()};
    if (!drawCommonGround(host, win))
        host.slot(1)->addChild(ax::LayerColor::create(ax::Color32(20, 26, 46, 255), win.x, win.y));

    _header = host.chrome().ensureHeader();
    host.chrome().slideInHeader();
    host.chrome().ensureFooter();
    host.chrome().slideInFooter();
    _sub = makeLegacySubHeader("PREP_SUPPORT_SUB", uiText("MISSION_SUPPORT_SELECT"), 0.0f, "locationnamebg.png");
    if (_sub != nullptr)
    {
        host.slot(UiSlotHost::kSubHeaderSlot)->addChild(_sub);
        _sub->setOnActivate([this](const std::string& row) {
            if (row == "sub_header_back_btn" && onBack)
                onBack();
        });
    }

    UiLayoutConfig cfg;
    cfg.tag                   = "PREP_SUPPORT";
    cfg.designH               = probeResH();
    cfg.fontPath              = ClientText::defaultFontPath();
    const std::string pageCsv = layoutFamilyCsv(prep::reinforcementLayoutDir(), "layout_reinforcement_list");
    const std::string tabCsv  = res::path(kTabCsv);
    cfg.csvs                  = {pageCsv, tabCsv};
    cfg.sections              = {{tabCsv, "reinforcement_list_tab_offset"}};
    cfg.hidden  = {"frame_offset", "reinforce_update_countdown_text", "reinforce_update_later_text",
                   "reinforce_update_sec_text",
                   // `reinforce_sort` has no string in the binary (never drawn); the update button only exists
                   // while a countdown does. Built blind they were two of the three blank blue buttons.
                   "reinforce_sort", "reinforce_update_btn", "view_info", "view_order"};
    cfg.buttons = {{"reinforce_sort_btn", "button_mini1.png", "button_mini2.png"},
                   {"reinforce_update_btn", "button_mini1.png", "button_mini2.png"}};
    _page       = UiScene::create(cfg);
    if (_page == nullptr)
    {
        printf("PREP: SupportSelectScene build FAILED (layout %s)\n", cfg.csvs[0].c_str());
        return;
    }
    _page->setButtonSe("se_system_common_ok_1");  // tab/sort/back presses (the row list owns the drag)
    host.slot(1)->addChild(_page);
    for (int i = 0; i < 5; ++i)
        _page->setRowFrame("reinforcement_list_tab_" + std::to_string(i + 1), kTabFrames[i]);

    // Sort band: `updateSortTypeLabel` 0x2276bb8 writes `SORT_TYPE` plus the order at `view_order` (order 0 =
    // `FRIEND_SORT_LASTPLAY` here); `updateSortFilterButton` 0x22798c8 drives one button at `reinforce_sort_btn`.
    ax::Rect vr;
    if (csvRowRect(pageCsv, "view_order", vr))
    {
        // The CSV row is a TOP-LEFT layout rect; both labels are placed through the layout boundary (no y-flip).
        const auto frame = _page != nullptr ? _page->frame() : layout::LayoutFrame::root(probeResH());
        auto* caption    = ClientText::createLabel(uiText("SORT_TYPE"), 16.0f, ax::Color32(222, 226, 234, 255));
        if (caption != nullptr)
        {
            layout::placeNodeAnchor(caption, frame, {vr.origin.x, vr.origin.y}, {0.0f, 1.0f});
            // The sort band sits UNDER the map sub-header's plate (167..247 against 151..223), and the
            // client still shows these labels over it -- so they ride the sub-header's slot, above the plate.
            _sortLabels = ax::Node::create();
            _sortLabels->setPosition({0.0f, 0.0f});
            _sub->getParent()->addChild(_sortLabels, 3);
            _sortLabels->addChild(caption, 0);
        }
        // The value's Color3B is a static at 0x3b99e34 in .bss; this hue is a stand-in until it is sampled.
        auto* value = ClientText::createLabel(uiText("FRIEND_SORT_LASTPLAY"), 16.0f, ax::Color32(255, 150, 40, 255));
        if (value != nullptr)
        {
            layout::placeNodeAnchor(value, frame, {vr.origin.x, vr.origin.y + 17.0f}, {0.0f, 1.0f});
            if (_sortLabels != nullptr)
                _sortLabels->addChild(value, 0);
        }
    }
    if (const auto br = _page->resolveRowRect("reinforce_sort_btn", {}))
    {
        _sortLabel = ax::Sprite::createWithSpriteFrameName("minibutton_label_sortfilter.png");
        if (_sortLabel != nullptr)
        {
            layout::placeNodeAnchor(_sortLabel, _page->frame(), br->center(), {0.5f, 0.5f});
            _page->addChild(_sortLabel, 2);
        }
        else if (logx::once("minibutton_label_sortfilter.png"))
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       "PREP_SUPPORT: minibutton_label_sortfilter.png UNRESOLVED - the button draws blank",
                       {{"logical", "minibutton_label_sortfilter.png"}, {"kind", "sprite_frame"}});
    }
    if (envStr("PROBE_SUPPORT_FILTERED", "0") == "1")
        setFiltered(true);  // the probe's red-state capture
    _page->setOnActivate([this](const std::string& row) {
        if (row == "support_none")
        {
            printf("PREP_SUPPORT: 'Depart without companion' (%s) -> the departure page\n",
                   uiText("MISSION_SUPPORT_NOT_SELECT").c_str());
            choose(-1);
        }
        else if (row == "reinforce_sort_btn")
        {
            setFiltered(!_filtered);
            printf("PREP_SUPPORT: sort/filter -> %s (the SortFilter setting scene 0x227b56c is not wired)\n",
                   _filtered ? "Filtered" : "Sort/Filter");
        }
        else
            printf("PREP_SUPPORT: %s - the server's tab/sort lists are not wired in this pass\n", row.c_str());
    });
    for (int i = 0; i < 5; ++i)
        if (const auto r = _page->resolveRowRect("reinforcement_list_tab_" + std::to_string(i + 1), {}))
            _page->addTouchTarget("tab_" + std::to_string(i + 1), *r);
    if (const auto sr = _page->resolveRowRect("reinforce_sort_btn", {}))
        _page->addTouchTarget("reinforce_sort_btn", *sr);

    // The list: the client's clip/bar rows are the geometry; the scroller is the shared `ScrlLayer` port.
    UiScrollList::Spec spec;
    spec.frame          = _page->frame();
    const auto clipRect = _page->resolveRowRect("reinforcement_list_scroll_clip", {});
    const auto barRect  = _page->resolveRowRect("reinforcement_list_scroll_bar", {});
    if (!clipRect.has_value() || !barRect.has_value())
    {
        if (logx::once("reinforcement_list_scroll_clip"))
            // Two rows, two records: `also` would hide the second miss from any count, and the count is the point.
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       "PREP_SUPPORT: the scroll clip row is MISSING -- the list keeps its first page only",
                       {{"logical", "reinforcement_list_scroll_clip"}, {"kind", "csv_row"}});
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   "PREP_SUPPORT: the scroll bar row is MISSING -- the list draws no bar",
                   {{"logical", "reinforcement_list_scroll_bar"}, {"kind", "csv_row"}});
    }
    if (clipRect.has_value())
        spec.clip = *clipRect;
    if (barRect.has_value())
        spec.bar = *barRect;
    spec.rowHeight = kRowPitch;
    spec.barArtDir = kBarArtDir;
    _scroll.init(host.slot(1), spec);

    // The rows: the synthetic server's authored companion list (the emulator harness's export), the same
    // rows its `GetReinforcementInfoRequest` reply carries. Stats/esper/VC are the server's derivation.
    const std::string handle = session().str("handleName");
    _rows.clear();
    _ids.clear();
    _names.clear();
    const auto& comps = companionRows();
    for (std::size_t i = 0; i < comps.size(); ++i)
    {
        const CompanionRow& c = comps[i];
        const UnitView v      = unitView(c.unitId);
        if (!v.found)
        {
            const std::string logical = std::to_string(c.unitId);
            if (logx::once(logical))
                logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                           logx::fmt("PREP_SUPPORT: row %zu unit %d has no master row -- skipped", i + 1, c.unitId),
                           {{"logical", logical}, {"kind", "master_row"}, {"row", std::to_string(i + 1)}});
            continue;
        }
        UiLayoutConfig rcfg;
        rcfg.tag      = "PREP_SUPPORT_ROW";
        rcfg.designH  = probeResH();
        rcfg.fontPath = ClientText::defaultFontPath();
        rcfg.csvs     = {res::path(kRowCsv)};
        rcfg.hidden   = {
            "reinforcement_frame_on", "reinforcement_visioncard", "reinforcement_smn_frame", "reinforcement_emblem",
            "reinforcement_hp_plus",  "reinforcement_hp_arrow",   "reinforcement_mp_plus",   "reinforcement_mp_arrow",
            "reinforcement_atk_plus", "reinforcement_atk_arrow",  "reinforcement_def_plus",  "reinforcement_def_arrow",
            "reinforcement_int_plus", "reinforcement_int_arrow",  "reinforcement_mnd_plus",  "reinforcement_mnd_arrow"};
        rcfg.texts = {{"reinforcement_unit_name", v.master.hasEn ? v.master.nameEn : v.master.nameJp},
                      {"reinforcement_player_name", c.handle},
                      {"reinforcement_user_rank_num", ""},
                      // The stat values are bitmap labels (below); the TTF row label stays EMPTY so the row keeps
                      // its rect and draws nothing.
                      {"reinforcement_hp", ""},
                      {"reinforcement_mp", ""},
                      {"reinforcement_atk", ""},
                      {"reinforcement_def", ""},
                      {"reinforcement_int", ""},
                      {"reinforcement_mnd", ""},
                      {"reinforcement_friend_point", ""}};
        // The string rows take the List path's `TextManager::adjustFontSize` (max(size,6)-5): the CSV asks
        // 18/24/22, the client draws 13/19/17. The stat numbers are bitmap labels there and keep the CSV size.
        for (const auto& [row, size] : {std::pair<const char*, float>{"reinforcement_unit_name", 13.0f},
                                        std::pair<const char*, float>{"reinforcement_player_name", 19.0f},
                                        std::pair<const char*, float>{"reinforcement_user_rank_num", 17.0f}})
        {
            rcfg.labelSpecs[row].hasFontSize = true;
            rcfg.labelSpecs[row].pointSize   = size;
        }
        // The player name: `getPoint(4)` (0x227297c) = ANCHOR_MIDDLE_LEFT of its 170,11,192x30 row, align 4 =
        // v-centre only (0x1a3074c): left edge 170, centred on y=26. Font 24 -> `adjustFontSize` 19.
        rcfg.labelSpecs["reinforcement_player_name"].ax    = 0.0f;
        rcfg.labelSpecs["reinforcement_player_name"].ay    = 0.5f;
        rcfg.labelSpecs["reinforcement_player_name"].align = 4;
        // p9 = 5 (centre) over the 15,140,120x20 box, p10 = 16 -> adjustFontSize 11 (`ReinforcementObj::setLayout`);
        // fitted to the box so long names stay on `nameplate_item.png` (left/top at 13 ran off the tile).
        rcfg.labelSpecs["reinforcement_unit_name"].ax        = 0.5f;
        rcfg.labelSpecs["reinforcement_unit_name"].ay        = 0.5f;
        rcfg.labelSpecs["reinforcement_unit_name"].align     = 5;
        rcfg.labelSpecs["reinforcement_unit_name"].pointSize = ClientText::fitFontSize(
            rcfg.texts["reinforcement_unit_name"], ClientText::defaultFontPath(), 11.0f, 20.0f, 118.0f);
        rcfg.labelSpecs["reinforcement_unit_name"].hasFontSize = true;
        auto* rowUi                                            = UiScene::create(rcfg);
        if (rowUi == nullptr)
            continue;
        if (const auto stand = rowUi->resolveRowRect("reinforcement_unit_stand", {}))
        {
            // The row's own stand art is the generic plate; the client replaces it per rarity (`setThumUnitStand`)
            // and draws the STATIC `unit_ills` portrait over it, so the CSV sprite goes and the card art comes.
            rowUi->setRowVisible("reinforcement_unit_stand", false);
            // The card's origin is the row's layout top-left; the flip lives in UnitDisplay's placement.
            if (auto* thumb = UnitDisplay::createStandThumb(v, *stand, rowUi->frame()))
                rowUi->addChild(thumb, 1);
            for (const char* nameRow : {"reinforcement_name_plate", "reinforcement_unit_name"})
                if (auto* n = rowUi->firstNode(nameRow))
                    n->setLocalZOrder(2);
            // The name tile alternates with `Lv NN` (`setThumLv` 0x19e2e98, `unit_chara_label_lv.png` + the level
            // number): plate+name fade out first, the Lv group fades in first.
            if (auto* group = ax::Node::create())
            {
                const layout::LayoutRect plate =
                    rowUi->resolveRowRect("reinforcement_name_plate", {}).value_or(layout::LayoutRect{});
                auto* icon = ax::Sprite::createWithSpriteFrameName("unit_chara_label_lv.png");
                auto* num  = BitmapNumber::create(res::path(kLvNumFont), std::to_string(c.level));
                if (icon != nullptr && num != nullptr)
                {
                    // `setThumLv`: icon at (x, y+4) and number at (x + iconW - 7, y), both ANCHOR_TOP_LEFT --
                    // the number's top sits 4 px below the icon's.
                    const float capW = icon->getContentSize().width;
                    icon->setAnchorPoint({0.0f, 1.0f});
                    icon->setPosition({0.0f, 13.0f});
                    num->setAnchorPoint({0.0f, 1.0f});
                    num->setPosition({capW - 7.0f, 9.0f});
                    group->addChild(icon);
                    group->addChild(num);
                    const float w = capW + num->textWidth() - 7.0f;
                    layout::placeNodeAnchor(group, rowUi->frame(),
                                            {plate.x + plate.w * 0.5f - w * 0.5f, plate.y + plate.h * 0.5f},
                                            {0.0f, 0.0f});
                    rowUi->addChild(group, 3);
                    // `BitmapNumber` composes glyph sprites, so the fade targets them (an `ax::Node` has no
                    // opacity); the icon is a Sprite and takes it directly.
                    for (auto* child : num->getChildren())
                        if (auto* sp = dynamic_cast<ax::Sprite*>(child))
                        {
                            sp->setOpacity(0);
                            ClientText::runNameLevelFade(sp, false);
                        }
                    icon->setOpacity(0);
                    ClientText::runNameLevelFade(icon, false);
                }
                for (const char* nameRow : {"reinforcement_name_plate", "reinforcement_unit_name"})
                    if (auto* n = rowUi->firstNode(nameRow))
                        ClientText::runNameLevelFade(n, true);
            }
        }
        // `reinforcement_user_rank_num`: `getOrCreateSpriteBatchNodeCacheKey(0x14, ...)` at 0x22712b0 fixes the font
        // id at 20 = `common_num20` (FONT_RESOURCE_PATH), created TOP_LEFT in the row's box.
        if (const auto rr = rowUi->resolveRowRect("reinforcement_user_rank_num", {}))
            if (auto* rank = BitmapNumber::create(res::path(kRankNumFont), std::to_string(c.teamLv)))
            {
                layout::placeNodeAnchor(rank, rowUi->frame(), {rr->x, rr->y}, {0.0f, 1.0f});
                rowUi->addChild(rank, 2);
            }
        // `reinforcement_friend_point`: "+" + the per-row value (`setLayout` param_3), `createBitmapLabelEx(6, ...)`
        // = `unit_num18` (FONT_RESOURCE_PATH index 6).
        if (const auto fr = rowUi->resolveRowRect("reinforcement_friend_point", {}))
            if (auto* fp = BitmapNumber::create(res::path(kFpNumFont), "+" + std::to_string(10)))
            {
                layout::placeNodeAnchor(fp, rowUi->frame(), {fr->x, fr->y}, {0.0f, 1.0f});
                rowUi->addChild(fp, 2);
            }
        // The stat values are `BitmapLabelEx` in the client (`createBitmapLabelEx(rowName, ..., ANCHOR_TOP_RIGHT)`):
        // font 16 from the row's own column, right-aligned in the row's box, not TTF.
        for (const auto& [rowName, value] : {std::pair<const char*, int>{"reinforcement_hp", c.hp},
                                             std::pair<const char*, int>{"reinforcement_mp", c.mp},
                                             std::pair<const char*, int>{"reinforcement_atk", c.atk},
                                             std::pair<const char*, int>{"reinforcement_def", c.def},
                                             std::pair<const char*, int>{"reinforcement_int", c.mag},
                                             std::pair<const char*, int>{"reinforcement_mnd", c.spr}})
        {
            const auto sr = rowUi->resolveRowRect(rowName, {});
            if (!sr.has_value())
                continue;
            if (auto* num = BitmapNumber::create(res::path(kStatNumFont), std::to_string(value)))
            {
                layout::placeNodeAnchor(num, rowUi->frame(), {sr->x + sr->w, sr->y}, {1.0f, 1.0f});
                rowUi->addChild(num, 2);
            }
        }
        // Row `i`'s frame top lands on layout y = i × 168 inside the content's top-origin frame (the client's
        // placement): the row's own extent is the design height, anchored bottom-left in its own scene space.
        rowUi->setInputEnabled(false);  // the list owns the gesture: a drag must not fire a row
        _scroll.placeContentNode(rowUi, {4.0f, static_cast<float>(i) * kRowPitch}, {probeResW(), probeResH()},
                                 {0.0f, 0.0f});
        _rows.push_back(rowUi);
        _ids.push_back(c.unitId);
        _names.push_back(v.master.hasEn ? v.master.nameEn : v.master.nameJp);
    }

    // The pointer surface: a canvas-sized node above the page that carries the list gesture. Returning false
    // lets the page's own listener take taps the list did not claim (the "depart without companion" control).
    _pad = ax::Node::create();
    _pad->setContentSize({win.x, win.y});
    host.slot(1)->addChild(_pad, 50);
    // The pad rides the page's slot at the origin: its local scene space IS the page's layout frame.
    const auto frame   = _page->frame();
    auto* tap          = ax::PointerEventListener::create();
    tap->onPointerDown = [this, pad = _pad, frame](ax::PointerEvent* e) {
        const auto p = layout::fromScenePoint(pad->convertToNodeSpace(e->getWorldPoint()), frame);
        if (!_scroll.startDrag(p))
            return false;
        _scroll.dragTo(p);
        return true;
    };
    tap->onPointerMove = [this, pad = _pad, frame](ax::PointerEvent* e) {
        if (_scroll.isDragging())
            _scroll.dragTo(layout::fromScenePoint(pad->convertToNodeSpace(e->getWorldPoint()), frame));
    };
    tap->onPointerUp = [this, pad = _pad, frame](ax::PointerEvent* e) {
        if (!_scroll.isDragging())
            return;
        const auto p = layout::fromScenePoint(pad->convertToNodeSpace(e->getWorldPoint()), frame);
        if (_scroll.endDrag(p))
            tapList(p);
    };
    tap->onPointerCancel = [this](ax::PointerEvent*) { _scroll.cancelDrag(); };
    ax::Director::getInstance()->getEventDispatcher()->addEventListenerWithSceneGraphPriority(tap, _pad);
    _tap = tap;

    // The client's two action rows are the LAST entries of the same list (`drawUnitList` 0x2277f4c): the own-unit
    // row (from `layout_selectAlly_list.csv`, gated at +0xd3) and the no-fellow row at the next index, each 632x168.
    int index              = static_cast<int>(_rows.size());
    const char* ownTileEnv = std::getenv("PROBE_OWN_UNIT_TILE");
    _ownTile               = ownTileEnv == nullptr || std::string(ownTileEnv) != "0";
    const auto addTile     = [&](const char* frame, const std::string& text, float size, int row) {
        auto* s = ax::Sprite::createWithSpriteFrameName(frame);
        if (s == nullptr)
        {
            if (logx::once(frame))
                logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                           logx::fmt("PREP_SUPPORT: tile frame '%s' UNRESOLVED", frame),
                           {{"logical", frame}, {"kind", "sprite_frame"}});
            return;
        }
        // The tile's top sits at (row+1) × pitch minus its own height; the caption centres on the tile's box.
        const auto tileTop = static_cast<float>(row + 1) * kRowPitch - s->getContentSize().height;
        const auto drawn   = layout::LayoutSize{s->getContentSize().width, s->getContentSize().height};
        _scroll.placeContentNode(s, {4.0f, tileTop}, drawn, {0.0f, 0.0f});
        if (auto* l = ClientText::createLabel(text, size, ax::Color32(255, 255, 255, 255)))
            _scroll.placeContentNode(l, {4.0f, static_cast<float>(row) * kRowPitch}, drawn, {0.5f, 0.5f});
    };
    if (_ownTile)
        addTile("list_selectAlly_frame.png", uiText("SELECT_OWNUNIT_BUTTON"), 15.0f, index++);
    addTile("list_nofellow_frame.png", uiText("MISSION_SUPPORT_NOT_SELECT"), 19.0f, index++);
    _scroll.setRows(index);
    printf(
        "PREP_SUPPORT: SupportSelectScene - 5 tabs (tab 1 selected), %zu served row(s) from the companion list;"
        " clip %.0fx%.0f, pitch %.0f, scroll %.0f/%.0f\n",
        _rows.size(), spec.clip.w, spec.clip.h, kRowPitch, _scroll.scrollPx(), _scroll.maxScroll());
    host.dump(debugName());
}

void SupportSelectScreen::setFiltered(bool on)
{
    _filtered = on;
    if (_page != nullptr)
        _page->setButtonFrame("reinforce_sort_btn", on ? "button_mini_red1.png" : "button_mini1.png");
    if (_sortLabel != nullptr)
        if (auto* sf = ax::SpriteFrameCache::getInstance()->getSpriteFrameByName(
                on ? "minibutton_label_filtering.png" : "minibutton_label_sortfilter.png"))
            _sortLabel->setSpriteFrame(sf);
}

void SupportSelectScreen::tapList(layout::LayoutPoint p)
{
    const int index  = _scroll.rowAt(p);
    const int served = static_cast<int>(_rows.size());
    if (index < 0)
    {
        printf("PREP_SUPPORT_TOUCH: (%.0f,%.0f) -> (no row)\n", p.x, p.y);
        return;
    }
    if (index < served)
    {
        printf("PREP_SUPPORT_TOUCH: (%.0f,%.0f) -> row %d\n", p.x, p.y, index + 1);
        choose(index);
        return;
    }
    if (_ownTile && index == served)
    {
        // The client opens `UnitChangeScene` (tag BASE+0xbc1) to pick one of the player's own units.
        printf("PREP_SUPPORT: 'Select your own unit' (%s) -- UnitChangeScene is not built\n",
               uiText("SELECT_OWNUNIT_BUTTON").c_str());
        return;
    }
    printf("PREP_SUPPORT: 'Depart without companion' (%s)\n", uiText("MISSION_SUPPORT_NOT_SELECT").c_str());
    choose(-1);
}

void SupportSelectScreen::choose(int index)
{
    if (index < 0)
    {
        if (onChosen)
            onChosen(0, std::string());
        return;
    }
    if (index >= static_cast<int>(_ids.size()))
        return;
    printf("PREP_SUPPORT: row %d -> unit %d '%s' (the client proceeds on the tap: changeMissionReadyScene)\n",
           index + 1, _ids[index], _names[index].c_str());
    if (onChosen)
        onChosen(_ids[index], _names[index]);
}

void SupportSelectScreen::dragAt(float x1, float y1, float x2, float y2)
{
    const auto frame = _page != nullptr ? _page->frame() : layout::LayoutFrame::root(probeResH());
    const auto p1    = layout::fromScenePoint({x1, y1}, frame);
    const auto p2    = layout::fromScenePoint({x2, y2}, frame);
    if (!_scroll.startDrag(p1))
    {
        printf("PREP_SUPPORT_DRAG: (%.0f,%.0f) is outside the clip/bar\n", x1, y1);
        return;
    }
    _scroll.dragTo({p1.x + (p2.x - p1.x) * 0.25f, p1.y + (p2.y - p1.y) * 0.25f});
    _scroll.dragTo({p1.x + (p2.x - p1.x) * 0.50f, p1.y + (p2.y - p1.y) * 0.50f});
    _scroll.dragTo({p1.x + (p2.x - p1.x) * 0.75f, p1.y + (p2.y - p1.y) * 0.75f});
    _scroll.dragTo(p2);
    const bool tap = _scroll.endDrag(p2);
    printf("PREP_SUPPORT_DRAG: (%.0f,%.0f) -> (%.0f,%.0f) tap=%d scroll=%.0f/%.0f\n", x1, y1, x2, y2, tap ? 1 : 0,
           _scroll.scrollPx(), _scroll.maxScroll());
}

void SupportSelectScreen::touchAt(float x, float y)
{
    const auto frame = _page != nullptr ? _page->frame() : layout::LayoutFrame::root(probeResH());
    const auto p     = layout::fromScenePoint({x, y}, frame);
    if (_scroll.startDrag(p))
    {
        _scroll.dragTo(p);
        if (_scroll.endDrag(p))
            tapList(p);
        else
            printf("PREP_SUPPORT_TOUCH: (%.0f,%.0f) -> scroll to %.0f\n", x, y, _scroll.scrollPx());
        return;
    }
    if (_page != nullptr)
    {
        const std::string took = _page->handleTouchAt(p);
        if (!took.empty())
        {
            printf("PREP_SUPPORT_TOUCH: (%.0f,%.0f) -> %s\n", x, y, took.c_str());
            _page->handlePointerUp(p);
            return;
        }
    }
    if (_sub != nullptr)
    {
        const std::string took = _sub->handleTouchAt(p);
        printf("PREP_SUPPORT_TOUCH: (%.0f,%.0f) -> %s\n", x, y, took.empty() ? "(nothing consumed it)" : took.c_str());
        _sub->handlePointerUp(p);
    }
}

void SupportSelectScreen::teardown(UiSlotHost& host)
{
    if (_tap != nullptr)
    {
        ax::Director::getInstance()->getEventDispatcher()->removeEventListener(_tap);
        _tap = nullptr;
    }
    for (int s : {1, 100})
        host.slot(s)->removeAllChildren();
    _sub        = nullptr;
    _header     = nullptr;
    _page       = nullptr;
    _pad        = nullptr;
    _sortLabel  = nullptr;
    _sortLabels = nullptr;
    _rows.clear();
    _ids.clear();
    _names.clear();
}
