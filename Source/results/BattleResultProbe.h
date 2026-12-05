// BattleResultProbe -- `PROBE_MODE=result`: what a form names, and whether the pack can serve it.
//
// The seam's first observable: a form is a page list plus layout stems plus a tier, and "which vintage" costs
// data. The probe prints every shipped form and resolves each stem against the pack, so a form whose layouts are
// missing says so instead of failing later inside a screen build.
#pragma once

namespace ax
{
class Node;
}

namespace result
{
/** Prints the form table and each stem's pack state. Returns the number of stems that do NOT resolve. */
int runFormProbe();

/** Builds a form's FIRST page into `owner` and reports its row score. `formKey` null = the default form.
 *  The host and the page are process-lifetime (a probe run builds once); returns the rows built. */
int runPageProbe(ax::Node* owner, const char* formKey);
}  // namespace result