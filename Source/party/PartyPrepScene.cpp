#include "party/PartyPrepScene.h"
#include "core/Log.h"

#include "BitmapNumber.h"  // the rank is a bitmap number (`common_num20`), not text
#include "ClientText.h"
#include "HostData.h"
#include "Resolution.h"  // layoutFamilyCsv, probeResW/H
#include "core/UiChrome.h"
#include "core/UiPlacement.h"  // layout:: value types + placeNodeAnchor/fromSceneRect (the single y-flip boundary)
#include "UnitDisplay.h"
#include "UnitView.h"
#include "res/ResourceProvider.h"

#include <algorithm>
#include <cstdio>

namespace
{
const char* kPartyCsv   = nullptr;  // filled by paths()
const char* kFriendCsv  = nullptr;
const char* kBtnCsv     = nullptr;
const char* kStaminaCsv = nullptr;
const char* kFamilyCsv  = nullptr;

struct Paths
{
    Paths()
    {
        static std::string family, party, friendCsv, btn, stamina;
        family      = layoutFamilyCsv(prep::missionLayoutDir(), "layout_mission_start");
        party       = prep::missionLayoutDir() + "layout_mission_start_party.csv";
        friendCsv   = prep::missionLayoutDir() + "layout_mission_start_friend.csv";
        btn         = prep::missionLayoutDir() + "layout_mission_start_btn.csv";
        stamina     = prep::missionLayoutDir() + "layout_mission_start_stamina_info.csv";
        kFamilyCsv  = family.c_str();
        kPartyCsv   = party.c_str();
        kFriendCsv  = friendCsv.c_str();
        kBtnCsv     = btn.c_str();
        kStaminaCsv = stamina.c_str();
    }
};
const Paths& paths()
{
    static const Paths p;
    return p;
}

// `setLayoutFriendInfo`'s rank: `createBitmapNumber` with font id 0x14 = 20, i.e. `font/common_num20`.
constexpr const char* kPrepRankNumFont = "cpk_extract/apk/common/font/common_num20.fnt";

constexpr float kSlotPitch = 125.0f;  // UnitPartyScrlObj::addObject 0x26d0668: `i * 125.0` from the stand row
constexpr int kSlotCount   = 5;

std::string unitName(const UnitView& v)
{
    return v.master.hasEn ? v.master.nameEn : v.master.nameJp;
}
}  // namespace

PartyPrepScreen::PartyPrepScreen(prep::MissionContext mission) : _mission(std::move(mission))
{
    _key = _mission.name + "|map";
    _slots.assign(kSlotCount, 0);
    const prep::Loadout& saved = prep::loadout();
    if (saved.set && saved.missionId == _mission.id && !saved.party.empty())
    {
        for (std::size_t i = 0; i < saved.party.size() && i < kSlotCount; ++i)
            _slots[i] = saved.party[i];
    }
    else
    {
        const auto party = resolveParty(kSlotCount, -1);
        for (std::size_t i = 0; i < party.size() && i < kSlotCount; ++i)
            _slots[i] = party[i].id;
    }
    _companionId   = saved.set ? saved.companionId : 0;
    _companionName = saved.set ? saved.companionName : std::string();
}

void PartyPrepScreen::build(UiSlotHost& host)
{
    prep::loadPrepAssets();
    paths();
    for (int s : {1, 100})
        host.slot(s)->removeAllChildren();
    host.setOrigin({0.0f, 0.0f});
    const ax::Vec2 win = {probeResW(), probeResH()};
    if (!drawCommonGround(host, win))
        host.slot(1)->addChild(ax::LayerColor::create(ax::Color32(18, 22, 38, 255), win.x, win.y));

    _header = host.chrome().ensureHeader();
    host.chrome().slideInHeader();
    host.chrome().ensureFooter();
    host.chrome().slideInFooter();
    _sub = makeLegacySubHeader("PREP_PARTY_SUB", _mission.name, 0.0f, "locationnamebg.png");
    if (_sub != nullptr)
    {
        host.slot(UiSlotHost::kSubHeaderSlot)->addChild(_sub);
        _sub->setOnActivate([this](const std::string& row) {
            if (row == "sub_header_back_btn" && onBack)
                onBack();
        });
    }

    UiLayoutConfig cfg;
    cfg.tag      = "PREP_PARTY";
    cfg.designH  = probeResH();
    cfg.fontPath = ClientText::defaultFontPath();
    cfg.csvs     = {kFamilyCsv, kPartyCsv, kFriendCsv, kBtnCsv, kStaminaCsv};
    cfg.sections = {{kPartyCsv, "mission_start_unit_offset"},
                    {kFriendCsv, "mission_start_friend_offset"},
                    {kBtnCsv, "mission_start_btn_offset"},
                    {kStaminaCsv, "mission_start_stamina_info_offset"}};
    // Not drawn on THIS screen: `header_offset` is an OFFSET row (it duplicated the banner), the party-change
    // button is parade-only, and Conditions is only built in `setLayoutOthers`'s rules branch -- 8991101 has none.
    cfg.hidden = {"mission_start_header_offset",
                  "mission_start_party_change_btn",
                  "mission_start_cond_btn",
                  "party_icon_one",
                  "party_icon_two",
                  "party_icon_three",
                  "party_icon_four",
                  "party_icon_once",
                  "party_icon_colosseum",
                  "party_icon_support",
                  "mission_start_vision_card_bg",
                  "mission_start_beast_icon",
                  "mission_start_beast_frame",
                  "mission_start_beast_star",
                  "mission_start_beast_lv_label",
                  "mission_start_beast_lv",
                  "mission_start_unit_scroll_area_smn",
                  "mission_start_unit_smn_line",
                  "party_status_total_bg",
                  "party_status_total_number",
                  "party_icon_vision_card",
                  "mission_start_item_frame",
                  "mission_start_item_name",
                  "mission_start_scroll_area",
                  "mission_start_scroll_bar",
                  "mission_start_use_item_confirm_offset",
                  "mission_start_campaign_frame",
                  "mission_start_btn_equip_grow_orb",
                  "mission_start_orb_count_label",
                  "mission_start_option_btn_sub_header",
                  "mission_start_lose_stamina_back_announce",
                  "mission_start_lose_stamina_back_announce_end",
                  "mission_start_lose_stamina_back_announce_start",
                  "mission_start_lose_stamina_back_cost",
                  "mission_start_require_item",
                  "mission_start_no_continue"};
    // `unit_partybg_summon.png` is a 16x320 nine-slice strip (the panel is 640x300), so it is stretched through
    // the scale9 path rather than drawn to the box as a squashed bitmap.
    cfg.scale9Rows["mission_start_unit_bg"]   = "unit_partybg_summon.png";
    cfg.scale9Insets["mission_start_unit_bg"] = {4.0f, 8.0f, 8.0f, 304.0f};
    cfg.buttons = {{"mission_start_btn_start_off", "button_large1.png", "button_large2.png"},
                   {"mission_start_btn_item_off", "button_middle_mediumlong1.png", "button_middle_mediumlong2.png"}};
    _page       = UiScene::create(cfg);
    if (_page == nullptr)
    {
        printf("PREP_PARTY: build FAILED (layout %s)\n", kFamilyCsv);
        return;
    }
    _page->setButtonSe("se_system_common_ok_1");  // every slot/panel button; DEPART adds its own field SE
    host.slot(1)->addChild(_page);
    _page->setRowVisible("mission_start_btn_start_on", false);
    // The leader-skill plaque's CSV art has "Power" baked in; the code-drawn plate below replaces it.
    _page->setRowVisible("party_leader_skill_bg", false);
    _page->setRowVisible("mission_start_btn_item_on", false);
    // The deck name is upstream data: `getDeckName` 0x1d7d330 = `SG_PARTYDECK_DEFAULT_NAME` + the 1-based
    // deck number. No deck list here: deck 1 is active, the deck the pager's ON mark sits on.
    _page->setRowText("mission_start_party_name", uiTextOr("SG_PARTYDECK_DEFAULT_NAME", "PARTY ") + "1");
    _page->setRowText("mission_start_friend_title", uiText("MISSION_SUPPORT_SELECT"));
    _page->setRowText("mission_start_item_title", uiText("ITEM"));
    _page->setRowText("mission_start_use_stamina", "0");
    const std::string handle = session().str("handleName");
    const std::string rank   = std::to_string(playerState().num("UserTeamInfo", "lv"));
    // The leader-skill text: the leader's `ExplainMst::getSingleLineDescription`, else `getText("NOTHING")` ("None")
    // (`UnitPartyCommon::setLayoutLeaderSkill` 0x26cf480). Nothing in this pass has a leader skill.
    _page->setRowText("party_leader_skill_text", uiText("NOTHING"));
    // The plaque: the row's art (`unit_ptpower_plate.png`) has "Power" baked into its left 66 px; the client's
    // batch is `unit3.png` (0x26cf5a4), whose copy is blank. Crop past the word, stretch the blank to the row.
    if (const auto pr = _page->rowOrigin("party_leader_skill_bg"); pr.has_value())
        if (const auto psz = _page->rowExplicitSize("party_leader_skill_bg"); psz.has_value())
            if (auto* sf = ax::SpriteFrameCache::getInstance()->getSpriteFrameByName("unit_ptpower_plate.png"))
            {
                // Three slices: the left rounded cap (art x 0..10, clear of the word), a stretched blank middle
                // (66..168) and the right cap at NATURAL size (168..184) -- one stretched slice tapers the end 3x.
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
                    _page->addChild(piece);  // z 0, added last -> over the party panel's top edge
                };
                slice(0.0f, kLeftCap, 0.0f, kLeftCap);
                slice(kBlankX, kRightX - kBlankX, kLeftCap, psz->w - kLeftCap - kRightCap);
                slice(kRightX, fr.size.width - kRightX, psz->w - kRightCap, kRightCap);
                if (auto* ic = _page->firstNode("party_leader_skill_icon"))
                    ic->setLocalZOrder(1);
                if (auto* tx = _page->firstNode("party_leader_skill_text"))
                    tx->setLocalZOrder(1);
            }
    _page->setRowText("mission_start_friend_name", _companionId != 0 ? handle : "-");
    _page->setRowText("mission_start_friend_unit_name", _companionName.empty() ? "-" : _companionName);
    _page->setOnActivate([this](const std::string& row) {
        if (row == "mission_start_btn_start_off")
        {
            depart();
            return;
        }
        if (row == "prep_friend")
        {
            if (onPickCompanion)
                onPickCompanion();
            return;
        }
        if (row == "mission_start_party_change_btn")
        {
            openPicker(0);
            return;
        }
        if (row.rfind("prep_slot_", 0) == 0)
        {
            openPicker(std::atoi(row.c_str() + 10));
            return;
        }
        printf("PREP_PARTY: %s - not wired in this pass (decks, items, conditions, options)\n", row.c_str());
    });
    for (const char* row : {"mission_start_party_change_btn", "mission_start_party_slot_save_btn",
                            "mission_start_party_slot_load_btn", "mission_start_cond_btn", "mission_start_option_btn"})
        if (const auto r = _page->resolveRowRect(row, {}); r.has_value())
            _page->addTouchTarget(row, *r);
    // The option button's row art is a BLANK mini button (`button_mini_short1.png`); the glyph is the separate
    // `minibutton_label_function.png` (the cog pair, `common_ext2.plist`), centred on it -- the emulator's gear.
    if (const auto orr = _page->resolveRowRect("mission_start_option_btn", {}); orr.has_value())
    {
        if (auto* gear = ax::Sprite::createWithSpriteFrameName("minibutton_label_function.png"))
        {
            // Old: default anchor (0,0) AT the row's centre -- bottom-left pinned to the centre point.
            layout::placeNodeAnchor(gear, _page->frame(), orr->center(), {0.0f, 0.0f});
            _page->addChild(gear, 2);
        }
        else
            logx::emit(
                logx::Cat::Content, logx::Level::Error, "content.missing",
                logx::fmt("PREP_PARTY: minibutton_label_function.png UNRESOLVED - the option button draws blank"),
                {{"logical", "minibutton_label_function.png"}, {"kind", "sprite_frame"}});
    }
    // The deck pager: the shared helper (`setScrlList` 0x26ca584 + `getMarkPosition` 0x26caff0; arrows above
    // five decks, `createPartyPagingSprites` 0x26cab74). Deck 1 active; false return leaves CSV rows as built.
    prep::buildDeckPager(_page, 0);
    if (const auto fr = _page->resolveRowRect("mission_start_friend_bg", {}); fr.has_value())
        _page->addTouchTarget("prep_friend", *fr);

    _strip = ax::Node::create();
    host.slot(1)->addChild(_strip);
    if (const auto stand = _page->resolveRowRect("mission_start_unit_stand", {}); stand.has_value())
        for (int i = 0; i < kSlotCount; ++i)
            _page->addTouchTarget(
                "prep_slot_" + std::to_string(i),
                layout::LayoutRect{stand->x + static_cast<float>(i) * kSlotPitch, stand->y, stand->w, stand->h});
    buildStrip();
    printf(
        "PREP_PARTY: ReadyForMissionScene %d '%s' - party %zu/5, companion %d, DEPART at 172,912 296x104;"
        " deck pills hidden (their labels are baked art and decks are not modelled)\n",
        _mission.id, _mission.name.c_str(), std::count_if(_slots.begin(), _slots.end(), [](int id) { return id > 0; }),
        _companionId);
    host.dump(debugName());
}

void PartyPrepScreen::buildStrip()
{
    if (_strip == nullptr || _page == nullptr)
        return;
    _strip->removeAllChildren();
    const auto org = _page->rowOrigin("mission_start_unit_stand");
    const auto sz  = _page->rowExplicitSize("mission_start_unit_stand");
    if (!org.has_value() || !sz.has_value())
    {
        printf("PREP_PARTY: `mission_start_unit_stand` has no rect - the strip stays empty\n");
        return;
    }
    _page->setRowVisible("mission_start_unit_stand", false);
    // The LEADER wordmark follows the DECK's member type, not the slot index: `isLeader()` 0x1d7ef74 is
    // `memberType == 0`, and the recovered opening deck puts Rain (memberType 0) in display position 2.
    const int leaderId          = partyLeaderUnit();
    bool leaderDrawn            = false;
    const layout::LayoutFrame f = _page->frame();
    for (int i = 0; i < kSlotCount; ++i)
    {
        const layout::LayoutRect slot{org->x + static_cast<float>(i) * kSlotPitch, org->y, sz->w, sz->h};
        const int id = i < static_cast<int>(_slots.size()) ? _slots[i] : 0;
        if (id > 0)
        {
            const UnitView v    = unitView(id);
            const bool isLeader = leaderId != 0 && id == leaderId;
            leaderDrawn |= isLeader;
            // A `PartyUnitUI` card: pedestal + static portrait, the Lv on its bottom rim and the LEADER wordmark.
            // The card's origin is the slot row's layout top-left; the flip lives in UnitDisplay's placement.
            if (auto* thumb = UnitDisplay::createStandThumb(v, slot, f, 1.0f, true, isLeader))
                _strip->addChild(thumb, 1);
        }
        else
        {
            // The empty slot's `partystrage_not_equip` animation is not built; the common podium stands in.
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
    if (leaderId == 0)
        printf("PREP_PARTY: the deck record names no leader (memberType 0) -- no LEADER wordmark drawn\n");
    else if (!leaderDrawn)
        printf("PREP_PARTY: the deck's leader unit %d is not in this party -- no LEADER wordmark drawn\n", leaderId);
    // The companion's stand in the friend panel: the same `UnitUI` card art, into the page at z 1 so the
    // friend panel's nameplate and name (raised to z 2) still draw over it.
    if (_companionId != 0)
        if (const auto fo = _page->rowOrigin("mission_start_friend_stand"); fo.has_value())
            if (const auto fs = _page->rowExplicitSize("mission_start_friend_stand"); fs.has_value())
            {
                _page->setRowVisible("mission_start_friend_stand", false);
                const UnitView v = unitView(_companionId);
                if (auto* thumb = UnitDisplay::createStandThumb(v, {fo->x, fo->y, fs->w, fs->h}, f, 1.0f, true, false))
                {
                    thumb->setName("prep_friend_card");
                    thumb->setLocalZOrder(1);
                    _page->addChild(thumb);
                }
                for (const char* row : {"mission_start_friend_name_plate", "mission_start_friend_unit_name"})
                    if (auto* n = _page->firstNode(row))
                        n->setLocalZOrder(2);
            }
    // After the card exists: the label pass fades the unit's name against the card's own level.
    drawCompanionLabels();
}

// `setLayoutFriendInfo` 0x23694e4 draws these itself -- titles centred, name font 24, rank a BITMAP NUMBER
// (`0x14` = `common_num20`).
void PartyPrepScreen::drawCompanionLabels()
{
    if (_page == nullptr)
        return;
    for (const char* stale : {"prep_friend_title", "prep_item_title", "prep_friend_name", "prep_friend_rank"})
        if (auto* old = _page->firstNode(stale))
            old->removeFromParent();
    const std::string& face     = ClientText::defaultFontPath();
    const layout::LayoutFrame f = _page->frame();
    // The two plaque titles: centred in the row, sized by the row's own column and stepped down to fit its width.
    for (const auto& [row, nodeName] : {std::pair{"mission_start_friend_title", "prep_friend_title"},
                                        std::pair{"mission_start_item_title", "prep_item_title"}})
    {
        const auto rr = _page->resolveRowRect(row, {});
        if (!rr.has_value())
            continue;
        const std::string text =
            uiText(row == std::string("mission_start_friend_title") ? "MISSION_SUPPORT_SELECT" : "ITEM");
        const float size = ClientText::fitFontSize(text, face, 20.0f, rr->h, rr->w);
        if (auto* lbl = ClientText::createLabel(text, size, ax::Color32(255, 255, 255, 255)))
        {
            lbl->setName(nodeName);
            layout::placeNodeAnchor(lbl, f, rr->center(), {0.5f, 0.5f});
            _page->addChild(lbl, 3);
        }
        _page->setRowVisible(row, false);
    }
    // The companion's own name: font 24, centred in its 244x24 row.
    if (const auto nr = _page->resolveRowRect("mission_start_friend_name", {}); nr.has_value())
    {
        const std::string text = _companionId != 0 ? session().str("handleName") : "-";
        const float size       = ClientText::fitFontSize(text, face, 24.0f, nr->h, nr->w);
        if (auto* lbl = ClientText::createLabel(text, size, ax::Color32(255, 255, 255, 255)))
        {
            lbl->setName("prep_friend_name");
            layout::placeNodeAnchor(lbl, f, nr->center(), {0.5f, 0.5f});
            _page->addChild(lbl, 3);
        }
        _page->setRowVisible("mission_start_friend_name", false);
    }
    // The rank: `common_num20`, top-left in the row's box, blinking opposite the name.
    if (const auto rr = _page->resolveRowRect("mission_start_friend_rank_num", {}); rr.has_value())
    {
        const int rank = playerState().num("UserTeamInfo", "lv");
        if (_companionId != 0)
            if (auto* num = BitmapNumber::create(res::path(kPrepRankNumFont), std::to_string(rank)))
            {
                num->setName("prep_friend_rank");
                // Old: anchor (0,0) at the row's y-up bottom-left = the layout bottom-left corner.
                layout::placeNodeAnchor(num, f, {rr->x, rr->y + rr->h}, {0.0f, 0.0f});
                _page->addChild(num, 3);
            }
        _page->setRowVisible("mission_start_friend_rank_num", false);
    }
    // The blink pair is the UNIT's name against the UNIT's level; `adjustFontSize` 0x1a32968 renders 18 at 13.
    if (const auto rr = _page->resolveRowRect("mission_start_friend_unit_name", {}); rr.has_value())
    {
        const std::string text = _companionName.empty() ? "-" : _companionName;
        const float size       = ClientText::fitFontSize(text, face, 13.0f, rr->h, rr->w);
        if (auto* lbl = ClientText::createLabel(text, size, ax::Color32(255, 255, 255, 255)))
        {
            lbl->setName("prep_friend_unit_name");
            layout::placeNodeAnchor(lbl, f, rr->center(), {0.5f, 0.5f});
            _page->addChild(lbl, 3);
            ClientText::runNameLevelFade(lbl, true);
        }
        _page->setRowVisible("mission_start_friend_unit_name", false);
    }
    if (auto* plate = _page->firstNode("mission_start_friend_name_plate"))
        ClientText::runNameLevelFade(plate, true);
    if (auto* card = _page->firstNode("prep_friend_card"))
        if (auto* d = dynamic_cast<UnitDisplay*>(card))
            if (ax::Node* lv = d->lvNode())
                // The pair starts one-visible/one-hidden, as on the companion-select card, or both read at once
                // for the first 1.5 s (they share the card's bottom rim).
                for (auto* child : lv->getChildren())
                {
                    if (auto* sp = dynamic_cast<ax::Sprite*>(child))
                    {
                        sp->setOpacity(0);
                        ClientText::runNameLevelFade(sp, false);
                    }
                    else
                        for (auto* g : child->getChildren())
                            if (auto* glyph = dynamic_cast<ax::Sprite*>(g))
                            {
                                glyph->setOpacity(0);
                                ClientText::runNameLevelFade(glyph, false);
                            }
                }
    // The summon/"esper" line is ROTATED by the client: ANCHOR_MIDDLE at the row's centre, `setRotation(90)` --
    // the glow runs horizontally beside the frame, not down it (`setLayoutFriendInfo`, `0x42b40000` = 90).
    if (auto* line = _page->firstNode("mission_start_friend_smn_line"))
        if (const auto rr = _page->resolveRowRect("mission_start_friend_smn_line", {}); rr.has_value())
        {
            layout::placeNodeAnchor(line, f, rr->center(), {0.5f, 0.5f});
            line->setRotation(90.0f);
        }
}

void PartyPrepScreen::setCompanion(int unitId, const std::string& name)
{
    _companionId   = unitId;
    _companionName = name;
    if (_page == nullptr)
        return;
    _page->setRowText("mission_start_friend_name", unitId != 0 ? session().str("handleName") : "-");
    _page->setRowText("mission_start_friend_unit_name", name.empty() ? "-" : name);
    buildStrip();
}

void PartyPrepScreen::openPicker(int slot)
{
    if (_picker != nullptr || _page == nullptr)
        return;
    if (slot < 0 || slot >= kSlotCount)
        return;
    _picking     = slot;
    _pressedCard = -1;
    _pickerIds.clear();
    _picker = ax::Node::create();
    _page->getParent()->addChild(_picker, 100);
    // The picker is the host's own overlay on the page's slot (scene space, y-up); its geometry crosses to
    // LAYOUT here via one frame + `fromScenePoint`/`fromSceneRect`, placed by `placeNode*` -- no raw flip.
    const layout::LayoutFrame pf = _page->frame();

    auto* scrim = ax::LayerColor::create(ax::Color32(0, 0, 0, 180), probeResW(), probeResH());
    scrim->setAnchorPoint({0.0f, 0.0f});
    scrim->setPosition({0.0f, 0.0f});
    _picker->addChild(scrim);
    auto* plate = ax::LayerColor::create(ax::Color32(28, 36, 58, 245), 624.0f, 570.0f);
    layout::placeNodeAnchor(plate, pf, layout::fromScenePoint({8.0f, 300.0f}, pf), {0.0f, 0.0f});
    _picker->addChild(plate);
    if (auto* title = ClientText::createLabel("Choose a unit for slot " + std::to_string(slot + 1), 22,
                                              ax::Color32(255, 255, 255, 255)))
    {
        layout::placeNodeAnchor(title, pf, layout::fromScenePoint({320.0f, 838.0f}, pf), {0.5f, 0.5f});
        _picker->addChild(title);
    }

    struct Candidate
    {
        int id = 0;
        int lv = 0;
    };
    std::vector<Candidate> pool;
    for (const auto& [id, fields] : playerState().listRows["UserUnitInfo"])
    {
        const auto lv = fields.find("lv");
        pool.push_back({static_cast<int>(id), lv == fields.end() ? 1 : std::atoi(lv->second.c_str())});
    }
    std::sort(pool.begin(), pool.end(), [](const Candidate& a, const Candidate& b) { return a.lv > b.lv; });
    _cardY[0] = 640.0f;
    _cardY[1] = 430.0f;
    for (int i = 0; i < 8; ++i)
        _cardX[i % 4] = 18.0f + static_cast<float>(i % 4) * 153.0f;
    for (std::size_t i = 0; i < pool.size() && i < 8; ++i)
    {
        const UnitView v = unitView(pool[i].id);
        if (!v.found)
            continue;
        // The card's scene rect (y-up bottom-left) crosses to a LAYOUT rect once; the thumb and the hit
        // test below share it.
        const layout::LayoutRect card = layout::fromSceneRect({_cardX[i % 4], _cardY[i / 4], 148.0f, 168.0f}, pf);
        if (auto* thumb = UnitDisplay::createStandThumb(v, card, pf))
            _picker->addChild(thumb, 2);
        _pickerIds.push_back(v.id);
        if (auto* name = ClientText::createLabel(unitName(v), 13, ax::Color32(255, 255, 255, 255)))
        {
            // The name sits 14 px BELOW the card (layout y-down): the card's bottom edge + 14.
            layout::placeNodeAnchor(name, pf, {card.x + card.w * 0.5f, card.y + card.h + 14.0f}, {0.5f, 0.5f});
            _picker->addChild(name, 3);
        }
        if (auto* lv = ClientText::createLabel("Lv " + std::to_string(v.inst.lv), 11, ax::Color32(200, 205, 215, 255)))
        {
            layout::placeNodeAnchor(lv, pf, {card.x + card.w * 0.5f, card.y + card.h + 28.0f}, {0.5f, 0.5f});
            _picker->addChild(lv, 3);
        }
    }
    for (const auto& [label, x] : {std::pair<const char*, float>{"Remove", 60.0f}, {"Close", 380.0f}})
    {
        auto* plateBtn = ax::LayerColor::create(ax::Color32(60, 74, 108, 255), 200.0f, 48.0f);
        layout::placeNodeAnchor(plateBtn, pf, layout::fromScenePoint({x, 318.0f}, pf), {0.0f, 0.0f});
        _picker->addChild(plateBtn);
        if (auto* l = ClientText::createLabel(label, 18, ax::Color32(255, 255, 255, 255)))
        {
            layout::placeNodeAnchor(l, pf, layout::fromScenePoint({x + 100.0f, 342.0f}, pf), {0.5f, 0.5f});
            _picker->addChild(l);
        }
    }
    auto* tap          = ax::PointerEventListener::create();
    tap->onPointerDown = [this, pf](ax::PointerEvent* e) {
        // The world point is scene space (y-up); `getPoint()` is screen space (y-down) -- the SAME space as
        // layout, so the fallback needs no flip at all.
        const ax::Vec2 w            = e->getWorldPoint();
        const layout::LayoutPoint p = (w.x == 0.0f && w.y == 0.0f)
                                          ? layout::LayoutPoint{e->getPoint().x, e->getPoint().y}
                                          : layout::fromScenePoint(w, pf);
        _pressedCard                = -1;
        for (int i = 0; i < 8; ++i)
        {
            const layout::LayoutRect card = layout::fromSceneRect({_cardX[i % 4], _cardY[i / 4], 148.0f, 168.0f}, pf);
            if (card.contains(p))
            {
                _pressedCard = i;
                return true;
            }
        }
        if (layout::fromSceneRect({60.0f, 318.0f, 200.0f, 48.0f}, pf).contains(p))
        {
            assign(0);
            return true;
        }
        if (layout::fromSceneRect({380.0f, 318.0f, 200.0f, 48.0f}, pf).contains(p))
            closePicker();
        return true;  // the scrim owns every other tap
    };
    tap->onPointerUp = [this](ax::PointerEvent*) {
        if (_pressedCard >= 0)
        {
            const int index = _pressedCard;
            _pressedCard    = -1;
            if (index < static_cast<int>(_pickerIds.size()))
                assign(_pickerIds[index]);
        }
    };
    tap->onPointerCancel = [this](ax::PointerEvent*) { _pressedCard = -1; };
    ax::Director::getInstance()->getEventDispatcher()->addEventListenerWithSceneGraphPriority(tap, _picker);
    _pickerTap = tap;
    printf("PREP_PARTY: unit picker open for slot %d (%zu candidate(s))\n", slot + 1,
           playerState().listRows["UserUnitInfo"].size());
}

void PartyPrepScreen::closePicker()
{
    if (_picker == nullptr)
        return;
    if (_pickerTap != nullptr)
    {
        ax::Director::getInstance()->getEventDispatcher()->removeEventListener(_pickerTap);
        _pickerTap = nullptr;
    }
    _picker->removeFromParent();
    _picker      = nullptr;
    _picking     = -1;
    _pressedCard = -1;
    _pickerIds.clear();
}

void PartyPrepScreen::assign(int unitId)
{
    if (_picking < 0 || _picking >= kSlotCount)
        return;
    if (unitId == 0)
    {
        const auto filled = std::count_if(_slots.begin(), _slots.end(), [](int id) { return id > 0; });
        if (filled <= 1)
        {
            printf("PREP_PARTY: refuse to empty the last filled slot\n");
            return;
        }
        _slots[_picking] = 0;
        printf("PREP_PARTY: slot %d cleared\n", _picking + 1);
    }
    else
    {
        const int already = static_cast<int>(std::find(_slots.begin(), _slots.end(), unitId) - _slots.begin());
        if (already < kSlotCount && _slots[already] == unitId)
            std::swap(_slots[already], _slots[_picking]);
        else
            _slots[_picking] = unitId;
        printf("PREP_PARTY: slot %d <- unit %d '%s'\n", _picking + 1, unitId, unitName(unitView(unitId)).c_str());
    }
    closePicker();
    buildStrip();
}

void PartyPrepScreen::fillLoadout()
{
    prep::Loadout& l = prep::loadout();
    l                = prep::Loadout{};
    l.set            = true;
    l.missionId      = _mission.id;
    l.phase          = _mission.phase;
    l.companionId    = _companionId;
    l.companionName  = _companionName;
    for (int id : _slots)
        if (id > 0)
            l.party.push_back(id);
}

void PartyPrepScreen::depart()
{
    if (std::none_of(_slots.begin(), _slots.end(), [](int id) { return id > 0; }))
    {
        printf("PREP_PARTY: DEPART refused - the party has no unit\n");
        return;
    }
    fillLoadout();
    const prep::Loadout& l = prep::loadout();
    printf("PREP_PARTY: DEPART - mission %d phase %d, %zu unit(s) [", l.missionId, l.phase, l.party.size());
    for (std::size_t i = 0; i < l.party.size(); ++i)
        printf("%s%d", i ? ", " : "", l.party[i]);
    printf("], companion %d '%s' -> the battle scene\n", l.companionId, l.companionName.c_str());
    fflush(stdout);
    // `changeMissionStartScene` 0x2367080's first act is `playSystemSe(0xb)` = `se_field_dungeon_ok_1` (3466 ms).
    playRecoveredSe("depart", "se_field_dungeon_ok_1",
                    "ReadyForMissionScene::changeMissionStartScene 0x2367080 -> playSystemSe(0xb)");
    if (onDepart)
        onDepart();
}

void PartyPrepScreen::touchAt(float x, float y)
{
    const ax::Vec2 p{x, y};
    if (_picker != nullptr)
    {
        // The probe's point is scene space (y-up); the picker's rects are layout -- one boundary conversion.
        const layout::LayoutFrame pf = _page->frame();
        const layout::LayoutPoint lp = layout::fromScenePoint(p, pf);
        for (int i = 0; i < 8; ++i)
        {
            const layout::LayoutRect card = layout::fromSceneRect({_cardX[i % 4], _cardY[i / 4], 148.0f, 168.0f}, pf);
            if (card.contains(lp))
            {
                printf("PREP_PARTY_TOUCH: (%.0f,%.0f) -> card %d\n", x, y, i + 1);
                if (i < static_cast<int>(_pickerIds.size()))
                    assign(_pickerIds[i]);
                return;
            }
        }
        if (layout::fromSceneRect({60.0f, 318.0f, 200.0f, 48.0f}, pf).contains(lp))
        {
            printf("PREP_PARTY_TOUCH: (%.0f,%.0f) -> Remove\n", x, y);
            assign(0);
            return;
        }
        if (layout::fromSceneRect({380.0f, 318.0f, 200.0f, 48.0f}, pf).contains(lp))
        {
            printf("PREP_PARTY_TOUCH: (%.0f,%.0f) -> Close\n", x, y);
            closePicker();
            return;
        }
        printf("PREP_PARTY_TOUCH: (%.0f,%.0f) -> outside the picker (scrim)\n", x, y);
        closePicker();
        return;
    }
    // The unit slots are ours, not layout rows: the client's are cloned PartyUnitUI nodes with their own tags.
    // The page walk is layout space: one boundary conversion from the probe's scene-y-up point.
    if (_page != nullptr)
    {
        const layout::LayoutPoint lp = layout::fromScenePoint(p, _page->frame());
        const std::string took       = _page->handleTouchAt(lp);
        if (!took.empty())
        {
            printf("PREP_PARTY_TOUCH: (%.0f,%.0f) -> %s\n", x, y, took.c_str());
            _page->handlePointerUp(lp);
            return;
        }
    }
    if (_sub != nullptr)
    {
        const layout::LayoutPoint lp = layout::fromScenePoint(p, _sub->frame());
        const std::string took       = _sub->handleTouchAt(lp);
        printf("PREP_PARTY_TOUCH: (%.0f,%.0f) -> %s\n", x, y, took.empty() ? "(nothing consumed it)" : took.c_str());
        _sub->handlePointerUp(lp);
    }
}

void PartyPrepScreen::teardown(UiSlotHost& host)
{
    closePicker();
    for (int s : {1, 100})
        host.slot(s)->removeAllChildren();
    _sub    = nullptr;
    _header = nullptr;
    _page   = nullptr;
    _strip  = nullptr;
    // `_slots` / the companion are the screen's DATA, not its view: the record survives a teardown, and clearing it
    // emptied every pedestal on re-entry (they are resolved once, in the constructor).
}
