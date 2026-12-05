// UiCommons -- the client's ELEMENT builders, ported once.
//
// The split it keeps: `SharedChrome` composes a screen, `UiCommons` builds the elements inside it, `UiScene` parses
// a layout family. A page calls all three and re-implements none -- which is exactly what the recent defects were.
// Both builders are ported from audited functions: `createCommonBtn` 0x1a49f2c (85 sites / 50 classes) and
// `createStringLabelList` 0x1a474dc (align semantics from `GraphicUtils::drawString` 0x1a306a0).
#pragma once

#include "MainScene.h"  // Axmol umbrella + the AX_PROBE_LINE selector, the same include UiScene.h uses

#include <string>

namespace uicommon
{
/** `createCommonBtn`'s type: the geometry AND the default font size come from it, not from the caller. */
enum class BtnType
{
    Small  = 0,  // btnS: art 152x84, font 18, caption offY 0
    Medium = 1,  // btnM: art 150-152x100, font 24, caption offY -4
};

/** `createCommonBtn`'s colour switch. `Navy` is the one with no text shadow. */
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
    float x          = 0.0f;  // design space, top-left
    float y          = 0.0f;
    float width      = 0.0f;  // the only dimension the caller gives; height is the type's
    int tag          = 0;
    int z            = 0;
    int fontPx       = -1;  // -1 = the type's default
};

/** A Scale-9 button with a centred caption and (except navy) a (+1,+1) text shadow. Null if the frame is missing. */
ax::Node* makeCommonBtn(const BtnSpec& spec);

/**
 * `StringLabelList`: a MUTABLE text element (the client's builder returns ~20 setters, so a one-shot maker could not
 * serve a row whose text changes). `align` is an ANCHOR, not an origin -- see `anchorFor`.
 */
class TextRow : public ax::Node
{
public:
    /** `x, y` are design-space and mean the ANCHOR point the align picks. `shadow` adds the client's (+1,+1) copy. */
    static TextRow* create(const std::string& text, float x, float y, int align, int fontPx, bool shadow = false);

    void setText(const std::string& text);
    void setColour(const ax::Color32& colour);
    void setAlign(int align);
    void setShadow(bool on);

    /** The rendered text's width in DESIGN units (content width x the supersample scale) -- what the client reads
     *  off the label to place a sprite beside it (`getWidth()` at 0x244d5f0, the gil coin). */
    float designWidth() const;

    /** The align enum as the anchor this class applies. Exposed because call sites compute with it too. */
    static ax::Vec2 anchorFor(int align);

private:
    bool build(int align, int fontPx);
    void place();

    ax::Label* _label  = nullptr;
    ax::Label* _shadow = nullptr;
    float _x           = 0.0f;
    float _y           = 0.0f;
    int _align         = 4;
    bool _wantShadow   = false;
};
}  // namespace uicommon