// UnitTopScene.cpp -- Manage Party (200). See the header for the module's contract.
//
// Layout order mirrors the client's: UnitTopScene::loadFiles (disp layout_unitTop + layout_party.csv under
// the 'party_bg_offset' anchor, then UnitPartyCommon::loadFiles' commons) and UnitPartyCommon::loadLayout
// (disp layout_mission_start + layout_mission_start_party.csv). The expedition/parade/unitList commons the
// base loadFiles also registers feed the picker/list scenes, not this page's rows, and are deferred with
// them. Atlases follow loadFiles' pair list; the prep table (loadPrepAssets) already carries unit3/common.

#include "party/UnitTopScene.h"

#include "core/ClientText.h"
#include "core/Log.h"
#include "core/UiChrome.h"
#include "core/UiPlacement.h"  // layout:: value types + placeNodeAnchor (the single y-flip boundary)
#include "core/Resolution.h"   // layoutFamilyCsv, probeResW/H
#include "party/PrepUi.h"
#include "res/ResourceProvider.h"
#include "unit/PartyBeastUI.h"
#include "unit/UnitDisplay.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace
{
struct Paths
{
    Paths()
    {
        static std::string unitTop, partyArea, missionFamily, missionParty;
        unitTop       = layoutFamilyCsv("layout/unit", "layout_unitTop");
        partyArea     = res::file("layout/unit", "layout_party.csv");
        missionFamily = layoutFamilyCsv(prep::missionLayoutDir(), "layout_mission_start");
        missionParty  = res::file(prep::missionLayoutDir(), "layout_mission_start_party.csv");
        kUnitTopCsv   = unitTop.c_str();
        kPartyCsv     = partyArea.c_str();
        kFamilyCsv    = missionFamily.c_str();
        kMissionCsv   = missionParty.c_str();
    }
    const char* kUnitTopCsv = nullptr;
    const char* kPartyCsv   = nullptr;
    const char* kFamilyCsv  = nullptr;
    const char* kMissionCsv = nullptr;
};
const Paths& paths()
{
    static const Paths p;
    return p;
}

// UnitPartyScrlObj::addObject 0x26d0668: `i * 125.0` from the stand row; five slots a page.
constexpr float kSlotPitch = 125.0f;
constexpr int kSlotCount   = 5;

// loadFiles' atlas pairs the prep table does not carry: common3, unit2, shop (unit3/common/unit are prep's).
// Resolved through the provider's logical namespace (ui/), never a physical root.
void loadExtraAtlases()
{
    auto* frames        = ax::SpriteFrameCache::getInstance();
    const auto loadPair = [&](const char* logicalDir, const char* plistName, const char* pngName) {
        const std::string plist = res::file(logicalDir, plistName);
        const std::string png   = res::file(logicalDir, pngName);
        if (plist.empty() || png.empty())
        {
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("UNITTOP: atlas MISSING %s/%s", logicalDir, plistName),
                       {{"logical", std::string(logicalDir) + "/" + plistName}, {"kind", "atlas"}});
            return;
        }
        frames->addSpriteFramesWithFile(plist, png);
    };
    loadPair("ui/common", "common3.plist", "common3.png");
    loadPair("ui/unit", "unit2.plist", "unit2.png");
    loadPair("ui/shop", "shop.plist", "shop.png");
}
}  // namespace

UnitTopScreen::UnitTopScreen(std::vector<UnitTopSlot> slots, int deckNo, bool mixAutoVisible)
    : _slots(std::move(slots)), _deckNo(deckNo), _mixAutoVisible(mixAutoVisible)
{
    _slots.resize(kSlotCount);
}

void UnitTopScreen::build(UiSlotHost& host)
{
    prep::loadPrepAssets();
    loadExtraAtlases();
    paths();
    // Top-level route on the outer rack: ground in slot 1 (client base layer, persists across changes),
    // work content in the slide band (slot 3), sub-header 101, chrome 104/106.
    for (int s : {3, UiSlotHost::kSubHeaderSlot})
        host.slot(s)->removeAllChildren();
    host.setOrigin({0.0f, 0.0f});
    const ax::Vec2 win = {probeResW(), probeResH()};
    if (!drawCommonGround(host, win))
        host.slot(1)->addChild(ax::LayerColor::create(ax::Color32(18, 22, 38, 255), win.x, win.y));

    _header = host.chrome().ensureHeader();
    host.chrome().slideInHeader();
    // Default pagetitlebg plate (setSubHeader), not prep's map-screen locationnamebg alias.
    _sub = makeLegacySubHeader("UNITTOP_SUB", uiText("UNIT_TOP"), 0.0f, nullptr);
    if (_sub != nullptr)
    {
        host.slot(UiSlotHost::kSubHeaderSlot)->addChild(_sub);
        // The client shifts the sub-header bg sprite to X=-70 after fetching it (initSubHeader).
        if (auto* plate = _sub->firstNode("sub_header"))
            plate->setPositionX(-70.0f);
        _sub->setOnActivate([this](const std::string& row) {
            if (row == "sub_header_back_btn" && onBack)
                onBack();
        });
    }

    UiLayoutConfig cfg;
    cfg.tag      = "UNITTOP";
    cfg.designH  = probeResH();
    cfg.fontPath = ClientText::defaultFontPath();
    cfg.csvs     = {paths().kUnitTopCsv, paths().kPartyCsv, paths().kFamilyCsv, paths().kMissionCsv,
                    layoutFamilyCsv("layout/footer", "layout_footer")};
    // Both party CSVs hang off the unitTop family's `party_bg_offset` row (the client's
    // getUnitOffsetLayoutName override; its loader names the section 'party_area').
    cfg.sections = {{paths().kPartyCsv, "party_bg_offset"}, {paths().kMissionCsv, "party_bg_offset"}};
    // Hidden per the builder census: rows no builder creates here -- gillshop, classup/sell/sublimation,
    // party_area, anchor row, cond button, party icons, beast frame/dots, totals stubs, paging marks, mix-auto, parade_*.
    cfg.hidden = {"mission_start_header_offset",
                  "party_icon_one",
                  "party_icon_two",
                  "party_icon_three",
                  "party_icon_four",
                  "party_icon_vision_card",
                  "mission_start_vision_card_bg",
                  "mission_start_beast_icon",
                  "mission_start_beast_star",
                  "mission_start_beast_lv_label",
                  "mission_start_beast_lv",
                  "mission_start_unit_scroll_area_smn",
                  "party_status_total_bg",
                  "party_status_total_number",
                  "mission_start_use_item_confirm_offset",
                  "mission_start_campaign_frame",
                  "mission_start_btn_equip_grow_orb",
                  "mission_start_orb_count_label",
                  "mission_start_option_btn",
                  "btn_unit_mix_auto",
                  "btn_unit_mix_auto_back",
                  "btn_unit_mix_auto_front",
                  "btn_unit_mix_auto_text",
                  "parade_party_common",
                  "parade_party_unit_bg",
                  "parade_party_unit_bg_top",
                  "parade_party_unit_bg_bottom",
                  "parade_party_name_label",
                  "parade_party_pos_mark_off",
                  "parade_party_pos_mark_on",
                  "parade_party_arrow_l",
                  "parade_party_arrow_r",
                  "parade_party_unit_smn_line",
                  "parade_party_unit_stand",
                  "parade_party_beast_icon",
                  "parade_party_beast_frame",
                  "parade_party_beast_star",
                  "parade_party_beast_lv_label",
                  "parade_party_beast_lv",
                  "parade_party_unit_scroll_area_smn",
                  "parade_party_element_power_up",
                  "parade_party_element_power_up_num",
                  "parade_party_element_arrow_left",
                  "parade_party_element_arrow_right",
                  "btn_unit_gillshop",
                  "btn_unit_gillshop_back",
                  "btn_unit_gillshop_front",
                  "btn_unit_gillshop_text",
                  "btn_unit_classup",
                  "btn_unit_classup_back",
                  "btn_unit_classup_front",
                  "btn_unit_sell",
                  "btn_unit_sell_back",
                  "btn_unit_sell_front",
                  "btn_unit_sublimation",
                  "btn_unit_sublimation_back",
                  "btn_unit_sublimation_front",
                  "party_area",
                  "party_bg_offset",
                  "mission_start_unit_smn_line",
                  "mission_start_cond_btn",
                  "unit_locked",
                  "party_icon_once",
                  "party_icon_colosseum",
                  "party_icon_support",
                  "unit_pedestal_1",
                  "unit_pedestal_2",
                  "unit_pedestal_3",
                  "unit_pedestal_4",
                  "unit_pedestal_5"};
    if (_mixAutoVisible)
        cfg.hidden.erase(std::remove_if(cfg.hidden.begin(), cfg.hidden.end(),
                                        [](const std::string& r) { return r.rfind("btn_unit_mix_auto", 0) == 0; }),
                         cfg.hidden.end());
    // `unit_partybg_summon.png` is a 16x320 nine-slice strip, stretched through the scale9 path (prep's row).
    cfg.scale9Rows["mission_start_unit_bg"]   = "unit_partybg_summon.png";
    cfg.scale9Insets["mission_start_unit_bg"] = {4.0f, 8.0f, 8.0f, 304.0f};
    // Pressed-frame swaps for the code-built header buttons (setLayoutUnitBg's createSpriteButtonForBatchNode).
    cfg.buttons = {{"mission_start_party_slot_load_btn", "party_load_icon1.png", "party_load_icon2.png"},
                   {"mission_start_party_slot_save_btn", "party_save_icon1.png", "party_save_icon2.png"},
                   {"mission_start_party_change_btn", "arena_party_icon1.png", "arena_party_icon2.png"}};
    // The shared footer rides this page like Home's (tabs visible; balloons/texts start hidden).
    cfg.atlases                      = {{res::file("ui/footer", "footer.plist"), res::file("ui/footer", "footer.png")}};
    cfg.zRows["footer_bg"]           = 1;
    cfg.zRows["footer_section_line"] = 255;
    for (const char* r : {"footer_home", "footer_unit", "footer_item", "footer_shop", "footer_gacha", "footer_friend"})
        cfg.zRows[r] = 2;
    for (const char* r : {"footer_shop_balloon", "footer_shop_text", "footer_unit_balloon", "footer_unit_text",
                          "footer_gacha_balloon", "footer_gacha_text", "footer_gacha_conductor_moogle",
                          "footer_gacha_conductor_balloon", "footer_gacha_conductor_text"})
        cfg.hidden.push_back(r);
    const bool splitFooter = cfg.onlyCsv.empty() && cfg.onlyRow.empty() && cfg.csvs.size() >= 5;
    UiScene* footerUi      = nullptr;
    if (splitFooter)
    {
        const std::string footerCsv = cfg.csvs.back();
        UiLayoutConfig footerCfg    = cfg;
        footerCfg.tag               = "UNITTOP_FOOTER";
        footerCfg.csvs              = {footerCsv};
        footerCfg.sections.clear();
        footerUi = UiScene::create(footerCfg);
        if (footerUi != nullptr)
        {
            host.chrome().setFooter(footerUi);
            host.chrome().slideInFooter();
        }
        cfg.csvs.pop_back();
    }
    // Client label entry points (text_rendering.md §20): top buttons are createTopLayoutBtnM ->
    // FixWidthSize on each `<btn>_text` row (align 5, asked 16 -> drawn 11); leader skill is List path align 4.
    for (const char* r : {"btn_unit_list_text", "btn_unit_warehouse_text", "btn_unit_conversion_text",
                          "btn_unit_mix_text", "btn_unit_beast_text", "btn_unit_mix_auto_text"})
    {
        auto& sp       = cfg.labelSpecs[r];
        sp.boxFit      = UiLayoutConfig::LabelBoxFit::Width;
        sp.align       = 5;
        sp.hasFontSize = true;
        sp.pointSize   = 16;
    }
    // The same six bottom rows get the client's label glow (`LayoutUtils::createTopLayoutBtnM` 0x1a4aa08).
    cfg.textGlowRows = {"btn_unit_list_text", "btn_unit_warehouse_text", "btn_unit_conversion_text",
                        "btn_unit_mix_text",  "btn_unit_beast_text",     "btn_unit_mix_auto_text"};
    // The deck name is UnitPartyScrlObj::addObject's drawString label: getPoint(5) (row centre), align 5,
    // requested 24 -> drawn 19, shadow=1 (`setLayoutEditBox` 0x26cf020 creates the hidden edit box overlay).
    cfg.listPathRows.push_back("mission_start_party_name");
    cfg.shadowRows.push_back("mission_start_party_name");
    auto& nameSpec = cfg.labelSpecs["mission_start_party_name"];
    nameSpec.ax    = 0.5f;
    nameSpec.ay    = 0.5f;
    nameSpec.align = 5;
    // `party_leader_skill_text`: createStringLabelList align 4, asked 0xe = 14 -> drawn 9, y offset +3, shadow=1.
    cfg.listPathRows.push_back("party_leader_skill_text");
    cfg.shadowRows.push_back("party_leader_skill_text");
    cfg.rowYOffset["party_leader_skill_text"] = 3.0f;
    auto& leaderSpec                          = cfg.labelSpecs["party_leader_skill_text"];
    leaderSpec.ax                             = 0.0f;
    leaderSpec.ay                             = 0.5f;
    leaderSpec.align                          = 4;
    leaderSpec.hasFontSize                    = true;
    leaderSpec.pointSize                      = 14;
    // Supply the runtime strings before create so width-fit measures the real text, not the row placeholder.
    // The host models decks 0..4 (the client's max is 10; the pager's page-2 subtraction is unreachable here).
    const int deckSlot = std::clamp(_deckNo, 0, 4);
    // `getDeckName` 0x1d7d330 = `SG_PARTYDECK_DEFAULT_NAME` + 1-based deck no.
    cfg.texts["mission_start_party_name"] =
        uiTextOr("SG_PARTYDECK_DEFAULT_NAME", "PARTY ") + std::to_string(deckSlot + 1);
    cfg.texts["party_leader_skill_text"]  = uiText("NOTHING");
    cfg.texts["btn_unit_list_text"]       = uiText("COMMON_LIST");
    cfg.texts["btn_unit_warehouse_text"]  = uiText("WAREHOUSE");
    cfg.texts["btn_unit_conversion_text"] = uiText("UNIT_TOP_EXCHANGE");
    cfg.texts["btn_unit_mix_text"]        = uiText("UNIT_TOP_MIX");
    cfg.texts["btn_unit_beast_text"]      = uiText("SUMMON_BEAST_MIX");
    cfg.texts["btn_unit_mix_auto_text"]   = uiText("UNIT_TOP_MIX_AUTO");
    _page                                 = UiScene::create(cfg);
    if (_page == nullptr)
    {
        printf("UNITTOP: build FAILED (layout %s)\n", paths().kUnitTopCsv);
        return;
    }
    host.slot(3)->addChild(_page);
    // The section line rides the split footer, or the page when the rows were not split off: centred and
    // flipped 180 deg by the client (UIFooter::setSectionLine 0x2097fe4), not left at the row's right edge.
    centerFooterSectionLine(splitFooter ? footerUi : _page);
    _page->setRowVisible("mission_start_unit_stand", false);
    // The leader-skill plaque's CSV art has "Power" baked in; the code-drawn plate below replaces it
    // (prep's slices over party_leader_skill_bg, the same tags the client crops to Rect(17,0,w,34)).
    _page->setRowVisible("party_leader_skill_bg", false);
    if (const auto pr = _page->rowOrigin("party_leader_skill_bg"); pr.has_value())
        if (const auto psz = _page->rowExplicitSize("party_leader_skill_bg"); psz.has_value())
            if (auto* sf = ax::SpriteFrameCache::getInstance()->getSpriteFrameByName("unit_ptpower_plate.png"))
            {
                const ax::Rect fr           = sf->getRect();
                constexpr float kLeftCap    = 10.0f;
                constexpr float kRightCap   = 16.0f;
                constexpr float kBlankX     = 66.0f;
                constexpr float kRightX     = 168.0f;
                const layout::LayoutFrame f = _page->frame();
                const auto slice            = [&](float srcX, float srcW, float dstX, float dstW) {
                    auto* piece = ax::Sprite::createWithSpriteFrame(sf);
                    if (piece == nullptr)
                        return;
                    piece->setTextureRect(ax::Rect(fr.origin.x + srcX, fr.origin.y, srcW, fr.size.height));
                    // The frame's height IS the row's (38), so pinning the TOP edge reproduces the old
                    // bottom-edge pin exactly; x passes through unchanged.
                    layout::placeNodeAnchor(piece, f, {pr->x + dstX, pr->y}, {0.0f, 1.0f});
                    if (srcW != dstW)
                        piece->setScaleX(dstW / srcW);
                    _page->addChild(piece);
                };
                slice(0.0f, kLeftCap, 0.0f, kLeftCap);
                slice(kBlankX, kRightX - kBlankX, kLeftCap, psz->w - kRightCap - kLeftCap);
                slice(kRightX, fr.size.width - kRightX, psz->w - kRightCap, kRightCap);
                if (auto* ic = _page->firstNode("party_leader_skill_icon"))
                    ic->setLocalZOrder(1);
                if (auto* tx = _page->firstNode("party_leader_skill_text"))
                    tx->setLocalZOrder(1);
            }
    // The party-name edit button: the parade row's rect hung off the anchor (418,-46 rel party_bg_offset);
    // the client creates edit1/edit2 sprites there (setLayoutEditBox) -- drawn manually, parade CSV not loaded.
    if (const auto arz = _page->rowOrigin("party_bg_offset"); arz.has_value())
    {
        // y-up bottom `anchor top + 6` is layout-space top `anchor top - 46` for the 40-tall button.
        const layout::LayoutRect btn{arz->x + 418.0f, arz->y - 46.0f, 220.0f, 40.0f};
        if (auto* edit = ax::Sprite::createWithSpriteFrameName("unit_partyname_edit1.png"))
        {
            layout::placeNodeAnchor(edit, _page->frame(), btn.topLeft(), {0.0f, 1.0f});
            _page->addChild(edit, 2);
        }
        else
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("UNITTOP: unit_partyname_edit1.png UNRESOLVED - name button draws blank"),
                       {{"logical", "unit_partyname_edit1.png"}, {"kind", "sprite_frame"}});
        _page->addTouchTarget("party_name_btn", btn);
    }
    // The option button's glyph: the row art is the blank mini button; the client adds the function glyph
    // sprite at the same tag point (setLayoutUnitBg's createSpriteButtonForBatchNode + label sprite).
    if (const auto orr = _page->resolveRowRect("mission_start_option_btn_sub_header", {}); orr.has_value())
    {
        if (auto* gear = ax::Sprite::createWithSpriteFrameName("minibutton_label_function.png"))
        {
            // `SpriteButton::updatePosition` 0x1f322b0: glyph centre = row-rect centre (anchor 0.5,0.5).
            layout::placeNodeAnchor(gear, _page->frame(), orr->center(), {0.5f, 0.5f});
            _page->addChild(gear, 2);
        }
        _page->addTouchTarget("mission_start_option_btn_sub_header", *orr);
    }
    // The deck pager: the shared helper -- mark rows left `cfg.hidden` for the rect read, hidden after building;
    // paging is not wired. False return = no mark-row rect, CSV rows stay as built (scene.built counts rows).
    prep::buildDeckPager(_page, deckSlot);
    // btn_unit_gillshop's text key and mix-auto's gate are unread; both printed as deferred in the summary.
    auto activate = [this](const std::string& row) {
        if (row == "footer_home")
        {
            if (onBack)
                onBack();
            return;
        }
        if (row.rfind("unitTop_slot_", 0) == 0)
        {
            const int i     = std::atoi(row.c_str() + 13);
            const bool full = i >= 0 && i < kSlotCount && _slots[i].filled;
            // A filled slot pushes the unit menu (onSelectedUnit 0x26e89d8); an empty one keeps the picker
            // message -- the picker scene is not built this pass.
            if (full && onOpenUnitMenu && _page != nullptr)
            {
                if (const auto s = _page->resolveRowRect("mission_start_unit_stand", {}); s.has_value())
                    onOpenUnitMenu(i, _slots[i].view, _slots[i].leader,
                                   layout::LayoutRect{s->x + static_cast<float>(i) * kSlotPitch, s->y, s->w, s->h});
                else
                    printf("UNITTOP: slot %d tapped (%s) - submenu/picker not built this pass\n", i,
                           full ? "filled" : "EMPTY");
            }
        }
        else if (row.rfind("btn_unit_", 0) == 0)
        {
            printf(
                "UNITTOP: %s tapped - scene route not built this pass (list 210 / warehouse 231 / "
                "conversion 281 / mix 27000 / beast 1100)\n",
                row.c_str());
        }
        else if (row == "mission_start_option_btn_sub_header" || row == "mission_start_party_change_btn" ||
                 row == "mission_start_party_slot_load_btn" || row == "mission_start_party_slot_save_btn" ||
                 row == "party_name_btn")
        {
            printf("UNITTOP: %s tapped - header action not built this pass (option/party-type/slot/name edit)\n",
                   row.c_str());
        }
        else
        {
            printf("UNITTOP: %s - not wired in this pass (paging)\n", row.c_str());
        }
        fflush(stdout);
    };
    _page->setOnActivate(activate);
    if (footerUi != nullptr)
        footerUi->setOnActivate(activate);
    if (const auto stand = _page->resolveRowRect("mission_start_unit_stand", {}); stand.has_value())
        for (int i = 0; i < kSlotCount; ++i)
            _page->addTouchTarget(
                "unitTop_slot_" + std::to_string(i),
                layout::LayoutRect{stand->x + static_cast<float>(i) * kSlotPitch, stand->y, stand->w, stand->h});
    for (const char* row :
         {"btn_unit_list", "btn_unit_warehouse", "btn_unit_conversion", "btn_unit_mix", "btn_unit_beast"})
        if (const auto r = _page->resolveRowRect(row, {}); r.has_value())
            _page->addTouchTarget(row, *r);
    for (const char* row : {"mission_start_party_change_btn", "mission_start_party_slot_load_btn",
                            "mission_start_party_slot_save_btn", "party_name_btn"})
        if (const auto r = _page->resolveRowRect(row, {}); r.has_value())
            _page->addTouchTarget(row, *r);
    if (_mixAutoVisible)
        if (const auto r = _page->resolveRowRect("btn_unit_mix_auto", {}); r.has_value())
            _page->addTouchTarget("btn_unit_mix_auto", *r);
    _strip = ax::Node::create();
    host.slot(3)->addChild(_strip);
    buildStrip();
    const int filled =
        static_cast<int>(std::count_if(_slots.begin(), _slots.end(), [](const UnitTopSlot& s) { return s.filled; }));
    printf(
        "UNITTOP: Manage Party (200) - deck %d, %d/5 filled; deferred: entry auto-push/prompt, submenu + "
        "picker, party-type gate inputs, paging, beast data, shop atlas, "
        "banner art tier (tutorial frame), leader-skill text\n",
        _deckNo, filled);
    fflush(stdout);
    host.dump(debugName());
}

void UnitTopScreen::buildStrip()
{
    if (_strip == nullptr || _page == nullptr)
        return;
    _strip->removeAllChildren();
    const auto org = _page->rowOrigin("mission_start_unit_stand");
    const auto sz  = _page->rowExplicitSize("mission_start_unit_stand");
    if (!org.has_value() || !sz.has_value())
    {
        printf("UNITTOP: `mission_start_unit_stand` has no rect - the strip stays empty\n");
        return;
    }
    _page->setRowVisible("mission_start_unit_stand", false);
    // The client's per-slot build (UnitPartyScrlObj::addObject): PartyUnitUI::setLayout with the unit info
    // or nullptr for an empty slot. The leader wordmark follows the deck row's memberType (isLeader).
    const layout::LayoutFrame f = _page->frame();
    for (int i = 0; i < kSlotCount; ++i)
    {
        const layout::LayoutRect slot{org->x + static_cast<float>(i) * kSlotPitch, org->y, sz->w, sz->h};
        const UnitTopSlot& s = _slots[i];
        if (s.filled)
        {
            // The card's origin is the slot row's layout top-left; the flip lives in UnitDisplay's placement.
            if (auto* thumb = UnitDisplay::createStandThumb(s.view, slot, f, 1.0f, true, s.leader))
                _strip->addChild(thumb, 1);
        }
        else
        {
            // The client's empty stand + no-equip anime is not built; prep's common podium stands in.
            if (auto* plate = ax::Sprite::createWithSpriteFrameName("unit_charastand_common_small.png"))
            {
                layout::placeNodeAnchor(plate, f, slot.topLeft(), {0.0f, 1.0f});
                _strip->addChild(plate, 0);
            }
            if (auto* empty = ClientText::createLabel("-", 15, ax::Color32(120, 125, 140, 255)))
            {
                layout::placeNodeAnchor(empty, f, slot.center(), {0.5f, 0.5f});
                _strip->addChild(empty, 2);
            }
        }
    }
    buildBeastBoxes();
}

// The esper box under each slot: `addObject` 0x26d0668 builds one `PartyBeastUI` per slot at the same 125
// pitch and `setLayout` 0x1fee17c draws it. The CSV row is built for the rect read only, then hidden.
void UnitTopScreen::buildBeastBoxes()
{
    if (_strip == nullptr || _page == nullptr)
        return;
    const auto org = _page->rowOrigin("mission_start_beast_frame");
    const auto sz  = _page->rowExplicitSize("mission_start_beast_frame");
    if (!org.has_value() || !sz.has_value())
    {
        printf("UNITTOP: `mission_start_beast_frame` has no rect - the esper boxes stay empty\n");
        return;
    }
    _page->setRowVisible("mission_start_beast_frame", false);
    const layout::LayoutFrame f = _page->frame();
    for (int i = 0; i < kSlotCount; ++i)
    {
        const layout::LayoutRect box{org->x + static_cast<float>(i) * kSlotPitch, org->y, sz->w, sz->h};
        // z 0: below the cards -- the client batches the summon layer under the unit layer.
        if (auto* beast = PartyBeastUI::create(_slots[i].view, box, f))
            _strip->addChild(beast, 0);
    }
}

void UnitTopScreen::touchAt(float x, float y)
{
    if (_page == nullptr)
        return;
    // The probe's walk arrives scene-y-up; one boundary conversion, then layout-space rects all the way.
    const layout::LayoutFrame f = _page->frame();
    const layout::LayoutPoint p = layout::fromScenePoint({x, y}, f);
    if (const auto org = _page->rowOrigin("mission_start_unit_stand"); org.has_value())
        if (const auto sz = _page->rowExplicitSize("mission_start_unit_stand"); sz.has_value())
            for (int i = 0; i < kSlotCount; ++i)
            {
                const layout::LayoutRect slot{org->x + static_cast<float>(i) * kSlotPitch, org->y, sz->w, sz->h};
                if (slot.contains(p))
                {
                    printf("UNITTOP_TOUCH: (%.0f,%.0f) -> slot %d (%s)\n", x, y, i,
                           _slots[i].filled ? "filled" : "EMPTY");
                    return;
                }
            }
    for (const char* row :
         {"btn_unit_list", "btn_unit_warehouse", "btn_unit_conversion", "btn_unit_mix", "btn_unit_beast"})
        if (const auto r = _page->resolveRowRect(row, {}); r.has_value() && r->contains(p))
        {
            printf("UNITTOP_TOUCH: (%.0f,%.0f) -> %s\n", x, y, row);
            return;
        }
}

std::string UnitTopScreen::probeClick(layout::LayoutPoint p)
{
    if (_page == nullptr)
        return {};
    const std::string took = _page->handleTouchAt(p);
    _page->handlePointerUp(p);
    return took;
}

void UnitTopScreen::setMenuOpen(bool open)
{
    _menuOpen = open;
    // The client keeps page + strip VISIBLE behind the mask (dimmed page/slot/page buttons show through);
    // only the legacy sub-header is REPLACED. Input gating stays in setInputEnabled (_menuOpen) + router.
    if (_page != nullptr)
        _page->setInputEnabled(!open);
    if (_sub != nullptr)
        _sub->setVisible(!open);
}

void UnitTopScreen::setInputEnabled(bool on)
{
    // While the unit menu is up its mask owns the screen: the page's rows stay out of the touch walk
    // even when the router toggles input around a slide.
    const bool effective = on && !_menuOpen;
    if (_page != nullptr)
        _page->setInputEnabled(effective);
    if (_sub != nullptr)
        _sub->setInputEnabled(effective);
}

void UnitTopScreen::teardown(UiSlotHost& host)
{
    // Slot 1's ground is left persistent (the client's layer 1 survives clearWork; the next screen's
    // drawCommonGround replaces it). Slots 3/101 hold this page's own nodes -- they must not linger.
    for (int s : {3, UiSlotHost::kSubHeaderSlot})
        host.slot(s)->removeAllChildren();
    _sub    = nullptr;
    _header = nullptr;
    _page   = nullptr;
    _strip  = nullptr;
    // The deck resolution is the screen's DATA, kept across a teardown like prep's slots.
}
