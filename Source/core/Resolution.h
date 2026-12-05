// Resolution.h -- the host's resolution model, as two queries the screens ask; split out of MainScene.cpp so a
// screen module never reaches into the router for them. The DEFINITIONS still live in MainScene.cpp's resolution
// section and move into a `ProbeResolution.cpp` when that section is extracted.
// Three axes, not one: DESIGN 640x1136 (`AppDelegate::initResolution` 0x1ad68b0 -> the table at 0x2f3bcc8), FRAME
// 720x1344 (the letterbox lives here), LAYOUT the `_640x960`/`_640x1024`/`_640x1136` suffix (`getLayoutCsvFileName`
// 0x1e869f8, a byte table at 0x2f5dcd8 indexed value-3: 33/3 => 1136, 9 => 1024, else 960). A 16:9 frame asks 1136.
// The trap: 0x2f3b9a0 is ALSO a table indexed `ratio - 150` and it is the `ASPECT_*` STRING table -- wiring link 2 to
// it makes 1136 unreachable. Read `resolution.md` before a size, `FFBE_UI_COMPOSITION_MODEL.md` before placing.

#pragma once

#include <string>

/** The design height for this run, in design px. Equals the chosen layout file's height. */
float probeResH();

/**
 * The design width for this run, in design px. The pair is only meaningful together: every screen centres on
 * `width / 2` in the same space `probeResH()` measures vertically.
 */
float probeResW();

/**
 * The layout file for a screen, with the CLIENT'S OWN suffix choice: `<stem>` + the bucket-selected size + `.csv`.
 * THIS is the one place a size family is decided (D-5); the bucket is the client's (`g_titleLayoutSize`), falling back
 * to `_640x960`. NOT the `_resolution_NNN` ROW family (tops out at 1024) -- see `HomeScene.cpp`'s variantSuffix.
 */
std::string layoutFamilyCsv(const std::string& dir, const std::string& stem);

// The client's content band starts this far below the display top. NOT a design value and NOT the platform's
// status bar: `STATUS_BAR_HEIGHT` is a compiled-in `.data` int at 0x39800d0 (36 in this build), and
// `GameLayer::setDefaultLayerOffset` places every ordinary layer down by half the letterbox plus this.
inline float contentTopInset()
{
    // 0x39800d0: `STATUS_BAR_HEIGHT`, a compiled-in `.data` int (36; 56 or 24 only above aspect 216).
    // Unused: no capture confirms it shifts our render, and the band that motivated it was a stale camera. See
    // layout_gotchas.md §0 -- do not wire it in without that evidence.

    return 36.0f;
}
