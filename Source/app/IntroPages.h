// IntroPages -- the tester build's opening pages. OUR content, deliberately NOT the client's picture tutorial: the
// client's tutorial pages are pre-rendered art with the copy in the pixels (`tuto3000_*.png`, no text keys -- see
// one such page), so a custom message cannot be dropped into them.
// This is a host-authored overlay shown once per install, before the home screen.
#pragma once

#include "MainScene.h"  // the Axmol umbrella + the AX_PROBE_LINE selector, the convention UiScene.h/Ss5Motion.h use

#include <functional>

namespace intro
{
/** True when the pages have not been shown on this install. `PROBE_INTRO=1` forces them, `PROBE_INTRO=0` suppresses. */
bool shouldShow();

/** Record that they were shown (writes the marker; a no-op when `PROBE_INTRO` explains the choice). */
void markSeen();

/** The overlay over the whole design box. `onDone` fires when the last page is dismissed. */
ax::Node* makePages(std::function<void()> onDone);
}  // namespace intro
