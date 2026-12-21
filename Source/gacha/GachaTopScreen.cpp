// GachaTopScreen.cpp -- the gacha banner list screen (client GachaTopScene, scene 700), Pilot B WP-G2.
// Contract docs/gacha_banner.md: PUBLIC API locked (§8); idiomatic host build (UiScene + the
// staged Ver273 family + tab CSV + UiScrollList + code-built items), NOT a literal setListLayout (0x2120184)
// transcription -- shell is hand-authored (DEPARTURES §2.0); §5/§7 lock the five consumed rows, the three
// tab widgets, the per-item content set, the predicates, the tap arms, the per-tab scroll keying.
// Provenance: layout/art = shipped (staged); lost `common_banner` art = AUTHORED stand-in (§5/§7.8);
// item-internal placement = AUTHORED; rates NOT built (U-19 pending, §9) -- the tap path names the gap.

#include "gacha/GachaTopScreen.h"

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

#include <algorithm>
#include <cstdio>
#include <map>
#include <string>
#include <utility>

namespace
{
// The list screen's rack slot: the work band, as every other route screen (UnitTop) uses.
constexpr int kSlot = 3;

// §5's light-overlay table by mst+0x2c (meaning U-L2 authored; the four files are staged).
const char* const kOverlayArt[4] = {
    "gacha_top_banner_light.png",
    "gacha_top_banner_step_light.png",
    "gacha_top_banner_light2.png",
    "gacha_top_banner_step_light2.png",
};

// The AUTHORED stand-in for the lost `common_banner` default (`banner/gacha_top_banner_rare.png`, §5/§7.8):
// the rotation banner art, same free-daily family as the fixture, staged in the banner pack.
const char* const kBannerStandIn = "bnr_20200430_rotation_free_daily_10ren.png";

// The item pitch fallback when no item was built to measure (the staged reference art's height).
constexpr float kFallbackRowHeight = 170.0f;

// Item-internal label sizes: the client's list-path asks (description/date/cost).
constexpr int kSmallPx = 18;

// GameScene::setBaseLayer(4) for GachaTopScene: the cosmos ground, natural size centred on slot 1.
ax::Node* makeCosmosGround(const ax::Vec2& win)
{
    ax::Sprite* bg = ax::Sprite::create(res::file("ui/gacha", "gacha_cosmos_bg.png"));
    if (bg == nullptr || bg->getContentSize().width <= 0.0f || bg->getContentSize().height <= 0.0f)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   "GACHA_TOP: gacha_cosmos_bg.png UNRESOLVED",
                   {{"logical", "gacha_cosmos_bg.png"}, {"kind", "sprite_file"}});
        return nullptr;
    }
    bg->setAnchorPoint({0.5f, 0.5f});
    bg->setPosition({win.x * 0.5f, win.y * 0.5f});
    printf("GACHA_TOP: ground gacha_cosmos_bg.png %.0fx%.0f centred in %.0fx%.0f\n", bg->getContentSize().width,
           bg->getContentSize().height, win.x, win.y);
    return bg;
}

const char* costIconFile(int kind, int itemId)
{
    if (kind == 51)
        return "icon_friendpoint.png";
    if (kind == 50)
        return "icon_lapis.png";
    if (itemId == 912)
        return "icon_summon_ticket_5_1.png";
    return nullptr;
}

// §7.11: the client's unavailable mask (`GameSprite::setMask` 0x1f15f64 = `setColor(100,100,100)`,
// 0x1f21004) -- the cost row's NOT_HAVE state tint.
constexpr int kMaskGrey = 100;

// Shipped key -> string tables: base `ffbe/game_text.tsv` merged with the shipped `host/gacha/gacha_text.tsv`
// (F_TEXT_GACHA v[0]) so MST_GACHA_* keys resolve; screen duplicates HostData.cpp's loader (content can't include app).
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
    // `<blank>` is the shipped tables' empty-string sentinel; §7.9: render banner 1's blank short empty.
    return it->second == "<blank>" ? std::string() : it->second;
}

// The shared six-button footer (slot 106) as GachaTopScene shows it (onSceneVisible sets header + footer).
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

GachaTopScreen::GachaTopScreen(gacha::GachaBannerList banners) : _banners(std::move(banners)) {}

void GachaTopScreen::build(UiSlotHost& host)
{
    // Top-level route on the outer rack: ground slot 1, work content slot 3, sub-header 101, chrome 104/106
    // (GachaTopScene::onSceneVisible 0x211fb0c sets header + footer and slides both in).
    host.slot(kSlot)->removeAllChildren();
    host.slot(UiSlotHost::kSubHeaderSlot)->removeAllChildren();
    host.setOrigin({0.0f, 0.0f});
    const ax::Vec2 win = {probeResW(), probeResH()};
    host.slot(1)->removeAllChildren();
    if (ax::Node* bg = makeCosmosGround(win))
        host.slot(1)->addChild(bg, -10);
    else if (!drawCommonGround(host, win))
        host.slot(1)->addChild(ax::LayerColor::create(ax::Color32(18, 22, 38, 255), win.x, win.y));
    host.chrome().ensureHeader();
    host.chrome().slideInHeader();
    _sub = makeLegacySubHeader("GACHA_SUB", gachaUiText("GACHA"), 0.0f);
    if (_sub != nullptr)
    {
        host.slot(UiSlotHost::kSubHeaderSlot)->addChild(_sub);
        _sub->setOnActivate([this](const std::string& row) {
            if (row == "sub_header_back_btn" && onBack)
                onBack();
        });
    }

    const std::string topCsv = layoutFamilyCsv("layout/gacha", "layout_gachaTop");
    const std::string tabCsv = res::file("layout/gacha", "layout_gachaTab.csv");

    UiLayoutConfig cfg;
    cfg.tag  = "GACHA_TOP";
    cfg.csvs = {topCsv, tabCsv};
    // The tab CSV is authored against its own block origin; the top layout places that block with the
    // `gacha_tab_offset` row (0,212,640,86) -- the section anchor is the client's own offset idiom.
    cfg.sections    = {{tabCsv, "gacha_tab_offset"}};
    cfg.fontPath    = ClientText::defaultFontPath();
    cfg.designH     = probeResH();
    cfg.assetDirs   = {res::Dir("ui/gacha"), res::Dir("ui/window")};
    cfg.atlases     = {{res::file("ui/gacha", "gacha.plist"), res::file("ui/gacha", "gacha.png")},
                       {res::file("ui/gacha", "gacha2.plist"), res::file("ui/gacha", "gacha2.png")},
                       {res::file("ui/common", "common.plist"), res::file("ui/common", "common.png")}};
    cfg.interactive = true;
    // §2i.4: the banner items are scroll content, not layout rows -- a banner-row DOWN claims via the scroll
    // rule above and no row takes it, so the probe reports the claim under this label (`gacha_banner_row`).
    cfg.pointerRuleLabel = "gacha_banner_row";
    // §5: the lost `common_banner` default art is an authored alias/stand-in (no corpus file exists);
    // the alias keeps the row's build clean -- the row itself is geometry-only (stateRows below).
    cfg.frameAliases["banner/gacha_top_banner_rare.png"] = res::file("ui/gacha", kBannerStandIn);
    // setTabLayout 0x21240d0 uses common_tab_bg.png for the tab backing; the CSV's gacha_tab_bg is the same art.
    cfg.frameAliases["gacha_tab_bg.png"] = "common_tab_bg.png";
    // Tabs use the natural 220x64 frame size (setTabLayout's createWithSpriteFrameName), not the 198x57 row box.
    for (const char* r : {"gacha_tab_pay", "gacha_tab_free", "gacha_tab_limited"})
    {
        UiLayoutConfig::SpriteSpec spec;
        spec.refRow        = "";
        spec.naturalSize   = true;
        cfg.spriteSpecs[r] = spec;
    }
    // §5 (geometry census) + §7.12: the list consumes exactly five rows; `gacha_banner` 640x392 and the
    // rest of the superset (detail-screen rows, arrows, mogs, lines) are NOT drawn on the list.
    cfg.hidden = {
        "gacha_text_comingsoon", "gacha_top_contents_btn", "gacha_tab_offset",
        "gacha_arrow_l",         "gacha_arrow_r",          "gacha_banner",
        "gacha_btn_left_offset", "gacha_btn_right_offset", "gacha_btn_center_offset",
        "gacha_mog_center",      "gacha_mog_right",        "gacha_text",
        "gacha_web_btn",         "gacha_window_area",      "scrl_area",
        "gacha_text_bg",
    };
    // The five consumed rows: built for their rects (registerNode records the rect whatever the node),
    // then hidden -- the client reads them as geometry/item templates, never draws them.
    cfg.stateRows = {
        {"common_banner", "scroll item template (rect only)"},
        {"common_scrl_bar", "scroll bar geometry"},
        {"common_area", "scroll content area"},
        {"common_scrl_clip", "scroll clip geometry"},
        {"common_banner_text_area", "per-item description template"},
    };
    // §6 tabs: ButtonSpec enters the touch walk (`_1` pressed/highlight, `_2` normal; applyTabFrames owns it).
    cfg.buttons    = {{"gacha_tab_pay", "gacha_tab_pay_2.png", "gacha_tab_pay_1.png"},
                      {"gacha_tab_free", "gacha_tab_free_2.png", "gacha_tab_free_1.png"},
                      {"gacha_tab_limited", "gacha_tab_limited_2.png", "gacha_tab_limited_1.png"}};
    cfg.onActivate = [this](const std::string& row) {
        if (row == "gacha_tab_pay")
            setTab(gacha::GachaTab::Default);
        else if (row == "gacha_tab_free")
            setTab(gacha::GachaTab::Free);
        else if (row == "gacha_tab_limited")
            setTab(gacha::GachaTab::Limited);
    };
    // The scroll rule: a DOWN inside the clip is claimed by the list (the client's ScrlLayer owns the gesture);
    // the row walk keeps the tab widgets (outside the clip). A claimed tap splits tap vs drag (`isScrl`, >10 px).
    cfg.onPointer = [this](PointerPhase phase, float sx, float sy) {
        const auto p = layout::fromScenePoint({sx, sy}, _ui->frame());
        if (phase == PointerPhase::Down)
        {
            if (!_scroll.inClip(p))
                return false;
            _scroll.startDrag(p);  // false when the content fits (no scroll) -- the tap path below still runs
            _scroll.dragTo(p);
            const int row = _scroll.rowAt(p);
            setPressOverlay(row, row >= 0);
            return true;
        }
        if (phase == PointerPhase::Move)
        {
            if (_scroll.isDragging())
            {
                setPressOverlay(-1, false);
                _scroll.dragTo(p);
            }
            return false;
        }
        setPressOverlay(-1, false);
        if (_scroll.isDragging())
        {
            if (_scroll.endDrag(p))
                onBannerTap(_scroll.rowAt(p));
        }
        else if (_scroll.inClip(p))
            onBannerTap(_scroll.rowAt(p));  // no scroll possible: a tap is still a tap (§6 banner tap)
        return false;
    };

    _ui = UiScene::create(cfg);
    // The client's banner-list buttons (tabs) take System cue 0 on press (touchEnded 0x2123870 family);
    // the banner rows are scroll content, not UiScene buttons -- their tap SE is played in onBannerTap.
    _ui->setButtonSe("se_system_common_ok_1");
    if (auto* n = _ui != nullptr ? _ui->firstNode("gacha_tab_pay") : nullptr)
        n->setPositionX(n->getPositionX() - 4.0f);
    if (auto* n = _ui != nullptr ? _ui->firstNode("gacha_tab_free") : nullptr)
        n->setPositionX(n->getPositionX() - 6.0f);
    ax::Node* layer = host.slot(kSlot);
    layer->addChild(_ui);

    // The §5 geometry rows. Absence is the SupportSelect shape: two records, one per row, the count is
    // the point -- unreachable with the staged family, guarded anyway.
    const auto clipRect   = _ui->resolveRowRect("common_scrl_clip", {});
    const auto barRect    = _ui->resolveRowRect("common_scrl_bar", {});
    const auto bannerRect = _ui->resolveRowRect("common_banner", {});
    if (!clipRect.has_value() || !barRect.has_value())
    {
        if (logx::once("common_scrl_clip"))
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       "GACHA_TOP: the scroll clip row is absent -- the list keeps its first page only",
                       {{"logical", "common_scrl_clip"}, {"kind", "csv_row"}});
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   "GACHA_TOP: the scroll bar row is absent -- the list draws no bar",
                   {{"logical", "common_scrl_bar"}, {"kind", "csv_row"}});
    }
    const layout::LayoutRect clip   = clipRect.value_or(layout::LayoutRect{0.0f, 298.0f, 640.0f, 577.0f});
    const layout::LayoutRect bar    = barRect.value_or(layout::LayoutRect{629.0f, 298.0f, 10.0f, 507.0f});
    const layout::LayoutRect banner = bannerRect.value_or(layout::LayoutRect{0.0f, 298.0f, 640.0f, 160.0f});

    // The item pitch = the first item's banner-art natural height (the decompile stacks items by the art
    // height, `iStack_3bc += artH`); measured in buildItems, then fixed for the screen's life.
    buildItems();
    _rowH                = !_rowHeights.empty() ? _rowHeights.front() : kFallbackRowHeight;
    const float topInset = banner.y - clip.y;  // the first row's offset inside the clip (§5 topInset)

    UiScrollList::Spec spec;
    spec.clip      = clip;
    spec.bar       = bar;
    spec.frame     = _ui->frame();
    spec.rowHeight = _rowH;
    spec.topInset  = topInset;
    spec.barArtDir = res::Dir("ui/window");
    spec.shadows   = true;
    _scroll.init(_ui, spec);
    placeItems();

    applyTabFrames();
    if (UiScene* footer = makeGachaFooter())
    {
        footer->setOnActivate([this](const std::string& row) {
            if (row == "footer_home" && onBack)
                onBack();
        });
        host.chrome().setFooter(footer);
        host.chrome().slideInFooter();
    }
    printf("GACHA: GachaTopScreen built -- %zu fixture row(s), tab %d, item pitch %.0f\n", _banners.rows.size(),
           static_cast<int>(_tab), _rowH);
}

void GachaTopScreen::teardown(UiSlotHost& host)
{
    (void)host;
    // The scroll and the items hang off `_ui`; dropping it takes the whole composition with it.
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
    _items.clear();
    _emptyLabel = nullptr;
    _scrollByTab.clear();
}

void GachaTopScreen::setInputEnabled(bool on)
{
    if (_ui != nullptr)
        _ui->setInputEnabled(on);
}

void GachaTopScreen::setTab(gacha::GachaTab tab)
{
    if (tab == _tab)
        return;
    // §7.11 scroll restore: the client's +0x638 branch keys the offset by (scene, selectedTab); the host
    // replicates the keying with one offset per tab, saved on the way out and restored after the rebuild.
    _scrollByTab[static_cast<int>(_tab)] = _scroll.scrollPx();
    _tab                                 = tab;
    buildItems();
    placeItems();
    applyTabFrames();
    const auto it    = _scrollByTab.find(static_cast<int>(tab));
    const float want = (it != _scrollByTab.end()) ? it->second : 0.0f;
    _scroll.scrollBy(want - _scroll.scrollPx());
    printf("GACHA: tab -> %d (%zu item(s)); scroll restore %.0f\n", static_cast<int>(tab), _visible.size(), want);
}

void GachaTopScreen::setSelectedBannerId(int gachaId)
{
    _selectedBannerId = gachaId;
}

void GachaTopScreen::applyTabFrames()
{
    if (_ui == nullptr)
        return;
    // §5/§7.13: exactly three widgets; the client swaps the selected art at runtime on ONE frame (setTabLayout
    // 0x21240d0), so the selection state owns the frame here: selected = _2, rest = _1 (CSV art is leftover).
    struct TabWidget
    {
        const char* row;
        gacha::GachaTab tab;
        const char* normal;
        const char* selected;
    };
    // `_1` is the bright/highlighted atlas frame and `_2` the dark/inactive one; the CSV's leftover art is
    // not the state.
    const TabWidget widgets[] = {
        {"gacha_tab_pay", gacha::GachaTab::Default, "gacha_tab_pay_2.png", "gacha_tab_pay_1.png"},
        {"gacha_tab_free", gacha::GachaTab::Free, "gacha_tab_free_2.png", "gacha_tab_free_1.png"},
        {"gacha_tab_limited", gacha::GachaTab::Limited, "gacha_tab_limited_2.png", "gacha_tab_limited_1.png"},
    };
    for (const TabWidget& w : widgets)
        _ui->setButtonFrame(w.row, (_tab == w.tab) ? w.selected : w.normal);
}

void GachaTopScreen::buildItems()
{
    if (_ui == nullptr)
        return;
    for (ax::Node* item : _items)
        item->removeFromParent();
    _items.clear();
    _pressOverlays.clear();
    _rowHeights.clear();
    _pressIndex         = -1;
    bool costFontLogged = false;
    if (_emptyLabel != nullptr)
    {
        _emptyLabel->removeFromParent();
        _emptyLabel = nullptr;
    }

    // §6 tab predicates (DF-S01): free before exchange resolves the type-6 overlap by entry order (§7.3);
    // dispOrder ascending within the tab (the client's list order).
    _visible.clear();
    for (const gacha::GachaBannerRow& row : _banners.rows)
    {
        const gacha::GachaMstMirror mst{row.type};
        bool on = false;
        switch (_tab)
        {
        case gacha::GachaTab::Default:
            on = mst.isPayType();
            break;
        case gacha::GachaTab::Free:
            on = mst.isFreeType();
            break;
        case gacha::GachaTab::Limited:
            on = mst.isLimitedType();
            break;
        case gacha::GachaTab::Exchange:
            on = mst.isExchangeType();
            break;
        }
        if (on)
            _visible.push_back(&row);
    }
    std::stable_sort(
        _visible.begin(), _visible.end(),
        [](const gacha::GachaBannerRow* a, const gacha::GachaBannerRow* b) { return a->dispOrder < b->dispOrder; });

    const auto textRect              = _ui->resolveRowRect("common_banner_text_area", {});
    const layout::LayoutRect textRow = textRect.value_or(layout::LayoutRect{18.0f, 0.0f, 628.0f, 40.0f});
    const float stripH               = textRow.h > 0.0f ? textRow.h : 40.0f;
    float measured                   = 0.0f;
    for (std::size_t i = 0; i < _visible.size(); ++i)
    {
        const gacha::GachaBannerRow& row = *_visible[i];
        ax::Node* item                   = ax::Node::create();

        // The banner art (§5, GachaBannerDownloader's `getBannerPath`): the fixture's listArt, a staged file.
        // An unresolvable art takes the authored stand-in + `content.missing` (§7.8) -- never a raw MISSING.
        ax::Sprite* art = ax::Sprite::create(res::file("ui/gacha", row.listArt));
        if (art == nullptr)
        {
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("GACHA_TOP: banner %d list art '%s' did not load -- authored stand-in drawn",
                                 row.gachaId, row.listArt.c_str()),
                       {{"logical", row.listArt}, {"kind", "banner_art"}, {"gachaId", std::to_string(row.gachaId)}});
            art = ax::Sprite::create(res::file("ui/gacha", kBannerStandIn));
        }
        // Item-local frame: banner art on top, the textarea strip overlapping its lower edge (artH - 15).
        const float artH  = art != nullptr ? art->getContentSize().height : kFallbackRowHeight;
        const float taY   = std::max(0.0f, artH - 15.0f);
        const float itemH = taY + stripH;
        const layout::LayoutFrame fi{itemH};
        if (art != nullptr)
        {
            const auto drawn = layout::drawnSize(art);
            layout::placeNode(art, fi, {0.0f, 0.0f}, drawn, {0.0f, 0.0f});
            item->addChild(art);
        }
        if (measured <= 0.0f)
            measured = itemH;

        // The light overlay by mst+0x2c (§5 table; meaning U-L2 authored) is SpriteButton's change sprite:
        // built hidden and shown only by changeTouchSprite while pressed (not a permanent banner frame).
        ax::Node* pressOverlay = nullptr;
        if (row.overlayVariant >= 0 && row.overlayVariant <= 3)
        {
            if (ax::Sprite* ov = ax::Sprite::create(res::file("ui/gacha", kOverlayArt[row.overlayVariant])))
            {
                const auto drawn = layout::drawnSize(ov);
                layout::placeNode(ov, fi, {0.0f, 0.0f}, drawn, {0.0f, 0.0f});
                ov->setVisible(false);
                item->addChild(ov);
                pressOverlay = ov;
            }
            else
                logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                           logx::fmt("GACHA_TOP: overlay art '%s' did not load", kOverlayArt[row.overlayVariant]),
                           {{"logical", kOverlayArt[row.overlayVariant]}, {"kind", "overlay_art"}});
        }

        // The description (§5): `getExplainShort` on the textarea row. §7.9 locked: banner 1's shipped
        // short is BLANK -- render it empty, never substitute the long.
        if (ax::Sprite* ta = ax::Sprite::create(res::file("ui/gacha", "gacha_top_textarea.png")))
        {
            const auto drawn = layout::drawnSize(ta);
            layout::placeNode(ta, fi, {textRow.x, taY}, drawn, {0.0f, 0.0f});
            item->addChild(ta);
        }
        else
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       "GACHA_TOP: the description textarea art did not load",
                       {{"logical", "gacha_top_textarea.png"}, {"kind", "textarea_art"}});
        const float stripMid   = taY + stripH * 0.5f;
        const bool hasCost     = !row.cost.entries.empty() && row.cost.entries[0].size() >= 3;
        const float infoX      = hasCost ? textRow.x + 198.0f : textRow.x;
        const float infoW      = textRow.w - (infoX - textRow.x);
        const std::string desc = gachaUiText(row.explainShortKey);

        // Cost/ticket widget (§5/§7.6): lapisticket frame + icon + count; icon changes by cost kind
        // (friend point 51, lapis 50, ticket item 912); `_l` for one entry, `_s` per entry for multi-cost.
        if (hasCost)
        {
            const bool multi = row.cost.entries.size() > 1;
            for (std::size_t e = 0; e < row.cost.entries.size(); ++e)
            {
                const std::vector<int>& ent = row.cost.entries[e];
                if (ent.size() < 3)
                    continue;
                const int required    = ent[2];
                const float fx        = textRow.x + (multi ? 118.0f * static_cast<float>(e) : 0.0f);
                const char* frameName = multi ? "gacha_lapisticket_frame_s.png" : "gacha_lapisticket_frame_l.png";
                if (ax::Sprite* fr = ax::Sprite::createWithSpriteFrameName(frameName))
                {
                    const auto drawn = layout::drawnSize(fr);
                    layout::placeNode(fr, fi, {fx, taY}, drawn, {0.0f, 0.0f});
                    item->addChild(fr);
                }
                if (const char* icon = costIconFile(ent[0], ent[1]))
                    if (ax::Sprite* ic = ax::Sprite::create(res::file("ui/gacha", icon)))
                    {
                        const float sz = multi ? 32.0f : 46.0f;
                        const float iw = ic->getContentSize().width > 0.0f ? ic->getContentSize().width : 1.0f;
                        ic->setScale(sz / iw);
                        layout::placeNode(ic, fi, {fx + 3.0f, taY + (multi ? 5.0f : -2.0f)}, {sz, sz}, {0.0f, 0.0f});
                        item->addChild(ic);
                    }
                const int owned = [&] {
                    const auto it = _ownedCost.find(row.gachaId);
                    return it != _ownedCost.end() ? it->second : required;
                }();
                // gacha-fonts: the client's cost count is createBitmapLabelEx font 47
                // (`common_num18_outline`), ANCHOR_MIDDLE, cap 999999; HAVE tint white/grey.
                if (BitmapNumber* bmp = BitmapNumber::create(BattleDamageDisplay::fontPath(47),
                                                             std::to_string(std::min(required, 999999))))
                {
                    const unsigned char tint = owned >= required ? 255 : static_cast<unsigned char>(kMaskGrey);
                    bmp->setTint(tint, tint, tint);
                    layout::placeNodeAnchor(bmp, fi, {fx + (multi ? 82.0f : 120.0f), stripMid}, {0.5f, 0.5f});
                    item->addChild(bmp);
                    if (!costFontLogged)
                    {
                        costFontLogged = true;
                        printf("GACHA_TOP: cost bitmap font=common_num18_outline.fnt\n");
                    }
                }
            }
        }

        if (!desc.empty())
            item->addChild(uicommon::TextRow::create(desc, fi, {infoX, stripMid - 8.0f}, 4, kSmallPx));

        // Raw date join (§5/§7.10; DF-U6 inferred -- AUTHORED " ~ " format, formatter gap §9), centered in the
        // remaining strip area; the list does not draw MST_GACHA_NAME (banner art carries it).
        item->addChild(uicommon::TextRow::create(row.windowStart + " ~ " + row.windowEnd, fi,
                                                 {infoX + infoW * 0.5f, desc.empty() ? stripMid : stripMid + 8.0f}, 5,
                                                 kSmallPx));

        _items.push_back(item);
        _pressOverlays.push_back(pressOverlay);
        _rowHeights.push_back(itemH);
    }
    if (measured > 0.0f)
        _rowH = measured;

    // §7.1/§7.2 empty-tab states: the centered GACHA_NOT_HOLDING label; the limited tab adds the coming-soon
    // text (its sprite is unstaged -- text only, a named gap; unreachable with the fixture).
    if (_visible.empty())
    {
        const bool limited = (_tab == gacha::GachaTab::Limited);
        const std::string text =
            limited ? gachaUiText("GACHA_SCREEN_TIME_COMING_SOON") : gachaUiText("GACHA_NOT_HOLDING");
        if (limited)
            printf(
                "GACHA: limited-empty tab: coming-soon text only; gacha_text_comingsoon sprite unstaged "
                "(named gap)\n");
        const auto clip            = _ui->resolveRowRect("common_scrl_clip", {});
        const layout::LayoutRect c = clip.value_or(layout::LayoutRect{0.0f, 298.0f, 640.0f, 577.0f});
        _emptyLabel = uicommon::TextRow::create(text, _ui->frame(), {c.x + c.w * 0.5f, c.y + c.h * 0.5f}, 4, kSmallPx);
        _ui->addChild(_emptyLabel);
    }
}

void GachaTopScreen::setPressOverlay(int index, bool on)
{
    if (_pressIndex >= 0 && _pressIndex < static_cast<int>(_pressOverlays.size()) &&
        _pressOverlays[_pressIndex] != nullptr)
        _pressOverlays[_pressIndex]->setVisible(false);
    _pressIndex = -1;
    if (!on || index < 0 || index >= static_cast<int>(_pressOverlays.size()) || _pressOverlays[index] == nullptr)
        return;
    _pressOverlays[index]->setVisible(true);
    _pressIndex = index;
}

void GachaTopScreen::placeItems()
{
    if (_ui == nullptr)
        return;
    const auto bannerRect           = _ui->resolveRowRect("common_banner", {});
    const auto clipRect             = _ui->resolveRowRect("common_scrl_clip", {});
    const layout::LayoutRect banner = bannerRect.value_or(layout::LayoutRect{0.0f, 298.0f, 640.0f, 160.0f});
    const layout::LayoutRect clip   = clipRect.value_or(layout::LayoutRect{0.0f, 298.0f, 640.0f, 577.0f});
    const float topInset            = banner.y - clip.y;
    _scroll.setRowHeights(_rowHeights);
    float rowY = topInset;
    for (std::size_t i = 0; i < _items.size(); ++i)
    {
        const float h = i < _rowHeights.size() ? _rowHeights[i] : _rowH;
        _scroll.placeContentNode(_items[i], {banner.x, rowY}, {probeResW(), h}, {0.0f, 0.0f});
        rowY += h;
    }
    printf("GACHA: placed %zu item(s) on tab %d, content %.0f, max scroll %.0f\n", _items.size(),
           static_cast<int>(_tab), _scroll.contentSize().h, _scroll.maxScroll());
}

void GachaTopScreen::onBannerTap(int itemIndex)
{
    if (itemIndex < 0 || itemIndex >= static_cast<int>(_visible.size()))
        return;
    // A valid banner tap plays the ok cue BEFORE the route branches -- even for out-of-slice banner
    // types, a tap is still a tap (GachaTopScene::touchEnded 0x2123870 -> playOkSe(1)).
    playRecoveredSe("gacha banner", "se_system_common_ok_1", "GachaTopScene::touchEnded 0x2123870 -> playOkSe(1)");
    const gacha::GachaBannerRow& row = *_visible[itemIndex];
    const gacha::GachaMstMirror mst{row.type};
    if (mst.isExchangeType())
    {
        // §6: the exchange pre-arm diverts to GachaExchangeItemListScene -- out of slice.
        printf("GACHA: banner %d tap -> exchange pre-arm; GachaExchangeItemListScene out of slice (§6)\n", row.gachaId);
        return;
    }
    // §2h wave 5: banner 1's friend-point arm (non-exchange, type 0, not pay) routes to Detail.
    if (row.type == 0 && !mst.isPayType())
    {
        printf("GACHA: banner %d tap -> detail\n", row.gachaId);
        if (onOpenDetail)
            onOpenDetail(row.gachaId);
        return;
    }
    // §6/§9: `isPayGacha` unported -- the pay-true arm stays a named gap; rates panel waits on U-19.
    printf(
        "GACHA: banner %d tap -> detail arm (isPayGacha unported; banner 1 friend-point false arm §9); "
        "GachaDetailScene out of slice; rates panel = U-19 promotion pending (named gap §9)\n",
        row.gachaId);
}