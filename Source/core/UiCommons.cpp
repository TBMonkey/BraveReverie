#include "UiCommons.h"
#include "core/Log.h"

#include "ClientText.h"
#include "Resolution.h"
#include "axmol/ui/Scale9Sprite.h"

#include <cstdio>

namespace uicommon
{
namespace
{
struct BtnArt
{
    int height         = 84;    // the type's art height, and the button's height
    int fontPx         = 18;    // the type's default caption size
    float offY         = 0.0f;  // the caption's y nudge inside the box
    const char* prefix = "commonR_btnS_bg-";
};

BtnArt artFor(BtnType type)
{
    if (type == BtnType::Medium)
        return {100, 24, -4.0f, "commonR_btnM_bg-"};
    return {};
}

const char* colourName(BtnColour colour)
{
    switch (colour)
    {
    case BtnColour::Red:
        return "red";
    case BtnColour::Green:
        return "green";
    case BtnColour::Navy:
        return "navy";
    case BtnColour::Blue:
        return "blue";
    default:
        return "blue";  // 0 and any unknown value are the default
    }
}

/** `GameScene::getText` is the client's localisation lookup; the host's tables carry the same keys, but the builder
 *  is given finished text, so nothing is looked up here. */
}  // namespace

ax::Vec2 TextRow::anchorFor(int align)
{
    // `GraphicUtils::drawString` 0x1a306a0 indexes a jump table on `align - 2`; only the measured box is subtracted,
    // so the caller's point is an anchor. Axmol is y-up, the client's space is y-down, so "top" is anchor y = 1.
    switch (align)
    {
    case 2:
        return {0.5f, 1.0f};  // centre-top
    case 3:
        return {1.0f, 1.0f};  // right-top
    case 4:
        return {0.0f, 0.5f};  // left-middle
    case 5:
        return {0.5f, 0.5f};  // centre-middle
    case 6:
        return {1.0f, 0.5f};  // right-middle
    case 7:
        return {0.0f, 0.0f};  // left-bottom
    case 8:
        return {0.5f, 0.0f};  // centre-bottom
    case 9:
        return {1.0f, 0.0f};  // right-bottom
    default:
        return {0.0f, 1.0f};  // 0, 1, anything else: left-top
    }
}

namespace
{
/** `TextManager::adjustFontSize` 0x1a32968: `max(size, 6) - 5` -- a requested 18 renders at 13. Rasterised at
 *  `rasterSize()` and scaled by `designScale()` (ClientText's supersampling, ours not the client's). */
ax::Label* clientLabel(const std::string& text, int fontPx)
{
    const float asked = static_cast<float>(fontPx);
    const float size  = (asked <= 6.0f ? asked : asked - 5.0f);
    auto* l           = ax::Label::createWithTTF(text, ClientText::defaultFontPath(), ClientText::rasterSize(size));
    if (l != nullptr)
        l->setScale(ClientText::designScale());
    return l;
}
}  // namespace

TextRow* TextRow::create(const std::string& text, float x, float y, int align, int fontPx, bool shadow)
{
    TextRow* row = new TextRow();
    if (row == nullptr || !row->init())
    {
        delete row;
        return nullptr;
    }
    row->_x          = x;
    row->_y          = y;
    row->_align      = align;
    row->_wantShadow = shadow;
    if (auto* label = clientLabel(text, fontPx))
    {
        row->_label = label;
        row->addChild(label);
    }
    if (row->_label == nullptr)
    {
        delete row;
        return nullptr;
    }
    row->setShadow(shadow);
    row->place();
    row->autorelease();
    return row;
}

void TextRow::setText(const std::string& text)
{
    if (_label != nullptr)
        _label->setString(text);
    if (_shadow != nullptr)
        _shadow->setString(text);
    place();
}

void TextRow::setColour(const ax::Color32& colour)
{
    if (_label != nullptr)
        _label->setTextColor(colour);
}

void TextRow::setAlign(int align)
{
    _align = align;
    place();
}

float TextRow::designWidth() const
{
    return _label != nullptr ? _label->getContentSize().width * _label->getScaleX() : 0.0f;
}

void TextRow::setShadow(bool on)
{
    _wantShadow = on;
    if (on && _shadow == nullptr && _label != nullptr)
    {
        // The client's shadow is a SECOND StringLabel one pixel down-right (`StringLabelList::addObject`), not a
        // named sibling and not a drop shadow filter.
        if (auto* sh = ax::Label::createWithTTF(_label->getString(), ClientText::defaultFontPath(),
                                                _label->getSystemFontSize()))
        {
            sh->setColor(ax::Color32(0, 0, 0, 255));
            addChild(sh, -1);
            _shadow = sh;
        }
    }
    if (_shadow != nullptr)
        _shadow->setVisible(on);
    place();
}

void TextRow::place()
{
    const ax::Vec2 a = anchorFor(_align);
    if (_label != nullptr)
    {
        _label->setAnchorPoint(a);
        _label->setPosition({_x, probeResH() - _y});
    }
    if (_shadow != nullptr)
    {
        // (+1, +1) in the client's y-down space is (+1, -1) here.
        _shadow->setAnchorPoint(a);
        _shadow->setPosition({_x + 1.0f, probeResH() - _y - 1.0f});
    }
}

ax::Node* makeCommonBtn(const BtnSpec& spec)
{
    const BtnArt art   = artFor(spec.type);
    const char* colour = colourName(spec.colour);

    char frame[64];
    std::snprintf(frame, sizeof(frame), "%s%s-off.png", art.prefix, colour);
    // `createCommonBtn` 0x1a49f2c: `Rect(67, 0, 20, h)` is a CAP INSET for a Scale-9, not a half-frame.
    ax::ui::Scale9Sprite* btn = ax::ui::Scale9Sprite::createWithSpriteFrameName(
        frame, ax::Rect(67.0f, 0.0f, 20.0f, static_cast<float>(art.height)));
    if (btn == nullptr)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("UICOMMON: button frame '%s' MISSING", frame),
                   {{"logical", frame}, {"kind", "sprite_frame"}});
        return nullptr;
    }
    const float h = static_cast<float>(art.height);
    btn->setAnchorPoint({0.0f, 0.0f});
    btn->setContentSize({spec.width, h});
    btn->setPosition({spec.x, probeResH() - spec.y - h});

    const int fontPx = spec.fontPx > 0 ? spec.fontPx : art.fontPx;
    // Caption: `createStringLabelListWithFixWidthSize(..., align 5 centre-middle, fontPx, z+2, shadow)` -- a CHILD of
    // the button, so it is placed in the button's box, not in design space.
    if (ax::Label* cap = clientLabel(spec.text, fontPx))
    {
        cap->setAnchorPoint({0.5f, 0.5f});
        cap->setPosition({spec.width * 0.5f, h * 0.5f + art.offY});
        btn->addChild(cap, 2);
        if (ax::Label* sh = clientLabel(spec.text, fontPx))
        {
            sh->setColor(ax::Color32(0, 0, 0, 255));
            sh->setAnchorPoint({0.5f, 0.5f});
            sh->setPosition({cap->getPositionX() + 1.0f, cap->getPositionY() - 1.0f});
            btn->addChild(sh, 1);
        }
        std::printf("UICOMMON: caption '%s' at (%.1f,%.1f) %.0fx%.0f scale=%.2f btn=%.0fx%.0f\n", spec.text,
                    cap->getPositionX(), cap->getPositionY(), cap->getContentSize().width, cap->getContentSize().height,
                    cap->getScale(), btn->getContentSize().width, btn->getContentSize().height);
    }
    return btn;
}
}  // namespace uicommon
