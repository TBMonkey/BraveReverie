// ClientText.h -- FFBEWW's text metrics in one place, because they are properties of the GAME's rendering, not of one
// screen; read it before sizing any label against the original.
// Why its own module: the size rule, the face and the rasterisation policy are shared by every screen.
// The size rule, both halves the client's: `TextManager::adjustFontSize` 0x1a32968 (`max(size,6) - 5`, so a requested
// 18 renders at 13), then `sgTagString::autoScaleMaxHeight` 0x19d2dbc steps the size down while the label exceeds the
// cell's own layout-CSV box (`magic_name` 184x22, `magic_text` 184x54). Text also WRAPS ON WORDS
// (`setAutoKaigyouFlg(true)`), which is why axmol must not break inside a word.
// Face and evidence: `docs/analysis/FFBE_UI_COMPOSITION_MODEL.md` §Fonts; `text_rendering.md`. Ours: supersampling.

#pragma once

#include "axmol/axmol.h"

#include <string>

namespace ClientText
{
// The face of the drawn labels on every screen measured: ROBOTO, the reference device's own file, VENDORED at
// `Content/fonts/Roboto-Regular.ttf` (recipe + sha256 in `text_rendering.md` §19). The client opens no font by path;
// `StringLabel::init` 0x1f27f14 ends in `Label::initWithTTF` with the locale default. `PROBE_FONT=<path>` overrides.
const std::string& defaultFontPath();

// `TextManager::adjustFontSize` 0x1a32968: `max(asked, 6) - 5`. The LIST path (`createStringLabelList` and the
// `createCommonBtn` captions) passes every size through it, so a requested 24 DRAWS 19; a generic CSV header row does
// not. One home for the rule -- callers pass what they ASK for.
float drawnSize(float asked);

// SUPERSAMPLING -- the quality lever, and it is OURS, not the client's (user ruling: with the face and sizing now
// evidence-derived, font RASTERISATION may be as good as the host can make it). Labels are created at
// `rasterSize(size)` and scaled by `designScale()`, so glyphs rasterise at 2-3x; `PROBE_SS=1|2|3|4`, default 2.
int supersample();
float rasterSize(float size);
float designScale();

// The client's per-line height in em: `(ascender - descender) / unitsPerEm`, read from the font's own
// `head`/`hhea` tables. 1.172 for Roboto-Regular; 1.000 for the serif FOT-SkipStd-E. Cached; logged once.
float lineHeightEm(const std::string& fontPath);

// That line height for a size in points -- what a LINE of this font occupies in the client's layout.
float lineHeight(const std::string& fontPath, float size);

// The client's step-down rule: start at `asked`, step the size down by 1.0 while the WRAPPED text measures
// taller than `boxH`, where the measure is `lines * lineHeight(font, size)` -- the client's own rule
// (`CustomLabelTTF::createWithFixSize`, 0x1f25ad0). `boxW > 0` wraps the text at that width.
float fitFontSize(const std::string& text, const std::string& fontPath, float asked, float boxH, float boxW = 0.0f);

// Apply the client's metrics to a label that has just been created at `size` -- pass the RASTER size
// (`rasterSize(designSize)`) when supersampling: line height, line spacing and word wrapping.
void applyTo(ax::Label* label, const std::string& fontPath, float size, bool wordWrap = true);

// A label on the shared face: supersampled at `size` design points, scaled by `designScale()`, anchored
// left-middle, with a system-font fallback that is reported ONCE (a probe must not crash on a missing face).
ax::Label* createLabel(const std::string& text, float size, const ax::Color32& colour);

// The name/level blink the companion screens use: hold, then a 0.7 s fade cycle 1 s apart (out-first when the
// caller starts the pair from the out state). A `BitmapNumber` composes glyph sprites, so a caller fades the
// GLYPHS, not the number node -- an `ax::Node` has no opacity.
void runNameLevelFade(ax::Node* node, bool outFirst);

}  // namespace ClientText
