// The AUTHORED title format (D-6) -- a named, swappable shape for the title screen. The FORMAT is ours; the white
// title's CONTENT and PLACEMENT are not: both are the game's own `spritestudio/title_animation/title_animation.ssbp`
// pack, read out of it at build time, so a different layout family moves them instead of keeping a stale constant.
// Where the placement comes from (`docs/notes/ax31_title_composition.md`; `ss5_port.md` §11):
// `SS5PlayerList::addPlayer` 0x1ee6a54 -- the logo pack takes the row's LEFT/TOP EDGE (z=100), the touch pack the
// CENTRE (z=255); the static cover sits at the `ffbe_logo` row's point with `Vec2::ANCHOR_TOP_LEFT`
// (TitleScene::setTitle 0x1e59030..0x1e590a0), and the pack places `ffbe_logo_cover` (`X=320 Y=328 SIZX=640 SIZY=656`
// in `title_logo/anime` frame 0) within it. Ours: this file; the numbers are the pack's.

#pragma once

#include "TitleAnimationData.h"
#include "UiScene.h"

#include <string>
#include <vector>

struct TitleFormat
{
    std::string name;

    // The pack directory: holds the atlas and is where `tools/ss5_bake_motion.py` reads from. The cells
    // are named in `titlepack::kCells` and are NOT cut out into separate files - the atlas is the game's
    // own artifact and a per-cell PNG beside it was a derived copy that could drift from it.
    std::string packDir;

    // The phase-1 cover is a sprite-FRAME from `title.plist` (the client's `createGameSpriteBySpriteFrame` 0x1e590c0),
    // not the pack's `ffbe_logo_cover` cell: the cell has the wordmark knocked out (13.9% transparent) so the streaks
    // shine through, while this frame has the lettering painted in -- using the cell emptied the fade-in's band.
    std::string coverFrame;
    std::string coverRow;

    // The prompt: a motion from the pack, positioned at this layout row's CENTRE.
    // A null motion, or an empty row, means the format draws no prompt.
    std::string promptRow;
    const titlepack::Motion* promptMotion;

    // The logo motion, `title_logo/anime`, at this layout row's TOP-LEFT (the client's `addPlayer` x,y for the logo
    // pack). Not an overlay: it carries `ffbe_logo_cover` (the same 640x656 panel, wordmark cut out) plus the
    // `ffbe_logo` wordmark that fills the hole and two ADD-blend streaks; the panel draws last, masking the streaks.
    std::string logoRow;
    const titlepack::Motion* logoMotion;
};

/** Every format we ship. `white` first - it is the default. */
const std::vector<TitleFormat>& titleFormats();

/** The format named by `PROBE_TITLE_FORMAT`, or the first (white). */
const TitleFormat& titleFormatByName(const std::string& name);

/**
 * PHASE 1 - the client's `TitleScene::setTitle` (0x1e58eb4): the white field and the cover fading in.
 * Nothing else is on screen yet; the buttons, the copyright and the version label do not exist.
 *
 * Returns false, having said why, when it cannot build the cover.
 */
bool buildAuthoredTitleFormat(UiScene* ui);

/**
 * Phase 2, the client's own gate -- call once per frame. `TitleScene::updateEvent` 0x1e5a248 polls the cover's
 * `getNumberOfRunningActions()` while `m_state == 1`, then `loadFiles()` + `setLayout()` (nothing else calls it, so a
 * poll, not a timer); `dt` only REPORTS when it opened (~1.00 s; `screen_ladder.md` measured `t=1.02s`).
 */
void tickAuthoredTitle(float dt);