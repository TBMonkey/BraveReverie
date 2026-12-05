// BattleHpBar.cpp -- the enemy's HP bar (see BattleHpBar.h for the client rules and their addresses).
// The four sprites are the client's own frames, and the fill's scaleX is its own `setBarPercent`.

#include "BattleHpBar.h"
#include "core/Log.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "BattleDamageDisplay.h"  // fontPath(enum) -- the client's FONT_RESOURCE_PATH mapping

namespace
{
// `updateEnemyStatus` 0x1afc63c..0x1afc66c: `floor`, except above 99.0f (0x42c60000) where it is `ceil`
// (`frintm`/`frintp`/`fcsel`), then `IntToString(v) + "%"`; the host passes the bar's fraction (`getPercentEff`/100).
std::string percentText(float fraction)
{
    const float pct = fraction * 100.0f;
    return std::to_string(static_cast<int>(pct > 99.0f ? std::ceil(pct) : std::floor(pct))) + "%";
}
}  // namespace

BattleHpBar* BattleHpBar::create(const ax::Rect& gaugeRow)
{
    BattleHpBar* bar = new (std::nothrow) BattleHpBar();
    if (bar != nullptr && bar->initWithRow(gaugeRow))
    {
        bar->autorelease();
        return bar;
    }
    delete bar;
    return nullptr;
}

bool BattleHpBar::initWithRow(const ax::Rect& gaugeRow)
{
    if (!ax::Node::init())
        return false;

    _back   = ax::Sprite::createWithSpriteFrameName("battle_enemy_hp_bar3.png");
    _mid    = ax::Sprite::createWithSpriteFrameName("battle_enemy_hp_bar2.png");
    _fill   = ax::Sprite::createWithSpriteFrameName("battle_enemy_hp_bar1.png");
    _damage = ax::Sprite::createWithSpriteFrameName("battle_enemy_hp_damage.png");
    if (_back == nullptr || _mid == nullptr || _fill == nullptr || _damage == nullptr)
    {
        printf("BATTLEHPBAR: the battle atlas lacks the enemy bar frames (bar1/2/3 + damage) -- no bar\n");
        return false;
    }

    // The point is the row's authored top-left + (15, 8) in y-down terms; `layoutRect` gives y-up, so the top is
    // `origin.y + h` and the point 8 px below. Anchor (0,1) -- the client's (`setBarPercent` const 0x2f31d90).
    const ax::Vec2 at(gaugeRow.origin.x + 15.0f, gaugeRow.origin.y + gaugeRow.size.height - 8.0f);
    // The DAMAGE sprite is the BOTTOM layer -- the client creates it FIRST (`createEnemyHpBar` 0x1b02490..f0), so the
    // just-lost strip shows THROUGH where the colour layers shrank past it; adding it on top painted the whole bar red.
    for (ax::Sprite* s : {_damage, _back, _mid, _fill})
    {
        s->setAnchorPoint(ax::Vec2(0.0f, 1.0f));
        s->setPosition(at);
        addChild(s);
    }
    _damage->setVisible(false);
    // The PERCENT overlay is the MANAGER's label (`initializeChild` stores it at `this+0x700`), font enum 20 =
    // `font/common_num20`, anchor `ANCHOR_MIDDLE`, centre at `monster_hp_gage`'s `x + w/2, y + 16` (y-down).
    _percentCentre =
        ax::Vec2(gaugeRow.origin.x + gaugeRow.size.width * 0.5f, gaugeRow.origin.y + gaugeRow.size.height - 16.0f);
    _percentLabel = BitmapNumber::create(BattleDamageDisplay::fontPath(20), "100%");
    if (_percentLabel != nullptr)
    {
        _percentLabel->setAnchorPoint(ax::Vec2(0.5f, 0.5f));  // `Vec2::ANCHOR_MIDDLE` 0x39821f0
        _percentLabel->setPosition(_percentCentre);
        addChild(_percentLabel);  // added last: over the four bar sprites
    }
    else
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("BATTLEHPBAR: `%s` did not load -- the bar draws without its percent overlay",
                             BattleDamageDisplay::fontPath(20).c_str()),
                   {{"logical", BattleDamageDisplay::fontPath(20)}, {"kind", "font"}});
    }
    scheduleUpdate();  // the colour ramps follow the fill's CURRENT width (UnitHpBar::update)
    setPercent(1.0f, false);
    printf(
        "BATTLEHPBAR: gauge row (%.0f,%.0f %.0fx%.0f) -> bar at (%.0f,%.0f); frames bar1/2/3 + damage "
        "(createEnemyHpBar 0x1b02284; anchor (0,1) = ProgressBar::setBarPercent's own)\n",
        gaugeRow.origin.x, gaugeRow.origin.y, gaugeRow.size.width, gaugeRow.size.height, at.x, at.y);
    return true;
}

void BattleHpBar::setPercent(float percent, bool animate)
{
    percent = std::clamp(percent, 0.0f, 1.0f);
    if (_fill == nullptr || _damage == nullptr)
        return;

    if (animate && percent < _percent)
    {
        // `updateBarAnime` 0x1b83f10: colour layers animate over `|delta| / 5`, while the DAMAGE layer
        // holds the pre-hit width 0.2 s then shrinks over 0.3 s, so the lost strip shows through.
        const float drain = std::fabs(_percent - percent) / 5.0f;
        for (ax::Sprite* s : {_back, _mid, _fill})
        {
            s->stopAllActions();
            if (drain > 0.0f)
                s->runAction(ax::ScaleTo::create(drain, percent, 1.0f));
            else
                s->setScaleX(percent);
        }
        _damage->stopAllActions();
        _damage->setVisible(true);
        _damage->setScaleX(_percent);
        _damage->runAction(ax::Sequence::create(ax::DelayTime::create(0.2f), ax::ScaleTo::create(0.3f, percent, 1.0f),
                                                ax::CallFunc::create([this]() {
            if (_damage != nullptr)
                _damage->setVisible(false);
        }),
                                                nullptr));
    }
    else
    {
        for (ax::Sprite* s : {_back, _mid, _fill})
        {
            s->stopAllActions();
            s->setScaleX(percent);
        }
        _damage->stopAllActions();
        _damage->setVisible(false);
    }
    _percent = percent;
    if (_percentLabel != nullptr)
    {
        // `BitmapLabelEx::updateString` re-lays the glyphs in place; the host has no setter, so the node is
        // rebuilt. The `.fnt` parse and texture are cached -- once per damage event, not per frame.
        _percentLabel->removeFromParent();
        _percentLabel = BitmapNumber::create(BattleDamageDisplay::fontPath(20), percentText(percent));
        if (_percentLabel != nullptr)
        {
            _percentLabel->setAnchorPoint(ax::Vec2(0.5f, 0.5f));
            _percentLabel->setPosition(_percentCentre);
            addChild(_percentLabel);
        }
    }
}

void BattleHpBar::update(float /*delta*/)
{
    if (_fill == nullptr)
        return;
    // The COLOUR RAMPS are the client's (`UnitHpBar::update` 0x1b840b8..0x1b84160): green `pct >= 50 ? (pct-50)*5 : 0`,
    // yellow `pct > 50 ? 255 : (pct < 25 ? 0 : (pct-25)*10)`, red untouched -- read per frame from the live width.
    const int pct100  = static_cast<int>(_fill->getScaleX() * 100.0f + 0.5f);
    const int greenA  = pct100 >= 50 ? std::min((pct100 - 50) * 5, 255) : 0;
    const int yellowA = pct100 > 50 ? 255 : (pct100 < 25 ? 0 : std::min((pct100 - 25) * 10, 255));
    _fill->setOpacity(static_cast<unsigned char>(greenA));
    _mid->setOpacity(static_cast<unsigned char>(yellowA));
}
