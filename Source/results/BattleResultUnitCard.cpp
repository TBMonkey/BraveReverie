// BattleResultUnitCard -- the card's mode chain and its handlers, transcribed from `MissionResultUnitInfo`;
// the refuted readings live in the design notes the header names, so a wrong one is not re-tried.
// Our own input differences (per-level stats, the missing learn-chip bg, no affinity object) are in the header.
#include "results/BattleResultUnitCard.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <string>

#include "ClientData.h"
#include "ClientText.h"
#include "core/Log.h"
#include "HostData.h"
#include "UnitAbilities.h"
#include "UnitBondsLearnPlate.h"
#include "UnitDisplay.h"
#include "UiScene.h"
#include "res/ResourceProvider.h"

namespace result
{
namespace
{
constexpr float kSpane        = 163.0f;
const char* const kStatRow[6] = {"hp", "mp", "atk", "def", "int", "mnd"};

std::string cardRow(const char* suffix)
{
    return std::string("mission_result_unit_exp_") + suffix;
}

const std::string& questPack()
{
    static const std::string dir =
        res::dir("cpk_extract/en/resources/Ver162_resources_tutorial/spritestudio/quest_result_animation");
    return dir;
}

}  // namespace

const char* UnitCard::stateName() const
{
    static const char* const names[] = {"0 exp-pump",   "1 level-beat", "2 learn-reveal", "3 limit-pump",
                                        "4 blue-magic", "5 bond-pump",  "6 trust-reward", "7 wait-reward",
                                        "8 settle",     "9 done"};
    return _state >= 0 && _state < 10 ? names[_state] : "?";
}

UnitCard::UnitCard(UiScene* card, const UnitView& view, const UnitGain* gain, int slot, ax::Node* effectLayer)
    : _card(card), _effectLayer(effectLayer), _view(view), _gain(gain), _slot(slot)
{
    _have = card != nullptr && view.found;
    if (!_have)
        return;
    _lv         = gain != nullptr ? gain->levelBefore : view.inst.lv;
    _exp        = gain != nullptr ? std::max(0, gain->exp) : 0;
    _expInLevel = static_cast<int>(view.inst.exp);
    _expNeed    = needUnitExpByUnitId(view.id, _lv + 1);
    if (_expNeed < 1)
        _expNeed = 0;
    _lbLv      = gain != nullptr ? gain->limitBefore : view.inst.lbLv;
    _lbExp     = 0;  // `getLimitBurstExp()` has no column in the save yet; the gauge starts empty
    _limit     = gain != nullptr ? std::max(0, gain->limitExp) : 0;
    _limitNeed = needLimitBurstExpByUnitId(view.id, _lbLv + 1);
    if (_limitNeed < 1)
        _limitNeed = 0;
    _affinity     = gain != nullptr ? std::max(0, gain->trust) : 0;
    _affinityNeed = 0;  // `UnitDetailObj::init` sets it from `UnitAffinityInfo+0x14`; no such row is served
    for (int k = 0; k < 6; ++k)
    {
        _atSetup[k] = std::max(0, unitTotalStatAt(view, k, _lv));
        _after[k]   = _atSetup[k];
        _shown[k]   = _atSetup[k];
    }
}

UnitCard::~UnitCard()
{
    closeLearnReveal();
    retire(_lvup);
    retire(_lblvup);
    retire(_bondsup);
    retire(_itemget);
}

void UnitCard::build()
{
    if (!_have)
    {
        for (const char* row : {"stand",
                                "role_bg",
                                "role",
                                "job_label",
                                "job_name",
                                "unit_name",
                                "bonds_icon",
                                "bonds_rate",
                                "unit_lv_label",
                                "unit_lv_num",
                                "unit_lv_max",
                                "unit_exp_gauge",
                                "unit_exp_bg",
                                "unit_exp_bar",
                                "hp_label",
                                "hp_num",
                                "hp_upicon",
                                "mp_label",
                                "mp_num",
                                "mp_upicon",
                                "atk_label",
                                "atk_num",
                                "atk_upicon",
                                "def_label",
                                "def_num",
                                "def_upicon",
                                "int_label",
                                "int_num",
                                "int_upicon",
                                "mnd_label",
                                "mnd_num",
                                "mnd_upicon",
                                "limit_gauge",
                                "limit_bg",
                                "limit_bar",
                                "limit_name",
                                "limit_info",
                                "limit_exp",
                                "limit_lv_label",
                                "limit_lv_num",
                                "unit_lvup_info",
                                "lvup_exp",
                                "unit_exp_bonus_icon",
                                "unit_exp_bonus_label",
                                "bonds_reward",
                                "trust_bonus_icon",
                                "trust_bonus_label"})
            _card->setRowVisible(cardRow(row), false);
        return;
    }

    const auto standRow = _card->resolveRowRect(cardRow("stand"), {0.0f, 0.0f});
    if (standRow.has_value())
    {
        _card->setRowVisible(cardRow("stand"), false);
        // The card's origin is the stand row's layout top-left; the flip lives in UnitDisplay's placement.
        if (auto* stand = UnitDisplay::createStandThumb(_view, *standRow, _card->frame(), 1.0f, /*showLv=*/false))
            _card->addChild(stand, 1);
    }
    const layout::LayoutRect standBox = standRow.value_or(layout::LayoutRect{});
    _lvupAt                           = {standBox.x + 74.0f, standBox.y + 142.0f};

    if (const auto limitRow = _card->resolveRowRect(cardRow("limit_gauge"), {0.0f, 0.0f}))
        _limitAt = {limitRow->x + limitRow->w * 0.5f + 13.0f, limitRow->y};
    if (const auto bondRow = _card->resolveRowRect(cardRow("bonds_rate"), {0.0f, 0.0f}))
        _bondAt = {bondRow->x + bondRow->w * 0.5f, bondRow->y + bondRow->h};

    _card->setRowText(cardRow("unit_name"), _view.master.hasEn ? _view.master.nameEn : std::to_string(_view.id));
    _card->setRowText(cardRow("unit_lv_num"), std::to_string(_lv));
    for (int k = 0; k < 6; ++k)
    {
        _card->setRowText(cardRow((std::string(kStatRow[k]) + "_num").c_str()), std::to_string(_atSetup[k]));
        _card->setRowVisible(cardRow((std::string(kStatRow[k]) + "_upicon").c_str()), false);
    }
    _card->setRowVisible(cardRow("unit_lv_max"), false);

    const auto roleIcons = clientdata::splitNonEmpty(_view.master.roleIcons, ',');
    if (!roleIcons.empty())
    {
        _card->setRowVisible(cardRow("job_label"), false);
        _card->setRowVisible(cardRow("job_name"), false);
        if (const auto roleRow = _card->resolveRowRect(cardRow("role"), {0.0f, 0.0f}))
        {
            float x = roleRow->x;
            for (const std::string& icon : roleIcons)
            {
                auto* sp = ax::Sprite::createWithSpriteFrameName(icon);
                if (sp == nullptr)
                    sp = ax::Sprite::create(icon);
                if (sp == nullptr)
                {
                    logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                               logx::fmt("RESULT: unit-EXP role icon '%s' unresolved", icon.c_str()),
                               {{"logical", icon}, {"kind", "sprite_frame"}});
                    continue;
                }
                layout::placeNodeAnchor(sp, _card->frame(), {x, roleRow->y + roleRow->h * 0.5f}, {0.0f, 0.5f});
                _card->addChild(sp, 3);
                x += sp->getContentSize().width + 4.0f;
            }
        }
    }
    else
    {
        _card->setRowVisible(cardRow("role_bg"), false);
        _card->setRowVisible(cardRow("role"), false);
        if (_view.master.jobEn.empty())
        {
            _card->setRowVisible(cardRow("job_label"), false);
            _card->setRowVisible(cardRow("job_name"), false);
        }
        else
            _card->setRowText(cardRow("job_name"), _view.master.jobEn);
    }

    if (!_view.master.limitBurstName.empty())
        _card->setRowText(cardRow("limit_name"), _view.master.limitBurstName);
    else
        _card->setRowVisible(cardRow("limit_name"), false);
    _card->setRowText(cardRow("limit_lv_num"), std::to_string(_lbLv));
    _card->setRowVisible(cardRow("limit_info"), false);
    _card->setRowVisible(cardRow("limit_exp"), _limitNeed > 0);

    _card->setRowVisible(cardRow("unit_exp_bonus_icon"), false);
    _card->setRowVisible(cardRow("unit_exp_bonus_label"), false);
    _card->setRowVisible(cardRow("unit_lvup_info"), true);
    _card->setRowVisible(cardRow("bonds_icon"), _view.inst.trust > 0);
    _card->setRowVisible(cardRow("bonds_rate"), false);  // the rate needs the affinity pair
    _card->setRowVisible(cardRow("bonds_reward"), false);
    _card->setRowVisible(cardRow("trust_bonus_icon"), false);
    _card->setRowVisible(cardRow("trust_bonus_label"), false);

    applyExpGauge(_expInLevel, _expNeed, cardRow("unit_exp_bar").c_str(), cardRow("lvup_exp").c_str());
    applyExpGauge(_lbExp, _limitNeed, cardRow("limit_bar").c_str(), cardRow("limit_exp").c_str());
    std::printf("RESULT: card %d '%s' Lv%d->%d exp %d limit %d (%d) trust %d; need exp %d, lb %d, affinity max %d\n",
                _slot, _view.master.nameEn.c_str(), _lv, _gain != nullptr ? _gain->levelAfter : _lv, _exp, _limit,
                _limitNeed, _affinity, _expNeed, _limitNeed, _affinityNeed);
}

void UnitCard::updateEvent()
{
    if (!_have || _card == nullptr)
        return;
    const float dt = ax::Director::getInstance()->getDeltaTime();
    tickEffects();
    if (_teardown)
    {
        _teardownClock += dt;
        if (_teardownClock >= 1.5f)
        {
            closeLearnReveal();
            _teardown      = false;
            _teardownClock = 0.0f;
            _paused        = false;
        }
        return;
    }
    if (_state == 9)
        return;

    for (int guard = 0; guard < 12; ++guard)
    {
        if (_entered != _state)
        {
            std::printf("RESULT: card %d mode -> %s (pending %d)\n", _slot, stateName(), _pending);
            _entered = _state;
        }
        const int before = _state;
        switch (_state)
        {
        case 0:
            state0ExpPump();
            break;
        case 1:
            state1LevelBeat();
            break;
        case 2:
            state2LearnReveal();
            break;
        case 3:
            state3LimitPump();
            break;
        case 4:
            state4BlueMagicReveal();
            break;
        case 5:
            state5BondPump();
            break;
        case 6:
            state6TrustReward();
            break;
        case 7:
            state7WaitReward();
            break;
        case 8:
            state8Settle();
            break;
        default:
            break;
        }
        advance();
        if (_state == before || _teardown)
            break;
    }
}

void UnitCard::advance()
{
    if (_phase == 2)
    {
        _previous = _state;
        _state    = _pending;
        _phase    = 0;
    }
}

// 0x238f300 case 0: the per-frame hand-over and `addExp`; a crossing advances to the level beat, an exhausted
// pool to the limit pump. A max-level unit hands its whole remainder over in one frame (+0x284 = +0x280).
void UnitCard::state0ExpPump()
{
    if (_phase == 0)
        _phase = 1;
    if (_paused)
        return;
    if (_exp < 1)
    {
        _pending = 3;
        _phase   = 2;
        return;
    }
    if (_view.master.maxLv > 0 && _lv >= _view.master.maxLv)
    {
        _expFrame = _exp;
        _exp      = 0;
        _card->setRowFill(cardRow("unit_exp_bar"), 1.0f);
        return;
    }
    const int step = std::max(1, static_cast<int>(static_cast<float>(_expNeed) * 0.01f));
    _expFrame      = std::min(step, _exp);
    if (addExp(_expFrame) != 0)
    {
        _pending = 1;
        _phase   = 2;
    }
    applyExpGauge(_expInLevel, _expNeed, cardRow("unit_exp_bar").c_str(), cardRow("lvup_exp").c_str());
}

// 0x238f300 case 1: `onLevelupUnit` on entry, then the clip-END gate (+0x296) before the acquire-list diff.
// The client's diff compares the card's own lists; the same net is every shipped ability whose level is `_lv`.
void UnitCard::state1LevelBeat()
{
    if (_phase == 0)
    {
        _phase = 1;
        onLevelupUnit();
        return;
    }
    if (_paused)
        return;
    _learnQueue.clear();
    // The client asks its MUTATED card copy (now at `_lv`), so a row whose level is `_lv` is in the list.
    UnitView atLevel = _view;
    atLevel.inst.lv  = _lv;
    for (const LearnedAbility& learned : unitLearnedAbilities(atLevel))
        if (learned.level == _lv)
            _learnQueue.push_back(learned);
    _pending = _learnQueue.empty() ? 0 : 2;
    _phase   = 2;
}

// 0x238f300 case 2: the chip slides in by 60 px/frame until the screen width, then the name label and the
// newmagic/newability clip appear and the 1.5 s teardown (+0x1ad) holds the card's machine.
void UnitCard::state2LearnReveal()
{
    if (_phase == 0)
    {
        _phase = 1;
        if (_learnQueue.empty())
        {
            _pending = 0;
            _phase   = 2;
            return;
        }
        openLearnReveal(_learnQueue.front());
        _learnQueue.erase(_learnQueue.begin());
    }
    if (!_learnLanded)
    {
        _learnSlide += 60.0f;
        if (_learnSlide < 640.0f)
        {
            if (_learnChip != nullptr)
                layout::placeNodeAnchor(_learnChip, _card->frame(), {std::max(0.0f, 640.0f - _learnSlide), _learnY},
                                        {0.0f, 1.0f});
            return;
        }
        _learnSlide  = 640.0f;
        _learnLanded = true;
        if (_learnChip != nullptr)
            layout::placeNodeAnchor(_learnChip, _card->frame(), {0.0f, _learnY}, {0.0f, 1.0f});
        _learnClip =
            spawn(_learnIsMagic ? &qresult::kquest_unit_newmagic_anime : &qresult::kquest_unit_newability_anime,
                  _learnTarget, _learnIsMagic ? "new-magic" : "new-ability");
        if (_learnClip != nullptr)
            _paused = true;
        _teardown      = true;
        _teardownClock = 0.0f;
        _pending       = _learnQueue.empty() ? (_bondMaxed ? 6 : 0) : 2;
        _phase         = 2;
    }
}

// 0x238f300 case 3: the limit pump. `addLimitExp` sets +0x295 on a crossing and the client calls
// `onLevelupLimit` inline (not a state of its own); an exhausted pool goes to 5, or 4 with blue magic.
void UnitCard::state3LimitPump()
{
    if (_phase == 0)
        _phase = 1;
    if (_limit < 1 || _limitNeed < 1)
    {
        _pending = 5;
        _phase   = 2;
        return;
    }
    const int step = std::max(1, static_cast<int>(static_cast<float>(_limitNeed) * 0.01f));
    _limitFrame    = std::min(step, _limit);
    if (addLimitExp(_limitFrame) != 0)
        onLevelupLimit();
    applyExpGauge(_lbExp, _limitNeed, cardRow("limit_bar").c_str(), cardRow("limit_exp").c_str());
}

// 0x238f300 case 4: the blue-magic list's reveal (`+0x268`, filled from the mission's challenges). The host
// does not build that list, so the state is named and passes through.
void UnitCard::state4BlueMagicReveal()
{
    _pending = 0;
    _phase   = 2;
}

// 0x238f300 case 5: the bond pump. `+0xe0` is `max - current` from `UnitAffinityInfo`; without the object
// the client takes its own `+0x30 == 0` branch: the gain is zeroed and the next frame goes to 8.
void UnitCard::state5BondPump()
{
    if (_phase == 0)
    {
        _phase = 1;
        if (_affinity > 0 && _affinityNeed > 0)
        {
            retire(_bondsup);
            _bondsup = spawn(&qresult::kquest_unit_bondsup_anime, _bondAt, "bond-up");
        }
    }
    if (_affinity < 1)
    {
        _pending = _bondMaxed ? 6 : 8;
        _phase   = 2;
        return;
    }
    if (_affinityNeed < 1)
    {
        if (_affinity > 0)
            std::printf(
                "RESULT: card %d trust gain %d has no `UnitAffinityInfo` (max/current) -- the client's "
                "no-affinity branch zeroes it\n",
                _slot, _affinity);
        _affinity = 0;
        return;
    }
    const int step = std::max(1, std::min(_affinity, static_cast<int>(static_cast<float>(_affinityNeed) * 0.01f)));
    _affinityFrame = std::min(step, _affinity);
    addAffinityPoint(_affinityFrame);
}

// 0x238f300 case 6: the trust-master reward. It needs `UnitAffinityInfo`'s item (`+0x8`/`+0xc`), which the
// save does not carry; the clip still marks the beat and `playEndCallback` takes 6 -> 7.
void UnitCard::state6TrustReward()
{
    if (_phase == 0)
    {
        _phase = 1;
        std::printf(
            "RESULT: card %d trust-master reward -- the plate's item comes from `UnitAffinityInfo`, not served\n",
            _slot);
        _itemget = spawn(&qresult::kquest_unit_itemget_anime, _bondAt, "trust-reward");
        _pending = _itemget != nullptr ? 7 : 8;
        _phase   = 2;
    }
}

void UnitCard::state7WaitReward()
{
    // 0x23913a8 sets pending 8 when the reward's player ends; this state only waits.
}

void UnitCard::state8Settle()
{
    if (std::equal(std::begin(_shown), std::end(_shown), std::begin(_after)))
    {
        _pending = 9;
        _phase   = 2;
    }
}

void UnitCard::tickEffects()
{
    if (_lvup != nullptr && _lvup->wrappedOnce())
        _paused = false;  // the clip HOLDS its last frame; `setLevelUpEffect` removes it at the next crossing
    if (_lblvup != nullptr && _lblvup->wrappedOnce())
        _paused = false;
    if (_bondsup != nullptr && _bondsup->wrappedOnce())
        playEndCallback(_bondsup);
    if (_learnClip != nullptr && _learnClip->wrappedOnce())
        playEndCallback(_learnClip);
    if (_itemget != nullptr && _itemget->wrappedOnce())
        playEndCallback(_itemget);
}

// 0x239058c. Subtracts the pool, carries the remainder inside the level, and on a crossing writes the level
// text, greens and bumps it (never reset), then loads the next level's need.
int UnitCard::addExp(int amount)
{
    if (amount <= 0)
        return 0;
    _exp -= amount;
    if (_exp == 0 && _expSecond != 0)
    {
        _exp       = _expSecond;
        _expSecond = 0;
    }
    const int now = _expInLevel + amount;
    if (_expNeed < 1 || now < _expNeed)
    {
        _expInLevel = now;
        return 0;
    }
    const int levels = now / _expNeed;
    ++_lv;
    _expInLevel = now - levels * _expNeed;
    setLevelText(_lv);
    _expNeed = needUnitExpByUnitId(_view.id, _lv + 1);
    if (_expNeed < 1)
    {
        _expNeed = 0;
        _exp     = 0;
    }
    return 1;
}

void UnitCard::applyExpGauge(int cur, int need, const char* barRow, const char* labelRow)
{
    const int next = need > 0 ? std::max(0, need - cur) : 0;
    _card->setRowText(labelRow, std::to_string(next));
    const float fill = need > 0 ? std::min(1.0f, static_cast<float>(cur) / static_cast<float>(need)) : 1.0f;
    _card->setRowFill(barRow, fill);
}

// 0x2390cbc: the six stats at the crossed level, each arrow gated on `after > atCardSetup` (0x23910d0).
void UnitCard::onLevelupUnit()
{
    for (int k = 0; k < 6; ++k)
    {
        const int value = unitTotalStatAt(_view, k, _lv);
        if (value < 0)
            continue;
        _after[k] = value;
        setStat(k, value, value > _atSetup[k]);
    }
    setLevelUpEffect(_slot);
}

void UnitCard::setStat(int k, int value, bool rose)
{
    const std::string num    = cardRow((std::string(kStatRow[k]) + "_num").c_str());
    const std::string upIcon = cardRow((std::string(kStatRow[k]) + "_upicon").c_str());
    _shown[k]                = value;
    _card->setRowText(num, std::to_string(value));
    _card->setRowVisible(upIcon, rose);
    if (!rose)
        return;
    _card->setRowTint(num, 0, 255, 0);
    _card->bumpRow(num);
}

void UnitCard::setLevelText(int lv)
{
    _card->setRowText(cardRow("unit_lv_num"), std::to_string(lv));
    _card->setRowTint(cardRow("unit_lv_num"), 0, 255, 0);
    _card->bumpRow(cardRow("unit_lv_num"));
}

// 0x2391740: a crossing updates the limit level text, loads the next need and sets +0x295; the caller runs
// `onLevelupLimit`. The LB exp has no save column, so the gauge starts at 0.
int UnitCard::addLimitExp(int amount)
{
    if (amount <= 0)
        return 0;
    _limit -= amount;
    const int now = _lbExp + amount;
    if (_limitNeed < 1 || now < _limitNeed)
    {
        _lbExp = now;
        return 0;
    }
    const int levels = now / _limitNeed;
    _lbLv += levels;
    _lbExp = now - levels * _limitNeed;
    _card->setRowText(cardRow("limit_lv_num"), std::to_string(_lbLv));
    _limitNeed = needLimitBurstExpByUnitId(_view.id, _lbLv + 1);
    if (_limitNeed < 1)
    {
        _limitNeed = 0;
        _limit     = 0;
    }
    _limitUp = true;
    return 1;
}

// 0x23918f4: greens/bumps the limit level and plays `quest_unit_lblvup/anime` at the limit gauge row.
void UnitCard::onLevelupLimit()
{
    _card->setRowTint(cardRow("limit_lv_num"), 0, 255, 0);
    _card->bumpRow(cardRow("limit_lv_num"));
    setLimitLevelUpEffect(_slot);
}

// 0x2391a38: capped at `UnitAffinityInfo+0x14`; maxing calls the affinity-master effect and zeroes the gain.
void UnitCard::addAffinityPoint(int amount)
{
    if (amount <= 0 || _affinityNeed < 1)
        return;
    _affinity = std::max(0, _affinity - amount);
    if (_affinity == 0)
    {
        _bondMaxed = true;
        setAffinityMasterEffect(_slot);
    }
}

void UnitCard::setLevelUpEffect(int slot)
{
    (void)slot;  // the client stores it at +0x1d0; our card is already per-slot
    retire(_lvup);
    _lvup = spawn(&qresult::kquest_unit_lvup_anime, _lvupAt, "level-up");
    if (_lvup != nullptr)
        _paused = true;
}

void UnitCard::setLimitLevelUpEffect(int slot)
{
    (void)slot;
    retire(_lblvup);
    _lblvup = spawn(&qresult::kquest_unit_lblvup_anime, _limitAt, "limit-level-up");
    if (_lblvup != nullptr)
        _paused = true;
}

void UnitCard::setAffinityMasterEffect(int slot)
{
    (void)slot;
    retire(_bondsup);
    _bondsup = spawn(&qresult::kquest_unit_bondsmaster_anime, _bondAt, "bond-master");
    if (_bondsup != nullptr)
        _paused = true;
}

// 0x23913a8: state 7 -> 8; the bond clip is removed; any other end clears the pause.
void UnitCard::playEndCallback(Ss5MotionT<qresult::Motion>* player)
{
    if (_state == 7)
    {
        _pending = 8;
        _phase   = 2;
    }
    else if (player != nullptr && player == _bondsup)
        retire(_bondsup);
    else
        _paused = false;
}

Ss5MotionT<qresult::Motion>* UnitCard::spawn(const qresult::Motion* motion, layout::LayoutPoint at, const char* what)
{
    if (motion == nullptr || _effectLayer == nullptr || _card == nullptr)
        return nullptr;
    auto* player = Ss5MotionT<qresult::Motion>::create(motion, questPack(), 1);
    if (player == nullptr)
    {
        std::printf("RESULT: card %d %s motion '%s' could NOT be built\n", _slot, what, motion->name);
        return nullptr;
    }
    // The anchor is a LAYOUT point; the world conversion is scene-space, so convert once here.
    const ax::Vec2 world = _card->convertToWorldSpace(layout::toScenePoint(at, _card->frame()));
    player->setPosition(_effectLayer->convertToNodeSpace(world));
    // `addPlayer`'s layer is the card's slot (`param_2`); a higher card's effect sits above.
    _effectLayer->addChild(player, 1000 + _slot);
    std::printf("RESULT: card %d %s clip '%s' at (%.0f,%.0f) on the effect layer\n", _slot, what, motion->name,
                player->getPosition().x, player->getPosition().y);
    return player;
}

void UnitCard::retire(Ss5MotionT<qresult::Motion>*& player)
{
    if (player != nullptr)
        player->removeFromParent();
    player = nullptr;
}

// The chip is a unit widget (UnitBondsLearnPlate); the page owns the sequence and supplies its origin:
// the card's `unit_lv_num` row top + the plate row + the node's measured lift (kMeasuredLift), layout y-down.
void UnitCard::openLearnReveal(const LearnedAbility& learned)
{
    closeLearnReveal();
    _learnTarget = _lvupAt;
    _learnY      = 0.0f;
    if (const auto lvRow = _card->resolveRowRect(cardRow("unit_lv_num"), {0.0f, 0.0f}))
        _learnY = lvRow->y + 2.0f * UnitBondsLearnPlate::kPlateRowY - UnitBondsLearnPlate::kMeasuredLift;
    _learnChip = UnitBondsLearnPlate::create(learned, {0.0f, _learnY}, _card->frame());
    if (_learnChip == nullptr)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("RESULT: card %d learn chip unresolved", _slot),
                   {{"logical", std::to_string(_slot)}, {"kind", "chip"}});
        return;
    }
    // Above every card row (the CSV's z runs to 26); the client draws the chip on the GameLayer.
    _card->addChild(_learnChip, 100);
    layout::placeNodeAnchor(_learnChip, _card->frame(), {640.0f, _learnY}, {0.0f, 1.0f});
    std::printf("RESULT: card %d learn chip origin y %.0f (unit_lv_num row + the plate row)\n", _slot, _learnY);

    // 0x238fc24: `mission_result_unit_exp_bg`'s x + 550, y + 84 + H_SPANE*slot -- the card is already at
    // the slot here, so the term is 0. The row's top is its design y=0.
    _learnTarget  = _lvupAt;
    _learnIsMagic = learned.magic;
    if (const auto bgRow = _card->resolveRowRect(cardRow("bg"), {0.0f, 0.0f}))
        _learnTarget = {bgRow->x + 550.0f, bgRow->y + 84.0f};
    _learnSlide  = 0.0f;
    _learnLanded = false;
    _paused      = true;
    std::printf("RESULT: card %d learn reveal '%s' (%s, id %d) slides in\n", _slot, learned.name.c_str(),
                learned.magic ? "magic" : "ability", learned.id);
}

void UnitCard::closeLearnReveal()
{
    if (_learnChip != nullptr)
        _learnChip->removeFromParent();
    _learnChip = nullptr;
    retire(_learnClip);
    _learnLanded = false;
    _learnSlide  = 0.0f;
}

// 0x2391bb0: whole-chunk application of every pool, then the state the last reveal chose; the page's tap path.
void UnitCard::skip()
{
    if (!_have)
        return;
    closeLearnReveal();
    retire(_lvup);
    retire(_lblvup);
    retire(_bondsup);
    retire(_itemget);
    _paused     = false;
    _teardown   = false;
    int crossed = 0;
    for (int guard = 0; guard < 200 && _exp > 0; ++guard)
    {
        if (_view.master.maxLv > 0 && _lv >= _view.master.maxLv)
        {
            _expFrame = _exp;
            _exp      = 0;
            break;
        }
        const int amount = _expNeed > 0 ? std::min(_exp, _expNeed) : _exp;
        crossed          = addExp(amount);
        if (crossed == 0)
            break;
    }
    if (crossed != 0)
        onLevelupUnit();
    for (int guard = 0; guard < 200 && _limit > 0 && _limitNeed > 0; ++guard)
    {
        const int amount = std::min(_limit, _limitNeed);
        if (addLimitExp(amount) != 0)
            onLevelupLimit();
    }
    for (int guard = 0; guard < 200 && _affinity > 0 && _affinityNeed > 0; ++guard)
        addAffinityPoint(_affinity);
    applyExpGauge(_expInLevel, _expNeed, cardRow("unit_exp_bar").c_str(), cardRow("lvup_exp").c_str());
    applyExpGauge(_lbExp, _limitNeed, cardRow("limit_bar").c_str(), cardRow("limit_exp").c_str());
    _state = 9;
    _phase = 0;
    std::printf("RESULT: card %d skip -> done (Lv%d, lb %d)\n", _slot, _lv, _lbLv);
}
}  // namespace result
