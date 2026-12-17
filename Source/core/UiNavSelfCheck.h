// UiNavSelfCheck -- headless fixture for the screen-runtime spine: UiSlotHost, UiScreenRouter,
// UiScreenRegistry. Every check is mechanical (children, positions, opacity, action counts, stack depth),
// encoding a claim from docs/design/runtime/README.md -- a wrong spine turns a PASS into a FAIL.
// Run with PROBE_MODE=navcheck; returns the number of failed checks.
#pragma once

int navSelfCheck();
