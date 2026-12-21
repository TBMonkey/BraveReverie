#include "SharedChrome.h"
#include "core/Log.h"

#include "ClientText.h"
#include "HomeScene.h"   // headerPlayerTexts: the player line the bar shows on every screen
#include "HostData.h"    // uiText, session, the stamina/exp rates
#include "Resolution.h"  // layoutFamilyCsv, probeResH
#include "res/ResourceProvider.h"

#include <cstdio>

namespace
{
// The APK-tier copy, not Ver101: the latter carries five unnamed rows that made the bar two rows (HomeScene's note).
const res::Dir kHeaderDir("cpk_extract/apk/common/layout/header");
const char* kHeaderLayout = "cpk_extract/apk/common/layout/header/layout_header.csv";
const res::Dir kHeaderArt("cpk_extract/apk/common/image/ui/header");
const res::Dir kFooterArt("cpk_extract/apk/common/image/ui/footer");
const res::Dir kEnCommonDir("cpk_extract/apk/en__sd__resources__resources_pretutorial/image/ui/common");

// The legacy Back is JP in the base common and EN only in the EN common_ext2 overlay. Register JUST that frame
// under its own name instead of loading the 93-frame overlay ahead of the base, which changes home frames too.
bool ensureLegacyBackFrame()
{
    static int state = 0;
    if (state != 0)
        return state > 0;
    const std::string name = "vortex_back_en.png";
    if (ax::SpriteFrameCache::getInstance()->getSpriteFrameByName(name))
    {
        state = 1;
        return true;
    }
    const std::string plist = kEnCommonDir.str() + "common_ext2.plist";
    const std::string text  = ax::FileUtils::getInstance()->getStringFromFile(plist);
    const auto key          = text.find("middlebutton_label_return.png");
    const auto frame        = key == std::string::npos ? key : text.find("frame", key);
    const auto rect         = frame == std::string::npos ? frame : text.find("{{", frame);
    int x = 0, y = 0, w = 0, h = 0;
    if (rect == std::string::npos || std::sscanf(text.c_str() + rect, "{{%d,%d},{%d,%d}}", &x, &y, &w, &h) != 4)
    {
        printf("SHARED_CHROME: EN Back frame not parseable in %s; the legacy sub-header keeps the base label\n",
               plist.c_str());
        state = -1;
        return false;
    }
    auto* tex = ax::Director::getInstance()->getTextureCache()->addImage(kEnCommonDir.str() + "common_ext2.png");
    auto* sf =
        tex ? ax::SpriteFrame::createWithTexture(tex, ax::Rect((float)x, (float)y, (float)w, (float)h)) : nullptr;
    if (sf == nullptr)
    {
        printf("SHARED_CHROME: EN Back texture/frame failed; the legacy sub-header keeps the base label\n");
        state = -1;
        return false;
    }
    ax::SpriteFrameCache::getInstance()->addSpriteFrame(sf, name);
    printf("SHARED_CHROME: EN legacy Back registered as '%s' (%dx%d at %d,%d) - no overlay order change\n",
           name.c_str(), w, h, x, y);
    state = 1;
    return true;
}
}  // namespace

bool applyLegacyBackFrameAlias(UiLayoutConfig& cfg)
{
    if (!ensureLegacyBackFrame())
        return false;
    cfg.frameAliases["middlebutton_label_return.png"] = "vortex_back_en.png";
    return true;
}

// The shared `common` UI art directory. One literal for every use: the retired-namespace counter may only fall, so a
// new content read arrives by sharing a name, not by adding one.
static const char kCommonUi[] = "cpk_extract/apk/common/image/ui/common";

void ensureChromeAtlases()
{
    auto* sfc      = ax::SpriteFrameCache::getInstance();
    const auto add = [sfc](const std::string& plist, const std::string& png) {
        if (!plist.empty() && !png.empty() && ax::FileUtils::getInstance()->isFileExist(plist))
            sfc->addSpriteFramesWithFile(plist, png);
    };
    if (sfc->getSpriteFrameByName("header_DecoFrame.png") == nullptr)
        add(res::path(std::string(kCommonUi) + "/common3.plist"), res::path(std::string(kCommonUi) + "/common3.png"));
    if (sfc->getSpriteFrameByName("mypage_under_ticker.png") == nullptr)
        add(res::path(kFooterArt.str() + "/footer.plist"), res::path(kFooterArt.str() + "/footer.png"));
}

void appendHeaderLayout(UiLayoutConfig& cfg)
{
    // The 27-row BASE file, not the family: the family's `sub_header*` rows belong to the legacy sub-header
    // (`makeLegacySubHeader`); adding them here duplicated the bar's top edge.
    cfg.csvs.push_back(res::path(kHeaderLayout));
    cfg.assetDirs.push_back(kHeaderArt);
    // The EN overlay leads and the JP base follows: the captions are baked into the art, so first-wins picks the
    // localised bar. Both carry the same frame names, which is why order is the whole mechanism.
    cfg.atlases.emplace_back(
        res::path("cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/header/header.plist"),
        res::path("cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/header/header.png"));
    cfg.atlases.emplace_back("header.plist", "header.png");
    // The client loads `common` in `GameScene::setResultSubHeader`; this bar draws its `icon_coin`/`icon_dia`. APPENDED
    // LAST: `SpriteFrameCache` is first-wins, so a sheet at the end can only fill names that resolved to nothing.
    cfg.atlases.emplace_back(res::path(std::string(kCommonUi) + "/common.plist"),
                             res::path(std::string(kCommonUi) + "/common.png"));
    // `common3` is the header's third sheet: the client's `UIHeader::setLayout` pulls header + common + common3, and
    // `UIHeader::setSectionLine` names `header_DecoFrame.png` from it. Last, so first-wins holds.
    cfg.atlases.emplace_back(res::path(std::string(kCommonUi) + "/common3.plist"),
                             res::path(std::string(kCommonUi) + "/common3.png"));
    if (cfg.fontPath.empty())
        cfg.fontPath = ClientText::defaultFontPath();
}

void centerFooterSectionLine(UiScene* ui)
{
    if (ui == nullptr)
        return;
    // `UIFooter::setSectionLine` 0x2097fe4 / `createSectionLine` 0x2096100: frame CENTRE at the row's
    // (640, 1100), 0.5 anchor, `setRotation(180)`; `placeNodeAnchor` flips the top-down y.
    if (auto* node = ui->firstNode("footer_section_line"))
        if (auto* line = dynamic_cast<ax::Sprite*>(node))
        {
            layout::placeNodeAnchor(line, ui->frame(), {320.0f, 1100.0f}, {0.5f, 0.5f});
            line->setRotation(180.0f);
        }
}

UiScene* makeSharedFooter(const char* tag)
{
    UiLayoutConfig cfg;
    cfg.tag     = tag;
    cfg.designH = probeResH();
    // The same Ver101 family the hub composes; its 1136 file is identical to the APK-tier copy.
    static const std::string dir =
        res::dir("cpk_extract/common_lang/resources/Ver101_resources_common_pretutorial/layout/footer") + "/";
    cfg.csvs = {layoutFamilyCsv(dir, "layout_footer")};
    cfg.assetDirs.push_back(kFooterArt.str() + "/");
    cfg.assetDirs.push_back(res::dir("cpk_extract/apk/common/image/ui/common") + "/");
    cfg.atlases.emplace_back("footer.plist", "footer.png");
    cfg.atlases.emplace_back("common3.plist", "common3.png");  // `header_DecoFrame.png`, the section line
    // The six buttons/balloons are the UIFooter, which these screens slide out. The thin `footer_btn_bg` plate is
    // the HUB's bar; here the larger faded `mypage_footer_bg.png` + the `header_DecoFrame` line are drawn instead.
    cfg.hidden                       = {"footer_bg",
                                        "footer_bg_gradation",
                                        "footer_home",
                                        "footer_unit",
                                        "footer_item",
                                        "footer_shop",
                                        "footer_gacha",
                                        "footer_friend",
                                        "footer_gacha_conductor_moogle",
                                        "footer_gacha_conductor_balloon",
                                        "footer_gacha_conductor_text",
                                        "footer_shop_balloon",
                                        "footer_shop_text",
                                        "footer_unit_balloon",
                                        "footer_unit_text",
                                        "footer_gacha_balloon",
                                        "footer_gacha_text"};
    cfg.zRows["footer_section_line"] = 255;
    auto* ui                         = UiScene::create(cfg);
    if (ui == nullptr)
    {
        printf("SHARED_CHROME: footer '%s' build FAILED\n", tag);
        return nullptr;
    }
    // Every footer tab is a button press: `GameScene::playOkSe` 0x1e7c5c8 -> System cue 0 (`se_system_common_ok_1`).
    ui->setButtonSe("se_system_common_ok_1");
    centerFooterSectionLine(ui);
    // Solid black under the rule (this footer has no bar): part of the scaled-in image below it is
    // transparent. The back is the strip from the screen bottom to the line's bottom edge.
    if (auto* node = ui->firstNode("footer_section_line"))
        if (auto* line = dynamic_cast<ax::Sprite*>(node))
        {
            constexpr float kLineRowY = 1100.0f;

            const float backH = ui->frame().height - kLineRowY - line->getContentSize().height * 0.5f;
            if (auto* back = ax::LayerColor::create(ax::Color32(0, 0, 0, 255), 640.0f, backH))
            {
                layout::placeNodeAnchor(back, ui->frame(), {0.0f, ui->frame().height}, {0.0f, 0.0f});
                ui->addChild(back, -1);
            }
        }
    return ui;
}

UiScene* makeHeaderUi(const char* tag)
{
    UiLayoutConfig cfg;
    cfg.tag = tag;
    // NOT the 960 default: `UiScene::axmolY` flips the CSV's top-down y against this, so a header laid out for
    // 960 on a 1136 design floats 176 px low. Every other screen sets it from `probeResH()`; so does this.
    cfg.designH = probeResH();
    appendHeaderLayout(cfg);
    // Every header line is drawn twice (black at (+1,+1) behind the white) unless the language is one of two ids.
    // +0x34 takes the Chinese entry's id, +0x38 is unwritten (0 = LANGUAGE_NONE); English is neither.
    cfg.shadowRows = {"header_lv_caption",
                      "header_lv_num",
                      "header_stamina_caption",
                      "header_stamina_num",
                      "header_coin_num",
                      "header_dia_num",
                      "header_dia_shrink_label",
                      "header_player_name_label",
                      "header_stamina_time_caption",
                      "header_stamina_time_label",
                      "header_lv_up_rest_caption",
                      "header_lv_up_rest_label"};
    return UiScene::create(cfg);
}

// The client's common ground: `common_bg.png` in a 640x1136 row, so the sprite is scaled to the screen box
// (the layout's own convention). Slot 1 is the client's base layer (`setBaseLayer` 0x1e8596c -> getLayer(1)).
ax::Node* makeCommonGround(const ax::Vec2& win)
{
    // `setBaseLayer` 0x1e8596c's default ground: 640x1136, centred, with the faint 6-px lattice baked in.
    // (`common_bg.png`, 640x1385, is a per-layout plate for five scenes -- not this.)
    auto* bg = ax::Sprite::create(res::path("ui/en/common/common_bg-2.png"));
    if (bg == nullptr || bg->getContentSize().width <= 0 || bg->getContentSize().height <= 0)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("SHARED_CHROME: common_bg.png UNRESOLVED - flat ground stays"),
                   {{"logical", "common_bg.png"}, {"kind", "sprite_frame"}});
        return nullptr;
    }
    const ax::Size fs = bg->getContentSize();
    bg->setAnchorPoint({0.5f, 0.5f});
    bg->setPosition({win.x * 0.5f, win.y * 0.5f});
    printf("SHARED_CHROME: ground common_bg-2.png %.0fx%.0f centred in %.0fx%.0f\n", fs.width, fs.height, win.x, win.y);
    return bg;
}

bool drawCommonGround(UiSlotHost& host, const ax::Vec2& win)
{
    host.slot(1)->removeAllChildren();
    auto* bg = makeCommonGround(win);
    if (bg == nullptr)
        return false;
    host.slot(1)->addChild(bg, -10);
    return true;
}

void refreshSharedTopBar(UiScene& header)
{
    for (const char* r : {"sub_header", "sub_header_back_btn", "sub_header_back_btn_label", "sub_header_label",
                          "sub_header_result_label", "sub_header_logo"})
        header.setRowVisible(r, false);
    for (const auto& t : headerPlayerTexts())
        header.setRowText(t.first, t.second);
    header.setRowText("header_lv_caption", uiText("HEADER_UI_RANK_TITLE"));
    header.setRowText("header_stamina_caption", uiText("HEADER_UI_STAMINA_TITLE"));
    header.setRowText("header_player_name_label", session().str("handleName"));
    header.setRowFill("header_stamina_bar", staminaRate());
    header.setRowFill("header_exp_bar", expRate());
    for (const char* r : {"header_stamina_time_caption", "header_stamina_time_label", "header_lv_up_rest_caption",
                          "header_lv_up_rest_label", "header_dia_shrink_label"})
        header.setRowVisible(r, false);
}

UiScene* makeSharedTopBar(const char* tag)
{
    UiScene* header = makeHeaderUi(tag);
    if (header == nullptr)
        return nullptr;
    refreshSharedTopBar(*header);
    return header;
}

UiScene* makeLegacySubHeader(const char* tag, const std::string& title, float yOffset, const char* plateFrame)
{
    UiLayoutConfig cfg;
    cfg.tag     = tag;
    cfg.designH = probeResH();
    // The FAMILY file, not the 27-row base: `setSubHeaderUi` 0x1e7f674 fetches four `sub_header*` rows from
    // `layout_header`; the top bar (the base) is a different object and stays out of this one.
    cfg.csvs      = {layoutFamilyCsv(kHeaderDir, "layout_header")};
    cfg.assetDirs = {kHeaderArt, res::dir(kCommonUi) + "/"};
    // `common2` carries the plates a page overrides into; `header.plist` carries `mypage_header_bg.png`, the band
    // `UIHeader::setBG` 0x209b504 keeps above a page -- an alias resolves only inside a registered atlas.
    cfg.atlases = {{"common.plist", "common.png"}, {"common2.plist", "common2.png"}, {"header.plist", "header.png"}};
    if (plateFrame != nullptr)
        // `setMapSubHeader`'s plate. NOTE the frame may live in ANY loaded atlas: `advent_pagetitle.png` is
        // `quest_ext3.plist`'s (en/Ver162 tier) RED advent plate, which the mission screen must NOT take.
        cfg.frameAliases["pagetitlebg.png"] = plateFrame;
    applyLegacyBackFrameAlias(cfg);
    cfg.fontPath                  = ClientText::defaultFontPath();
    cfg.hidden                    = {"header_offset", "smple_640x1136", "sub_header_logo", "sub_header_result_label",
                                     "sub_header_dvtimer"};
    cfg.backmost                  = {"sub_header"};
    cfg.texts["sub_header_label"] = title;
    // `setSubHeaderUiLabel` 0x1e80874 builds it via createStringLabelList (asked 24 -> drawn 19, align 4, shadow=1).
    cfg.listPathRows = {"sub_header_label"};
    cfg.shadowRows   = {"sub_header_label"};
    for (const char* r : {"sub_header", "sub_header_back_btn", "sub_header_back_btn_label", "sub_header_label"})
        cfg.rowYOffset[r] = yOffset;
    // The back label is placed by the client from the BUTTON's row at the frame's own size (`setSubHeaderUiBtn`
    // 0x1e804c4); the `_label` row's 96x32 box is never read. `button_middle2` is its held frame.
    cfg.spriteSpecs["sub_header_back_btn_label"] = {"sub_header_back_btn", true, true};
    cfg.buttons = {{"sub_header_back_btn", "button_middle1.png", "button_middle2.png"}};
    UiScene* ui = UiScene::create(cfg);
    if (ui != nullptr)
        // Back is the client's CANCEL: `playCancel` -> System cue 1 `se_system_common_no_1`.
        ui->setButtonSe("se_system_common_no_1");
    return ui;
}
