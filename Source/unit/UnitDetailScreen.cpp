// UnitDetailScreen.cpp -- the pushed Status page. See the header for the module's contract.
//
// Composition order mirrors the client's `UnitDetailScene::loadFiles` 0x25d5010 + `initialize` 0x25d59b0:
// outer family csv, then the header / common / status sections, each anchored by its `*_offset` row.
// The status numbers are the client's bitmap rows (`setUnitParameter` 0x25c6cf8): font 6 bottom-right,
// the max-lv "/"+maxLv font 0 bottom-left -- the old scaffold's TTF numbers were the visible wrong.

#include "unit/UnitDetailScreen.h"

#include "battle/BattleUnitStatus.h"  // UnitStatusTotals + unitMenuStatusTotals (the fold)
#include "core/BitmapNumber.h"        // the client's BitmapLabelEx: the stat/Lv digits
#include "core/ClientText.h"          // defaultFontPath
#include "core/Log.h"                 // logx::emit -- structured content.missing
#include "core/Resolution.h"          // layoutFamilyCsv, probeResH/probeResW
#include "core/SharedChrome.h"        // drawCommonGround: the client's ground sprite on the base layer
#include "core/UiPlacement.h"         // layout:: value types (the stand/icons' placement)
#include "core/UiScene.h"
#include "res/ResourceProvider.h"
#include "state/Authority.h"
#include "unit/UnitDetailOverlay.h"
#include "unit/UnitDisplay.h"
#include "unit/UnitStatRows.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace
{
const char* const kStatNames[6] = {"HP", "MP", "ATK", "DEF", "MAG", "SPR"};
const char* const kStatRows[6] = {"unit_status_hp_number",      "unit_status_mp_number",    "unit_status_attack_number",
                                  "unit_status_defense_number", "unit_status_magic_number", "unit_status_mnd_number"};

// setUnitRarity's blink loop: DelayTime(1.5), Repeat(FadeOut(0.7), Delay(1), FadeIn(0.7), Delay(1)).
void startRarityBlink(ax::Node* node)
{
    auto* cycle = ax::Sequence::create(ax::FadeOut::create(0.7f), ax::DelayTime::create(1.0f), ax::FadeIn::create(0.7f),
                                       ax::DelayTime::create(1.0f), nullptr);
    node->runAction(ax::Sequence::create(ax::DelayTime::create(1.5f),
                                         ax::Repeat::create(cycle, static_cast<unsigned int>(-1)), nullptr));
}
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
    // The client's UnitDetail uses getTotal* + getTotalAdd* (0x25c6cf8): main = TOTAL, not the base curve.
    UnitStatusTotals totals = unitMenuStatusTotals(view);
    if (pct < 0)
        for (int i = 0; i < 6; ++i)
        {
            totals.total[i] = statAt(i);  // the max tuple, not an invented curve value
            totals.add[i]   = 0;
        }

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
    cfg.zRows["unit_statusbg"]  = -1;
    cfg.zRows["unit_exp_gauge"] = 1;  // the gauge draws over the exp bar (`setUnitLevelInfo` 0x25c6564)
    // `deferred`, not `hidden` (hidden skips rect registration): the client never draws the stand anchor
    // (0x25c4980); the six mini-number rows join so the helper can place its BitmapNumbers off their rects.
    cfg.deferred = {"unit_charastand_large",
                    "unit_raritystar",  // rarity row is an anchor only
                    // the flick-area row is the overlay's flick rule's rect: built hidden (never revealed),
                    // rect registered -- `hidden` would skip the registration.
                    "unit_detail_flick_area",
                    // loadFiles 0x25d5010 anchors both overlay CSVs at this base-layout row (640x1136 y=215);
                    // built hidden so UnitDetailOverlay can read the same resolution-selected anchor rect.
                    "unit_detail_equip_resist_offset", "unit_status_up_mini_hp_number", "unit_status_up_mini_mp_number",
                    "unit_status_up_mini_attack_number", "unit_status_up_mini_defense_number",
                    "unit_status_up_mini_magic_number", "unit_status_up_mini_mnd_number"};
    cfg.hidden   = {
        // the other state of every toggle (a scaffold shows one state, as on the battle screen)
        "unit_button_return_on",
        "unit_favorite_on",
        "unit_library_button*",  // vestigial CSV rows: no libgame.so string refs
        "unit_status_switch_on",
        "unit_status_button_equip_on",
        "unit_status_button_on_chara",
        "unit_status_button_on_magic",
        "unit_status_button_on_special",
        "unit_status_button_on_category",
        // SwitchLabelButton state 0 shows the detail label ("Details"); the status label is state 1.
        "unit_status_switch_label_resist",  // not in libgame.so
        "unit_status_switch_label_status",
        // this slice shows the Status tab, so the left tab button reads "Equip"
        "unit_status_button_label_status",
        // unit_no_text is the localized No. label (shown); unit_number is built via numberRows below.
        "unit_notice_text",
        "unit_notice_icon",
        "unit_tribe_icon",
        // EX level / NV badge: save-data territory (no ex/nv state in the host's projection). The exp block:
        // bar + gauge draw via the shared fill; bg/extend/next/lvup are result/mix-screen rows -- keep hidden.
        "unit_chara_label_exlv",
        "unit_cur_exlv",
        "unit_nv_exlv_icon",
        "unit_lvup_info",
        "unit_next_exp_number",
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
        "unit_detail_scrlarea",
        "unit_detail_scrlbar",
        "unit_detail_noequip_confirm_offset",
        "unit_detail_sublimation_tab_offset",
        "unit_detail_category_announce_offset",
    };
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
    // setSubHeaderUi 0x25c3164: createStringLabel of GameScene::getText("UNIT_NO"), align 4 at getPoint(4).
    std::string noLabel = "No.";
    if (const auto it = uiTextTable().find("UNIT_NO"); it != uiTextTable().end() && !it->second.empty())
        noLabel = it->second;
    cfg.texts["unit_no_text"] = noLabel;
    auto& noSpec              = cfg.labelSpecs["unit_no_text"];
    noSpec.align              = 4;
    noSpec.ax                 = 0.0f;
    noSpec.ay                 = 0.5f;
    // `setUnitName` 0x25c3b60: createStringLabelListWithFixWidthSize over the row box -- align 4, the row's
    // own font size, white, no shadow copy.
    auto& nameSpec  = cfg.labelSpecs["unit_name_text"];
    nameSpec.boxFit = UiLayoutConfig::LabelBoxFit::Width;
    nameSpec.align  = 4;
    // The status/Lv digits are bitmap rows, not TTF (`setUnitParameter` 0x25c6cf8 / `setUnitLevelInfo`
    // 0x25c6564): font 6 bottom-right, max-lv "/" font 0; strings set after the build, max-lv re-anchored.
    cfg.numberRows = {{"unit_number", 0},
                      {"unit_status_hp_number", 6},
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
    // The legacy Back art is JP in common.plist; the EN overlay's frame is aliased over it.
    applyLegacyBackFrameAlias(cfg);

    // The canonical overlay: ONE builder, two consumers (this page and PROBE_MODE=unitdetail). The flick
    // rule rides the base page's raw pointer stream, so it is wired before the scene exists.
    UnitDetailOverlay* overlay = UnitDetailOverlay::create(view, opts.tag);
    cfg.onPointer = [overlay](PointerPhase phase, float x, float y) { return overlay->onPointer(phase, x, y); };
    UiScene* ui   = UiScene::create(cfg);
    if (ui == nullptr)
    {
        printf("UNITDETAIL: page build FAILED (layout %s)\n", cfg.csvs[0].c_str());
        return {};
    }
    overlay->attach(ui, opts.overlay);
    const auto baseActivate = ui->activateHandler();
    ui->setOnActivate([overlay, baseActivate](const std::string& row) {
        if (overlay->handleActivate(row))
            return;
        if (baseActivate)
            baseActivate(row);
    });
    // setSubHeaderUi 0x25c3164 reads getFavorite (+0x508) into favorite_star_on/off; the SE follows the state.
    if (view.inst.favorite != 0)
        ui->setRowFrame("unit_favorite_off", "favorite_star_on.png");
    ui->setRowSe("unit_favorite_off", view.inst.favorite != 0 ? "se_system_common_no_1" : "se_system_common_ok_1");

    // Whole-function port of setUnitRarity(UnitMst*) 0x25cb724 (setRarityStarUI 0x19fbf1c/0x19fbf40).
    if (const auto sr = ui->resolveRowRect("unit_raritystar", {}))
    {
        const int maxRarity  = u.seriesMaxRarity;
        const bool neoVision = u.nvType == 1 || u.nvType == 2;  // UnitMst::isNeoVision 0x1cf92e4
        const float pitch    = sr->w + 2.0f;
        const bool blink     = u.has7StarClassUp || u.hasNvShiftClassUp;
        for (int i = 0; i < 7; ++i)
        {
            const bool filled = (i + 1) <= u.rarity;
            const char* frame = filled ? "unit_raritystar.png" : "unit_blankraritystar.png";
            auto* star        = ax::Sprite::createWithSpriteFrameName(frame);
            if (!star)
            {
                if (logx::once(frame))
                    logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                               logx::fmt("UNITDETAIL: %s UNRESOLVED - rarity star not drawn", frame),
                               {{"logical", frame}, {"kind", "sprite_frame"}});
                continue;
            }
            layout::placeNode(star, ui->frame(), {sr->x + pitch * (float)i, sr->y}, {sr->w, sr->h}, {0.0f, 1.0f});
            star->setVisible(!neoVision && i < maxRarity);
            if (blink)
                startRarityBlink(star);
            ui->addChild(star, 1);
        }
        if (neoVision)
        {
            const char* frame = u.nvType == 2 ? "unit_raritystar_nvplus.png" : "unit_raritystar_nv.png";
            if (auto* nv = ax::Sprite::createWithSpriteFrameName(frame))
            {
                layout::placeNodeAnchor(nv, ui->frame(), {sr->x + layout::drawnSize(nv).w * 0.5f, sr->y + sr->h * 0.5f},
                                        {0.5f, 0.5f});
                ui->addChild(nv, 1);
            }
        }
        // The this+0x708 overlay: the class-up badge chosen by nvType and the two class-up flags.
        const char* overlay = nullptr;
        if (u.nvType == 1)
        {
            if (u.hasNvShiftClassUp)
                overlay = "unit_raritystar_nvplus2.png";
        }
        else if (u.nvType == 0)
        {
            if (!u.hasNvShiftClassUp)
            {
                if (u.has7StarClassUp)
                    overlay = "unit_raritystar_nv2.png";
            }
            else
                overlay = "unit_raritystar_nvplus2.png";
        }
        if (overlay != nullptr)
            if (auto* badge = ax::Sprite::createWithSpriteFrameName(overlay))
            {
                layout::placeNodeAnchor(badge, ui->frame(),
                                        {sr->x + layout::drawnSize(badge).w * 0.5f, sr->y + sr->h * 0.5f - 10.0f},
                                        {0.5f, 0.5f});
                startRarityBlink(badge);
                ui->addChild(badge, 2);
            }
        printf("UNITDETAIL: rarity=%d maxRarity=%d (series %s) stars=%d pitch %.0f%s%s\n", u.rarity, maxRarity,
               u.series.c_str(), maxRarity, pitch, neoVision ? " nv" : "", overlay ? " overlay" : "");
    }

    // setSubHeaderUi 0x25c3164: IntToString(UnitMst+0xe8) = dispOrder (not the unit id), font 0.
    if (const auto nr = ui->resolveRowRect("unit_number", {}))
        if (ax::Node* noNode = ui->firstNode("unit_no_text"))
            if (auto* num = dynamic_cast<BitmapNumber*>(ui->firstNode("unit_number")))
            {
                const auto tr = ui->resolveRowRect("unit_no_text", {});
                const float x = (tr ? tr->x : 0.0f) + layout::drawnSize(noNode).w;
                const float y = nr->y + nr->h * 0.5f;
                num->setString(std::to_string(u.dispOrder));
                num->setLocalZOrder(1);
                layout::placeNodeAnchor(num, ui->frame(), {x, y}, {0.0f, 0.5f});
                printf("UNITDETAIL: no '%s%d' dispOrder=%d at (%.0f,%.0f) font 0\n", noLabel.c_str(), u.dispOrder,
                       u.dispOrder, x, y);
            }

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

    // The numbers: `UnitDetailCommonScene::setUnitParameter` 0x25c6cf8 -- mains TOTAL + add minis via the
    // shared block; the max-lv row is the one the client anchors BOTTOM_LEFT (`setUnitLevelInfo` 0x25c6564).
    unitstats::drawStatusBlock(ui, totals, unitstats::MiniAnchor::BottomRight, "UNITDETAIL");
    // The curve-refusing edge: hide the main row as before, never invent a value.
    for (int i = 0; i < 6; ++i)
        if (statAt(i) < 0)
        {
            ui->setRowVisible(kStatRows[i], false);
            printf("UNITDETAIL: %s has no value at lv %d -- the row is hidden, not invented\n", kStatNames[i], lv);
        }
    unitstats::setNumberText(ui, "unit_lv_number", std::to_string(lv), "UNITDETAIL");
    if (u.maxLv > 0)
        unitstats::setNumberText(ui, "unit_max_lv_number", "/" + std::to_string(u.maxLv), "UNITDETAIL");
    if (ax::Node* n = ui->firstNode("unit_max_lv_number"))
        if (const auto rr = ui->resolveRowRect("unit_max_lv_number", {}); rr.has_value())
            layout::placeNodeAnchor(n, ui->frame(), {rr->x, rr->y + rr->h}, ax::Vec2(0.0f, 0.0f));
    unitstats::drawLevelExpBar(ui, lv, u.maxLv, view.inst.exp, needUnitExpByUnitId(uid, lv + 1), "UNITDETAIL");

    printf("UNITDETAIL: unit=%d name=%s rarity=%d maxLv=%d lv=%d growthType=%d growthPct=%d\n", uid, unitName.c_str(),
           u.rarity, u.maxLv, lv, u.growthType, pct);
    printf("UNITDETAIL: job  id=%s name='%s' (%s)%s\n", u.jobId.c_str(), jobName.c_str(),
           u.jobEn.empty() ? (u.jobJp.empty() ? "no F_JOB_MST row" : "JP, no EN text") : "EN",
           jobName.empty() ? " -- badge left blank" : "");
    printf("UNITDETAIL: role ids=[%s] names=[%s] icons=[%s] badge=%s (UNIT_ROLE_TYPE_FLG=%d)\n", u.roleIds.c_str(),
           u.roleEn.c_str(), u.roleIcons.c_str(), badge.c_str(), unitIndex().roleTypeFlg);
    for (int i = 0; i < 6; ++i)
        printf("UNITDETAIL: %-3s = %lld   add %+lld   base %lld   (tuple %s)\n", kStatNames[i], totals.total[i],
               totals.add[i], static_cast<long long>(statAt(i)), u.stats[i].c_str());
    return {ui, badge, overlay};
}

UnitDetailScreen::UnitDetailScreen(int slot, UnitView view, int deckNo)
    : _view(std::move(view)), _slot(slot), _deckNo(deckNo)
{
    _favoriteSnapshot = _view.inst.favorite != 0 ? 1 : 0;
}

void UnitDetailScreen::build(UiSlotHost& host)
{
    host.clearSlot(11);
    // The client's `setBaseLayer(0)` equivalent (onSceneVisible 0x25d5c0c's ground): `common_bg-2.png` on
    // the base layer (slot 1, outside the fade bands), replacing the previous screen's ground.
    drawCommonGround(host, {probeResW(), probeResH()});
    fflush(stdout);

    const UnitDetailPage page = buildUnitDetailPage(_view, {});
    _ui                       = page.ui;
    _overlay                  = page.overlay;
    if (_ui == nullptr)
    {
        printf("UNITDETAIL: slot %d page build FAILED - the ground stays up\n", _slot);
        fflush(stdout);
        return;
    }
    host.slot(11)->addChild(_ui);

    // `setSubHeaderUi` 0x25c3164 overrides the shared builder: the HEADER CSV's own return/name rows are the
    // single header (no legacy plate/back); Return + favorite are wired, the other controls print deferred.

    _ui->setOnActivate([this](const std::string& row) {
        if (_overlay != nullptr && _overlay->handleActivate(row))
            return;
        if (row == "unit_favorite_off")
        {
            const bool nowOn    = _view.inst.favorite == 0;
            _view.inst.favorite = nowOn ? 1 : 0;
            _ui->setRowFrame("unit_favorite_off", nowOn ? "favorite_star_on.png" : "favorite_star_off.png");
            _ui->setRowSe("unit_favorite_off", nowOn ? "se_system_common_no_1" : "se_system_common_ok_1");
            printf("UNITDETAIL: favorite -> %d\n", _view.inst.favorite);
            fflush(stdout);
            return;
        }
        if (row == "unit_button_return_off")
        {
            commitFavoriteChange();
            if (onBack)
                onBack();
            return;
        }
        printf("UNITDETAIL: %s tapped - route not built this pass (equip/tabs/status switch)\n", row.c_str());
        fflush(stdout);
    });
    for (const char* row : {"unit_status_button_equip", "unit_status_button_chara", "unit_status_button_magic",
                            "unit_status_button_special", "unit_status_button_category", "unit_status_switch"})
        if (const auto r = _ui->resolveRowRect(row, {}); r.has_value())
            _ui->addTouchTarget(row, *r);

    printf(
        "UNITDETAIL: slot %d page (deck %d) - status view built (header rows; no legacy sub-header); tabs/switch "
        "deferred\n",
        _slot, _deckNo);
    fflush(stdout);
}

void UnitDetailScreen::commitFavoriteChange()
{
    const int fav = _view.inst.favorite != 0 ? 1 : 0;
    if (fav == _favoriteSnapshot)
        return;
    _favoriteSnapshot = fav;
    const char* dir   = std::getenv("PROBE_SLOT_DIR");
    if (dir == nullptr || *dir == '\0')
    {
        printf("UNITDETAIL: favorite %d not written -- no PROBE_SLOT_DIR\n", fav);
        fflush(stdout);
        return;
    }
    state::UnitFavoriteCommand cmd;
    cmd.instanceId           = _view.instanceId;
    cmd.favorite             = fav;
    const state::Outcome out = state::applyUnitFavorite(dir, cmd, true);
    for (const auto& line : out.applied)
        printf("FAVORITE: applied  %s\n", line.c_str());
    for (const auto& line : out.refusals)
        printf("FAVORITE: REFUSED  %s\n", line.c_str());
    printf("FAVORITE: %s -- %zu applied, %zu refusal(s)\n", out.ok ? "OK" : "REJECTED", out.applied.size(),
           out.refusals.size());
    if (out.ok)
        playerState().setUnitFavorite(_view.instanceId, fav != 0);
    fflush(stdout);
}

void UnitDetailScreen::teardown(UiSlotHost& host)
{
    commitFavoriteChange();
    host.clearSlot(11);  // the page goes with the slot; the slot-1 ground stays (the client's layer 1)
    _ui = nullptr;
}

void UnitDetailScreen::setInputEnabled(bool on)
{
    if (_ui != nullptr)
        _ui->setInputEnabled(on);
}
