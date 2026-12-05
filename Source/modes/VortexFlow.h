// VortexFlow -- the Vortex hot path as PLAIN ROWS, for a structure walk against the client.
// Structure, not content: the geometry comes from the shipped layout CSVs (positions, sizes, pitch, the scroll
// area), the rows come from the derived `tools/host/vortex_index.tsv`, and the art is flat rectangles. That is
// deliberate -- the row's own states (lock chains, NEW badge, countdown) are deferred, so a walk compares
// tab order, row pitch, viewport and scroll instead of comparing art.
// Path and rows: docs/design/battle_prep/vortex.md. What is placeholder: docs/SCAFFOLDS.md.

#pragma once

#include "MainScene.h"

#include <functional>

// Builds the walkable vortex chain; it schedules itself and owns its screens. `onExit` is the Back from the
// category screen (the client's GateScene::backScene returns to home, id 100); `onDepart` is the departure
// page's DEPART, which changes scene to the battle.
ax::Node* makeVortexFlow(std::function<void()> onExit = {}, std::function<void()> onDepart = {});
