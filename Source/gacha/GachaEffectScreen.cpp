// GachaEffectScreen.cpp -- the gacha effect screen (client GachaEffectScene 703), Pilot C Stage 5 wave 3.
// Contract docs/gacha_pull.md: PUBLIC API locked (§2f.1); sequence + tap gates §2a (P1 lock); the six
// stems load as .efkefc through the host Effekseer renderer (BMB is never staged). Client order kept:
// pattern lookup -> block build (list order) -> play current -> tap/auto advance -> exhaustion decision.
// Observables: built / block / tap / finished (printf, exact per §2f.1; no new logx ids).

#include "gacha/GachaEffectScreen.h"

#include "EffekseerAxmol.h"

#include "core/ClientText.h"
#include "core/Resolution.h"
#include "core/SharedChrome.h"
#include "core/UiPlacement.h"
#include "core/UiScene.h"
#include "core/UiSlotHost.h"
#include "gacha/GachaSound.h"
#include "res/ResourceProvider.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace
{
// The effect screen's rack slot: the work band, as every other route screen uses.
constexpr int kSlot = 3;

// The whole-screen tap target (§2a onTap: the screen IS the tap surface; no layout row carries a tap).
constexpr const char* kTapRow = "effect_tap_area";

// The placeholder ill frame is the units pack's own staged file (Ver8 root); the CSV row names it.
constexpr const char* kPlaceholderIll =
    "cpk_extract/common_lang/unit/Ver8_unit1_common_tutorial/unit_ills_100000102.png";

// One effect_fixture.tsv row: patternId blocks blockId stem playType skipType seId (list order).
struct FixtureRow
{
    int patternId = 0;
    int blockId   = 0;
    std::string stem;
    int playType = 0;
    int skipType = 0;
    int seId     = 0;
};

void parseFixtureLine(const std::string& line, std::vector<FixtureRow>& out)
{
    std::vector<std::string> cols;
    size_t p = 0;
    while (p <= line.size())
    {
        const size_t tab = line.find('\t', p);
        cols.push_back(line.substr(p, tab == std::string::npos ? std::string::npos : tab - p));
        if (tab == std::string::npos)
            break;
        p = tab + 1;
    }
    if (cols.size() != 7)
    {
        printf("GACHA_EFFECT: fixture row malformed (%zu cols) -- skipped (named gap)\n", cols.size());
        return;
    }
    FixtureRow r;
    r.patternId = std::atoi(cols[0].c_str());
    r.blockId   = std::atoi(cols[2].c_str());
    r.stem      = cols[3];
    r.playType  = std::atoi(cols[4].c_str());
    r.skipType  = std::atoi(cols[5].c_str());
    r.seId      = std::atoi(cols[6].c_str());
    out.push_back(std::move(r));
}

std::vector<FixtureRow> loadFixtureRows(const std::string& path)
{
    std::vector<FixtureRow> out;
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
        parseFixtureLine(line, out);
    }
    return out;
}
}  // namespace

GachaEffectScreen::GachaEffectScreen(GachaEffectParams params) : _params(std::move(params)) {}

void GachaEffectScreen::build(UiSlotHost& host)
{
    // §2a: default GameScene ground (no setBaseLayer); chromeless -- the route cleared the
    // header/footer/ticker, matching onSceneVisible 0x21256c0's slide-out + work clear.
    host.slot(kSlot)->removeAllChildren();
    host.setOrigin({0.0f, 0.0f});
    const ax::Vec2 win = {probeResW(), probeResH()};
    host.slot(1)->removeAllChildren();
    if (!drawCommonGround(host, win))
        host.slot(1)->addChild(ax::LayerColor::create(ax::Color32(18, 22, 38, 255), win.x, win.y));

    UiLayoutConfig cfg;
    cfg.tag         = "GACHA_EFFECT";
    cfg.csvs        = {layoutFamilyCsv("layout/gacha", "layout_gachaEffect")};
    cfg.fontPath    = ClientText::defaultFontPath();
    cfg.designH     = probeResH();
    cfg.interactive = true;
    // The two rows belong to the unit-get transition (§2f): built, hidden while the effect plays.
    cfg.frameAliases["unit_ills_100000102.png"] = res::path(kPlaceholderIll);
    cfg.stateRows  = {{"unit_image", "the unit-get transition draws the unit ill (wave 4)"},
                      {"unit_comment", "the unit-get transition draws the unit comment (wave 4)"}};
    cfg.onActivate = [this](const std::string& row) { onActivateRow(row); };

    _ui = UiScene::create(cfg);
    if (_ui != nullptr)
    {
        host.slot(kSlot)->addChild(_ui);
        _ui->addTouchTarget(kTapRow, {0.0f, 0.0f, win.x, win.y});
    }
    loadBlocks();
}

void GachaEffectScreen::loadBlocks()
{
    // §2f: the pattern's rows come from the staged fixture (env override may name another path),
    // taken in list order -- the client's block list order (§2a wpoLx6h8 split).
    const std::string fixture          = res::envPath("PROBE_GACHA_EFFECT_FIXTURE", "host/gacha/effect_fixture.tsv");
    const std::vector<FixtureRow> rows = loadFixtureRows(fixture);
    for (const FixtureRow& r : rows)
    {
        if (r.patternId != _params.patternId)
            continue;
        Block b;
        b.blockId  = r.blockId;
        b.stem     = r.stem;
        b.playType = r.playType;
        b.skipType = r.skipType;
        b.seId     = r.seId;
        _blocks.push_back(std::move(b));
    }

    _fx = efk::EffectManager::create(ax::Size(probeResW(), probeResH()));
    if (_fx != nullptr)
        _fx->setIsDistortionEnabled(true);  // the distortion primitives need it (effect probe Gate 2)
    // BT-028 (BishamonDataList::Initialize 0x1edcd10): field scale = 1136/min(w,h) = 1.775 at 640x1136;
    // the converted .efkefc lacks it and EFFECT_MST.scale, so the emitter carries it (BattleEffects.cpp too).
    const float fieldScale = 1136.0f / std::min(probeResW(), probeResH());
    printf("GACHA_EFFECT: field scale %.4f (1136/min(%.0f,%.0f), BT-028)\n", fieldScale, probeResW(), probeResH());
    // §2a addAnime places each block at (w/2, h/2) -- the design centre, on the work band.
    const ax::Vec2 centre = _ui != nullptr
                                ? layout::toScenePoint({probeResW() * 0.5f, probeResH() * 0.5f}, _ui->frame())
                                : ax::Vec2(0.0f, 0.0f);
    std::vector<bool> loaded(_blocks.size(), false);
    int loadedCount = 0;
    for (size_t i = 0; i < _blocks.size(); ++i)
    {
        Block& b                  = _blocks[i];
        const std::string logical = std::string("fx/ab_work/") + b.stem + "/effekseer/" + b.stem + ".efkefc";
        const std::string path    = res::path(logical);
        auto* fu                  = ax::FileUtils::getInstance();
        if (_fx == nullptr || path.empty() || !fu->isFileExist(path))
        {
            printf("GACHA_EFFECT: block %zu stem=%s .efkefc absent -- named gap (no BMB fallback)\n", i,
                   b.stem.c_str());
            continue;
        }
        // The effect's own directory joins the search paths: the staged refs are UTF-16
        // `effect_resource/<name>` relative to it; the parent covers the corpus's sibling tree.
        const auto slash      = path.find_last_of('/');
        const std::string dir = slash == std::string::npos ? std::string() : path.substr(0, slash + 1);
        if (!dir.empty())
        {
            fu->addSearchPath(dir);
            fu->addSearchPath(dir + "../");
        }
        efk::Effect* effect = efk::Effect::create(path, 1.0f);
        if (effect == nullptr)
        {
            printf("GACHA_EFFECT: block %zu stem=%s .efkefc load failed -- named gap\n", i, b.stem.c_str());
            continue;
        }
        efk::EffectEmitter* em = efk::EffectEmitter::create(_fx);
        if (em == nullptr)
        {
            printf("GACHA_EFFECT: block %zu stem=%s emitter failed -- named gap\n", i, b.stem.c_str());
            continue;
        }
        em->setEffect(effect);
        em->setPlayOnEnter(false);
        em->setIsLooping(false);     // one-shot: the end stands in for the client's getEndFlg
        em->setRemoveOnStop(false);  // the node stays; isPlaying() flips at the end
        em->setScale(fieldScale);
        em->setPosition(centre);
        _ui->addChild(em);
        b.emitter = em;
        loaded[i] = true;
        ++loadedCount;
    }
    printf("GACHA_EFFECT: built pattern %d blocks %zu efkefc=%d\n", _params.patternId, _blocks.size(), loadedCount);
    for (size_t i = 0; i < _blocks.size(); ++i)
        if (loaded[i])
            printf("GACHA_EFFECT: block %zu stem=%s playType=%d skipType=%d runtime=efkefc\n", i,
                   _blocks[i].stem.c_str(), _blocks[i].playType, _blocks[i].skipType);

    if (_blocks.empty())
    {
        // §2a pattern miss: the client logs GACHA_EFFECT_ERROR and skips to the result tail.
        printf("GACHA_EFFECT: error pattern %d\n", _params.patternId);
        finish();
        return;
    }
    playBlock(0);
}

void GachaEffectScreen::playBlock(int idx)
{
    // §2a playAnime: resume the current entry; the previous one already ended (one-shot).
    if (idx < 0 || idx >= static_cast<int>(_blocks.size()))
        return;
    Block& b = _blocks[idx];
    if (b.emitter != nullptr)
        b.emitter->play();
    if (idx == 0)
        playSequenceSe();  // the first entry's System SE; auto transitions stay silent
}

void GachaEffectScreen::playSequenceSe()
{
    // §2a playAnime first entry: the entry's seId if it is a supported System cue, else 33. The
    // banner-1 fixture carries seId 0 on every block, so cue 33 is what the sequence actually plays.
    int cue = _blocks.empty() ? 0 : _blocks.front().seId;
    if (cue == 0 || gacha::gachaSeName(cue) == nullptr)
        cue = 33;
    const char* name = gacha::gachaSeName(cue);
    std::string chain =
        "GachaEffectScene::playAnime 0x21255dc first entry -> playSystemSe(" + std::to_string(cue) + ")";
    _seId = playRecoveredSe("effect start", name, chain.c_str());
}

void GachaEffectScreen::stopSe()
{
    stopRecoveredSe(_seId);
    _seId     = -1;
    _seFadeId = -1;  // a pending fade belongs to a cue that is no longer tracked
}

void GachaEffectScreen::fadeOutSe(float ms)
{
    // §2a onTap index 0: fadeOutSe(500) -- no new cue; the stop lands in tickSeFade. The later tap's
    // fadeInSe(0) has no host counterpart: playRecoveredSe plays the whole waveform as staged.
    _seFadeMs = ms;
    _seFadeId = _seId;
}

void GachaEffectScreen::tickSeFade(float dt)
{
    if (_seFadeMs <= 0.0f)
        return;
    _seFadeMs -= dt * 1000.0f;
    if (_seFadeMs > 0.0f)
        return;
    _seFadeMs    = 0.0f;
    const int id = _seFadeId;
    _seFadeId    = -1;
    if (id == -1 || id != _seId)
        return;  // the cue was stopped/replaced meanwhile (a later tap, or the sequence ended)
    stopRecoveredSe(id);
    _seId = -1;
    printf("GACHA_EFFECT: effect SE fade out 500 ms (cue stopped)\n");
}

bool GachaEffectScreen::setNextAnime()
{
    // §2a setNextAnime: idx+1; exhaustion clears the list and takes the decision-A tail.
    _idx++;
    if (_idx >= static_cast<int>(_blocks.size()))
    {
        finish();
        return false;
    }
    playBlock(_idx);
    return true;
}

void GachaEffectScreen::finish()
{
    // Decision A (§2a/§2f): a banner-1 single pull plays unit-get; everything else takes the result tail.
    stopSe();  // the client's single SE channel: the effect cue must not overlap UnitGet's reveal
    _finished = true;
    if (_params.isGetUnit && _params.resultCount == 1)
    {
        printf("GACHA_EFFECT: finished -> unitget\n");
        if (onUnitGet)
            onUnitGet();
    }
    else
    {
        printf("GACHA_EFFECT: finished -> result\n");
        if (onFinished)
            onFinished();
    }
}

void GachaEffectScreen::tick(float dt)
{
    if (_fx != nullptr)
        _fx->update(dt);
    tickSeFade(dt);  // the 500 ms fade-out stop runs to completion even after finish()
    if (_finished || _blocks.empty())
        return;
    const Block& b = _blocks[_idx];
    // §2a updateEvent: playType 1 auto-advances at the end; playType 2 waits for the tap.
    if (b.playType != 1)
        return;
    if (b.emitter != nullptr && b.emitter->isPlaying())
        return;
    setNextAnime();
}

void GachaEffectScreen::beginPass(const ax::SceneRenderState& state, float globalZOrder)
{
    if (_fx != nullptr)
        _fx->begin(state, globalZOrder);
}

void GachaEffectScreen::endPass(const ax::SceneRenderState& state, float globalZOrder)
{
    if (_fx != nullptr)
        _fx->end(state, globalZOrder);
}

void GachaEffectScreen::teardown(UiSlotHost& host)
{
    (void)host;
    stopSe();  // the tracked effect SE does not outlive the screen
    // The emitters hang off `_ui`; dropping it takes them (and their manager refs) with it.
    if (_ui != nullptr)
    {
        _ui->removeFromParent();
        _ui = nullptr;
    }
    if (_fx != nullptr)
    {
        _fx->release();
        _fx = nullptr;
    }
    _blocks.clear();
    _idx      = 0;
    _finished = false;
}

void GachaEffectScreen::setInputEnabled(bool on)
{
    if (_ui != nullptr)
        _ui->setInputEnabled(on);
}

void GachaEffectScreen::onActivateRow(const std::string& row)
{
    // §2a onTap: error or post-exhaustion taps are inert; the screen IS the tap surface.
    if (_finished || row != kTapRow)
        return;
    const Block& b = _blocks[_idx];
    if (b.skipType != 1)
    {
        // The C4 family (skipType 0) is not tap-skippable, and a non-skippable tap plays no SE.
        printf("GACHA_EFFECT: tap ignored (skipType %d)\n", b.skipType);
        return;
    }
    // §2a onTap SE: index 0 fades the current SE out over 500 ms (no new cue); index > 0 stops it and
    // plays the entry's cue (64 when the entry carries none), then setNextAnime advances.
    if (_idx == 0)
        fadeOutSe(500.0f);
    else
    {
        stopSe();
        const int cue     = (b.seId != 0 && gacha::gachaSeName(b.seId) != nullptr) ? b.seId : 64;
        std::string chain = "GachaEffectScene::onTap 0x2125c54 index>0 -> playSystemSe(" + std::to_string(cue) + ")";
        _seId             = playRecoveredSe("effect tap", gacha::gachaSeName(cue), chain.c_str());
    }
    if (setNextAnime())
        printf("GACHA_EFFECT: tap -> next block %d\n", _idx);
}
