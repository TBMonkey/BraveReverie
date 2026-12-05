#include "BattleTurnResult.h"

#include "BitmapNumber.h"
#include "Ss5Motion.h"
#include "res/ResourceProvider.h"

#include <algorithm>

using namespace ax;

namespace
{
// `BattleScene::showTurnResult` 0x1e421e0, read not fitted: the fit cap is `0x44200000` = 640.0f, the field
// `field_area` -> `Rect(0,0,640,526)`, anchor `0x2f3d9b8` = (1.0, 0.5); `kMotionScale` is the DmgRank stopgap's.
constexpr float kFitCap = 640.0f;

// DmgRank stopgap constants.
constexpr float kWordWidth    = 176.0f;
constexpr float kMotionScale  = 0.5f;
constexpr float kMotionFrames = 70.0f;
constexpr float kMotionFps    = 30.0f;

/** `CommonUtils::changeFormatNumberEx` 0x135f5e0 -- thousands separators (the font carries the comma). */
std::string formatNumber(long long v)
{
    const bool neg       = v < 0;
    unsigned long long u = neg ? (unsigned long long)(-(v + 1)) + 1ULL : (unsigned long long)v;
    std::string digits   = std::to_string(u);
    std::string out;
    int n = 0;
    for (auto it = digits.rbegin(); it != digits.rend(); ++it)
    {
        if (n > 0 && n % 3 == 0)
            out.insert(out.begin(), ',');
        out.insert(out.begin(), *it);
        ++n;
    }
    return neg ? "-" + out : out;
}
}  // namespace

BattleTurnResult* BattleTurnResult::create(const std::string& packDir, const std::string& uiAtlasPlist, Mode mode)
{
    auto* p = new (std::nothrow) BattleTurnResult();
    if (p == nullptr || !p->initWith(packDir, uiAtlasPlist, mode))
    {
        AX_SAFE_RELEASE(p);
        return nullptr;
    }
    p->autorelease();
    return p;
}

bool BattleTurnResult::initWith(const std::string& packDir, const std::string& uiAtlasPlist, Mode mode)
{
    if (!Node::init())
        return false;

    _mode = mode;

    // The two word frames live in the tutorial UI atlas; the frames are `battle_anitxt_damage.png` and
    // `battle_anitxt_chain.png` (176x52). Missing atlas = the banner still works, without the words.
    std::vector<SpriteFrame*> frames;
    if (!uiAtlasPlist.empty() && FileUtils::getInstance()->isFileExist(uiAtlasPlist))
    {
        SpriteFrameCache::getInstance()->addSpriteFramesWithFile(uiAtlasPlist);
        for (const char* name : {"battle_anitxt_damage.png", "battle_anitxt_chain.png"})
            if (SpriteFrame* f = SpriteFrameCache::getInstance()->getSpriteFrameByName(name))
                frames.push_back(f);
    }
    if (!frames.empty())
        _damageWord = Sprite::createWithSpriteFrame(frames[0]);
    if (frames.size() > 1)
        _chainWord = Sprite::createWithSpriteFrame(frames[1]);
    if (_damageWord == nullptr)
        printf(
            "BATTLETURNRESULT: `battle_anitxt_damage.png` not found in %s -- the banner runs without the "
            "word art\n",
            uiAtlasPlist.c_str());

    if (_mode == Mode::DmgRank)
    {
        const battlemokujin::Motion* motion = &battlemokujin::kdamage_and_chain_anime;
        _motion                             = Ss5MotionT<battlemokujin::Motion>::create(motion, packDir);
        if (_motion == nullptr)
        {
            printf("BATTLETURNRESULT: the DmgRank motion could not be built from %s\n", packDir.c_str());
            return false;
        }
        _motion->setScale(kMotionScale);  // the DmgRank stopgap; the client's 0.5 is a field halving
        addChild(_motion, 0);
    }
    if (_damageWord)
    {
        _damageWord->setVisible(false);
        addChild(_damageWord, 10);
    }
    if (_chainWord)
    {
        _chainWord->setVisible(false);
        addChild(_chainWord, 10);
    }

    _fontDamage = res::path("cpk_extract/apk/common/font/battle_ani_damage.fnt");
    _fontChain  = res::path("cpk_extract/apk/common/font/battle_chain.fnt");
    setVisible(false);
    if (_mode == Mode::DmgRank)
        scheduleUpdate();  // only the SS5 stopgap has a lifetime clock; the ordinary banner uses actions
    printf("BATTLETURNRESULT: ready -- %s mode, words %s\n", _mode == Mode::DmgRank ? "DmgRank" : "ordinary",
           frames.empty() ? "MISSING" : "loaded");
    fflush(stdout);
    return true;
}

void BattleTurnResult::setFieldRect(float fieldW, float fieldH, float fieldTopY)
{
    _fieldW    = fieldW;
    _fieldH    = fieldH;
    _fieldTopY = fieldTopY;
}

void BattleTurnResult::show(long long totalDamage, int chain)
{
    if (_mode == Mode::DmgRank)
        showDmgRank(totalDamage, chain);
    else
        showOrdinary(totalDamage, chain);
}

void BattleTurnResult::dismiss()
{
    stopAllActions();
    _playing = false;
    setVisible(false);
    printf("BATTLETURNRESULT: removed by the wave/alliance end (`BattleScene::removeTurnResult` 0x1e3c664)\n");
    fflush(stdout);
}

void BattleTurnResult::showOrdinary(long long totalDamage, int chain)
{
    if (_fieldW <= 0.0f || _fieldH <= 0.0f)
    {
        printf("BATTLETURNRESULT: no field rect (setFieldRect) -- the ordinary banner cannot place itself\n");
        return;
    }

    if (_damageLabel)
    {
        _damageLabel->removeFromParent();
        _damageLabel = nullptr;
    }
    if (_chainLabel)
    {
        _chainLabel->removeFromParent();
        _chainLabel = nullptr;
    }
    _damageLabel = BitmapNumber::create(_fontDamage, formatNumber(totalDamage));
    if (_damageLabel == nullptr)
    {
        printf("BATTLETURNRESULT: the total label could not be built (%s)\n", _fontDamage.c_str());
        return;
    }

    const float wordW  = _damageWord ? _damageWord->getContentSize().width : kWordWidth;
    const float wordH  = _damageWord ? _damageWord->getContentSize().height : 52.0f;
    const float totalW = _damageLabel->textWidth();
    const float totalH = _damageLabel->getContentSize().height;
    // `showTurnResult` 0x1e42308-0x1e42360: `if getLabelWidth() > 640.0f -> setScale(640.0f /
    // max(labelWidth, wordWidth))`; `0x44200000` is 640.0f. For 18,207 (268 px) this is no scale.
    float fit = 1.0f;
    if (totalW > kFitCap)
        fit = kFitCap / std::max(totalW, wordW);
    const float labelW = totalW * fit;

    const bool hasChain = chain >= 1;
    if (hasChain)
        _chainLabel = BitmapNumber::create(_fontChain, std::to_string(chain));
    const float chainW     = _chainLabel ? _chainLabel->textWidth() : 0.0f;
    const float chainH     = _chainLabel ? _chainLabel->getContentSize().height : 0.0f;
    const float chainWordW = _chainWord ? _chainWord->getContentSize().width : wordW;
    const float chainWordH = _chainWord ? _chainWord->getContentSize().height : wordH;
    // The client's chain content: chain label width + chain word width - 36; the total content width is the
    // max of the total label, the damage word and that chain row.
    const float chainContent = hasChain ? chainW + chainWordW - 36.0f : 0.0f;
    const float contentW     = std::max(std::max(labelW, wordW), chainContent);
    const float contentH     = wordH + totalH + (hasChain ? std::max(chainH, chainWordH) : 0.0f);

    // The node is the client's composite: anchor (1.0, 0.5), content from (0,0) to (contentW,contentH).
    // The damage word sits at the top; the total hangs from its top; the chain row is below the total.
    if (_damageWord)
    {
        _damageWord->setVisible(true);
        _damageWord->setAnchorPoint(Vec2(0.5f, 0.5f));
        _damageWord->setScale(1.0f);
        _damageWord->setPosition(Vec2(contentW * 0.5f, contentH - wordH * 0.5f));
    }
    _damageLabel->setAnchorPoint(Vec2(0.5f, 1.0f));
    _damageLabel->setScale(fit);
    _damageLabel->setPosition(Vec2(contentW * 0.5f, contentH - wordH));
    addChild(_damageLabel, 20);

    if (hasChain && _chainLabel)
    {
        const float chainTop = contentH - wordH - totalH;
        _chainLabel->setAnchorPoint(Vec2(0.5f, 1.0f));
        _chainLabel->setScale(1.0f);
        _chainLabel->setPosition(Vec2(contentW * 0.5f - (chainContent - chainW) * 0.5f, chainTop));
        addChild(_chainLabel, 20);
        if (_chainWord)
        {
            _chainWord->setVisible(true);
            _chainWord->setAnchorPoint(Vec2(0.5f, 1.0f));
            _chainWord->setScale(1.0f);
            _chainWord->setPosition(Vec2(contentW * 0.5f + (chainContent - chainWordW) * 0.5f + 18.0f, chainTop));
        }
    }
    else if (_chainWord)
        _chainWord->setVisible(false);

    // The field-relative placement: `y = fieldH * 0.28` is the composite's anchor, so the y-up local is
    // `fieldTopY - 0.28*fieldH`; it starts one content width past the field and slides in by `contentW + 10`.
    const float baseY = _fieldTopY - 0.28f * _fieldH;
    stopAllActions();
    setContentSize(Size(contentW, contentH));
    setAnchorPoint(Vec2(1.0f, 0.5f));
    setScale(1.0f);
    setPosition(Vec2(_fieldW + contentW, baseY));
    runAction(Sequence::create(MoveBy::create(0.2f, Vec2(-(contentW + 10.0f), 0.0f)), DelayTime::create(1.2f),
                               ScaleBy::create(0.2f, 0.6f), nullptr));
    _elapsed = 0.0f;
    _playing = true;
    setVisible(true);
    printf(
        "BATTLETURNRESULT: ordinary banner -- %lld damage, %d chain (%s); total %.0fpx fit %.2f, content "
        "%.0fx%.0f, field %.0fx%.0f top %.0f, start (%.0f,%.0f) baseY %.0f\n",
        totalDamage, chain, hasChain ? "damage+chain" : "damage-only", totalW, fit, contentW, contentH, _fieldW,
        _fieldH, _fieldTopY, _fieldW + contentW, baseY, baseY);
    fflush(stdout);
}

void BattleTurnResult::showDmgRank(long long totalDamage, int chain)
{
    // DmgRank stopgap (`initTurnResult` 0x2037940): the SS5 motion plus the numbers. The normal/wave scene
    // never reaches this mode (see the header); the host keeps it for the DmgRank event's future wiring.
    if (_damageLabel)
    {
        _damageLabel->removeFromParent();
        _damageLabel = nullptr;
    }
    if (_chainLabel)
    {
        _chainLabel->removeFromParent();
        _chainLabel = nullptr;
    }
    _damageLabel = BitmapNumber::create(_fontDamage, formatNumber(totalDamage));
    if (_damageLabel)
    {
        // The DmgRank stopgap's measured fit; the client's `showTurnResult` fit is not this path.
        const float fit = _damageLabel->textWidth() > kWordWidth ? kWordWidth / _damageLabel->textWidth() : 1.0f;
        _damageLabel->setAnchorPoint(Vec2(1.0f, 0.5f));
        _damageLabel->setScale(fit);
        _damageLabel->setPosition(Vec2(0.0f, -34.0f));
        addChild(_damageLabel, 20);
    }
    const bool hasChain = chain >= 1;
    if (hasChain)
    {
        _chainLabel = BitmapNumber::create(_fontChain, std::to_string(chain));
        if (_chainLabel)
        {
            _chainLabel->setAnchorPoint(Vec2(1.0f, 0.5f));
            _chainLabel->setScale(kMotionScale);
            _chainLabel->setPosition(Vec2(-kWordWidth * kMotionScale - 4.0f, -70.0f));
            addChild(_chainLabel, 20);
        }
    }
    if (_damageWord)
    {
        _damageWord->setVisible(true);
        _damageWord->setAnchorPoint(Vec2(1.0f, 0.5f));
        _damageWord->setPosition(Vec2(0.0f, 0.0f));
        _damageWord->setScale(kMotionScale);
    }
    if (_chainWord)
    {
        _chainWord->setVisible(hasChain);
        _chainWord->setAnchorPoint(Vec2(1.0f, 0.5f));
        _chainWord->setPosition(Vec2(0.0f, -70.0f));
        _chainWord->setScale(kMotionScale);
    }
    // The old frame placement: the field's right edge, 22% down from the field top.
    if (_fieldW > 0.0f && _fieldH > 0.0f)
        setPosition(Vec2(_fieldW - 24.0f, _fieldTopY - 0.22f * _fieldH));
    if (_motion)
        _motion->restart();
    _elapsed = 0.0f;
    _playing = true;
    setVisible(true);
    printf("BATTLETURNRESULT: DmgRank stopgap -- %lld damage, %d chain (event-only mode)\n", totalDamage, chain);
    fflush(stdout);
}

void BattleTurnResult::update(float dt)
{
    Node::update(dt);
    if (_mode != Mode::DmgRank || !_playing)
        return;
    _elapsed += dt;
    if (_elapsed >= kMotionFrames / kMotionFps)
    {
        _playing = false;
        setVisible(false);
        printf("BATTLETURNRESULT: DmgRank stopgap done (%.2f s, the motion's own length)\n", _elapsed);
        fflush(stdout);
    }
}
