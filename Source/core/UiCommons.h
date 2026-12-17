// UiCommons -- the client's ELEMENT builders, ported once.
//
// The split it keeps: `SharedChrome` composes a screen, `UiCommons` builds the elements inside it, `UiScene` parses
// a layout family. A page calls all three and re-implements none -- which is exactly what the recent defects were.
// Both builders are ported from audited functions: `createCommonBtn` 0x1a49f2c (85 sites / 50 classes) and
// `createStringLabelList` 0x1a474dc (align semantics from `GraphicUtils::drawString` 0x1a306a0).
#pragma once

#include "MainScene.h"         // Axmol umbrella + the AX_PROBE_LINE selector, the same include UiScene.h uses
#include "core/UiPlacement.h"  // layout:: value types (the spec/row coordinates are layout space)

#include <string>

class UiScene;

namespace uicommon
{
// Shared label primitives (ClientText metrics + supersample pair): UiScene and TextRow both build through these.
ax::Label* labelAt(const std::string& text, int drawnFontPx, const ax::Color32& colour);
ax::Label* clientLabel(const std::string& text, int askedFontPx, const ax::Color32& colour);
ax::Label* fittedLabel(const std::string& text,
                       int askedFontPx,
                       float boxW,
                       const ax::Color32& colour,
                       int* outFontPx = nullptr);
ax::Label* wrappedLabelAt(const std::string& text, int drawnFontPx, float boxW, const ax::Color32& colour);

/** `createCommonBtn`'s type: the geometry AND the default font size come from it, not from the caller. */
enum class BtnType
{
    Small  = 0,  // btnS: art 152x84, font 18
    Medium = 1,  // btnM: art 150-152x100, font 24
};

/** `createCommonBtn`'s colour switch. `Navy` is the one with no text-shadow underlay. */
enum class BtnColour
{
    Default = 0,
    Red     = 1,
    Green   = 2,
    Blue    = 3,
    Navy    = 4,
};

struct BtnSpec
{
    const char* text = "";
    BtnType type     = BtnType::Small;
    BtnColour colour = BtnColour::Blue;
    int layer        = 0;
    layout::LayoutPoint pos;    // the button's TOP-LEFT, layout space (top-left origin, y-down)
    layout::LayoutFrame frame;  // the vertical extent `pos` is expressed against (the parent page's frame)
    float width = 0.0f;         // the only dimension the caller gives; height is the type's
    int tag     = 0;
    int z       = 0;
    int fontPx  = -1;  // -1 = the type's default
};

/** A Scale-9 button with a centred caption, its black (+1,+1) shadow copy and (except navy) the textShadow band. */
ax::Node* makeCommonBtn(const BtnSpec& spec);

/** The client's full builder: also the held `-on` twin, registered as the page's press sprite under `tapName`
 *  (the client's `initForChangeSprite` + `setTouchRect` + `addSpriteButtonList`), dispatched to `onActivate`. */
ax::Node* makeCommonBtn(const BtnSpec& spec, UiScene* page, const std::string& tapName);

/** Which measure the client's boxed builder auto-scales to: `WithFixWidthSize` measures WIDTH
 *  (`autoScaleMaxLine(1)`, 0x1a48ab4), `WithFixSize` measures HEIGHT (`autoScaleMaxHeight`, 0x1a484b4). */
enum class BoxFit
{
    Width,
    Height,
};

/**
 * `StringLabelList`: a MUTABLE text element (the client's builder returns ~20 setters, so a one-shot maker could not
 * serve a row whose text changes). `align` is an ANCHOR, not an origin -- see `anchorFor`.
 */
class TextRow : public ax::Node
{
public:
    /** `anchorPoint` is the layout-space point the align picks; `frame` is the vertical extent it is expressed
     *  against. `shadow` adds the client's black (+1,+1) copy (`StringLabelList::addObject` 0x1a15408). */
    static TextRow* create(const std::string& text,
                           layout::LayoutFrame frame,
                           layout::LayoutPoint anchorPoint,
                           int align,
                           int fontPx,
                           bool shadow               = false,
                           int z                     = 0,
                           const ax::Color32& colour = ax::Color32(255, 255, 255, 255));

    /** Boxed path -- the client's 13-arg `WithFixWidthSize`/`WithFixSize` (0x1a48ab4/0x1a484b4): `box` is the
     *  layout rect the text aligns INSIDE by `align`, and the font auto-scales to the box (Width = one pass,
     *  Height = step-down). No client `font` arg: the host draws every face on ClientText's shared one. */
    static TextRow* createBoxed(const std::string& text,
                                layout::LayoutFrame frame,
                                layout::LayoutRect box,
                                int align,
                                int fontPx,
                                bool shadow               = false,
                                int z                     = 0,
                                BoxFit fit                = BoxFit::Width,
                                const ax::Color32& colour = ax::Color32(255, 255, 255, 255));

    void setText(const std::string& text);
    void setColour(const ax::Color32& colour);
    void setAlign(int align);
    void setShadow(bool on);

    /** The rendered text's width in LAYOUT units (content width x the supersample scale). The client's `getWidth()`
     *  (0x1a15f50, called for the gil coin at 0x244d448) returns its stored coarse estimate instead -- a known small
     *  divergence until `CommonUtils::getStringWidth`'s tokeniser is ported. */
    float designWidth() const;

    /** The align enum as the anchor this class applies. Exposed because call sites compute with it too. */
    static ax::Vec2 anchorFor(int align);

private:
    void place();

    ax::Label* _label  = nullptr;
    ax::Label* _shadow = nullptr;
    layout::LayoutFrame _frame{};
    layout::LayoutPoint _anchor{};  // the align's anchor point (create path)
    layout::LayoutRect _box{};      // the align box (createBoxed path)
    int _align     = 4;
    int _fontPx    = 18;
    int _drawnPx   = 18;
    bool _boxed    = false;
    BoxFit _boxFit = BoxFit::Width;
    ax::Color32 _colour{255, 255, 255, 255};
    bool _wantShadow = false;
};
}  // namespace uicommon
