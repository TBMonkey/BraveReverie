// UnitDetailScreen.cpp -- the pushed Status page. See the header for the module's contract.
//
// Composition order mirrors the client's `UnitDetailScene::loadFiles` 0x25d5010 + `initialize` 0x25d59b0:
// outer family csv, then the header / common / status sections, each anchored by its `*_offset` row.
// The status numbers are the client's bitmap rows (`setUnitParameter` 0x25c6cf8): font 6 bottom-right,
// the max-lv "/"+maxLv font 0 bottom-left -- the old scaffold's TTF numbers were the visible wrong.

#include "unit/UnitDetailScreen.h"

#include "core/BitmapNumber.h"  // the client's BitmapLabelEx: the stat/Lv digits
#include "core/ClientText.h"    // defaultFontPath
#include "core/Log.h"           // logx::emit -- structured content.missing
#include "core/Resolution.h"    // layoutFamilyCsv, probeResH/probeResW
#include "core/SharedChrome.h"  // drawCommonGround: the client's ground sprite on the base layer
#include "core/UiPlacement.h"   // layout:: value types (the stand/icons' placement)
#include "core/UiScene.h"
#include "res/ResourceProvider.h"
#include "unit/UnitDisplay.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace
{
// A number row's bitmap label, re-pointed at its value (UiScene built it with "0" via `cfg.numberRows`).
void setNumber(UiScene* ui, const std::string& row, const std::string& value)
{
    if (ax::Node* n = ui->firstNode(row))
        if (auto* bmp = dynamic_cast<BitmapNumber*>(n))
        {
            bmp->setString(value);
            return;
        }
    printf("UNITDETAIL: %s - no bitmap number row built\n", row.c_str());
}

const char* const kStatNames[6] = {"HP", "MP", "ATK", "DEF", "MAG", "SPR"};
const char* const kStatRows[6] = {"unit_status_hp_number",      "unit_status_mp_number",    "unit_status_attack_number",
                                  "unit_status_defense_number", "unit_status_magic_number", "unit_status_mnd_number"};
const char* const kStatUpRows[6] = {"unit_status_up_mini_hp",     "unit_status_up_mini_mp",
                                    "unit_status_up_mini_attack", "unit_status_up_mini_defense",
                                    "unit_status_up_mini_magic",  "unit_status_up_mini_mnd"};
}  // namespace

UnitDetailPage buildUnitDetailPage(const UnitView& view, const UnitDetailPageOptions& opts)
{
    const auto& u = view.master;
    const int uid = view.id;
    // The level curve is recovered, so any level in [1, maxLv] is DERIVED: `getUnitParamFromLv` 0x19f02dc
    // computes min + (max-min)*pct/100, pct from `UnitGrowMst` (a shared curve in `unit_growth.tsv`).
    const int lv  = view.inst.lv;
    const int pct = unitGrowthPct(u.growthType, u.maxLv, lv);
    if (pct < 0)
        printf(
            "UNITDETAIL: no growth curve for growthType=%d maxLv=%d at lv=%d -- the maxLv values "
            "are shown, not an invented one\n",
            u.growthType, u.maxLv, lv);
    const auto statAt = [&](int i) { return pct >= 0 ? unitStatAt(u, i, lv) : statSlot(u.stats[i], 1); };

    const std::string LU = res::dir("cpk_extract/apk/layout/layout/unit") + "/";
    const std::string LUC =
        res::dir("cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/layout/unit") + "/";
    const std::string UIU = res::dir("cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/unit") + "/";
    const std::string UIS =
        res::dir("cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/image/ui/unit") + "/";
    const std::string UIC = res::dir("cpk_extract/apk/common/image/ui/common") + "/";
    // The role badge's art is NOT in any atlas -- `unit_type_<x>.png` ship loose, and
    // `F_UNIT_ROLE_MST.fRoJpV53` names the file (the artifact carries the list per unit).
    const std::string UITYPE = res::dir("cpk_extract/en/series/Ver59_series1") + "/";

    // The badge: the job NAME (`unit_jobname_bg`) or the unit-type ICONS (`unit_role`, no frame) in one
    // rect, chosen by `F_DEFINE_MST.UNIT_ROLE_TYPE_FLG` (`setUnitLayoutUI()` 0x25c2178).
    const std::string badge = opts.badge.empty() ? (unitIndex().roleTypeFlg == 0 ? "job" : "role") : opts.badge;

    UiLayoutConfig cfg;
    cfg.tag       = opts.tag;
    cfg.csvs      = {layoutFamilyCsv(LU, "layout_unit_detail"), res::file(LU, "layout_unit_detail_header.csv"),
                     res::file(LUC, "layout_unit_detail_common.csv"), res::file(LUC, "layout_unit_status.csv")};
    cfg.sections  = {{cfg.csvs[1], "unit_detail_header_offset"},
                     {cfg.csvs[2], "unit_detail_statusbg_offset"},
                     {cfg.csvs[3], "unit_statusframe_offset"}};
    cfg.fontPath  = ClientText::defaultFontPath();
    cfg.assetDirs = {UIU, UIS, UIC, UITYPE};
    cfg.atlases   = {{"unit_charastand.plist", "unit_charastand.png"},
                     {"unit.plist", "unit.png"},
                     {"unit3.plist", "unit3.png"},
                     {"unit_ext2.plist", "unit_ext2.png"},
                     {"unit_ext3.plist", "unit_ext3.png"},
                     {"common.plist", "common.png"}};
    cfg.designH   = probeResH();
    // `unit_statusbg` (640x332 @ y150) is built AFTER the header section (y146) at the same z, so the
    // gradient overlays the header row; z -1 puts it behind every default-z row.
    cfg.zRows["unit_statusbg"] = -1;
    // The client never draws the `unit_charastand_large` image -- the row is the STAND's anchor only
    // (0x25c4980). `deferred`, not `hidden`: hidden skips rect registration, and createStand reads it.
    cfg.deferred = {"unit_charastand_large"};
    cfg.hidden   = {
        // the other state of every toggle (a scaffold shows one state, as on the battle screen)
        "unit_button_return_on",
        "unit_favorite_on",
        "unit_library_button_on",
        "unit_status_switch_on",
        "unit_status_button_equip_on",
        "unit_status_button_on_chara",
        "unit_status_button_on_magic",
        "unit_status_button_on_special",
        "unit_status_button_on_category",
        // the status switch has three labels sharing one button (Status / Resist / Detail)
        "unit_status_switch_label_resist",
        "unit_status_switch_label_detail",
        // this slice shows the Status tab, so the left tab button reads "Equip"
        "unit_status_button_label_status",
        // the header's "No." -- a roster-ordering value we have NOT identified, so it is hidden rather
        // than filled with something that merely looks right
        "unit_no_text",
        "unit_number",
        "unit_notice_text",
        "unit_notice_icon",
        "unit_tribe_icon",
        // EX level / NV badge / exp block: save-data territory, and no level curve to draw
        "unit_chara_label_exlv",
        "unit_cur_exlv",
        "unit_nv_exlv_icon",
        "unit_lvup_info",
        "unit_next_exp_number",
        "unit_exp_gauge",
        "unit_exp_bar",
        "unit_exp_bar_extend",
        "unit_exp_bg",
        "unit_max_status_btn",
        "unit_max_exlv",
        // the "total" display and the magic-level row belong to other views of this tab
        "unit_status_total_number",
        "unit_status_label_total",
        "unit_magic_lv_*",
        "unit_magic_icon_*",
        // job / role badge: the two presentations share one rect and the client's switch is a data flag.
        // (The rest: whole families for tabs this slice does not show.)
        "unit_sublimation_*",
        "unit_equip_icon_*",
        // not this slice: brave-shift, skin change, unit paging arrows
        "unit_braveshift_btn",
        "unit_skin_change_icon",
        "unit_detail_change_arrow_l",
        "unit_detail_change_arrow_r",
        // The section ANCHORS: each draws its own copy of a background its content csv also draws, and
        // the sections below the status block hold nothing yet (resist / leader / limit / bonds).
        "unit_detail_header_offset",
        "unit_detail_statusbg_offset",
        "unit_statusframe_offset",
        "unit_detail_limit_offset",
        "unit_detail_resist_offset",
        "unit_detail_leader_skill_offset",
        "unit_detail_bonds_offset",
        "unit_detail_equip_resist_offset",
        "unit_detail_scrlarea",
        "unit_detail_scrlbar",
        "unit_detail_flick_area",
        "unit_detail_noequip_confirm_offset",
        "unit_detail_sublimation_tab_offset",
        "unit_detail_category_announce_offset",
    };
    // No equipment or abilities are held, so every bonus contributor is 0 -- hide the green bonus
    // column and its up-arrows rather than print zeros the game would not show.
    for (int i = 0; i < 6; ++i)
    {
        cfg.hidden.push_back(std::string(kStatUpRows[i]) + "_number");
        cfg.hidden.push_back(kStatUpRows[i]);
    }
    // The badge: hide whichever presentation is not selected (`both` hides neither).
    if (badge != "role")
    {
        cfg.hidden.push_back("unit_role");
        cfg.hidden.push_back("unit_role_bg");
    }
    if (badge == "role")
    {
        cfg.hidden.push_back("unit_job_name");
        cfg.hidden.push_back("unit_jobname_bg");
    }

    // The job name is a join (`F_JOB_MST` via `F_TEXT_JOB_NAME_<jobId>`), so an un-named job falls back to
    // the JP name, not the row name. The retail client builds its own label off `unit_jobname_bg`'s point/size.
    const std::string jobName = u.jobEn.empty() ? u.jobJp : u.jobEn;
    if (!jobName.empty())
        cfg.texts["unit_job_name"] = jobName;

    const std::string unitName  = u.found ? (u.hasEn ? u.nameEn : u.nameJp) : ("unit " + std::to_string(uid));
    cfg.texts["unit_name_text"] = unitName;
    // `setUnitName` 0x25c3b60: createStringLabelListWithFixWidthSize over the row box -- align 4, the row's
    // own font size, white, no shadow copy.
    auto& nameSpec  = cfg.labelSpecs["unit_name_text"];
    nameSpec.boxFit = UiLayoutConfig::LabelBoxFit::Width;
    nameSpec.align  = 4;
    // The status/Lv digits are bitmap rows, not TTF (`setUnitParameter` 0x25c6cf8 / `setUnitLevelInfo`
    // 0x25c6564): font 6 bottom-right, max-lv "/" font 0; strings set after the build, max-lv re-anchored.
    cfg.numberRows = {{"unit_status_hp_number", 6},
                      {"unit_status_mp_number", 6},
                      {"unit_status_attack_number", 6},
                      {"unit_status_defense_number", 6},
                      {"unit_status_magic_number", 6},
                      {"unit_status_mnd_number", 6},
                      {"unit_lv_number", 6},
                      {"unit_max_lv_number", 0}};
    // The header Return: the `_off`/`_on` frame pair IS the press binding (button_middle1/2); the `_on`
    // ROW stays hidden -- the client swaps the button's frame, it does not show a second row.
    cfg.buttons = {{"unit_button_return_off", "button_middle1.png", "button_middle2.png"}};

    UiScene* ui = UiScene::create(cfg);
    if (ui == nullptr)
    {
        printf("UNITDETAIL: page build FAILED (layout %s)\n", cfg.csvs[0].c_str());
        return {};
    }

    // The layout places ONE rarity star; the client repeats it per `rarity` -- a data column we resolve.
    // The step is the layout's own star box width, the one host choice here (the file gives a single star).
    if (u.rarity > 0)
        if (const auto sr = ui->resolveRowRect("unit_raritystar", {}))
            for (int i = 1; i < u.rarity; ++i)
                if (auto* star = ax::Sprite::createWithSpriteFrameName("unit_raritystar.png"))
                {
                    // the layout's authored top-left convention: ANCHOR_TOP_LEFT at the step's top-left.
                    layout::placeNode(star, ui->frame(), {sr->x + sr->w * (float)i, sr->y}, layout::drawnSize(star),
                                      {0.0f, 1.0f});
                    ui->addChild(star, 1);
                }
                else
                    logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                               logx::fmt("UNITDETAIL: unit_raritystar.png UNRESOLVED - rarity stars not drawn"),
                               {{"logical", "unit_raritystar.png"}, {"kind", "sprite_frame"}});

    // The client's `setUnitAnime` 0x25c4980 reads TWO anchors: `unit_charastand_large` (the stand's) and
    // `unit_chara` (the wait anime's); UnitDisplay draws the rarity frame + anime at their bottom-centres.
    if (const auto cr = ui->resolveRowRect("unit_chara", {}); cr && !u.assetDir.empty())
    {
        const layout::LayoutRect sr = ui->resolveRowRect("unit_charastand_large", {}).value_or(*cr);
        if (auto* d = UnitDisplay::createStand(uid, unitArtDir(u.assetDir), opts.action, sr, *cr, ui->frame(),
                                               opts.charaScale, u.rarity))
        {
            ui->addChild(d, 1);  // in front of the layout rows, behind nothing else
            const ax::Vec2 feet = layout::toScenePoint({cr->x + cr->w * 0.5f, cr->y + cr->h}, ui->frame());
            const ax::Vec2 ped  = layout::toScenePoint({sr.x + sr.w * 0.5f, sr.y + sr.h}, ui->frame());
            printf("UNITDETAIL: chara sprite id=%d scale=%.1f at (%.0f,%.0f); stand '%s' at (%.0f,%.0f) scale 1.0\n",
                   uid, opts.charaScale, feet.x, feet.y, d->standFrame().c_str(), ped.x, ped.y);
        }
    }
    // The role ICONS: the row is an invisible anchor, so the client draws one icon per role id, looking
    // the frame up in `UnitRoleMstList` and advancing `x += getWidth()` -- the pitch is the client's.
    if (badge != "job" && !u.roleIcons.empty())
    {
        if (const auto rr = ui->resolveRowRect("unit_role", {}))
        {
            float x = rr->x;
            for (std::size_t p = 0; p <= u.roleIcons.size();)
            {
                const std::size_t c  = u.roleIcons.find(',', p);
                const std::string ic = u.roleIcons.substr(p, c == std::string::npos ? std::string::npos : c - p);
                p                    = (c == std::string::npos) ? u.roleIcons.size() + 1 : c + 1;
                if (ic.empty())
                    continue;
                auto* s = ax::Sprite::create(ic);
                if (!s)
                {
                    if (logx::once(ic))
                        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                                   logx::fmt("UNITDETAIL: role icon unresolved: %s", ic.c_str()),
                                   {{"logical", ic}, {"kind", "sprite"}});
                    continue;
                }
                const float sc =
                    (rr->h > 0 && s->getContentSize().height > 0) ? rr->h / s->getContentSize().height : 1.0f;
                s->setScale(sc);
                // The icon's anchor is the layout row's BOTTOM-left (0,0 in scene); `placeNodeAnchor` flips y.
                layout::placeNodeAnchor(s, ui->frame(), {x, rr->y + rr->h}, {0.0f, 0.0f});
                ui->addChild(s, 2);
                printf("UNITDETAIL: role icon %-28s at (%.0f,%.0f) scale=%.2f\n", ic.c_str(), x,
                       layout::toScenePoint({x, rr->y + rr->h}, ui->frame()).y, sc);
                x += s->getContentSize().width * sc;
            }
        }
    }

    // The numbers: real strings now the rows exist; the max-lv row is the one the client anchors
    // BOTTOM_LEFT (`setUnitLevelInfo` 0x25c6564), not the others' BOTTOM_RIGHT.
    for (int i = 0; i < 6; ++i)
    {
        const int stat = statAt(i);
        if (stat >= 0)
            setNumber(ui, kStatRows[i], std::to_string(stat));
        else
        {
            ui->setRowVisible(kStatRows[i], false);
            printf("UNITDETAIL: %s has no value at lv %d -- the row is hidden, not invented\n", kStatNames[i], lv);
        }
    }
    setNumber(ui, "unit_lv_number", std::to_string(lv));
    if (u.maxLv > 0)
        setNumber(ui, "unit_max_lv_number", "/" + std::to_string(u.maxLv));
    if (ax::Node* n = ui->firstNode("unit_max_lv_number"))
        if (const auto rr = ui->resolveRowRect("unit_max_lv_number", {}); rr.has_value())
            layout::placeNodeAnchor(n, ui->frame(), {rr->x, rr->y + rr->h}, ax::Vec2(0.0f, 0.0f));

    printf("UNITDETAIL: unit=%d name=%s rarity=%d maxLv=%d lv=%d growthType=%d growthPct=%d\n", uid, unitName.c_str(),
           u.rarity, u.maxLv, lv, u.growthType, pct);
    printf("UNITDETAIL: job  id=%s name='%s' (%s)%s\n", u.jobId.c_str(), jobName.c_str(),
           u.jobEn.empty() ? (u.jobJp.empty() ? "no F_JOB_MST row" : "JP, no EN text") : "EN",
           jobName.empty() ? " -- badge left blank" : "");
    printf("UNITDETAIL: role ids=[%s] names=[%s] icons=[%s] badge=%s (UNIT_ROLE_TYPE_FLG=%d)\n", u.roleIds.c_str(),
           u.roleEn.c_str(), u.roleIcons.c_str(), badge.c_str(), unitIndex().roleTypeFlg);
    for (int i = 0; i < 6; ++i)
        printf("UNITDETAIL: %-3s = %-6d  (tuple %s)\n", kStatNames[i], statAt(i), u.stats[i].c_str());
    return {ui, badge};
}

UnitDetailScreen::UnitDetailScreen(int slot, UnitView view, int deckNo)
    : _view(std::move(view)), _slot(slot), _deckNo(deckNo)
{}

void UnitDetailScreen::build(UiSlotHost& host)
{
    host.clearSlot(11);
    // The client's `setBaseLayer(0)` equivalent (onSceneVisible 0x25d5c0c's ground): `common_bg-2.png` on
    // the base layer (slot 1, outside the fade bands), replacing the previous screen's ground.
    drawCommonGround(host, {probeResW(), probeResH()});
    fflush(stdout);

    const UnitDetailPage page = buildUnitDetailPage(_view, {});
    _ui                       = page.ui;
    if (_ui == nullptr)
    {
        printf("UNITDETAIL: slot %d page build FAILED - the ground stays up\n", _slot);
        fflush(stdout);
        return;
    }
    host.slot(11)->addChild(_ui);

    // `setSubHeaderUi` 0x25c3164 overrides the shared builder: the HEADER CSV's own return/name rows are the
    // single header (no legacy plate/back); only Return is wired, every other control prints deferred.

    _ui->setOnActivate([this](const std::string& row) {
        if (row == "unit_button_return_off")
        {
            if (onBack)
                onBack();
            return;
        }
        printf("UNITDETAIL: %s tapped - route not built this pass (equip/tabs/status switch/favorite/library)\n",
               row.c_str());
        fflush(stdout);
    });
    for (const char* row :
         {"unit_status_button_equip", "unit_status_button_chara", "unit_status_button_magic",
          "unit_status_button_special", "unit_status_button_category", "unit_status_switch", "unit_library_button"})
        if (const auto r = _ui->resolveRowRect(row, {}); r.has_value())
            _ui->addTouchTarget(row, *r);

    printf(
        "UNITDETAIL: slot %d page (deck %d) - status view built (header rows; no legacy sub-header); tabs/switch "
        "deferred\n",
        _slot, _deckNo);
    fflush(stdout);
}

void UnitDetailScreen::teardown(UiSlotHost& host)
{
    host.clearSlot(11);  // the page goes with the slot; the slot-1 ground stays (the client's layer 1)
    _ui = nullptr;
}

void UnitDetailScreen::setInputEnabled(bool on)
{
    if (_ui != nullptr)
        _ui->setInputEnabled(on);
}
