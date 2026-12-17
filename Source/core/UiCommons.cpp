#include "UiCommons.h"
#include "core/Log.h"

#include "ClientText.h"
#include "UiPlacement.h"  // layout:: placeNode/placeNodeAnchor + LayoutFrame (the single y-flip)
#include "UiScene.h"      // makeCommonBtn's page half: press sprite + touch target registration
#include "axmol/ui/Scale9Sprite.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace uicommon
{
namespace
{
struct BtnArt
{
    int height         = 84;  // the type's art height, and the button's height
    int fontPx         = 18;  // the type's default caption size
    const char* prefix = "commonR_btnS_bg-";
};

BtnArt artFor(BtnType type)
{
    // `createCommonBtn` 0x1a4a038/0x1a4a308: type 0 is btnS; every other value uses the btnM geometry.
    if (type == BtnType::Small)
        return {};
    return {100, 24, "commonR_btnM_bg-"};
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

const ax::Color32 kWhite(255, 255, 255, 255);
const ax::Color32 kBlack(0, 0, 0, 255);
}  // namespace

/** A label at a FINAL drawn font size: `ClientText::applyTo` metrics, `rasterSize` + `designScale` pair. */
ax::Label* labelAt(const std::string& text, int drawnFontPx, const ax::Color32& colour)
{
    const float size = static_cast<float>(drawnFontPx);
    auto* l          = ax::Label::createWithTTF(text, ClientText::defaultFontPath(), ClientText::rasterSize(size));
    if (l != nullptr)
    {
        ClientText::applyTo(l, ClientText::defaultFontPath(), ClientText::rasterSize(size), false);
        l->setScale(ClientText::designScale());
        l->setTextColor(colour);
    }
    return l;
}

/** `TextManager::adjustFontSize` 0x1a32968 via `ClientText::drawnSize`; one home for the size rule. */
ax::Label* clientLabel(const std::string& text, int fontPx, const ax::Color32& colour)
{
    return labelAt(text, static_cast<int>(ClientText::drawnSize(static_cast<float>(fontPx))), colour);
}

/** Height-fitted box labels wrap at the box width (the client's `autoScaleMaxHeight` path); width-fit is
 *  single-line `autoScaleMaxLine(1)` and keeps `labelAt` for comparison. */
ax::Label* wrappedLabelAt(const std::string& text, int drawnFontPx, float boxW, const ax::Color32& colour)
{
    const std::string face = ClientText::defaultFontPath();
    const float raster     = ClientText::rasterSize(static_cast<float>(drawnFontPx));
    ax::Label* l           = ax::Label::createWithTTF(text, face, raster, ax::Vec2(ClientText::rasterSize(boxW), 0.0f),
                                                      ax::TextHAlignment::LEFT, ax::TextVAlignment::TOP);
    if (l == nullptr)
        return nullptr;
    ClientText::applyTo(l, face, raster, true);
    l->setScale(ClientText::designScale());
    l->setTextColor(colour);
    return l;
}

/** Fixed-width caption: `drawCustomString<autoScaleMaxLine(1)>` is ONE pass on the adjusted font:
 *  `new = (int)(boxW / measured * baseFontSize)` (no loop, no re-measure). */
ax::Label* fittedLabel(const std::string& text, int fontPx, float boxW, const ax::Color32& colour, int* outFontPx)
{
    int font = static_cast<int>(ClientText::drawnSize(static_cast<float>(fontPx)));
    if (font < 1)
        font = 1;
    ax::Label* l = labelAt(text, font, colour);
    if (l == nullptr)
        return nullptr;
    const float w = l->getContentSize().width * l->getScaleX();
    if (boxW > 0.0f && w > boxW)
    {
        const int next = std::max(1, static_cast<int>((boxW / w) * static_cast<float>(font)));
        if (next < font)
        {
            font = next;
            l    = labelAt(text, font, colour);
        }
    }
    if (outFontPx != nullptr)
        *outFontPx = font;
    return l;
}

namespace
{
ax::Node* buildCommonBtn(const BtnSpec& spec, UiScene* page, const std::string& tapName)
{
    const BtnArt art = artFor(spec.type);
    // Colour 0/unknown keeps the preloaded names (`commonR_btnM_bg-blue-*` even for btnS, 0x1a49fd8).
    const bool knownColour = spec.colour == BtnColour::Red || spec.colour == BtnColour::Green ||
                             spec.colour == BtnColour::Blue || spec.colour == BtnColour::Navy;
    const char* colour     = knownColour ? colourName(spec.colour) : "blue";
    const char* bgPrefix   = knownColour ? art.prefix : "commonR_btnM_bg-";
    char frame[64];
    std::snprintf(frame, sizeof(frame), "%s%s-off.png", bgPrefix, colour);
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
    const float w = spec.width;
    btn->setContentSize({w, h});
    layout::placeNode(btn, spec.frame, spec.pos, {w, h}, {0.0f, 0.0f});

    const int fontPx = spec.fontPx >= 0 ? spec.fontPx : art.fontPx;
    // 0x1a4a04c..0x1a4a060: offY is 0 only for btnS with its default font; an explicit fontPx also gets -4.
    const float offY = (spec.type == BtnType::Small && spec.fontPx < 0) ? 0.0f : -4.0f;
    const float capY = h * 0.5f - offY;  // the design y-down offset flipped to axmol's +y (offY -4 is UP 4)

    // Caption: createStringLabelListWithFixWidthSize(layer, text, x+7, y+offY, w-14, artH, defaultFont, white,
    // align 5, fontPx, z+2, 0, shadow=true) at 0x1a4a59c..0x1a4a5e4: one line auto-scaled to the w-14 box.
    int usedFontPx = fontPx;
    ax::Label* cap = fittedLabel(spec.text, fontPx, std::max(0.0f, w - 14.0f), kWhite, &usedFontPx);
    float sw       = 0.0f;
    if (cap != nullptr)
    {
        sw = cap->getContentSize().width * cap->getScaleX();
        cap->setAnchorPoint({0.5f, 0.5f});
        cap->setPosition({w * 0.5f, capY});
        btn->addChild(cap, 3);
        // The StringLabelList's own shadow: a second BLACK label at (+1,+1) design = (+1,-1) axmol
        // (`StringLabelList::addObject` 0x1a15408, the `shadow=true` flag the caption call passes).
        if (ax::Label* sh = labelAt(spec.text, usedFontPx, kBlack))
        {
            sh->setAnchorPoint({0.5f, 0.5f});
            sh->setPosition({w * 0.5f + 1.0f, capY - 1.0f});
            btn->addChild(sh, 2);
        }
    }
    // Text shadow underlay: a NINE-SLICE `commonR_btnM_textShadow-<colour>.png` (btnM prefix even for btnS), cap
    // Rect(41,0,1,30), width = caption width + 40, z+1; navy has no frame (0x1a4a628 skips it).
    if (spec.colour != BtnColour::Navy)
    {
        char tsFrame[64];
        std::snprintf(tsFrame, sizeof(tsFrame), "commonR_btnM_textShadow-%s.png", colour);
        if (auto* ts = ax::ui::Scale9Sprite::createWithSpriteFrameName(tsFrame, ax::Rect(41.0f, 0.0f, 1.0f, 30.0f)))
        {
            const float tsW = std::floor(sw) + 40.0f;  // getWidth() is int in the client
            ts->setAnchorPoint({0.0f, 1.0f});          // the client's ANCHOR_TOP_LEFT
            ts->setContentSize({tsW, ts->getContentSize().height});
            // x + (w - (sw+40))/2, top at y + offY + artH/2 - 2 (design y-down)
            ts->setPosition({(w - tsW) * 0.5f, h - (offY + h * 0.5f - 2.0f)});
            btn->addChild(ts, 1);
        }
        else
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("UICOMMON: textShadow frame '%s' MISSING", tsFrame),
                       {{"logical", tsFrame}, {"kind", "sprite_frame"}});
    }
    // Held state: the client's off/on pair goes to Scale9SpriteButton::initForChangeSprite (anime z+3, shown while
    // held) and setTouchRect. The page's press machinery owns the swap and dispatches `tapName` to `onActivate`.
    if (page != nullptr && !tapName.empty())
    {
        char onFrame[64];
        std::snprintf(onFrame, sizeof(onFrame), "%s%s-on.png", bgPrefix, colour);
        if (auto* held = ax::ui::Scale9Sprite::createWithSpriteFrameName(onFrame, ax::Rect(67.0f, 0.0f, 20.0f, h)))
        {
            held->setAnchorPoint({0.0f, 0.0f});
            held->setContentSize({w, h});
            btn->addChild(held, 4);
            page->setPressSprite(tapName, held);
        }
        else
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("UICOMMON: held frame '%s' MISSING", onFrame),
                       {{"logical", onFrame}, {"kind", "sprite_frame"}});
        page->addTouchTarget(tapName, layout::LayoutRect{spec.pos.x, spec.pos.y, w, h});
    }
    std::printf("UICOMMON: button '%s' %s %s %.0fx%.0f at (%.0f,%.0f) caption font %d\n", spec.text, bgPrefix, colour,
                w, h, spec.pos.x, spec.pos.y, usedFontPx);
    return btn;
}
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

TextRow* TextRow::create(const std::string& text,
                         layout::LayoutFrame frame,
                         layout::LayoutPoint anchorPoint,
                         int align,
                         int fontPx,
                         bool shadow,
                         int z,
                         const ax::Color32& colour)
{
    TextRow* row = new TextRow();
    if (row == nullptr || !row->init())
    {
        delete row;
        return nullptr;
    }
    row->_frame      = frame;
    row->_anchor     = anchorPoint;
    row->_align      = align;
    row->_fontPx     = fontPx;
    row->_drawnPx    = static_cast<int>(ClientText::drawnSize(static_cast<float>(fontPx)));
    row->_colour     = colour;
    row->_wantShadow = shadow;
    row->setLocalZOrder(z);
    if (auto* label = clientLabel(text, fontPx, colour))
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

TextRow* TextRow::createBoxed(const std::string& text,
                              layout::LayoutFrame frame,
                              layout::LayoutRect box,
                              int align,
                              int fontPx,
                              bool shadow,
                              int z,
                              BoxFit fit,
                              const ax::Color32& colour)
{
    TextRow* row = new TextRow();
    if (row == nullptr || !row->init())
    {
        delete row;
        return nullptr;
    }
    row->_frame      = frame;
    row->_box        = box;
    row->_align      = align;
    row->_fontPx     = fontPx;
    row->_colour     = colour;
    row->_wantShadow = shadow;
    row->_boxed      = true;
    row->_boxFit     = fit;
    row->setLocalZOrder(z);
    // The client sets baseFontSize = adjustFontSize(fontPx) (0x1a48680) and auto-scales FROM it: Width = one pass
    // against the measured width; Height = step-down while the wrapped text exceeds h (autoScaleMaxHeight 0x19d2dbc).
    int usedPx       = fontPx;
    ax::Label* label = nullptr;
    if (fit == BoxFit::Width)
    {
        label = fittedLabel(text, fontPx, box.w, colour, &usedPx);
    }
    else if (box.h > 0.0f)
    {
        usedPx = static_cast<int>(ClientText::fitFontSize(
            text, ClientText::defaultFontPath(), ClientText::drawnSize(static_cast<float>(fontPx)), box.h, box.w));
        label  = box.w > 0.0f ? wrappedLabelAt(text, usedPx, box.w, colour) : labelAt(text, usedPx, colour);
    }
    else
    {
        usedPx = static_cast<int>(ClientText::drawnSize(static_cast<float>(fontPx)));
        label  = clientLabel(text, fontPx, colour);
    }
    row->_drawnPx = usedPx;
    if (label == nullptr)
    {
        delete row;
        return nullptr;
    }
    row->_label = label;
    row->addChild(label);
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
    _colour = colour;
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
        // The client's shadow is a second StringLabel in BLACK at (+1,+1) with the SAME font size and scale
        // (`StringLabelList::addObject` 0x1a15408; the shadow is added first, beneath the text).
        const std::string text = std::string(_label->getString());
        ax::Label* sh          = (_boxed && _boxFit == BoxFit::Height && _box.w > 0.0f)
                                     ? wrappedLabelAt(text, _drawnPx, _box.w, kBlack)
                                     : labelAt(text, _drawnPx, kBlack);
        if (sh != nullptr)
        {
            addChild(sh, -1);
            _shadow = sh;
        }
    }
    if (_shadow != nullptr)
    {
        _shadow->setString(std::string(_label->getString()));
        _shadow->setVisible(on);
    }
    place();
}

void TextRow::place()
{
    const ax::Vec2 a             = anchorFor(_align);
    layout::LayoutPoint anchorPt = _anchor;
    if (_boxed)
    {
        // The boxed path hands the box to setBaseX/setBaseY (0x1a4870c/0x1a4871c) and the list aligns inside
        // (w, h) by baseAlign, so the anchor point is the box's point for that align (y flipped down).
        anchorPt = {_box.x + a.x * _box.w, _box.y + (1.0f - a.y) * _box.h};
    }
    if (_label != nullptr)
        layout::placeNodeAnchor(_label, _frame, anchorPt, a);
    if (_shadow != nullptr)
        // (+1, +1) in the client's y-down space is (+1, +1) in layout.
        layout::placeNodeAnchor(_shadow, _frame, {anchorPt.x + 1.0f, anchorPt.y + 1.0f}, a);
}

ax::Node* makeCommonBtn(const BtnSpec& spec)
{
    return buildCommonBtn(spec, nullptr, {});
}

ax::Node* makeCommonBtn(const BtnSpec& spec, UiScene* page, const std::string& tapName)
{
    return buildCommonBtn(spec, page, tapName);
}
}  // namespace uicommon
