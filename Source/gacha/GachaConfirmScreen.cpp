// GachaConfirmScreen.cpp -- the gacha confirm screen (client GachaConfirmScene, no client scene id),
// Pilot C Stage 5 wave 2. Contract docs/gacha_pull.md: PUBLIC API locked (§2e.1); shell + rows are §2b
// (P0 lock); idiomatic host UI (UiScene + staged confirm CSV + shared chrome), NOT a literal
// setLayout 0x213299c transcription. judgeExe 0x2132000 keeps the client's operation order (box limit
// BEFORE cost) and the §3 single rule; refusals print the locked line and hand off, never onConfirm.
// Lost frames are SUBSTITUTED, never reported missing (§2e); multi / pay / step-up / exchange arms
// deferred; layout_common_aoscTransactions.csv is NOT staged (named gap, receipt). Observables:
// built / confirm / refused / back (printf, exact per §2e.1; no new logx ids).

#include "gacha/GachaConfirmScreen.h"

#include "battle/BattleDamageDisplay.h"
#include "core/BitmapNumber.h"
#include "core/ClientText.h"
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
#include "axmol/ui/Scale9Sprite.h"

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace
{
// The confirm screen's rack slot: the work band, as every other route screen uses.
constexpr int kSlot = 3;

// §2b createMoogleAnime 0x2142b1c (whole+clean): key `gacha_moogle_anime`, staged ssbp, pack
// `gacha_moogle_normal` (banner 1 is the free/standard banner), anim `anime`, loop 0 = forever.
constexpr const char* kMoogleDataKey = "gacha_moogle_anime";
constexpr const char* kMoogleSs5Path = "ui/gacha/gacha_animation.ssbp";
constexpr const char* kMooglePack    = "gacha_moogle_normal";
constexpr const char* kMoogleAnime   = "anime";

// §2b: the confirm CSV anchors at detail's `gacha_conf_offset` row (x, y-150.0); UiScene's section
// has no dy, so the client's -150 rides cfg.layoutYOffset (UiScene.h `layoutYOffset`, applied after).
constexpr float kConfirmAnchorDy = -150.0f;

// §2b setLayout 0x213299c -> drawSystemWindow -> SystemWindow::createSprite 0x1f3476c: windowR.png
// (624x50) 9-slice, client capInsets Rect(21,19,584,7), anchored top-left.
constexpr const char* kSystemWindowImage = "windowR.png";
constexpr const char* kSystemWindowDir =
    "cpk_extract/common_lang/resources/Ver101_resources_common_pretutorial/image/ui/window";
constexpr float kWindowCapLeft   = 21.0f;
constexpr float kWindowCapTop    = 19.0f;
constexpr float kWindowCapWidth  = 584.0f;
constexpr float kWindowCapHeight = 7.0f;

// §2i cost widget: setBtnLayout widget rows (L CSV: icon 103,72 / price 131,81) ride the button rect as
// OFFSETS. §3.1: kind 51 keeps the baked icon + pill; gacha-fonts: price = BitmapNumber font 20.
constexpr layout::LayoutRect kCostIconOffset{103.0f, 72.0f, 36.0f, 36.0f};
constexpr layout::LayoutRect kCostPriceOffset{131.0f, 81.0f, 62.0f, 20.0f};

// §3.1 icon mapping (icon_coin.png is an atlas frame; the rest bare PNGs under ui/gacha; fallback
// icon_summon_ticket_5_1.png). Duplicated from GachaDetailScreen.cpp -- sharing is a parent call.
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

// §3.1: displayable = one non-9999 entry; free/9999/>1 entries draw no icon/price (judgeExe refuses
// those at the tap). useCost defaults to 1 (cost grammar).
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

// The §2.3 refusal text for a shortfall (same strings the Authority prints).
std::string insufficientMsg(int kind, int itemId, long long have, int need)
{
    switch (kind)
    {
    case 51:
        return "insufficient friend points: have " + std::to_string(have) + ", need " + std::to_string(need);
    case 50:
        return "insufficient lapis: have " + std::to_string(have) + ", need " + std::to_string(need);
    case 30:
        return "insufficient gil: have " + std::to_string(have) + ", need " + std::to_string(need);
    default:
        return "insufficient item " + std::to_string(kind) + ":" + std::to_string(itemId) + ": have " +
               std::to_string(have) + ", need " + std::to_string(need);
    }
}

// Shipped key -> string tables: `ffbe/game_text.tsv` + `host/gacha/gacha_text.tsv` (GACHA_CONF_* in
// game_text.tsv, §2b); duplicates GachaDetailScreen.cpp's loader; `<blank>` sentinel rule (§7.9).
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

// The shared six-button footer (slot 106), duplicated from GachaDetailScreen.cpp (file-local there);
// extracting it into SharedChrome is a parent call (receipt).
UiScene* makeGachaFooter()
{
    // Load the EN footer overlay BEFORE ensureChromeAtlases: SpriteFrameCache is first-wins, and that
    // helper loads the apk base footer first (the same overlay order HomeScene uses).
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

// The locked cost observable string from parsed cost fields: entries by ',', ints by ':' (banner 1
// "51:0:200:1" round-trips; the 9999 form's field1 has no parsed field -- receipt).
std::string costString(const gacha::GachaCostFields& cost)
{
    std::string out;
    for (size_t i = 0; i < cost.entries.size(); ++i)
    {
        if (i != 0)
            out += ',';
        for (size_t j = 0; j < cost.entries[i].size(); ++j)
        {
            if (j != 0)
                out += ':';
            out += std::to_string(cost.entries[i][j]);
        }
    }
    return out;
}

void emitRefusal(const std::function<void(const std::string&)>& onRefused, const std::string& reason)
{
    printf("GACHA_CONFIRM: refused -- %s\n", reason.c_str());
    if (onRefused)
        onRefused(reason);
}
}  // namespace

GachaConfirmScreen::GachaConfirmScreen(gacha::GachaBannerRow row) : _row(std::move(row)) {}

bool GachaConfirmScreen::judgeExe()
{
    // §3.1: whole wallet via state::readWallet; unreadable/missing slot = held 0 (locked refusal
    // shape). §2b order: the box limit BEFORE the cost matrix. Slot via state::resolveSlotDir().
    const std::string slot = state::resolveSlotDir();
    state::Wallet wallet;
    std::string werr;
    const bool saveOk = !slot.empty() && state::readWallet(slot, wallet, werr);
    if (static_cast<size_t>(wallet.rosterMasterIds.size()) + 1 > static_cast<size_t>(state::kGachaUnitBoxLimit))
    {
        emitRefusal(onRefused, "unit box full (limit " + std::to_string(state::kGachaUnitBoxLimit) + ")");
        return false;
    }
    const auto& cost = _row.cost;
    if (cost.prefixed9999)
    {
        emitRefusal(onRefused, "9999 cost form is not supported");
        return false;
    }
    if (cost.entries.size() > 1)
    {
        emitRefusal(onRefused, "cost has " + std::to_string(cost.entries.size()) + " entries (single-entry only)");
        return false;
    }
    if (cost.entries.empty())
        return true;  // free: nothing to check
    const auto& e  = cost.entries[0];
    const int kind = e[0];
    const int item = e.size() >= 2 ? e[1] : 0;
    const int need = e.size() >= 3 ? e[2] : 1;
    // Spendable kinds (§1/§2.3); 52/21/22/27/60/10 and anything else: refuse.
    if (kind != 20 && kind != 23 && kind != 30 && kind != 50 && kind != 51)
    {
        emitRefusal(onRefused, "unsupported cost kind " + std::to_string(kind));
        return false;
    }
    const long long have = saveOk ? wallet.held(kind, item) : 0;
    if (have < need)
    {
        emitRefusal(onRefused, insufficientMsg(kind, item, have, need));
        return false;
    }
    return true;
}

void GachaConfirmScreen::build(UiSlotHost& host)
{
    // Route mode: full page. Overlay mode (gacha-polish): the client's pushScene(confirm, false) --
    // Detail stays alive underneath; add only this screen's own nodes above it.
    if (!_overlay)
    {
        host.slot(kSlot)->removeAllChildren();
        host.slot(UiSlotHost::kSubHeaderSlot)->removeAllChildren();
        host.setOrigin({0.0f, 0.0f});
        const ax::Vec2 win = {probeResW(), probeResH()};
        host.slot(1)->removeAllChildren();
        if (!drawCommonGround(host, win))
            host.slot(1)->addChild(ax::LayerColor::create(ax::Color32(18, 22, 38, 255), win.x, win.y));
        host.chrome().ensureHeader();
        host.chrome().slideInHeader();
    }

    _sub = makeLegacySubHeader("GACHA_CONFIRM_SUB", gachaUiText(_row.titleKey), 0.0f);
    if (_sub != nullptr)
        _sub->setOnActivate([this](const std::string& row) { onActivateRow(row); });

    // §2b initialize 0x2130f30: ONE disp layout (layout_gachaConfirm.csv) anchored at detail's
    // `gacha_conf_offset` row + aosc CSV (NOT staged: named gap); detail CSV only for the anchor row.
    constexpr const char* kLayoutDir = "layout/gacha";
    const std::string detailCsv      = layoutFamilyCsv(kLayoutDir, "layout_gachaDetail");
    const std::string confirmCsv     = res::file(kLayoutDir, "layout_gachaConfirm.csv");

    UiLayoutConfig cfg;
    cfg.tag           = "GACHA_CONFIRM";
    cfg.csvs          = {detailCsv, confirmCsv};
    cfg.onlyCsv       = confirmCsv;  // detail rows: parsed for the anchor, never instantiated
    cfg.sections      = {{confirmCsv, "gacha_conf_offset"}};
    cfg.layoutYOffset = kConfirmAnchorDy;  // the client's (x, y-150.0) anchor
    cfg.fontPath      = ClientText::defaultFontPath();
    cfg.designH       = probeResH();
    cfg.assetDirs     = {res::Dir("ui/gacha"), res::Dir("ui/window")};
    // §2b atlases image/ui/{common,gacha,gacha2,gacha3,shop} (the same proven set wave 1 loaded;
    // window_caption.png is in ui/common, the button frames in ui/gacha).
    cfg.atlases     = {{res::file("ui/gacha", "gacha.plist"), res::file("ui/gacha", "gacha.png")},
                       {res::file("ui/gacha", "gacha2.plist"), res::file("ui/gacha", "gacha2.png")},
                       {res::file("ui/gacha", "gacha3.plist"), res::file("ui/gacha", "gacha3.png")},
                       {res::file("ui/common", "common.plist"), res::file("ui/common", "common.png")},
                       {res::file("ui/shop", "shop.plist"), res::file("ui/shop", "shop.png")},
                       {res::file("ui/en/common", "common.plist"), res::file("ui/en/common", "common.png")}};
    cfg.interactive = true;

    // Lost frames -> same-family substitutes (§2e); gacha-polish: the rare1 alias rides the NORMAL
    // face (_1); the pressed face (_2) is the button's held frame. mog_rare -> invisible (SS5 is the art).
    cfg.frameAliases["button/gacha_button_rare1.png"] = res::file("ui/gacha", "gacha_btn_n_1.png");
    cfg.frameAliases["mog_rare.png"]                  = res::file("ui/gacha", "gacha_textbg.png");

    // §2e deferred arms: multi / pay / step-up rows + the sentinel rect.
    cfg.hidden = {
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
        "gacha_conf_step_bg",
        "gacha_conf_step_label",
        "gacha_conf_step_num",
        "Image_2_0",
    };

    // The mogo row: built for its rect (SS5 centres on it) then hidden; lost mog_rare.png aliased;
    // limit rows carry no locked banner-1 text: built hidden, named gap.
    cfg.stateRows = {
        {"gacha_conf_mog", "the staged SS5 moogle substitutes the lost mog_rare.png art"},
        {"gacha_conf_label_limit_day", "banner 1 fixture carries no day-limit data (named gap)"},
        {"gacha_conf_label_limit_count", "banner 1 fixture carries no limit-count data (named gap)"},
    };

    // Window text: title = banner name; label = held line by cost kind (§3.1: 51 friend / 50 lapis /
    // 23 ticket / 20+30 authored "Held: <n>"; non-displayable keeps the friend-point line).
    state::Wallet wallet;
    std::string werr;
    const std::string labelSlot = state::resolveSlotDir();
    const bool labelSaveOk      = !labelSlot.empty() && state::readWallet(labelSlot, wallet, werr);
    int labelKind = 0, labelItem = 0, labelAmount = 0;
    long long held = 0;
    std::string haveLine;
    if (displayableCost(_row.cost, labelKind, labelItem, labelAmount))
    {
        held            = labelSaveOk ? wallet.held(labelKind, labelItem) : 0;
        const char* key = labelKind == 51   ? "GACHA_CONF_HAVE_FRIEND_POINT"
                          : labelKind == 50 ? "GACHA_CONF_HAVE_TOTAL_LAPIS"
                          : labelKind == 23 ? "GACHA_CONF_POSSESSION_TICKET"
                                            : nullptr;
        haveLine        = key != nullptr ? gachaUiText(key) : "Held: " + std::to_string(held);
    }
    else
    {
        held     = labelSaveOk ? wallet.friendPoint : 0;
        haveLine = gachaUiText("GACHA_CONF_HAVE_FRIEND_POINT");
    }
    const std::string needle = "<param=num>";
    const size_t at          = haveLine.find(needle);
    if (at != std::string::npos)
        haveLine.replace(at, needle.size(), std::to_string(held));
    cfg.texts = {{"gacha_conf_title", gachaUiText(_row.titleKey)}, {"gacha_conf_label", haveLine}};
    // §2i capture review: the default label placement anchors at the row's x, clipping both strings off the
    // left edge; the client centers them in their row boxes (title box 100..550, label box 20..620).
    {
        UiLayoutConfig::LabelSpec centered;
        centered.ax                        = 0.5f;
        centered.ay                        = 0.5f;
        centered.align                     = 5;  // centre-middle within the row box
        cfg.labelSpecs["gacha_conf_title"] = centered;
        // The CSV's gacha_conf_label row (y176..216) lies inside the button band (y140..276); anchor the
        // have-line in the empty title->button band instead (the hidden limit_day row's box, y96..136).
        UiLayoutConfig::LabelSpec haveLineSpec = centered;
        haveLineSpec.refRow                    = "gacha_conf_label_limit_day";
        cfg.labelSpecs["gacha_conf_label"]     = haveLineSpec;
        // gacha-fonts §20 audit: the client's held line is createStringLabelList (List path ->
        // adjustFontSize -5), CSV font 28 asked; the default header rule would draw 28 verbatim.
        cfg.listPathRows = {"gacha_conf_label"};
    }

    // §2b: ONE confirm button on gacha_conf_btn (1136 screen rect (168,435,304,136), centre
    // (320,503)); id +0x470+0xb = 0x2c; gacha-polish: _1 = normal (dark), _2 = held (rare1 frame is lost).
    cfg.buttons    = {{"gacha_conf_btn", "gacha_btn_n_1.png", "gacha_btn_n_2.png"}};
    cfg.onActivate = [this](const std::string& row) { onActivateRow(row); };

    _ui = UiScene::create(cfg);
    // Confirm button takes System cue 0 on press BEFORE judgeExe (touchEnded 0x2132668 -> playOkSe(true));
    // refusals included. One UiScene serves both the overlay and the route build; Back keeps its cancel.
    if (_ui != nullptr)
        _ui->setButtonSe("se_system_common_ok_1");
    if (_ui != nullptr)
    {
        host.slot(kSlot)->addChild(_ui);
        // §2b setLayout's dim rides UNDER this screen's rows in both routes: _ui at z 50 keeps the rows
        // above the slot-3 mask (z 40); the overlay additionally keeps its replica sub-header above them.
        _ui->setLocalZOrder(50);
        if (_overlay)
        {
            // Above Detail's work band; the replica sub-header rides the same slot (forward order), so its
            // Back is the first hit at the client's sub-header position and Detail's stays inert beneath.
            if (_sub != nullptr)
            {
                host.slot(kSlot)->addChild(_sub);
                _sub->setLocalZOrder(60);
            }
        }
        else if (_sub != nullptr)
            host.slot(UiSlotHost::kSubHeaderSlot)->addChild(_sub);
        buildMoogle();
        buildCostWidget();
        // gacha-fonts §20: the held line must stay a TTF label (client default font, NOT a bitmap);
        // confirm the built node before the gate asserts the face.
        if (dynamic_cast<ax::Label*>(_ui->firstNode("gacha_conf_label")) != nullptr)
            printf("GACHA_CONFIRM: held label face=TTF\n");
        else
            printf("GACHA_CONFIRM: held label face MISMATCH -- not a TTF label\n");

        // §2b setLayout 0x213299c: GameScene::setMask(0,0,w,h) full-screen dim -- one mask per rack band
        // (ground 1 / work 3), under this screen's rows; per-instance keys so teardown removes only its own.
        static int seq         = 0;
        const std::string base = "gacha_confirm_mask_" + std::to_string(++seq);
        const ax::Vec2 win     = {probeResW(), probeResH()};
        const ax::Rect full{0.0f, 0.0f, win.x, win.y};
        const std::string groundKey = base + ":ground";
        const std::string workKey   = base + ":work";
        if (host.setMask(groundKey, 1, full, ax::Color32(0, 0, 0, 255), 1, 180) != nullptr)
            _maskKeys.push_back(groundKey);
        if (host.setMask(workKey, kSlot, full, ax::Color32(0, 0, 0, 255), 40, 180) != nullptr)
            _maskKeys.push_back(workKey);
        if (!_maskKeys.empty())
            printf("GACHA_CONFIRM: mask on\n");
        buildSystemWindow();
    }

    if (!_overlay)
    {
        if (UiScene* footer = makeGachaFooter())
        {
            // Client footer HOME leaves gacha for home; this probe-local route's onBack closes
            // (confirm -> detail), so the shared footer home row routes through it (host stand-in).
            footer->setOnActivate([this](const std::string& row) {
                if (row == "footer_home")
                    onActivateRow("sub_header_back_btn");
            });
            host.chrome().setFooter(footer);
            host.chrome().slideInFooter();
        }
    }

    printf("GACHA_CONFIRM: built -- banner %d cost %s\n", _row.gachaId, costString(_row.cost).c_str());
}

void GachaConfirmScreen::buildMoogle()
{
    if (_ui == nullptr)
        return;
    const auto rect = _ui->resolveRowRect("gacha_conf_mog", {});
    if (!rect.has_value())
    {
        printf("GACHA_CONFIRM: moogle row rect absent -- SS5 moogle skipped (named gap)\n");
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
        printf("GACHA_CONFIRM: moogle SS5 data absent -- the row keeps its geometry (named gap)\n");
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
    printf("GACHA_CONFIRM: moogle SS5 '%s' pack %s anime '%s' at gacha_conf_mog centre (%.0f,%.0f)\n", kMoogleDataKey,
           kMooglePack, kMoogleAnime, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
}

void GachaConfirmScreen::buildSystemWindow()
{
    if (_ui == nullptr)
        return;
    // §2b setLayout: the panel is sized per the `gacha_conf_window` row (640x295, expanded for its content).
    const auto rect = _ui->resolveRowRect("gacha_conf_window", {});
    if (!rect.has_value())
    {
        printf("GACHA_CONFIRM: gacha_conf_window rect absent -- system window skipped (named gap)\n");
        return;
    }
    const std::string winFile = res::file(kSystemWindowDir, kSystemWindowImage);
    if (winFile.empty() || !ax::FileUtils::getInstance()->isFileExist(winFile))
    {
        printf("GACHA_CONFIRM: %s absent -- system window skipped (named gap)\n", kSystemWindowImage);
        return;
    }
    const auto& r = *rect;
    auto* panel   = ax::ui::Scale9Sprite::create(
        winFile, ax::Rect::zero, ax::Rect(kWindowCapLeft, kWindowCapTop, kWindowCapWidth, kWindowCapHeight));
    if (panel == nullptr)
    {
        printf("GACHA_CONFIRM: %s 9-slice creation failed -- system window skipped (named gap)\n", kSystemWindowImage);
        return;
    }
    panel->setContentSize({r.w, r.h});
    panel->setLocalZOrder(-1);  // below every row/label (z 0), the moogle (z 4) and the cost widget (z 6)
    layout::placeNode(panel, _ui->frame(), {r.x, r.y}, {r.w, r.h}, {0.0f, 0.0f});
    _ui->addChild(panel);
    printf("GACHA_CONFIRM: system window %s %.0fx%.0f at gacha_conf_window\n", kSystemWindowImage, r.w, r.h);
}

void GachaConfirmScreen::buildCostWidget()
{
    if (_ui == nullptr)
        return;
    int kind = 0, item = 0, amount = 0;
    if (!displayableCost(_row.cost, kind, item, amount))
        return;  // §3.1: free / 9999 / multi draw no icon, no price
    const auto rect = _ui->resolveRowRect("gacha_conf_btn", {});
    if (!rect.has_value())
    {
        printf("GACHA_CONFIRM: confirm button rect absent -- cost widget skipped (named gap)\n");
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
            printf("GACHA_CONFIRM: cost icon %s absent -- widget keeps the baked face (named gap)\n", icon);
    }
    if (BitmapNumber* price = BitmapNumber::create(BattleDamageDisplay::fontPath(20), std::to_string(amount)))
    {
        layout::placeNodeAnchor(price, _ui->frame(),
                                {r.x + kCostPriceOffset.x + kCostPriceOffset.w * 0.5f,
                                 r.y + kCostPriceOffset.y + kCostPriceOffset.h * 0.5f},
                                {0.5f, 0.5f});
        price->setLocalZOrder(6);
        _ui->addChild(price);
        printf("GACHA_CONFIRM: cost price bitmap font=common_num20.fnt\n");
    }
    printf("GACHA_CONFIRM: cost icon=%s price=%d kind=%d item=%d\n", costIconFile(kind, item), amount, kind, item);
}

void GachaConfirmScreen::teardown(UiSlotHost& host)
{
    // §2b setLayout's dim: remove only this instance's masks (the keys are per-instance).
    for (const std::string& key : _maskKeys)
        host.removeMask(key);
    _maskKeys.clear();
    if (_overlay)
    {
        // Overlay: remove only what this screen added; the Detail beneath is untouched.
        if (_ui != nullptr)
        {
            _ui->removeFromParent();
            _ui = nullptr;
        }
        if (_sub != nullptr)
        {
            _sub->removeFromParent();
            _sub = nullptr;
        }
        _moogle = nullptr;
        return;
    }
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

void GachaConfirmScreen::setInputEnabled(bool on)
{
    if (_ui != nullptr)
        _ui->setInputEnabled(on);
    if (_sub != nullptr)
        _sub->setInputEnabled(on);
}

void GachaConfirmScreen::onActivateRow(const std::string& row)
{
    if (row == "sub_header_back_btn" || row == "footer_home")
    {
        // §2b touchEnded id -2000 -> backScene 0x2132734 (playCancelSe + popScene); the host prints
        // first, then hands off.
        printf("GACHA_CONFIRM: back -> close\n");
        if (onBack)
            onBack();
        return;
    }
    if (row == "gacha_conf_btn")
    {
        // §2b touchEnded id +0x470+0xb (banner 1: 0x2c) -> playOkSe -> judgeExe; false stays.
        if (!judgeExe())
            return;
        printf("GACHA_CONFIRM: confirm -> pull (banner %d)\n", _row.gachaId);
        if (onConfirm)
            onConfirm(_row.gachaId);
    }
}