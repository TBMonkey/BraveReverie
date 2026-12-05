#include "results/BattleResultForm.h"

namespace result
{
namespace
{
// Stems are the client's own (`loadFiles`, flow.md §8); tiers are the versions `F_RESOURCE_VERSION_MST_LOCALIZE`
// declares (101/68, 172/135, 273/219). Each page's stem sits in exactly one sd tier, so the tier is forced.
const std::vector<Form> kForms = {
    {"sd",
     "layout/result/layout_result",
     "Ver101_resources_common_pretutorial",
     {
         {PageKind::Summary, "layout/result/layout_result_summary", "Ver101_resources_common_pretutorial"},
         {PageKind::UnitExp, "layout/mission/layout_mission_result_unit_exp", "Ver172_resources_common_tutorial"},
         {PageKind::Challenge, "layout/mission/layout_mission_result_challenge", "Ver172_resources_common_tutorial"},
     },
     true,
     true,
     true},

    {"hd",
     "layout/result/layout_result",
     "Ver219_resources_common",
     {
         {PageKind::Summary, "layout/result/layout_result_summary", "Ver219_resources_common"},
         {PageKind::UnitExp, "layout/mission/layout_mission_result_unit_exp", "Ver135_resources_common_tutorial"},
         {PageKind::Challenge, "layout/mission/layout_mission_result_challenge", "Ver135_resources_common_tutorial"},
     },
     false,
     false,
     false},

    // The RETIRED design (flow.md §7.3): the SET of pages, not its order (the chain is conditional). The unit
    // reveal's stems are unread -- `loadFiles` is a `ret` -- so they stay empty rather than guessed.
    {"legacy",
     "layout/mission/layout_mission_result",
     "Ver172_resources_common_tutorial",
     {
         {PageKind::Summary, "layout/mission/layout_mission_result_main", "Ver172_resources_common_tutorial"},
         {PageKind::UnitExp, "layout/mission/layout_mission_result_unit_exp", "Ver172_resources_common_tutorial"},
         {PageKind::UnitGet, "", ""},
         {PageKind::Material, "layout/mission/layout_mission_result_reward", "Ver172_resources_common_tutorial"},
         {PageKind::Challenge, "layout/mission/layout_mission_result_challenge", "Ver172_resources_common_tutorial"},
     },
     false,
     false,
     false},
};
}  // namespace

const std::vector<Form>& forms()
{
    return kForms;
}

const Form& defaultForm()
{
    return kForms.front();
}

const Form* find(const std::string& key)
{
    for (const Form& f : kForms)
    {
        if (key == f.key)
            return &f;
    }
    return nullptr;
}

const char* pageName(PageKind kind)
{
    switch (kind)
    {
    case PageKind::Summary:
        return "summary";
    case PageKind::UnitExp:
        return "unit-exp";
    case PageKind::Challenge:
        return "challenge";
    case PageKind::Material:
        return "material";
    case PageKind::UnitGet:
        return "unit-get";
    }
    return "?";
}
}  // namespace result