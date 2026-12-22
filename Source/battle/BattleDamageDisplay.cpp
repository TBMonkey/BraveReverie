// BattleDamageDisplay.cpp -- see the header for the derivation and the staged pieces (S-9).

#include "BattleDamageDisplay.h"
#include "core/Log.h"

#include <cstdio>

#include "BitmapNumber.h"
#include "res/ResourceProvider.h"

namespace
{
// `FONT_RESOURCE_PATH` 0x365d9c0: `char const*` entries patched by `R_AARCH64_RELATIVE` -- 27 battle_damage,
// 28 battle_recover, 36 battle_chain, 44 battle_ani_damage, 50/51/52 physics/magic/complex, 53..56 chain_*.
const res::Dir kFontDir("cpk_extract/apk/common/font");

// The client's own Sequence pieces (`DamageData::update` 0x1b2d47c..0x1b2d5a0), named so the run log and
// a later reader can see them in one place.
constexpr float kHop1Dur = 0.3f;
constexpr float kHop1H   = 30.0f;
constexpr float kHop2Dur = 0.2f;
constexpr float kHop2H   = 20.0f;
constexpr float kHop3Dur = 0.05f;
constexpr float kHop3H   = 5.0f;
constexpr float kHold    = 0.2f;
constexpr float kFade    = 0.1f;
}  // namespace

std::string BattleDamageDisplay::fontPath(int fontId)
{
    switch (fontId)
    {
    case 0:
        return std::string(kFontDir) + "unit_num12.fnt";  // the dispatch's `5 -> 0`
    case 1:  // FONT_RESOURCE_PATH id 1 = `unit_num12_green` -- the positive status delta (0x19dece4)
        return std::string(kFontDir) + "unit_num12_green.fnt";
    case 2:  // FONT_RESOURCE_PATH id 2 = `unit_num12_red` -- the negative status delta (same path)
        return std::string(kFontDir) + "unit_num12_red.fnt";
    case 46:  // FONT_RESOURCE_PATH[0x2e] = `unit_num12_blue` -- the overlay's rate-up status values
        return std::string(kFontDir) + "unit_num12_blue.fnt";
    case 20:  // `font/common_num20` -- the enemy HP/break percent labels (`MissionBattleManager::
              // initializeChild`, the non-raid branch; the raid branch uses enum 18)
        return std::string(kFontDir) + "common_num20.fnt";
    case 9:  // `font/unit_num18_outline` -- the result card's LEVEL number (`UnitDetailObj::setLayout` 0x26baa38,
             // `mov w0,#9`); the outlined twin of 6, and it IS staged in the pack
        return std::string(kFontDir) + "unit_num18_outline.fnt";
    case 6:  // `font/unit_num18` -- the standard UI number font; the tile HP/MP use it (type 6)
        return std::string(kFontDir) + "unit_num18.fnt";
    case 14:  // `font/common_num14`
        return std::string(kFontDir) + "common_num14.fnt";
    case 18:  // `font/common_num18_outline_widthreduction`
        return std::string(kFontDir) + "common_num18_outline_widthreduction.fnt";
    case 47:  // `font/common_num18_outline` -- GachaTopScene::setListLayout 0x2120184's banner cost count
              // (`createBitmapLabelEx` w0=0x2f, anchor ANCHOR_MIDDLE, layer 50, cap 999999)
        return std::string(kFontDir) + "common_num18_outline.fnt";
    case 29:  // `font/battle_unit_num14`
        return std::string(kFontDir) + "battle_unit_num14.fnt";
    case 30:  // `font/battle_unit_num18`
        return std::string(kFontDir) + "battle_unit_num18.fnt";
    case 27:
        return std::string(kFontDir) + "battle_damage.fnt";
    case 28:
        return std::string(kFontDir) + "battle_recover.fnt";
    case 36:
        return std::string(kFontDir) + "battle_chain.fnt";
    case 44:
        return std::string(kFontDir) + "battle_ani_damage.fnt";
    case 50:
        return std::string(kFontDir) + "battle_damage_physics.fnt";
    case 51:
        return std::string(kFontDir) + "battle_damage_magic.fnt";
    case 52:
        return std::string(kFontDir) + "battle_damage_complex.fnt";
    case 53:
        return std::string(kFontDir) + "battle_chain_damage_mag_white.fnt";
    case 54:
        return std::string(kFontDir) + "battle_chain_damage_mag_blue.fnt";
    case 55:
        return std::string(kFontDir) + "battle_chain_damage_mag_yellow.fnt";
    case 56:
        return std::string(kFontDir) + "battle_chain_damage_mag_red.fnt";
    default:
        printf(
            "BATTLEDMG: font id %d is not in the carried set (0/27/28/36/44/50-56) -- no number, not a "
            "substitute (the dispatch's 81/86 are not carried: their files live in another pack)\n",
            fontId);
        return std::string();
    }
}

std::string BattleDamageDisplay::format(long long value)
{
    std::string digits      = std::to_string(value);
    const bool negative     = !digits.empty() && digits[0] == '-';
    const std::size_t start = negative ? 1 : 0;
    std::string out;
    for (std::size_t i = start; i < digits.size(); ++i)
    {
        out.push_back(digits[i]);
        const std::size_t remaining = digits.size() - 1 - i;
        if (remaining > 0 && remaining % 3 == 0)
            out.push_back(',');
    }
    return negative ? "-" + out : out;
}

ax::Node* BattleDamageDisplay::spawn(ax::Node* parent,
                                     const ax::Rect& targetRect,
                                     long long value,
                                     int fontId,
                                     int dispSize,
                                     int zOrder)
{
    if (parent == nullptr)
        return nullptr;
    const std::string fnt = fontPath(fontId);
    if (fnt.empty())
        return nullptr;

    BitmapNumber* label = BitmapNumber::create(fnt, format(value));
    if (label == nullptr)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("BATTLEDMG: font '%s' did not load -- no number", fnt.c_str()),
                   {{"logical", fnt}, {"kind", "font"}});
        return nullptr;
    }

    // `dispSize` (`DamageData+0x368`, 0x1b2d3a8..0x1b2d3c0) picks the scale: 0 -> 1.0, 2 -> 0.5, else 0.75.
    const float scale = dispSize == 0 ? 1.0f : (dispSize == 2 ? 0.5f : 0.75f);
    // STAGED (S-9): the caller's start `+0x30c/+0x310` and `correctPositionInBattleField` are unread.
    // The y-DOWN->y-UP transposition is `fbf42e54c`'s, so a y-DOWN start lands at the rect's BOTTOM.
    label->setAnchorPoint(ax::Vec2(0.5f, 0.5f));
    label->setPosition(ax::Vec2(targetRect.origin.x + targetRect.size.width * 0.5f, targetRect.origin.y));
    label->setScale(scale);
    parent->addChild(label, zOrder);

    // THE MOTION -- the client's own Sequence, in its own order (see the header). The vector overload is
    // used deliberately: the variadic one needs a sentinel and this file wants no incidental extra.
    ax::Vector<ax::FiniteTimeAction*> seq;
    // The client's calls carry 3 arguments (cocos2d-x 3.16 defaulted `jumps` to 1); Axmol 3.x requires it.
    seq.pushBack(ax::EaseIn::create(ax::JumpBy::create(kHop1Dur, ax::Vec2(0.0f, 0.0f), kHop1H, 1), 1.0f));
    seq.pushBack(ax::EaseIn::create(ax::JumpBy::create(kHop2Dur, ax::Vec2(0.0f, 0.0f), kHop2H, 1), 1.0f));
    seq.pushBack(ax::EaseIn::create(ax::JumpBy::create(kHop3Dur, ax::Vec2(0.0f, 0.0f), kHop3H, 1), 1.0f));
    seq.pushBack(ax::DelayTime::create(kHold));
    seq.pushBack(ax::FadeOut::create(kFade));
    // The client's last element is a `CallFunc` whose body is NOT resolved (only a bare `ret`);
    // `RemoveSelf` is the host's STAGED stand-in for that cleanup (S-9).
    seq.pushBack(ax::RemoveSelf::create());
    label->runAction(ax::Sequence::create(seq));

    printf(
        "BATTLEDMG: number node -- %zu glyph child(ren), content %.0fx%.0f, visible %d, opacity %d, parent %p "
        "visible %d, parent size %.0fx%.0f, world (%.0f,%.0f)\n",
        label->getChildren().size(), label->getContentSize().width, label->getContentSize().height,
        (int)label->isVisible(), (int)label->getOpacity(), (void*)parent, (int)parent->isVisible(),
        parent->getContentSize().width, parent->getContentSize().height, label->getPositionX(), label->getPositionY());
    printf(
        "BATTLEDMG: number %lld -> '%s' font %d scale %.2f at (%.0f,%.0f) z %d -- the client's %.2f s "
        "3-hop motion (0x1b2d47c)\n",
        value, format(value).c_str(), fontId, scale, label->getPositionX(), label->getPositionY(), zOrder,
        kHop1Dur + kHop2Dur + kHop3Dur + kHold + kFade);
    return label;
}
