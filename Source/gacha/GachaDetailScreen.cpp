// GachaDetailScreen.cpp -- the gacha detail screen (client GachaDetailScene, no client scene id),
// Pilot C Stage 5 wave 1. Contract docs/gacha_pull.md: PUBLIC API locked (§2d.1); shell + rows are
// §2b (P0 lock); idiomatic host UI (UiScene + staged Ver273 family + shared chrome), NOT a literal
// setBannerLayout 0x2138e54 / setBtnLayout 0x2143b18 transcription (both read during this run; the
// receipt cites what they settled). Lost frames are SUBSTITUTED, never reported missing (§2d);
// step-up / multi / reroll / pay / ticket arms deferred (§2b). Observables: built / cost / 0xa (box guard) / back / 0x1a (§2i).
// gacha-polish (operator emulator comparison): starry cosmos ground (Top's asset), the
// createDropRateButton 0x2142054 gate honoured via _row.rateGate50, _1 = normal / _2 = pressed faces.

#include "gacha/GachaDetailScreen.h"

#include "battle/BattleDamageDisplay.h"
#include "core/BitmapNumber.h"
#include "core/ClientText.h"
#include "core/Log.h"
#include "core/Resolution.h"
#include "core/SharedChrome.h"
#include "core/UiChrome.h"
#include "core/UiCommons.h"
#include "core/UiPlacement.h"
#include "core/UiScene.h"
#include "core/UiSlotHost.h"
#include "res/ResourceProvider.h"
#include "ss5/SS5Player.h"
#include "state/Authority.h"
#include "state/Wallet.h"

#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace
{
// The detail screen's rack slot: the work band, as every other route screen uses.
constexpr int kSlot = 3;

// The §2d consumed-row set (the build line's `rows=<n>`): banner, mogo, ratio, ticket-info btn/label,
// summon btn, droprate btn + label = 8; the droprate pair is absent when the rateGate50 gate is closed.
constexpr int kConsumedRows = 8;

// §2b createMoogleAnime 0x2142b1c (whole+clean): key `gacha_moogle_anime`, staged ssbp, pack
// `gacha_moogle_normal`, anim `anime`, loop 0 = forever (60 frames @ 30 fps, 3 cells).
constexpr const char* kMoogleDataKey = "gacha_moogle_anime";
constexpr const char* kMoogleSs5Path = "ui/gacha/gacha_animation.ssbp";
constexpr const char* kMooglePack    = "gacha_moogle_normal";
constexpr const char* kMoogleAnime   = "anime";

// §2b createDropRateButton: banner 1 (friend-point) takes the TICKET branch -- the label's client
// placement in 1136 is (541,113,85,28), NOT the CSV row's (492,124,132,44); the CSV row stays hidden.
constexpr layout::LayoutRect kDropRateLabelBox{541.0f, 113.0f, 85.0f, 28.0f};

// §2i cost widget: setBtnLayout widget rows (L CSV: icon 103,72 / price 131,81) ride the button rect
// as OFFSETS. §3.1: kind 51 keeps the face's baked icon + pill (price only); others draw their icon.
constexpr layout::LayoutRect kCostIconOffset{103.0f, 72.0f, 36.0f, 36.0f};
constexpr layout::LayoutRect kCostPriceOffset{131.0f, 81.0f, 62.0f, 20.0f};

// currency_matrix.md §3.1 icon mapping; icon_coin.png is an atlas frame (ui/common), the rest are bare
// staged PNGs under ui/gacha (§4); fallback icon_summon_ticket_5_1.png.
const char* costIconFile(int kind, int itemId)
{
    if (kind == 51)
        return "icon_friendpoint.png";
    if (kind == 50)
        return "icon_lapis.png";
    if (kind == 23 && itemId == 180)
        return "item_9133.png";
    if (kind == 20 && itemId == 1209000978)
        return "global_item_10258.png";
    if (kind == 30)
        return "icon_coin.png";
    return "icon_summon_ticket_5_1.png";
}

// Atlas frame first, then the bare staged file; nullptr = draw nothing (named gap).
ax::Sprite* makeCostIcon(const char* file)
{
    if (ax::SpriteFrameCache::getInstance()->getSpriteFrameByName(file))
        return ax::Sprite::createWithSpriteFrameName(file);
    const std::string path = res::file("ui/gacha", file);
    if (!path.empty() && ax::FileUtils::getInstance()->isFileExist(path))
        return ax::Sprite::create(path);
    return nullptr;
}

// §3.1: displayable = one non-9999 entry; free/9999/>1 entries draw no icon/price. useCost default 1.
bool displayableCost(const gacha::GachaCostFields& cost, int& kind, int& item, int& amount)
{
    if (cost.prefixed9999 || cost.entries.size() != 1 || cost.entries[0].empty())
        return false;
    const auto& e = cost.entries[0];
    kind          = e[0];
    item          = e.size() >= 2 ? e[1] : 0;
    amount        = e.size() >= 3 ? e[2] : 1;
    return true;
}

// Held for the cost pair (§3.1): readWallet(PROBE_GACHA_SAVE) when set, else 0; unreadable = 0.
long long walletHeld(const std::string& slotDir, int kind, int itemId)
{
    if (slotDir.empty())
        return 0;
    state::Wallet wallet;
    std::string error;
    if (!state::readWallet(slotDir, wallet, error))
        return 0;
    return wallet.held(kind, itemId);
}

// Ticket-info button frame by kind (§3.1): 51 bonds / 50 lapis / 23+20 ticket / else bonds.
const char* ticketInfoFrame(int kind)
{
    if (kind == 50)
        return "gacha_lapisticketinfo_1.png";
    if (kind == 23 || kind == 20)
        return "gacha_ticketinfo_1.png";
    return "gacha_bondsinfo.png";
}

// Shipped key -> string tables: `ffbe/game_text.tsv` + `host/gacha/gacha_text.tsv` (F_TEXT_GACHA v[0]);
// duplicates GachaTopScreen.cpp's loader (content can't include app), `<blank>` sentinel rule (§7.9).
void parseTextTable(const std::string& path, std::map<std::string, std::string>& out)
{
    const std::string text = ax::FileUtils::getInstance()->getStringFromFile(path);
    size_t p               = 0;
    while (p < text.size())
    {
        const size_t e   = text.find('\n', p);
        std::string line = text.substr(p, e == std::string::npos ? std::string::npos : e - p);
        p                = (e == std::string::npos) ? text.size() : e + 1;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty() || line[0] == '#')
            continue;
        const size_t tab = line.find('\t');
        if (tab == std::string::npos)
            continue;
        out[line.substr(0, tab)] = line.substr(tab + 1);
    }
}

const std::map<std::string, std::string>& gachaTextTable()
{
    static const std::map<std::string, std::string> table = [] {
        std::map<std::string, std::string> out;
        parseTextTable(res::envPath("PROBE_GAME_TEXT", "ffbe/game_text.tsv"), out);
        parseTextTable(res::envPath("PROBE_GACHA_TEXT", "host/gacha/gacha_text.tsv"), out);
        return out;
    }();
    return table;
}

std::string gachaUiText(const std::string& key)
{
    const auto& table = gachaTextTable();
    const auto it     = table.find(key);
    if (it == table.end())
        return std::string();
    return it->second == "<blank>" ? std::string() : it->second;
}

// gacha-polish: the starry cosmos ground (GachaTopScreen's setBaseLayer(4) asset), natural size centred
// on slot 1 -- banner 1 detail keeps it in flow and standalone (operator emulator comparison).
ax::Node* makeCosmosGround(const ax::Vec2& win)
{
    ax::Sprite* bg = ax::Sprite::create(res::file("ui/gacha", "gacha_cosmos_bg.png"));
    if (bg == nullptr || bg->getContentSize().width <= 0.0f || bg->getContentSize().height <= 0.0f)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   "GACHA_DETAIL: gacha_cosmos_bg.png UNRESOLVED",
                   {{"logical", "gacha_cosmos_bg.png"}, {"kind", "sprite_file"}});
        return nullptr;
    }
    bg->setAnchorPoint({0.5f, 0.5f});
    bg->setPosition({win.x * 0.5f, win.y * 0.5f});
    printf("GACHA_DETAIL: ground gacha_cosmos_bg.png %.0fx%.0f centred in %.0fx%.0f\n", bg->getContentSize().width,
           bg->getContentSize().height, win.x, win.y);
    return bg;
}

// The shared six-button footer (slot 106), duplicated from GachaTopScreen.cpp on purpose: that helper
// is file-local there and this file may not edit it; extracting it into SharedChrome is a parent call.
UiScene* makeGachaFooter()
{
    // Load the EN footer overlay BEFORE ensureChromeAtlases: SpriteFrameCache is first-wins, and that helper
    // loads the apk base footer first (the same overlay order HomeScene uses).
    ax::SpriteFrameCache::getInstance()->addSpriteFramesWithFile(res::file("ui/footer", "footer.plist"),
                                                                 res::file("ui/footer", "footer.png"));
    ensureChromeAtlases();
    UiLayoutConfig cfg;
    cfg.tag                          = "GACHA_FOOTER";
    cfg.designH                      = probeResH();
    cfg.fontPath                     = ClientText::defaultFontPath();
    cfg.csvs                         = {layoutFamilyCsv("layout/footer", "layout_footer")};
    cfg.assetDirs                    = {res::Dir("ui/footer")};
    cfg.atlases                      = {{res::file("ui/footer", "footer.plist"), res::file("ui/footer", "footer.png")}};
    cfg.zRows["footer_bg"]           = 1;
    cfg.zRows["footer_section_line"] = 255;
    for (const char* r : {"footer_home", "footer_unit", "footer_item", "footer_shop", "footer_gacha", "footer_friend"})
        cfg.zRows[r] = 2;
    cfg.hidden  = {"footer_shop_balloon",           "footer_shop_text",
                   "footer_unit_balloon",           "footer_unit_text",
                   "footer_gacha_balloon",          "footer_gacha_text",
                   "footer_gacha_conductor_moogle", "footer_gacha_conductor_balloon",
                   "footer_gacha_conductor_text"};
    UiScene* ui = UiScene::create(cfg);
    if (ui != nullptr)
    {
        ui->setButtonSe("se_system_common_ok_1");
        centerFooterSectionLine(ui);
    }
    return ui;
}
}  // namespace

GachaDetailScreen::GachaDetailScreen(gacha::GachaBannerRow row) : _row(std::move(row)) {}

void GachaDetailScreen::build(UiSlotHost& host)
{
    // gacha-polish: the starry cosmos ground (Top's asset), NOT common_bg-2 -- operator emulator
    // comparison. Shell: sub-header slot 101 (banner name, Back -2000) + shared footer.
    host.slot(kSlot)->removeAllChildren();
    host.slot(UiSlotHost::kSubHeaderSlot)->removeAllChildren();
    host.setOrigin({0.0f, 0.0f});
    const ax::Vec2 win = {probeResW(), probeResH()};
    host.slot(1)->removeAllChildren();
    if (ax::Node* bg = makeCosmosGround(win))
        host.slot(1)->addChild(bg);
    else
        host.slot(1)->addChild(ax::LayerColor::create(ax::Color32(18, 22, 38, 255), win.x, win.y));
    host.chrome().ensureHeader();
    host.chrome().slideInHeader();

    _sub = makeLegacySubHeader("GACHA_DETAIL_SUB", gachaUiText(_row.titleKey), 0.0f);
    if (_sub != nullptr)
    {
        host.slot(UiSlotHost::kSubHeaderSlot)->addChild(_sub);
        _sub->setOnActivate([this](const std::string& row) { onActivateRow(row); });
    }

    // §2b: disp layout + SIX file layouts (anchors: gacha_conf_offset / gacha_ticket_info_offset).
    // Ver273 family staged under the logical layout/gacha kind (§2d; Top/Tab/Detail/Confirm all here).
    constexpr const char* kLayoutDir = "layout/gacha";
    const std::string detailCsv      = layoutFamilyCsv(kLayoutDir, "layout_gachaDetail");
    const std::string buttonLCsv     = res::file(kLayoutDir, "layout_gachaButtonL.csv");
    const std::string confirmCsv     = res::file(kLayoutDir, "layout_gachaConfirm.csv");
    const std::string ticketInfoCsv  = res::file(kLayoutDir, "layout_gacha_ticket_info.csv");

    UiLayoutConfig cfg;
    cfg.tag       = "GACHA_DETAIL";
    cfg.csvs      = {detailCsv,
                     buttonLCsv,
                     res::file(kLayoutDir, "layout_gachaButtonR.csv"),
                     res::file(kLayoutDir, "layout_gachaButtonTicket.csv"),
                     confirmCsv,
                     res::file(kLayoutDir, "layout_gachaTicketSelect.csv"),
                     ticketInfoCsv};
    cfg.sections  = {{confirmCsv, "gacha_conf_offset"}, {ticketInfoCsv, "gacha_ticket_info_offset"}};
    cfg.fontPath  = ClientText::defaultFontPath();
    cfg.designH   = probeResH();
    cfg.assetDirs = {res::Dir("ui/gacha"), res::Dir("ui/window")};
    // §2b atlases image/ui/{common,gacha,gacha2,gacha3,shop}; the droprate frames live in the Ver112
    // pretutorial common atlas -- it joins last (first-wins; no earlier atlas carries the frame).
    cfg.atlases     = {{res::file("ui/gacha", "gacha.plist"), res::file("ui/gacha", "gacha.png")},
                       {res::file("ui/gacha", "gacha2.plist"), res::file("ui/gacha", "gacha2.png")},
                       {res::file("ui/gacha", "gacha3.plist"), res::file("ui/gacha", "gacha3.png")},
                       {res::file("ui/common", "common.plist"), res::file("ui/common", "common.png")},
                       {res::file("ui/shop", "shop.plist"), res::file("ui/shop", "shop.png")},
                       {res::file("ui/en/common", "common.plist"), res::file("ui/en/common", "common.png")}};
    cfg.interactive = true;

    // Lost frames -> same-family substitutes (§2d): banner -> fixture detailArt (listArt fallback);
    // face -> gacha_btn_n_2.png; mog_rare -> invisible frame (stateRow; the SS5 moogle is the art).
    const std::string bannerArt = res::file("ui/gacha", _row.detailArt.empty() ? _row.listArt : _row.detailArt);
    cfg.frameAliases["gacha_banner_rare.png"] = bannerArt;
    cfg.frameAliases["gacha_button_normal1.png"] =
        res::file("ui/gacha", "gacha_btn_n_1.png");  // gacha-polish: normal face
    cfg.frameAliases["mog_rare.png"] = res::file("ui/gacha", "gacha_textbg.png");

    // §2b deferred/out-of-arm rows: step-up, box, balloons, panels, arrows, ticket/exchange/multi
    // offsets, non-ticket droprate, ticket-info anchor + rows, and the five cache-only layouts.
    cfg.hidden = {
        "gacha_line",
        "gacha_ticket_list",
        "gacha_ticket_list_bar",
        "gacha_box_detail_box_num",
        "gacha_arrow_l",
        "gacha_arrow_r",
        "gacha_box_detail_btn",
        "gacha_box_detail_num",
        "gacha_box_detail_reset_btn",
        "gacha_box_detail_max",
        "gacha_mog_balloon_l",
        "gacha_mog_balloon_l_label",
        "gacha_mog_balloon_s",
        "gacha_mog_balloon_s_label",
        "gacha_panel_detail_offset",
        "gacha_panel_lottery_offset",
        "gacha_panel_lottery_result_offset",
        "gacha_sc_node",
        "gacha_step_up_*",
        "gacha_btn_left_offset",
        "gacha_btn_right_offset",
        "gacha_btn_offset_sc",
        "gacha_btn_ticket_offset",
        "gacha_ticket_select_offset",
        "gacha_ticket_info_offset",
        "gacha_droprate_info_label",
        "gacha_droprate_info_offset",
        "gacha_droprate_info_offset_on",
        "gacha_droprate_info_ticket_offset_on",
        "gacha_droprate_info_ticket_label",
        // layout_gachaButtonL.csv -- the widget is hand-authored from the §2b-locked offsets.
        "gacha_button_left_icon",
        "gacha_button_left",
        "gacha_button_left_price",
        "gacha_button_left_badge",
        "gacha_button_left_lapis",
        "gacha_button_left_ticket",
        "gacha_pay_button_left",
        "gacha_pay_button_left_badge",
        "gacha_pay_button_left_icon",
        "gacha_pay_button_left_price",
        // layout_gachaButtonR.csv / layout_gachaButtonTicket.csv -- the second / ticket buttons are
        // absent on banner 1 (§2b).
        "gacha_button_right_icon",
        "gacha_button_right_price",
        "gacha_pay_button_right",
        "gacha_pay_button_right_badge",
        "gacha_pay_button_right_icon",
        "gacha_pay_button_right_num",
        "gacha_pay_button_right_price",
        "gacha_button_right",
        "gacha_button_right_num",
        "gacha_button_right_badge",
        "gacha_button_ticket",
        "gacha_button_ticket_price",
        "gacha_pay_button_ticket",
        "gacha_pay_button_ticket_price",
        // layout_gachaConfirm.csv / layout_gachaTicketSelect.csv -- wave 2 / deferred screens.
        "gacha_conf_window",
        "gacha_conf_window_title_bg",
        "gacha_multi_conf_btn",
        "gacha_multi_conf_cost_bg",
        "gacha_multi_conf_cost_have",
        "gacha_multi_conf_cost_have_num",
        "gacha_multi_conf_cost_icon",
        "gacha_multi_conf_cost_name",
        "gacha_multi_conf_cost_need",
        "gacha_multi_conf_cost_need_num",
        "gacha_multi_conf_label_limit_count",
        "gacha_multi_conf_label_limit_day",
        "gacha_multi_conf_left_icon",
        "gacha_multi_conf_left_price",
        "gacha_multi_conf_right_icon",
        "gacha_multi_conf_right_price",
        "gacha_multi_conf_title",
        "gacha_multi_conf_window",
        "gacha_multi_conf_window_title_bg",
        "gacha_pay_conf_btn",
        "Image_2_0",
        "gacha_conf_title",
        "gacha_conf_btn",
        "gacha_conf_label",
        "gacha_conf_label_limit_day",
        "gacha_conf_label_limit_count",
        "gacha_conf_mog",
        "gacha_conf_step_bg",
        "gacha_conf_step_label",
        "gacha_conf_step_num",
        "ticket_select_ticket_bg_frame",
        "ticket_select_ticket_bg",
        "ticket_select_ticket_have",
        "ticket_select_ticket_name",
        "ticket_select_ticket_pay_btn",
        "ticket_select_ticket_btn",
        "ticket_select_ticket_btn_label",
        "ticket_select_slide_bar",
        "ticket_select_window",
        "ticket_select_title_bg",
        "ticket_select_title",
        // layout_gacha_ticket_info.csv -- the btn row is the one §2d consumes. gacha-fonts: the held
        // count is row label2 as a BitmapNumber (client 0x2140934); the TTF label row is no longer used.
        "gacha_ticket_info_label",
        "gacha_ticket_info_icon",
        "gacha_ticket_info_icon2",
        "gacha_ticket_info_name",
        "gacha_ticket_info_label3",
    };

    // The moogle row: built for its rect (the SS5 player centres on it), then hidden -- the CSV art is
    // the lost mog_rare.png (aliased above so the build stays clean).
    cfg.stateRows = {{"gacha_mog", "the staged SS5 moogle substitutes the lost mog_rare.png art"}};
    // gacha-fonts: label2 is geometry for the BitmapNumber held count; empty text kills the placeholder.
    cfg.texts = {{"gacha_ticket_info_label2", ""}};

    // §2b setSingleButtonLayout: ONE summon button 0xa on gacha_btn_center_offset (centre (319,721));
    // gacha-polish: _1 = normal (dark) face, _2 = highlighted/pressed (operator emulator comparison).
    cfg.buttons = {{"gacha_btn_center_offset", "gacha_btn_n_1.png", "gacha_btn_n_2.png"}};
    // §2b createDropRateButton 0x2142054 gate: FUNCTION_REVERT_DROPRATE_BTN absent AND displayType(+0x50)==1;
    // the fixture column rateGate50 carries it. Closed (row 0) -> no button, no label, no cfg row (§2b).
    const bool rateOpen = _row.rateGate50;
    printf("GACHA_DETAIL: droprate gate %s\n", rateOpen ? "open" : "closed");
    if (rateOpen)
        cfg.buttons.push_back(
            {"gacha_droprate_info_ticket_offset", "button_mini_slim_long1.png", "button_mini_slim_long2.png"});
    else
        cfg.hidden.push_back("gacha_droprate_info_ticket_offset");
    cfg.onActivate = [this](const std::string& row) { onActivateRow(row); };

    _ui = UiScene::create(cfg);
    // The client's detail buttons (summon 0xa, droprate 0x1a, touch boxes) take System cue 0 on press
    // (touchEnded 0x213f418 -> playOkSe(1)); the sub-header Back keeps its own cancel cue.
    if (_ui != nullptr)
        _ui->setButtonSe("se_system_common_ok_1");
    if (_ui != nullptr)
    {
        host.slot(kSlot)->addChild(_ui);
        buildMoogle();
        // The droprate label at the §2b lock rect (code-built; the CSV row is hidden above) -- gate closed:
        // no pill at all (operator emulator shows no Drop Rates button on friend summon banner 1).
        if (rateOpen)
        {
            if (ax::Sprite* lbl = ax::Sprite::createWithSpriteFrameName("minibutton_label_percentage.png"))
            {
                const auto nat = layout::drawnSize(lbl);
                if (nat.w > 0.0f && nat.h > 0.0f)
                    lbl->setScale(kDropRateLabelBox.w / nat.w, kDropRateLabelBox.h / nat.h);
                layout::placeNode(lbl, _ui->frame(), {kDropRateLabelBox.x, kDropRateLabelBox.y},
                                  {kDropRateLabelBox.w, kDropRateLabelBox.h}, {0.0f, 0.0f});
                lbl->setLocalZOrder(5);
                _ui->addChild(lbl);
            }
            else
                printf("GACHA_DETAIL: droprate label frame absent -- the button keeps its face (named gap)\n");
        }
        buildCostWidget();
    }

    if (UiScene* footer = makeGachaFooter())
    {
        // The client's footer HOME leaves gacha for home; this probe-local route's onBack is the
        // close action (detail -> top), so the shared footer's home row routes through it (host stand-in).
        footer->setOnActivate([this](const std::string& row) {
            if (row == "footer_home")
                onActivateRow("sub_header_back_btn");
        });
        host.chrome().setFooter(footer);
        host.chrome().slideInFooter();
    }

    printf("GACHA_DETAIL: built -- banner %d gacha=%d detail=%d rows=%d buttons=single\n", _row.gachaId, _row.gachaId,
           _row.detailId, rateOpen ? kConsumedRows : kConsumedRows - 2);
}

void GachaDetailScreen::buildMoogle()
{
    if (_ui == nullptr)
        return;
    const auto rect = _ui->resolveRowRect("gacha_mog", {});
    if (!rect.has_value())
    {
        printf("GACHA_DETAIL: moogle row rect absent -- SS5 moogle skipped (named gap)\n");
        return;
    }
    static bool dataAdded = false;
    auto* resman          = ss::ResourceManager::getInstance();
    if (!dataAdded)
    {
        dataAdded                 = true;
        const std::string ss5Path = res::path(kMoogleSs5Path);
        resman->addDataWithKey(kMoogleDataKey, ss5Path, ss::ResourceManager::s_null);
    }
    if (resman->getData(kMoogleDataKey) == nullptr)
    {
        printf("GACHA_DETAIL: moogle SS5 data absent -- the row keeps its geometry (named gap)\n");
        return;
    }
    auto* p = ss::Player::create(resman);
    if (p == nullptr)
        return;
    p->setData(kMoogleDataKey);
    p->play(kMooglePack, kMoogleAnime, /*loop=*/0, /*startFrame=*/0);
    p->setAnchorPoint({0.5f, 0.5f});
    const auto& r = *rect;
    p->setPosition(layout::toScenePoint({r.x + r.w * 0.5f, r.y + r.h * 0.5f}, _ui->frame()));
    p->setLocalZOrder(4);  // the client's addPlayer layer 4, z=4
    _ui->addChild(p);
    _moogle = p;
    printf("GACHA_DETAIL: moogle SS5 '%s' pack %s anime '%s' at gacha_mog centre (%.0f,%.0f)\n", kMoogleDataKey,
           kMooglePack, kMoogleAnime, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
}

void GachaDetailScreen::buildCostWidget()
{
    if (_ui == nullptr)
        return;
    const std::string slot = state::resolveSlotDir();
    int kind = 0, item = 0, amount = 0;
    if (!displayableCost(_row.cost, kind, item, amount))
        return;  // §3.1: free / 9999 / multi draw no icon, no price, no ticket-info held line.
    const long long held = walletHeld(slot, kind, item);
    // Ticket-info box (§3.1 + gacha-fonts): held count = client `createBitmapLabelEx` on row label2 --
    // font 20, row-centre x/y, ANCHOR_MIDDLE_RIGHT, layer 15, scaleX shrink when wider than the row (80).
    const auto infoRect = _ui->resolveRowRect("gacha_ticket_info_label2", {});
    if (infoRect.has_value())
    {
        const auto& ir        = *infoRect;
        const std::string fnt = BattleDamageDisplay::fontPath(20);
        if (BitmapNumber* bmp = BitmapNumber::create(fnt, std::to_string(held)))
        {
            bmp->setLocalZOrder(15);
            layout::placeNodeAnchor(bmp, _ui->frame(), {ir.x + ir.w * 0.5f, ir.y + ir.h * 0.5f}, {1.0f, 0.5f});
            if (bmp->textWidth() > ir.w)
                bmp->setScaleX(ir.w / bmp->textWidth());
            _ui->addChild(bmp);
            printf("GACHA_DETAIL: ticket info bitmap font=common_num20.fnt row=gacha_ticket_info_label2\n");
        }
    }
    _ui->setRowFrame("gacha_ticket_info_btn", ticketInfoFrame(kind));
    printf("GACHA_DETAIL: ticket info kind=%d item=%d held=%lld\n", kind, item, held);
    const auto rect = _ui->resolveRowRect("gacha_btn_center_offset", {});
    if (!rect.has_value())
    {
        printf("GACHA_DETAIL: summon button rect absent -- cost widget skipped (named gap)\n");
        return;
    }
    const auto& r = *rect;
    // Kind 51: the composite face gacha_btn_n_2.png already draws the friend icon + cost pill, so only
    // the price rides it (capture review). Other kinds: icon sprite over the baked icon, §3.1 offsets.
    if (kind != 51)
    {
        const char* icon = costIconFile(kind, item);
        if (ax::Sprite* s = makeCostIcon(icon))
        {
            const auto nat = layout::drawnSize(s);
            if (nat.w > 0.0f && nat.h > 0.0f)
                s->setScale(kCostIconOffset.w / nat.w, kCostIconOffset.h / nat.h);
            layout::placeNode(s, _ui->frame(), {r.x + kCostIconOffset.x, r.y + kCostIconOffset.y},
                              {kCostIconOffset.w, kCostIconOffset.h}, {0.0f, 0.0f});
            s->setLocalZOrder(6);
            _ui->addChild(s);
        }
        else
            printf("GACHA_DETAIL: cost icon %s absent -- widget keeps the baked face (named gap)\n", icon);
    }
    if (BitmapNumber* price = BitmapNumber::create(BattleDamageDisplay::fontPath(20), std::to_string(amount)))
    {
        layout::placeNodeAnchor(price, _ui->frame(),
                                {r.x + kCostPriceOffset.x + kCostPriceOffset.w * 0.5f,
                                 r.y + kCostPriceOffset.y + kCostPriceOffset.h * 0.5f},
                                {0.5f, 0.5f});
        price->setLocalZOrder(6);
        _ui->addChild(price);
        printf("GACHA_DETAIL: cost price bitmap font=common_num20.fnt\n");
    }
    printf("GACHA_DETAIL: cost icon=%s price=%d kind=%d item=%d held=%lld\n", costIconFile(kind, item), amount, kind,
           item, held);
}

void GachaDetailScreen::teardown(UiSlotHost& host)
{
    (void)host;
    // The moogle and every row hang off `_ui`; dropping it takes the whole composition with it.
    if (_sub != nullptr)
    {
        _sub->removeFromParent();
        _sub = nullptr;
    }
    host.slot(UiSlotHost::kSubHeaderSlot)->removeAllChildren();
    if (_ui != nullptr)
    {
        _ui->removeFromParent();
        _ui = nullptr;
    }
    _moogle = nullptr;
}

void GachaDetailScreen::setInputEnabled(bool on)
{
    if (_ui != nullptr)
        _ui->setInputEnabled(on);
    // The Confirm modal gates the sub-header too: Back -2000 must not close Detail while it shows.
    if (_sub != nullptr)
        _sub->setInputEnabled(on);
}

void GachaDetailScreen::onActivateRow(const std::string& row)
{
    if (row == "sub_header_back_btn" || row == "footer_home")
    {
        // §2b touchEnded id -2000 -> closeScene; the host prints first, then hands off.
        printf("GACHA_DETAIL: back -> close\n");
        if (onBack)
            onBack();
        return;
    }
    if (row == "gacha_btn_center_offset")
    {
        // §2b touchEnded 0xa unit-box guard (isUnitOver 0x13,0x14,1): the slot's roster is the input;
        // refusal prints the locked line and does NOT hand off (§2i). Slot via state::resolveSlotDir().
        const std::string slot = state::resolveSlotDir();
        if (!slot.empty())
        {
            std::vector<int> roster;
            if (state::readRosterMasterIds(slot, roster) &&
                roster.size() + 1 > static_cast<size_t>(state::kGachaUnitBoxLimit))
            {
                printf("GACHA_DETAIL: refused -- unit box full (limit %d)\n", state::kGachaUnitBoxLimit);
                return;
            }
        }
        printf("GACHA_DETAIL: tap 0xa -> confirm (banner %d)\n", _row.gachaId);
        if (onSingleSummon)
            onSingleSummon(_row.gachaId);
        return;
    }
    if (row == "gacha_droprate_info_ticket_offset")
    {
        // §2b id 0x1a -> sgGachaDropRateWebScene(gachaId): the rates panel is the U-19 named gap
        // (log/affordance only, no WebView), so the tap stops at the observable.
        printf("GACHA_DETAIL: rate 0x1a -> U-19 gap (gacha %d)\n", _row.gachaId);
        return;
    }
}