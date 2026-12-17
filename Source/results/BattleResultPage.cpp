#include "results/BattleResultPage.h"

#include "core/Log.h"
#include "fx/UiEffectLayer.h"
#include "QuestResultAnimationData.h"
#include "Ss5Motion.h"
#include "Ss5Runtime.h"
#include "results/BattleResultReply.h"

#include <algorithm>
#include <cstdio>

#include "Resolution.h"
#include "BitmapNumber.h"
#include "ClientText.h"
#include "HostData.h"
#include "UiScrollList.h"
#include "UnitDisplay.h"
#include "UnitView.h"
#include "SharedChrome.h"
#include "core/UiChrome.h"
#include "UiCommons.h"
#include "UiScene.h"
#include "core/UiPlacement.h"  // layout:: value types (the loot list's layout-space Spec)
#include "axmol/ui/Scale9Sprite.h"
#include "res/ResourceProvider.h"

namespace result
{
namespace
{
// One literal for the window art directory: the scroll bar's seven `scroll_*` PNGs live here, and the client names
// them from `ScrollBar::setLayout` as `image/ui/window/scroll_*.png`.
const char kWindowDir[] = "cpk_extract/common_lang/resources/Ver101_resources_common_pretutorial/image/ui/window";

// The SS5 pack the challenge stars live in (the same sheet as the level-up motions, its own anime packs).
const std::string& challengePack()
{
    static const std::string dir =
        res::dir("cpk_extract/en/resources/Ver162_resources_tutorial/spritestudio/quest_result_animation");
    return dir;
}
}  // namespace

void swapWithFade(ax::Node* owner, std::function<void()> swap, float seconds)
{
    if (owner == nullptr || !swap)
        return;
    auto* scrim = ax::LayerColor::create(ax::Color32(0, 0, 0, 0), probeResW(), probeResH());
    scrim->setOpacity(0);
    owner->addChild(scrim, 9000);
    std::printf("RESULT: fade out (%.2fs) -> swap -> fade in\n", seconds);
    scrim->runAction(ax::Sequence::create(ax::FadeTo::create(seconds, 255),
                                          ax::CallFunc::create([swap = std::move(swap)] {
        std::printf("RESULT: fade mid -- swapping pages\n");
        swap();
    }),
                                          ax::FadeTo::create(seconds, 0), ax::RemoveSelf::create(), nullptr));
}

namespace
{
ax::Sprite* createPlate(UiSlotHost& host, const char* frame, layout::LayoutPoint topLeft);
// Result page bands: 0 ground, 1 page, 101/102 sub-header, 103 gradation (104/106 are chrome singleton slots).
void clearPageSlots(UiSlotHost& host)
{
    host.clearSlot(0);
    host.clearSlot(1);
    host.clearSlot(UiSlotHost::kSubHeaderSlot);
    host.clearSlot(UiSlotHost::kSubHeaderSlot + 1);
    host.clearSlot(103);
}
// `ResultBaseScene::initSubHeader` 0x243e968 + `setLayoutDamageBtn` 0x24404a8, defined below the page builders.
void buildResultChrome(UiSlotHost& host, UiScene* page, const char* tag, float bannerY, float subOffset);
// The base result layout's three `*_btn_offset` rows, as their own scene (the objective page has no footer rows).
UiScene* makeResultFooterRows();
// The client's nine-slice (`GraphicUtils::drawSpriteRect`): defined below, used by `Page::build` for the page frame.
void nineSlice(ax::Node* parent,
               layout::LayoutFrame frame,
               const layout::LayoutRect& r,
               const std::string& dir,
               const char* base,
               const char* lt,
               const char* rt,
               const char* lb,
               const char* rb,
               const char* top,
               const char* bottom,
               const char* left,
               const char* right);
// The summary's rows, in the order the layout files declare them: 17 in the sd body, 10 in hd. Asking for all of
// them counts the form's own difference; a row that does not exist is reported, never guessed (`UiScene` contract).
const char* const kSummaryRows[] = {
    "result_summary_bg",
    "result_summary_clip_area",
    "result_summary_point_bg",
    "result_summary_point_title_bg",
    "result_summary_point_title_text",
    "result_summary_repeat_bg",
    "result_summary_repeat_img",
    "result_summary_repeat_info",
    "result_summary_repeat_text",
    "result_summary_scrl_area",
    "result_summary_scrl_bar",
    "result_summary_item_bg",
    "result_summary_item_title_bg",
    "result_summary_item_title_text",
    "result_summary_item_clip_area",
    "result_summary_item_scrl_area",
    "result_summary_item_scrl_bar",
};
}  // namespace

Page::Page(const Model& model, const Form& form, PageKind kind) : _model(model), _form(form), _kind(kind) {}

Page::~Page()
{
    delete _topLight;
    _topLight = nullptr;
    for (UnitCard* card : _cards)
        delete card;
    _cards.clear();
    if (_page != nullptr)
        _page->removeFromParent();
}

void Page::resolveStem(std::vector<std::string>& out, const char* stem, const char* tier)
{
    if (stem == nullptr || stem[0] == '\0' || tier == nullptr || tier[0] == '\0')
        return;
    // `loadFiles` opens a small set per page, and the members are DIFFERENT rows: the design-height frame carries
    // the anchors (unit EXP: 9 rows), the plain body the content (50). ONE size variant: the client picks a bucket.
    const std::string prefix = std::string("cpk_extract/common_lang/resources/") + tier + "/" + stem;
    const int heights[]      = {static_cast<int>(probeResH()), 1136, 1024, 960};
    for (int height : heights)
    {
        const std::string logical = prefix + "_640x" + std::to_string(height) + ".csv";
        if (res::Provider::instance().exists(logical))
        {
            out.push_back(res::path(logical));
            break;
        }
    }
    const std::string body =
        prefix + ".csv";  // dir-site-exempt: a LOGICAL prefix, checked by res::Provider::exists below
    if (res::Provider::instance().exists(body))
        out.push_back(res::path(body));
}

void Page::build(UiSlotHost& host)
{
    clearPageSlots(host);  // replace the previous result page's bands; unrelated/persistent slots survive
    if (_kind == PageKind::Summary)
        buildSummary(host);
    else if (_kind == PageKind::UnitExp)
        buildUnitExp(host);
    else if (_kind == PageKind::Challenge)
        buildChallenge(host);
    else
    {
        std::printf("RESULT: page '%s' is declared by form %s but not built yet\n", pageName(_kind), _form.key);
        return;
    }
    buildGradation(host);
}

void Page::teardown(UiSlotHost& host)
{
    if (_page != nullptr)
    {
        _page->unschedule("cardmachine");
        _page->unschedule("challengemachine");
        _page->removeFromParent();
        _page = nullptr;
    }
    delete _topLight;
    _topLight = nullptr;
    for (UnitCard* card : _cards)
        delete card;
    _cards.clear();
    for (auto* player : _challengeFx)
        if (player != nullptr)
            player->removeFromParent();
    _challengeFx.clear();
    _compClips.clear();
    _plateScene = nullptr;
    _lvupParent = nullptr;
    _nextBtn    = nullptr;
    clearPageSlots(host);
}

void Page::setInputEnabled(bool on)
{
    if (_page != nullptr)
        _page->setInputEnabled(on);
}

// `ResultBaseScene::initialize` 0x243e844 -> setGradation(103) 0x2440230: addAnime("UI_bg_home_filter.bmb", layer 103,
// x = screenW/2, y = 270.0 [UI y-down -> effect H - 270], z = 1). Field scale 1136/min(W,H) (BT-028).
void Page::buildGradation(UiSlotHost& host)
{
    if (_topLight != nullptr)
        return;
    const float W         = probeResW();
    const float H         = probeResH();
    const float scale     = 1136.0f / std::min(W, H);
    const std::string log = "fx/uieffect/UI_bg_home_filter.efkefc";
    _topLight             = fx::UiEffectLayer::create(log, host.slot(103), {W * 0.5f, H - 270.0f}, scale, {W, H});
    if (_topLight == nullptr)
        std::printf("RESULT: top light could not be created (%s)\n", log.c_str());
}

// The objective report-out (`MissionResultChallengeScene`): the page frame, the subtitle, one 128 px row per
// objective, the achieved state from the reply, and the Next that ends the sequence.
void Page::buildChallenge(UiSlotHost& host)
{
    const ax::Vec2 win = {probeResW(), probeResH()};
    if (!drawCommonGround(host, win))
        host.slot(1)->addChild(ax::LayerColor::create(ax::Color32(18, 22, 38, 255), win.x, win.y));
    host.chrome().slideOutHeader();
    host.chrome().ensureFooter();
    host.chrome().slideInFooter();

    const PageSpec* spec = nullptr;
    for (const PageSpec& page : _form.pages)
        if (page.kind == _kind)
            spec = &page;
    if (spec == nullptr)
        return;
    std::vector<std::string> frames;
    resolveStem(frames, spec->layoutStem, spec->tier);
    if (frames.empty())
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("RESULT: challenge layout unresolved ('%s')", spec->layoutStem),
                   {{"logical", spec->layoutStem}, {"kind", "file"}});
        return;
    }
    const std::string dir     = frames[0].substr(0, frames[0].find_last_of('/') + 1);
    const std::string listCsv = res::file(dir, "layout_mission_result_challenge_list.csv");
    const std::string itemCsv = res::file(dir, "layout_mission_result_challenge_list_item.csv");
    const std::string subCsv  = res::file(dir, "layout_mission_result_challenge_subtitle.csv");
    const std::string nextCsv = res::file(dir, "layout_mission_result_challenge_btn_next.csv");

    UiLayoutConfig cfg;
    cfg.tag      = "RESULT_CHALLENGE";
    cfg.fontPath = ClientText::defaultFontPath();
    cfg.designH  = probeResH();
    // `itemCsv` is the ROW template (a band painted a second inert row under the banner). `nextCsv` is the LEGACY
    // beige Next the client no longer shows -- the shared footer's Next replaces it, and it doubled under it.
    cfg.csvs      = {frames[0], listCsv, subCsv};
    cfg.assetDirs = {
        dir, res::dir("cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/image/ui/quest") + "/",
        res::dir("cpk_extract/apk/common/image/ui/common") + "/",
        res::dir("cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/image/icon") + "/",
        res::dir("cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/image/ui/item") + "/"};
    // The panel/row frames live in the quest sheets (`result_bg`, `quest_missionplate`, the stars, the subtitle);
    // the Next is a common-UI button. Without these the rows draw as empty boxes.
    cfg.atlases  = {{"common.plist", "common.png"},        {"common2.plist", "common2.png"},
                    {"common3.plist", "common3.png"},      {"quest.plist", "quest.png"},
                    {"quest3.plist", "quest3.png"},        {"quest_ext2.plist", "quest_ext2.png"},
                    {"quest_full.plist", "quest_full.png"}};
    cfg.sections = {{listCsv, "mission_result_challenge_list_offset"},
                    {subCsv, "mission_result_challenge_subtitle_offset"}};
    cfg.hidden   = {"sample", "mission_result_challenge_mission_name_frame",
                    "mission_result_challenge_mission_name_label", "mission_result_challenge_star_l_on",
                    "mission_result_challenge_comp_effect", "mission_result_challenge_btn_next_on",
                    // ANCHORS, not art: `item_first_offset` is where the client puts row 0 (`setLayout`), and drawn
                    // as a static row it paints a second plate at the top of the panel.
                    "mission_result_challenge_item_first_offset"};
    // The subtitle is the `MISSION` key ("Missions"), and the two section labels are the reward headings the client
    // passes to `createStringLabelList` -- a row with no text drawn the widget name instead.
    cfg.texts = {
        {"mission_result_challenge_subtitle_label", uiTextOr("MISSION", "Missions")},
        {"mission_result_challenge_label_first", uiTextOr("MISSION_REWARD_FIRST_CLEAR", "Initial Completion Reward")},
        {"mission_result_challenge_label", uiTextOr("MISSION_REWARD_ACHIEVED", "Achievement Reward")},
        {"mission_result_challenge_mail_info", uiTextOr("CHL_REWARD_DESC", "")}};
    // `createStringLabelList` DRAWS the requested size - 5 (`TextManager::adjustFontSize`): subtitle 20 -> 15,
    // section labels 24 -> 19, row detail 26 -> 21, reward 24 -> 19.
    cfg.listPathRows = {"mission_result_challenge_subtitle_label", "mission_result_challenge_label_first",
                        "mission_result_challenge_label", "mission_result_challenge_mail_info"};
    // `setBaseAlign` 5 on every page label: the text is centred on the row's mid-x. Without the spec it hangs from
    // the row's LEFT edge, which drew "Missions" and both section headings left-aligned.
    for (const char* centred : {"mission_result_challenge_subtitle_label", "mission_result_challenge_label_first",
                                "mission_result_challenge_label", "mission_result_challenge_mail_info"})
    {
        UiLayoutConfig::LabelSpec sp;
        sp.ax                   = 0.5f;
        sp.ay                   = 0.5f;
        sp.align                = 5;
        cfg.labelSpecs[centred] = sp;
    }
    _page = UiScene::create(cfg);
    if (_page == nullptr)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing", "RESULT: challenge page unresolved",
                   {{"logical", frames[0]}, {"kind", "file"}});
        return;
    }
    // The reward icon's rarity frame atlas: loaded by its RESOLVED directory (the file-name form goes through
    // FileUtils' search paths, which do not carry this pack's `ui/item` dir).
    const std::string itemDir =
        res::dir("cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/image/ui/item") + "/";
    // `addSpriteFramesWithFile` AXASSERTs on an empty path (`PlistSpriteSheetLoader.cpp:47`), so a missing sheet must
    // be skipped, not passed through: the empty return is not the old non-existent-path string.
    if (const std::string sheet = res::file(itemDir, "item_frame.plist"); !sheet.empty())
        ax::SpriteFrameCache::getInstance()->addSpriteFramesWithFile(sheet);
    _page->setPosition({0.0f, 0.0f});
    host.slot(1)->addChild(_page);
    // The effect layer is the page's PARENT (the client's layer 5), the same one the unit-EXP cards spawn onto.
    _lvupParent = host.slot(1)->getParent();
    // `initSubHeader` 0x243e968 builds the RESULT plate on EVERY result page and `setLayoutDamageBtn` puts the
    // Damage Details button on its y -- the same shared chrome the summary and unit-EXP pages call.
    _bannerY = 24.0f;
    buildResultChrome(host, _page, "RESULT_CHALLENGE_SUB", _bannerY, -151.0f);
    _page->setRowFrame("mission_result_challenge_list", "result_bg.png");
    _page->setRowFrame("mission_result_challenge_subtitle", "result_subtitle.png");
    // The page's own `..._btn_next` row is the LEGACY beige button; the client shows the shared result footer
    // (Repeat / Next / Helper, `commonR_btnM_bg-blue-off.png`) -- rows in the base `layout_result` CSV.
    if (UiScene* footRows = makeResultFooterRows())
    {
        // The offset rows are ANCHORS: drawn, they paint the same blue art over our captioned buttons.
        for (const char* row : {"result_rematch_btn_offset", "result_next_btn_offset", "result_helper_btn_offset"})
            footRows->setRowVisible(row, false);
        footRows->setPosition({0.0f, 0.0f});
        _page->addChild(footRows, 4);
        buildFooterButtons(*footRows, /*companionLine=*/true);
    }
    // The rows: the client's item offset (250) and the item's own 128 px height. Four objectives fit the panel
    // (250..762 inside 214..889), so the list is drawn whole; the scroll machinery is not needed for this pass.
    const std::vector<Challenge>& rows = _model.challenges();
    std::printf(
        "RESULT: challenge page '%s': %zu row(s), %d achieved now, %d before\n", spec->layoutStem, rows.size(),
        static_cast<int>(std::count_if(rows.begin(), rows.end(), [](const Challenge& c) { return c.achievedNow; })),
        static_cast<int>(std::count_if(rows.begin(), rows.end(), [](const Challenge& c) { return c.achievedBefore; })));
    // `ResultChallengeScene::getStarOffsetY` 0x2446664: the item anchor is (0,250) -- the FIRST-CLEAR row (seq 0)
    // goes there, achievement rows start at 430 with pitch 0x98 = 152; headers at 224 and 382 in the list.
    int achieved = 0;
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        const Challenge& c = rows[i];
        UiLayoutConfig rcfg;
        rcfg.tag       = "RESULT_CHALLENGE_ROW";
        rcfg.fontPath  = ClientText::defaultFontPath();
        rcfg.designH   = probeResH();
        rcfg.csvs      = {itemCsv};
        rcfg.assetDirs = cfg.assetDirs;
        // The reward is `kind:id:count`; kind 50 is lapis, whose icon is a plain file the challenge rows share.
        std::string rewardLabel;
        int kind = 0, count = 0;
        if (std::sscanf(c.reward.c_str(), "%d:%*d:%d", &kind, &count) == 2 && count > 0)
            rewardLabel = (kind == 50 ? std::string("Lapis") : std::string("Item")) + " x" + std::to_string(count);
        rcfg.texts = {{"mission_result_challenge_detail", c.text}, {"mission_result_challenge_item_name", rewardLabel}};
        rcfg.listPathRows = {"mission_result_challenge_detail", "mission_result_challenge_item_name"};
        // `setBaseAlign`: 4 = left + v-centre (the objective's name), 6 = right + v-centre (the reward line).
        {
            UiLayoutConfig::LabelSpec left;
            left.ax                                            = 0.0f;
            left.ay                                            = 0.5f;
            left.align                                         = 4;
            rcfg.labelSpecs["mission_result_challenge_detail"] = left;
            UiLayoutConfig::LabelSpec right;
            right.ax                                              = 1.0f;
            right.ay                                              = 0.5f;
            right.align                                           = 6;
            rcfg.labelSpecs["mission_result_challenge_item_name"] = right;
        }
        // `setLayout(int,int,int)` 0x238a500 never builds these; only the remaster variant's `setRmLayout` 0x238b39c
        // does. `provisional_announce` is its red "in progress" plate and was showing on this page.
        rcfg.hidden = {"mission_result_challenge_provisional_announce", "mission_result_challenge_mission_name_frame",
                       "mission_result_challenge_mission_name_label"};
        // The stamps sit ABOVE the reward icon's frame: CSV rows default to z 0 and the frame/icon are added at 4/5.
        rcfg.zRows["mission_result_challenge_cmpd"]             = 6;
        rcfg.zRows["mission_result_challenge_provisional_cmpd"] = 6;
        UiScene* row                                            = UiScene::create(rcfg);
        if (row == nullptr)
            continue;
        const float rowY = c.seq == 0 ? 250.0f : 430.0f + 152.0f * static_cast<float>(achieved++);
        layout::placeNodeAnchor(row, _page->frame(), {0.0f, rowY}, {0.0f, 1.0f});
        row->setName("challenge_row_" + std::to_string(i));
        _page->addChild(row, 2);
        row->setRowFrame("mission_result_challenge_frame", "quest_missionplate.png");
        row->setRowFrame("mission_result_challenge_frame_clear", "quest_missionplate_clear.png");
        row->setRowFrame("mission_result_challenge_star_off", "quest_missionstar_frame.png");
        row->setRowFrame("mission_result_challenge_star_on", "quest_missionstar.png");
        row->setRowFrame("mission_result_challenge_star_provisional_on", "quest_missionstar_silver.png");
        row->setRowFrame("mission_result_challenge_cmpd", "quest_mission_cleared.png");
        row->setRowFrame("mission_result_challenge_provisional_cmpd", "quest_mission_achieving.png");
        // `ChallengeAchieveObj::setLayout` 0x238a500: a cleared row swaps to `frame_clear`; the star keeps its
        // three states (gold this run, silver already earned, the empty frame otherwise).
        const bool cleared = c.achievedNow || c.achievedBefore;
        row->setRowVisible("mission_result_challenge_frame", !cleared);
        row->setRowVisible("mission_result_challenge_frame_clear", cleared);
        row->setRowVisible("mission_result_challenge_star_on", c.achievedNow);
        row->setRowVisible("mission_result_challenge_star_provisional_on", c.achievedBefore && !c.achievedNow);
        row->setRowVisible("mission_result_challenge_star_off", !c.achievedNow && !c.achievedBefore);
        row->setRowVisible("mission_result_challenge_cmpd", c.achievedNow);
        row->setRowVisible("mission_result_challenge_provisional_cmpd", c.achievedBefore && !c.achievedNow);
        row->setRowVisible("mission_result_challenge_provisional_announce", false);
        // The rarity frame: `getItemFrameImageName` 0x19d6bf4 returns `item_frame_6.png` outside ranks 0x14..0x17,
        // the default for our `kind:id:count` row (no MST rank). On the icon's 72x72 rect, behind the icon.
        if (const auto ir = row->resolveRowRect("mission_result_challenge_item_icon", {72.0f, 72.0f}))
        {
            if (auto* frame = ax::Sprite::createWithSpriteFrameName("item_frame_6.png"))
            {
                layout::placeNode(frame, row->frame(), ir->topLeft(), {ir->w, ir->h}, {0.0f, 0.0f});
                const ax::Size n = frame->getContentSize();
                if (n.width > 0 && n.height > 0)
                    frame->setScale(ir->w / n.width, ir->h / n.height);
                row->addChild(frame, 4);
                std::printf("RESULT: reward frame 'item_frame_6.png' %.0fx%.0f at (%.0f,%.0f)\n", ir->w, ir->h, ir->x,
                            ir->y);
            }
            else if (logx::once("item_frame_6.png"))
                logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                           "RESULT: reward frame 'item_frame_6.png' MISSING from the frame cache",
                           {{"logical", "item_frame_6.png"}, {"kind", "sprite_frame"}});
        }
        // The lapis icon is a plain file (the challenge rows' own reward art); other kinds draw no icon this pass.
        if (kind == 50)
            if (auto* icon = ax::Sprite::create(
                    res::path("cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/image/icon/"
                              "icon_lapis.png")))
                if (const auto ir = row->resolveRowRect("mission_result_challenge_item_icon", {72.0f, 72.0f}))
                {
                    layout::placeNode(icon, row->frame(), ir->topLeft(), {ir->w, ir->h}, {0.0f, 0.0f});
                    const ax::Size n = icon->getContentSize();
                    if (n.width > 0 && n.height > 0)
                        icon->setScale(ir->w / n.width, ir->h / n.height);
                    row->addChild(icon, 5);
                }
        row->setRowVisible("mission_result_challenge_item_icon", false);
        std::printf("RESULT:   objective %d '%s' now=%d before=%d\n", c.id, c.text.c_str(), c.achievedNow ? 1 : 0,
                    c.achievedBefore ? 1 : 0);
        collect(row);
    }
    // The beat: `updateEvent` 0x2445058 starts at state 1 (the fade-in is the build here).
    _challengeState = 1;
    if (_page != nullptr)
        _page->schedule([this](float dt) {
            _tickDt = dt;
            pageUpdate();
        }, 0.0f, AX_REPEAT_FOREVER, 0.0f, "challengemachine");
}

bool Page::challengeStarAnchor(int index, ax::Vec2& out) const
{
    if (_page == nullptr || _lvupParent == nullptr)
        return false;
    auto* row   = _page->getChildByName("challenge_row_" + std::to_string(index));
    auto* scene = dynamic_cast<UiScene*>(row);
    const auto star =
        scene != nullptr ? scene->resolveRowRect("mission_result_challenge_star_on", {0.0f, 0.0f}) : std::nullopt;
    if (!star.has_value())
        return false;
    // `ResultChallengeScene::setLayoutAchievedEffect` 0x2445ff0 puts the star player at `star_on.getX(), getY()` --
    // the rect's TOP-LEFT, not its centre: the pack's root part is (+48,-48), which lands the cell centre on the rect.
    const ax::Vec2 topLeft = layout::toScenePoint(star->topLeft(), scene->frame());
    out                    = _lvupParent->convertToNodeSpace(row->convertToWorldSpace(topLeft));
    return true;
}

// `ResultChallengeScene::updateEvent` 0x2445058, states 1..4: one star per just-completed row (0.5 s stagger), the
// `isFinishedAcheivedEffect` gate, then 3/4. States 5/6 are the Next button's path.
void Page::challengeUpdate()
{
    if (_page == nullptr)
        return;
    // The runtime clips' clock: `Clip::create` unschedules the player so no consumer runs on the wall clock by
    // accident, so the page ticks them here with the scheduler's real delta (the stars are still the baked path).
    for (auto& clip : _compClips)
        clip->advance(_tickDt);
    std::erase_if(_compClips, [](const ax::RefPtr<ss5::Clip>& c) { return c->finished(); });
    if (_challengeState == 1)
    {
        _challengeState = 2;
        int started     = 0;
        for (std::size_t i = 0; i < _model.challenges().size(); ++i)
        {
            if (!_model.challenges()[i].achievedNow)
                continue;
            const int index   = static_cast<int>(i);
            const float delay = 0.5f * static_cast<float>(started);
            ++started;
            _page->runAction(ax::Sequence::create(ax::DelayTime::create(delay), ax::CallFunc::create([this, index] {
                // The star sits at the row's own star rect, on the effect layer (the client's layer 5).
                ax::Vec2 at;
                if (_lvupParent == nullptr || !challengeStarAnchor(index, at))
                    return;
                auto* player =
                    Ss5MotionT<qresult::Motion>::create(&qresult::kquest_missionstar_anime, challengePack(), 1);
                if (player == nullptr)
                {
                    std::printf("RESULT: challenge star %d motion COULD NOT be built\n", index);
                    return;
                }
                player->setPosition(at);
                _lvupParent->addChild(player, 1000);
                _challengeFx.push_back(player);
                std::printf("RESULT: challenge star %d '%s' at (%.0f,%.0f) on the effect layer\n", index,
                            "quest_missionstar/anime", player->getPosition().x, player->getPosition().y);
            }),
                                                  nullptr));
        }
        _challengeExpected = started;
        std::printf("RESULT: challenge beat: %d just-completed row(s), stars staggered 0.5 s\n", started);
        if (started == 0)
            _challengeState = 4;  // the client's count < 1 -> state 4
        return;
    }
    if (_challengeState == 2)
    {
        // `getEffectFinishedAllFlg` 0x24465e4: every created player has played its span; before a stagger fires
        // the player does not exist yet, so the count is part of the gate.
        bool all = static_cast<int>(_challengeFx.size()) == _challengeExpected;
        for (auto* player : _challengeFx)
            if (player != nullptr && !player->wrappedOnce())
                all = false;
        if (!all)
            return;
        // `isChallengeJustCompleted` 0x244655c: at least one row just completed.
        bool just = false;
        for (const Challenge& c : _model.challenges())
            if (c.achievedNow)
                just = true;
        _challengeState = just ? 3 : 4;
        return;
    }
    if (_challengeState == 3)
    {
        // `ChallengeAchieveObj::startCompleteEffect` 0x0238bf68 plays `quest_missionstar_comp` ONCE PER ACHIEVED ROW
        // at that row's star anchor; the table cannot carry the motion, so the runtime plays it (the one player).
        int made = 0;
        if (_lvupParent != nullptr)
            for (std::size_t i = 0; i < _model.challenges().size(); ++i)
            {
                if (!_model.challenges()[i].achievedNow)
                    continue;
                // `setLayoutCompleteEffect` 0x24461a4 plays the comp ONCE PER ROW at the star's top-left anchor; its
                // list-centre sibling is `rb_board_complete/anime`, absent from the corpus, so nothing is built there.
                ax::Vec2 atParent;
                if (!challengeStarAnchor(static_cast<int>(i), atParent))
                    continue;
                ax::RefPtr<ss5::Clip> clip(ss5::Clip::create(
                    "cpk_extract/en/resources/Ver162_resources_tutorial/spritestudio/quest_result_animation",
                    "quest_result_animation.ssbp", "quest_missionstar_comp/anime", 1));
                if (clip == nullptr)
                    continue;
                clip->node()->setPosition(atParent);
                clip->node()->setLocalZOrder(1000);
                _lvupParent->addChild(clip->node(), 1000);
                // Hide on the end; the RELEASE happens in challengeUpdate, never here: this callback runs inside
                // Player::update, so removing the node frees the player under its own stack frame.
                clip->setEndCallback([node = clip->node()] { node->setVisible(false); });
                _compClips.push_back(clip);
                ++made;
            }
        std::printf("RESULT: challenge completion effect x%d via the runtime ('quest_missionstar_comp/anime')\n", made);
        _challengeState = 4;
        return;
    }
}

// The unit-EXP page: the shared chrome + the frame's rows (title, sub-title, list clip/scroll, Next). The per-unit
// CARD body is `layout_mission_result_unit_exp.csv` -- not built yet, and the log says so rather than looking done.
void Page::buildUnitExp(UiSlotHost& host)
{
    // Page::build cleared the result bands; this page drops the rank/NRG strip with the previous scene.
    // FIRST-WINS cache: register the REAL TYPE plate before `unit_full.plist`'s transcription takes the name.
    if (const std::string ueDir = res::dir("cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/unit");
        !ueDir.empty())
        if (const std::string plist = res::file(ueDir, "unit_ext2.plist"), png = res::file(ueDir, "unit_ext2.png");
            !plist.empty() && !png.empty())
            ax::SpriteFrameCache::getInstance()->addSpriteFramesWithFile(plist, png);
    const ax::Vec2 win = {probeResW(), probeResH()};
    if (!drawCommonGround(host, win))
        host.slot(1)->addChild(ax::LayerColor::create(ax::Color32(18, 22, 38, 255), win.x, win.y));
    // NO top bar on this page: the emulator shows the RESULT sub-header at the very top with the damage
    // button, and none of the rank/NRG/gold/lapis strip. The footer chrome stays (shared chrome band).
    host.chrome().slideOutHeader();
    host.chrome().ensureFooter();
    host.chrome().slideInFooter();

    const PageSpec* spec = nullptr;
    for (const PageSpec& page : _form.pages)
        if (page.kind == _kind)
            spec = &page;
    if (spec == nullptr)
        return;
    std::vector<std::string> frames, bodies;
    resolveStem(frames, spec->layoutStem, spec->tier);
    // The FIRST file is the design-height FRAME (the offsets list); the second is the CARD body, which is drawn per
    // unit below -- left in `cfg.csvs` it paints its 48 template rows as placeholders over the whole screen.
    if (frames.size() > 1)
        frames.resize(1);
    if (frames.empty())
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("RESULT: unit-EXP layout unresolved ('%s')", spec->layoutStem),
                   {{"logical", spec->layoutStem}, {"kind", "file"}});
        return;
    }
    for (UnitCard* old : _cards)
        delete old;
    _cards.clear();  // a rebuild must not stack a second card list on the first
    _pageState     = 0;
    _pagePhase     = 0;
    _pagePending   = 0;
    _skipRequested = false;
    UiLayoutConfig cfg;
    cfg.tag      = "RESULT_UNITEXP";
    cfg.fontPath = ClientText::defaultFontPath();
    cfg.designH  = probeResH();
    cfg.csvs     = frames;
    // The scene's own listener binds only when interactive (`UiScene.cpp:1351`); the page takes the any-touch box.
    cfg.interactive = true;
    // `quest_full`/`unit_full` are the FULL sheets transcribed from the Godot import; the TYPE plate's real frame
    // is registered before this pass because the cache is FIRST-WINS.
    cfg.atlases = {
        {"unit_ext2.plist", "unit_ext2.png"},
        {"common.plist", "common.png"},
        {"common2.plist", "common2.png"},
        {"common3.plist", "common3.png"},
        {"quest_full.plist", "quest_full.png"},
        {"unit_full.plist", "unit_full.png"},
        // `ResultBaseScene::loadFiles` 0x243e2ac loads this sheet for EVERY result page; the card's
        // pedestal frames (`unit_charastand_rareN_small.png`) live only here.
        {"unit_charastand.plist", "unit_charastand.png"},
        // `getItemFrameImageName(0x16,0)` = `item_frame_4.png` (0x19d6bf4): the learn chip's icon frame.
        {"item_frame.plist", "item_frame.png"},
    };
    const std::string ueQuestDir =
        res::dir("cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/image/ui/quest") + "/";
    const std::string ueUnitDir =
        res::dir("cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/image/ui/unit") + "/";
    const std::string ueItemDir =
        res::dir("cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/image/ui/item") + "/";
    cfg.assetDirs = {res::dir("cpk_extract/apk/common/image/ui/common") + "/", ueQuestDir, ueUnitDir, ueItemDir,
                     res::dir("cpk_extract/en/series/Ver59_series1") + "/"};
    _page         = UiScene::create(cfg);
    if (_page == nullptr)
    {
        std::printf("RESULT: unit-EXP UiScene build FAILED\n");
        return;
    }
    host.slot(1)->addChild(_page);
    // The effect layer: the page's own parent, above every rack slot (`UnitCard::spawn`'s z).
    _lvupParent = host.slot(1)->getParent();
    // `initSubHeader` 0x243e968 builds the RESULT plate on EVERY result page and `setLayoutDamageBtn` puts the
    // Damage Details button on its y -- the same pair the summary gets, so one call here.
    _bannerY = 24.0f;  // `ResultBaseScene::initSubHeader` 0x243e968 passes y=0 (0x243e9c8), so 175-151
    buildResultChrome(host, _page, "RESULT_UNITEXP_SUB", _bannerY, -151.0f);
    // The live page shows NEITHER the frame's `back_btn` nor `mission_result_unit_exp_next_btn` (operator's A/B): the
    // client leaves through `changeNextScene` when the cards finish, so a drawn Next invents a control.
    _page->setRowVisible("back_btn", false);
    _page->setRowVisible("mission_result_unit_exp_next_btn", false);
    // The frame's rows are ANCHORS, not art: `loadFiles` names the offsets, and no builder fetches `..._title` at all
    // (its users are the Mission*/Survival* scenes). Drawn, they paint `result.png` over the banner and a plate at x=0.
    for (const char* anchor : {"mission_result_unit_exp_unit_list_offset", "mission_result_unit_exp_reward_offset",
                               "mission_result_unit_exp_title_offset", "mission_result_unit_exp_sub_title_offset"})
        _page->setRowVisible(anchor, false);

    // `setLayout` 0x2454000: `result_subtitle_long.png` at `..._sub_title_bg`, the `result_txt_unitexp.png` WORDMARK at
    // `..._label`, a bitmap number at `..._num`, rows shifted by `..._sub_title_offset` (0,94); no arrow row is used.
    if (const auto subOff = _page->resolveRowRect("mission_result_unit_exp_sub_title_offset", {0.0f, 0.0f}))
    {
        UiLayoutConfig scfg = cfg;
        scfg.tag            = "RESULT_UNITEXP_SUBTITLE";
        // The PACKED logical path, from the page's own tier: `apk/layout/...` is in no pack, and an unresolvable
        // logical path falls back to a literal one the app (CWD=build/bin) cannot open -- zero rows, silent plate loss.
        scfg.csvs    = {res::path(std::string("cpk_extract/common_lang/resources/") + spec->tier +
                                  "/layout/mission/layout_mission_result_unit_exp_sub_title.csv")};
        scfg.designH = subOff->h;
        // `MissionResultGetUnitExpScene::setLayout` 0x237aa88 builds the plate with font 6 (`font/unit_num18`).
        scfg.numberRows = {{"mission_result_unit_exp_num", 6}};
        scfg.hidden     = {"mission_result_arrow_l", "mission_result_arrow_r"};
        if (UiScene* sub = UiScene::create(scfg))
        {
            layout::placeNodeAnchor(sub, _page->frame(), {0.0f, subOff->y}, {0.0f, 1.0f});
            int total = 0;
            for (const UnitGain& g : _model.unitGains())
                total += g.exp;
            sub->setRowText("mission_result_unit_exp_num", std::to_string(total));
            _page->addChild(sub, 3);
            _plateScene = sub;
            _plate      = total;
        }
        else
            std::printf("RESULT: unit-EXP sub-title did not build\n");
    }
    // The card is a single template (`UnitDetailObj::setLayout` 0x26b9b20); the page's band table is
    // `layout_mission_result_unit_exp_640x1136.csv` -- title 9, subtitle 94, list 133.
    for (const char* r : {"mission_result_unit_exp_title_offset", "mission_result_unit_exp_sub_title_offset",
                          "mission_result_unit_exp_unit_list_offset", "mission_result_unit_exp_clip_area"})
    {
        if (const auto rr = _page->resolveRowRect(r, {0.0f, 0.0f}))
            std::printf("RESULT-RECT: %-42s x=%.0f y=%.0f w=%.0f h=%.0f\n", r, rr->x, rr->y, rr->w, rr->h);
    }
    if (const auto band = _page->resolveRowRect("mission_result_unit_exp_unit_list_offset", {0.0f, 0.0f}))
    {
        // The client's own pitch: `UnitDetailObj::H_SPANE` @0x3980584 = 163.0f, `y = row.y + H_SPANE * slot`
        // (0x26b9c98).
        const float pitch = 163.0f;
        const float cardH = 180.0f;  // the card row's own box (`..._bg`, 640x180)
        // The card is a template, not a screen: its rows run 0..180, so `designH` is the card's height.
        UiLayoutConfig cardCfg = cfg;
        cardCfg.tag            = "RESULT_UNITEXP_CARD";
        cardCfg.designH        = cardH;
        // Fonts from the lift (`UnitDetailObj::setLayout` 0x26bb1a8): `next` 0 (`unit_num12`), stats 6, level 9
        // (`unit_num18_outline`, the outlined twin).
        cardCfg.numberRows = {{"mission_result_unit_exp_lvup_exp", 0}, {"mission_result_unit_exp_unit_lv_num", 9},
                              {"mission_result_unit_exp_hp_num", 6},   {"mission_result_unit_exp_mp_num", 6},
                              {"mission_result_unit_exp_atk_num", 6},  {"mission_result_unit_exp_def_num", 6},
                              {"mission_result_unit_exp_int_num", 6},  {"mission_result_unit_exp_mnd_num", 6}};
        // The client draws these with createStringLabelList/drawString -- `asked − 5` (the unit name
        // reads 26 in the CSV, 21 drawn). The numeric rows are bitmap labels and are not in this list.
        cardCfg.listPathRows = {"mission_result_unit_exp_unit_name", "mission_result_unit_exp_job_name",
                                "mission_result_unit_exp_role", "mission_result_unit_exp_limit_name"};
        cardCfg.csvs.clear();
        resolveStem(cardCfg.csvs, "layout/mission/layout_mission_result_unit_exp_unit_list", spec->tier);
        if (cardCfg.csvs.empty())
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       "RESULT: unit-EXP card layout unresolved ('..._unit_list.csv')",
                       {{"logical", "layout/mission/layout_mission_result_unit_exp_unit_list"}, {"kind", "file"}});
        // One card per DECK SLOT, not per reply row: `setLayoutUnitDeck` 0x2454374 loops slots 0..4 and builds an
        // empty plate for a slot with no unit. A max-level party still shows its cards -- the gate is the credited EXP.
        const std::size_t slots = 5;
        std::size_t drawn       = 0;
        for (std::size_t i = 0; i < slots && i < 5; ++i)
        {
            const UnitGain* gain = i < _model.unitGains().size() ? &_model.unitGains()[i] : nullptr;
            // The reply keys units by INSTANCE; a serve-side roster may not match, so the party's own slot is next.
            const auto resolve = [this](long long instance) -> UnitView {
                long long master = 0;
                if (const auto* row = playerState().unitRowByInstance(instance))
                    if (const auto it = row->find("unitId"); it != row->end())
                        master = std::atoll(it->second.c_str());
                return master != 0 ? unitView(static_cast<int>(master), instance) : UnitView{};
            };
            UnitView v = gain != nullptr ? resolve(gain->instanceId) : UnitView{};
            if (!v.found && i < _model.partyInstances().size())
            {
                v = resolve(_model.partyInstances()[i]);
                if (v.found && gain != nullptr)
                    std::printf(
                        "RESULT: unit-EXP card %zu - reply instance %lld not in the save; used the party's slot %zu "
                        "(%lld) instead\n",
                        i, gain->instanceId, i, _model.partyInstances()[i]);
            }
            UiScene* card = cardCfg.csvs.empty() ? nullptr : UiScene::create(cardCfg);
            if (card != nullptr)
            {
                layout::placeNodeAnchor(card, _page->frame(), {band->x, band->y + pitch * static_cast<float>(i)},
                                        {0.0f, 1.0f});
                _page->addChild(card, 2);
            }
            auto* unitCard = new UnitCard(card, v, gain, static_cast<int>(i), _lvupParent);
            unitCard->build();
            _cards.push_back(unitCard);
            std::printf("RESULT: unit-EXP card %zu at design y=%.0f..%.0f (pitch %.0f%s)\n", i,
                        band->y + pitch * static_cast<float>(i), band->y + pitch * static_cast<float>(i) + cardH, pitch,
                        card == nullptr ? ", CARD NOT BUILT" : "");
            ++drawn;
        }
        std::printf("RESULT: unit-EXP cards drawn=%zu of %zu slot(s), pitch %.0f (the client's H_SPANE)\n", drawn,
                    slots, pitch);
    }
    // The counter: `mission_result_unit_exp_num` is "N units"; the client's own string is not built yet, so the count
    // is written into the row and the sentence is flagged.
    std::printf(
        "RESULT: unit-EXP page - %zu unit(s) with EXP, %d credited; back_btn + next_btn hidden (the live "
        "page shows neither)\n",
        _model.unitGains().size(), _model.partyExpCredited());
    for (const UnitGain& g : _model.unitGains())
        std::printf("RESULT:   card unit %-14d lv %d->%d exp %d limit %d trust %d\n", g.unitId, g.levelBefore,
                    g.levelAfter, g.exp, g.limitExp, g.trust);
    // `touchEnded` 0x245377c has NO area test: state 1's touch is the skip (+0x731), state 2's the leave (+0x730).
    // The box is the LAST hit entry (the reverse walk reaches it first); the damage button is a separate node.
    if (_page != nullptr)
    {
        _page->addTouchTarget("unit_exp_anywhere", layout::LayoutRect{0.0f, 0.0f, win.x, win.y});
        _page->setOnActivate([this](const std::string& name) {
            if (name == "damage_btn")
            {
                std::printf("RESULT: damage_btn tapped - damage-details popup not built (STAND-IN)\n");
                return;
            }
            if (name != "unit_exp_anywhere")
                return;
            if (_pageState < 2)
                requestSkip();  // +0x731: every card's `skip` -- the final state, not just a stopped tick
            else if (_pageState == 2)
                _leaveRequested = true;  // +0x730: `changeNextScene`
        });
    }
    // Frame-locked, like the client's `updateEvent`: one step per tick, not per second.
    if (_page != nullptr)
        _page->schedule([this](float) { pageUpdate(); }, 0.0f, AX_REPEAT_FOREVER, 0.0f, "cardmachine");
}

// `ResultUnitExpScene::updateEvent` 0x245324c: 0 build/fade, 1 tick every unfinished card and the plate,
// 2 hold, 3 fade out, 4 `changeNextScene`. The per-frame amounts are the cards' own vcalls 0x48/0x50.
void Page::pageUpdate()
{
    if (_kind == PageKind::Challenge)
    {
        challengeUpdate();
        return;
    }
    if (_page == nullptr || _cards.empty())
        return;
    auto advance = [this] {
        if (_pagePhase == 2)
        {
            _pageState   = _pagePending;
            _pagePhase   = 0;
            _pagePending = 0;
        }
    };
    switch (_pageState)
    {
    case 0:
        _pagePhase   = 2;
        _pagePending = 1;
        break;
    case 1:
    {
        bool all = true;
        for (UnitCard* card : _cards)
        {
            if (card->isAppliedExp())
                continue;
            all = false;
            card->updateEvent();
            _plate = std::max(0, _plate - card->addExpFrame());
        }
        if (_plateScene != nullptr)
            _plateScene->setRowText("mission_result_unit_exp_num", std::to_string(_plate));
        if (all || _skipRequested)
        {
            _pagePhase   = 2;
            _pagePending = 2;
        }
        break;
    }
    case 2:
        // `+0x730` (the decompiler's `param_1[0xe6]`) is the state-2 tap's leave flag (`touchEnded` 0x245377c).
        if (_leaveRequested)
        {
            _pagePhase   = 2;
            _pagePending = 3;
        }
        break;
    case 3:
        _pagePhase   = 2;
        _pagePending = 4;
        break;
    case 4:
        _page->unschedule("cardmachine");
        _pageState = 5;
        std::printf("RESULT: unit-EXP page done at plate %d -- changeNextScene\n", _plate);
        if (_nextAction)
            _nextAction();
        break;
    default:
        break;
    }
    advance();
}

// `touchEnded` 0x245377c: a tap is the skip. Every card runs `skip()` at once, the plate drops to 0 and the
// page's state 1 then sees every card applied.
void Page::requestSkip()
{
    if (_skipRequested)
        return;
    _skipRequested = true;  // `+0x731`; the second tap's `+0x730` is the state-2 leave
    _plate         = 0;
    if (_plateScene != nullptr)
        _plateScene->setRowText("mission_result_unit_exp_num", "0");
    for (UnitCard* card : _cards)
        card->skip();
    std::printf("RESULT: unit-EXP skip requested -- %zu card(s) run to their last state\n", _cards.size());
}

void Page::scheduleNext(float seconds)
{
    if (_page != nullptr)
        _page->schedule([this](float) { pressNext(); }, seconds, 1, 0.0f, "next");
}

void Page::buildSummary(UiSlotHost& host)
{
    // The rack supplies the shared chrome for EVERY screen (the base `GameScene` loads the header/footer layouts
    // unconditionally): ground, the rank/NRG/gold/lapis bar, the footer bar, and the sub-header at slot 101.
    const ax::Vec2 win = {probeResW(), probeResH()};
    if (!drawCommonGround(host, win))
        host.slot(1)->addChild(ax::LayerColor::create(ax::Color32(18, 22, 38, 255), win.x, win.y));
    host.chrome().ensureHeader();
    host.chrome().slideInHeader();
    host.chrome().ensureFooter();
    host.chrome().slideInFooter();
    const PageSpec* spec = nullptr;
    for (const PageSpec& page : _form.pages)
    {
        if (page.kind == _kind)
            spec = &page;
    }
    if (spec == nullptr)
    {
        std::printf("RESULT: form %s declares no %s page\n", _form.key, pageName(_kind));
        return;
    }
    std::vector<std::string> frames;
    resolveStem(frames, _form.frameStem, _form.frameTier);
    std::vector<std::string> bodies;
    resolveStem(bodies, spec->layoutStem, spec->tier);
    if (frames.empty() || bodies.empty())
    {
        const std::string logical = frames.empty() ? std::string(_form.frameStem) : std::string(spec->layoutStem);
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("RESULT: summary layout unresolved (frame='%s', %zu body file(s)) for form %s",
                             frames.empty() ? "(none)" : frames.front().c_str(), bodies.size(), _form.key),
                   {{"logical", logical}, {"kind", "file"}, {"form", _form.key}});
        return;
    }
    UiLayoutConfig cfg;
    cfg.tag = "RESULT_SUMMARY";
    // Without this every label falls back to the system face ("labels via TTF=0 system=N (font=)" in the build log).
    cfg.fontPath = ClientText::defaultFontPath();
    cfg.designH  = probeResH();
    cfg.csvs.insert(cfg.csvs.end(), frames.begin(), frames.end());
    cfg.csvs.insert(cfg.csvs.end(), bodies.begin(), bodies.end());
    cfg.sections    = {{bodies.back(), "result_summary_offset"}};
    cfg.interactive = false;  // the rows are art; only the footer registers tap targets
    cfg.tapTargets  = true;   // ...and those need the listener bound (`addAtlasButton`)
    // The summary's art is ATLAS FRAMES, not files: `abilitybg` + the buttons in `common(.3)`, the repeat badge's
    // digits in `quest3`. A row resolves only once its atlas is registered.
    cfg.assetDirs = {
        res::dir("cpk_extract/apk/common/image/ui/common") + "/",
        res::dir("cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/quest") + "/",
        res::dir("cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/image/ui/item") + "/"};
    cfg.atlases = {{"common.plist", "common.png"},
                   {"common2.plist", "common2.png"},
                   {"common3.plist", "common3.png"},
                   {"quest3.plist", "quest3.png"},
                   {"item_frame.plist", "item_frame.png"}};  // the loot icons' rims
    // The beats and the popups are separate layouts the client loads later; their rows are not in this build.
    cfg.hidden = {"result_use_item_popup_offset"};
    // LIST path (see `UiLayoutConfig::listPathRows`); set BEFORE `UiScene::create`, which copies the config.
    cfg.listPathRows = {"result_summary_point_title_text", "result_summary_title_text"};
    _page            = UiScene::create(cfg);
    if (_page == nullptr)
    {
        std::printf("RESULT: summary UiScene build FAILED (%zu file(s))\n", cfg.csvs.size());
        return;
    }
    host.slot(1)->addChild(_page);
    // The repeat badge is REPEAT-ONLY (`setLayoutMissionRepeat` gates on UserMissionRepeatInfo::getEnable()): its
    // `result_summary_repeat_bg` is the gold plate, drawn unconditionally by us.
    if (!_model.repeatRun())
    {
        for (const char* row : {"result_summary_repeat_bg", "result_summary_repeat_img", "result_summary_repeat_info",
                                "result_summary_repeat_text"})
            _page->setRowVisible(row, false);
        std::printf("RESULT: repeat badge hidden (not a repeat run)\n");
    }
    // Page frame: `initialize` 0x244baa4 draws `result_summary_bg` as the `result_bg_*` NINE-SLICE (base, four
    // corners, four edges). Stretching the base alone was a flat wash with no border.
    if (const auto bg = _page->resolveRowRect("result_summary_bg", {0.0f, 0.0f}))
    {
        const std::string bgDir =
            res::dir("cpk_extract/common_lang/resources/Ver101_resources_common_pretutorial/image/ui/window") + "/";
        auto* frame = ax::Node::create();
        _page->addChild(frame, -2);
        nineSlice(frame, _page->frame(), *bg, bgDir, "result_bg_base.png", "result_bg_corner_lt.png",
                  "result_bg_corner_rt.png", "result_bg_corner_lb.png", "result_bg_corner_rb.png",
                  "result_bg_line_top.png", "result_bg_line_bottom.png", "result_bg_line_left.png",
                  "result_bg_line_right.png");
        std::printf("RESULT: page frame nine-slice at (%.0f,%.0f) %.0fx%.0f\n", bg->x, bg->y, bg->w, bg->h);
    }
    // Sub-header on slot 101: `setSubHeaderUi` 0x1e7f674 puts the plate at `sub_header.y - back_btn.y + y`, with
    // y = SUBHEADER_MOVE_Y(-87) + 151 = 64 -> plate 88, title 105.
    _bannerY = 88.0f;  // `ResultSummaryScene::initSubHeader` 0x244bc28: y = -87 + 151 = 64, so 175-151+64
    buildResultChrome(host, _page, "RESULT_SUB", _bannerY, -87.0f);
    buildPointRows();
    buildItemRows();
    buildFooter();
    collect(_page);
    std::printf("RESULT: summary form=%s frame=%s bodies=%zu rows %d/%d\n", _form.key, frames.front().c_str(),
                bodies.size(), _rowsBuilt, _rowsAsked);
}

namespace
{
/** `ResultBaseScene::initSubHeader` 0x243e968 + `setLayoutDamageBtn` 0x24404a8, once per result page: the
 *  `commonR_AreaTitle_dungeon-2.png` plate with the RESULT caption, and Damage Details on the plate's own y, x=420. */
void buildResultChrome(UiSlotHost& host, UiScene* page, const char* tag, float bannerY, float subOffset)
{
    // Source: `setSubHeader` 0x1e7f674 places rows as `row.y - back_btn.y + y`; the summary's y is 64
    // (`ResultSummaryScene::initSubHeader` 0x244bc28) and the unit-EXP page's is 0 (0x243e968) -- 175-87 and 175-151.
    if (UiScene* sub = makeLegacySubHeader(tag, "Results", subOffset, "commonR_AreaTitle_dungeon-2.png"))
    {
        host.slot(UiSlotHost::kSubHeaderSlot)->addChild(sub);
        sub->setRowVisible("sub_header_back_btn", false);  // the client builds none on this page
        sub->setRowVisible("sub_header_back_btn_label", false);
        // The caption rides the row's own y (192) through the same -151, so it lands inside the plate (24..96).
        // The rows are batch sprites with no name, so the back control is matched by FRAME.
        for (ax::Node* child : sub->getChildren())
            if (auto* sp = dynamic_cast<ax::Sprite*>(child); sp != nullptr && sp->getSpriteFrame() != nullptr)
            {
                const std::string f(sp->getSpriteFrame()->getName());
                if (f == "button_middle1.png" || f == "vortex_back_en.png")
                    sp->setVisible(false);
            }
        // The button hangs on the PLATE's CENTRE (`setDamageBtn` gets `getPositionY(this+0x490)`), not its top.
        if (const auto plate = sub->resolveRowRect("sub_header", {0.0f, 0.0f}))
        {
            bannerY = plate->y + plate->h * 0.5f - 42.0f;
        }
    }
    // The wire is the BASE file's `header_section_line` (0,0,640,34). No band: no result-scene function calls
    // `setHeaderBG`, the emulator shows no fade, and `mypage_header_bg.png` was mine -- it drew that dark gradient.
    {
        UiLayoutConfig hcfg;
        hcfg.tag       = "RESULT_HEADER_WIRE";
        hcfg.designH   = probeResH();
        hcfg.csvs      = {res::path("cpk_extract/apk/common/layout/header/layout_header.csv")};
        hcfg.assetDirs = {res::dir("cpk_extract/apk/common/image/ui/header") + "/",
                          res::dir("cpk_extract/apk/common/image/ui/common") + "/"};
        // `header_DecoFrame.png` (640x34) is common3.plist's; header.plist holds the bar art.
        hcfg.atlases = {
            {"header.plist", "header.png"}, {"common3.plist", "common3.png"}, {"common.plist", "common.png"}};
        hcfg.onlyRow     = {"header_section_line"};
        hcfg.interactive = false;
        if (UiScene* wire = UiScene::create(hcfg))
            page->addChild(wire, 200);
        else
            std::printf("RESULT: header wire 'header_section_line' did not build\n");
    }
    uicommon::BtnSpec spec;
    spec.text   = "Damage Details";
    spec.type   = uicommon::BtnType::Small;
    spec.colour = uicommon::BtnColour::Blue;
    spec.pos    = {420.0f, bannerY};
    spec.frame  = page->frame();
    spec.width  = 214.0f;
    if (ax::Node* btn = uicommon::makeCommonBtn(spec, page, "damage_btn"))
    {
        page->addChild(btn);
        std::printf("RESULT: sub-header + damage button (btnS blue %.0fx84 at x=420, y=%.0f)\n", spec.width, bannerY);
    }
}

/** The sub-header plate: an atlas frame on slot 101, anchored top-left in layout space. */
ax::Sprite* createPlate(UiSlotHost& host, const char* frame, layout::LayoutPoint topLeft)
{
    ax::Sprite* sp = ax::Sprite::createWithSpriteFrameName(frame);
    if (sp == nullptr)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("RESULT: banner frame '%s' MISSING from the cache", frame),
                   {{"logical", frame}, {"kind", "sprite_frame"}});
        return nullptr;
    }
    const ax::Size n = sp->getContentSize();
    layout::placeNode(sp, layout::LayoutFrame::root(probeResH()), topLeft, {n.width, n.height}, {0.0f, 0.0f});
    host.slot(UiSlotHost::kSubHeaderSlot)->addChild(sp);
    std::printf("RESULT: banner '%s' %.0fx%.0f at (%.0f,%.0f) on slot %d\n", frame, n.width, n.height, topLeft.x,
                topLeft.y, UiSlotHost::kSubHeaderSlot);
    return sp;
}

/** One sprite from a packed file, placed at a layout rect's top-left (anchor bottom-left). */
ax::Sprite* plate(const std::string& path, layout::LayoutFrame frame, const layout::LayoutRect& r)
{
    ax::Sprite* sp = ax::Sprite::create(path);
    if (sp == nullptr)
        return nullptr;
    layout::placeNode(sp, frame, r.topLeft(), {r.w, r.h}, {0.0f, 0.0f});
    if (const ax::Size n = sp->getContentSize(); n.width > 0 && n.height > 0)
        sp->setScale(r.w / n.width, r.h / n.height);
    return sp;
}

/** `GraphicUtils::drawSpriteRect`: the base stretched inside, four corners at their own size, four edges stretched
 *  between them -- the client's nine-slice, which is how every frame on these pages is drawn. */
void nineSlice(ax::Node* parent,
               layout::LayoutFrame frame,
               const layout::LayoutRect& r,
               const std::string& dir,
               const char* base,
               const char* lt,
               const char* rt,
               const char* lb,
               const char* rb,
               const char* top,
               const char* bottom,
               const char* left,
               const char* right)
{
    auto add = [&](const char* name, layout::LayoutPoint tl, float w, float h) {
        ax::Sprite* sp = ax::Sprite::create(dir + name);
        if (sp == nullptr)
            return;
        layout::placeNode(sp, frame, tl, {w, h}, {0.0f, 0.0f});
        const ax::Size n = sp->getContentSize();
        if (n.width > 0 && n.height > 0)
            sp->setScale(w / n.width, h / n.height);
        parent->addChild(sp);
    };
    const ax::Sprite* probe = ax::Sprite::create(dir + lt);
    const float cw          = probe != nullptr ? probe->getContentSize().width : 0.0f;
    const float ch          = probe != nullptr ? probe->getContentSize().height : 0.0f;
    const float W = r.w, H = r.h, x = r.x, y = r.y;
    add(base, {x + cw, y + ch}, W - 2 * cw, H - 2 * ch);
    add(lt, {x, y}, cw, ch);
    add(rt, {x + W - cw, y}, cw, ch);
    add(lb, {x, y + H - ch}, cw, ch);
    add(rb, {x + W - cw, y + H - ch}, cw, ch);
    add(top, {x + cw, y}, W - 2 * cw, ch);
    add(bottom, {x + cw, y + H - ch}, W - 2 * cw, ch);
    add(left, {x, y + ch}, cw, H - 2 * ch);
    add(right, {x + W - cw, y + ch}, cw, H - 2 * ch);
}
}  // namespace

// The payout rows are CODE-built (`setLayoutPoint` 0x244cf94): base = the title row's bottom + 10, then gil +25,
// unit EXP block +55, rank EXP +135; captions x=40, values x=420, font 22.
void Page::buildPointRows()
{
    if (_page == nullptr)
        return;
    const auto title = _page->resolveRowRect("result_summary_point_title_text", {0.0f, 0.0f});
    if (!title.has_value())
    {
        std::printf("RESULT: no point title row -- the payout rows cannot be placed\n");
        return;
    }
    // `wp24` = the title label's `getPositionY() + getHeight() + 10` (0x244d290): the label IS its row box, 40 tall,
    // so that sum is the row's BOTTOM in design space -- the layout rect's bottom edge is `y + h`.
    const float w24 = title->y + title->h + 10.0f;
    // The title row is a TEXT row the CSV carries; its text is the mission's name, and the item box's is the
    // header string (`EXPD_RESULT_ITEM_HEADER`, "Items Obtained: ") -- both otherwise print their row names.
    const bool titleSet =
        !_model.missionName().empty() && _page->setRowText("result_summary_point_title_text", _model.missionName());
    // NO item header: the live page shows only the item rows (`setLayoutItem` draws a `result_summary_item_title_bg`
    // band, not a caption), so this row keeps its layout text and is left alone.
    const bool itemSet = false;
    std::printf("RESULT: title text %s ('%s'), item title %s\n", titleSet ? "set" : "PLACEHOLDER",
                _model.missionName().c_str(), itemSet ? "set" : "MISSING");
    struct Line
    {
        const char* caption;
        std::string value;
        float y;
    };
    const Line lines[] = {
        {"Gil", std::to_string(_model.gil()), w24 + 25.0f},
        // +80, not +55: 55 is where the unit-EXP BLOCK's bar starts, and its caption is 25 into that bar like every
        // other row. Using 55 as a caption y overlapped the gil bar by 20 px.
        {"Unit EXP", std::to_string(_model.payoutUnitExp()), w24 + 80.0f},
        {"Rank EXP", std::to_string(_model.userExp()), w24 + 135.0f},
    };
    // The panel is the `result_summary_point_bg` box drawn as the `result2_bg_*` nine-slice, and every line sits on an
    // `element_bg.png` bar -- both code-drawn in `setLayoutPoint`.
    const std::string winDir =
        res::dir("cpk_extract/common_lang/resources/Ver101_resources_common_pretutorial/image/ui/window") + "/";
    if (const auto panel = _page->resolveRowRect("result_summary_point_bg", {0.0f, 0.0f}))
    {
        // The panel is layer 3 in the client, the title bar and rows are 4/5 -- ours was added AFTER `UiScene::create`,
        // so it tinted the title bar dark. One z below the page's own content.
        auto* panelNode = ax::Node::create();
        _page->addChild(panelNode, -1);
        nineSlice(panelNode, _page->frame(), *panel, winDir, "result2_bg_base.png", "result2_bg_corner_lt.png",
                  "result2_bg_corner_rt.png", "result2_bg_corner_lb.png", "result2_bg_corner_rb.png",
                  "result2_bg_line_top.png", "result2_bg_line_bottom.png", "result2_bg_line_left.png",
                  "result2_bg_line_right.png");
        std::printf("RESULT: point panel drawn at (%.0f,%.0f) %.0fx%.0f\n", panel->x, panel->y, panel->w, panel->h);
    }
    for (const Line& l : lines)
    {
        // `setLayoutPoint`'s own bar: `createGameSpriteBySpriteFrameName(element_bg.png, x=30, y=<block y>,
        // w=screenW-0x3c = 580, h=50)` -- the bar's TOP is the block's y, and the caption sits 25 px into it.
        const layout::LayoutRect bar = {30.0f, l.y - 25.0f, probeResW() - 60.0f, 50.0f};
        // `element_bg.png` is an ATLAS frame (`common2.plist`), not a file -- so it is asked for by frame name.
        if (ax::Sprite* sp = ax::Sprite::createWithSpriteFrameName("element_bg.png"))
        {
            layout::placeNode(sp, _page->frame(), bar.topLeft(), {bar.w, bar.h}, {0.0f, 1.0f});
            const ax::Size n = sp->getContentSize();
            if (n.width > 0 && n.height > 0)
                sp->setScale(bar.w / n.width, bar.h / n.height);
            _page->addChild(sp);
            std::printf("RESULT: row bar '%s' design y=%.0f..%.0f (caption %.0f) x=%.0f w=%.0f\n", l.caption, bar.y,
                        bar.y + bar.h, l.y, bar.x, bar.w);
        }
        else if (logx::once("element_bg.png"))
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("RESULT: row bar '%s' MISSING (element_bg.png not in cache)", l.caption),
                       {{"logical", "element_bg.png"}, {"kind", "sprite_frame"}, {"row", l.caption}});
        // The arguments are ANCHORS: caption align 4 (left-middle) at x=40, value align 6 (right-middle) at x=420.
        if (uicommon::TextRow* cap = uicommon::TextRow::create(l.caption, _page->frame(), {40.0f, l.y}, 4, 22, true, 2))
        {
            _page->addChild(cap);
            // The gil line is `RESULT_GIL` THEN the coin: `createGameSpriteBySpriteFrameName(common, "icon_coin.png",
            // label.getWidth() + 40 + 5, y)` -- 5 px past the caption's right edge, ANCHOR_MIDDLE_LEFT, at the row's y.
            if (std::string(l.caption) == "Gil")
            {
                const float iconX = 40.0f + cap->designWidth() + 5.0f;
                if (auto* coin = ax::Sprite::createWithSpriteFrameName("icon_coin.png"))
                {
                    layout::placeNodeAnchor(coin, _page->frame(), {iconX, l.y}, {0.0f, 0.5f});
                    _page->addChild(coin);
                    std::printf("RESULT: gil coin at x=%.0f (caption width %.0f + 5) size %.0fx%.0f\n", iconX,
                                cap->designWidth(), coin->getContentSize().width, coin->getContentSize().height);
                }
                else
                    logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                               "RESULT: gil coin MISSING -- icon_coin.png not in common.plist",
                               {{"logical", "icon_coin.png"}, {"kind", "sprite_frame"}});
            }
        }
        if (uicommon::TextRow* val = uicommon::TextRow::create(l.value, _page->frame(), {420.0f, l.y}, 6, 22, true, 2))
            _page->addChild(val);
        std::printf("RESULT: payout row '%s' = %s at y=%.0f\n", l.caption, l.value.c_str(), l.y);
    }
}

// The footer: `setLayoutFooter` 0x244cd70 dispatches vtable 0x948/0x950/0x958 to `setRematchBtn` 0x24405f8,
// `setNextBtn` 0x2441280, `setHelperBtn` 0x2441368; the host positions from the `*_btn_offset` anchor rows (§1b).
namespace
{
UiScene* makeResultFooterRows()
{
    // ONE home for the logical path: it is asked for twice and reported once, and a third copy is how the
    // string and the record drift apart.
    static constexpr const char* kBaseLayout =
        "cpk_extract/common_lang/resources/Ver101_resources_common_pretutorial/layout/result/"
        "layout_result_640x1136.csv";
    const std::string base = res::path(kBaseLayout);
    if (base.empty() || !res::Provider::instance().exists(kBaseLayout))
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   "RESULT: base result layout unresolved -- footer rows skipped",
                   {{"logical", kBaseLayout}, {"kind", "file"}});
        return nullptr;
    }
    UiLayoutConfig cfg;
    cfg.tag         = "RESULT_FOOTER_ROWS";
    cfg.designH     = probeResH();
    cfg.csvs        = {base};
    cfg.onlyRow     = {"result_rematch_btn_offset", "result_next_btn_offset", "result_helper_btn_offset"};
    cfg.assetDirs   = {res::dir("cpk_extract/apk/common/image/ui/common") + "/"};
    cfg.atlases     = {{"common3.plist", "common3.png"}};
    cfg.interactive = false;
    return UiScene::create(cfg);
}
}  // namespace

void Page::buildFooterButtons(UiScene& rows, bool companionLine)
{
    if (_page == nullptr)
        return;
    const auto button = [this, &rows](const char* row, const char* tapName, const char* key, const char* frame,
                                      const char* held, float height) -> ax::Node* {
        const auto anchor = rows.resolveRowRect(row, {0.0f, 0.0f});
        if (!anchor.has_value())
        {
            if (logx::once(row))
                logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                           logx::fmt("RESULT: footer row '%s' MISSING", row), {{"logical", row}, {"kind", "row"}});
            return nullptr;
        }
        // The client keeps the anchor row's BOTTOM edge and gives the button its own size (the offset rows are
        // containers: 150x100 frames stretched to 214x100, and only X/Y are read).
        const layout::LayoutRect r = {anchor->x, anchor->y + anchor->h - height, 214.0f, height};
        return _page->addAtlasButton(tapName, r, frame, held, uiText(key), 22.0f, ax::Rect(67.0f, 0.0f, 20.0f, height));
    };
    _page->setOnActivate([this](const std::string& name) {
        if (name == "result_next_btn")
            pressNext();
        else
            std::printf("RESULT: '%s' has no action wired (STAND-IN)\n", name.c_str());
    });
    ax::Node* rematch = button("result_rematch_btn_offset", "result_rematch_btn", "RESULT_FOOTER_BTN_REMATCH",
                               "commonR_btnM_bg-blue-off.png", "commonR_btnM_bg-blue-on.png", 100.0f);
    // `setRematchBtn` 0x24405f8 builds both captions here (Repeat + "(New Companion)" above it); `setHelperBtn`
    // 0x2441368 is the Friend/Guest picker. The line's size/offset is INFERRED from the emulator frame.
    if (companionLine && rematch != nullptr)
    {
        if (const auto r = rows.resolveRowRect("result_rematch_btn_offset", {0.0f, 0.0f}))
            if (auto* sub = uicommon::TextRow::create(uiText("RESULT_FOOTER_BTN_SELECT_HELPER"), _page->frame(),
                                                      {r->x + r->w * 0.5f, r->y + 22.0f}, 5, 18))
            {
                sub->setLocalZOrder(60);
                _page->addChild(sub);
            }
    }
    // The one footer `createCommonBtn` site: `setNextBtn` 0x2441280 -> 0x2441308 (btnM green w=214, "TO_NEXT",
    // fontPx -1 -> 24) at the `result_next_btn_offset` anchor row. Rematch/helper are hand-built; they stay.
    {
        const std::string nextText = uiText("TO_NEXT");
        if (const auto r = rows.resolveRowRect("result_next_btn_offset", {0.0f, 0.0f}))
        {
            uicommon::BtnSpec spec;
            spec.text   = nextText.c_str();
            spec.type   = uicommon::BtnType::Medium;
            spec.colour = uicommon::BtnColour::Green;
            spec.pos    = {r->x, r->y + r->h - 100.0f};
            spec.frame  = _page->frame();
            spec.width  = 214.0f;
            if (ax::Node* btn = uicommon::makeCommonBtn(spec, _page, "result_next_btn"))
            {
                _page->addChild(btn);
                _nextBtn = btn;
            }
        }
        else if (logx::once("result_next_btn_offset"))
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("RESULT: footer row 'result_next_btn_offset' MISSING"),
                       {{"logical", "result_next_btn_offset"}, {"kind", "row"}});
    }
    if (!companionLine)
        button("result_helper_btn_offset", "result_helper_btn", "RESULT_FOOTER_BTN_SELECT_HELPER",
               "commonR_btnS_bg-blue-off.png", "commonR_btnS_bg-blue-on.png", 84.0f);
}

void Page::buildFooter()
{
    if (_page == nullptr)
        return;
    const std::string dir = res::dir("cpk_extract/apk/common/image/ui/common") + "/";
    // The `*_btn_offset` rows are CONTAINERS: the CSV builder stretches their 150x100 frame to 214x100 and
    // `setLayoutFooter` reads only X/Y, so the button is code-built at the frame's own size. Both = two sets.
    for (const char* row : {"result_rematch_btn_offset", "result_next_btn_offset", "result_helper_btn_offset"})
    {
        _page->setRowVisible(row, false);
        ax::Node* n = _page->firstNode(row);
        std::printf("RESULT: footer CSV row '%s' %s\n", row,
                    (n != nullptr && n->isVisible()) ? "STILL VISIBLE" : "hidden");
    }
    (void)dir;
    buildFooterButtons(*_page);
}

void Page::pressNext()
{
    std::printf("RESULT: Next pressed\n");
    if (_kind == PageKind::UnitExp && _pageState < 4)
    {
        if (_pageState < 2)
            requestSkip();  // the state-1 tap: skip the cards, do NOT leave
        else
            _leaveRequested = true;  // the state-2 tap: leave
        return;
    }
    if (_nextAction)
        _nextAction();
    else
        std::printf("RESULT: Next has no action wired (STAND-IN: the client calls onTouchNextBtn -> exitResult)\n");
}

std::string Page::tapAt(float localX, float localY)
{
    if (_page == nullptr)
        return {};
    // The probe feeds scene-local y-up; the walk is layout-space, so convert once at this boundary.
    const layout::LayoutPoint p = layout::fromScenePoint({localX, localY}, _page->frame());
    const std::string took      = _page->handleTouchAt(p);
    _page->handlePointerUp(p);
    return took;
}

void Page::collect(UiScene* scene)
{
    for (const char* row : kSummaryRows)
    {
        ++_rowsAsked;
        if (scene->rowOrigin(row).has_value())
            ++_rowsBuilt;
    }
}

// The loot block (`setLayoutItem` 0x244e614): block y = the dead `_item_title_bg` row's own y; per item a 580x50
// `element_bg` bar, a 50x50 icon at x=40, name at x=100 (size 22) and count at x=358, pitch 55.
void Page::buildItemRows()
{
    const auto titleBg =
        _page != nullptr ? _page->resolveRowRect("result_summary_item_title_bg", {0.0f, 0.0f}) : std::nullopt;
    if (!titleBg.has_value())
        return;
    // Both title rows are DEAD CSV: the client reads the plate's y and never draws it, and the text row is never
    // given a string -- ours printed its row name, which is the extra title seen in the emulator.
    _page->setRowVisible("result_summary_item_title_bg", false);
    _page->setRowVisible("result_summary_item_title_text", false);
    const float top = titleBg->y;  // the row's top, in design space (layout y-down)

    const std::vector<const Payout*> items = _model.items();
    std::printf("RESULT: loot block at y=%.0f, %zu item(s), pitch 55\n", top, items.size());

    // The viewport: the client's clip row, but starting at the FIRST ROW -- its own `_clip_area` row begins 60 px
    // below that (400 vs 340), which cannot clip the first row without hiding it.
    layout::LayoutRect clip;
    if (const auto clipRow = _page->resolveRowRect("result_summary_item_clip_area", {620.0f, 215.0f}))
        clip = *clipRow;
    else
        clip = {10.0f, 400.0f, 620.0f, 215.0f};
    // The rows start 60 px ABOVE this row (the client's own relationship: block 340, clip 400), so the viewport is
    // the clip's BOTTOM up to the first row -- extending the stencil upward, not shrinking it.
    const float clipBottom = clip.y + clip.h;  // the row's own bottom edge, design y-down
    clip                   = {clip.x, top, clip.w, clipBottom - top};
    const auto barRect     = _page->resolveRowRect("result_summary_item_scrl_bar", {15.0f, 215.0f});

    UiScrollList& list = _loot;
    UiScrollList::Spec spec;
    // The clip/bar rows are LAYOUT rects (top-left, y-down) -- the list's own Spec convention (Stage 4A).
    spec.frame     = _page->frame();
    spec.clip      = clip;
    spec.bar       = barRect.has_value() ? *barRect : layout::LayoutRect{};
    spec.rowHeight = 55.0f;
    // `image/ui/window`, not `image/ui/common`: the seven `scroll_*` PNGs live there, and the client names them from
    // `ScrollBar::setLayout` as `image/ui/window/scroll_*.png`. The old directory exists but holds only `common_bg*`.
    spec.barArtDir = res::dir(kWindowDir) + "/";
    spec.shadows   = false;
    if (!list.init(_page, spec))
        std::printf("RESULT: loot list could not init -- rows are drawn unclipped\n");

    for (std::size_t i = 0; i < items.size(); ++i)
    {
        const Payout& it   = *items[i];
        const float rowTop = static_cast<float>(i) * 55.0f;  // content layout: 0 is the clip's top, y grows down
        // bar
        if (ax::Sprite* sp = ax::Sprite::createWithSpriteFrameName("element_bg.png"))
        {
            list.placeContentNode(sp, {20.0f, rowTop}, {580.0f, 50.0f}, {0.0f, 1.0f});  // content x: 30 - clip x (10)
            const ax::Size n = sp->getContentSize();
            if (n.width > 0 && n.height > 0)
                sp->setScale(580.0f / n.width, 50.0f / n.height);
        }
        // icon: 50x50 at x=40, centred on the bar -- over the client's own UNDERLAY, which is a single image drawn
        // first (`item_frame_bg.png`), not the item art itself.
        const std::string frameBg =
            res::dir("cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/image/ui/item") +
            "/item_frame_bg.png";
        if (ax::Sprite* bg = ax::Sprite::create(frameBg))
        {
            list.placeContentNode(bg, {30.0f, rowTop}, {50.0f, 50.0f}, {0.0f, 0.5f});
            bg->setScale(50.0f / std::max(1.0f, bg->getContentSize().width),
                         50.0f / std::max(1.0f, bg->getContentSize().height));
            std::printf("RESULT: loot underlay '%s' %0.fx%0.f -> 50x50 at design (40, %.0f)\n", "item_frame_bg.png",
                        bg->getContentSize().width, bg->getContentSize().height,
                        top + static_cast<float>(i) * 55.0f + 25.0f);
        }
        else if (logx::once(frameBg))
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("RESULT: loot underlay MISSING (%s)", frameBg.c_str()),
                       {{"logical", frameBg}, {"kind", "file"}});
        const std::string icon = itemIconPath(it.id);
        if (!icon.empty())
        {
            if (ax::Sprite* s = ax::Sprite::create(icon))
            {
                list.placeContentNode(s, {30.0f, rowTop}, {50.0f, 50.0f}, {0.0f, 0.5f});  // content x 40 - 10
                s->setScale(50.0f / std::max(1.0f, s->getContentSize().width),
                            50.0f / std::max(1.0f, s->getContentSize().height));
            }
        }
        else
        {
            const std::string logical = std::to_string(it.id);
            if (logx::once(logical))
                logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                           logx::fmt("RESULT: loot icon MISSING for item %d (F_ICON_MST row or its art), "
                                     "using icon_unknown",
                                     it.id),
                           {{"logical", logical}, {"kind", "icon"}});
            if (ax::Sprite* s = ax::Sprite::create(res::dir("cpk_extract/common_lang/item/Ver167_item1_common") +
                                                   "/icon_unknown.png"))
            {
                list.placeContentNode(s, {30.0f, rowTop}, {50.0f, 50.0f}, {0.0f, 0.5f});
                s->setScale(50.0f / std::max(1.0f, s->getContentSize().width),
                            50.0f / std::max(1.0f, s->getContentSize().height));
            }
        }
        // name at x=100 (fix width 350), count at x=358 -- both on the bar's mid-line, size 22 -> 17 drawn
        std::string name = it.name;
        if (name.empty())
            name = itemNameFromText(it.id);
        // Labels in CONTENT layout space (a design-space `TextRow` would place itself against the screen). Sizes are
        // what the client asks for: the List path runs `adjustFontSize`, so 24 draws 19.
        const auto label = [&list](const std::string& text, float x, float yTop, float asked) {
            if (ax::Label* l =
                    ClientText::createLabel(text, ClientText::drawnSize(asked), ax::Color32(255, 255, 255, 255)))
                list.placeContentNode(l, {x, yTop}, {0.0f, 0.0f}, {0.0f, 0.5f});
        };
        // Name: `createStringLabelListWithFixWidthSize(x=100, w=260, align 4, font 0x18=24)`, not 22 and not 350.
        label(name, 90.0f, rowTop + 25.0f, 24.0f);  // design x 100 - clip x 10
        // KIND branch, not a count test: `getText("MULTIPLE") + itoa(count)` at x=358, only on kind 0x1c. Our drops
        // are kind 0x14, so they print nothing -- which is why the live page shows no quantities.
        if (it.sub == 0x1c)
            label(uiText("MULTIPLE") + std::to_string(it.count), 348.0f, rowTop + 25.0f, 22.0f);
        // The rim over the art: `item_frame_<n>.png` from the `item_frame` atlas. The client picks `n` from the item's
        // rarity; the rarity column is not read yet, so this is the kind DEFAULT the reward icons already use (6).
        if (ax::Sprite* rim = ax::Sprite::createWithSpriteFrameName("item_frame_6.png"))
        {
            list.placeContentNode(rim, {30.0f, rowTop}, {50.0f, 50.0f}, {0.0f, 0.5f});
            rim->setLocalZOrder(3);
            rim->setScale(50.0f / std::max(1.0f, rim->getContentSize().width),
                          50.0f / std::max(1.0f, rim->getContentSize().height));
            std::printf("RESULT: loot rim item_frame_6.png %.0fx%.0f -> 50x50 over the art\n",
                        rim->getContentSize().width, rim->getContentSize().height);
        }
        else if (logx::once("item_frame_6.png"))
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       "RESULT: loot rim MISSING -- item_frame_6.png not in the item_frame atlas",
                       {{"logical", "item_frame_6.png"}, {"kind", "sprite_frame"}});
        std::printf("RESULT: loot row %zu '%s' x%d icon=%s at design y=%.0f (name %0.f -> %0.f drawn)\n", i,
                    name.c_str(), it.count, icon.empty() ? "(none)" : icon.c_str(), top + static_cast<float>(i) * 55.0f,
                    24.0f, ClientText::drawnSize(24.0f));
    }
    list.setRows(static_cast<int>(items.size()));
}
}  // namespace result
