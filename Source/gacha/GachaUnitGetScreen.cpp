// GachaUnitGetScreen.cpp -- the unit-get reveal (client UnitGetScene), Pilot C Stage 5 wave 4.
// Contract docs/gacha_pull.md: PUBLIC API locked (§2g.1); reveal + phase machine §2c (UnitGetScene
// lock, whole-function read of updateEvent 0x2689cc8 this run); idiomatic host UI (UiScene + staged
// SS5 + EdgeAnimePlayer), NOT a literal setLayoutInit 0x2689020 / setLayout 0x268a6b4 transcription.
// Observables: built / backdrop / unit anime / share / explain / tap lines (printf, exact per §2g.1 +
// §2i; no new logx ids).

#include "gacha/GachaUnitGetScreen.h"

#include "core/ClientText.h"
#include "core/Resolution.h"
#include "core/SharedChrome.h"
#include "core/UiPlacement.h"
#include "core/UiScene.h"
#include "core/UiSlotHost.h"
#include "gacha/GachaSound.h"
#include "res/ResourceProvider.h"
#include "ss5/SS5Player.h"
#include "unit/EdgeAnimePlayer.h"
#include "unit/UnitDisplay.h"  // the UnitDetailScreen chain: unitIndex() / unitArtDir / UnitIdentity

#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>

namespace
{
// The reveal screen's rack slot: the work band, as every other route screen uses.
constexpr int kSlot = 3;

// §2c initialize: SS5 addResource spritestudio/gacha_result_animation; §2g staging: logical ui/gacha.
constexpr const char* kSs5Key  = "gacha_result_animation";
constexpr const char* kSs5Path = "ui/gacha/gacha_result_animation/gacha_result_animation.ssbp";

// §2c backdrop: SS5 anime gacha_cosmos/anime at unit_get_bg; the star/unit anime packs are §2c-locked
// (nvType 0 on the banner-1 pool: gacha_star{rarity+1} / gacha_rare{rarity}, anime `anime`).
constexpr const char* kBackdropPack = "gacha_cosmos";
constexpr const char* kAnime        = "anime";

// The thum row's template ill is the units pack's own staged file (Ver8 root); the CSV row names it.
constexpr const char* kPlaceholderIll =
    "cpk_extract/common_lang/unit/Ver8_unit1_common_tutorial/unit_ills_100000102.png";

// The §2g consumed-row set (the build line's `rows=<n>`): bg, thum, textbg, explain area, name label,
// star anchor, share row. The NV class-up + series rows are hidden (gates below).
constexpr int kConsumedRows = 7;

// §2i: the explain fixture is generated (tools/gacha_pool.py --check) from the shipped text table;
// '<br>' is the client line break. Rows are `unitId\texplain`; a miss returns empty (named gap).
std::string unitExplainFor(int unitId)
{
    const std::string text =
        ax::FileUtils::getInstance()->getStringFromFile(res::file("host/gacha", "unit_explain_fixture.tsv"));
    size_t p = 0;
    while (p < text.size())
    {
        const size_t e   = text.find('\n', p);
        std::string line = text.substr(p, e == std::string::npos ? std::string::npos : e - p);
        p                = (e == std::string::npos) ? text.size() : e + 1;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        const size_t tab = line.find('\t');
        if (tab == std::string::npos)
            continue;
        if (line.compare(0, tab, std::to_string(unitId)) != 0)
            continue;
        std::string explain = line.substr(tab + 1);
        for (size_t at = explain.find("<br>"); at != std::string::npos; at = explain.find("<br>"))
            explain.replace(at, 4, "\n");
        return explain;
    }
    return std::string();
}
}  // namespace

GachaUnitGetScreen::GachaUnitGetScreen(GachaUnitGetParams params) : _params(std::move(params)) {}

void GachaUnitGetScreen::build(UiSlotHost& host)
{
    // §2c: chromeless -- the route clears header/footer/ticker; the sub-header layer 101 is cleared here
    // (initSubHeader 0x268976c tail-calls GameLayer::clear(shared, 101, 1)).
    host.slot(kSlot)->removeAllChildren();
    host.slot(UiSlotHost::kSubHeaderSlot)->removeAllChildren();
    host.setOrigin({0.0f, 0.0f});
    const ax::Vec2 win = {probeResW(), probeResH()};
    host.slot(1)->removeAllChildren();
    if (!drawCommonGround(host, win))
        host.slot(1)->addChild(ax::LayerColor::create(ax::Color32(18, 22, 38, 255), win.x, win.y));

    const auto it                = unitIndex().byId.find(std::to_string(_params.unitId));
    const UnitIdentity* identity = (it != unitIndex().byId.end()) ? &it->second : nullptr;

    // §2i: name + explain ride cfg.texts (placeholderLabels=0); the explain key is the fixture's row.
    std::string name;
    if (identity != nullptr && identity->found)
        name = identity->hasEn ? identity->nameEn : identity->nameJp;
    if (name.empty())
        printf("GACHA_UNITGET: unit %d not in unit_index -- name label empty (named gap)\n", _params.unitId);
    const std::string explain = unitExplainFor(_params.unitId);
    if (!explain.empty())
        printf("GACHA_UNITGET: explain key=MST_UNIT_EXPLAIN_SUMMON_%d len=%zu\n", _params.unitId, explain.size());
    else
        printf("GACHA_UNITGET: explain key=MST_UNIT_EXPLAIN_SUMMON_%d absent -- named gap\n", _params.unitId);

    UiLayoutConfig cfg;
    cfg.tag                                     = "GACHA_UNITGET";
    cfg.csvs                                    = {layoutFamilyCsv("layout/unit", "layout_unitNewGet")};
    cfg.fontPath                                = ClientText::defaultFontPath();
    cfg.designH                                 = probeResH();
    cfg.interactive                             = true;
    cfg.frameAliases["unit_ills_100000102.png"] = res::path(kPlaceholderIll);
    cfg.frameAliases["gacha_textbg.png"]        = res::file("ui/gacha", "gacha_textbg.png");
    // §2i: the share button's art -- button_large_icon1/2.png in ui/common, the label image in ui/friend.
    cfg.atlases = {{res::file("ui/common", "common.plist"), res::file("ui/common", "common.png")},
                   {res::file("ui/friend", "friend.plist"), res::file("ui/friend", "friend.png")}};
    cfg.texts   = {{"unit_name_label", name}, {"unit_get_text_area", explain}};
    // §2c: the NV class-up row is gated on isNvpClassUpEnable (banner-1 pool is nvType 0 -> off); the series
    // icon needs the GameTitle table (not staged) -> the client's empty-filename skip arm.
    cfg.hidden     = {"unit_get_nvp_class_up_enable", "unit_series_icon"};
    cfg.onActivate = [this](const std::string& row) { onActivateRow(row); };

    _ui = UiScene::create(cfg);
    if (_ui == nullptr)
        return;
    host.slot(kSlot)->addChild(_ui);

    buildBackdrop();
    buildEdges(identity);

    // §2c initialize 0x2688dcc: playSystemSe(UnitRarityUtil::getUnitGetAnimeSeId(rarity)) -- the reveal
    // cue plays once, at build; the exit tap stays silent (only the share row plays an SE).
    const int revealCue = gacha::gachaUnitGetSeId(_params.rarity);
    const std::string revealChain =
        "UnitGetScene::initialize 0x2688dcc -> playSystemSe(" + std::to_string(revealCue) + ")";
    playRecoveredSe("unitget reveal", gacha::gachaSeName(revealCue), revealChain.c_str());

    // §2c touchEnded: the whole screen is the tap surface; §2i the share button (addAtlasButton carries
    // face + held + its own tap target) with the label image centred on it, layer 7.
    _ui->addTouchTarget("unit_get_tap_area", {0.0f, 0.0f, win.x, win.y});
    if (const auto rect = _ui->resolveRowRect("social_sharing_btn_offset_single", {}); rect.has_value())
    {
        const auto& r = *rect;
        ax::Node* btn = _ui->addAtlasButton("social_sharing_btn_offset_single", r, "button_large_icon1.png",
                                            "button_large_icon2.png", "", 20.0f, ax::Rect(1.0f, 1.0f, 1.0f, 1.0f));
        if (btn == nullptr)
            _ui->addTouchTarget("social_sharing_btn_offset_single", r);  // art missing: keep the hitbox
        else
        {
            btn->setLocalZOrder(7);
            if (ax::Sprite* lbl = ax::Sprite::createWithSpriteFrameName("largebutton_label_friendshare.png"))
            {
                const auto nat = layout::drawnSize(lbl);
                if (nat.w > 0.0f && nat.h > 0.0f)
                    lbl->setScale(r.w / nat.w, r.h / nat.h);
                layout::placeNode(lbl, _ui->frame(), {r.x, r.y}, {r.w, r.h}, {0.0f, 0.0f});
                lbl->setLocalZOrder(8);
                _ui->addChild(lbl);
            }
        }
        printf(
            "GACHA_UNITGET: share button social_sharing_btn_offset_single icon1=button_large_icon1.png "
            "icon2=button_large_icon2.png label=largebutton_label_friendshare.png\n");
    }

    printf("GACHA_UNITGET: built unit=%d rare=%d new=%d rows=%d\n", _params.unitId, _params.rarity,
           _params.isNew ? 1 : 0, kConsumedRows);
}

void GachaUnitGetScreen::buildBackdrop()
{
    if (_ui == nullptr)
        return;
    static bool dataAdded = false;
    auto* resman          = ss::ResourceManager::getInstance();
    if (!dataAdded)
    {
        dataAdded                 = true;
        const std::string ss5Path = res::path(kSs5Path);
        resman->addDataWithKey(kSs5Key, ss5Path, ss::ResourceManager::s_null);
    }
    if (resman->getData(kSs5Key) == nullptr)
    {
        printf("GACHA_UNITGET: backdrop SS5 data absent -- named gap\n");
        return;
    }
    const auto rect = _ui->resolveRowRect("unit_get_bg", {});
    auto* p         = ss::Player::create(resman);
    if (p == nullptr || !rect.has_value())
        return;
    p->setData(kSs5Key);
    p->play(kBackdropPack, kAnime, /*loop=*/0, /*startFrame=*/0);
    p->setAnchorPoint({0.5f, 0.5f});
    const auto& r = *rect;
    p->setPosition(layout::toScenePoint({r.x + r.w * 0.5f, r.y + r.h * 0.5f}, _ui->frame()));
    p->setLocalZOrder(1);  // §2c: getLayerId(1)
    _ui->addChild(p);
    _backdrop = p;
    printf("GACHA_UNITGET: backdrop gacha_cosmos ssbp=gacha_result_animation\n");
}

void GachaUnitGetScreen::buildEdges(const UnitIdentity* identity)
{
    if (_ui == nullptr)
        return;
    const std::string dir = identity != nullptr ? unitArtDir(identity->assetDir) : std::string();
    if (dir.empty())
    {
        // §2c staging gap shape: a draw with no reveal art names the gap rather than drawing nothing.
        printf("GACHA_UNITGET: unit anime unit_anime_%d.png absent -- named gap (no reveal art)\n", _params.unitId);
        return;
    }
    const auto rect = _ui->resolveRowRect("unit_get_thum", {});
    if (!rect.has_value())
        return;
    // §2c setLayoutInit: three EdgeAnime at the thum row's bottom centre, MIDDLE_BOTTOM, scale 4.5, layer 4.
    const auto& r      = *rect;
    const ax::Vec2 pos = layout::toScenePoint({r.x + r.w * 0.5f, r.y + r.h}, _ui->frame());
    for (int i = 0; i < 3; ++i)
    {
        auto* e = EdgeAnimePlayer::create(_params.unitId, "idle", dir);
        if (e == nullptr)
        {
            printf("GACHA_UNITGET: edge %d failed to load -- named gap\n", i);
            continue;
        }
        e->setAnchorPoint({0.5f, 0.0f});
        e->setScale(4.5f);
        e->setPosition(pos);
        e->setLocalZOrder(4);
        _ui->addChild(e);
        _edges[i] = e;
        // The reveal choreography (§2c): slot 0 scale-in; slots 1/2 opacity 0, delayed flash + scale-in.
        if (i == 0)
            e->runAction(ax::ScaleTo::create(0.2f, 3.0f));
        else
        {
            e->setOpacity(0);
            e->runAction(ax::Sequence::create(
                ax::DelayTime::create(i == 1 ? 0.4f : 0.8f),
                ax::Spawn::create(ax::FadeTo::create(1e-7f, 80), ax::ScaleTo::create(0.2f, 3.0f), nullptr), nullptr));
        }
        // §2c setUnitCgs pairs (cgsId, afterMode, nextCgsId) on slot 0; the action->file mapping is
        // authored (GameUtils::setUnitCgs is a lazy PLT stub -- not statically resolvable this run).
        if (i == 0)
        {
            e->addAction("standby", 3, 2, 1);
            e->addAction("win", 9, 2, 10);
            e->addAction("win_before", 10, 0, 0);
        }
    }
    if (_edges[0] != nullptr)
        printf("GACHA_UNITGET: unit anime unit_anime_%d.png cgs=unit_cgg_%d.csv\n", _params.unitId, _params.unitId);
}

void GachaUnitGetScreen::setLayoutContent()
{
    if (_ui == nullptr)
        return;
    // §2c setLayout (phase 1, counter 3): the rarity star + the unit anime SS5 at the star row's centre,
    // layer 7. The client's "mode 10" has no host SS5 parameter; loop 0 as every staged player uses.
    const auto rect = _ui->resolveRowRect("unit_get_star", {});
    if (!rect.has_value())
        return;
    static bool dataAdded = false;
    auto* resman          = ss::ResourceManager::getInstance();
    if (!dataAdded)
    {
        dataAdded                 = true;
        const std::string ss5Path = res::path(kSs5Path);
        resman->addDataWithKey(kSs5Key, ss5Path, ss::ResourceManager::s_null);
    }
    if (resman->getData(kSs5Key) == nullptr)
        return;
    const auto& r              = *rect;
    const ax::Vec2 pos         = layout::toScenePoint({r.x + r.w * 0.5f, r.y + r.h * 0.5f}, _ui->frame());
    const int starNo           = (_params.rarity >= 1 && _params.rarity <= 7) ? _params.rarity + 1 : 0;
    const std::string starPack = "gacha_star" + std::to_string(starNo);
    const std::string rarePack = "gacha_rare" + std::to_string(_params.rarity);
    for (const std::string& pack : {starPack, rarePack})
    {
        auto* p = ss::Player::create(resman);
        if (p == nullptr)
            continue;
        p->setData(kSs5Key);
        p->play(pack, kAnime, /*loop=*/0, /*startFrame=*/0);
        p->setAnchorPoint({0.5f, 0.5f});
        p->setPosition(pos);
        p->setLocalZOrder(7);
        _ui->addChild(p);
        if (pack == starPack)
            _star = p;
        else
            _unitAnime = p;
    }
}

void GachaUnitGetScreen::tick()
{
    // §2c updateEvent 0x2689cc8 (whole read): the phase machine on +0x60c with counter +0x608.
    if (_phase == 1)
    {
        _counter++;
        if (_counter == 3)
        {
            setLayoutContent();
            _phase = 2;  // the client's counter keeps counting (4); phase 2 never reads it
        }
    }
    else if (_phase == 2)
    {
        // Loop elements 1..2 (skip 0): neither paused nor running actions -> hide + pause; phase 3 when
        // the last looped element is processed (a missing edge counts as done -- never stall the gate).
        for (int i = 1; i <= 2; ++i)
        {
            EdgeAnimePlayer* e = _edges[i];
            const bool active  = e != nullptr && !_edgePaused[i] && e->getNumberOfRunningActions() > 0;
            if (active)
                continue;
            if (e != nullptr && !_edgePaused[i])
            {
                e->setVisible(false);
                e->setPaused(true);
                _edgePaused[i] = true;
            }
            if (i == 2)
            {
                _counter = 0;
                _phase   = 3;
            }
        }
    }
    else if (_phase == 3)
    {
        // Counts 30 frames while activeCgsID==1 -> setActiveCgs(3), counter=0, phase 5.
        EdgeAnimePlayer* e = _edges[2];
        if (e == nullptr || e->activeCgsId() != 1)
            return;
        _counter++;
        if (_counter == 30)
        {
            e->activateAction(3);
            _counter = 1;  // the client's 8-byte store sets counter 0, then the shared +1 lands
            _phase   = 5;
        }
    }
    else if (_phase == 5)
    {
        // §2g host spec: counter 40 -> setActiveCgs(9). The client's phase-5 gate thunk is unresolved;
        // §2g omits it (an activeCgsID==1 gate would deadlock after the phase-3 switch to cgs 3).
        _counter++;
        if (_counter == 40 && _edges[2] != nullptr)
            _edges[2]->activateAction(9);
    }
}

void GachaUnitGetScreen::onActivateRow(const std::string& row)
{
    // §2c touchEnded 0x268b338: gated on phase > 2; the share button is the only row-level control.
    if (_phase <= 2)
    {
        printf("GACHA_UNITGET: tap ignored (phase < 3)\n");
        return;
    }
    if (row == "social_sharing_btn_offset_single")
    {
        // §2c touchEnded: the share row is the ONLY one that plays an SE (playOkSe(true)); the exit
        // tap area is silent. Named gap: no network/share sheet -- the observable stops here.
        playRecoveredSe("unitget share", "se_system_common_ok_1",
                        "UnitGetScene::touchEnded 0x268b338 share -> playOkSe(true)");
        printf("GACHA_UNITGET: share -> named gap (no share sheet)\n");
        return;
    }
    if (_params.isNew)
    {
        printf("GACHA_UNITGET: new -> detail viewer (named gap)\n");
        if (onNewUnit)
            onNewUnit(_params.unitId);
    }
    else
    {
        printf("GACHA_UNITGET: tap -> exit\n");
        if (onExit)
            onExit();
    }
}

void GachaUnitGetScreen::teardown(UiSlotHost& host)
{
    (void)host;
    // The SS5 players and EdgeAnimes hang off `_ui`; dropping it takes the whole composition with it.
    if (_ui != nullptr)
    {
        _ui->removeFromParent();
        _ui = nullptr;
    }
    _backdrop  = nullptr;
    _star      = nullptr;
    _unitAnime = nullptr;
    _edges.fill(nullptr);
    _phase         = 1;
    _counter       = 0;
    _edgePaused[0] = _edgePaused[1] = _edgePaused[2] = false;
}

void GachaUnitGetScreen::setInputEnabled(bool on)
{
    if (_ui != nullptr)
        _ui->setInputEnabled(on);
}