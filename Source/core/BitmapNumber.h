// BitmapNumber.h -- a numeric bitmap-font label (the host's `BitmapLabelEx`).
// Why its own module: the corpus `.fnt` files are authored for the CLIENT's loader (`page`/`chars`/`char` lines, no
// `common lineHeight`), which Axmol's `FontFNT` rejects (`axmol/2d/FontFNT.cpp:673` returns null when
// `_commonHeight == 0`), so `Label::createWithBMFont` can never load them; the host parses the grammar itself.
// Client counterpart: `BitmapLabel`/`BitmapLabelEx` (`0x1f2391c`, `0x1f23aec`); `LayoutUtils::createBitmapLabelEx`
// `0x1a46d9c` (type 9 = `font/unit_num18_outline`) draws the card's values, its width the sum of the advances.
// The unit-display geometry consumes `textWidth()`; the EdgeAnime format is the sibling. The font is a
// READ-ONLY input by absolute path.

#pragma once

#include "MainScene.h"

#include <string>

// `BitmapLabelUtil::FONT_RESOURCE_PATH` index 9 (`0x365d9c0`): the outlined face the unit card's Lv/No.
// digits use. ONE literal home for it -- every screen calls this, so the retired-prefix debt can only fall.
const char* unitNumberFontPath();

class BitmapNumber : public ax::Node
{
public:
    // `fntPath` is absolute; the page texture is resolved from the `.fnt`'s own directory (the files ship
    // as a pair), so no FileUtils search path is needed. Missing glyphs are reported, not drawn.
    static BitmapNumber* create(const std::string& fntPath, const std::string& digits);
    bool initWith(const std::string& fntPath, const std::string& digits);

    // Re-lay the glyphs in place (the client's `BitmapLabelEx::setString`). The font is parsed once per
    // path; this only rebuilds the glyph sprites and the width.
    void setString(const std::string& text);

    // The client's `BitmapLabel::getWidth`: the advances summed, with the last glyph's drawn width in
    // place of its advance (`assetinfo.py --font`; '18,207' = 268, not the 260 advance sum).
    float textWidth() const { return _width; }

    /** `GameUtils::setFinishLabelAction` 0x19f9e04 with the argument pair the result page passes
     *  (0.2, 1.5, 0.2, 0.66): every digit scales ×1.5 then ×0.66 while sliding apart and back. */
    void bump();

    /** The level-up green (`setColor(Color3B(0,255,0))`, `MissionResultUnitInfo::addExp` 0x23907ec). */
    void setTint(unsigned char r, unsigned char g, unsigned char b);

private:
    float _width           = 0.0f;             // in points, before any node scale
    unsigned char _tint[3] = {255, 255, 255};  // kept so a re-layout (`setString`) re-applies it
    std::string _fntPath;                      // the parsed font (for setString)
    ax::Texture2D* _tex = nullptr;             // the font's page texture
};
