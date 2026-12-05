#pragma once
// results/BattleResultSave -- the result's ONE write: turn the settled model into the authority's report.
// The model is a VIEW; the authority decides (state/Authority). Two gates keep a screen test from writing a
// save: the model must come from a real mission-end REPLY, and `PROBE_SLOT_DIR` must name the projected slot.

#include "state/Authority.h"

namespace result
{
class Model;

/** Persist this result. Prints why when it refuses; never throws and never half-writes. */
state::Outcome persistResult(const Model& model);

}  // namespace result
