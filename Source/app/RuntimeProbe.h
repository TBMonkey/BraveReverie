// RuntimeProbe -- the slot rack and the transition runner, driven as one deterministic sequence.
// `PROBE_MODE=runtime`. The observable is the log, not a picture: a slot dump at every change, so the run
// proves the two rules the client's own teardown encodes -- slot 1 survives a change, and the 2..99 band is
// emptied -- without anyone having to judge a render.
// What the numbers are NOT: recovered. They are placeholders (docs/SCAFFOLDS.md).

#pragma once

#include "MainScene.h"

// Builds the probe node; it schedules itself and runs on its own clock.
ax::Node* makeRuntimeProbe();
