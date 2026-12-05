// BattleAbilityMenu - the battle's ability (magic) menu, mirroring the client's BattleAbilityMenuScene.
// Its own module because the two battle menus stay comparable: same UiScene config shape, per-entry build
// loop, empty-state treatment and return-button/return-drag pair, so a fix to one is visible in the other.
// Read/deferred detail and the rows' state: BattleAbilityMenu.h; the cell's data: ability_data.md §5 and
// §5.1/§5.4; frames and bounded negatives: battle_ui.md.
// NOT modelled / OURS: no scrolling past the six authored slots (the surplus is reported), the target step
// is staged out (S-6), the LB row's empty MP cell is a HOST CHOICE, and the empty-state draw numbers are
// borrowed from the item menu (this menu's own call is unread).

#include "BattleAbilityMenu.h"
#include "core/Log.h"
#include "res/ResourceProvider.h"  // `res::path`: a logical path resolved through the packs

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "BitmapNumber.h"  // the client's BitmapLabelEx: these cells' numbers are BITMAP fonts (S-7)
#include "ClientText.h"
#include "HostData.h"
#include "MainScene.h"  // playRecoveredSe (the menu's own slide cue)
#include "UiScene.h"
#include "UnitAbilities.h"
#include "UnitView.h"

namespace
{
// The client's own layout: the apk overlay copy, whose row names are the RUNTIME keys (`magic_menu_panel1`);
// the Ver273 common copy uses unprefixed names, and choosing it loses every row (ability_data.md §5).
constexpr const char* kAbilityMenuCsv = "cpk_extract/apk/layout/layout/battle/layout_battle_magic_menu.csv";
// FACE: the platform sans, not the bundled serif (`Roboto-Regular.ttf` mapping vs the serif's ZIP entry): sizes read as
// metrics bugs; `ClientText::defaultFontPath()` = `UIHeader::LABEL_FONT_NAME`'s getter, `PROBE_FONT` overrides it.
static const std::string& fontPath()
{
    return ClientText::defaultFontPath();
}
constexpr const char* kTextNdjson = "text_decoded/UNKNOWN_0ThfQQWd.ndjson";  // logical: `res::path` at the open
constexpr int kSlideMs            = 100;
// The slide cue, the SAME one the item menu plays: `BattleUtils::slideInAbilityMenuLayer` (0x1b42ec0) ends in
// `LapisSoundPlayer::playSystemSe(3)` in BOTH directions, as `slideInItemMenuLayer` (0x1b43948) does.
constexpr const char* kCue  = "se_menu_reel_slide_1";
constexpr float kReturnDrag = 80.0f;  // this host's flick threshold, as in the item menu
// Two clocks: `playPanelAnime` (0x1b400d8) = DelayTime(0.1)+FadeOut(0.1) (the tile flash's timeline) and
// `pushScene` (0x1e7b314) delaying by +0x458 (0.1 s when zero) - the flash hold IS the slide-back wait.
constexpr float kPanelAnimeHold = 0.1f;
constexpr float kPanelAnimeFade = 0.1f;
constexpr float kPickSlideDelay = 0.1f;
constexpr int kNameSize         = 18;  // borrowed from the item menu's recovered label call (0x12)
constexpr int kMpSize           = 18;  // ditto -- the ability menu's own label sizes are not read yet

std::string textLookup(const char* key)
{
    const std::string path = res::path(kTextNdjson);
    std::ifstream f(path);
    if (!f)
    {
        if (logx::once(path))
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("ABILITYMENU: text table %s is unreadable -- the label shows the key", path.c_str()),
                       {{"logical", path}, {"kind", "file"}});
        return key;
    }
    std::string line;
    while (std::getline(f, line))
    {
        const std::string needle = std::string("\"") + key + "\"";
        const auto k             = line.find(needle);
        if (k == std::string::npos)
            continue;
        const auto colon = line.find(':', k);
        const auto open  = line.find('[', colon);
        const auto q     = line.find('"', open);
        std::string out;
        for (std::size_t i = q + 1; i < line.size(); ++i)
        {
            if (line[i] == '\\')
            {
                out.push_back(line[i + 1]);
                ++i;
                continue;
            }
            if (line[i] == '"')
                break;
            out.push_back(line[i]);
        }
        return out;
    }
    if (logx::once(key))
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("ABILITYMENU: text key '%s' not in %s -- the label shows the key", key, path.c_str()),
                   {{"logical", path}, {"kind", "text_key"}, {"key", key}});
    return key;
}

// One row's rect from the menu's CSV: `x,y,w,h,flags,name,frame,` (the same schema the item menu reads).
bool csvRowRect(const char* rowName, ax::Rect& out)
{
    // `res::path`, NOT the bare literal: a CWD-relative open resolves only when the process happens to start in the
    // repo root, so every packaged run lost all six entry templates and the menu rendered its empty state alone.
    std::ifstream f(res::path(kAbilityMenuCsv));
    if (!f)
        return false;
    std::string line;
    while (std::getline(f, line))
    {
        std::size_t p = 0;
        std::vector<std::string> field;
        for (int i = 0; i < 8; ++i)
        {
            const auto c = line.find(',', p);
            field.push_back(line.substr(p, c == std::string::npos ? std::string::npos : c - p));
            if (c == std::string::npos)
                break;
            p = c + 1;
        }
        if (field.size() < 6 || field[5] != rowName)
            continue;
        out = ax::Rect(std::atof(field[0].c_str()), std::atof(field[1].c_str()), std::atof(field[2].c_str()),
                       std::atof(field[3].c_str()));
        return true;
    }
    return false;
}

// One menu entry; `lb` = the limit burst row, whose MP cell is empty by HOST CHOICE, not a read: the client gates on
// `isEnableMpUse` (type 2, burst rows' `KosY4a18` also 2; the hide unsettled - `ability_data.md` §5.1/§5.4).
struct Entry
{
    int id = 0;  // the row's own id: magic id for a magic row, ability id for a special; 0 for the LB
    std::string name;
    int mp     = 0;
    bool lb    = false;
    bool magic = false;  // the row came from the learned MAGIC vector (the client's reserve slot 2; else 3)
    std::string iconFile;
    int rank = 0;
    int type = 0;
    std::string description;
};

}  // namespace

BattleAbilityMenu::~BattleAbilityMenu()
{
    // The pressed-row overlay is retained by us because it lives detached (or on a dying row) -- release our
    // reference so it dies with the menu rather than leaking a retained sprite.
    if (_flash != nullptr)
    {
        _flash->release();
        _flash = nullptr;
    }
}

BattleAbilityMenu* BattleAbilityMenu::create(float designW)
{
    auto* p = new (std::nothrow) BattleAbilityMenu();
    if (p && p->build(designW))
    {
        p->autorelease();
        return p;
    }
    delete p;
    return nullptr;
}

bool BattleAbilityMenu::build(float designW)
{
    if (!Node::init())
        return false;
    _w = designW;

    UiLayoutConfig cfg;
    cfg.tag       = "ABILITYMENU";
    cfg.csvs      = {res::path(kAbilityMenuCsv)};
    cfg.fontPath  = fontPath();
    cfg.designH   = 960.0f;  // the 640x960 family this layout is authored in
    cfg.assetDirs = {
        res::dir("cpk_extract/en/resources/Ver162_resources_tutorial/image/battle") + "/",
        res::dir("cpk_extract/common_lang/resources/Ver273_resources_common/image/battle") + "/",
        res::dir("cpk_extract/en/resources/Ver202_resources/image/battle") + "/",
        // The panels' frame (`button_item1.png`) and the return button live in the UI-common atlas, the same
        // family the item menu resolves them from.
        res::dir("cpk_extract/apk/common/image/ui/common") + "/",
    };
    cfg.atlases = {{"battle.plist", "battle.png"},           {"battle_ext2.plist", "battle_ext2.png"},
                   {"battle_buff.plist", "battle_buff.png"}, {"common.plist", "common.png"},
                   {"common2.plist", "common2.png"},         {"common3.plist", "common3.png"}};

    // Hidden: the per-entry TEMPLATES and every row whose state we do not model, each entry carrying its reason.
    // BOUNDED NEGATIVE (`battle_ui.md`): `battle_bg_list.png`/`magic_menu_scrlbar.png` are in none of the 446 packs.
    cfg.hidden = {
        // position + part templates, cloned per entry below
        "magic_menu_panel1",
        "magic_menu_panel2",
        "magic_menu_panel3",
        "magic_menu_panel4",
        "magic_menu_panel5",
        "magic_menu_panel6",
        "magic_icon",  // no per-skill icon id mapped yet (header)
        "magic_name",
        "magic_mp",
        "magic_use_mp",
        "magic_text",
        // the unit-status strip: HP/MP readouts for the menu's own header -- not built yet
        "magic_unit_thum",
        "magic_unit_mp_num",
        "magic_unit_mp_base",
        "magic_unit_mp_gage",
        "mp_rect",
        // NV/brave-shift and targeting: our units are non-NV and targeting is a separate system
        "magic_menu_shift_btn",
        "brave_shift_counter_now_text",
        "brave_shift_counter_now_text_num",
        "brave_shift_counter_ct_text",
        "brave_shift_counter_ct_text_num",
        "morale_related_ability_frame",
        "magic_menu_target_change",
    };

    // Empty state at the scroll area's rect, text key `ABILITY_NOTHING` (next to `ITEM_NOTHING` in the decoded table).
    // The draw numbers (size 28, white, align 5, -14 px) are BORROWED from the item menu - this call is unread.
    cfg.forceLabel.push_back("magic_menu_scrl_area");
    cfg.texts["magic_menu_scrl_area"] = textLookup("ABILITY_NOTHING");
    ax::Rect area;
    if (csvRowRect("magic_menu_scrl_area", area) && area.size.height > 0.0f)
    {
        // The same fields `BattleItemMenu` fills for its empty state, with the same numbers (borrowed --
        // see the header): ax/ay are the reference point in layout fractions, white, explicit size, align 5.
        UiLayoutConfig::LabelSpec spec;
        spec.ax          = 0.5f;
        spec.ay          = 0.5f + (-14.0f) / area.size.height;
        spec.align       = 5;  // both centres (UiScene.h's 3x3 enum)
        spec.hasFontSize = true;
        spec.pointSize   = 28;
        spec.hasColor    = true;
        spec.r = spec.g = spec.b               = 255;
        cfg.labelSpecs["magic_menu_scrl_area"] = spec;
        printf(
            "ABILITYMENU: empty state '%s' in the scroll area (%.0fx%.0f) -- draw numbers borrowed from the "
            "item menu until this menu's own call is read\n",
            cfg.texts["magic_menu_scrl_area"].c_str(), area.size.width, area.size.height);
    }
    else
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("ABILITYMENU: 'magic_menu_scrl_area' is not in %s -- the empty state has no home",
                             kAbilityMenuCsv),
                   {{"logical", "magic_menu_scrl_area"}, {"kind", "row"}, {"layout", kAbilityMenuCsv}});

    // The return button (the same atlas pair the item menu uses; the CSV names its frame identically).
    cfg.buttons    = {{returnRow(), "battle_list_return_btn1.png", "battle_list_return_btn2.png"}};
    cfg.onActivate = [this](const std::string& row) {
        printf("ABILITYMENU: %s activated\n", row.c_str());
        fflush(stdout);
        if (row == returnRow())
        {
            _pickPending = false;  // a CANCEL: `backScene` restores instead of reserving (BT-037)
            close(nullptr);
            return;
        }
        // The pick: `magic_entry_<slot>`, whose kind carries the reserved command; `changeReadyAnime` (0x1bba56c) turns
        // it into the charging pose (`MainScene` hands it to `BattleActors`). An empty slot no-ops.
        if (row.rfind("magic_entry_", 0) == 0)
        {
            const int slot = std::atoi(row.c_str() + 12) - 1;  // "magic_entry_" is 12 characters
            if (slot >= 0 && (std::size_t)slot < _pickRows.size())
            {
                // A DISABLED row is not pickable (`touchEnded` 0x20131f4 calls `isUseEnable` and refuses). Refusing
                // HERE is the fix: the old refuse was in the caller, past the arming, so the commit still fired.
                if ((std::size_t)slot < _rowCode.size() && _rowCode[(std::size_t)slot] != 0)
                {
                    printf("ABILITYMENU: '%s' is DISABLED (reason %d) -- the tap is refused (touchEnded 0x20131f4)\n",
                           _pickRows[(std::size_t)slot].name.c_str(), _rowCode[(std::size_t)slot]);
                    fflush(stdout);  // the client's refusal SE at 0x20131f4 is not read yet, so none is played
                    return;
                }
                const PickRow& r = _pickRows[(std::size_t)slot];
                printf(
                    "ABILITYMENU: '%s' (id %d) picked -> reserve command %d (changeReadyAnime 0x1bba56c gives "
                    "the unit's pose)\n",
                    r.name.c_str(), r.id, r.reserveCmd);
                fflush(stdout);
                if (_onPick)
                    _onPick(_slot, r.reserveCmd, r.id, r.name);
                // Press sound, pre-flash: `touchEnded` 0x2013688 -> `playOk(true)` = `playSystemSe(0)` 0x1f1ab68,
                // cue 0 = `se_system_common_ok_1`; the CHANGE's cue 86 is the reserve's (`setOnCommit`).
                playRecoveredSe("ability menu press", "se_system_common_ok_1",
                                "LapisSoundPlayer::playOk(true) 0x1f1ab68 -> playSystemSe(0) = System cue 0");
                // The commit record: the slide-out commits this pick unless cancelled. The UNIT slot is the caller's
                // (`setOnCommit` carries only command/id); `slot` is the menu's entry index, which the flash needs.
                _pickPending = true;
                _pendingCmd  = r.reserveCmd;
                _pendingId   = r.id;
                // BT-036/BT-037: the pressed frame flashes through the shared overlay; the slide-back starts at the
                // client's beat, and the target step is staged out (S-6), so the close IS that slide-back.
                playPickFlash(slot, r.reserveCmd);
                closeAfterPick();
            }
            else
                printf("ABILITYMENU: %s is an empty slot -- nothing to pick\n", row.c_str());
            fflush(stdout);
        }
    };

    // Return by drag: the triple's rest is -W, so LEFTWARD reverses it (geometry, not preference); rightward is
    // refused. The cells ride UiScene's walk; the drag only: Down records x, Move past the threshold fires, Up RESETS.
    cfg.onPointer = [this](PointerPhase phase, float x, float) -> bool {
        if (phase == PointerPhase::Down)
        {
            _dragTracking = true;
            _dragFromX    = x;
            return false;
        }
        if (phase == PointerPhase::Up)
        {
            _dragTracking = false;
            return false;
        }
        if (!_dragTracking)
            return false;
        const float dx = x - _dragFromX;
        if (std::fabs(dx) < kReturnDrag)
            return false;
        _dragTracking = false;
        if (!_open)
            return false;
        if (dx > 0.0f)
        {
            printf(
                "ABILITYMENU: rightward drag (%.0f px) refused -- the ability triple's rest is to the LEFT "
                "(use the return button, or drag left)\n",
                dx);
            fflush(stdout);
            return true;
        }
        printf("ABILITYMENU: return drag LEFT (%.0f px) -> back to the party panel\n", dx);
        fflush(stdout);
        _pickPending = false;  // a CANCEL: `backScene` restores instead of reserving (BT-037)
        close(nullptr);
        return true;
    };

    _menu = UiScene::create(cfg);
    if (_menu == nullptr)
    {
        printf("ABILITYMENU: UiScene::create failed for %s -- no ability menu\n", kAbilityMenuCsv);
        return false;
    }
    addChild(_menu, 0);

    // Entry-cell touch targets, registered ONCE on the six AUTHORED panel rows (cells are built at run time, no row
    // names them) with the walk's tap/slide-off rules; `PROBE_UI_ACT=30:magic_entry_2` fires one headlessly.
    {
        constexpr float kPanelH = 960.0f;  // the menu's own design height (the space the CSV is authored in)
        for (int i = 1; i <= 6; ++i)
        {
            ax::Rect r;
            const std::string row = "magic_menu_panel" + std::to_string(i);
            if (!csvRowRect(row.c_str(), r))
            {
                logx::emit(
                    logx::Cat::Content, logx::Level::Error, "content.missing",
                    logx::fmt("ABILITYMENU: %s is not in the layout -- slot %d is not clickable", row.c_str(), i),
                    {{"logical", row}, {"kind", "row"}, {"slot", std::to_string(i)}});
                continue;
            }
            _menu->addTouchTarget(
                "magic_entry_" + std::to_string(i),
                ax::Rect(r.origin.x, kPanelH - r.origin.y - r.size.height, r.size.width, r.size.height));
        }
        printf("ABILITYMENU: 6 entry-cell touch targets (magic_entry_1..6) on the authored panel rows\n");
    }
    // The return button, captured for its own slide (it travels independently of the panel -- see
    // `slideReturnButton`). `firstNode` is the UiScene's own accessor for a layout row's first node.
    _returnNode = _menu->firstNode(returnRow());
    if (_returnNode != nullptr)
        _returnHomeX = _returnNode->getPositionX();  // the authored local x, the anchor for both halves
    if (_returnNode == nullptr)
        printf("ABILITYMENU: return row '%s' has no node -- the button will slide with the panel\n", returnRow());

    _rows = ax::Node::create();
    if (_rows == nullptr)
        return false;
    addChild(_rows, 1);

    // Pressed-row overlay per `initialize` (0x200cbd0): `button_item1.png`, hidden, RETAINED (`Ref::retain` 0x200cc10)
    // - a CHILD of the pressed panel (a sibling would hide icon/name/numbers), drawn under its members.
    if (auto* flash = ax::Sprite::createWithSpriteFrameName("button_item1.png"))
    {
        flash->setAnchorPoint(ax::Vec2(0.0f, 0.0f));  // the row panels' own anchor (same helper family)
        flash->setVisible(false);
        flash->retain();  // parentless until a pick; the row attachment is only a draw-order decision
        _flash = flash;
        printf("ABILITYMENU: pressed-row overlay ready (button_item1.png, hidden -- client scene+0x6d8)\n");
    }
    else
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   "ABILITYMENU: button_item1.png did not resolve -- no pressed-row flash",
                   {{"logical", "button_item1.png"}, {"kind", "sprite_frame"}});

    // The client's CLOSED state, as the item menu's build ends: one screen width to the LEFT (the triple's rest,
    // `resetMenuLayerPosition` 0x1b42ce0) and INVISIBLE - without both it sits at x=0 and claims every pointer event.
    setPositionX(-_w);
    setVisible(false);
    printf("ABILITYMENU: built from %s -- closed at x=%.0f, hidden=%d\n", kAbilityMenuCsv, -_w, isVisible() ? 0 : 1);
    return true;
}

void BattleAbilityMenu::setUnit(int slot, int unitId, int mp, int lbp, int lbpMax)
{
    _slot   = slot;
    _unitId = unitId;
    _mp     = mp;
    _lbp    = lbp;
    _lbpMax = lbpMax;
    rebuildRows();
}

// The enable pass: code 2 `lack_mp.png` (`isUseMagic` 0x1b3d300, MP < getMpUse) and code 3 `lack_limit.png`
// (`isUseLimitBurst`, !isFullLbp). Grey = `setMask` 0x2035c00's Color3B(100,100,100); icon at the ICON's position.
void BattleAbilityMenu::applyRowEnable(std::size_t slot, int code)
{
    if (slot >= _rowPanels.size())
        return;
    ax::Sprite* panel      = _rowPanels[slot];
    ax::Sprite* icon       = slot < _rowIcons.size() ? _rowIcons[slot] : nullptr;
    const bool on          = code > 0;
    const ax::Color32 tint = on ? ax::Color32(100, 100, 100, 255) : ax::Color32(255, 255, 255, 255);
    if (panel != nullptr)
        panel->setColor(tint);
    if (icon != nullptr)
        icon->setColor(tint);
    // The overlay: only codes with art draw (2, 3 here). 6 and the 13-16/18-50/54-60 range are the client's
    // hide-everything block 0x2035534.
    if (slot < _rowReasons.size() && _rowReasons[slot] != nullptr)
        _rowReasons[slot]->setVisible(false);
    if (!on || icon == nullptr)
        return;
    const char* frame = code == 2 ? "lack_mp.png" : (code == 3 ? "lack_limit.png" : nullptr);
    if (frame == nullptr)
        return;
    if (slot < _rowReasons.size() && _rowReasons[slot] == nullptr)
    {
        if (auto* r = ax::Sprite::createWithSpriteFrameName(frame))
        {
            r->setAnchorPoint(ax::Vec2(0.5f, 0.5f));
            r->setPosition(icon->getPosition());
            _rows->addChild(r, 3);
            _rowReasons[slot] = r;
        }
    }
    if (_rowReasons[slot] != nullptr)
        _rowReasons[slot]->setVisible(true);
}

// ---- the ability cell's inner geometry, every number DERIVED (never eyeballed) ----
// `updatePosition` 0x2213f44 deltas on `setSkillInfoLayout` 0x2213870 boxes, Vec2 0x39737e8 = (0.0,0.0), y-DOWN.
constexpr float kOrbX = 239.0f, kOrbY = 85.0f;      // 0x436f0000 / 0x42aa0000 -> unit_magic_icon_<t>.png 16x16
constexpr float kLvX = 251.0f, kLvY = 83.0f;        // 0x437b0000 / 0x42a60000 -> unit_magic_lv.png 28x20
constexpr float kLvNumX = 277.0f, kLvNumY = 86.0f;  // 0x438a8000 / 0x42ac0000 -> the level NUMBER (font 0)
constexpr float kMpCapX = 17.0f, kMpCapY = 82.0f;   // 17.0       / 0x42a40000 -> text_mp.png
constexpr float kMpNumX = 46.0f, kMpNumY = 96.0f;   // 0x42380000 / 0x42c00000 -> the MP NUMBER (font 9)
// The client hangs glyphs BELOW the anchor, we draw ABOVE: its label is sized by `getLabelSize()` (0x1f248b0), glyphs
// laid out from it (`updateStatus` 0x1f248b8-0x1f24930): +14 px level (12x14 cell, DERIVED), +3 px MP (MEASURED).
constexpr float kMpNumDrop = 3.0f;   // MEASURED against the live client (`~/Pictures/Screenshots/lassemu.png`)
constexpr float kLvNumDrop = 14.0f;  // DERIVED: `unit_num12`'s cell height; agrees with the same crop

// Bitmap fonts, not TTF: `FONT_RESOURCE_PATH` 0x365d9c0 (16 faces, 0-15); level = font 0 (0x2213a14), MP = font 9
// (0x2213b74), 0.8/0.65 (0x3f4ccccd/0x3f266666, 0x2213b50), 0x397f170 -> 0x3efd258, in `updatePosition` 0x2213870.
constexpr const char* kFontLevelNum12 = "cpk_extract/apk/common/font/unit_num12.fnt";
constexpr const char* kFontMpNum18Out = "cpk_extract/apk/common/font/unit_num18_outline.fnt";
// NAME box = the cell's row (`magic_name` 184x22, `magic_text` 184x54, `layout_battle_magic_menu.csv`), not the item
// frame 0x22114d4; 18 -> 13 via `adjustFontSize` 0x1a32968 (`drawCustomString` 0x1a48680), `fitFontSize` 0x19d2dbc.
constexpr int kNameFontSizeRequested = 18;  // ITEM_NAME_FONT_SIZE @0x2f9cca8 -- the REQUEST, not the result
constexpr int adjustedFontSize(int requested)
{
    return (requested > 6 ? requested : 6) - 5;
}
constexpr int kNameFontSize = adjustedFontSize(kNameFontSizeRequested);  // = 13

// Magic badge art is in the UNIT atlas, not the battle/common ones: `.../Ver162_resources_tutorial/image/ui/unit/`
// `unit_ext3.{plist,png}`: `unit_magic_icon_*.png` 16x16, `unit_magic_lv.png` 28x20; loaded by absolute path.
void loadMagicBadgeAtlas()
{
    static bool loaded = false;
    if (loaded)
        return;
    loaded                  = true;
    const std::string dir   = res::dir("cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/unit") + "/";
    const std::string plist = res::file(dir, "unit_ext3.plist");
    const std::string png   = res::file(dir, "unit_ext3.png");
    if (!plist.empty() && !png.empty())
        ax::SpriteFrameCache::getInstance()->addSpriteFramesWithFile(plist, png);
}

void BattleAbilityMenu::rebuildRows()
{
    if (_rows == nullptr)
        return;
    // The flash may be attached to a row that is about to be destroyed. It is retained, so detach it first --
    // the rows' removal would otherwise drop the parent reference it no longer needs.
    if (_flash != nullptr && _flash->getParent() != nullptr)
        _flash->removeFromParent();
    _rows->removeAllChildren();
    _built = 0;
    _pickRows.clear();
    _rowPanels.clear();
    _rowIcons.clear();
    _rowReasons.clear();
    _rowCode.clear();
    if (_unitId == 0)
        return;
    loadMagicBadgeAtlas();

    // The entries in the client's array order: limit burst first, then the learned skills, MAGIC before special.
    // Past six the client scrolls; here the surplus is reported, since silent truncation would read as `only six`.
    const UnitView v = unitView(_unitId);
    std::vector<Entry> entries;
    if (!v.master.limitBurstName.empty())
    {
        // LB row: `getLimitBurstString` 0x19ecc68 -> `MST_LIMITBURST_NAME_<id>` / `.._DESCRIPTION_<id>` (`getMstText`;
        // missing row -> `NOTHING`); `setLimitBurstList` 0x2010674; explain by `getItemExplain` 0x2035df8.
        Entry lb;
        lb.name        = v.master.limitBurstName;
        lb.description = v.master.limitBurstDesc;
        lb.lb          = true;
        lb.iconFile    = v.master.limitBurstIcon;  // the burst's OWN art (`limit_00000.png`), joined in the artifact
        if (lb.iconFile.empty() && logx::once("lb_icon:" + std::to_string(_unitId)))
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("ABILITYMENU: unit %d's limit burst ('%s') has no icon in the unit artifact", _unitId,
                                 lb.name.c_str()),
                       {{"logical", std::to_string(_unitId)}, {"kind", "unit_icon"}, {"name", lb.name}});
        if (lb.description.empty() && logx::once("lb_desc:" + std::to_string(v.master.limitBurstId)))
            logx::emit(
                logx::Cat::Content, logx::Level::Error, "content.missing",
                logx::fmt(
                    "ABILITYMENU: unit %d's limit burst ('%s') has no `MST_LIMITBURST_DESCRIPTION_%d` row -- the "
                    "description box stays empty (the client would print TextManager::getText(\"NOTHING\") only when "
                    "the BURST MST row itself is missing)",
                    _unitId, lb.name.c_str(), v.master.limitBurstId),
                {{"logical", std::to_string(_unitId)},
                 {"kind", "mst_row"},
                 {"key", "MST_LIMITBURST_DESCRIPTION_" + std::to_string(v.master.limitBurstId)}});
        entries.push_back(lb);
    }
    const auto learned = unitLearnedAbilities(v);
    for (int pass = 0; pass < 2; ++pass)
        for (const auto& a : learned)
            if ((pass == 0) == a.magic)
            {
                // The row's own id, which the invocation needs (the magic id in `F_MAGIC_MST`,
                // the ability id in `F_ABILITY_MST`); until now only the display name survived the pick.
                Entry e;
                e.id          = a.id;
                e.name        = a.name;
                e.mp          = a.mpCost;
                e.magic       = a.magic;
                e.iconFile    = a.iconFile;
                e.rank        = a.rank;
                e.type        = a.magicType;
                e.description = a.description;
                entries.push_back(std::move(e));
            }

    const bool hasRows = !entries.empty();
    if (_menu)
        _menu->setRowVisible("magic_menu_scrl_area", !hasRows);  // the empty state is for zero entries only
    if (hasRows)
        // The count is the instrument: without it a menu that silently built nothing reads the same in the log as
        // one that built every row, and only a screenshot could tell them apart.
        printf("ABILITYMENU: %zu entr%s for unit %d (slot %d)\n", entries.size(), entries.size() == 1 ? "y" : "ies",
               _unitId, _slot);
    if (!hasRows)
    {
        printf("ABILITYMENU: unit %d has no entries -- the empty state stands (%s)\n", _unitId,
               textLookup("ABILITY_NOTHING").c_str());
        return;
    }

    ax::Rect panel1, iconRow, nameRow, mpRow, textRow;
    if (!csvRowRect("magic_menu_panel1", panel1) || !csvRowRect("magic_name", nameRow) ||
        !csvRowRect("magic_mp", mpRow) || !csvRowRect("magic_text", textRow) || !csvRowRect("magic_icon", iconRow))
    {
        if (logx::once(kAbilityMenuCsv))
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       "ABILITYMENU: the layout is missing a template row -- no entries",
                       {{"logical", kAbilityMenuCsv}, {"kind", "row"}});
        return;
    }

    // CSV rows are y-DOWN; this host is y-up with 960 as the top. A row's bottom-left is the anchor.
    constexpr float H = 960.0f;
    const auto yUp    = [&](const ax::Rect& r) { return H - r.origin.y - r.size.height; };
    const ax::Vec2 p1(panel1.origin.x, yUp(panel1));
    const ax::Vec2 dName(nameRow.origin.x - p1.x, yUp(nameRow) - p1.y);
    const ax::Vec2 dMp(mpRow.origin.x - p1.x, yUp(mpRow) - p1.y);
    const ax::Vec2 dText(textRow.origin.x - p1.x, yUp(textRow) - p1.y);
    const ax::Vec2 dIcon(iconRow.origin.x - p1.x, yUp(iconRow) - p1.y);

    constexpr std::size_t kSlots = 6;
    for (std::size_t i = 0; i < entries.size() && i < kSlots; ++i)
    {
        const Entry& e = entries[i];
        // The six authored panels ARE the six slots (2 columns x 3 rows); the slot's own row is used when the
        // CSV has it, and the client's `getPanelPos` arithmetic only covers a missing row.
        ax::Rect slot             = panel1;
        const std::string slotRow = "magic_menu_panel" + std::to_string(i + 1);
        if (!csvRowRect(slotRow.c_str(), slot))
        {
            slot.origin.x = panel1.origin.x + (panel1.size.width + 4.0f) * static_cast<float>(i % 2);
            slot.origin.y = panel1.origin.y + panel1.size.height * static_cast<float>(i / 2);
        }
        const ax::Vec2 p(slot.origin.x, yUp(slot));

        // The pick entry carries the client's reserved command per row kind: `reserveLimitBurstAction` 0x1c2e0f4 = 6,
        // `reserveMagicAction` 0x1c2ce50 = 2, `reserveSpecialAction` 0x1c2cfc4 = 3; target `magic_entry_<slot>`.
        PickRow pickRow;
        pickRow.reserveCmd = e.lb ? 6 : (e.magic ? 2 : 3);
        pickRow.name       = e.name;
        pickRow.id         = e.id;
        _pickRows.push_back(std::move(pickRow));
        _rowPanels.push_back(nullptr);  // sized with `_pickRows`; the flash reads this slot's panel position
        _rowIcons.push_back(nullptr);
        _rowReasons.push_back(nullptr);
        _rowCode.push_back(0);

        // The tile: `getFrameFileNameBase` = `button_limit` for the burst row (kind 3), the CSV's `button_item1.png`
        // for plain rows (base names only latent/trust/brave, none here); the caller appends the state digit, `_1`.
        const char* tile = e.lb ? "button_limit1.png" : "button_item1.png";
        auto* panel      = ax::Sprite::createWithSpriteFrameName(tile);
        if (panel == nullptr)
        {
            if (logx::once(tile))
                logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                           logx::fmt("ABILITYMENU: tile frame %s did not resolve -- entry %zu skipped", tile, i),
                           {{"logical", tile}, {"kind", "sprite_frame"}, {"entry", std::to_string(i)}});
            continue;
        }
        panel->setAnchorPoint(ax::Vec2(0.0f, 0.0f));
        panel->setPosition(p);
        _rows->addChild(panel, 1);
        _rowPanels.back() = panel;  // the flash copies this row's own position (playPanelTouchAnime)

        // The ICON: `SkillMstBase+0x120` -> `F_ICON_MST` file (`ability_22.png`), loaded as a TEXTURE from the
        // item art tree (the client's own `createItemIcon` path), centred on the icon template's box.
        if (!e.iconFile.empty())
        {
            // VERSION-AWARE: icons are loose files in version-scoped packs, DISJOINT by series (low in tutorial, 100+
            // current); `resolveItemFile` searches newest-first (`HostData.h`) - one pack left 51/26/82 bare.
            const std::string path = resolveItemFile(e.iconFile);
            auto* icon             = path.empty() ? nullptr : ax::Sprite::create(path);
            if (icon)
            {
                icon->setAnchorPoint(ax::Vec2(0.5f, 0.5f));
                icon->setPosition(p.x + dIcon.x + iconRow.size.width * 0.5f,
                                  p.y + dIcon.y + iconRow.size.height * 0.5f);
                _rows->addChild(icon, 2);
                _rowIcons.back() = icon;
            }
            else if (logx::once(e.iconFile))
                logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                           logx::fmt("ABILITYMENU: icon '%s' is in NO item pack -- entry %zu drawn without it",
                                     e.iconFile.c_str(), i),
                           {{"logical", e.iconFile}, {"kind", "file"}, {"entry", std::to_string(i)}});
        }

        // The NAME -- at the size the client's own RULE yields, not at its requested 18. Measured on a
        // throwaway label (see ClientText::fitFontSize), then created once at the answer, with NO scale.
        int descLines = 0;
        // The name is the skill's own, NO "LB:" prefix (the client reads "Black Hole"); the row's KIND is carried by
        // its TILE (`button_limit1.png`), not by its text.
        const std::string nameText = e.name;
        // PROBE_NAME_SIZE=<n> forces the name size, bypassing the adjustFontSize+fit rule, so the render
        // can be compared against the emulator's own pixels size by size (measurement knob, off by default).
        const char* sizeEnv = std::getenv("PROBE_NAME_SIZE");
        const float forced  = (sizeEnv != nullptr && *sizeEnv != 0) ? std::atof(sizeEnv) : 0.0f;
        const float nameSize =
            forced > 0.0f ? forced : ClientText::fitFontSize(nameText, fontPath(), kNameFontSize, nameRow.size.height);
        if (auto* name = ax::Label::createWithTTF(nameText, fontPath(), ClientText::rasterSize(nameSize)))
        {
            name->setScale(ClientText::designScale());  // supersampled: see ClientText.h
            ClientText::applyTo(name, fontPath(), ClientText::rasterSize(nameSize),
                                /*wordWrap=*/false);  // one line: the name never wraps
            // Shadow: `setShadowFlg` via `drawCustomString` 0x1a487a8; flag unread, pixels darker; `PROBE_SHADOW`.
            if (const char* sh = std::getenv("PROBE_SHADOW"); sh != nullptr && *sh != 0 && std::atof(sh) > 0.0f)
            {
                const float d = static_cast<float>(std::atof(sh));
                name->enableShadow(ax::Color32(0, 0, 0, 160), ax::Vec2(d, -d), 0);
            }
            const auto cs = name->getContentSize();
            printf(
                "ABILITYMENU:   name '%s' size=%.0f (requested 18 -> adjustFontSize %d -> fit) "
                "label.fontSize=%.1f scale=(%.2f,%.2f) content=%.1fx%.1f CSF=%.3f\n",
                e.name.c_str(), nameSize, kNameFontSize, name->getTTFConfig().fontSize, name->getScaleX(),
                name->getScaleY(), cs.width, cs.height, ax::Director::getInstance()->getContentScaleFactor());
            // Per-glyph dump: a fractional per-glyph y is the jitter's signature (the glyph's atlas offset, not the
            // line); an integer, uniform one clears us.
            for (int g = 0; g < name->getCharCount(); ++g)
            {
                if (auto* gl = name->getLetter(g))
                {
                    const auto gp = gl->getPosition();
                    const auto gs = gl->getContentSize();
                    printf("ABILITYMENU:   glyph %d pos=(%7.3f,%7.3f) size=%5.1fx%4.1f anchor=(%.2f,%.2f)\n", g, gp.x,
                           gp.y, gs.width, gs.height, gl->getAnchorPoint().x, gl->getAnchorPoint().y);
                }
            }
            printf("ABILITYMENU:   lineHeight=%.3f lineSpacing=%.3f\n", name->getLineHeight(), name->getLineSpacing());
            name->setAnchorPoint(ax::Vec2(0.0f, 0.5f));
            name->setPosition(p.x + dName.x, p.y + dName.y + nameRow.size.height * 0.5f);
            _rows->addChild(name, 3);
        }

        // The description, per row: fitted against the cell's own `magic_text` row (184x54) with the font's full line
        // height, the label created once at the answer with the height unbounded (`setDimensions(width, 0)`).
        if (!e.description.empty())
        {
            const float descSize = ClientText::fitFontSize(e.description, fontPath(), kNameFontSize,
                                                           textRow.size.height, textRow.size.width);
            auto* desc = ax::Label::createWithTTF(e.description, fontPath(), ClientText::rasterSize(descSize),
                                                  ax::Vec2(textRow.size.width * ClientText::supersample(), 0.0f),
                                                  ax::TextHAlignment::LEFT, ax::TextVAlignment::TOP);
            if (desc)
            {
                desc->setScale(ClientText::designScale());  // supersampled: see ClientText.h
                ClientText::applyTo(desc, fontPath(), ClientText::rasterSize(descSize));
                if (const char* sh = std::getenv("PROBE_SHADOW"); sh != nullptr && *sh != 0 && std::atof(sh) > 0.0f)
                {
                    const float d = static_cast<float>(std::atof(sh));
                    desc->enableShadow(ax::Color32(0, 0, 0, 160), ax::Vec2(d, -d), 0);
                }
                descLines = desc->getLineCount();
                printf(
                    "ABILITYMENU:   explain fits at size %.0f (%d line(s), box %.0fx%.0f => height %.0f, "
                    "lineHeight=%.1f (%.2f em), label.fontSize=%.1f scale=%.2f)\n",
                    descSize, descLines, textRow.size.width, textRow.size.height, desc->getContentSize().height,
                    desc->getLineHeight(), ClientText::lineHeightEm(fontPath()), desc->getTTFConfig().fontSize,
                    desc->getScaleY());
                desc->setAnchorPoint(ax::Vec2(0.0f, 1.0f));  // the box's top-left, growing downward
                desc->setPosition(p.x + dText.x, p.y + dText.y + textRow.size.height);
                _rows->addChild(desc, 3);
            }
        }

        // The panel's TOP edge in this host's y-up space: every derived delta below is a UI (y-down) offset
        // from it, so an element's bottom = panelTop - dy - its own height.
        const float panelTop = p.y + slot.size.height;

        // The MP cell: the caption is art (`text_mp.png`), the number beside it - both positions from
        // `SkillInfoImpl::updatePosition`, not the earlier guess at half the caption's width.
        if (!e.lb && e.mp > 0)
        {
            if (auto* cap = ax::Sprite::createWithSpriteFrameName("text_mp.png"))
            {
                cap->setAnchorPoint(ax::Vec2(0.0f, 0.0f));
                cap->setPosition(p.x + kMpCapX, panelTop - kMpCapY - cap->getContentSize().height);
                _rows->addChild(cap, 3);
            }
            // MP number = the client's BITMAP label (SCAFFOLDS S-7): font 9 (0x2213b74), scale 0.8, or 0.65 above 3
            // chars (`fcsel` 0x2213b28/0x2213b50), no ClientText metrics - its glyph boxes ARE the design.
            const std::string mpText = std::to_string(e.mp);
            if (auto* num = BitmapNumber::create(res::path(kFontMpNum18Out), mpText))
            {
                // `updatePosition` 0x2214010-0x2214048 -> `setUIPosition` 0x1f241f4 = `convertPosition` 0x1e2c630
                // (x,H-y): the delta hits the ANCHOR, not the box top; >3 chars up 3, scale 0.65.
                const bool longNum = mpText.size() > 3;
                const float dy     = (longNum ? kMpNumY - 3.0f : kMpNumY) + kMpNumDrop;
                num->setAnchorPoint(ax::Vec2(0.0f, 0.0f));
                num->setScale(longNum ? 0.65f : 0.8f);
                num->setPosition(p.x + kMpNumX, panelTop - dy);
                _rows->addChild(num, 3);
                // GEOMETRY, printed so the placement can be CHECKED against an emulator crop without a
                // screenshot: the node's position, its glyph box and the scale are what decide the ink.
                printf(
                    "ABILITYMENU:   mp number '%s' node=(%.1f,%.1f) box=%.1fx%.1f scale=%.2f "
                    "(panel top=%.1f dx=%.1f dy=%.1f = client %.1f %s + drop %.1f)\n",
                    mpText.c_str(), num->getPositionX(), num->getPositionY(), num->getContentSize().width,
                    num->getContentSize().height, num->getScale(), panelTop, kMpNumX, dy, kMpNumY, longNum ? "- 3" : "",
                    kMpNumDrop);
            }
        }

        // Magic badge: orb + `lv` plate from `unit_ext3.plist`, at derived offsets; the level NUMBER only, the plate
        // supplies `lv` - bitmap font 0 in the client, a TTF stand-in here (SCAFFOLDS S-7).
        if (e.type > 0 && (e.rank > 0 || e.type > 0))
        {
            static const char* kOrbFrames[5] = {nullptr, "unit_magic_icon_white.png", "unit_magic_icon_black.png",
                                                "unit_magic_icon_green.png", "unit_magic_icon_blue.png"};
            const char* orbFrame             = (e.type >= 1 && e.type <= 4) ? kOrbFrames[e.type] : nullptr;
            if (orbFrame)
            {
                if (auto* orb = ax::Sprite::createWithSpriteFrameName(orbFrame))
                {
                    orb->setAnchorPoint(ax::Vec2(0.0f, 0.0f));
                    orb->setPosition(p.x + kOrbX, panelTop - kOrbY - orb->getContentSize().height);
                    _rows->addChild(orb, 3);
                }
                else if (logx::once(orbFrame))
                    logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                               logx::fmt("ABILITYMENU: orb frame %s did not resolve (type %d)", orbFrame, e.type),
                               {{"logical", orbFrame}, {"kind", "sprite_frame"}, {"type", std::to_string(e.type)}});
            }
            if (e.rank > 0)
            {
                if (auto* plate = ax::Sprite::createWithSpriteFrameName("unit_magic_lv.png"))
                {
                    plate->setAnchorPoint(ax::Vec2(0.0f, 0.0f));
                    plate->setPosition(p.x + kLvX, panelTop - kLvY - plate->getContentSize().height);
                    _rows->addChild(plate, 3);
                }
                // Level number = BITMAP font 0 (`unit_num12`), `setSkillInfoLayout` 0x2213a14 (no shrink), placed by
                // `updatePosition` 0x2213fc0-0x2213fe4, same `setUIPosition` convention as the MP number.
                if (auto* lvnum = BitmapNumber::create(res::path(kFontLevelNum12), std::to_string(e.rank)))
                {
                    lvnum->setAnchorPoint(ax::Vec2(0.0f, 0.0f));
                    lvnum->setPosition(p.x + kLvNumX, panelTop - (kLvNumY + kLvNumDrop));
                    _rows->addChild(lvnum, 3);
                    printf(
                        "ABILITYMENU:   lv number '%d' node=(%.1f,%.1f) box=%.1fx%.1f scale=%.2f "
                        "(panel top=%.1f dx=%.1f dy=%.1f = client %.1f + drop %.1f)\n",
                        e.rank, lvnum->getPositionX(), lvnum->getPositionY(), lvnum->getContentSize().width,
                        lvnum->getContentSize().height, lvnum->getScale(), panelTop, kLvNumX, kLvNumY + kLvNumDrop,
                        kLvNumY, kLvNumDrop);
                }
            }
        }

        printf(
            "ABILITYMENU:   row %zu '%s'%s nameSize=%.0f (18 -> adjustFontSize) mp=%d rank=%d "
            "type=%d descLines=%d\n",
            i, e.name.c_str(), e.lb ? " (LB)" : "", nameSize, e.mp, e.rank, e.type, descLines);
        // The enable pass: the two affordability checks the host can evaluate today (see applyRowEnable). An
        // unknown state (-1) leaves the row enabled rather than guessing.
        int code = 0;
        if (e.lb)
        {
            if (_lbp >= 0 && _lbpMax > 0 && _lbp < _lbpMax)
                code = 3;
        }
        else if (e.mp > 0 && _mp >= 0 && _mp < e.mp)
            code = 2;
        applyRowEnable(i, code);
        _rowCode[i] = code;
        if (code != 0)
            printf("ABILITYMENU:   row %zu '%s' DISABLED <- reason %d (%s); mp %d/%d, lbp %d/%d\n", i, e.name.c_str(),
                   code, code == 2 ? "lack_mp" : "lack_limit", _mp, e.mp, _lbp, _lbpMax);
        ++_built;
    }

    printf("ABILITYMENU: unit %d -> %zu entr%s in %d slot(s):", _unitId, entries.size(),
           entries.size() == 1 ? "y" : "ies", _built);
    for (const auto& e : entries)
        printf(" [%s%s%s%s]", e.lb ? "LB " : "", e.name.c_str(), e.type > 0 && e.rank > 0 ? " lv" : "",
               e.type > 0 && e.rank > 0 ? std::to_string(e.rank).c_str() : "");
    printf("\n");
    if (entries.size() > kSlots)
        printf(
            "ABILITYMENU: %zu entr(ies) BEYOND the %zu authored slots were NOT drawn -- the client scrolls "
            "layer 0x18 and this host does not yet (header)\n",
            entries.size() - kSlots, kSlots);
    fflush(stdout);
}

// The return button slides ASYMMETRICALLY: `slideInUnitInfo` 0x1b43bf8 no-ops while layer 0x1e is at 0, so it APPEARS;
// `slideOutUnitInfo` 0x1b43b44 moves it +screenWidth. The panel never touches 0x1e, so the host counter-moves local x.
void BattleAbilityMenu::slideReturnButton(float sign)
{
    if (_returnNode == nullptr)
        return;
    const float t = kSlideMs / 1000.0f;
    _returnNode->stopAllActions();  // a fast open->close must not stack moves
    if (sign > 0.0f)
    {
        _returnNode->setPositionX(_returnHomeX + _w);
        _returnNode->runAction(ax::MoveBy::create(t, ax::Vec2(-_w, 0.0f)));
        printf(
            "ABILITYMENU: return button APPEARS at its place (client: slideInUnitInfo no-ops when the layer "
            "is already at 0) -- local %.0f -> %.0f over %.1f s\n",
            _returnNode->getPositionX(), _returnHomeX, t);
    }
    else
    {
        _returnNode->setPositionX(_returnHomeX);
        _returnNode->runAction(ax::MoveBy::create(t, ax::Vec2(+2.0f * _w, 0.0f)));
        printf(
            "ABILITYMENU: return button SLIDES OFF to the right (client: slideOutUnitInfo, layer 0x1e +%.0f "
            "over %.1f s) -- local %.0f -> %.0f\n",
            _w, t, _returnHomeX, _returnHomeX + 2.0f * _w);
    }
}

// BT-036: `playPanelTouchAnime` 0x2013ffc = opacity 255, the row's OWN pressed frame, visible, then `playPanelAnime`
// 0x1b400d8; pressed frame = base + `2.png` (`setFrameLayout` 0x2210dac, base from `getFrameFileNameBase` 0x2212c18).
void BattleAbilityMenu::playPickFlash(int slot, int reserveCmd)
{
    if (_flash == nullptr)
        return;
    const char* pressed = (reserveCmd == 6) ? "button_limit2.png" : "button_item2.png";
    auto* sf            = ax::SpriteFrameCache::getInstance()->getSpriteFrameByName(pressed);
    if (sf == nullptr)
    {
        if (logx::once(pressed))
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("ABILITYMENU: pressed frame '%s' did not resolve -- no flash", pressed),
                       {{"logical", pressed}, {"kind", "sprite_frame"}});
        return;
    }
    // The layering (see `build()`): a child of the row's panel, so the opaque plate draws over the row's art and
    // UNDER its members (icon z 2, name/description/MP/rank z 3) at local (0,0) - same frame size 306x108, same anchor.
    if (slot >= 0 && static_cast<std::size_t>(slot) < _rowPanels.size() && _rowPanels[slot] != nullptr)
    {
        ax::Sprite* row = _rowPanels[slot];
        if (_flash->getParent() != row)
        {
            _flash->removeFromParent();
            row->addChild(_flash, 0);
        }
    }
    else
        printf("ABILITYMENU: slot %d has no panel -- the flash is not attached\n", slot + 1);
    _flash->stopAllActions();  // a fast double pick must not stack fades
    _flash->setOpacity(255);
    _flash->setSpriteFrame(sf);
    _flash->setPosition(ax::Vec2(0.0f, 0.0f));
    _flash->setVisible(true);
    _flash->runAction(
        ax::Sequence::create(ax::DelayTime::create(kPanelAnimeHold), ax::FadeOut::create(kPanelAnimeFade), nullptr));
    printf(
        "ABILITYMENU: pressed-row flash '%s' on row %d's panel -- hold %.1f s + fade %.1f s (playPanelTouchAnime "
        "0x2013ffc, playPanelAnime 0x1b400d8; a child of the row, so the members stay on top)\n",
        pressed, slot + 1, kPanelAnimeHold, kPanelAnimeFade);
    fflush(stdout);
}

// BT-037: the pick pushes a target scene whose `initialize` calls `slideInUnitPanelLayer` 0x1b439cc, and `pushScene`
// holds it +0x458 (0.1 s zero), the flash's hold; that step is staged out (S-6), so the close IS that slide-back.
void BattleAbilityMenu::closeAfterPick()
{
    runAction(ax::Sequence::create(ax::DelayTime::create(kPickSlideDelay),
                                   ax::CallFunc::create([this]() { close(nullptr); }), nullptr));
    printf(
        "ABILITYMENU: auto-slide-back queued %.1f s after the pick (client: pushScene's +0x458 delay -> the "
        "target scene's slideInUnitPanelLayer 0x1b439cc)\n",
        kPickSlideDelay);
    fflush(stdout);
}

void BattleAbilityMenu::open(const std::function<void()>& onOpened)
{
    if (_open)
        return;
    _open = true;
    setVisible(true);
    // `slideMenuLayerRight`: `Sequence(MoveBy(0.1 s, (+screenWidth, 0)))` -- the mirror of the item menu's
    // move, because this triple's rest is one screen width to the LEFT.
    slideReturnButton(+1.0f);
    runAction(ax::Sequence::create(ax::MoveBy::create(kSlideMs / 1000.0f, ax::Vec2(_w, 0.0f)),
                                   ax::CallFunc::create([onOpened]() {
        if (onOpened)
            onOpened();
    }),
                                   nullptr));
    printf("ABILITYMENU: slide IN -- MoveBy(%.1f s, (+%.0f,0)) + %s\n", kSlideMs / 1000.0f, _w, kCue);
    fflush(stdout);
    playRecoveredSe("ability menu", kCue, "BattleUtils::slideInAbilityMenuLayer 0x1b42ec0 -> playSystemSe(3)");
}

void BattleAbilityMenu::close(const std::function<void()>& onClosed)
{
    if (!_open)
        return;
    _open = false;
    slideReturnButton(-1.0f);
    runAction(ax::Sequence::create(ax::MoveBy::create(kSlideMs / 1000.0f, ax::Vec2(-_w, 0.0f)),
                                   ax::CallFunc::create([this]() {
        setVisible(false);
        // The reserve response, on a COMMIT only, and BEFORE `_onClosed` so the caller can sequence it at the
        // party panel's own return (BT-037: the client's fires when the battle scene is back).
        if (_pickPending)
        {
            _pickPending = false;
            if (_onCommit)
                _onCommit(_slot, _pendingCmd, _pendingId);
        }
        if (_onClosed)
            _onClosed();
    }),
                                   nullptr));
    printf("ABILITYMENU: slide OUT -- MoveBy(%.1f s, (-%.0f,0))\n", kSlideMs / 1000.0f, _w);
    fflush(stdout);
    // The closes sound DIFFERENTLY (`backScene` 0x2016a3c): a cancel (`+0x658` clear) plays `playCancel(true)`,
    // which is `AdxPlayer::play(systemSeAcb, 1)` at 0x1f1ad5c (ok uses 0); a commit skips it. Cue 3 is the slide.
    if (_pickPending)
        playRecoveredSe("ability menu", kCue, "the commit's pop: backScene 0x2016a3c with +0x658 set skips playCancel");
    else
        playRecoveredSe("ability menu back", "se_system_common_no_1",
                        "backScene 0x2016a3c, +0x658 clear -> playCancel(true) = System cue 1");
    if (onClosed)
        onClosed();
}
