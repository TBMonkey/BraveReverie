// BattleResultForm -- presentation identity: which layout each page draws, from which tier, in which order.
//
// The client resolves each layout stem through `GameUtils::getResourcePath` and `F_RESOURCE_VERSION_MST_LOCALIZE`
// (`flow.md` §8): one row per resource family, two versions -- sd and hd -- so "which rows" is DATA on the client.
// A form is that choice plus the row switches and the page list; it may name layouts and pages and NOTHING else
// (design/battle_results/architecture.md, invariants I2/I3). The tier is per page because the client resolves
// per resource, never one global version.
#pragma once

#include <string>
#include <vector>

namespace result
{
enum class PageKind
{
    Summary,    // the payout page: gil / EXP / rank / items (+ the beats)
    UnitExp,    // one card per party member; skips itself when nothing was gained
    Challenge,  // the objective list; gated by data
    Material,   // the RETIRED separate loot page -- `MissionResultMaterialScene`, no live route
    UnitGet,    // the RETIRED new-unit reveal -- `MissionResultUnitScene`
};

/** One page of a form: what it is, the layout stem it is built from, and the tier that stem resolves in. */
struct PageSpec
{
    PageKind kind          = PageKind::Summary;
    const char* layoutStem = "";
    const char* tier       = "";
};

struct Form
{
    const char* key       = "";
    const char* frameStem = "";  // the page frame, when the page has one (the summary does)
    const char* frameTier = "";  // where that frame resolves
    std::vector<PageSpec> pages;
    // Row-level switches the two shipped forms differ on (flow.md §8). A form that says false must not
    // expect those rows to exist -- the client's own layout files are the authority.
    bool repeatBadge  = false;
    bool payoutScroll = false;
    bool useItemPopup = false;
};

/** The shipped forms, in order. `sd` is the default: the quality tier the shipped client runs. */
const std::vector<Form>& forms();

/** `sd`, always present -- the tier the client on our device asks for. */
const Form& defaultForm();

/** A form by key, or nullptr. Unknown keys are REPORTED by the caller, never defaulted silently. */
const Form* find(const std::string& key);

/** The name a log line uses for a page kind. */
const char* pageName(PageKind kind);
}  // namespace result