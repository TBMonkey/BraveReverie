// UnitMenuScene.cpp -- the filled-slot submenu. See the header for the module's contract.
//
// Layout order mirrors the client's: missionId 200 loads `layout_unitTop_Menu_leader.csv` (flag +0xc3
// default 1; only the omnibus 21000 uses `layout_unitTop_Menu.csv`, staged but not loaded here) with
// `layout_unit_status.csv` sectioned off `unit_menu_status_frame`. Mask: `GameScene::setMask`
// (initialize 0x26a8ae8) black 0xb4 = 180, localZ 0xffff. EVERY row rides `cfg.layoutYOffset` = the
// clicked card's bottom (setLayout 0x26aaa6c: the menu is positioned relative to the card, not the
// root); the CSV `menu_arrow` row is hidden -- the client creates the target at the card's bottom-centre.

#include "party/UnitMenuScene.h"

#include "battle/BattleDamageDisplay.h"
#include "battle/BattleUnitStatus.h"
#include "core/BitmapNumber.h"
#include "core/ClientText.h"
#include "core/Log.h"
#include "core/Resolution.h"
#include "core/SharedChrome.h"  // makeLegacySubHeader (the UNIT_MENU sub-header on the shared slot)
#include "core/UiScene.h"
#include "party/PrepUi.h"
#include "res/ResourceProvider.h"
#include "unit/UnitDisplay.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace
{
struct Paths
{
    Paths()
    {
        menuLeader  = res::file("layout/unit", "layout_unitTop_Menu_leader.csv");
        status      = res::file("layout/unit", "layout_unit_status.csv");
        kMenuLeader = menuLeader.c_str();
        kStatus     = status.c_str();
    }
    std::string menuLeader, status;
    const char* kMenuLeader = nullptr;
    const char* kStatus     = nullptr;
};
const Paths& paths()
{
    static const Paths p;
    return p;
}

// `unit.plist` carries `unit_statusframe.png`, the one frame the prep table lacks for this panel; the client
// batches the status panel from `image/ui/unit/unit.png` + `unit3.png` (setUnitStatus 0x19dcc90's strings).
void loadMenuAtlases()
{
    constexpr const char* kUnitArt = "cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/unit";
    auto* frames                   = ax::SpriteFrameCache::getInstance();
    const std::string plist        = res::file(kUnitArt, "unit.plist");
    const std::string png          = res::file(kUnitArt, "unit.png");
    if (plist.empty() || png.empty())
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("UNITMENU: atlas MISSING %s/unit.plist", kUnitArt),
                   {{"logical", std::string(kUnitArt) + "/unit.plist"}, {"kind", "atlas"}});
        return;
    }
    frames->addSpriteFramesWithFile(plist, png);
}

// The client's setLayout 0x26aaa6c adds one label sprite centred on each right-column button.
// Returns the sprite (nullptr if row/frame missing) so a disabled-button caller can tint it (setMask greys plate + label).
ax::Sprite* addLabelSprite(UiScene* ui, const std::string& row, const char* frame)
{
    const auto rect = ui->resolveRowRect(row, {});
    if (!rect.has_value())
    {
        printf("UNITMENU: %s has no rect - the %s label is not drawn\n", row.c_str(), frame);
        return nullptr;
    }
    auto* sf = ax::SpriteFrameCache::getInstance()->getSpriteFrameByName(frame);
    if (sf == nullptr)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("UNITMENU: %s UNRESOLVED - the button label draws blank", frame),
                   {{"logical", std::string(frame)}, {"kind", "sprite_frame"}});
        return nullptr;
    }
    auto* spr = ax::Sprite::createWithSpriteFrame(sf);
    layout::placeNodeAnchor(spr, ui->frame(), rect->center(), {0.5f, 0.5f});
    ui->addChild(spr, 2);  // over the button plate (the rows' z is 0)
    return spr;
}

// A number row's bitmap label, re-pointed at its value (UiScene built it with "0" via `cfg.numberRows`).
void setNumber(UiScene* ui, const std::string& row, long long value)
{
    if (ax::Node* n = ui->firstNode(row))
        if (auto* bmp = dynamic_cast<BitmapNumber*>(n))
        {
            bmp->setString(std::to_string(value));
            return;
        }
    printf("UNITMENU: %s - no bitmap number row built\n", row.c_str());
}

// `GameUtils::setAnimeFlashing` 0x19df4f4: RepeatForever(Delay 1.0, FadeOut 0.6, FadeIn 0.3). A fresh
// instance per target so each runs alone; all are built in one frame, so arrow + glyphs share one phase.
ax::FiniteTimeAction* flashAction()
{
    return ax::RepeatForever::create(ax::Sequence::create(ax::DelayTime::create(1.0f), ax::FadeOut::create(0.6f),
                                                          ax::FadeIn::create(0.3f), nullptr));
}
}  // namespace

UnitMenuScreen::UnitMenuScreen(int slot, UnitView view, bool leader, layout::LayoutRect standRect, int deckNo)
    : _view(std::move(view)), _slot(slot), _deckNo(deckNo), _leader(leader), _standRect(standRect)
{}

void UnitMenuScreen::build(UiSlotHost& host)
{
    prep::loadPrepAssets();
    loadMenuAtlases();
    paths();
    // isNeoVision gate @re[0x26aaa6c]: nvType {1,2} keeps the tall csv panel and no -110 offsets.
    const bool nv = _view.master.nvType == 1 || _view.master.nvType == 2;
    host.clearSlot(10);
    host.setMask("unitMenu", 9, ax::Rect(0.0f, 0.0f, probeResW(), probeResH()), ax::Color32(0, 0, 0, 255));

    UiLayoutConfig cfg;
    cfg.tag      = "UNITMENU";
    cfg.designH  = probeResH();
    cfg.fontPath = ClientText::defaultFontPath();
    // The client's setLayout 0x26aaa6c: every menu row and the status panel ride the clicked card's
    // bottom (`row.y + cardBottomY`, cardBottomY = standRect.y + standRect.h), not the root.
    cfg.layoutYOffset = _standRect.y + _standRect.h;
    cfg.csvs          = {paths().kMenuLeader, paths().kStatus};
    cfg.sections      = {{paths().kStatus, "unit_menu_status_frame"}};
    // Census: the NV twins and the braveshift rows are other scenes' states; sample_1 is the debug sheet;
    // the status CSV's own `unit_statusframe` row would double-draw the menu's frame row.
    cfg.hidden = {
        "sample_1", "unit_menu_braveshift_btn", "unit_menu_braveshift_release_type", "unit_menu_braveshift_cool_time",
        // the arrow row's position is NOT the client's: placed specially at the card's bottom-centre below.
        "menu_arrow", "btn_nv_menu", "btn_nv_menu_label", "btn_nv_menu_ex_classup", "btn_nv_menu_ex_classup_label",
        "btn_nv_menu_sublimation", "btn_nv_menu_sublimation_label", "btn_nv_menu_ex_classup_transform",
        "btn_nv_menu_ex_classup_transform_label", "btn_nv_menu_return", "btn_nv_menu_return_label", "unit_statusframe",
        // exp/ex/nv rows: no ex/nv state in the host's projection (named gap). The exp bar + gauge are NOT
        // hidden here -- setLayoutStatus draws them (bar fill, gauge over); bg/extend stay hidden (unused).
        "unit_chara_label_exlv", "unit_cur_exlv", "unit_next_exp_number", "unit_nv_exlv_icon", "unit_max_exlv",
        "unit_lvup_info", "unit_exp_bg", "unit_exp_bar_extend",
        // Magic levels + the total row: the display is not read yet (named gap).
        "unit_status_label_total", "unit_status_total_number", "unit_magic_icon_white", "unit_magic_lv_label_white",
        "unit_magic_lv_white", "unit_magic_icon_black", "unit_magic_lv_label_black", "unit_magic_lv_black",
        "unit_magic_icon_green", "unit_magic_lv_label_green", "unit_magic_lv_green", "unit_magic_icon_blue",
        "unit_magic_lv_label_blue", "unit_magic_lv_blue",
        // Equip-category icons: the csv's six names are legacy (the atlas carries head/body/lhand/rhand/
        // bothhand/ex); not in the builder census -- hidden.
        "unit_equip_icon_ssword", "unit_equip_icon_msword", "unit_equip_icon_hammer", "unit_equip_icon_lshield",
        "unit_equip_icon_hshield", "unit_equip_icon_clothes"};
    // Row -> font id (`BattleDamageDisplay::fontPath`): 6 = unit_num18, the lv row's verified id
    // (`mov w0,#6` at 0x19dd07c). The six mini-number rows are not here: the client builds them in code.
    cfg.numberRows = {{"unit_status_hp_number", 6},
                      {"unit_status_mp_number", 6},
                      {"unit_status_attack_number", 6},
                      {"unit_status_defense_number", 6},
                      {"unit_status_magic_number", 6},
                      {"unit_status_mnd_number", 6},
                      {"unit_lv_number", 6},
                      {"unit_max_lv_number", 0}};
    // `deferred`, not `hidden`: a hidden row never reaches `_rects` (UiScene skips registerNode), and the
    // delta loop below needs each row's rect to place its own BitmapNumber at the row's bottom-right.
    cfg.deferred = {"unit_status_up_mini_hp_number",     "unit_status_up_mini_mp_number",
                    "unit_status_up_mini_attack_number", "unit_status_up_mini_defense_number",
                    "unit_status_up_mini_magic_number",  "unit_status_up_mini_mnd_number"};
    // Compact non-NV layout @re[0x26aaa6c]+[0x26ac5a4]: flag +0xc3 && !NV pulls btn_close + all leader rows up 110.
    if (!nv)
    {
        cfg.rowYOffset["btn_close"]                     = -110.0f;
        cfg.rowYOffset["unit_menu_leader_skill"]        = -110.0f;
        cfg.rowYOffset["unit_menu_leader_skill_active"] = -110.0f;
        cfg.rowYOffset["unit_menu_leader_skill_frame"]  = -110.0f;
        cfg.rowYOffset["unit_menu_leader_skill_name"]   = -110.0f;
        cfg.rowYOffset["unit_menu_leader_skill_dec"]    = -110.0f;
    }
    // Exp bar draws FULL (no exp-curve data yet; AX-246a covers partial fill); gauge z sits over the bar.
    cfg.zRows["unit_exp_gauge"] = 1;
    // Both names are createStringLabelList: adjustFontSize (24->19 row font / 16 explicit ->11), align 4,
    // left-middle of the row box, shadow=1 -- the default path drew 24 bottom-left (the misalignment defect).
    cfg.listPathRows.push_back("unit_menu_unit_name");
    cfg.shadowRows.push_back("unit_menu_unit_name");
    cfg.listPathRows.push_back("unit_menu_leader_skill_name");
    cfg.shadowRows.push_back("unit_menu_leader_skill_name");
    auto& lsName       = cfg.labelSpecs["unit_menu_leader_skill_name"];
    lsName.hasFontSize = true;
    lsName.pointSize   = 16;
    lsName.align       = 4;
    lsName.hasColor    = true;  // the client's no-skill grey: setColor on the name label too
    lsName.r = lsName.g = lsName.b = 100;
    // Real strings before create, so the fit measures them: the unit name is the master's EN where it
    // exists; the LeaderSkill rows have no data source in the host (no LeaderSkillMst -- named gap).
    cfg.texts["unit_menu_unit_name"] =
        (_view.master.hasEn && !_view.master.nameEn.empty()) ? _view.master.nameEn : _view.master.nameJp;
    cfg.texts["unit_menu_leader_skill_name"] = uiText("NOTHING");
    cfg.texts["unit_menu_leader_skill_dec"]  = uiText("NOTHING");
    _ui                                      = UiScene::create(cfg);
    if (_ui == nullptr)
    {
        printf("UNITMENU: build FAILED (layout %s)\n", paths().kMenuLeader);
        return;
    }
    host.slot(10)->addChild(_ui);

    // menu_bg @re[0x26aaa6c]: client draws submenubg.png (640x370) non-NV / submenubg2.png (640x488) NV at the
    // csv row origin, TOP-LEFT, NATURAL (w = h = -1); the csv row is the NV twin, so hide it and draw z -2.
    _ui->setRowVisible("menu_bg", false);
    {
        auto* bgFrame  = nv ? "unit_top_submenubg2.png" : "unit_top_submenubg.png";
        auto* bgSf     = ax::SpriteFrameCache::getInstance()->getSpriteFrameByName(bgFrame);
        const auto org = _ui->rowOrigin("menu_bg");
        if (bgSf == nullptr || !org.has_value())
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("UNITMENU: %s UNRESOLVED - the menu panel draws blank", bgFrame),
                       {{"logical", std::string(bgFrame)}, {"kind", "sprite_frame"}});
        else
        {
            auto* bg = ax::Sprite::createWithSpriteFrame(bgSf);
            layout::placeNodeAnchor(bg, _ui->frame(), *org, {0.0f, 1.0f});
            _ui->addChild(bg, -2);  // below the card (-1) and the rows (0)
            const ax::Rect fr = bgSf->getRect();
            printf("UNITMENU: menu_bg %s natural %.0fx%.0f at layout (%.0f,%.0f) -> screen y %.0f..%.0f\n", bgFrame,
                   fr.size.width, fr.size.height, org->x, org->y, org->y, org->y + fr.size.height);
            fflush(stdout);
        }
    }
    // No LeaderSkillMst (`param_2[0xc4] == 0`): client creates ONLY the name label ("NOTHING"), no description,
    // hides ACTIVE, greys the LEADER SKILL label + frame (setLayoutLeaderSkill 0x26ac5a4, setColor 100,100,100).
    _ui->setRowVisible("unit_menu_leader_skill_active", false);
    _ui->setRowVisible("unit_menu_leader_skill_dec", false);
    _ui->setRowTint("unit_menu_leader_skill", 100, 100, 100);
    _ui->setRowTint("unit_menu_leader_skill_frame", 100, 100, 100);

    // Rarity stars: setRarityStarUI mode 0 (0x19fbf1c -> 0x19fbf40) loops i=0..rarity-1, natural
    // unit_raritystar.png at row x + (w+0)*scale*i, z=4; row's own 16x16 sprite IS i=0. NV 1/2 not modelled (AX-246a).
    const int stars = std::max(0, _view.master.rarity);
    if (stars == 0)
        _ui->setRowVisible("unit_menu_rarity_star", false);
    else if (const auto sr = _ui->resolveRowRect("unit_menu_rarity_star", {}); sr.has_value())
        for (int i = 1; i < stars; ++i)
        {
            auto* star = ax::Sprite::createWithSpriteFrameName("unit_raritystar.png");
            if (star == nullptr)
            {
                logx::emit(
                    logx::Cat::Content, logx::Level::Error, "content.missing",
                    logx::fmt("UNITMENU: unit_raritystar.png UNRESOLVED - rarity stars not drawn (rarity %d)", stars),
                    {{"logical", std::string("unit_raritystar.png")},
                     {"kind", "sprite_frame"},
                     {"row", "unit_menu_rarity_star"}});
                break;
            }
            layout::placeNodeAnchor(star, _ui->frame(), {sr->x + sr->w * (float)i, sr->y}, {0.0f, 1.0f});
            _ui->addChild(star, 4);  // the client's z=4
        }

    // The card at the clicked slot's stand rect, behind every row (the client draws it under the menu UI).
    if (auto* card = UnitDisplay::createStandThumb(_view, _standRect, _ui->frame(), 1.0f, true, _leader))
        _ui->addChild(card, -1);
    // The target arrow: the client creates it at the card's bottom-centre on the menu layer, ANCHOR_MIDDLE_TOP
    // (0x26aaa6c: cardX + W/2, cardY + H), not at its CSV row -- the row is hidden above.
    if (auto* arrow = ax::Sprite::createWithSpriteFrameName("unit_top_submenutarget.png"))
    {
        layout::placeNodeAnchor(arrow, _ui->frame(), {_standRect.x + _standRect.w * 0.5f, _standRect.y + _standRect.h},
                                {0.5f, 1.0f});
        _ui->addChild(arrow, 0);  // z 0 with the rows; it spans card-bottom..menu-bg-top, no overlap either way
    }
    else
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("UNITMENU: unit_top_submenutarget.png UNRESOLVED - the arrow draws blank"),
                   {{"logical", "unit_top_submenutarget.png"}, {"kind", "sprite_frame"}});
    // The menu's own sub-header: `initSubHeader` 0x26a8ecc puts `UNIT_MENU` on the shared sub-header pair
    // while the menu is up; the owner hides UnitTop's page + sub-header around the push.
    _sub = makeLegacySubHeader("UNITMENU_SUB", uiText("UNIT_MENU"), 0.0f, nullptr);
    if (_sub != nullptr)
    {
        host.slot(UiSlotHost::kSubHeaderSlot)->addChild(_sub);
        // The route's close plays the cancel SE once; silence the sub-header's own cue (no double-play).
        _sub->setButtonSe("");
        _sub->setOnActivate([this](const std::string& row) {
            if (row == "sub_header_back_btn" && onClose)
                onClose();
        });
    }
    // _leader disables the change-leader button: setIsEnable(false) -> setMask greys plate + label @re setMask.
    if (_leader)
    {
        _ui->setRowTint("btn_leader", 100, 100, 100);
        if (ax::Sprite* lab = addLabelSprite(_ui, "btn_leader", "minibutton_label_leaderchange.png"))
        {
#if AX_PROBE_LINE == 3
            lab->setColor(ax::Color32(100, 100, 100, 255));
#else
            lab->setColor(ax::Color3B(100, 100, 100));
#endif
        }
    }
    else
        addLabelSprite(_ui, "btn_leader", "minibutton_label_leaderchange.png");
    addLabelSprite(_ui, "btn_close", "minibutton_label_close.png");
    addLabelSprite(_ui, "btn_party_select", "minibutton_label_party_batchselection.png");

    // The six totals + the add-delta minis (AX-244a): setUnitStatusReviseValue 0x19debac -- number via
    // getUnitStatusReviseLabel 0x19dece4, arrow via getUnitStatusReviseArrow 0x19df078, text = abs(value).
    const UnitStatusTotals totals   = unitMenuStatusTotals(_view);
    constexpr const char* kStats[6] = {"hp", "mp", "attack", "defense", "magic", "mnd"};
    for (int i = 0; i < 6; ++i)
    {
        setNumber(_ui, std::string("unit_status_") + kStats[i] + "_number", totals.total[i]);
        const std::string mini = std::string("unit_status_up_mini_") + kStats[i];
        if (totals.add[i] == 0)
        {
            _ui->setRowVisible(mini, false);
            continue;
        }
        _ui->setRowVisible(mini, true);
        // Font 1 green >0 / 2 red <0 (the rate-up-limit font 0x2e is NOT modelled -- gap AX-246a/116);
        // arrow + number flash via setAnimeFlashing 0x19df4f4, one fresh action per target, same phase.
        const auto rr = _ui->resolveRowRect(mini + "_number", {});
        if (!rr.has_value())
        {
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("UNITMENU: %s_number has no rect - the bonus number is not drawn", mini.c_str()),
                       {{"logical", mini + "_number"}, {"kind", "layout_row"}});
            continue;
        }
        auto* bmp = BitmapNumber::create(BattleDamageDisplay::fontPath(totals.add[i] > 0 ? 1 : 2),
                                         std::to_string(std::llabs(totals.add[i])));
        if (bmp == nullptr)
        {
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("UNITMENU: %s_number - the font did not load, no bonus number", mini.c_str()),
                       {{"logical", mini + "_number"}, {"kind", "font"}});
            continue;
        }
        // The client anchors TOP_RIGHT of the row; the row is 14 high and the glyph 14, so bottom-right == it.
        layout::placeNodeAnchor(bmp, _ui->frame(), {rr->x + rr->w, rr->y + rr->h}, ax::Vec2(1.0f, 0.0f));
        _ui->addChild(bmp, 0);  // z 0 with the rows
        if (ax::Node* arrow = _ui->firstNode(mini))
            arrow->runAction(flashAction());
        for (auto* c : bmp->getChildren())
            if (auto* sp = dynamic_cast<ax::Sprite*>(c))
                sp->runAction(flashAction());
    }
    setNumber(_ui, "unit_lv_number", _view.inst.lv);
    // `unit_max_lv_number` = "/" + IntToString(maxLv), font 0 (unit_num12): its glyph set carries '/'.
    if (ax::Node* n = _ui->firstNode("unit_max_lv_number"))
        if (auto* bmp = dynamic_cast<BitmapNumber*>(n))
            bmp->setString("/" + std::to_string(_view.master.maxLv));
        else
            printf("UNITMENU: unit_max_lv_number - no bitmap number row built\n");
    // `unit_max_lv_number` is the one number row the client anchors BOTTOM_LEFT (0x26aaa6c), not the others'
    // BOTTOM_RIGHT: re-point it at its row's bottom-left after the build.
    if (ax::Node* n = _ui->firstNode("unit_max_lv_number"))
        if (const auto rr = _ui->resolveRowRect("unit_max_lv_number", {}); rr.has_value())
            layout::placeNodeAnchor(n, _ui->frame(), {rr->x, rr->y + rr->h}, ax::Vec2(0.0f, 0.0f));

    // touchEnded 0x26a9840: status panel / leader frame / current card open the detail. Added BEFORE the
    // button loop: later targets win the hit order, so the buttons keep priority.
    for (const char* row : {"unit_menu_status_frame", "unit_menu_leader_skill_frame"})
        if (const auto r = _ui->resolveRowRect(row, {}); r.has_value())
            _ui->addTouchTarget(std::string("unitmenu_") + row, *r);
    _ui->addTouchTarget("unitmenu_card", _standRect);

    // Close is the real action; the rest print as deferred (the routes are not built this pass).
    auto activate = [this](const std::string& row) {
        if (row == "unitmenu_unit_menu_status_frame" || row == "unitmenu_unit_menu_leader_skill_frame" ||
            row == "unitmenu_card")
        {
            if (onOpenDetail)
                onOpenDetail();
            return;
        }
        if (_leader && (row == "btn_leader" || row == "unitmenu_btn_leader"))
        {
            printf("UNITMENU: btn_leader tapped - disabled (the slot's unit is the deck leader)\n");
            fflush(stdout);
            return;
        }
        if (row == "unitmenu_btn_close")
        {
            if (onClose)
                onClose();
            return;
        }
        printf("UNITMENU: %s tapped - route not built this pass (change/equip/powerup/classup/leader/party-select)\n",
               row.c_str());
        fflush(stdout);
    };
    _ui->setOnActivate(activate);
    for (const char* row :
         {"btn_close", "btn_leader", "btn_party_select", "btn_change", "btn_equip", "btn_powerup", "btn_classup"})
        if (!_leader || std::string(row) != "btn_leader")  // the disabled button gets no touch target
            if (const auto r = _ui->resolveRowRect(row, {}); r.has_value())
                _ui->addTouchTarget(std::string("unitmenu_") + row, *r);

    printf(
        "UNITMENU: slot %d menu (deck %d, %s) - mask + card + status panel built; deferred: the five routes, "
        "LeaderSkill data, EXP/EX/NV + magic rows\n",
        _slot, _deckNo, _leader ? "leader" : "member");
    fflush(stdout);
}

void UnitMenuScreen::setInputGated(bool gated)
{
    // The close delay's gate: ui AND sub-header together, so no menu control fires while the pop is due.
    if (_ui != nullptr)
        _ui->setInputEnabled(!gated);
    if (_sub != nullptr)
        _sub->setInputEnabled(!gated);
}

void UnitMenuScreen::teardown(UiSlotHost& host)
{
    if (_sub != nullptr)
    {
        _sub->removeFromParent();
        _sub = nullptr;
    }
    host.clearSlot(10);
    host.removeMask("unitMenu");
    _ui = nullptr;
}
