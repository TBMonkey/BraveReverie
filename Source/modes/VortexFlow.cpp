#include "VortexFlow.h"

#include "core/Log.h"
#include "AppPaths.h"
#include "ClientText.h"
#include "res/ResourceProvider.h"
#include "HomeScene.h"  // headerPlayerTexts()
#include "HostData.h"
#include "Resolution.h"
#include "SharedChrome.h"
#include "UiScene.h"
#include "UiScreenRouter.h"
#include "core/UiChrome.h"
#include "core/UiInputSurface.h"
#include "core/UiPlacement.h"  // layout:: value types (the scroll gesture conversion)
#include "UiScrollList.h"
#include "party/PartyPrepScene.h"
#include "party/PrepUi.h"
#include "party/SupportSelectScene.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

namespace
{
// The live pack is the client's (Ver273); the APK tier's gate CSVs are a DIFFERENT vintage (row order and a
// 30 px clip differ), so the screen that is meant to match a v9.0.0 run must not read them.
const res::Dir kLayoutRoot("cpk_extract/common_lang/resources/Ver273_resources_common/layout");
const char* kIndexPath        = "host/vortex_index.tsv";
const char* kMissionIndexPath = "host/mission_index.tsv";
// The banner frames are PLAIN FILES in the area pack, not atlas frames; the tab strip's frames are in
// `special.plist`. Both are named by the layouts' own image column, so neither path is invented here.
const res::Dir kAreaPack("cpk_extract/en/area/Ver461_spdungeon1");
const char* kDummyBanner = "cpk_extract/common_lang/area/Ver11_spdungeon1_common/spd_bn_dummy.png";
const res::Dir kSpecialDir("cpk_extract/en/resources/Ver202_resources/image/ui/special");
const res::Dir kCommonDir("cpk_extract/apk/common/image/ui/common");
const res::Dir kWindowDir("cpk_extract/apk/common/image/ui/window");
const res::Dir kQuestDir("cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/quest");
const res::Dir kQuestBaseDir("cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/image/ui/quest");
const char* kQuestListCsv =
    "cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/layout/map/layout_questList.csv";
// `MissionChallengeScene` (GateMissionScene::changeNextScene -> `layout_mission_challenge`; the one row
// layout is repeated per challenge, and the Next button is the result-list button at 246,946).
const res::Dir kMissionLayoutDir("cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/layout/mission");
const char* kMissionChallengeRowCsv =
    "cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/layout/mission/"
    "layout_mission_result_challenge_list_item.csv";
const char* kMissionResultListCsv =
    "cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/layout/mission/"
    "layout_mission_result_challenge_list.csv";
const char* kMissionResultNextCsv =
    "cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/layout/mission/"
    "layout_mission_result_challenge_btn_next.csv";
const res::Dir kItemFrameDir("cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/image/ui/item");
const res::Dir kIconDir("cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/image/icon");
// Not on disk yet: Ver202 has no gacha/ (the search-path fallback silently serves Ver162's today). When the
// feature lands, this becomes a res::Dir and the family gets a PLAN.tsv row.
constexpr float kSlideDuration     = 0.22f;  // the client's 13-update beat, used for both slide halves
constexpr float kListSlideDuration = 0.14f;  // GateDungeonScene/GateMissionScene slideLayer's own 0.14 s
// The one mission this chain authors: the Intangir row's mission, its battle phase, and the name the mission
// list shows (`F_TEXT_MISSION.MST_MISSION_NAME_8991101`, the same string the mission screen carries).
constexpr int kMissionId       = 8991101;
constexpr int kMissionPhase    = 1;
const char* const kMissionName = "Attack of the Intangir";

void loadOnce()
{
    static bool done = false;
    if (done)
        return;
    done = true;
    // Resolve the face: add the app's own Content dir, located from the executable (works from any cwd).
    ax::FileUtils::getInstance()->addSearchPath(apppaths::contentDir());
    // `GateScene::initialize` 0x2195a64: special (tabs), common (`bottomline`, `common_tab_bg`), quest3
    // (the sealed-dungeon button), and the quest extras its code names for the Exchange icon.
    const auto add = [](const std::string& dir, const char* plist) {
        const std::string p = dir + plist;
        const std::string t = p.substr(0, p.size() - 6) + ".png";
        if (ax::FileUtils::getInstance()->isFileExist(p))
            ax::SpriteFrameCache::getInstance()->addSpriteFramesWithFile(p, t);
    };
    add(kSpecialDir, "special.plist");
    add(kCommonDir, "common.plist");
    add(kCommonDir, "common3.plist");  // `header_DecoFrame.png`, the shared section line
    add(kQuestDir, "quest3.plist");
    add(kQuestDir, "quest_ext3.plist");
    add(kQuestBaseDir, "quest.plist");       // quest_plate1_hardest: the mission row banner
    add(kQuestBaseDir, "quest_ext2.plist");  // result_bg: the mission-challenge panel
    add(kItemFrameDir, "item_frame.plist");  // the reward icon's frame
}

// One layout row: the CSV's own columns, no interpretation beyond the split.
struct Row
{
    float x = 0, y = 0, w = 0, h = 0;
    std::string name;
    std::string image;
};

std::vector<Row> readLayout(const std::string& path)
{
    std::vector<Row> out;
    std::ifstream in(path);
    if (!in)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("VORTEX: layout MISSING %s", path.c_str()), {{"logical", path}, {"kind", "file"}});
        return out;
    }
    std::string line;
    while (std::getline(in, line))
    {
        if (line.empty())
            continue;
        // Seven columns: x,y,w,h,type,name,image. Reading the image from a six-element vector was an
        // out-of-bounds read, so this loader could never see a frame it did not build.
        std::vector<std::string> f(7);
        size_t start = 0;
        for (int i = 0; i < 7 && start <= line.size(); ++i)
        {
            const size_t comma = line.find(',', start);
            f[i]               = line.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
            start              = comma == std::string::npos ? line.size() + 1 : comma + 1;
        }
        Row r;
        r.x     = std::strtof(f[0].c_str(), nullptr);
        r.y     = std::strtof(f[1].c_str(), nullptr);
        r.w     = std::strtof(f[2].c_str(), nullptr);
        r.h     = std::strtof(f[3].c_str(), nullptr);
        r.name  = f[5];
        r.image = f[6];
        out.push_back(r);
    }
    return out;
}

const Row* find(const std::vector<Row>& rows, const std::string& name)
{
    for (const Row& r : rows)
        if (r.name == name)
            return &r;
    return nullptr;
}

struct Dungeon
{
    std::string chamber, name;
    int sort = 0;
    std::string id, banner;
};

std::vector<Dungeon> readIndex()
{
    std::vector<Dungeon> out;
    std::ifstream in(res::path(kIndexPath));
    if (!in)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("VORTEX: index MISSING %s", kIndexPath), {{"logical", kIndexPath}, {"kind", "file"}});
        return out;
    }
    std::string line;
    while (std::getline(in, line))
    {
        if (line.empty() || line[0] == '#')
            continue;
        std::stringstream ss(line);
        std::string area, sortS;
        Dungeon d;
        std::getline(ss, area, '\t');
        std::getline(ss, d.chamber, '\t');
        std::getline(ss, sortS, '\t');
        std::getline(ss, d.id, '\t');
        std::getline(ss, d.name, '\t');
        std::getline(ss, d.banner, '\t');
        if (d.id == "dungeonId")  // the header row
            continue;
        d.sort = std::atoi(sortS.c_str());
        out.push_back(d);
    }
    return out;
}

// One mission row of the list (`layout_questList`): the dungeon it belongs to, the id the next scene takes, its
// localised name and the two numbers the row draws. Derived by `tools/vortex_index.py` from F_MISSION_MST.
struct Mission
{
    std::string dungeon, id, name;
    int sort       = 0;
    int difficulty = 0;
};

std::vector<Mission> readMissions()
{
    std::vector<Mission> out;
    std::ifstream in(res::path(kMissionIndexPath));
    if (!in)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("VORTEX: mission index MISSING %s", kMissionIndexPath),
                   {{"logical", kMissionIndexPath}, {"kind", "file"}});
        return out;
    }
    std::string line;
    while (std::getline(in, line))
    {
        if (line.empty() || line[0] == '#')
            continue;
        std::stringstream ss(line);
        std::string dungeon, id, sortS, name, difficulty;
        std::getline(ss, dungeon, '\t');
        std::getline(ss, id, '\t');
        std::getline(ss, sortS, '\t');
        std::getline(ss, name, '\t');
        std::getline(ss, difficulty, '\t');
        if (id == "missionId")
            continue;
        Mission m;
        m.dungeon    = dungeon;
        m.id         = id;
        m.sort       = std::atoi(sortS.c_str());
        m.name       = name;
        m.difficulty = std::atoi(difficulty.c_str());
        out.push_back(m);
    }
    return out;
}

// The missions of one dungeon, in the client's list order (the master's id order, which the index preserves).
std::vector<Mission> missionsOf(const std::vector<Mission>& all, const std::string& dungeon)
{
    std::vector<Mission> out;
    for (const Mission& m : all)
        if (m.dungeon == dungeon)
            out.push_back(m);
    return out;
}

// One objective row (`tools/host/challenge_index.tsv`) -- the same rows the result report-out draws.
struct Objective
{
    std::string id, name, reward;
    int seq = 0;
};

std::vector<Objective> objectivesOf(int missionId)
{
    std::vector<Objective> out;
    std::ifstream in(res::path("host/challenge_index.tsv"));
    if (!in)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("VORTEX: challenge index MISSING %s", "host/challenge_index.tsv"),
                   {{"logical", "host/challenge_index.tsv"}, {"kind", "file"}});
        return out;
    }
    const std::string want = std::to_string(missionId);
    std::string line;
    while (std::getline(in, line))
    {
        if (line.empty() || line[0] == '#' || line.rfind("missionId", 0) == 0)
            continue;
        std::stringstream ss(line);
        std::string mission, id, seq, name, reward;
        std::getline(ss, mission, '\t');
        std::getline(ss, id, '\t');
        std::getline(ss, seq, '\t');
        std::getline(ss, name, '\t');
        std::getline(ss, reward, '\t');
        if (mission != want)
            continue;
        Objective o;
        o.id     = id;
        o.seq    = std::atoi(seq.c_str());
        o.name   = name;
        o.reward = reward;
        out.push_back(o);
    }
    return out;
}

// `dX6cor8j` is `kind:id:count`; kind 50 is lapis. Anything else keeps its kind, not an invented item name.
std::string rewardLabel(const std::string& reward)
{
    int kind = 0, count = 0;
    if (std::sscanf(reward.c_str(), "%d:%*d:%d", &kind, &count) != 2 || count <= 0)
        return {};
    return (kind == 50 ? std::string("Lapis") : "Item") + " x" + std::to_string(count);
}

ax::DrawNode* rect(const ax::Vec2& at, const ax::Vec2& size, const ax::Color& c)
{
    auto* d = ax::DrawNode::create();
    d->drawSolidRect(at, at + size, c);
    return d;
}

// The client's common ground, from the chrome module: `layout_login_bonus` places `common_bg.png` in a
// 640x1136 row, so the sprite is scaled to the screen box (the layout's own convention).
bool addCommonBg(UiSlotHost& host, const ax::Vec2& win)
{
    return drawCommonGround(host, win);
}

// `setHeaderSectionLine`/`setFooterSectionLine` keep the shared bar's edge lines after the bars slide out:
// top = the header row at 0,0 drawn as-is; bottom = the footer row at 640,1100 rotated 180 (the home's).
ax::Sprite* addSectionLine(UiSlotHost& host, const ax::Vec2& win, bool top)
{
    auto* line = ax::Sprite::createWithSpriteFrameName("header_DecoFrame.png");
    if (line == nullptr)
    {
        if (logx::once("header_DecoFrame.png"))
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       "VORTEX: section-line frame header_DecoFrame.png UNRESOLVED",
                       {{"logical", "header_DecoFrame.png"}, {"kind", "sprite_frame"}});
        return nullptr;
    }
    const ax::Size fs = line->getContentSize();
    if (fs.width <= 0 || fs.height <= 0)
        return nullptr;
    line->setScale(win.x / fs.width, 34.0f / fs.height);
    // Hand-authored chrome on slot 104, in LAYOUT space: the top line's box is layout y 0..34 (its (0,0)
    // anchor on the bottom edge); the footer line's old scene y=36 is layout y = win.y - 36.
    const auto bottomEdge = top ? 34.0f : win.y - 36.0f;
    layout::placeNodeAnchor(line, layout::LayoutFrame::root(win.y), {0.0f, bottomEdge}, {0.0f, 0.0f});
    line->setFlippedX(!top);
    line->setFlippedY(!top);
    host.slot(104)->addChild(line, 200);
    printf("VORTEX: %s section line at y=%.0f (%s)\n", top ? "header" : "footer", line->getPositionY(),
           top ? "drawn as-is at the top edge" : "mirrored at the footer edge");
    return line;
}

ax::Label* label(const std::string& text, float size, const ax::Color32& c)
{
    return ClientText::createLabel(text, size, c);
}

// Five category tabs and ONE row per AREA. It has NO shared header: `GateScene::onSceneVisible` 0x2199648
// slides slot 104 out, so the absent header is an action; the bar here is the screen's own sub-header.
struct GateScreen : UiScreen
{
    std::function<void()> onExit;
    std::function<void()> onEnterChamber;
    UiScene* ui            = nullptr;  // the gate content (tabs, banner, right buttons)
    UiScene* sub           = nullptr;  // the legacy rectangle Back + green plate (`makeLegacySubHeader`)
    ax::Sprite* topLine    = nullptr;  // the header section line, slid with the top bar
    ax::Sprite* bottomLine = nullptr;
    int tab                = 0;  // the client's initial tab: Event (the strip's visual slot 0)
    ax::Vec2 bannerHome{};       // the area banner's layout positions for the tab list slide
    ax::Vec2 bannerLineHome{};
    bool bannerHomeSet = false;

    explicit GateScreen(std::function<void()> exit) : onExit(std::move(exit)) {}
    const char* debugName() const override { return "vortex-gate"; }
    const char* subHeaderKey() const override { return "Dimensional Vortex|default"; }

    static const char* tabRow(int i)
    {
        static const char* kRows[5] = {"gate_tab_event", "gate_tab_training", "gate_tab_special", "gate_tab_enemy",
                                       "gate_tab_ordeal"};
        return (i >= 0 && i < 5) ? kRows[i] : "";
    }

    void selectTab(int i, bool animate = false)
    {
        if (ui == nullptr)
            return;
        const int previous            = tab;
        static const char* kIdle[5]   = {"spd_tab_event1.png", "spd_tab_training1.png", "spd_tab_special1.png",
                                         "spd_tab_enemy1.png", "spd_tab_trial1.png"};
        static const char* kActive[5] = {"spd_tab_event2.png", "spd_tab_training2.png", "spd_tab_special2.png",
                                         "spd_tab_enemy2.png", "spd_tab_trial2.png"};
        tab                           = std::max(0, std::min(i, 4));
        for (int k = 0; k < 5; ++k)
            if (ui->firstNode(tabRow(k)))
                ui->setRowFrame(tabRow(k), k == tab ? kActive[k] : kIdle[k]);
        // Only the Nemeses tab's areas are derived (`tools/host/vortex_index.tsv` holds area 899); the other
        // tabs are served by `SpDungeonCondMst`, which this host does not hold. An empty list is the fact.
        const bool nemeses = tab == 3;
        // `GateScene::refreshLayout` 0x2199a08 -> `slideInListLayer` 0x219a09c -> `GameScene::slideLayer`:
        // the area list slides, it does not cut. The host's list is the single area banner/line.
        if (animate && bannerHomeSet && previous != tab)
        {
            const float w        = probeResW();
            const auto slideNode = [this, w, nemeses](const char* row, const ax::Vec2& home) {
                auto* n = ui->firstNode(row);
                if (n == nullptr)
                    return;
                n->stopAllActions();
                if (nemeses)
                {
                    n->setVisible(true);
                    n->setPosition({home.x + w, home.y});
                    n->runAction(ax::MoveTo::create(kSlideDuration, home));
                }
                else if (n->isVisible())
                {
                    n->runAction(ax::Sequence::create(ax::MoveTo::create(kSlideDuration, {home.x + w, home.y}),
                                                      ax::CallFunc::create([n]() { n->setVisible(false); }), nullptr));
                }
            };
            slideNode("gate_banner", bannerHome);
            slideNode("gate_banner_line", bannerLineHome);
        }
        ui->setRowVisible("gate_banner", nemeses);
        ui->setRowVisible("gate_banner_line", nemeses);
        if (!bannerHomeSet)
        {
            if (auto* n = ui->firstNode("gate_banner"))
                bannerHome = n->getPosition();
            if (auto* n = ui->firstNode("gate_banner_line"))
                bannerLineHome = n->getPosition();
            bannerHomeSet = true;
        }
        printf("VORTEX: tab '%s' selected (strip slot %d); area rows %s\n", tabRow(tab), tab,
               nemeses ? "= 1 (area 899)" : "NOT DERIVED for this tab (the server's SpDungeonCondMst)");
        fflush(stdout);
    }

    void build(UiSlotHost& host) override
    {
        loadOnce();
        host.setOrigin({0.0f, 0.0f});
        const ax::Vec2 win = {probeResW(), probeResH()};
        if (!addCommonBg(host, win))
            host.slot(0)->addChild(rect({0, 0}, win, ax::Color(0.04f, 0.05f, 0.09f, 1.0f)));

        UiLayoutConfig cfg;
        cfg.tag             = "VORTEX_GATE";
        const std::string L = kLayoutRoot;
        cfg.csvs      = {layoutFamilyCsv(L + "gate/", "layout_gate"), res::file(L + "gate/", "layout_gate_tab.csv"),
                         res::file(L + "gate/", "layout_gate_banner.csv")};
        cfg.sections  = {{cfg.csvs[1], "gate_tab_offset"}, {cfg.csvs[2], "gate_banner_offset"}};
        cfg.designH   = probeResH();
        cfg.fontPath  = ClientText::defaultFontPath();
        cfg.assetDirs = {kSpecialDir, kCommonDir, kWindowDir, kQuestDir, kAreaPack};
        cfg.atlases   = {{"special.plist", "special.png"},
                         {"common.plist", "common.png"},
                         {"quest3.plist", "quest3.png"},
                         {"quest_ext3.plist", "quest_ext3.png"},
                         {"gacha.plist", "gacha.png"}};
        // The tab bar's frame is WRITTEN by code (`common_tab_bg.png`, 0x21967fc), not the CSV's
        // `gacha_tab_bg.png`; the outer's `dungeon_banner` is a dummy row this screen never builds.
        cfg.frameAliases["gacha_tab_bg.png"] = "common_tab_bg.png";
        cfg.hidden                           = {"dungeon_banner",           "world_icon",
                                                "another_world_icon",       "gate_banner_node",
                                                "gate_banner_balloon_half", "gate_banner_rest_time",
                                                "gate_banner_rest_time_bg", "gate_banner_rest_time_label",
                                                "gate_banner_new",          "gate_banner_period"};
        // The two right-hand buttons sit ON the bar in the capture, so raise them above the outer's paint order.
        cfg.zRows["seal_area_icon"] = 10;
        cfg.zRows["home_icon"]      = 10;
        ui                          = UiScene::create(cfg);
        if (ui == nullptr)
        {
            printf("VORTEX: GateScene build FAILED (layout %s)\n", cfg.csvs[0].c_str());
            return;
        }
        ui->setButtonSe("se_system_common_ok_1");  // the tabs and the area banner are button presses
        host.slot(10)->addChild(ui);

        // `GateScene::initSubHeader` 0x219954c uses the OLD `setSubHeader`, and `onSceneVisible` 0x2199648
        // slides the shared bar out: the rectangle Back + green plate sits at content y=20 (layout 151 - 131).
        sub = makeLegacySubHeader("VORTEX_GATE_SUB", uiText("GATE"), -131.0f);
        if (sub != nullptr)
        {
            host.slot(UiSlotHost::kSubHeaderSlot)->addChild(sub);
            sub->setOnActivate([this](const std::string& row) {
                if (row != "sub_header_back_btn")
                    return;
                printf("VORTEX: Back -> home (GateScene::backScene 0x219bd74)\n");
                fflush(stdout);
                if (onExit)
                    onExit();
            });
        }

        // Area banner art (`SpDungeonCondMst+0xa0`, token 4yT7FUqj): area 899 = `spd_bn_top_00003.png`, with its
        // title; the shared bar slides out on the outer route (GateScene::onSceneVisible 0x2199648).
        topLine    = addSectionLine(host, win, true);
        bottomLine = addSectionLine(host, win, false);
        ui->setRowFrame("gate_banner", std::string(kAreaPack) + "spd_bn_top_00003.png");
        // `home_icon` is the Exchange (moogle) button in code 0x2196468; the CSV's `home_icon1.png` is a leftover.
        ui->setRowFrame("home_icon", "moogleking_icon1.png");
        selectTab(tab);  // the client keeps the selected tab across the dungeon visit

        // Every tappable row is code-registered: the layout has no `_touch_` names in this bundle, so the walk
        // would otherwise treat the art as inert and let a tap fall through to nothing.
        const auto hit = [this](const char* row) {
            if (const auto rect = ui->resolveRowRect(row, {}))
                ui->addTouchTarget(row, *rect);
            else
                printf("VORTEX: gate row '%s' has no rect - not tappable\n", row);
        };
        for (const char* r : {"seal_area_icon", "home_icon", "gate_banner"})
            hit(r);
        for (int i = 0; i < 5; ++i)
            hit(tabRow(i));
        ui->setOnActivate([this](const std::string& row) { activate(row); });
        printf(
            "VORTEX: GateScene (601) - 5 tabs + 1 area banner (area 899), sub-header '%s'; NO shared header "
            "(onSceneVisible 0x2199648 slides slot 104 out)\n",
            uiText("GATE").c_str());
        fflush(stdout);
    }

    void activate(const std::string& row)
    {
        if (row.rfind("gate_tab_", 0) == 0)
        {
            for (int i = 0; i < 5; ++i)
                if (row == tabRow(i))
                {
                    selectTab(i, true);  // `refreshLayout` -> `slideInListLayer`
                    return;
                }
        }
        if (row == "gate_banner")
        {
            printf("VORTEX: banner tap - Chamber of the Fallen -> the dungeon list (GateDungeonScene)\n");
            fflush(stdout);
            if (onEnterChamber)
                onEnterChamber();
            return;
        }
        // The two sub-header buttons are real destinations the client has (seal 101 / Exchange 102); this
        // host does not own those scenes yet, so the route is reported rather than swallowed.
        if (row == "seal_area_icon")
            printf("VORTEX: ROUTE -> the sealed chamber (seal_area_icon, tag 101; scene not modelled)\n");
        else if (row == "home_icon")
            printf("VORTEX: ROUTE -> Exchange (home_icon/moogleking, tag 102; scene not modelled)\n");
        fflush(stdout);
    }

    void setInput(bool on)
    {
        if (ui != nullptr)
            ui->setInputEnabled(on);
        if (sub != nullptr)
            sub->setInputEnabled(on);
    }

    // The client's slide into the dungeon: chrome left, banners right, the header line up (the reference capture).
    void playOut(float dur)
    {
        setInput(false);
        const float w               = probeResW();
        static const char* kLeft[]  = {"gate_tab_bg",    "gate_tab_event",  "gate_tab_training", "gate_tab_special",
                                       "gate_tab_enemy", "gate_tab_ordeal", "bottomline",        "shadow_line",
                                       "seal_area_icon", "home_icon"};
        static const char* kRight[] = {"gate_banner", "gate_banner_line"};
        for (const char* r : kLeft)
            if (auto* n = ui->firstNode(r))
                n->runAction(ax::MoveBy::create(dur, {-w, 0.0f}));
        for (const char* r : kRight)
            if (auto* n = ui->firstNode(r))
                n->runAction(ax::MoveBy::create(dur, {w, 0.0f}));
        if (sub != nullptr)
            sub->runAction(ax::MoveBy::create(dur, {-w, 0.0f}));
        if (topLine != nullptr)
            topLine->runAction(ax::MoveBy::create(dur, {0.0f, 80.0f}));
    }

    void playIn(float dur)
    {
        setInput(false);
        const float w               = probeResW();
        static const char* kLeft[]  = {"gate_tab_bg",    "gate_tab_event",  "gate_tab_training", "gate_tab_special",
                                       "gate_tab_enemy", "gate_tab_ordeal", "bottomline",        "shadow_line",
                                       "seal_area_icon", "home_icon"};
        static const char* kRight[] = {"gate_banner", "gate_banner_line"};
        const auto in               = [dur](ax::Node* n, float dx, float dy) {
            if (n == nullptr)
                return;
            const ax::Vec2 p = n->getPosition();
            n->setPosition(p.x + dx, p.y + dy);
            n->runAction(ax::MoveTo::create(dur, p));
        };
        for (const char* r : kLeft)
            in(ui->firstNode(r), -w, 0.0f);
        for (const char* r : kRight)
            in(ui->firstNode(r), w, 0.0f);
        in(sub, -w, 0.0f);
        in(topLine, 0.0f, 80.0f);
    }

    void teardown(UiSlotHost& host) override
    {
        if (ui != nullptr)
        {
            ui->removeFromParent();
            ui = nullptr;
        }
        if (sub != nullptr)
        {
            sub->removeFromParent();
            sub = nullptr;
        }
        if (topLine != nullptr)
            topLine->removeFromParent();
        if (bottomLine != nullptr)
            bottomLine->removeFromParent();
        topLine    = nullptr;
        bottomLine = nullptr;
        host.slot(1)->removeAllChildren();
        host.slot(UiSlotHost::kSubHeaderSlot)->removeAllChildren();
    }

    // The probe's input path for this screen (PROBE_VORTEX_TOUCH): the same down/up walk a pointer takes.
    void touchAt(float x, float y)
    {
        const auto tap = [x, y](UiScene* s) {
            if (s == nullptr)
                return;
            // The probe's point is scene space (y-up): convert once at this scene's own boundary.
            const auto p           = layout::fromScenePoint({x, y}, s->frame());
            const std::string took = s->handleTouchAt(p);
            printf("VORTEX_TOUCH: (%.0f,%.0f) -> %s\n", x, y, took.empty() ? "(nothing consumed it)" : took.c_str());
            s->handlePointerUp(p);
        };
        tap(ui);
        tap(sub);
        fflush(stdout);
    }
};

// The dungeon list: the 29 fallen trials of area 899. This is `GateDungeonScene`'s content, kept plain while
// the per-(area,dungeon) plate derivation is an open work item (the queue's step 3).
struct ChamberListScreen : UiScreen
{
    std::vector<Dungeon> rows;
    std::vector<Row> dungeonBanner, dungeonScene;
    std::function<void()> onBack;
    std::function<void()> onHome;
    std::function<void()> onMission;
    UiScene* sub          = nullptr;
    UiScene* header       = nullptr;
    ax::Node* chromeLayer = nullptr;
    ax::Node* listLayer   = nullptr;
    UiScrollList list;  // the shared `ScrlLayer`/`ScrlObjectList`/`ScrollBar` port: one scroll implementation
    bool inputEnabled = true;
    layout::LayoutRect homeRect, modeRect;
    int missionIndex = -1;
    int pressIndex   = -1;  // the row the current press started on (-1 = none)
    layout::LayoutPoint pressAt{};
    ax::Node* missionNode    = nullptr;
    ax::Sprite* missionPress = nullptr;

    ChamberListScreen()
    {
        dungeonBanner = readLayout(std::string(kLayoutRoot) + "gate/layout_gateDungeon_banner.csv");
        dungeonScene  = readLayout(layoutFamilyCsv(std::string(kLayoutRoot) + "gate/", "layout_gateDungeon"));
        for (const Dungeon& d : readIndex())
            if (d.chamber == "fallen")
                rows.push_back(d);
        printf("VORTEX: dungeon list %zu row(s) after the fallen filter; banner row '%s' %.0fx%.0f\n", rows.size(),
               find(dungeonBanner, "banner_area") ? "banner_area" : "(missing)",
               find(dungeonBanner, "banner_area") ? find(dungeonBanner, "banner_area")->w : 0.0f,
               find(dungeonBanner, "banner_area") ? find(dungeonBanner, "banner_area")->h : 0.0f);
    }

    const char* debugName() const override { return "chamber-list"; }
    const char* subHeaderKey() const override { return "Chamber of the Fallen|default"; }

    // The dungeon whose row the player opened; the mission list is built for it.
    const Dungeon* opened() const
    {
        return missionIndex >= 0 && missionIndex < static_cast<int>(rows.size()) ? &rows[missionIndex] : nullptr;
    }

    void build(UiSlotHost& host) override
    {
        loadOnce();
        // The shared header/footer live on the rack's chrome singleton (104/106).
        for (int s : {1, 100})
            host.slot(s)->removeAllChildren();
        chromeLayer = host.slot(UiSlotHost::kSubHeaderSlot);
        listLayer   = host.slot(11);
        host.setOrigin({0.0f, 0.0f});
        const ax::Vec2 win = {probeResW(), probeResH()};
        if (!addCommonBg(host, win))
            host.slot(0)->addChild(rect({0, 0}, win, ax::Color(0.08f, 0.10f, 0.18f, 1.0f)));
        // The top bar: `GateDungeonScene::onSceneVisible` 0x219f4e0 puts the shared header back and slides it
        // in, so the old sub-header moves DOWN to its authored y=151; its own `sub_header*` rows are hidden.
        header = host.chrome().ensureHeader();
        host.chrome().slideInHeader();
        host.chrome().slideOutFooter();

        // The legacy sub-header at its authored y=151: the same rectangle Back + green plate as the gate, and
        // `makeLegacySubHeader` supplies the held frame and the frame-sized baked "Back".
        sub = makeLegacySubHeader("VORTEX_LIST_SUB", "Chamber of the Fallen", 0.0f);
        if (sub != nullptr)
        {
            host.slot(UiSlotHost::kSubHeaderSlot)->addChild(sub);
            sub->setOnActivate([this](const std::string& row) {
                if (row == "sub_header_back_btn" && onBack)
                    onBack();
            });
        }
        addSectionLine(host, win, false);

        // The sub-header's right-hand pair from `layout_gateDungeon`: the mode switch (The Indignant) and Home.
        // The sheet is the advent list, so the switch uses the advent art, not the world-map one.
        const auto placeIcon = [&host, this](const char* row, const char* frame, layout::LayoutRect& out) {
            const Row* r = find(dungeonScene, row);
            if (r == nullptr)
                return;
            auto* icon = ax::Sprite::createWithSpriteFrameName(frame);
            if (icon == nullptr)
            {
                logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                           logx::fmt("VORTEX: dungeon icon '%s' frame '%s' unresolved", row, frame),
                           {{"logical", frame}, {"kind", "sprite_frame"}, {"row", row}});
                return;
            }
            // Hand-authored chrome on the sub-header slot: the CSV row IS a layout rect (top-left, y-down);
            // anchor the icon's bottom-left at the rect's bottom edge -- one boundary, no hand flip.
            layout::placeNodeAnchor(icon, layout::LayoutFrame::root(probeResH()), {r->x, r->y + r->h}, {0.0f, 0.0f});
            host.slot(UiSlotHost::kSubHeaderSlot)->addChild(icon);
            out = layout::LayoutRect{r->x, r->y, r->w, r->h};
        };
        placeIcon("world_icon", "advent_icon1_1.png", modeRect);
        placeIcon("home_icon", "home_icon1.png", homeRect);

        // The list: `clip_area`/`scrl_area`/`scrl_bar` from `layout_gateDungeon`; the banner row gives the
        // 240 px pitch and the 15 px top inset. Scrolling is the shared `ScrlLayer` port (UiScrollList).
        const Row* row       = find(dungeonBanner, "banner_area");
        const Row* clipRow   = find(dungeonScene, "clip_area");
        const Row* barRow    = find(dungeonScene, "scrl_bar");
        const Row* firstRow  = find(dungeonScene, "dungeon_banner");
        const float rowH     = row ? row->h : 240.0f;
        const float clipX    = clipRow ? clipRow->x : 0.0f;
        const float clipY    = clipRow ? clipRow->y : 260.0f;
        const float clipW    = clipRow ? clipRow->w : win.x;
        const float clipH    = clipRow ? clipRow->h : 800.0f;
        const float barX     = barRow ? barRow->x : 626.0f;
        const float barY     = barRow ? barRow->y : clipY;
        const float barW     = barRow ? barRow->w : 14.0f;
        const float barH     = barRow ? barRow->h : clipH;
        const float topInset = firstRow ? std::max(0.0f, firstRow->y - clipY) : 15.0f;
        // A layout CSV row is a TOP-LEFT rect; the scroller's Spec is layout-space too (top-left, y-down).
        UiScrollList::Spec spec;
        spec.frame     = layout::LayoutFrame::root(probeResH());
        spec.clip      = layout::LayoutRect{clipX, clipY, clipW, clipH};
        spec.bar       = layout::LayoutRect{barX, barY, barW, barH};
        spec.rowHeight = rowH;
        spec.topInset  = topInset;
        spec.barArtDir = kWindowDir;
        list.init(listLayer, spec);
        for (int i = 0; i < static_cast<int>(rows.size()); ++i)
        {
            auto* node               = ax::Node::create();
            const std::string banner = (rows[i].banner.empty() || rows[i].banner == "spd_bn_dummy.png")
                                           ? res::path(kDummyBanner)
                                           : std::string(kAreaPack) + rows[i].banner;
            auto* art                = ax::Sprite::create(banner);
            if (art != nullptr)
            {
                art->setAnchorPoint({0.0f, 0.0f});
                art->setPosition({0.0f, 0.0f});
                node->addChild(art);
            }
            else
            {
                logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                           logx::fmt("VORTEX: row banner '%s' UNRESOLVED", banner.c_str()),
                           {{"logical", banner}, {"kind", "file"}});
                node->addChild(rect({0, 0}, {clipW, rowH}, ax::Color(0.13f, 0.13f, 0.17f, 1.0f)));
            }
            if (auto* line = ax::Sprite::createWithSpriteFrameName("spd_line.png"))
            {
                line->setAnchorPoint({0.0f, 0.0f});
                line->setPosition({0.0f, 235.0f});
                node->addChild(line, 1);
            }
            // The reference is the chain-only state: condType 4 with no in-session mission (`nomask`). The
            // Intangir is the one row opened this pass; `spd_bn_lock_mask` is the condType-0 dim, not drawn.
            const bool isMission = rows[i].id == "89931";
            const bool locked    = !isMission;
            if (isMission)
            {
                missionIndex = i;
                missionNode  = node;
                missionPress = ax::Sprite::createWithSpriteFrameName("spd_bn_press.png");
                if (missionPress != nullptr)
                {
                    missionPress->setAnchorPoint({0.0f, 0.0f});
                    missionPress->setPosition({0.0f, 0.0f});
                    missionPress->setVisible(false);
                    node->addChild(missionPress, 3);
                }
            }
            if (locked)
            {
                // `spd_bn_lock_mask.png` (640x240, black <=50%) is the dim over a locked banner --
                // `GateDungeonScene::setListLayout` 0x219de0c. `PROBE_VORTEX_NOMASK=1` is the A/B without it.
                if (std::getenv("PROBE_VORTEX_NOMASK") == nullptr)
                    if (auto* mask = ax::Sprite::createWithSpriteFrameName("spd_bn_lock_mask.png"))
                    {
                        mask->setAnchorPoint({0.0f, 0.0f});
                        mask->setPosition({0.0f, 0.0f});
                        node->addChild(mask, 1);
                    }
                if (auto* chain = ax::Sprite::createWithSpriteFrameName("spd_bn_lock_nomask.png"))
                {
                    chain->setAnchorPoint({0.0f, 0.0f});
                    chain->setPosition({0.0f, 0.0f});
                    node->addChild(chain, 2);
                }
            }
            // Row i's top lands on layout y = inset + i×pitch inside the content's top-origin frame
            // (placeContentNode: the scroller's own placement boundary).
            list.placeContentNode(node, {0.0f, topInset + static_cast<float>(i) * rowH}, {clipW, rowH}, {0.0f, 0.0f});
        }
        list.setRows(static_cast<int>(rows.size()));
        printf("VORTEX: list clip %.0fx%.0f at (%.0f,%.0f), pitch %.0f, %zu rows, max scroll %.0f, bar x=%.0f\n", clipW,
               clipH, clipX, clipY, rowH, rows.size(), list.maxScroll(), barX);
        inputEnabled = true;
        host.dump(debugName());
    }

    float scrollPx() const { return list.scrollPx(); }
    float maxScroll() const { return list.maxScroll(); }

    void scrollBy(float d) { list.scrollBy(d); }

    void updateScroll(float dt) { list.update(dt); }

    bool isDragging() const { return list.isDragging(); }

    bool startDrag(layout::LayoutPoint p)
    {
        if (!inputEnabled || !list.startDrag(p))
            return false;
        pressIndex = list.rowAt(p);
        pressAt    = p;
        setMissionPressed(pressIndex == missionIndex);
        // The log keeps the SCENE point the caller handed in -- the probe's own coordinates.
        const ax::Vec2 sp = layout::toScenePoint(p, layout::LayoutFrame::root(probeResH()));
        printf("VORTEX_SCROLL: start (%.0f,%.0f) row=%d, max=%.0f\n", sp.x, sp.y, pressIndex, list.maxScroll());
        return true;
    }

    void dragTo(layout::LayoutPoint p)
    {
        list.dragTo(p);
        // `ScrlLayer::isScrl`'s button-vs-scroll split: past the deadzone the press is a scroll, not a tap.
        if (std::fabs(p.x - pressAt.x) > 10.0f || std::fabs(p.y - pressAt.y) > 10.0f)
            setMissionPressed(false);
    }

    bool endDrag(layout::LayoutPoint p)
    {
        const bool tap = list.endDrag(p);
        setMissionPressed(false);
        pressIndex = -1;
        printf("VORTEX_SCROLL: end at %.0f/%.0f%s\n", list.scrollPx(), list.maxScroll(), tap ? " (tap)" : "");
        return tap;
    }

    void cancelDrag()
    {
        list.cancelDrag();
        pressIndex = -1;
        setMissionPressed(false);
    }

    void setMissionPressed(bool on)
    {
        if (missionPress != nullptr)
            missionPress->setVisible(on);
    }

    // A tap is a press that never left the deadzone and began on the one opened row.
    bool tapMission(const layout::LayoutPoint& p) const
    {
        return pressIndex == missionIndex && std::fabs(p.x - pressAt.x) <= 10.0f && std::fabs(p.y - pressAt.y) <= 10.0f;
    }

    bool hitHome(const layout::LayoutPoint& p) const { return homeRect.contains(p); }
    bool hitMode(const layout::LayoutPoint& p) const { return modeRect.contains(p); }
    // The probe taps the legacy sub-header's Back; the live pointer listener is the UiScene's own.
    void touchAt(float x, float y)
    {
        if (!inputEnabled)
            return;
        // The probe's point is scene space (y-up); every screen in this chain is authored at
        // designH = probeResH(), so ONE root-frame conversion serves the list and the sub-header alike.
        const auto p = layout::fromScenePoint({x, y}, layout::LayoutFrame::root(probeResH()));
        if (startDrag(p))
        {
            const bool tap = tapMission(p);
            endDrag(p);
            if (tap && onMission)
                onMission();
            return;
        }
        if (hitHome(p) && onHome)
        {
            onHome();
            return;
        }
        if (hitMode(p))
        {
            printf("VORTEX: The Indignant switch (advent mode) - the separate chamber is not derived yet\n");
            return;
        }
        if (sub != nullptr)
        {
            const std::string took = sub->handleTouchAt(p);
            printf("VORTEX_TOUCH: (%.0f,%.0f) -> %s\n", x, y, took.empty() ? "(nothing consumed it)" : took.c_str());
            sub->handlePointerUp(p);
            fflush(stdout);
        }
    }

    void setInput(bool on)
    {
        inputEnabled = on;
        if (header != nullptr)
            header->setInputEnabled(on);
        if (sub != nullptr)
            sub->setInputEnabled(on);
    }

    // `GateDungeonScene::slideOutListLayer` 0x21a106c: the list layers move x=0 -> x=+W (right), and the
    // chrome/sub-header leaves left. The shared header is not part of this move.
    void playOutList(float dur)
    {
        setInput(false);
        const float w = probeResW();
        if (chromeLayer != nullptr)
            chromeLayer->runAction(ax::MoveBy::create(dur, {-w, 0.0f}));
        if (listLayer != nullptr)
            listLayer->runAction(ax::MoveBy::create(dur, {w, 0.0f}));
    }

    // `GateDungeonScene::slideInListLayer` 0x219f950: the list comes back from the right, the chrome from
    // the left; the header stays.
    void playInList(float dur)
    {
        setInput(false);
        const float w = probeResW();
        const auto in = [dur](ax::Node* n, float dx) {
            if (n == nullptr)
                return;
            const ax::Vec2 p = n->getPosition();
            n->setPosition(p.x + dx, p.y);
            n->runAction(ax::MoveTo::create(dur, p));
        };
        in(chromeLayer, -w);
        in(listLayer, w);
    }

    // The user's capture: the header rises, the back/chrome leave left, the banners leave right.
    void playOut(float dur)
    {
        setInput(false);
        const float w = probeResW();
        if (header != nullptr)
            header->runAction(ax::MoveBy::create(dur, {0.0f, 80.0f}));
        if (chromeLayer != nullptr)
            chromeLayer->runAction(ax::MoveBy::create(dur, {-w, 0.0f}));
        if (listLayer != nullptr)
            listLayer->runAction(ax::MoveBy::create(dur, {w, 0.0f}));
    }

    // The forward transition's incoming half: header down, back/chrome from the left, banners from the right.
    void playIn(float dur)
    {
        setInput(false);
        const float w = probeResW();
        const auto in = [dur](ax::Node* n, float dx, float dy) {
            if (n == nullptr)
                return;
            const ax::Vec2 p = n->getPosition();
            n->setPosition(p.x + dx, p.y + dy);
            n->runAction(ax::MoveTo::create(dur, p));
        };
        in(header, 0.0f, 80.0f);
        in(chromeLayer, -w, 0.0f);
        in(listLayer, w, 0.0f);
    }

    void teardown(UiSlotHost& host) override
    {
        if (sub != nullptr)
        {
            sub->removeFromParent();
            sub = nullptr;
        }
        header      = nullptr;
        chromeLayer = nullptr;
        listLayer   = nullptr;
        list        = UiScrollList{};
        pressIndex  = -1;
        for (int s : {1, 100})
            host.slot(s)->removeAllChildren();
    }
};

// The mission list (`GateMissionScene`): the selected dungeon's missions, one `layout_questList` row each, at the
// layout's own 168 px pitch. The row is `quest_plate1_hardest` with the NEW/continue/rank/stars overlays; Back returns.
struct MissionScreen : UiScreen
{
    std::function<void()> onBack;
    std::function<void(int)> onNext;  // the mission row -> MissionChallengeScene (the mission id)
    std::string title = "Attack of the Intangir";
    std::string subKey;             // the sub-header's identity, title + "|map"
    std::vector<Mission> missions;  // the selected dungeon's rows, set by the Flow before the change
    std::vector<UiScene*> quests;   // one scene per mission row, so each carries its own texts
    UiScene* sub    = nullptr;
    UiScene* header = nullptr;
    ax::Vec2 subHome{};

    const char* debugName() const override { return "vortex-mission"; }
    const char* subHeaderKey() const override { return subKey.c_str(); }

    void setDungeon(const std::string& dungeonName, std::vector<Mission> rows)
    {
        title    = dungeonName.empty() ? "Missions" : dungeonName;
        subKey   = title + "|map";
        missions = std::move(rows);
    }

    void build(UiSlotHost& host) override
    {
        loadOnce();
        for (int s : {1, 100})
            host.slot(s)->removeAllChildren();
        quests.clear();
        host.setOrigin({0.0f, 0.0f});
        const ax::Vec2 win = {probeResW(), probeResH()};
        if (!addCommonBg(host, win))
            host.slot(0)->addChild(rect({0, 0}, win, ax::Color(0.08f, 0.10f, 0.18f, 1.0f)));

        header = host.chrome().ensureHeader();
        host.chrome().slideInHeader();
        host.chrome().ensureFooter();
        host.chrome().slideInFooter();

        // The plate is the layout's own GREEN `pagetitlebg.png`: `GateMissionScene::onSceneVisible` 0x21a45b4
        // never calls `setSubHeaderUiBg` (0x21ac4dc has no caller), so the red `advent_pagetitle.png` swap is out.
        sub = makeLegacySubHeader("VORTEX_MISSION_SUB", title.c_str(), 0.0f, nullptr);
        if (sub != nullptr)
        {
            host.slot(UiSlotHost::kSubHeaderSlot)->addChild(sub);
            sub->setOnActivate([this](const std::string& row) {
                if (row == "sub_header_back_btn" && onBack)
                    onBack();
            });
        }
        const auto icon = [&host](const char* frame, layout::LayoutRect box) {
            auto* sprite = ax::Sprite::createWithSpriteFrameName(frame);
            if (sprite == nullptr)
            {
                logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                           logx::fmt("VORTEX: mission icon '%s' UNRESOLVED", frame),
                           {{"logical", frame}, {"kind", "sprite_frame"}});
                return;
            }
            // Hand-authored chrome: the box is LAYOUT space; anchor bottom-left at its bottom edge.
            layout::placeNodeAnchor(sprite, layout::LayoutFrame::root(probeResH()), box.bottomLeft(), {0.0f, 0.0f});
            host.slot(UiSlotHost::kSubHeaderSlot)->addChild(sprite);
        };
        icon("worldmap_icon1.png", layout::LayoutRect{424.0f, 150.0f, 104.0f, 104.0f});
        icon("home_icon1.png", layout::LayoutRect{536.0f, 150.0f, 104.0f, 104.0f});

        UiLayoutConfig cfg;
        cfg.tag       = "VORTEX_MISSION_ROW";
        cfg.designH   = probeResH();
        cfg.fontPath  = ClientText::defaultFontPath();
        cfg.csvs      = {res::path(kQuestListCsv)};
        cfg.assetDirs = {kQuestBaseDir, kQuestDir};
        cfg.atlases   = {{std::string(kQuestBaseDir) + "quest.plist", std::string(kQuestBaseDir) + "quest.png"},
                         {std::string(kQuestDir) + "quest_ext3.plist", std::string(kQuestDir) + "quest_ext3.png"}};
        cfg.hidden    = {"period_area",         "mission_lock_time_area", "mission_lock_icon", "mission_lock_item_icon",
                         "label_challenge_num", "label_extra_challenges", "campaign_area",     "point_icon_wave",
                         "label_point_wave"};
        // Align 4 here is `sgTagString`'s left + box-v-middle (0x124/0x248; table 0x2f31b70): the row's mid-line,
        // which `ay` names and `align = 4` centres on (UiScene's nodeY is the box top, so the pair is required).
        cfg.labelSpecs["label_missionname"].ay           = 0.5f;
        cfg.labelSpecs["label_missionname"].align        = 4;  // our enum's v-centre: box centred ON that line
        cfg.labelSpecs["label_missionname"].hasFontSize  = true;
        cfg.labelSpecs["label_missionname"].pointSize    = 23;
        cfg.labelSpecs["label_require_item"].ay          = 0.5f;
        cfg.labelSpecs["label_require_item"].align       = 4;
        cfg.labelSpecs["label_require_item"].hasFontSize = true;
        cfg.labelSpecs["label_require_item"].pointSize   = 19;

        constexpr float kRowPitch = 168.0f;  // the layout's own row height (0,16,640,168)
        for (std::size_t i = 0; i < missions.size(); ++i)
        {
            const Mission& m      = missions[i];
            UiLayoutConfig rowCfg = cfg;
            rowCfg.texts          = {{"label_missionname", m.name},
                                     {"label_require_item", std::to_string(m.difficulty == 0 ? 1 : m.difficulty)}};
            // Energy / battles / rank cap are unread per mission; only the video-checked row carries the pass's
            // values, and a different mission hides them rather than inventing numbers.
            if (m.id != "8991101")
            {
                for (const char* r : {"label_point", "point_icon", "wave_num", "wave_icon", "quest_bonus_rank_limit"})
                    rowCfg.hidden.push_back(r);
            }
            else
            {
                rowCfg.texts["label_point"]            = "0";
                rowCfg.texts["wave_num"]               = "1";
                rowCfg.texts["quest_bonus_rank_limit"] = "50";
            }
            auto* quest = UiScene::create(rowCfg);
            if (quest == nullptr)
                continue;
            quest->setButtonSe("se_system_common_ok_1");  // the mission plate is the screen's one button
            quest->setPosition({0.0f, -241.0f - kRowPitch * static_cast<float>(i)});
            host.slot(1)->addChild(quest);
            quests.push_back(quest);
            quest->setRowFrame("list_frame", "quest_plate1_hardest.png");
            for (const char* r : {"chl_star1", "chl_star2", "chl_star3"})
                quest->setRowFrame(r, "quest_missionstar_silver_mini.png");
            // The 50 sits on the gold "Till rank" pill; the layout's default white is invisible there.
            if (auto* n = quest->firstNode("quest_bonus_rank_limit"))
                if (auto* l = dynamic_cast<ax::Label*>(n))
                    l->setTextColor(ax::Color32(60, 40, 20, 255));
            // The row is the whole 640x168 plate; the client's `MissionChallengeScene` is the next scene.
            quest->setOnActivate([this, id = m.id](const std::string& row) {
                if (row == "mission_row" && onNext)
                    onNext(std::atoi(id.c_str()));
            });
            if (const auto rowRect = quest->resolveRowRect("list_frame", {}))
                quest->addTouchTarget("mission_row", *rowRect);
            // The difficulty is a CODE-built pair: `quest_level.png` at the label row's origin, scaled to the
            // row's height (68x30 here), and the text 4 px to its right (x = icon width + 4).
            if (const auto dr = quest->resolveRowRect("label_require_item", {}))
            {
                auto* icon = ax::Sprite::createWithSpriteFrameName("quest_level.png");
                if (icon != nullptr)
                {
                    const float w   = icon->getContentSize().width;
                    auto* labelNode = quest->firstNode("label_require_item");
                    // The 30 px word sits MIDDLE-LEFT on the text's centre line (its glyphs match the number's),
                    // and the number starts 4 px past its right edge.
                    icon->setAnchorPoint({0.0f, 0.5f});
                    if (auto* l = dynamic_cast<ax::Label*>(labelNode))
                    {
                        const float fs = l->getContentSize().height * ClientText::designScale();
                        icon->setPosition({dr->x, l->getPositionY() + fs * 0.5f});
                        l->setPositionX(dr->x + w + 4.0f);
                    }
                    else
                        layout::placeNodeAnchor(icon, quest->frame(), {dr->x, dr->center().y}, {0.0f, 0.5f});
                    quest->addChild(icon, 5);  // above the plate: same z would put it under setRowFrame's copy
                }
                else if (logx::once("quest_level.png"))
                    logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                               "VORTEX: quest_level.png UNRESOLVED - the difficulty text keeps the row's x",
                               {{"logical", "quest_level.png"}, {"kind", "sprite_frame"}});
            }
            // The NEW badge flashes: `GameUtils::setAnimeFlashing` 0x19f658c builds
            // RepeatForever(Sequence(DelayTime(0.6), FadeOut(0.3), FadeIn(0.3))) -- call site 0x21a61e0.
            if (auto* n = quest->firstNode("frame_icon"))
                if (auto* sp = dynamic_cast<ax::Sprite*>(n))
                    sp->runAction(ax::RepeatForever::create(ax::Sequence::create(
                        ax::DelayTime::create(0.6f), ax::FadeOut::create(0.3f), ax::FadeIn::create(0.3f), nullptr)));
            printf("VORTEX: mission row %s '%s' difficulty %d at y %.0f\n", m.id.c_str(), m.name.c_str(), m.difficulty,
                   -241.0f - kRowPitch * static_cast<float>(i));
        }
        printf("VORTEX: mission list '%s': %zu row(s) + World/Home pair\n", title.c_str(), quests.size());
        if (sub != nullptr)
            subHome = sub->getPosition();
        host.dump(debugName());
    }

    void setInput(bool on)
    {
        if (sub != nullptr)
            sub->setInputEnabled(on);
        if (header != nullptr)
            header->setInputEnabled(on);
        for (auto* q : quests)
            if (q != nullptr)
                q->setInputEnabled(on);
    }

    void touchAt(float x, float y)
    {
        // Each row's scene sits at its own y; the probe's scene point goes through the node transform,
        // then the one fromScenePoint boundary into layout.
        const auto root = layout::LayoutFrame::root(probeResH());
        for (auto* q : quests)
        {
            if (q == nullptr)
                continue;
            const auto p           = layout::fromScenePoint(q->convertToNodeSpace({x, y}), root);
            const std::string took = q->handleTouchAt(p);
            printf("VORTEX_MISSION_TOUCH: (%.0f,%.0f) -> %s\n", x, y,
                   took.empty() ? "(nothing consumed it)" : took.c_str());
            q->handlePointerUp(p);
            if (!took.empty())
                return;
        }
        if (sub == nullptr)
            return;
        const auto sp          = layout::fromScenePoint({x, y}, root);
        const std::string took = sub->handleTouchAt(sp);
        printf("VORTEX_MISSION_TOUCH: (%.0f,%.0f) -> %s\n", x, y,
               took.empty() ? "(nothing consumed it)" : took.c_str());
        sub->handlePointerUp(sp);
    }

    void teardown(UiSlotHost& host) override
    {
        for (int s : {1, 100})
            host.slot(s)->removeAllChildren();
        sub    = nullptr;
        header = nullptr;
        quests.clear();
    }
};

// The mission-challenge page (`MissionChallengeScene`, the client's next scene after the mission list): the
// shipped `F_CHALLENGE_MST` rows for 8991101, and next the battle-prep handoff (the departure page, not built).
struct ChallengeScreen : UiScreen
{
    std::function<void()> onBack;
    std::function<void()> onHome;
    std::function<void()> onNext;
    UiScene* sub    = nullptr;
    UiScene* header = nullptr;
    UiScene* panel  = nullptr;
    std::vector<UiScene*> rows;
    ax::Vec2 subHome{};
    ax::Vec2 panelHome{};
    std::vector<ax::Vec2> rowHomes;
    int missionId           = 8991101;  // the row the list opened; only its challenge rows are staged
    std::string missionName = "Attack of the Intangir";
    std::string subKey      = "Attack of the Intangir|map";

    const char* debugName() const override { return "vortex-challenge"; }
    const char* subHeaderKey() const override { return subKey.c_str(); }

    void setMission(int id)
    {
        missionId = id;
        for (const Mission& m : readMissions())
            if (m.id == std::to_string(id))
            {
                missionName = m.name;
                break;
            }
        subKey = missionName + "|map";
    }

    void build(UiSlotHost& host) override
    {
        loadOnce();
        for (int s : {1, 100, 105})
            host.slot(s)->removeAllChildren();
        host.setOrigin({0.0f, 0.0f});
        const ax::Vec2 win = {probeResW(), probeResH()};
        if (!addCommonBg(host, win))
            host.slot(0)->addChild(rect({0, 0}, win, ax::Color(0.08f, 0.10f, 0.18f, 1.0f)));

        header = host.chrome().ensureHeader();
        host.chrome().slideInHeader();
        host.chrome().ensureFooter();
        host.chrome().slideInFooter();

        sub = makeLegacySubHeader("VORTEX_CHALLENGE_SUB", missionName.c_str(), 0.0f, "locationnamebg.png");
        if (sub != nullptr)
        {
            host.slot(UiSlotHost::kSubHeaderSlot)->addChild(sub);
            sub->setOnActivate([this](const std::string& row) {
                if (row == "sub_header_back_btn" && onBack)
                    onBack();
            });
        }

        UiLayoutConfig cfg;
        cfg.tag                      = "VORTEX_CHALLENGE";
        cfg.designH                  = probeResH();
        cfg.fontPath                 = ClientText::defaultFontPath();
        const std::string resultList = res::path(kMissionResultListCsv);
        const std::string resultNext = res::path(kMissionResultNextCsv);
        cfg.csvs = {layoutFamilyCsv(kMissionLayoutDir, "layout_mission_challenge"), resultList, resultNext};
        // The extra list's 310 anchor is the first line below the tab (the main's 265 is the panel top
        // under it); its 346/180 first item is the tall first-completion frame, so the band and row use it.
        cfg.sections = {{resultList, "mission_result_challenge_extra_list_offset"},
                        {resultNext, "mission_challenge_btn_next_offset"}};
        // The result-list row is 675 but the client sizes it from the main's 614 anchor and raises the
        // bottom frame by 675-614 = 61 (GameScene::loadLayout/setChallengeLayout); the host keeps that offset.
        cfg.rowYOffset["mission_result_challenge_list_bottom"] = -61.0f;
        // The extra list's 600 px panel stops 14 px above the bar; the client's panel is the main 614 px
        // one, moved down to the extra list's 310 top.
        cfg.rowYOffset["mission_result_challenge_list_offset"] = 45.0f;
        cfg.assetDirs                                          = {kQuestBaseDir, kQuestDir, kCommonDir, kSpecialDir};
        cfg.atlases                                            = {
            {std::string(kQuestBaseDir) + "quest.plist", std::string(kQuestBaseDir) + "quest.png"},
            {std::string(kQuestBaseDir) + "quest_ext2.plist", std::string(kQuestBaseDir) + "quest_ext2.png"},
            {std::string(kQuestDir) + "quest_ext3.plist", std::string(kQuestDir) + "quest_ext3.png"},
            {std::string(kCommonDir) + "common.plist", std::string(kCommonDir) + "common.png"},
            {std::string(kItemFrameDir) + "item_frame.plist", std::string(kItemFrameDir) + "item_frame.png"}};
        cfg.hidden  = {"sample",
                       "capture_icon",
                       "mission_result_challenge_list",
                       "mission_result_challenge_item_first_offset",
                       "mission_result_challenge_star_l_on",
                       "mission_result_challenge_mail_info",
                       "mission_result_challenge_clip_area",
                       "mission_result_challenge_comp_effect",
                       "mission_result_challenge_btn_next_off",
                       "mission_result_challenge_btn_next_on",
                       "mission_result_challenge_scroll_clip_area",
                       "mission_result_challenge_scroll_area",
                       "mission_result_challenge_scroll_bar",
                       "mission_result_challenge_extra_list_offset",
                       "mission_result_challenge_extra_item_first_offset",
                       "mission_unit_challenge_scroll_clip_area",
                       "mission_unit_challenge_scroll_area",
                       "mission_unit_challenge_scroll_bar",
                       "mission_result_challenge_uniqueunits_bg",
                       "label_uniqueunits_text",
                       "label_uniqueunits_counter"};
        cfg.buttons = {
            {"mission_challenge_btn_next_offset", "button_middle_mediumlong1.png", "button_middle_mediumlong2.png"}};
        // `setMissionChallengeLayout` calls createStringLabelList for both section labels, so the client's
        // TextManager::adjustFontSize (max(24,6)-5 = 19) applies.
        for (const char* r : {"mission_result_challenge_label_first", "mission_result_challenge_label"})
        {
            auto& ls       = cfg.labelSpecs[r];
            ls.hasFontSize = true;
            ls.pointSize   = 19;
        }
        // The result-list panel is a later section, so the client's tab must be raised over it (setLayout
        // paints the list before the tabs). The client's tab sits on the panel's top edge.
        for (const char* r : {"mission_challenge_tab_1_off", "mission_challenge_tab_1_on",
                              "mission_challenge_tab_2_off", "mission_challenge_tab_2_on", "mission_challenge_tab_new"})
            cfg.zRows[r] = 20;
        panel = UiScene::create(cfg);
        if (panel != nullptr)
        {
            panel->setButtonSe("se_system_common_ok_1");  // Next and Home are button presses
            host.slot(1)->addChild(panel);
            panel->setRowVisible("mission_challenge_tab_1_off", false);
            panel->setRowVisible("mission_challenge_tab_2_on", false);
            // 8991101 has no extra/unit challenges, so the client hides the Extra tab entirely.
            panel->setRowVisible("mission_challenge_tab_2_off", false);
            panel->setRowVisible("mission_challenge_tab_new", false);
            panel->setOnActivate([this](const std::string& row) {
                if (row == "mission_challenge_btn_next_offset" && onNext)
                    onNext();
                else if (row == "home_btn" && onHome)
                    onHome();
            });
            if (const auto hr = panel->resolveRowRect("home_icon", {}))
                panel->addTouchTarget("home_btn", *hr);
            if (const auto nr = panel->resolveRowRect("mission_challenge_btn_next_offset", {}))
            {
                // setLayout's createStringLabelList: 28 -> adjustFontSize -> 23.
                auto* nextLabel = label(uiText("TO_NEXT"), 23, ax::Color32(255, 255, 255, 255));
                if (nextLabel != nullptr)
                {
                    // The caption centres on the button's box: anchor (0.5, 0.5) at the layout rect's centre.
                    layout::placeNodeAnchor(nextLabel, panel->frame(), nr->center(), {0.5f, 0.5f});
                    panel->addChild(nextLabel, 10);
                }
            }
        }

        rows.clear();
        // One row per objective of THIS mission, from the same `challenge_index.tsv` the result page reads; the
        // count is the table's (8991101 has 4).
        const std::vector<Objective> objectives = objectivesOf(missionId);
        for (std::size_t i = 0; i < objectives.size(); ++i)
        {
            UiLayoutConfig rcfg;
            rcfg.tag       = "VORTEX_CHALLENGE_ROW";
            rcfg.designH   = probeResH();
            rcfg.fontPath  = ClientText::defaultFontPath();
            rcfg.csvs      = {res::path(kMissionChallengeRowCsv)};
            rcfg.assetDirs = {kQuestBaseDir, kQuestDir, kCommonDir};
            rcfg.atlases   = cfg.atlases;
            rcfg.texts     = {{"mission_result_challenge_detail", objectives[i].name},
                              {"mission_result_challenge_item_name", rewardLabel(objectives[i].reward)}};
            // ChallengeAchieveObj::setLayout uses createStringLabelListWithFixSize; 26 -> 21, 24 -> 19.
            for (const auto& [row, size] : {std::pair<const char*, int>{"mission_result_challenge_detail", 21},
                                            std::pair<const char*, int>{"mission_result_challenge_item_name", 19}})
            {
                auto& ls       = rcfg.labelSpecs[row];
                ls.hasFontSize = true;
                ls.pointSize   = size;
            }
            rcfg.hidden = {
                "mission_result_challenge_frame_clear",         "mission_result_challenge_star_on",
                "mission_result_challenge_star_provisional_on", "mission_result_challenge_provisional_announce",
                "mission_result_challenge_provisional_cmpd",    "mission_result_challenge_cmpd",
                "mission_result_challenge_mission_name_frame",  "mission_result_challenge_mission_name_label"};
            auto* rowUi = UiScene::create(rcfg);
            if (rowUi == nullptr)
                continue;
            // The client's second band is the `mission_result_challenge_label` row (30 px high); the rows
            // after it sit below that band, so the 30 px is the layout's, not the screenshot's.
            const float rowY = 346.0f + (i == 0 ? 0.0f : 180.0f + 128.0f * static_cast<float>(i - 1));
            rowUi->setPosition({0.0f, -rowY});
            if (i == 0)
            {
                if (auto* frame = ax::Sprite::createWithSpriteFrameName("list_challenge_frame.png"))
                {
                    frame->setAnchorPoint({0.0f, 0.0f});
                    frame->setPosition({0.0f, -346.0f});
                    host.slot(1)->addChild(frame, 0);
                }
            }
            host.slot(1)->addChild(rowUi);
            rowHomes.push_back(rowUi->getPosition());
            if (auto* n = rowUi->firstNode("mission_result_challenge_item_name"))
                if (auto* l = dynamic_cast<ax::Label*>(n))
                {
                    l->setWidth(404.0f / ClientText::designScale());
                    l->setHorizontalAlignment(ax::TextHAlignment::RIGHT);
                    // The item-name row is 44 high; the client centres the label in the box, not at its top:
                    // anchor (0, 0.5) on the row rect's mid-line (x keeps the built position).
                    if (const auto lr = rowUi->resolveRowRect("mission_result_challenge_item_name", {}))
                        layout::placeNodeAnchor(l, rowUi->frame(), {l->getPositionX(), lr->center().y}, {0.0f, 0.5f});
                }
            if (const auto ir = rowUi->resolveRowRect("mission_result_challenge_item_icon", {}))
            {
                // `setRevisedSizeItemIcon`: kind 50 -> `image/icon/icon_lapis.png` over `item_frame_bg.png`,
                // inside the kind-default `item_frame_6`; `icon_dia` is the 32 px header icon, not this asset.
                const auto bottom = ir->bottomLeft();
                if (auto* bg = ax::Sprite::create(std::string(kItemFrameDir) + "item_frame_bg.png"))
                {
                    layout::placeNodeAnchor(bg, rowUi->frame(), bottom, {0.0f, 0.0f});
                    const float bw = bg->getContentSize().width;
                    if (bw > 0.0f)
                        bg->setScale(ir->w / bw);
                    rowUi->addChild(bg, 4);
                }
                if (auto* icon = ax::Sprite::create(std::string(kIconDir) + "icon_lapis.png"))
                {
                    layout::placeNodeAnchor(icon, rowUi->frame(), ir->center(), {0.5f, 0.5f});
                    const float iw = icon->getContentSize().width;
                    if (iw > 0.0f)
                        icon->setScale(ir->w / iw);
                    rowUi->addChild(icon, 5);
                }
                if (auto* frame = ax::Sprite::createWithSpriteFrameName("item_frame_6.png"))
                {
                    layout::placeNodeAnchor(frame, rowUi->frame(), bottom, {0.0f, 0.0f});
                    const float fw = frame->getContentSize().width;
                    if (fw > 0.0f)
                        frame->setScale(ir->w / fw);
                    rowUi->addChild(frame, 6);
                }
            }
            rows.push_back(rowUi);
        }
        if (panel != nullptr)
        {
            panel->setRowText("mission_result_challenge_label_first", uiText("MISSION_REWARD_FIRST_CLEAR"));
            panel->setRowText("mission_result_challenge_label", uiText("MISSION_REWARD_ACHIEVED"));
            for (const char* r : {"mission_result_challenge_label_first", "mission_result_challenge_label"})
                if (auto* n = panel->firstNode(r))
                    if (auto* l = dynamic_cast<ax::Label*>(n))
                    {
                        if (const auto lr = panel->resolveRowRect(r, {}))
                        {
                            l->setWidth(lr->w / ClientText::designScale());
                            // Centred in the row box: anchor (0, 0.5) on the mid-line (x keeps its built place).
                            layout::placeNodeAnchor(l, panel->frame(), {l->getPositionX(), lr->center().y},
                                                    {0.0f, 0.5f});
                        }
                        l->setHorizontalAlignment(ax::TextHAlignment::CENTER);
                    }
        }
        if (sub != nullptr)
            subHome = sub->getPosition();
        if (panel != nullptr)
            panelHome = panel->getPosition();
        printf(
            "VORTEX: mission challenge %d '%s': %zu objective row(s) from the index, Extra tab hidden, "
            "Next at (%0.0f,%0.0f)\n",
            missionId, missionName.c_str(), rows.size(), 318.0f, 150.0f);
        host.dump(debugName());
    }

    void setInput(bool on)
    {
        if (sub != nullptr)
            sub->setInputEnabled(on);
        if (header != nullptr)
            header->setInputEnabled(on);
        if (panel != nullptr)
            panel->setInputEnabled(on);
        for (auto* r : rows)
            if (r != nullptr)
                r->setInputEnabled(on);
    }

    void touchAt(float x, float y)
    {
        // The panel sits at its own offset; the probe's scene point goes through the node transform,
        // then the one fromScenePoint boundary into layout.
        const auto root = layout::LayoutFrame::root(probeResH());
        if (panel != nullptr)
        {
            const auto p           = layout::fromScenePoint(panel->convertToNodeSpace({x, y}), root);
            const std::string took = panel->handleTouchAt(p);
            printf("VORTEX_CHALLENGE_TOUCH: (%.0f,%.0f) -> %s\n", x, y,
                   took.empty() ? "(nothing consumed it)" : took.c_str());
            panel->handlePointerUp(p);
            if (!took.empty())
                return;
        }
        if (sub == nullptr)
            return;
        const auto sp          = layout::fromScenePoint({x, y}, root);
        const std::string took = sub->handleTouchAt(sp);
        printf("VORTEX_CHALLENGE_TOUCH: (%.0f,%.0f) -> %s\n", x, y,
               took.empty() ? "(nothing consumed it)" : took.c_str());
        sub->handlePointerUp(sp);
    }

    void teardown(UiSlotHost& host) override
    {
        for (int s : {1, 100, 105})
            host.slot(s)->removeAllChildren();
        sub    = nullptr;
        header = nullptr;
        panel  = nullptr;
        rows.clear();
    }
};

}  // namespace

ax::Node* makeVortexFlow(std::function<void()> onExit, std::function<void()> onDepart)
{
    // The screens own their data; the router borrows them. Kept in a small owner node so their lifetime is the
    // probe's, not the router's (UiScreenRouter never deletes).
    struct Flow : ax::Node
    {
        GateScreen gate;
        ChamberListScreen chamber;
        MissionScreen mission;
        ChallengeScreen challenge;
        SupportSelectScreen support;
        PartyPrepScreen party;
        UiInputSurface input{this};  // declared before the router so slot onExit runs against a live surface
        UiScreenRouter router{this};
        bool built            = false;
        bool supportFromParty = false;  // the support screen was opened from the party -> its Back returns there
        bool partyFromSupport = false;  // the party was pushed by the support screen -> its Back returns there
        struct ProbeTouch
        {
            int frame = 0;
            float x = 0, y = 0;
        };
        std::vector<ProbeTouch> probeTouches;
        struct ProbeDrag
        {
            int frame = 0, steps = 6;
            float x1 = 0, y1 = 0, x2 = 0, y2 = 0;
            bool active = false;
        };
        ProbeDrag probeDrag;
        struct ProbeSupportDrag
        {
            int frame = 0;
            float x1 = 0, y1 = 0, x2 = 0, y2 = 0;
            bool active = false;
        };
        ProbeSupportDrag supportDrag;
        int updates = 0;
        enum class Slide
        {
            None,
            ChamberOut,
            ChamberIn,
            GateOut,
            GateIn
        };
        Slide slide                       = Slide::None;
        float slideT                      = 0.0f;
        ax::EventListener* scrollListener = nullptr;

        explicit Flow(std::function<void()> exit, std::function<void()> depart)
            : gate(std::move(exit))
            , support(prep::MissionContext{kMissionId, kMissionPhase, kMissionName})
            , party(prep::MissionContext{kMissionId, kMissionPhase, kMissionName})
        {
            // The router's defaults are the client's GameScene work-band slide (SlotTransition, no fade); the
            // gate<->chamber pair keeps its own per-element choreography below.
            setContentSize({probeResW(), probeResH()});
            setCascadeOpacityEnabled(true);  // outer-slot fade steps this composite as one child
            input.attach(&router.host());
            input.setTouchEnableCallback([this] { return !router.isTransitioning(); });
            gate.onEnterChamber = [this]() { toChamber(); };
            chamber.onBack      = [this]() { toGate(); };
            chamber.onMission   = [this]() { toMission(); };
            mission.onBack      = [this]() { fromMission(); };
            mission.onNext      = [this](int missionId) { toChallenge(missionId); };
            challenge.onBack    = [this]() { fromChallenge(); };
            challenge.onNext    = [this]() { toSupport(false); };
            challenge.onHome    = [this]() {
                if (gate.onExit)
                    gate.onExit();
            };
            support.onBack   = [this]() { fromSupport(); };
            support.onChosen = [this](int unitId, const std::string& name) {
                party.setCompanion(unitId, name);
                partyFromSupport = true;
                if (router.current() == &support)
                    router.changeScreen(&party, true);
            };
            party.onBack          = [this]() { fromParty(); };
            party.onPickCompanion = [this]() { toSupport(true); };
            party.onDepart        = std::move(depart);
            chamber.onHome        = [this]() {
                if (gate.onExit)
                    gate.onExit();
            };
        }

        void toChamber()
        {
            if (slide != Slide::None)
                return;
            slide  = Slide::ChamberOut;
            slideT = 0.0f;
            gate.playOut(kSlideDuration);
        }

        void toGate()
        {
            if (slide != Slide::None)
                return;
            slide  = Slide::GateOut;
            slideT = 0.0f;
            chamber.playOut(kSlideDuration);
        }

        // Every screen change from here on is the client's work-band slide; the router owns the numbers
        // (SlotTransition), so no screen re-implements them.
        void toMission()
        {
            if (router.current() != &chamber || slide != Slide::None)
                return;
            // The list is the OPENED dungeon's missions; the chamber owns the selection, so it supplies them.
            if (const Dungeon* d = chamber.opened())
                mission.setDungeon(d->name, missionsOf(readMissions(), d->id));
            playRecoveredSe("chamber", "se_system_common_ok_1",
                            "the opened dungeon row -> GateMissionScene (GameScene::playOkSe)");
            router.changeScreen(&mission, true);
        }

        void fromMission()
        {
            if (router.current() != &mission || slide != Slide::None)
                return;
            router.changeScreen(&chamber, true);
        }

        void toChallenge(int missionId)
        {
            if (router.current() != &mission)
                return;
            challenge.setMission(missionId);
            router.changeScreen(&challenge, true);
        }

        void fromChallenge()
        {
            if (router.current() != &challenge)
                return;
            router.changeScreen(&mission, true);
        }

        void toSupport(bool fromParty)
        {
            if (fromParty ? router.current() != &party : router.current() != &challenge)
                return;
            supportFromParty = fromParty;
            if (!fromParty)
                partyFromSupport = false;  // a fresh run down the list: the party is not on the stack yet
            router.changeScreen(&support, true);
        }

        void fromSupport()
        {
            if (router.current() != &support)
                return;
            router.changeScreen(supportFromParty ? static_cast<UiScreen*>(&party) : static_cast<UiScreen*>(&challenge),
                                true);
        }

        // `backScene` 0x2367538 branches on `[this+0xe9]`: from the list it BUILDS `MissionChallengeScene`,
        // otherwise it returns through `GameScene::backScene` to whatever pushed it -- the support screen.
        void fromParty()
        {
            if (router.current() != &party)
                return;
            const bool fromList = !partyFromSupport;
            if (partyFromSupport)
                supportFromParty = false;  // the support screen we are returning to pops back to the list
            router.changeScreen(fromList ? static_cast<UiScreen*>(&challenge) : static_cast<UiScreen*>(&support), true);
        }

        void onEnter() override
        {
            ax::Node::onEnter();
            // The default camera bakes its frustum at creation from the STARTUP canvas (720x1280), and every
            // other mode re-applies it at frame 1 via a mode flag. Without this the tree draws at 0.889.
            if (auto* scene = getScene())
                if (auto* cam = scene->getDefaultCamera())
                    cam->configureOrthographicView({probeResW(), probeResH()}, -1024.0f, 1024.0f);
            // The gate<->dungeon pair uses the client's slide (toChamber/toGate), not the router's alpha fade.
            if (!built)
            {
                router.changeScreen(&gate, false);
                built = true;
            }
            // The mission list's own instrument: `PROBE_VORTEX_MISSION=<dungeonId>` opens that dungeon's list
            // directly, so a list with more than the one opened row can be built headless (the chamber gates rows).
            if (const char* env = std::getenv("PROBE_VORTEX_MISSION"))
            {
                for (const Dungeon& d : readIndex())
                    if (d.id == env)
                    {
                        mission.setDungeon(d.name, missionsOf(readMissions(), d.id));
                        router.changeScreen(&mission, false);
                        printf("VORTEX: PROBE_VORTEX_MISSION=%s -> mission list of '%s'\n", env, d.name.c_str());
                        break;
                    }
            }
            // `PROBE_VORTEX_SCREEN=chamber` starts on the Chamber of the Fallen dungeon list, so its rows can be
            // inspected/captured without driving the gate's banner tap first (the banner has its own gating).
            if (const char* s = std::getenv("PROBE_VORTEX_SCREEN"); s != nullptr && std::string(s) == "chamber")
            {
                router.changeScreen(&chamber, false);
                printf("VORTEX: PROBE_VORTEX_SCREEN=chamber -> the chamber list\n");
            }
            // The instrument for this chain: `PROBE_VORTEX_TOUCH=frame:x,y;frame:x,y` drives the real touch walk
            // at a layout point, exactly as PROBE_TOUCH does on the base screen (down, then up).
            if (probeTouches.empty())
                if (const char* env = std::getenv("PROBE_VORTEX_TOUCH"))
                {
                    const std::string spec(env);
                    std::size_t p = 0;
                    while (p < spec.size())
                    {
                        const auto semi = spec.find(';', p);
                        const std::string one =
                            spec.substr(p, semi == std::string::npos ? std::string::npos : semi - p);
                        const auto colon = one.find(':');
                        const auto comma = one.find(',');
                        if (colon != std::string::npos && comma != std::string::npos)
                        {
                            ProbeTouch t;
                            t.frame = std::atoi(one.substr(0, colon).c_str());
                            t.x     = std::strtof(one.substr(colon + 1, comma - colon - 1).c_str(), nullptr);
                            t.y     = std::strtof(one.substr(comma + 1).c_str(), nullptr);
                            probeTouches.push_back(t);
                        }
                        if (semi == std::string::npos)
                            break;
                        p = semi + 1;
                    }
                    printf("VORTEX: PROBE_VORTEX_TOUCH parsed %zu point(s)\n", probeTouches.size());
                }
            if (const char* env = std::getenv("PROBE_VORTEX_DRAG"))
            {
                int f = 0, steps = 6;
                float x1 = 0, y1 = 0, x2 = 0, y2 = 0;
                if (std::sscanf(env, "%d:%f,%f:%f,%f:%d", &f, &x1, &y1, &x2, &y2, &steps) >= 5)
                {
                    probeDrag = {f, std::max(1, steps), x1, y1, x2, y2, true};
                    printf("VORTEX: PROBE_VORTEX_DRAG frame %d (%.0f,%.0f) -> (%.0f,%.0f) in %d step(s)\n", f, x1, y1,
                           x2, y2, steps);
                }
            }
            if (const char* env = std::getenv("PROBE_SUPPORT_DRAG"))
            {
                int f    = 0;
                float x1 = 0, y1 = 0, x2 = 0, y2 = 0;
                if (std::sscanf(env, "%d:%f,%f:%f,%f", &f, &x1, &y1, &x2, &y2) == 5)
                {
                    supportDrag = {f, x1, y1, x2, y2, true};
                    printf("VORTEX: PROBE_SUPPORT_DRAG frame %d (%.0f,%.0f) -> (%.0f,%.0f)\n", f, x1, y1, x2, y2);
                }
            }
            auto* keys         = ax::EventListenerKeyboard::create();
            keys->onKeyPressed = [this](ax::KeyboardEvent* e) {
                const auto code = e->getKeyCode();
                if (code == ax::KeyboardEvent::KeyCode::KEY_ESCAPE || code == ax::KeyboardEvent::KeyCode::KEY_BACKSPACE)
                {
                    if (router.current() == &chamber)
                        toGate();
                    else if (router.current() == &mission)
                        fromMission();
                    else if (router.current() == &challenge)
                        fromChallenge();
                    else if (router.current() == &support)
                        fromSupport();
                    else if (router.current() == &party)
                        fromParty();
                    else if (gate.onExit)
                        gate.onExit();
                    return;
                }
                const bool onList = router.current() == &chamber;
                if (code == ax::KeyboardEvent::KeyCode::KEY_DOWN_ARROW && onList)
                    chamber.scrollBy(240.0f);
                else if (code == ax::KeyboardEvent::KeyCode::KEY_UP_ARROW && onList)
                    chamber.scrollBy(-240.0f);
                else
                    return;
                printf("VORTEX: scroll %.0f/%.0f\n", chamber.scrollPx(), chamber.maxScroll());
                fflush(stdout);
            };
            _eventDispatcher->addEventListenerWithSceneGraphPriority(keys, this);

            // Move events carry a zero `getWorldPoint()`; their screen point is top-left origin = LAYOUT space,
            // so it passes through. World points: the node transform, then the one fromScenePoint boundary.
            const auto layoutOf = [this](ax::PointerEvent* e) -> layout::LayoutPoint {
                const ax::Vec2 w = e->getWorldPoint();
                if (w.x == 0.0f && w.y == 0.0f)
                {
                    const ax::Vec2 s = e->getPoint();
                    return {s.x, s.y};
                }
                return layout::fromScenePoint(convertToNodeSpace(w), layout::LayoutFrame::root(probeResH()));
            };
            // The right-hand icons are raw sprites; returning false elsewhere lets the sub-header route Back.
            auto* ptr          = ax::PointerEventListener::create();
            ptr->onPointerDown = [this, layoutOf](ax::PointerEvent* e) {
                if (router.current() != &chamber || slide != Slide::None)
                    return false;
                const auto p = layoutOf(e);
                if (chamber.startDrag(p))
                    return true;
                return chamber.hitHome(p) || chamber.hitMode(p);
            };
            ptr->onPointerMove = [this, layoutOf](ax::PointerEvent* e) {
                const auto mp = layoutOf(e);
                if (router.current() != &chamber || slide != Slide::None)
                    return;
                if (chamber.isDragging())
                    chamber.dragTo(mp);
            };
            ptr->onPointerUp = [this, layoutOf](ax::PointerEvent* e) {
                if (router.current() != &chamber || slide != Slide::None)
                    return;
                const auto p = layoutOf(e);
                if (chamber.isDragging())
                {
                    const bool tap = chamber.tapMission(p);
                    chamber.endDrag(p);
                    if (tap)
                        toMission();
                    return;
                }
                if (chamber.hitHome(p) && chamber.onHome)
                {
                    printf("VORTEX: Home -> the hub (GateDungeonScene home button)\n");
                    fflush(stdout);
                    chamber.onHome();
                }
                else if (chamber.hitMode(p))
                {
                    printf("VORTEX: The Indignant switch (advent mode) - the separate chamber is not derived yet\n");
                    fflush(stdout);
                }
            };
            ptr->onPointerCancel = [this](ax::PointerEvent*) { chamber.cancelDrag(); };
            if (auto* scene = getScene())
            {
                scene->getEventDispatcher()->addEventListenerWithSceneGraphPriority(ptr, scene);
                scrollListener = ptr;
            }
            scheduleUpdate();
        }
        void onExit() override
        {
            if (scrollListener != nullptr)
            {
                _eventDispatcher->removeEventListener(scrollListener);
                scrollListener = nullptr;
            }
            _eventDispatcher->removeEventListenersForTarget(this);
            ax::Node::onExit();
        }
        void update(float dt) override
        {
            router.update(dt);
            if (slide != Slide::None)
            {
                slideT += dt;
                if (slide == Slide::ChamberOut && slideT >= kSlideDuration)
                {
                    router.changeScreen(&chamber, false);
                    chamber.playIn(kSlideDuration);
                    slide  = Slide::ChamberIn;
                    slideT = 0.0f;
                }
                else if (slide == Slide::ChamberIn && slideT >= kSlideDuration)
                {
                    chamber.setInput(true);
                    slide = Slide::None;
                }
                else if (slide == Slide::GateOut && slideT >= kSlideDuration)
                {
                    router.changeScreen(&gate, false);
                    gate.playIn(kSlideDuration);
                    slide  = Slide::GateIn;
                    slideT = 0.0f;
                }
                else if (slide == Slide::GateIn && slideT >= kSlideDuration)
                {
                    gate.setInput(true);
                    slide = Slide::None;
                }
            }
            if (router.current() == &chamber)
                chamber.updateScroll(dt);
            if (supportDrag.active && updates == supportDrag.frame)
            {
                supportDrag.active = false;
                if (router.current() == &support)
                    support.dragAt(supportDrag.x1, supportDrag.y1, supportDrag.x2, supportDrag.y2);
            }
            if (probeDrag.active && router.current() == &chamber && slide == Slide::None)
            {
                // The probe's drag coordinates are scene space (y-up): the boundary converts each point once.
                const auto root = layout::LayoutFrame::root(probeResH());
                if (updates == probeDrag.frame)
                    chamber.startDrag(layout::fromScenePoint({probeDrag.x1, probeDrag.y1}, root));
                else if (updates > probeDrag.frame && updates <= probeDrag.frame + probeDrag.steps)
                {
                    const float t = static_cast<float>(updates - probeDrag.frame) / probeDrag.steps;
                    chamber.dragTo(layout::fromScenePoint({probeDrag.x1 + (probeDrag.x2 - probeDrag.x1) * t,
                                                           probeDrag.y1 + (probeDrag.y2 - probeDrag.y1) * t},
                                                          root));
                    if (updates == probeDrag.frame + probeDrag.steps)
                    {
                        chamber.endDrag(layout::fromScenePoint({probeDrag.x2, probeDrag.y2}, root));
                        probeDrag.active = false;
                    }
                }
            }
            ++updates;
            if (router.isTransitioning())  // the router owns the scene-change slide; no touches mid-cut
                return;
            for (const ProbeTouch& t : probeTouches)
                if (t.frame == updates)
                {
                    if (router.current() == &gate)
                        gate.touchAt(t.x, t.y);
                    else if (router.current() == &chamber)
                        chamber.touchAt(t.x, t.y);
                    else if (router.current() == &mission)
                        mission.touchAt(t.x, t.y);
                    else if (router.current() == &challenge)
                        challenge.touchAt(t.x, t.y);
                    else if (router.current() == &support)
                        support.touchAt(t.x, t.y);
                    else if (router.current() == &party)
                        party.touchAt(t.x, t.y);
                    else
                        printf("VORTEX_TOUCH: (%.0f,%.0f) is outside the live screen's targets\n", t.x, t.y);
                }
        }
    };

    auto* n = new Flow(std::move(onExit), std::move(onDepart));
    if (n->init())
    {
        n->autorelease();
        return n;
    }
    delete n;
    return nullptr;
}
