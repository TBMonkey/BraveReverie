// HomeScene.cpp -- the host's HomeScene (client scene id 100) and its shared footer, split out of MainScene.cpp along
// a contiguous GUARD-FREE range (`static` dropped only for the two host-called symbols); no coupling to the title's
// play state or the SS5 player, so neither is here. Named after the client on purpose: it builds this screen in
// `HomeScene` (id 100 of the 255 rows in ../../../docs/analysis/FFBE_SCENE_REGISTRY.csv) through a base-class
// `setFooterLayout` footer, so a recovered rule is findable here by the same name and a divergence shows by grepping
// one string both sides, where an invented abstraction has no handle (U-1's `Ss5RowAnchor`).
// Composition: an OUTER layout + ten anchored blocks + footer + header, `sections` because rows anchor to rows; a
// CSV is necessary but NOT sufficient -- placing a row is a composition question, not a CSV lookup.

#include "HomeScene.h"
#include "core/Log.h"
#include "res/ResourceProvider.h"

#include "ClientText.h"  // the face + the client's text metrics

// Nine-slice press art (`commonR_btnSquare-on.png`); Axmol 3.x moved only the header's path.
#if __has_include("axmol/ui/Scale9Sprite.h")
#    include "axmol/ui/Scale9Sprite.h"
#elif __has_include("ui/UIScale9Sprite.h")
#    include "ui/UIScale9Sprite.h"
#endif
#include "HostData.h"
#include "Resolution.h"
#include "TickerFeed.h"
#include "UiScene.h"
#include "core/UiSlotHost.h"
#include "core/UiChrome.h"
#include "VideoNode.h"
#include "UnitDisplay.h"
#include "VisionCardUI.h"
#include "ss5/SS5Player.h"  // the recovered battle-background SS5 layers
#include "BattleBg.h"       // the shared layer startup (`BattleBgUtil::setBattleBgEffect`), one home

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <memory>

using namespace ax;  // as MainScene.cpp:29 -- the extracted code names ax:: types unqualified

// The vortex tile's touch target: the row is an empty anchor in the CSV, so the hit box and the pressed
// graphic are registered under this one name (the client's HomeMainMenuIcon owns both).
const char* const kHomeVortexTileHit = "home_tile_sp_dungeon";

// ---- home screen (id 100): outer + ten anchored blocks ----
// `setLayout` 0x1e49e34, 0x1e49e64; `layout_home_icons.csv` 0x1e4a014->0x2f50a80, `mypage_world1.png`.
static std::string thousandsSep(long long v)
{
    std::string s = std::to_string(v), out;
    int n         = 0;
    for (auto it = s.rbegin(); it != s.rend(); ++it, ++n)
    {
        if (n && (n % 3) == 0)
            out.push_back(',');
        out.push_back(*it);
    }
    std::reverse(out.begin(), out.end());
    return out;
}

std::map<std::string, std::string> headerPlayerTexts()
{
    const auto& ps    = playerState();
    const auto nrg    = std::to_string(ps.num("UserTeamInfo", "actionPoint"));
    const auto nrgMax = std::to_string(ps.num("UserTeamInfo", "actionPointMax"));
    std::map<std::string, std::string> t;
    t["header_lv_num"]      = std::to_string(ps.num("UserTeamInfo", "lv"));
    t["header_stamina_num"] = nrg + "/" + nrgMax;
    t["header_coin_num"]    = thousandsSep(ps.num("UserTeamInfo", "gil"));
    t["header_dia_num"]     = thousandsSep(ps.totalDiamond());
    return t;
}

// ---- the state manifest (GLOSSARY 3; driver values are read from the two payload trees, not authored) ----
// `PROBE_MODE=home`, `rules.tsv`, 0x1f9fe5c
static const char* kIconMstFile     = "mst_decoded/F_HOME_SCREEN_ICON_MST.ndjson";  // logical
static const char* kFunctionMstFile = "mst_decoded/F_FUNCTION_MST.ndjson";          // logical

// One string value for `key` in an already-read text: finds `"key"` and returns the next quoted string -- no nesting,
// no numbers, no escapes, which is all the two MST sources hold; `from` lets the NDJSON walk reuse it line by line.
static bool flatValueIn(const std::string& text, const std::string& key, std::string& out, size_t from = 0)
{
    const std::string needle = "\"" + key + "\"";
    const auto at            = text.find(needle, from);
    if (at == std::string::npos)
        return false;
    const auto colon = text.find(':', at + needle.size());
    const auto q1    = colon == std::string::npos ? std::string::npos : text.find('"', colon);
    const auto q2    = q1 == std::string::npos ? std::string::npos : text.find('"', q1 + 1);
    if (q2 == std::string::npos)
        return false;
    out = text.substr(q1 + 1, q2 - q1 - 1);
    return true;
}

// `F_HOME_SCREEN_ICON_MST` as slot key -> layout number, and the row that number names: `QvqubbO7` is both slot id and
// layout number, so the row is `"home_icon_" + QvqubbO7` (F1); layout 0 is "no row at all" -- five of 21 slots.
static std::map<std::string, std::string> homeIconSlotRows()
{
    std::ifstream f(res::path(kIconMstFile), std::ios::binary);
    std::map<std::string, std::string> out;  // slot -> row name ("" when the layout number is 0)
    std::string line;
    while (f && std::getline(f, line))
    {
        std::string slot, layout;
        if (!flatValueIn(line, "0HUPxDf1", slot) || !flatValueIn(line, "QvqubbO7", layout))
            continue;
        out[slot] = (layout == "0") ? std::string() : ("home_icon_" + layout);
    }
    return out;
}

// `FunctionMstList::isValid(token)` as the shipped table answers it: the row exists AND `5U0bAqgR` is "1"; F1
// shows the four `FUNCTION_*` conjuncts the icon gates read are all "1", so the SECOND condition decides those gates.
static bool functionValid(const std::string& token)
{
    std::ifstream f(res::path(kFunctionMstFile), std::ios::binary);
    std::string line;
    while (f && std::getline(f, line))
    {
        std::string name, flag;
        if (flatValueIn(line, "G1nfeht7", name) && name == token && flatValueIn(line, "5U0bAqgR", flag))
            return flag == "1";
    }
    return false;
}

// `EventBadgeInfo` record: `KEY:f1:frame:f3:f4:f5`, one per badge key, comma-separated (F2); `isDisp` = f[3] AND
// f[4] set; `getIconName` = f[2] if that frame exists; "set" = non-empty and not "0" (we hold no disassembly of it).
struct EventBadge
{
    std::string key, frame;
    bool disp = false;
};
static std::vector<std::string> splitOn(const std::string& s, char sep)
{
    std::vector<std::string> out;
    size_t p = 0;
    while (true)
    {
        const auto q = s.find(sep, p);
        out.push_back(s.substr(p, (q == std::string::npos ? s.size() : q) - p));
        if (q == std::string::npos)
            break;
        p = q + 1;
    }
    return out;
}
static std::map<std::string, EventBadge> parseBadgeRecord(const std::string& record)
{
    std::map<std::string, EventBadge> out;
    const auto set = [](const std::string& s) { return !s.empty() && s != "0"; };
    for (const auto& one : splitOn(record, ','))
    {
        const auto f = splitOn(one, ':');
        if (f.size() >= 5 && !f[0].empty())
            out[f[0]] = EventBadge{f[0], f[2], set(f[3]) && set(f[4])};
    }
    return out;
}

// The four Main-bar tiles, built always (`setArenaIcon` 0x1e53bac, `setWorldIcon` 0x1e54014, `setGateIcon` 0x1e542bc,
// `setEquipGrowIcon` 0x1e547b8); frame from the badge key else blank, never for `HOME_MAINMENU_WORLD_ICON` (F4).
struct MainBarTile
{
    const char* row;             // the tile ICON row -- the sprite `GameSprite::setMask()` applies to
    const char* bgRow;           // the tile BG row -- the other sprite `setIconAnimation` animates
    const char* key;             // the EventBadgeInfo key
    const char* fallback;        // the blank banner when no record names a frame ("" = the client's no-fallback case)
    const char* availAxis;       // availability: tints the icon, and drives the orb where the bool is shared
    const char* orbAxis;         // orb visibility (== availAxis for Arena/Arms; the Vortex conjunction otherwise)
    const char* orbRows[3];      // orb bg / icon / num label (all null for World, which has no orb family)
    const char* recoverAxis;     // recovery-label visibility (derived: the orb bool AND not-full)
    const char* recoverRows[2];  // the two recovery labels
    float delay;                 // the builder's `setIconAnimation(delay)`, seconds
};
static const MainBarTile kMainBarTiles[] = {
    {"home_bottom_parts_main_menu_arena_button",
     "home_bottom_parts_main_menu_arena_bg",
     "HOME_MAINMENU_ARENA_ICON",
     "homeBanner_01_blank.png",
     "isOpenedArena",
     "isOpenedArena",
     {"home_bottom_parts_main_menu_arena_orb_bg", "home_bottom_parts_main_menu_arena_orb_icon",
      "home_bottom_parts_main_menu_arena_orb_num_label"},
     "arena_orb_recover",
     {"home_bottom_parts_main_menu_arena_orb_recover_time_label",
      "home_bottom_parts_main_menu_arena_orb_recover_time_later_label"},
     0.5f},
    {"home_bottom_parts_main_menu_sp_dungeon_button",
     "home_bottom_parts_main_menu_sp_dungeon_bg",
     "HOME_MAINMENU_DIMENSIONS_ICON",
     "homeBanner_03_blank.png",
     "isOpenedDimension",
     "vortex_orb_visible",
     {"home_bottom_parts_main_menu_raid_orb_bg", "home_bottom_parts_main_menu_raid_orb_icon",
      "home_bottom_parts_main_menu_raid_orb_num_label"},
     "vortex_orb_recover",
     {"home_bottom_parts_main_menu_raid_orb_recover_time_label",
      "home_bottom_parts_main_menu_raid_orb_recover_time_later_label"},
     0.6f},
    {"home_bottom_parts_main_menu_world_button",
     "home_bottom_parts_main_menu_world_bg",
     "HOME_MAINMENU_WORLD_ICON",
     "",
     nullptr,
     nullptr,
     {nullptr, nullptr, nullptr},
     nullptr,
     {nullptr, nullptr},
     0.7f},
    {"home_bottom_parts_main_menu_equip_grow_button",
     "home_bottom_parts_main_menu_equip_grow_bg",
     "HOME_MAINMENU_ARMS_ICON",
     "homeBanner_04_blank.png",
     "isOpenedEquipGrow",
     "isOpenedEquipGrow",
     {"home_bottom_parts_main_menu_equip_grow_orb_bg", "home_bottom_parts_main_menu_equip_grow_orb_icon",
      "home_bottom_parts_main_menu_equip_grow_orb_num_label"},
     "arms_orb_recover",
     {"home_bottom_parts_main_menu_equip_grow_orb_recover_time_label",
      "home_bottom_parts_main_menu_equip_grow_orb_recover_time_later_label"},
     0.8f},
};

// The two event strips (Map/Vortex): `updateEventIcon` 0x21e8954, same badge axis; the client builds the sprites from
// the record's icon list and sets `isDisp`, so no record HIDES the row and `campaignAnnounce_1-off.png` never drawn.
struct EventStrip
{
    const char* key;
    const char* row;
};
static const EventStrip kEventStrips[] = {
    {"HOME_MAINMENU_WORLD_EVENT_ICON", "home_bottom_parts_main_menu_world_event_icon"},
    {"HOME_MAINMENU_DIMENSIONS_EVENT_ICON", "home_bottom_parts_main_menu_sp_dungeon_event_icon"},
};

// Find a tile by its badge key, so the state pass below names a tile the same way the client's own code does.
static const MainBarTile* tileOf(const char* key)
{
    for (const auto& t : kMainBarTiles)
        if (std::string(t.key) == key)
            return &t;
    return nullptr;
}

// The home's badge records, read from OUR player state one key at a time. The client's `EventBadgeInfo` holds
// a map key -> record, so the TSV's row-per-key IS that map -- not a re-encoding of the reply's comma list.
static std::map<std::string, EventBadge> homeBadgeRecords()
{
    std::map<std::string, EventBadge> out;
    const auto& ps = playerState();
    for (const auto& t : kMainBarTiles)
    {
        const std::string rec = ps.str("EventBadgeInfo", t.key);
        if (!rec.empty())
            for (const auto& kv : parseBadgeRecord(rec))
                out[kv.first] = kv.second;
    }
    for (const auto& s : kEventStrips)
    {
        const std::string rec = ps.str("EventBadgeInfo", s.key);
        if (!rec.empty())
            for (const auto& kv : parseBadgeRecord(rec))
                out[kv.first] = kv.second;
    }
    return out;
}

// A visibility gear for a class of rows: base hidden, the class's page drawn -- the default screen is the CLIENT's row
// set and a class page draws its rows for inspection; membership is the M2 deliverable, through the same controller.
static Gear shownOnPage(const char* row, const char* controller, const char* page, const char* clears)
{
    Gear g;
    g.row        = row;
    g.property   = GearProperty::Visible;
    g.controller = controller;
    g.base       = GearValue{false, "", 1.0f};
    g.pages      = {{page, GearValue{true, "", 1.0f}}};
    g.clears     = clears;
    return g;
}

// ---- M2: the rows no 9.0.0 path names (F3, group B) ----
// `legacy` 73 (a CURRENT row does the job, counterpart named), `never built` 4 (nothing does), `unknown` 2.
static const char* const kLegacyRows[] = {
    // outer (35)
    "home_btn_gate",
    "home_btn_world",
    "home_btn_clsm",
    "home_btn_arena_exclamationmark",
    "home_btn_beast",
    "home_btn_arena",
    "home_btn_craft",
    "home_btn_expedition",
    "home_clsm_orb_plate_timer",
    "home_clsm_orb_plate_backing",
    "home_clsm_orb_plate",
    "home_clsm_orb1",
    "home_clsm_orb2",
    "home_clsm_orb3",
    "home_clsm_orb4",
    "home_clsm_orb5",
    "home_arena_orb_plate",
    "home_arena_orb1",
    "home_arena_orb2",
    "home_arena_orb3",
    "home_world_stamina_half_icon",
    "home_gate_stamina_half_icon",
    "home_gate_stamina_half_text1",
    "home_gate_stamina_half_text2",
    "home_craft_new_icon",
    "home_expd_new_badge",
    "home_gate_offset",
    "home_explore_offset",
    "home_equip_grow_offset",
    "home_emblempass_offset",
    "home_clsm_time_bg",
    "home_clsm_time_full",
    "home_clsm_time_label",
    "home_clsm_time_rest",
    // top_parts (21) -- the whole limited-shop strip
    "home_top_parts_disp_icon_1",
    "home_top_parts_disp_icon_2",
    "home_top_parts_disp_icon_3",
    "home_top_parts_disp_icon_4",
    "home_top_parts_disp_icon_5",
    "home_top_parts_disp_icon_6",
    "home_top_parts_disp_icon_7",
    "home_top_parts_disp_icon_badge_1",
    "home_top_parts_disp_icon_badge_2",
    "home_top_parts_disp_icon_badge_3",
    "home_top_parts_disp_icon_badge_4",
    "home_top_parts_disp_icon_badge_5",
    "home_top_parts_disp_icon_badge_6",
    "home_top_parts_disp_icon_badge_7",
    "home_top_parts_disp_icon_num_badge_1",
    "home_top_parts_disp_icon_num_badge_2",
    "home_top_parts_disp_icon_num_badge_3",
    "home_top_parts_disp_icon_num_badge_4",
    "home_top_parts_disp_icon_num_badge_5",
    "home_top_parts_disp_icon_num_badge_6",
    "home_top_parts_disp_icon_num_badge_7",
    // the rest of the outer block's stragglers + the three mini-blocks (11)
    "home_comebackquest_label",
    "layout_adfeature_icon1",
    "ad_badge",
    "ad_badge_text",
    "layout_slotminigame_icon1",
    "slot_badge",
    "slot_badge_text",
    "pq_badge",
    // The base Panel-Quest icon is the ICON ROW, not this block: `home_icon_5`; `setPanelQuestNotif` 0x21f087c uses
    // `home_panelquest_icon` only as the NEW-badge anchor -- it put a second Panel Quest at (4,547) beside (359,91).
    "home_panelquest_icon",
    "home_unit",
    "[sample]vision_card_object_disp_position",
    // The seven that moved IN from unknown (66 -> 72; with the one above OUT, 65 -> 72 only once these are here);
    // counterparts named in the (a) comment above, kept separate so the correction's direction stays greppable.
    "home_menu_arrow_l",                    // -> home_banner_arrow_l   (layout_home_info.csv line 22, mini_arrow_l.png)
    "home_menu_arrow_r",                    // -> home_banner_arrow_r   (layout_home_info.csv line 25, mini_arrow_r.png)
    "home_bottom_parts_sp_challenge_grid",  // -> home_icon_6   (the SP-challenge slot's plate)
    "home_bottom_parts_sp_challenge_badge",  // -> home_icon_6   (its count/badge art)
    // The last two (72 -> 74): the LIVE Missions path is the icon row -- `setSpChallengeNotif` (gate `isDispIcon(2)`),
    // touch `iconTouchEnded` -> `onTouchSpChallengeButton`; these rows are its anchor + art, not a second entry point.
    "home_bottom_parts_sp_challenge_icon",      // -> home_icon_6
    "home_bottom_parts_sp_challenge_new_icon",  // -> home_icon_6
    "home_bottom_parts_mail_grid",              // -> home_icon_103 (the MAIL slot's plate)
    "home_bottom_parts_mail_icon",              // -> home_icon_103
    "home_bottom_parts_mail_badge",             // -> home_icon_103 (its count art)
};
// `never built` -- 4: no 9.0.0 path names them and no current row does that job: two pure hit areas (F3,
// group C) and one debug row (`header_debug_menu_area`, `cfg.hidden`); `home_tfa_icon` moved OUT (F1's 18 is layout 0).
static const char* const kNeverBuiltRows[] = {"home_bg_clip_area", "home_banner_touch", "header_debug_menu_area",
                                              "home_tfa_icon"};
// `unknown` -- 2: named unreferenced, and nothing we hold identifies a 9.0.0 counterpart, so the answer is "we
// do not know", not a guess; both are its own hit areas, in its "older naming" sentence -- demoted, not resolved.
static const char* const kUnknownRows[] = {
    "home_info_message",
    "home_rotate_area",
};

// Build the manifest into `cfg.state` before `UiScene::create`, so each controller's FIRST page is the one this build's
// drivers resolve to and the `PROBE_TREE` dump shows it; the rest follow, `controllerPage()` reads back the first.
static void buildHomeState(UiLayoutConfig& cfg)
{
    UiStateManifest& m = cfg.state;

    // ---- the driver state, read from its own source ----
    // Ours `player_state/EventBadgeInfo.tsv`; `responses.json` NOT read (emulator harness); flags `GameSetting.tsv`.
    const auto& ps    = playerState();
    const auto badges = homeBadgeRecords();
    const bool haveExpd =
        ps.byClass.count("GameSetting") != 0 && ps.byClass.at("GameSetting").count("P_GS_FEATURE_EXPEDITION") != 0;
    const std::string expdFlag = ps.str("GameSetting", "P_GS_FEATURE_EXPEDITION");
    const auto slotRows        = homeIconSlotRows();
    // The bool tail of every `P_GS_FEATURE_*` handler is `cmp w0,#0; cset ne` (F5): "1"/"true"/"2" enable, only "0"
    // disables; a key never SET is a third state, absent != empty (GLOSSARY 4), reported not read as off.
    const bool expeditionOn = haveExpd && expdFlag != "0";
    // `GateUtil::getInSessionMissionMst(2)` / `(6)`: the in-session mission state the Vortex orb and Arms tile read; no
    // mission model here, so the honest value is ABSENT -- reported below and keyed off by name, never invented.
    const bool inSessionMission2 = false;
    const bool inSessionMission6 = false;

    printf(
        "%s: drivers: EventBadgeInfo=%zu record(s) [our state: player_state/EventBadgeInfo.tsv]; "
        "P_GS_FEATURE_EXPEDITION=%s -> %s; in-session mission 2/6 absent (there is no mission model); "
        "icon MST rows=%zu\n",
        cfg.tag.c_str(), badges.size(), haveExpd ? expdFlag.c_str() : "NEVER SET",
        expeditionOn ? "enabled" : "disabled", slotRows.size());
    for (const auto& kv : badges)
        printf("%s: badge record: %-32s isDisp=%d frame='%s'\n", cfg.tag.c_str(), kv.first.c_str(), (int)kv.second.disp,
               kv.second.frame.c_str());
    for (const auto& kv : slotRows)
        printf("%s: join: F_HOME_SCREEN_ICON_MST slot %-3s -> row '%s'\n", cfg.tag.c_str(), kv.first.c_str(),
               kv.second.c_str());

    // ---- axis 1: the Main bar's badge (driver (ii), a reply payload) ----
    // One axis for all four tiles: one mechanism, one `QB47tpMF` reply; page 0 is what THIS build resolves to.
    {
        // one axis per tile, not one for the Main bar -- found by running it: the four tiles resolve to DIFFERENT
        // pages of the SAME reply (one lit, three not), so the axis name is the tile's own badge key.
        for (const auto& t : kMainBarTiles)
        {
            const auto b = badges.find(t.key);
            // `resolveBadgePages` holds D1, NOT here: this runs BEFORE `UiScene::create` (which loads the atlases), so
            // `getSpriteFrameByName` gave null and the test read as "never lit" -- such a test is wrong, not weaker.
            const bool lit = b != badges.end() && b->second.disp && !b->second.frame.empty();
            StateAxis c;
            c.name  = t.key;
            c.pages = {lit ? std::string(t.key) : std::string("blank"), "blank", t.key};
            m.controllers.push_back(c);
            Gear g;
            g.row        = t.row;
            g.property   = GearProperty::Frame;
            g.controller = c.name;
            g.base       = GearValue{true, t.fallback, 1.0f};  // the fallback IS the client's base state
            g.pages      = {{std::string(t.key), GearValue{true, b != badges.end() ? b->second.frame : "", 1.0f}}};
            g.driver =
                "(ii) EventBadgeInfo::isDisp/getIconName -> HomeMainMenuIcon::setIcon 0x21e6f58; the record is "
                "OUR state (player_state/EventBadgeInfo.tsv)";
            g.clears = "a key with no record, or one whose isDisp is false -> the fallback blank banner";
            m.gears.push_back(g);
            printf("%s: badge %-32s -> page=%-30s frame='%s'\n", cfg.tag.c_str(), t.key, lit ? t.key : "blank",
                   lit ? b->second.frame.c_str() : t.fallback);
        }
    }

    // ---- axis 2..N: one per icon gate (each reads different state) ----
    // `isDispIcon` dispatches per slot, so each gate is its own axis; page 0 is what THIS build resolves to.
    const auto addGate = [&](const char* name, std::initializer_list<const char*> rows, bool on, const char* driver,
                             const char* clears) {
        StateAxis c;
        c.name  = name;
        c.pages = {on ? "true" : "false", "true", "false"};
        m.controllers.push_back(c);
        for (const char* row : rows)
        {
            Gear g;
            g.row        = row;
            g.property   = GearProperty::Visible;
            g.controller = name;
            g.base       = GearValue{false, "", 1.0f};  // a SLOT's default is ABSENT (GLOSSARY 4)
            g.pages      = {{"true", GearValue{true, "", 1.0f}}};
            g.driver     = driver;
            g.clears     = clears;
            m.gears.push_back(g);
        }
    };

    // ---- the Main bar's state pass: availability, orbs, event strips ----
    // `updateMainMenuIcon` 0x1e56c94; `setMask` 0x21e7200 / white 0x21e71a0; orbs 0x1d9f324; 0x1e4988c, 0x1e49814.
    {
        const bool arenaOpen     = functionValid("FUNCTION_REEL_COLOSSEUM");
        const bool dimensionOpen = functionValid("FUNCTION_REEL_DIMENSION");
        const bool armsOpen      = dimensionOpen && inSessionMission6;
        const bool vortexOrbOn   = dimensionOpen && inSessionMission2;
        const long long orbPoint = ps.num("UserTeamInfo", "clsmOrbPoint");
        const long long orbMax   = ps.num("UserTeamInfo", "clsmOrbPointMax");
        const bool clsmOrbFull   = orbPoint >= orbMax;  // UserTeamInfo::isClsmOrbFullRecovery 0x1d87cf4
        // The pools' `isFullRecovery` is unreadable (no mission model), but their labels can only show when their orb
        // does -- both resolve off; the two axes exist with that branch documented, so only page values change.
        const bool vortexRecoverOn = false;
        const bool armsRecoverOn   = false;

        const auto addTint = [&](const char* axis, const char* row, const char* driver, const char* clears) {
            Gear g;
            g.row        = row;
            g.property   = GearProperty::Tint;
            g.controller = axis;
            g.base       = GearValue{true, "", 1.0f};                              // the fresh sprite's white
            g.pages      = {{"false", GearValue{true, "", 1.0f, 100, 100, 100}}};  // GameSprite::setMask()
            g.driver     = driver;
            g.clears     = clears;
            m.gears.push_back(g);
        };
        const MainBarTile& arena  = *tileOf("HOME_MAINMENU_ARENA_ICON");
        const MainBarTile& vortex = *tileOf("HOME_MAINMENU_DIMENSIONS_ICON");
        const MainBarTile& arms   = *tileOf("HOME_MAINMENU_ARMS_ICON");

        const char* const kArenaDriver =
            "(i) isOpenedArena() 0x1e4e88c = the +0x626 byte, written once in HomeScene::initialize 0x1e4988c "
            "from FunctionMstList::isValid(FUNCTION_REEL_COLOSSEUM)";
        const char* const kDimDriver =
            "(i) the +0x625 byte, written once in HomeScene::initialize 0x1e49814 from "
            "FunctionMstList::isValid(FUNCTION_REEL_DIMENSION)";
        const char* const kTableClears =
            "no in-session path: the byte is read from the shipped F_FUNCTION_MST, which the client downloads "
            "once per session";
        const char* const kArmsDriver =
            "(i) isOpenedEquipGrow() = GateUtil::getInSessionMissionMst(6) != 0 && +0x625 "
            "(FUNCTION_REEL_DIMENSION)";
        const char* const kArmsClears = "a served in-session mission 6 (the equip-grow session)";

        // Arena -- one bool for both writes; labels when the colosseum orb is not full.
        addGate("isOpenedArena", {arena.orbRows[0], arena.orbRows[1], arena.orbRows[2]}, arenaOpen, kArenaDriver,
                kTableClears);
        addTint("isOpenedArena", arena.row, kArenaDriver, kTableClears);
        addGate("arena_orb_recover", {arena.recoverRows[0], arena.recoverRows[1]}, arenaOpen && !clsmOrbFull,
                "(i) updateMainMenuIcon: labels = the arena orb bool && !UserTeamInfo::isClsmOrbFullRecovery() "
                "0x1d87cf4 (point >= max)",
                "clsmOrbPoint < clsmOrbPointMax");
        // Vortex -- availability tints; the orb needs the mission-2 conjunction the client computes inline.
        addGate("isOpenedDimension", {}, dimensionOpen, kDimDriver, kTableClears);
        addTint("isOpenedDimension", vortex.row, kDimDriver, kTableClears);
        addGate("vortex_orb_visible", {vortex.orbRows[0], vortex.orbRows[1], vortex.orbRows[2]}, vortexOrbOn,
                "(i) updateMainMenuIcon 0x1e56c94: orb = +0x625 && GateUtil::getInSessionMissionMst(2) != 0",
                "a served in-session mission 2 (the event-raid session)");
        addGate("vortex_orb_recover", {vortex.recoverRows[0], vortex.recoverRows[1]}, vortexRecoverOn,
                "(i) updateMainMenuIcon: labels = the vortex orb bool && !UserPointBase::isFullRecovery() "
                "0x1d9f324 on the mission-2 pool",
                "a served mission-2 pool that is not full -- no mission state exists yet, so the pool is never "
                "read and this resolves hidden");
        // Arms -- availability is the conjunction; same bool for the orb, labels need the pool.
        addGate("isOpenedEquipGrow", {arms.orbRows[0], arms.orbRows[1], arms.orbRows[2]}, armsOpen, kArmsDriver,
                kArmsClears);
        addTint("isOpenedEquipGrow", arms.row, kArmsDriver, kArmsClears);
        addGate("arms_orb_recover", {arms.recoverRows[0], arms.recoverRows[1]}, armsRecoverOn,
                "(i) updateMainMenuIcon: labels = the arms orb bool && !UserPointBase::isFullRecovery() 0x1d9f324 "
                "on the mission-6 pool",
                "a served mission-6 pool that is not full -- no mission state exists yet, so the pool is never "
                "read and this resolves hidden");
        printf(
            "%s: main bar: arena=%d dim=%d arms=%d vortexOrb=%d clsmFull=%d (orb %lld/%lld); world always "
            "available; no mission state -> mission 2/6 considered absent\n",
            cfg.tag.c_str(), (int)arenaOpen, (int)dimensionOpen, (int)armsOpen, (int)vortexOrbOn, (int)clsmOrbFull,
            orbPoint, orbMax);

        // The two event-announce strips: `updateEventIcon` 0x21e8954 rebuilds the strip from the record's icon list and
        // sets `isDisp`, so a missing record HIDES the row -- `campaignAnnounce_1-off.png` never drawn.
        for (const auto& s : kEventStrips)
        {
            const auto b   = badges.find(s.key);
            const bool lit = b != badges.end() && b->second.disp && !b->second.frame.empty();
            StateAxis c;
            c.name  = s.key;
            c.pages = {lit ? std::string(s.key) : std::string("blank"), "blank", s.key};
            m.controllers.push_back(c);
            Gear v;
            v.row        = s.row;
            v.property   = GearProperty::Visible;
            v.controller = c.name;
            v.base       = GearValue{false, "", 1.0f};
            v.pages      = {{std::string(s.key), GearValue{true, "", 1.0f}}};
            v.driver =
                "(ii) EventBadgeInfo::isDisp -> HomeMainMenuIcon::updateEventIcon 0x21e8954; the record is OUR "
                "state (player_state/EventBadgeInfo.tsv)";
            v.clears = "a key with no record, or one whose isDisp is false -> hidden";
            m.gears.push_back(v);
            Gear f;
            f.row        = s.row;
            f.property   = GearProperty::Frame;
            f.controller = c.name;
            f.base       = GearValue{false, "", 1.0f};
            f.pages      = {
                {std::string(s.key), GearValue{true, b != badges.end() ? b->second.frame : std::string(), 1.0f}}};
            f.driver =
                "(ii) the record's own frame name (`getIconName` returns f2 only if the frame exists, 0x1df4c6c; "
                "and a missing frame is downgraded below)";
            f.clears = "as above";
            m.gears.push_back(f);
            printf("%s: event strip %-32s -> page=%-32s frame='%s'\n", cfg.tag.c_str(), s.key, lit ? s.key : "blank",
                   lit ? b->second.frame.c_str() : "-");
        }
    }
    // The four gated slots that DO have a layout row; `F_HOME_SCREEN_ICON_MST` gives five gated slots layout number 0
    // (no row), so there is nothing to gate -- the join above prints that and this list depends on it.
    addGate("isDispEmblemIcon", {"home_icon_4"},
            functionValid("FUNCTION_EMBLEM_EVENT") && functionValid("FUNCTION_REEL_DIMENSION"),
            "(i) isDispEmblemIcon 0x21ef09c = FunctionMstList::isValid(FUNCTION_EMBLEM_EVENT) && "
            "isValid(FUNCTION_REEL_DIMENSION), both '1' in the shipped F_FUNCTION_MST",
            "no page clears it in-session: the flag is read from the shipped table, which the client downloads "
            "once per session");
    addGate("isDispPanelQuestIcon", {"home_icon_5"}, functionValid("FUNCTION_PANEL_QUEST"),
            "(i) isDispPanelQuestIcon 0x21ef488 = FunctionMstList::isValid(FUNCTION_PANEL_QUEST), '1' shipped",
            "as above -- a shipped-table gate has no in-session clearing path");
    addGate("isDispExpdIcon", {"home_icon_7"}, expeditionOn,
            "(iii) isDispExpdIcon 0x21ef5f4 = sgExpdManager::getFeatureFlag() != 0, set by "
            "P_GS_FEATURE_EXPEDITION -> setFeatureEnabled 0x1f9fe5c",
            "a later PJm9d197 reply with the key '0' or absent (the bool tail is 'cmp w0,#0; cset ne')");
    // D6: a LITERAL here, against this file's invariant: an ASSUMPTION, not a read -- no served reply advertises 900;
    // reading it needs `F_GACHA_MST` (+0x8c == 900) joined to an in-period `GachaScheduleMst`.
    addGate("isDispAdsGachaIcon", {"home_icon_2"}, false,
            "(i) isDispAdsGachaIcon 0x21eef50 = a GachaMst row with +0x8c == 900 && an in-period "
            "GachaScheduleMst && GachaBannerDownloader::isActiveGacha()",
            "a PcUrGH13/4D5k8dpI reply advertising gacha type 900 with a downloaded banner");

    // The two current-generation mini-blocks whose gates resolve FALSE for what we serve. The panel-quest
    // block is the same shape with its gate TRUE, so it stays drawn.
    addGate("isOpenedRaid", {"home_raid_orb_icon", "home_raid_orb_info_bg", "home_raid_orb_info_num"}, false,
            "(i) isOpenedRaid 0x1e4e894 = GateUtil::getInSessionMissionMst(2) != 0; no in-session mission 2 "
            "is served",
            "a served in-session mission 2 (the raid session)");
    addGate("isDispComebackQuestIcon", {"home_comebackquest_icon", "home_comebackquest_icon_badge"}, false,
            "(i) isDispComebackQuestIcon 0x21eefe8 = isValid(FUNCTION_COMEBACK_QUEST) && "
            "sgUserComebackQuestInfoList::isUserComebackQuestActive(); the function row is '1', no comeback "
            "info is served",
            "a served sgUserComebackQuestInfoList with an active quest");
    // `setPanelQuestNotif` 0x21f087c returns early unless `isAnyActivePanelQuestsNew()` (0x1340fa0) is true, so
    // the NEW badge is state-driven, not always-on. Nothing we serve has an active new panel quest.
    addGate("isAnyActivePanelQuestsNew", {"pq_badge_new_icon"}, false,
            "(i) sgPanelQuestScheduleMstList::isAnyActivePanelQuestsNew 0x1340fa0, read by "
            "sgHomeIconUtils::setPanelQuestNotif 0x21f087c before it creates the badge",
            "a served panel-quest schedule with an active new quest");

    // The client builds ONE set (`setOrnamentVisionCard`/`setNoneOrnamentVisionCard`); we built both. Page =
    // `UserVisionCardInfo.tsv`; rows PLAIN (0x1e55f88); BGM rows (group ornament_vc).
    {
        StateAxis c;
        c.name  = "ornament_vc_equipped";
        c.pages = {"none", "equipped"};
        m.controllers.push_back(c);
        const struct
        {
            const char* row;
            bool onEquipped;
        } vc[] = {
            {"home_ornament_vision_card_object", true},  // the real card: equipped only
            {"home_ornament_vision_card_shadow", true},
            {"home_ornament_vision_card_default_object", false},  // the grey "no VC" card: none only
            {"home_ornament_vision_card_default_shadow", false},
            {"home_ornament_vision_card_bgm_bg", true},
            {"home_ornament_vision_card_bgm_bg_partition", true},
            {"home_ornament_vision_card_bgm_label", true},
            {"home_ornament_vision_card_bgm_change_button", true},
            {"home_ornament_vision_card_bgm_change_button_touch_area", true},
        };
        for (const auto& v : vc)
        {
            Gear g;
            g.row        = v.row;
            g.property   = GearProperty::Visible;
            g.controller = c.name;
            g.base       = GearValue{!v.onEquipped, "", 1.0f};
            g.pages      = {{"equipped", GearValue{v.onEquipped, "", 1.0f}}};
            g.driver     = "(i) setOrnamentVisionCard 0x1e52a74 / setNoneOrnamentVisionCard 0x1e56014";
            g.clears     = "a VC in the player state -> 'equipped' (the real card + BGM UI), else 'none'";
            m.gears.push_back(g);
        }
    }

    // `home_icon_8`/`home_icon_102` are layout rows the shipped MST names no slot for, so `createSpriteIcon` never
    // builds them (it composes the name from a slot's `QvqubbO7`); base drawn, page `mst` not built.
    {
        std::vector<std::string> orphans;
        for (const char* r :
             {"home_icon_1", "home_icon_2", "home_icon_3", "home_icon_4", "home_icon_5", "home_icon_6", "home_icon_7",
              "home_icon_8", "home_icon_9", "home_icon_10", "home_icon_101", "home_icon_102", "home_icon_103"})
        {
            const std::string name(r);
            const bool joined =
                std::any_of(slotRows.begin(), slotRows.end(), [&](const auto& kv) { return kv.second == name; });
            if (joined)
                continue;
            orphans.push_back(name);
            Gear g;
            g.row        = r;
            g.property   = GearProperty::Visible;
            g.controller = "home_icon_layout_join";
            g.base       = GearValue{true, "", 1.0f};
            g.pages      = {{"mst", GearValue{false, "", 1.0f}}};
            g.driver =
                "(i) F_HOME_SCREEN_ICON_MST QvqubbO7 -- no slot's layout number is this row's number. "
                "`home_icon_102` came from the GATE, not the join: slot 15 "
                "(CHOCCOBO SLOT) maps to layout 0, so the Chocobo icon never came through the icon "
                "MST at all -- `HomeScene::setLayout` 0x1e4a134 loads layout_slotminigame_icon.csv by "
                "its OWN loadLayoutFromFileLoader call, gated by isDispSlotIcon 0x21ef3f8 -> "
                "SlotManager::isSlotActive(). The role survives under `layout_slotminigame_icon1` "
                "(same 284x106 box, same frame), and the row-name composer at 0x1cae6f8 can only build "
                "a key the MST supplies, which no slot does.  THE 'no byte hits' LEG IS NOT EVIDENCE "
                "(audit finding 2): EVERY layout row name scores 0 -- controls `home_icon_103`, "
                "`home_icon_1`, `home_icon_4`, `slot_badge` -- while real frame names score 1, so that "
                "test cannot tell this row from any other. The GATE leg above is what decides it. And "
                "'unreachable' means 'never an MST target', not 'not a row': we still BUILD the row and "
                "hide it with this gear, which is the right outcome for a row no slot can reach";
            g.clears =
                "a shipped F_HOME_SCREEN_ICON_MST giving some slot layout number 102 -- the join this "
                "turns on -- or a build whose code names the row; NOT a Chocobo-slot event, which "
                "never reached this row";
            m.gears.push_back(g);
        }
        StateAxis c;
        c.name  = "home_icon_layout_join";
        c.pages = {"mst", "csv_only"};
        m.controllers.push_back(c);
        printf("%s: icon join: %zu of 13 layout rows named by no MST slot -> %s\n", cfg.tag.c_str(), orphans.size(),
               orphans.empty() ? "(none)" : orphans.front().c_str());
    }

    // `DAILY LOGIN` (slot 6 -> `home_icon_3`) has NO visibility gate: `setupDailyLoginIcon` 0x21f023c picks one of six
    // FRAMES from three flags (F1 gives the names, not the conditions), so only the default page is selectable.
    {
        StateAxis c;
        c.name  = "daily_login_frame";
        c.pages = {"default", "follow_new_player", "follow_comeback"};
        m.controllers.push_back(c);
        Gear g;
        g.row        = "home_icon_3";
        g.property   = GearProperty::Frame;
        g.controller = c.name;
        g.base       = GearValue{true, "mypage_icon_dailyreward1.png", 1.0f};
        g.pages      = {{"follow_new_player", GearValue{true, "mypage_icon_dailyreward1_wlb.png", 1.0f}},
                        {"follow_comeback", GearValue{true, "mypage_icon_dailyreward1_cmb.png", 1.0f}}};
        g.driver     = "(i) sgHomeIconUtils::setupDailyLoginIcon 0x21f023c -- 3 flags -> 6 frames; NO visibility gate";
        g.clears =
            "NewPlayerLoginBonusScene::isNewPlayerLoginBonusValid / ComebackLoginBonusScene::"
            "isComebackLoginBonusValid going false -- PREDICATES NOT RECOVERED, so only 'default' "
            "is ever selected";
        m.gears.push_back(g);
    }

    // 9 -> `home_icon_103`: `mypage_icon_mail1.png` vs `mypage_icon_expedition1.png`; 0x21f0374, 0x2f9b40b, 0x2f9b428,
    // 0x21f1260, 0x21efda0, 0x21ece78, 0x21ecf40, 0x21efe10, 0x1e48de0, 0x1e57ecc, all audited.
    {
        StateAxis c;
        c.name  = "mail_slot_frame";
        c.pages = {"plain", "gold_claimable"};
        m.controllers.push_back(c);
        Gear g;
        g.row        = "home_icon_103";
        g.property   = GearProperty::Frame;
        g.controller = c.name;
        g.base       = GearValue{true, "mypage_icon_mail1.png", 1.0f};
        g.pages      = {{"gold_claimable", GearValue{true, "home_submenu_mail_gold_2.png", 1.0f}}};
        g.driver =
            "(ii) t8TPs6o2 sC84jvZH -> UpdateInfo::setNewMailCnt +0x60 -> setupMailIcon 0x21f0334 "
            "(icon slot 9); also Ei5Kx2Bb on QB47tpMF";
        g.clears =
            "a RoyalParadeEntryInfoResponse whose 'G06ikrcL' is not 1, or no such reply -> early-out at "
            "0x21f0374, leaving the base frame. (Was 'NOT RECOVERED'; since recovered.) We hold no "
            "such response, so 'plain' is selected";
        m.gears.push_back(g);
    }

    // `layout_home_icons.csv`'s frame column is a permuted placeholder; the client writes each frame itself
    // (`createSpriteIcon` 0x21ef954), audited.
    {
        StateAxis c;
        c.name  = "home_icon_frame";
        c.pages = {"client"};
        m.controllers.push_back(c);
        const struct
        {
            const char* row;    // the layout row the host draws
            const char* frame;  // the client's own frame string for that row's slot
        } iconFrames[] = {
            {"home_icon_2", "mypage_adfeature_icon1.png"},   // slot 1  ADS GACHA
            {"home_icon_6", "mypage_icon_mission1.png"},     // slot 2  SP CHALLENGE
            {"home_icon_101", "mypage_icon_news1.png"},      // slot 8  NEWS
            {"home_icon_5", "mypage_icon_pq1.png"},          // slot 17 PANEL QUEST
            {"home_icon_7", "mypage_icon_expedition1.png"},  // slot 19 EXPEDITION
            {"home_icon_10", "rule_icon1.png"},              // slot 22 ROOKIE GUIDE (quest2.plist)
        };
        for (const auto& f : iconFrames)
        {
            Gear g;
            g.row        = f.row;
            g.property   = GearProperty::Frame;
            g.controller = c.name;
            g.base       = GearValue{true, f.frame, 1.0f};
            g.driver =
                "(i) sgHomeIconUtils::createSpriteIcon 0x21ef954 writes the slot's own frame "
                "string; the CSV frame column is a layout-editor placeholder";
            g.clears = "static: this row's frame does not vary with state (daily login and mail have their own gears)";
            m.gears.push_back(g);
        }
        // Slot 7 BUNDLE (`home_icon_1`) is an SS5 animation: `bundle_animation.ssbp` @0x21f0404-0x21f0430,
        // `setBundleAnimation` 0x21f048c; no static frame exists, so with the SS5 player parked the row is HIDDEN.
        {
            StateAxis b;
            b.name  = "bundle_icon_ss5";
            b.pages = {"parked", "ss5"};
            m.controllers.push_back(b);
            Gear g;
            g.row        = "home_icon_1";
            g.property   = GearProperty::Visible;
            g.controller = b.name;
            g.base       = GearValue{false, "", 1.0f};
            g.pages      = {{"ss5", GearValue{true, "", 1.0f}}};
            g.driver     = "(i) setBundleIcon 0x21f0380 builds an SS5 player, not a sprite (bundle_icon_anime)";
            g.clears     = "the SS5 player landing; no static frame exists in the corpus";
            m.gears.push_back(g);
        }
    }

    // One axis, three pages, one gear per row; the page is `PROBE_MANIFEST_PAGE`, DEFAULT `current` (the client's row
    // set, so none of these classes draws) -- both halves observable in `PROBE_TREE`.
    {
        StateAxis c;
        c.name  = "home_row_generation";
        c.pages = {"current", "legacy", "never_built", "unknown"};
        m.controllers.push_back(c);
        size_t n[3] = {0, 0, 0};
        for (const char* r : kLegacyRows)
        {
            m.gears.push_back(shownOnPage(r, c.name.c_str(), "legacy",
                                          "page 'legacy' draws this class for inspection; the default (current) "
                                          "is the client's set"));
            ++n[0];
        }
        for (const char* r : kNeverBuiltRows)
        {
            m.gears.push_back(shownOnPage(r, c.name.c_str(), "never_built",
                                          "page 'never_built' draws this class; the client never builds it"));
            ++n[1];
        }
        for (const char* r : kUnknownRows)
        {
            m.gears.push_back(shownOnPage(r, c.name.c_str(), "unknown",
                                          "page 'unknown' draws this class; neither class was established"));
            ++n[2];
        }
        printf(
            "%s: M2 classification: legacy=%zu never_built=%zu unknown=%zu total=%zu "
            "(78 in the 2026-10-01 census, +1 since)\n",
            cfg.tag.c_str(), n[0], n[1], n[2], n[0] + n[1] + n[2]);
    }

    // Put the SELECTED page of the generation axis first, so the PROBE_TREE dump shows it.
    const char* want       = getenv("PROBE_MANIFEST_PAGE");
    const std::string page = want ? want : "current";
    for (auto& c : m.controllers)
        if (c.name == "home_row_generation")
        {
            const auto it = std::find(c.pages.begin(), c.pages.end(), page);
            if (it != c.pages.end())
                std::rotate(c.pages.begin(), it, it + 1);
            else
                printf("%s: PROBE_MANIFEST_PAGE='%s' is not a page; using 'current'\n", cfg.tag.c_str(), page.c_str());
            break;
        }
}

// `getIconName` 0x1df4c6c gates on the frame EXISTING, so art we do not hold lands as no record; AFTER
// `UiScene::create`; differential: three `EventBadgeInfo.tsv` variants (`PROBE_PLAYER_STATE`/`PROBE_PLAYER_SET`).
static void resolveBadgePages(UiScene* ui, const UiStateManifest& state, const char* tag)
{
    int downgraded   = 0;
    const auto check = [&](const char* keyC) {
        const std::string key(keyC);
        if (ui->controllerPage(key) != key)  // not on the lit page: nothing to check
            return;
        // The candidate frame is the gear's own value for that page, so this reads the manifest rather than
        // re-deriving it -- there is no second copy of the badge logic to drift out of step.
        for (const auto& g : state.gears)
        {
            if (g.controller != key || g.property != GearProperty::Frame)
                continue;
            const auto p = g.pages.find(key);
            if (p == g.pages.end() || !p->second.has_value())
                break;
            const std::string& frame = p->second->text;
            if (!frame.empty() && SpriteFrameCache::getInstance()->getSpriteFrameByName(frame) == nullptr)
            {
                printf("%s: %s names '%s', which no atlas holds -> blank page (as for no record)\n", tag, key.c_str(),
                       frame.c_str());
                ui->setControllerPage(key, "blank");
                ++downgraded;
            }
            break;
        }
    };
    for (const auto& t : kMainBarTiles)
        check(t.key);
    for (const auto& s : kEventStrips)
        check(s.key);
    if (downgraded)
        printf("%s: %d badge page(s) downgraded to the unheld-frame case\n", tag, downgraded);
}

// `setBattleBgEffect` 0x1b30be8 / `addPlayer` 0x1ee6a54: FILE # CELLMAP, PACK/ANIME, LAYER_OFFSET[, Y_OFFSET],
// `&`-joined; `addResource` once, one player per layer; Y_OFFSET adds to y, not a frame.

static void startBattleBgLayers(UiScene* ui, const std::string& spec)
{
    if (spec.empty())
        return;
    ax::Node* unitBg = ui->firstNode("unit_bg");
    const auto row   = ui->resolveRowRect("unit_bg", {});
    if (unitBg == nullptr || !row.has_value())
    {
        printf("HOME: SS5 backdrop not started - the 'unit_bg' node/row is missing\n");
        return;
    }
    const auto hash = spec.find('#');
    if (hash == std::string::npos)
    {
        printf("HOME: SS5 backdrop spec '%s' has no '#'; not started\n", spec.c_str());
        return;
    }
    // The recovered placement and the layer loop live in ONE home (`BattleBg::startLayers`); `anchorTopY` is the
    // anchor row's TOP edge in SCENE space (BattleBg's contract): one `toScenePoint` flip of the layout top-left.
    const float anchorTopY = layout::toScenePoint(row->topLeft(), ui->frame()).y;
    BattleBg::startLayers("HOME", unitBg, probeResW(), anchorTopY, unitBg->getContentSize().height, spec, 3);

    // `setBg` also creates the full-screen `gradation.png` (alpha 234 top to 4), `setOpacity(153)`,
    // `BlendFunc::ADDITIVE` (0x397ccc8); z 103 puts it over the SS5 layers, its position cancelling the parent's.
    const float canvasW = probeResW();
    if (auto* grad = Sprite::createWithSpriteFrameName("gradation.png"))
    {
        const Size fs = grad->getContentSize();
        grad->setAnchorPoint(Vec2(0, 0));
        grad->setPosition(Vec2(0, -unitBg->getPositionY()));
        if (fs.width > 0 && fs.height > 0)
            grad->setScale(canvasW / fs.width, probeResH() / fs.height);
        grad->setOpacity(153);
        grad->setBlendFunc(BlendFunc::ADDITIVE);
        grad->setLocalZOrder(103);
        unitBg->addChild(grad);
        printf("HOME: backdrop gradation overlay: opacity=153 additive scale=(%.3f,%.3f) at (0,%.0f)\n",
               grad->getScaleX(), grad->getScaleY(), -unitBg->getPositionY());
    }
    else
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   "HOME: 'gradation.png' UNRESOLVED - the client's additive light wash is missing",
                   {{"logical", "gradation.png"}, {"kind", "sprite_frame"}});
}

static void playTestVideo(UiScene* parent)
{
    const char* env = std::getenv("PROBE_VIDEO");
    std::string p;
    if (env && *env)
    {
        p = env;
    }
    else
    {
        p = res::Provider::instance().resolve("video/lb/test_alpha28.mkv");
    }
    auto* video = VideoNode::create(p);
    if (video == nullptr)
    {
        printf("HOME_VIDEO: could not open %s\n", p.c_str());
        return;
    }
    video->setLooping(false);
    const auto s = video->getContentSize();
    // Centred in ROOT layout coordinates; the node keeps its (0,0) anchor -- the box's layout top-left.
    layout::placeNode(video, parent->frame(),
                      {probeResW() * 0.5f - s.width * 0.5f, probeResH() * 0.5f - s.height * 0.5f}, {s.width, s.height},
                      {0.0f, 0.0f});
    video->setLocalZOrder(10000);
    parent->addChild(video);
    video->setOnComplete([parent, video]() {
        parent->scheduleOnce([video](float) {
            if (video->getParent() != nullptr)
                video->removeFromParent();
        }, 0.0f, "home-video-remove");
    });
    printf("HOME_VIDEO: %s -> one pass %.0fx%.0f over the home screen\n", p.c_str(), s.width, s.height);
    fflush(stdout);
}

UiScene* makeHomeUi(UiSlotHost& host)
{
    // The header's numbers come from the player state, so report it with the screen.
    printPlayerState("HOME");
    // The equipped ornament VC, resolved ONCE (HostData.cpp `resolveHomeVisionCard`): the bar's name label,
    // the ornament block's either/or page and the card art all read this one result.
    const VisionCardState homeVc = resolveHomeVisionCard();
    const std::string LH = res::dir("cpk_extract/common_lang/resources/Ver273_resources_common/layout/home") + "/";
    // The 6-icon nav bar is NOT one of `setLayout`'s ten: it is the SHARED footer (`setFooter` -> `setFooterLayout`
    // 0x1e84728/0x1e84764), then `updateFooter` 0x1e4ee4c, so Home composes 11 layouts.
    const std::string LF =
        res::dir("cpk_extract/common_lang/resources/Ver101_resources_common_pretutorial/layout/footer") + "/";
    // SHARED header: `layout_header.csv` filled by `UIHeader` -- the APK-tier copy, not Ver101, which carries five
    // unnamed rows (`header_bg`/`mypage_header_.png`, `mypage_stamina_gauge.png`): those made our bar TWO rows.
    const std::string LHD = res::dir("cpk_extract/apk/common/layout/header") + "/";

    UiLayoutConfig cfg;
    cfg.tag = "PROBE_HOME";
    // `PROBE_HOME_PART`=<substring of a csv name> renders ONE part of the hub alone (`cfg.onlyCsv`); with 11 layouts +
    // footer + header, "which layout drew that?" is otherwise a guess.
    if (const char* part = std::getenv("PROBE_HOME_PART"))
        cfg.onlyCsv = part;
    // `PROBE_HOME_ROW`=<row>[,<row>...] renders ONLY the named row(s), the row-level counterpart of `PROBE_HOME_PART`:
    // the mechanism is `cfg.onlyRow`, and its match rule is the row name itself.
    if (const char* rows = std::getenv("PROBE_HOME_ROW"))
    {
        std::string item;
        for (const char* p = rows;; ++p)
        {
            if (*p == ',' || *p == '\0')
            {
                if (!item.empty())
                    cfg.onlyRow.push_back(item);
                item.clear();
                if (*p == '\0')
                    break;
            }
            else if (*p != ' ')
                item.push_back(*p);
        }
    }
    cfg.csvs = {
        layoutFamilyCsv(LH, "layout_home"),  // the outer: the `*_offset` anchors + the home chrome
        res::file(LH, "layout_home_unit.csv"),
        res::file(LH, "layout_home_top_parts.csv"),
        res::file(LH, "layout_home_bottom_parts.csv"),
        res::file(LH, "layout_home_ornament_vision_card.csv"),
        res::file(LH, "layout_home_icons.csv"),  // loaded at the root (empty anchor)
        res::file(LH, "layout_home_comebackquest.csv"),
        res::file(LH, "layout_adfeature_icon_group.csv"),
        res::file(LH, "layout_home_raid_orb.csv"),
        res::file(LH, "layout_slotminigame_icon.csv"),
        res::file(LH, "layout_home_panelquest.csv"),
        layoutFamilyCsv(LF, "layout_footer"),  // the shared footer, composed by the base GameScene
        res::file(LHD, "layout_header.csv"),   // the shared top bar, composed by the base GameScene
    };
    cfg.sections = {{cfg.csvs[1], "home_unit_offset"},         {cfg.csvs[2], "home_top_parts_offset"},
                    {cfg.csvs[3], "home_bottom_parts_offset"}, {cfg.csvs[4], "home_ornament_vision_card_offset"},
                    {cfg.csvs[6], "home_grandmission_offset"}, {cfg.csvs[7], "home_adfeature_icon_group_offset"},
                    {cfg.csvs[8], "home_raid_orb_offset"},     {cfg.csvs[9], "home_slotminigame_icon_offset"},
                    {cfg.csvs[10], "home_panelquest_offset"}};
    // The header's font global (`UIHeader::LABEL_FONT_NAME`) is WRITTEN from `LocalizationManager::getDefaultFont()`
    // 0x1638f2c; header pixels are Roboto -- `ClientText::defaultFontPath()`.
    cfg.fontPath = ClientText::defaultFontPath();
    // Frames are split across versioned DELTA atlases plus `home.plist`; these carry a name the layouts reference. The
    // base `mypage_*` frames are absent from EVERY dump -> unresolved and reported, never substituted.
    cfg.assetDirs = {
        res::dir("cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/home") + "/",
        res::dir("cpk_extract/en/resources/Ver202_resources/image/ui/home") + "/",
        res::dir("cpk_extract/apk/common/image/ui/common") + "/",
        res::dir("cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/image/ui/home") + "/",
        res::dir("cpk_extract/en/resources/Ver202_resources/image/ui/panelquest") + "/",
        res::dir("cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/unit") + "/",
        res::dir("cpk_extract/common_lang/resources/Ver273_resources_common") + "/",
        res::dir("cpk_extract/common_lang/resources/Ver273_resources_common/image/ui/home") + "/",
        res::dir("cpk_extract/apk/common/image/ui/footer") + "/",  // the shared footer bar (JP art)
        res::dir("cpk_extract/apk/common/image/ui/header") + "/",  // the shared top bar
        res::dir("cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/gacha") + "/",  // footer hint balloon
        res::dir("cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/quest") + "/",  // rule_icon1.png
        // World badge art is a plain file at `en/campaign_ui/Ver5_campaign_ui/`.
        res::dir("cpk_extract/en/campaign_ui/Ver5_campaign_ui") + "/"};
    // Footer labels are BAKED INTO the art: the EN overlay must lead (first-wins) or the bar shows JP; quoted in
    // not inline: a non-ASCII glyph breaks clang-format's columns.
    cfg.atlases = {{"mypage_ext3.plist", "mypage_ext3.png"},
                   {"mypage_ext2.plist", "mypage_ext2.png"},
                   {"mypage.plist", "mypage.png"},
                   {"home.plist", "home.png"},
                   {"panelquest.plist", "panelquest.png"},
                   {"common.plist", "common.png"},
                   {"common3.plist", "common3.png"},
                   {"unit_ext3.plist", "unit_ext3.png"},
                   {res::path("cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/footer/footer.plist"),
                    res::path("cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/footer/footer.png")},
                   {"footer.plist", "footer.png"},
                   // The header's captions are BAKED INTO the art too (stamina / time-to-recover / time-to-rank-up), so
                   // the EN overlay must lead (first-wins) as for the footer. Both carry 27 frames.
                   {res::path("cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/header/header.plist"),
                    res::path("cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/header/header.png")},
                   {"header.plist", "header.png"},  // the shared top bar (JP base, second)
                   {"gacha.plist", "gacha.png"},    // `gacha_stepup_balloon.png` (the footer hint balloon)
                   {res::path("cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/quest/quest2.plist"),
                    res::path("cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/quest/quest2.png")},
                   // The EN overlay is a PARTIAL `common.plist` (144 frames, no `arrow_large_r.png`), so it loads as a
                   // second path-named atlas and first-wins merges it over the base; `badge_long.png` lives only here.
                   {res::path("cpk_extract/apk/en__sd__resources__resources_pretutorial/image/ui/common/common.plist"),
                    res::path("cpk_extract/apk/en__sd__resources__resources_pretutorial/image/ui/common/common.png")},
                   // the backdrop's additive light wash (`gradation.png`, 640x600) lives here; the
                   // client's `setBg` creates it itself - see `startBattleBgLayers`.
                   {res::path("cpk_extract/apk/en__sd__resources__resources_pretutorial/image/ui/common/common2.plist"),
                    res::path("cpk_extract/apk/en__sd__resources__resources_pretutorial/image/ui/common/common2.png")}};
    cfg.designH = probeResH();
    // `home_icon_101/102/103_offset` is (0,0) on 960/1024 and (0,120) on 1136; `createSpriteIcon` 0x21ef954 composes
    // the point from the row. Without it those icons sit ~120 design px too high.
    if (probeResH() > 1024)
    {
        for (const char* r : {"home_icon_101", "home_icon_102", "home_icon_103"})
            cfg.rowYOffset[r] = 120.0f;
    }
    // `layout_home_ornament_vision_card.csv` 960 rows only at `UserState+0x198 == 4`; 0x1ad68b0 stores 3 (0x2f3bcc8),
    // so PLAIN. Background: `setBg` 0x1e54fd4, `EffectInfo` = `battle_bg_0002_02.ssbp`, 216 = y offset.
    const BattleBgRow bgRow = battleBgRow();
    std::string bgEffectSpec;
    if (bgRow.found)
    {
        bgEffectSpec             = bgRow.effectInfo;
        const std::string bgPath = resolveBattleBgFile(bgRow.image);
        printf("HOME: unit_bg battle-bg row %lld (resource %lld) image='%s' -> %s | effect='%s'\n", bgRow.rowId,
               bgRow.resourceId, bgRow.image.c_str(), bgPath.empty() ? "UNRESOLVED" : bgPath.c_str(),
               bgRow.effectInfo.c_str());
        if (!bgPath.empty())
            cfg.frameAliases["BattleBackGround.jpg"] = bgPath;
    }
    else
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   "HOME: unit_bg battle-bg row NOT FOUND in F_BATTLE_BG_MST; the placeholder stays unresolved",
                   {{"logical", "unit_bg"}, {"kind", "master_row"}});
    // The client's own crop + natural-size placement for that image (UiScene's centre-crop path).
    cfg.centreCropRows.push_back("unit_bg");
    // the row family is the client's own bucket: 0x1e55f88 and 0x1e554b4 suffix by `UserState+0x198` -- 9 ->
    // `_resolution_1024`, 4 -> `_resolution_960`, else PLAIN; our 640x1136 design stores 3, so ours are plain.
    cfg.hidden.push_back("*_resolution_960");
    cfg.hidden.push_back("*_resolution_1024");
    // `[sample]vision_card_object_disp_position` is the layout editor's SAMPLE (a centred card at 30,40): the client
    // never builds it -- the point is the object row plus `VisionCardUI`'s constants -- and its frame is in no atlas.
    cfg.hidden.push_back("[sample]vision_card_object_disp_position");
    // no `_resolution_1136` member exists; Unresolved authored frames (`testbanner_01..04.png`,
    // `icon_dailyreward1.png`); the client writes them (0x21e6f58, 0x21f023c, 0x21f0334), we build empty for `Frame`.
    cfg.codeWrittenArt = {
        "home_bottom_parts_main_menu_arena_button", "home_bottom_parts_main_menu_sp_dungeon_button",
        "home_bottom_parts_main_menu_world_button", "home_bottom_parts_main_menu_equip_grow_button",
        "home_icon_3",    // DAILY LOGIN (icon slot 6) -- six frames, no visibility gate
        "home_icon_103",  // MAIL (icon slot 9)
        "home_icon_4",
        // D12: seven more with an EMPTY frame column in `layout_home_bottom_parts.csv`, ABSENT not drawn-wrong; the
        // client writes `home_mainmenu_bg3.png`/`home_gauge_hp.png`; `main_menu_` infix, not `..._unit_hp_gauge_*`.
        "home_bottom_parts_main_menu_bg_left", "home_bottom_parts_main_menu_bg_right",
        "home_bottom_parts_main_menu_unit_hp_gauge_1", "home_bottom_parts_main_menu_unit_hp_gauge_2",
        "home_bottom_parts_main_menu_unit_hp_gauge_3", "home_bottom_parts_main_menu_unit_hp_gauge_4",
        "home_bottom_parts_main_menu_unit_hp_gauge_5"};  // party HP gauge x5 (icon slot 11) -- gated by the
    // The `isDispEmblemIcon` axis resolves TRUE, so the row was VISIBLE at 0x0. Nine-slice (`setMainMenuBackInfoLayout`
    // 0x1e533e4): `home_gauge_hp.png` 24x12 into 85x12; the gauge needs party HP.
    cfg.scale9Rows["home_bottom_parts_main_menu_bg_left"]  = "home_mainmenu_bg3.png";
    cfg.scale9Rows["home_bottom_parts_main_menu_bg_right"] = "home_mainmenu_bg3.png";
    // The client's own cap insets for the halves -- `Rect(23,13,8,140)` on the 54x166 art (0x1e534dc / 0x1e5358c: 23
    // px end caps, a 13 px rim, an 8x140 centre); the 1 px default smears the art instead of stretching its centre.
    cfg.scale9Insets["home_bottom_parts_main_menu_bg_left"]  = {23, 13, 8, 140};
    cfg.scale9Insets["home_bottom_parts_main_menu_bg_right"] = {23, 13, 8, 140};
    for (const char* r : {"home_bottom_parts_main_menu_unit_hp_gauge_1", "home_bottom_parts_main_menu_unit_hp_gauge_2",
                          "home_bottom_parts_main_menu_unit_hp_gauge_3", "home_bottom_parts_main_menu_unit_hp_gauge_4",
                          "home_bottom_parts_main_menu_unit_hp_gauge_5"})
        cfg.scale9Rows[r] = "home_gauge_hp.png";
    // `home_icon_4`'s `mypage_icon_bundle1.png` is in NO plist; CLIENT art `mypage_icon_emblempass1.png`
    // (`mypage_ext3.plist`), at 0x21ecf70 (0x21eba80). 0x21ecfa0 is a stack temporary; 0x21efde0 verified.
    cfg.frameAliases["mypage_icon_bundle1.png"] = "mypage_icon_emblempass1.png";
    cfg.hidden.push_back("*_resolution_1024");
    cfg.hidden.push_back("*_resolution_1136");
    // `UiScene` binds `<X>_touch_effect` (0x209baac, false from `touchEnded` 0x1e50454): do NOT hide them;
    // `common3.plist`/`header.plist`; outer dead family load-hidden.
    for (const char* r : {"home_btn_*",  // arena/world/gate/clsm/craft/expedition/beast + the exclamationmark
                          "home_clsm_orb*",
                          "home_arena_orb*",
                          "home_clsm_time_*",
                          "home_menu_arrow_*",
                          "home_world_stamina_half_icon",
                          "home_gate_stamina_half_icon",
                          "home_gate_stamina_half_text1",
                          "home_gate_stamina_half_text2",
                          "home_craft_new_icon",
                          "home_expd_new_badge",
                          "home_gate_offset",
                          "home_explore_offset",
                          "home_equip_grow_offset",
                          "home_emblempass_offset",
                          "home_banner_touch",
                          "home_bg_clip_area",
                          "home_tfa_icon",
                          "home_rotate_area",
                          "home_info_message"})
        cfg.hidden.push_back(r);
    // `menu_area`, `info_bg_offset`, `info_bottom_bg_offset`: named by OTHER scenes only. `layout_home_info_bottom.csv`
    // is loaded by two dungeon-side paths (0x24671d8, 0x23b18e8); `image/ui/home/mypage.plist` too.
    for (const char* r : {"menu_area", "info_bg_offset", "info_bottom_bg_offset"})
        cfg.hidden.push_back(r);
    // `UIFooter::setLayout` 0x2094434 rows start INVISIBLE (ctrs 0x20952bc/0x209552c/0x209579c); `updateBalloon`
    // 0x2097a5c toggles from `EventBadgeInfo::isDisp(<menuName>)`; no badge data = hidden; 0x1df595c, 0x1e4ce2c.
    for (const char* r : {"footer_shop_balloon", "footer_shop_text", "footer_unit_balloon", "footer_unit_text",
                          "footer_gacha_balloon", "footer_gacha_text", "footer_gacha_conductor_moogle",
                          "footer_gacha_conductor_balloon", "footer_gacha_conductor_text"})
        cfg.hidden.push_back(r);
    // `layout_home_unit.csv`'s `*_explore_*` rows are the expedition's marker and hit area; the switch in our state
    // (`P_GS_FEATURE_EXPEDITION` in `player_state/GameSetting.tsv`) is "0", which also hides `home_icon_7` (0x21ef5f4).
    cfg.hidden.push_back("home_unit_explore_*");
    cfg.hidden.push_back("home_unit_resolution_960_explore_*");
    for (const char* r : {"header_stamina_num_now", "header_stamina_num_max", "header_user_name", "header_exp_num",
                          "header_debug_menu_area",  // 0 literals: never built
                          "header_bg", "header_stamina_gauge", "header_exp_gauge", "header_stamina_info",
                          "header_lv_info",        // old generation only
                          "header_stamina_time"})  // ditto, has no _caption/_label
        cfg.hidden.push_back(r);
    // `lv`/`actionPoint`/`gil` come from the PLAYER STATE: `UserTeamInfo::getLv` (+0x24), `getActionPoint` (+0x3c,
    // +0x40), `getGil` (+0x30, 64-bit); `totalDiamond` from `UserDiamondInfo::getTotalDiamond()`.
    const auto& sess = session();
    const auto& ps   = playerState();
    // The player-derived texts come from ONE place (used here and by the live reload below).
    for (const auto& t : headerPlayerTexts())
        cfg.texts[t.first] = t.second;
    const auto nrg    = std::to_string(ps.num("UserTeamInfo", "actionPoint"));
    const auto nrgMax = std::to_string(ps.num("UserTeamInfo", "actionPointMax"));
    const auto gil    = ps.num("UserTeamInfo", "gil");
    // the two gauges' fills. The row box is the track; the sprite is the fill (see `UiScene::barFill`).
    cfg.barFill["header_stamina_bar"] = staminaRate();
    cfg.barFill["header_exp_bar"]     = expRate();
    // ..and the dark trough the fill sits in. The client builds it in code (base + fill, `0x2099104`), so it is not
    // in the layout CSV -- the same `header_gauge_bar_base.png` serves both gauges.
    cfg.barTrack["header_stamina_bar"]    = "header_gauge_bar_base.png";
    cfg.barTrack["header_exp_bar"]        = "header_gauge_bar_base.png";
    cfg.texts["header_player_name_label"] = sess.str("handleName");
    cfg.texts["header_lv_caption"]        = uiText("HEADER_UI_RANK_TITLE");     // RANK
    cfg.texts["header_stamina_caption"]   = uiText("HEADER_UI_STAMINA_TITLE");  // NRG
    // The second line's own captions. The client switches the rank-up one to `HEADER_UI_RANK_MAX` when
    // `GameUtils::getRestUserExp() < 0`, i.e. at maximum rank; without that table we show the normal one.
    cfg.texts["header_stamina_time_caption"] = uiText("HEADER_UI_STAMINA_REST_CAPTION");
    cfg.texts["header_lv_up_rest_caption"]   = uiText("HEADER_UI_RANK_REST_CAPTION");
    // `header_stamina_time_label`: literal "59:59" (0x2f84ecf), replaced per frame from `actionRestTime` (0x209b068);
    // the countdown is the residual.
    cfg.texts["header_stamina_time_label"] = "59:59";
    // `header_lv_up_rest_label` is `changeFormatNumber(GameUtils::getRestUserExp())` -- a number this host has no
    // source for yet, so the row stays hidden rather than showing a fabricated figure or the row-name placeholder.
    cfg.texts["header_lv_up_rest_label"] = "";
    // From live save state (`setMainMenuBackInfoLayout` 0x1e533e4); our stand-in is
    // `party_fixture.txt` via `unit_index.tsv`, and rows we cannot feed are empty (`cfg.texts`), never invented.
    {
        const auto party = resolveParty(5, -1);
        for (std::size_t i = 0; i < 5; ++i)
        {
            const std::string n = std::to_string(i + 1);
            cfg.texts["home_bottom_parts_main_menu_unit_name_label_" + n] =
                (i < party.size()) ? party[i].name : std::string();
            // current HP is SAVE state (`UnitInfoBase::getHp`) this corpus does not hold; the unit
            // artifact gives per-rarity stat TUPLES, not a current value. The gauges still draw in full.
            cfg.texts["home_bottom_parts_main_menu_unit_hp_label_" + n] = "";
            // `setMainMenuBackInfoLayout` adds the readout at GameLayer z=0 and the plate halves at z=1 (0x1e534dc /
            // 0x1e5358c), so the plate covers the names (the dim look); equal z would draw them last, bright on top.
            cfg.zRows["home_bottom_parts_main_menu_unit_name_label_" + n] = -1;
            cfg.zRows["home_bottom_parts_main_menu_unit_hp_label_" + n]   = -1;
        }
        // `VisionCardMst::getName` 0x19ce4f8 -> `MST_VISION_CARD_NAME_<vcId>`, written by `setMainMenuBackInfoLayout`
        // (0x1e535a0-0x1e53604) under the card's gate; empty when no VC resolves.
        cfg.texts["home_bottom_parts_main_menu_ornament_vision_card_name_label"] = homeVc.nameEn;
        cfg.zRows["home_bottom_parts_main_menu_ornament_vision_card_name_label"] = -1;
        // The Arena numerator is real -- `getOrbNumText` 0x21e79c4 streams point + TextManager("HOME_ORB_NUM_SLASH") +
        // max; the other two read mission pools we do not model, captions blank, not invented.
        cfg.texts["home_bottom_parts_main_menu_arena_orb_num_label"] =
            std::to_string(ps.num("UserTeamInfo", "clsmOrbPoint")) + uiText("HOME_ORB_NUM_SLASH") +
            std::to_string(ps.num("UserTeamInfo", "clsmOrbPointMax"));
        for (const char* r :
             {"home_bottom_parts_main_menu_raid_orb_num_label", "home_bottom_parts_main_menu_equip_grow_orb_num_label",
              "home_bottom_parts_main_menu_arena_orb_recover_time_label",
              "home_bottom_parts_main_menu_arena_orb_recover_time_later_label",
              "home_bottom_parts_main_menu_raid_orb_recover_time_label",
              "home_bottom_parts_main_menu_raid_orb_recover_time_later_label",
              "home_bottom_parts_main_menu_equip_grow_orb_recover_time_label",
              "home_bottom_parts_main_menu_equip_grow_orb_recover_time_later_label"})
        {
            cfg.texts[r] = "";
            cfg.zRows[r] = -1;
        }
    }
    // `setOrnamentVisionCard` 0x1e52fc8-0x1e53044 builds the plate as ONE nine-slice 334 px (`0x43a70000`) with caps
    // `Rect(18,0,45,44)` (0x1e52fbc-0x1e53028); the label colour is `Color3B(61,60,60)` (0x1e567ec-0x1e567f8).
    cfg.scale9Rows["home_ornament_vision_card_bgm_bg"]   = "home_musictitlebase_off.png";
    cfg.scale9Insets["home_ornament_vision_card_bgm_bg"] = {18.0f, 0.0f, 45.0f, 44.0f};
    cfg.rowSize["home_ornament_vision_card_bgm_bg"]      = {334.0f, 44.0f};
    // The note button and divider are drawn at the FRAME'S OWN SIZE: `createGameSpriteBySpriteFrameName` (0x1a46104, at
    // 0x1e530d8 / 0x1e53178 -- GameLayer 4 and z 6/7, not a size): note 24x26 in 44x44, divider 4x24 in 18x44.
    cfg.spriteSpecs["home_ornament_vision_card_bgm_change_button"] = {};
    cfg.spriteSpecs["home_ornament_vision_card_bgm_bg_partition"]  = {};
    {
        UiLayoutConfig::LabelSpec bgm;
        bgm.hasColor                                          = true;
        bgm.r                                                 = 61;
        bgm.g                                                 = 60;
        bgm.b                                                 = 60;
        cfg.labelSpecs["home_ornament_vision_card_bgm_label"] = bgm;
    }
    cfg.texts["home_ornament_vision_card_bgm_label"] = uiText("HOME_BGM_TITLE_NONE_ORNAMENT_VISION_CARD");
    // Furniture the readout must stay ABOVE: the backdrop and the bar's own `dot_bg`, on lower GameLayer layers than
    // the bar's 10; `menu_area` and the two info anchors are now load-hidden.
    for (const char* r : {"unit_bg", "home_bottom_parts_dot_bg"})
        cfg.zRows[r] = -2;
    // footer z: `footer_bg_gradation` 0, `footer_bg` 1 (0x2094684 / 0x2094704), `footer_section_line` 0xff, so the fade
    // sits UNDER the plate; our tree is FLAT, so these only order the group.
    cfg.zRows["footer_bg"]           = 1;
    cfg.zRows["footer_section_line"] = 255;
    for (const char* r : {"footer_home", "footer_unit", "footer_item", "footer_shop", "footer_gacha", "footer_friend",
                          "footer_gacha_conductor_moogle", "footer_gacha_conductor_balloon",
                          "footer_gacha_conductor_text", "footer_shop_balloon", "footer_shop_text",
                          "footer_unit_balloon", "footer_unit_text", "footer_gacha_balloon", "footer_gacha_text"})
        cfg.zRows[r] = 2;
    // `setIconAnimation(delay)` per tile (Arena 0.5 / Vortex 0.6 / World 0.7 / Arms 0.8 s); the animation is 0.2 s, not
    // 0.8 (`UiScene.h` `rowPopIn`; the first recovery misread `0x3e4ccccd`), scaling about the centre.
    for (const auto& t : kMainBarTiles)
    {
        cfg.rowPopIn[t.row]   = t.delay;
        cfg.rowPopIn[t.bgRow] = t.delay;
    }
    // The orb and strip fade (`setOrbAnimation` / `setEventIconAnimation`: hide, wait delay + 0.15, FadeIn 0.1), same
    // per-tile delays; World has no orb family, and the strips are called with 0 (`updateEventIcon` 0x21e89f4).
    for (const auto& t : kMainBarTiles)
    {
        if (!t.orbAxis)
            continue;
        for (const char* r : t.orbRows)
            cfg.rowFadeIn[r] = t.delay;
        for (const char* r : t.recoverRows)
            cfg.rowFadeIn[r] = t.delay;
    }
    for (const auto& s : kEventStrips)
        cfg.rowFadeIn[s.row] = 0.0f;
    // `createStringLabelList`; colour from the palette at `0x3a828b0` -> `0x3a828c5` (RANK green, NRG cyan); sizes
    // via `LayoutCache::getFontSize()`, except the two measured captions (ink 40x11/30).
    const int captionSize = std::atoi(envStr("PROBE_HEADER_CAPTION_SIZE", "16").c_str());
    {
        // Green (153,255,153): the rank caption alone.
        UiLayoutConfig::LabelSpec lv;
        lv.hasColor                         = true;
        lv.r                                = 153;
        lv.g                                = 255;
        lv.b                                = 153;
        lv.hasFontSize                      = true;
        lv.pointSize                        = captionSize;
        cfg.labelSpecs["header_lv_caption"] = lv;

        // Cyan (153,255,255): the stamina caption and every row on the header's second line.
        for (const char* r : {"header_stamina_caption", "header_stamina_time_caption", "header_stamina_time_label",
                              "header_lv_up_rest_caption", "header_lv_up_rest_label", "header_player_name_label"})
        {
            UiLayoutConfig::LabelSpec cy;
            cy.hasColor = true;
            cy.r        = 153;
            cy.g        = 255;
            cy.b        = 255;
            if (std::string(r) == "header_stamina_caption")
            {
                cy.hasFontSize = true;
                cy.pointSize   = captionSize;
            }
            cfg.labelSpecs[r] = cy;
        }

        // The four numbers right-align (align 3). Two compute their size: `setStaminaNumLabel` 0x209a3bc -> `min(16, 22
        // - len)`, and `getGilLabelFontSize` 0x209a340: 16, or 15 above 99,999,999 (`movk` #0xe0ff).
        for (const char* r : {"header_lv_num", "header_stamina_num", "header_coin_num", "header_dia_num"})
        {
            UiLayoutConfig::LabelSpec num;
            num.ax            = 1.0f;
            num.ay            = 0.0f;
            num.align         = 3;
            num.hasColor      = true;
            num.r             = 255;
            num.g             = 255;
            num.b             = 255;
            cfg.labelSpecs[r] = num;
        }
        const int nrgDigits                              = (int)(nrg.size() + nrgMax.size());
        cfg.labelSpecs["header_stamina_num"].hasFontSize = true;
        cfg.labelSpecs["header_stamina_num"].pointSize   = nrgDigits > 5 ? 22 - nrgDigits : 16;
        cfg.labelSpecs["header_coin_num"].hasFontSize    = true;
        cfg.labelSpecs["header_coin_num"].pointSize      = gil > 99999999 ? 15 : 16;
    }
    // `header_dia_shrink_label` is the "+" overflow marker, shown only when the total exceeds
    // `UIHeader::MAX_DISP_DIAMOND_NUM` (9,999,999; the clamp at `0x209ac10`). Below it the client hides it.
    if (ps.totalDiamond() > 9999999)
        cfg.texts["header_dia_shrink_label"] = uiText("HEADER_UI_SHRINK");  // the client's own "+"
    else
        cfg.hidden.push_back("header_dia_shrink_label");
    // The header bar draws every line twice (black at (+1,+1) behind the white) unless the language is Chinese;
    // English is not gated.
    cfg.shadowRows = {"header_lv_caption",
                      "header_lv_num",
                      "header_stamina_caption",
                      "header_stamina_num",
                      "header_coin_num",
                      "header_dia_num",
                      "header_dia_shrink_label",
                      "header_player_name_label",
                      "header_stamina_time_caption",
                      "header_stamina_time_label",
                      "header_lv_up_rest_caption",
                      "header_lv_up_rest_label"};
    // The header/footer are rack chrome singletons (slots 104/106), not rows inside the page scene. Probe
    // part/row isolation keeps the legacy single-scene build so its row walk stays intact.
    const bool splitChrome = cfg.onlyCsv.empty() && cfg.onlyRow.empty() && cfg.csvs.size() >= 13;
    UiScene* headerUi      = nullptr;
    UiScene* footerUi      = nullptr;
    if (splitChrome)
    {
        const std::string footerCsv = cfg.csvs[cfg.csvs.size() - 2];
        const std::string headerCsv = cfg.csvs.back();
        UiLayoutConfig headerCfg    = cfg;
        headerCfg.tag               = "PROBE_HOME_HEADER";
        headerCfg.csvs              = {headerCsv};
        headerCfg.sections.clear();
        UiLayoutConfig footerCfg = cfg;
        footerCfg.tag            = "PROBE_HOME_FOOTER";
        footerCfg.csvs           = {footerCsv};
        footerCfg.sections.clear();
        headerUi = UiScene::create(headerCfg);
        footerUi = UiScene::create(footerCfg);
        if (headerUi != nullptr)
            host.chrome().setHeader(headerUi);
        if (footerUi != nullptr)
            host.chrome().setFooter(footerUi);
        cfg.csvs.resize(cfg.csvs.size() - 2);
    }
    buildHomeState(cfg);
    UiScene* ui = UiScene::create(cfg);
    // after the atlases are loaded, not before -- see `resolveBadgePages`.
    resolveBadgePages(ui, cfg.state, cfg.tag.c_str());
    if (splitChrome)
    {
        // Ticker timing is the client's F_DEFINE_MST pair; the messages are the host's authored feed.
        auto defineFloat = [](const char* key, float fallback) {
            const std::string raw = mstDefine(key);
            char* end             = nullptr;
            const float v         = raw.empty() ? 0.0f : std::strtof(raw.c_str(), &end);
            return (!raw.empty() && end != raw.c_str() && v > 0.0f) ? v : fallback;
        };
        auto defineIntForClient = [](const char* key, float fallback) {
            const std::string raw = mstDefine(key);
            char* end             = nullptr;
            const long v          = raw.empty() ? 0 : std::strtol(raw.c_str(), &end, 10);
            return (!raw.empty() && end != raw.c_str() && v > 0) ? static_cast<float>(v) : fallback;
        };
        // The client reads DISP_TIME with DefineMst::getIntValue 0x209bf98 (istream >> int).
        const float disp              = defineIntForClient("TICKER_LOG_DISP_TIME", 2.8f);
        const float coeff             = defineFloat("TICKER_LOG_FLOW_SPEED_COEFFICIENT", 0.01f);
        const std::size_t tickerCount = installHomeTicker(host.chrome(), disp, coeff);
        if (tickerCount > 0)
            printf("TICKER: Home feed installed: %zu message(s), disp=%.2fs, flow=%.2f s/px\n", tickerCount, disp,
                   coeff);
    }

    // The Rookie Guide icon is a stub; for dev it is the manual video trigger. The row's own CSV rect is
    // the hit box, so a real click at the icon and `PROBE_TOUCH` both land on the same walk.
    const auto howTo = ui->resolveRowRect("home_icon_10", {});
    if (howTo.has_value())
    {
        ui->addTouchTarget("home_icon_10", *howTo);
        printf("PROBE_HOME: home_icon_10 (Rookie Guide) -> video trigger (%.0f,%.0f %.0fx%.0f)\n", howTo->x, howTo->y,
               howTo->w, howTo->h);
    }
    else
        printf("PROBE_HOME: home_icon_10 has no rect; video trigger not bound\n");

    // The vortex tile's press feedback and hit box: `HomeMainMenuIcon::setIconTapSprite` 0x21e7360 makes the
    // tap row's `commonR_btnSquare-on.png` an additive nine-slice, hidden until `touchBegan` 0x21e74d0.
    {
        const auto tap = ui->resolveRowRect("home_bottom_parts_main_menu_sp_dungeon_tap_sprite", {});
        if (tap.has_value())
        {
            if (auto* glow =
                    ax::ui::Scale9Sprite::createWithSpriteFrameName("commonR_btnSquare-on.png", ax::Rect(0, 0, 90, 90)))
            {
                glow->setContentSize(ax::Size(tap->w, tap->h));
                // The glow occupies the row box, anchored bottom-left; `placeNode` flips the box's layout
                // bottom-left against `frame` -- the one conversion for this sprite.
                layout::placeNode(glow, ui->frame(), tap->topLeft(), {tap->w, tap->h}, {0.0f, 0.0f});
                glow->setBlendFunc(ax::BlendFunc::ADDITIVE);
                ui->addChild(glow);
                ui->setPressSprite(kHomeVortexTileHit, glow);
                ui->addTouchTarget(kHomeVortexTileHit, *tap);
                printf("PROBE_HOME: vortex tile hit (%.0f,%.0f %.0fx%.0f) + additive press sprite; tag 13\n", tap->x,
                       tap->y, tap->w, tap->h);
            }
            else
                logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                           "PROBE_HOME: 'commonR_btnSquare-on.png' unresolved - no vortex tile press sprite",
                           {{"logical", "commonR_btnSquare-on.png"}, {"kind", "sprite_frame"}});
        }
        else
            printf("PROBE_HOME: vortex tap row has no rect - the tile takes no touch\n");
    }

    // ---- the equipped ornament VC: the either/or page, then the card the equipped branch composes ------
    ui->setControllerPage("ornament_vc_equipped", homeVc.equipped ? "equipped" : "none");
    printf("PROBE_HOME: ornament_vc_equipped -> %s  [%s]\n", homeVc.equipped ? "equipped" : "none", homeVc.why.c_str());
    if (homeVc.equipped)
    {
        const auto obj = ui->resolveRowRect("home_ornament_vision_card_object", {});
        if (obj.has_value())
        {
            // The card's files sit under ONE of four versioned visioncard directories; resolve the hit and
            // report which, the way `resolveBattleBgFile` does -- not every VC ships in the same pack.
            const std::string vcRoot = res::dir("cpk_extract/common_lang/visioncard") + "/";
            // Probe the FAMILY's own file: the illust card is `vc_vignette_icon_s_<fileId>.png`, the anime
            // one `vc_vignette_anime_<vcId>.png` -- and they can live in different packs, so the name matters.
            const std::string vcFile = (homeVc.dispType == 1)
                                           ? "vc_vignette_icon_s_" + std::to_string(homeVc.fileId) + ".png"
                                           : "vc_vignette_anime_" + std::to_string(homeVc.vcId) + ".png";
            std::string vcDir;
            for (const char* d : {"Ver20_visioncard2_common/", "Ver6_visioncard3_common/",
                                  "Ver85_visioncard_sg_common/", "Ver1_visioncard1_common/"})
            {
                if (ax::FileUtils::getInstance()->isFileExist(vcRoot + d + vcFile))
                {
                    vcDir = vcRoot + d;
                    break;
                }
            }
            if (auto* card = VisionCardUI::create(homeVc, *obj, ui->frame(), vcDir))
            {
                ui->addChild(card, 4);  // `initialize`'s z arg (the client's GameLayer z for the card)
                printf("PROBE_HOME: VC card vc=%lld dir=%s object=(%.0f,%.0f %.0fx%.0f) -> %s\n", homeVc.vcId,
                       vcDir.empty() ? "(none)" : vcDir.c_str(), obj->x, obj->y, obj->w, obj->h,
                       card->animeFamily() ? "anime built (EdgeAnime, cgs 0)" : "illust built");
            }
        }
        else
            printf("PROBE_HOME: VC equipped but row 'home_ornament_vision_card_object' has no rect\n");
    }

    // `setBgmNameLabel` 0x1e564b8, `slideIn` 0x1e569f0, `slideOut` 0x1e4e8f0, `changeDisp` 0x1e51d70: label `MoveBy
    // +-310`; `updateEvent` 0x1e4c5fc out after 3.0 s; CLIPPED to its row +5 px (0x1e566e4).
    struct BgmUi
    {
        ax::Node* bg        = nullptr;
        ax::Node* partition = nullptr;
        ax::Node* label     = nullptr;
        bool prefVc         = false;        // `home_scene_play_bgm_type_key` (SaveUtils default 0; 0x1d6d764)
        bool visible        = true;         // the client's `HomeScene+0x760`
        std::function<void()> slideIn;      // the full expand: plate +296, partition fade-in, label +310
        std::function<void()> slideOut;     // the full collapse: plate -296, partition fade-out, label -310
        std::function<void()> labelOut;     // label only: FadeOut + move -310 (the toggle-while-open path)
        std::function<void()> labelBackIn;  // label only: restore opacity + move +310 + re-arm the 3 s out
    };
    auto bgm = std::make_shared<BgmUi>();
    if (homeVc.equipped)
    {
        BgmUi* b      = bgm.get();
        b->bg         = ui->firstNode("home_ornament_vision_card_bgm_bg");
        b->partition  = ui->firstNode("home_ornament_vision_card_bgm_bg_partition");
        b->label      = ui->firstNode("home_ornament_vision_card_bgm_label");
        const auto lr = ui->resolveRowRect("home_ornament_vision_card_bgm_label", {});
        if (b->label && lr.has_value())
        {
            // The clip is the label's own row, extended 5 px DOWN in layout space (y-down: the rect's h grows).
            const layout::LayoutRect clipRect{lr->x, lr->y, lr->w, lr->h + 5.0f};
            const ax::Vec2 clipOrigin = layout::toScenePoint(clipRect.bottomLeft(), ui->frame());
            auto* clip                = ax::ClippingNode::create();
            auto* stencil             = ax::LayerColor::create(ax::Color32(255, 255, 255, 255), clipRect.w, clipRect.h);
            clip->setStencil(stencil);
            clip->setAnchorPoint(ax::Vec2(0, 0));
            clip->setPosition(clipOrigin);
            ui->addChild(clip);
            const ax::Vec2 p = b->label->getPosition();
            b->label->retain();
            b->label->removeFromParent();
            clip->addChild(b->label);
            b->label->release();
            b->label->setPosition(p - clipOrigin);  // scene-space reparent offset: the label's own position
            printf(
                "PROBE_HOME: BGM label clipped to its row +5 (GameLayer::setClip via setBgmNameLabel "
                "0x1e566e4): (%.0f,%.0f %.0fx%.0f)\n",
                clipRect.x, clipRect.y, clipRect.w, clipRect.h);
        }
        b->slideOut = [b]() {
            if (!b->label)
                return;
            for (ax::Node* n : {b->bg, b->partition, b->label})
                if (n)
                    n->stopAllActions();
            b->visible = false;
            if (b->bg)
                b->bg->runAction(ax::EaseOut::create(ax::ResizeBy::create(0.4f, ax::Size(-296.0f, 0.0f)), 3.0f));
            if (b->partition)
                b->partition->runAction(ax::EaseOut::create(ax::FadeOut::create(0.4f), 3.0f));
            b->label->runAction(ax::EaseOut::create(ax::MoveBy::create(0.4f, ax::Vec2(-310.0f, 0.0f)), 3.0f));
        };
        b->slideIn = [b]() {
            if (!b->label)
                return;
            for (ax::Node* n : {b->bg, b->partition, b->label})
                if (n)
                    n->stopAllActions();
            if (b->bg)
                b->bg->runAction(ax::EaseOut::create(ax::ResizeBy::create(0.4f, ax::Size(296.0f, 0.0f)), 3.0f));
            if (b->partition)
                b->partition->runAction(ax::EaseOut::create(ax::FadeIn::create(0.4f), 3.0f));
            b->label->runAction(
                ax::Sequence::create(ax::EaseOut::create(ax::MoveBy::create(0.4f, ax::Vec2(310.0f, 0.0f)), 3.0f),
                                     ax::CallFunc::create([b]() { b->visible = true; }), ax::DelayTime::create(3.0f),
                                     ax::CallFunc::create([b]() { b->slideOut(); }), nullptr));
        };
        // `changeDispBgmNameUI` 0x1e51d70's VISIBLE branch hits the LABEL: `Sequence(FadeOut(0.4),
        // MoveBy(0.4,(-310,0)))` -- the toggle-while-open behaviour; the pair is the 3 s auto-out and re-open.
        b->labelOut = [b]() {
            if (!b->label)
                return;
            b->label->stopAllActions();
            b->label->runAction(ax::Sequence::create(
                ax::EaseOut::create(ax::FadeOut::create(0.4f), 3.0f),
                ax::EaseOut::create(ax::MoveBy::create(0.4f, ax::Vec2(-310.0f, 0.0f)), 3.0f), nullptr));
        };
        b->labelBackIn = [b]() {
            if (!b->label)
                return;
            b->label->stopAllActions();
            b->label->setOpacity(255);  // the out pass faded it; the client recreates the label at this point
            b->label->runAction(
                ax::Sequence::create(ax::EaseOut::create(ax::MoveBy::create(0.4f, ax::Vec2(310.0f, 0.0f)), 3.0f),
                                     ax::CallFunc::create([b]() { b->visible = true; }), ax::DelayTime::create(3.0f),
                                     ax::CallFunc::create([b]() { b->slideOut(); }), nullptr));
        };
        // The client shows the label on arrival (`setBgmNameLabel(true)` + `HomeScene+0x760 = 1`) and lets
        // `updateEvent` slide it out 3 s later -- no slide-in at build, the label is already home.
        if (b->label)
            b->label->runAction(ax::Sequence::create(ax::DelayTime::create(3.0f),
                                                     ax::CallFunc::create([b]() { b->slideOut(); }), nullptr));
    }
    // `setUnitDot` 0x1e54c44 draws the wait anime at the box's bottom-centre; `0x1e554b4` appends `resolution_960_`
    // only at `UserState+0x198 == 4`, so 640x1136 = PLAIN `home_unit_<n>`; rows author `unit_dot.png`.
    std::vector<UnitDisplay*> unitDots;
    {
        const auto party = resolveParty(5, -1);
        int built        = 0;
        for (int i = 0; i < 5; ++i)
        {
            const std::string row = "home_unit_" + std::to_string(i + 1);
            const auto r          = ui->resolveRowRect(row, {});
            if (!r.has_value())
            {
                printf("HOME: unit dot %d: row '%s' NOT in the layout - no dot built\n", i + 1, row.c_str());
                continue;
            }
            if (i >= (int)party.size())
            {
                printf("HOME: unit dot %d: row '%s' at (%.0f,%.0f) but the party fixture has no slot %d\n", i + 1,
                       row.c_str(), r->x, r->y, i + 1);
                continue;
            }
            auto* dot = UnitDisplay::createHomeDot(party[i].id, party[i].dir, *r, ui->frame(), i);
            if (!dot)
            {
                printf("HOME: unit dot %d: no player for id=%d dir=%s\n", i + 1, party[i].id, party[i].dir.c_str());
                continue;
            }
            ui->addChild(dot);
            // The client's touch target is the anime itself (`EdgeAnime::setTouchArea` tag 23 + slot,
            // `HomeScene::setUnitDot` 0x1e54ec8), not a layout row -- so the walk is told about it here.
            ui->addTouchTarget("home_unit_dot_" + std::to_string(i + 1), *r);
            unitDots.push_back(dot);
            ++built;
            printf("HOME: unit dot %d <- %s (id=%d) row=%s rect=(%.0f,%.0f %.0fx%.0f) scale=1.7 z=%d phase=%d\n", i + 1,
                   party[i].name.c_str(), party[i].id, row.c_str(), r->x, r->y, r->w, r->h, dot->getLocalZOrder(),
                   dot->phase());
        }
        printf("HOME: unit dots built %d of 5 (party fixture: %zu slot(s))\n", built, party.size());
    }
    // the client's SS5 backdrop layers (`BattleBgUtil::setBattleBgEffect`, recovered). After the
    // create: the players are children of the `unit_bg` node, so that node must exist and be cropped.
    startBattleBgLayers(ui, bgEffectSpec);
    // `createSectionLine` 0x2096100 (`setLayout` 0x2095a34) then rotated 180 deg (0x2096178 -> 0x43340000), so
    // `header_DecoFrame.png` mirrors at the bottom; the box then moves by its size, over the bar.
    UiScene* footerScene = footerUi != nullptr ? footerUi : ui;
    if (ax::Node* line = footerScene->firstNode("footer_section_line"))
    {
        line->setPositionX(0);
        // The 180 deg rotation translates the box by its own size (design y: -h, which is +h in Axmol y-up).
        line->setPositionY(line->getPositionY() + line->getContentSize().height);
        int flipX = 0, flipY = 0;
        if (auto* lineSprite = dynamic_cast<ax::Sprite*>(line))
        {
            lineSprite->setFlippedX(true);
            lineSprite->setFlippedY(true);
            flipX = lineSprite->isFlippedX() ? 1 : 0;
            flipY = lineSprite->isFlippedY() ? 1 : 0;
        }
        printf(
            "HOME: footer_section_line mirrored at the bottom edge (UIFooter::createSectionLine 0x2096100): "
            "x=%.0f y=%.0f flipX=%d flipY=%d\n",
            line->getPositionX(), line->getPositionY(), flipX, flipY);
    }

    // `UIHeader`'s ctor 0x209854c seeds [0xb8]=1, [0xb9]=0, [0xba]=0; `checkTouchHeader` 0x1e86d60 hit-tests by tag and
    // toggles ONE panel at a time, then `updateBottomDispInfo()` 0x209bb40 renders; the rank-rest value stays hidden.
    struct HeaderLine
    {
        int userName = 1, restStamina = 0, restRank = 0;  // [0xb8] [0xb9] [0xba]
        // Re-read HERE every call: the client re-reads `UserTeamInfo` each time, so capturing it once would go stale
        // the moment anything spends stamina (latent; the home cannot mutate it).
        void apply(UiScene* ui)
        {
            const auto& p      = playerState();
            const bool nrgFull = p.num("UserTeamInfo", "actionPoint") >= p.num("UserTeamInfo", "actionPointMax");
            ui->setRowVisible("header_player_name_label", userName != 0);
            ui->setRowVisible("header_stamina_time_caption", restStamina != 0);
            ui->setRowVisible("header_stamina_time_label", restStamina != 0 && !nrgFull);
            ui->setRowVisible("header_lv_up_rest_caption", restRank != 0);
            ui->setRowVisible("header_lv_up_rest_label", false);  // no rest-exp source yet; see above
        }
    };
    UiScene* headerScene = headerUi != nullptr ? headerUi : ui;
    auto line            = std::make_shared<HeaderLine>();
    line->apply(headerScene);
    auto homeActivate = [ui, headerScene, line, unitDots, bgm, homeVc](const std::string& row) mutable {
        if (row == "home_icon_10")
        {
            playTestVideo(ui);
            return;
        }
        const auto flip = [](int& flag) {
            const int was = flag;
            flag          = was ? 0 : 1;
            return was;
        };
        if (row == "header_touch_rank_area")
        {
            line->userName    = flip(line->restRank);
            line->restStamina = 0;
        }
        else if (row == "header_touch_stamina_area")
        {
            line->userName = flip(line->restStamina);
            line->restRank = 0;
        }
        else if (row == "header_menu_button" || row == "header_touch_menu_area")
        {
            // D1 knock-out: the client's tag -1981 route, now observable. The scene itself is a stand-in
            // until MenuTopScene exists in the host.
            printf("PROBE_HOME: ROUTE -> MenuTopScene (1200) [client tag -1981]\n");
            return;
        }
        else if (row == "header_emblem_icon")
        {
            printf("PROBE_HOME: ROUTE -> PlayerEmblemSelectScene (back id 100) [client tag -1984]\n");
            return;
        }
        else if (row.rfind("home_unit_dot_", 0) == 0)
        {
            // the client's dot toggle (`HomeScene::touchEnded` 0x1e50fc8) -- idle <-> standby. It
            // does NOT open a screen (the nearby `changeSceneWithSceneID` calls are the world/land gates).
            const int idx = std::atoi(row.c_str() + 14) - 1;
            if (idx >= 0 && idx < (int)unitDots.size() && unitDots[idx])
            {
                unitDots[idx]->toggleStandby();
                printf("PROBE_HOME: unit dot %d -> %s (%s)\n", idx + 1, unitDots[idx]->armed() ? "standby" : "idle",
                       row.c_str());
                fflush(stdout);  // the live click's only visible ack; a killed process would otherwise eat it
            }
            return;
        }
        else if (row == "home_ornament_vision_card_bgm_change_button" ||
                 row == "home_ornament_vision_card_bgm_change_button_touch_area")
        {
            // The client's tag-15 branch (`HomeScene::touchEnded` 0x1e507c0): playOkSe(1) -> flip
            // `home_scene_play_bgm_type_key` -> `HomeUtil::playHomeBgm` -> `changeDispBgmNameUI`.
            bgm->prefVc = !bgm->prefVc;
            printf(
                "PROBE_HOME: BGM toggle -> %s (home_scene_play_bgm_type_key=%d; client: playOkSe(1) + "
                "playHomeBgm + changeDispBgmNameUI)\n",
                bgm->prefVc ? "VC BGM" : "normal home BGM", bgm->prefVc ? 1 : 0);
            const std::string text = bgm->prefVc ? homeVc.bgmName : uiText("HOME_BGM_TITLE_NONE_ORNAMENT_VISION_CARD");
            if (bgm->visible && bgm->label)
            {
                // visible branch: the LABEL alone slides out, text swaps, it returns -- plate and partition untouched
                // (the pill stays open); 0.8 s = out fade 0.4 + out move 0.4, so the swap is behind the clip.
                bgm->labelOut();
                bgm->label->runAction(ax::Sequence::create(ax::DelayTime::create(0.8f),
                                                           ax::CallFunc::create([ui, bgm, text]() {
                    ui->setRowText("home_ornament_vision_card_bgm_label", text);
                    bgm->labelBackIn();
                }),
                                                           nullptr));
            }
            else if (bgm->label)
            {
                // From the collapsed state the client takes the ELSE branch: `setBgmNameLabel(false)` +
                // `slideInBgmNameUI` -- the full expand (plate +296, partition fade-in, label +310).
                ui->setRowText("home_ornament_vision_card_bgm_label", text);
                bgm->slideIn();
            }
            fflush(stdout);
            return;
        }
        else
            return;
        printf("PROBE_HOME: header second line -> '%s' ([0xb8]=%d [0xb9]=%d [0xba]=%d)\n", row.c_str(), line->userName,
               line->restStamina, line->restRank);
        line->apply(headerScene);
    };
    ui->setOnActivate(homeActivate);
    if (headerUi != nullptr && headerUi != ui)
        headerUi->setOnActivate(homeActivate);
    // LATENT: `setRowFrame` hid a row on an empty frame, unreachable in a normal run -- the check drives every page
    // and asserts A -> every other page -> A leaves every gear row as it was; opt-in `PROBE_MANIFEST_ROUNDTRIP=1`.
    if (getenv("PROBE_MANIFEST_ROUNDTRIP"))
    {
        struct Snap
        {
            std::string row;
            bool vis = false, touch = false;
        };
        std::vector<Snap> before;
        for (const auto& g : cfg.state.gears)
            before.push_back(Snap{g.row, ui->rowVisible(g.row), ui->rowTakesTouch(g.row)});
        size_t visited = 0;
        for (const auto& axis : cfg.state.controllers)
        {
            const std::string home = ui->controllerPage(axis.name);
            for (const auto& page : axis.pages)
            {
                if (page == home)
                    continue;
                ui->setControllerPage(axis.name, page);
                ++visited;
            }
            ui->setControllerPage(axis.name, home);  // A -> ... -> A
        }
        int bad = 0;
        for (const auto& s : before)
        {
            const bool vis = ui->rowVisible(s.row), touch = ui->rowTakesTouch(s.row);
            // D5 is the second half: a row restored to visible must also be back in the touch walk, which is
            // what going through `setRowVisible` buys and what calling `setVisible` on the nodes never did.
            if (vis != s.vis || touch != s.touch)
            {
                printf("PROBE_HOME: ROUNDTRIP FAIL %-46s vis %d->%d touch %d->%d\n", s.row.c_str(), s.vis, vis, s.touch,
                       touch);
                ++bad;
            }
        }
        printf(
            "PROBE_HOME: round-trip: %zu controller(s), %zu non-home page(s) visited, %zu gear row(s), "
            "%d mismatch(es) -> %s\n",
            cfg.state.controllers.size(), visited, before.size(), bad, bad ? "FAIL" : "PASS");
    }
    // Every hub button presses: `GameScene::playOkSe` 0x1e7c5c8 -> System cue 0. The vortex tile is the one row
    // that already plays its OWN cue (tag 13 -> `playOkSe(1)`), so it is muted here rather than doubled.
    ui->setButtonSe("se_system_common_ok_1");
    ui->setRowSe(kHomeVortexTileHit, "");
    return ui;
}
