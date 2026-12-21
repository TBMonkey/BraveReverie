// UiScene -- the layout-screen loader: re-hosts a shipped FFBEWW screen from its layout CSV(s) + the
// atlases its frames live in. One canonical artifact, no second copy: the EarlyBirdBundleScene probe and
// the battle screen share it; MainScene.h supplies the Axmol umbrella + AX_PROBE_LINE, so this module is
// line-agnostic like MainScene.{h,cpp}.
// The two screens are the UI probe and the battle slice. Geometry is NOT modelled here --
// its three homes are the CSV's authored rect, the `*_offset` anchor/section rows and `rules.tsv`;
// this file adds state on top, keyed by row name. OURS, not the client's: `backmost`, `hidden`,
// `codeWrittenArt`, `forceLabel`, `onlyCsv`/`onlyRow`, `variantSuffix`, `rowYOffset`, `deferred`, the gears.

#pragma once

#include "MainScene.h"
#include "UiInputSurface.h"
#include "UiPlacement.h"  // layout:: value types + the single y-flip boundary (LayoutFrame, placeNode*)

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

// The battle CSV defines the unit panel ONCE (`unit_panel1` + its detail rows) and the CLIENT clones it
// per party member. `PanelBar` is a runtime fill -- no bar row: `createUnitHpBar`/`createUnitMpBar`
// (0x1af799c/0x1af8060) over a `*_gauge` track, filled via `ProgressBar::setBarPercent` (0x1f2910c).
struct PanelBar
{
    std::string gaugeRow;   // template row that anchors the bar (e.g. "unit_hp_gage")
    std::string frame;      // bar sprite frame (e.g. "battle_unit_hp_bar1.png", 180x4)
    float fraction = 1.0f;  // current / max; scales the sprite's X from its left edge
    // The call site computes `gauge + (3.0, 20.0)` from the gauge row's top-left and calls
    // `setIsExtendLeft(false)`, so the bar grows RIGHT: 180 px inside a 186 px track = 3 px margins; 4 px
    // inside 26 px with its bottom 2 px above the track's. This loader's y is up, so that is `+2`.
    float offsetX = 3.0f;
    float offsetY = 2.0f;
};

struct PanelMember
{
    std::string panelRow;  // the on-screen tile row (e.g. "unit_panel4")
    std::string icon;      // absolute icon path (replaces the icon row's image); empty = template
    std::string name;      // name text for the name row; empty = template placeholder
    // The DIMMED tile: `setUnitPanel` 0x1af4dac adds a second `battle_unit_off.png` at the `unit_panel<N>`
    // point (black, alpha 191 baked in), `setOpacity(180)` 0x1af5fd4 -> 191/255 x 180/255 = 53 % black; every
    // frame `updateUnitPanel` 0x1affa9c toggles it from the unit's own state flags.
    bool acted = false;
    // An ABSENT slot (short party / no companion): the client still draws the tile, with `battle_unit_off.png`
    // over it (`setUnitPanel` 0x1af4dac, cache kind 0x34, on `PlayerUnit* == nullptr`); no icon, name or gauges.
    // Keeping the tile in `panelRows()` is what lets the tier slide move it.
    bool empty = false;
    // Per-member overrides for template rows: `texts` replaces a row's missing sprite with a Label -- the
    // number rows (`unit_hp_now`/`_slash`/`_max`, `unit_mp_now`) name no frame; the client draws them with
    // `font/battle_unit_num14`/`18`, right-aligned: now at x+w, slash at 133, max 143..186 -- tiling the gauge.
    std::map<std::string, std::string> texts;
    std::vector<PanelBar> bars;  // runtime fills; see PanelBar
};

struct PanelGroup
{
    std::string anchor;                     // template origin; template coords are relative to it
    std::vector<std::string> templateRows;  // detail rows cloned per member
    std::string iconRow;                    // template row the member icon replaces
    std::string nameRow;                    // template row the member name replaces
    std::vector<PanelMember> members;       // one per on-screen tile
};

// A pressable control: a row whose sprite swaps to a "pressed" frame while held, and fires a trigger
// on release. The game ships `_btn1` (normal) / `_btn2` (pressed) for each bottom-bar button.
struct ButtonSpec
{
    std::string rowName;       // layout row, e.g. "auto_btn"
    std::string normalFrame;   // e.g. "battle_com_auto_btn1.png"
    std::string pressedFrame;  // e.g. "battle_com_auto_btn2.png"
};

// The phases of a press's raw stream, for a screen whose interaction the row walk does not model. The
// battle is the first: its commands come from `MissionBattleManager`'s own flick rule, and its units are
// `EdgeAnime` nodes rather than layout rows, so the manager hit-tests them ITSELF (see `BattleTouch`).
enum class PointerPhase
{
    Down,
    Move,
    Up,
};

// ---- the UI state manifest ----
// The STATE half of a layout screen, apart from GEOMETRY (homes: the CSV rect, `*_offset` rows, `rules.tsv`):
// only a row name crosses. Not just visibility -- `setupDailyLoginIcon` 0x21f023c picks one of six frames.
enum class GearProperty
{
    Visible,  // presence  -> `UiScene::setRowVisible`
    Frame,    // art       -> `UiScene::setRowFrame` (a sprite row's frame, e.g. a badge's own art)
    Text,     // content   -> `UiScene::setRowText`   (StringLabelList::changeString)
    Fill,     // content   -> `UiScene::setRowFill`   (a gauge's fill, 0..1 of the row box)
    Tint,     // colour    -> `UiScene::setRowTint`   (the client's `GameSprite::setMask()`: an
              //                                 unavailable Main-bar tile is GREYED (100,100,100), not hidden)
};

// One gear's value: ONE property of ONE row, so a flat scalar whose meaningful member the property decides
// (`Visible` -> `visible`, `Frame`/`Text` -> `text`, `Fill` -> `fill`), not a per-entry variant -- which is
// also what lets a page override be a partial write of the whole record.
struct GearValue
{
    bool visible = true;  // GearProperty::Visible. Default TRUE: an ELEMENT has one, a SLOT does not.
    std::string text;     // Frame: a sprite-frame name. Text: the label string.
    float fill = 1.0f;    // Fill: fraction of the row box.
    // Tint: the colour a sprite row takes. White is the untinted default, so a Tint page pair is
    // white (available) / grey (the client's mask); see `GearProperty::Tint`.
    int r = 255, g = 255, b = 255;
};

// A gear: which property of which row follows which controller, on which pages.
//   `base`  is the value when NO page overrides it -- so a row nobody binds needs no entry;
//   `pages` is SPARSE: only the pages that DIFFER from base. Both halves are the Gear shape.
struct Gear
{
    std::string row;  // the host's layout row name
    GearProperty property = GearProperty::Visible;
    std::string controller;                                 // the state axis this row's property follows
    GearValue base;                                         // value when unmodified
    std::map<std::string, std::optional<GearValue>> pages;  // page -> override; absent = use `base`
    // Provenance as two free strings, not an enum (heterogeneous sources: `libgame.so` address, table +
    // column, reply token): `driver` owns the page, `clears` what returns the row to base -- documentation
    // only, never read. Absent is not empty: an empty payload is an instruction to clear.
    const char* driver = "";
    const char* clears = "";
};

// A controller: a NAMED state axis with N pages. The page is a fact about the session, so the screen sets
// it (`UiScene::setControllerPage`); the manifest is only what each page DOES. `pages[0]` is the default,
// so a screen that never names a page still gets a defined, logged state instead of an accident.
struct StateAxis
{
    std::string name;
    std::vector<std::string> pages;
};

// The manifest itself: the axes, then the gears.
struct UiStateManifest
{
    std::vector<StateAxis> controllers;
    std::vector<Gear> gears;
};

// Everything a screen needs. The loader makes no screen-specific assumptions beyond this.
struct UiLayoutConfig
{
    std::string tag = "PROBE_UI";  // log prefix
    std::string xmlPath;           // optional scene XML (supplies element list/type/text)

    std::vector<std::string> csvs;                             // primary layout file(s) -- concatenated in order
    std::string fallbackCsv;                                   // optional fallback CSV (resolved by node_name)
    std::string fontPath;                                      // TTF used for label rows
    std::vector<std::string> assetDirs;                        // FileUtils search paths
    std::vector<std::pair<std::string, std::string>> atlases;  // (plist, texture) pairs to load
    float designH = 960.0f;                                    // authored layout height (top-left origin)
    // Some blocks carry a per-item ROW family -- plain `X` AND a size-suffixed twin (`X_resolution_960` /
    // `X_resolution_1024`); the client builds only the suffixed one itself (`getUnitDotLayoutName` appends
    // "resolution_960_", `getOrnamentVCLoSuffixName` `_resolution_960`). Set it to hide each plain twin.
    std::string variantSuffix;
    // The probe's `onlyCsv` (PROBE_HOME_PART): build ONE part of a multi-csv screen in isolation, to give an
    // artefact a source layout. Substring match, so `layout_home_unit` picks `.../layout/home/`
    // layout_home_unit.csv`. Other csvs are still PARSED (anchors, `RefRow`) but not built; empty = all.
    std::string onlyCsv;
    // The probe's `onlyRow` (PROBE_HOME_ROW): the row-level counterpart -- build ONLY the named row(s). Every
    // csv is still PARSED (anchors, `RefRow` maps) but only matching rows are built, so one control can be
    // read alone minus its 231 neighbours; match = exact if the row exists, else substring (`UiScene.cpp`).
    std::vector<std::string> onlyRow;
    bool interactive = true;  // install the click listener AND the CSV rows' hit boxes
    // Bind the pointer walk even when the LAYOUT is not interactive, because the page registers code-built tap
    // targets (`addAtlasButton`): without it the boxes exist and a probe can drive them, but a real click reaches no
    // listener. Separate from `interactive` because an art page does not want every CSV row tappable.
    bool tapTargets = false;
    // BACKGROUND rows: drawn FIRST so everything else lands on top. The shipped title layout lists its key
    // art LAST (`ffbe_bg`, row 24 of 24) and csv order is the paint order, so a faithful render showed art
    // and nothing else -- the client does not paint in csv order. A NAMED host choice.
    std::vector<std::string> backmost;
    // The shipped layout is a SUPERSET of a screen's states (battle dialogue, break/raid bars, ...).
    // Rows named here are skipped so a scaffold can show the default state.
    std::vector<std::string> hidden;
    // Rows whose ART the client writes in CODE: the CSV frame is only a placeholder, and unresolved is
    // REPORTED; the row is built EMPTY (`testbanner_01..04.png`; `mypage icon_dailyreward1.png`, `home_icon_3`):
    // homeBanner_01_blank.png, homeBanner_03_blank.png, homeBanner_04_blank.png, mypage_icon_dailyreward1.png
    std::vector<std::string> codeWrittenArt;
    // Rows the client draws as TEXT though the CSV gives them a frame: `createStringLabelList` on the
    // `button_N_txt` row over the EMPTY label frame (0x2597ab8..0x2597bb4, align 5, size 0x34 = 52), so the
    // csv's `titlebutton_label_takeover.png` is a leftover -- rows here take the label path, frame ignored.
    std::vector<std::string> forceLabel;

    // A pressable control completed a press+release cycle. Screens that own scene-flow wire this to their
    // handler - the host's stand-in for the client's tag dispatch in `touchEnded`
    // (`GameScene::isTouchButton(tag, ...)` -> that tag's handler).
    std::function<void(const std::string&)> onActivate;
    // The press's RAW stream, in SCENE-LOCAL y-up (Axmol) -- THE world-rule bridge: every UI/hit/slide path is
    // layout-space; this one callback converts back via toScenePoint (BattleTouch reads y-up). True = DOWN claim.
    std::function<bool(PointerPhase, float, float)> onPointer;
    // A probe-only label returned by handleTouchAt when the onPointer rule claims the down and no CSV row/button
    // did (whole-surface gesture rules such as GachaTop's banner rows). Empty = the legacy empty return.
    std::string pointerRuleLabel;
    // Rows the client builds LATE. `TitleScene` does not build its UI in `initialize()`: `setTitle()` starts
    // the fade, and `updateEvent()` (0x1e5a8b4) runs `loadFiles()` + `setLayout()` -- the builders of the
    // buttons, the labels and both SS5 players -- at gate 0. Built HIDDEN here; the set is derived, not chosen.
    std::vector<std::string> deferred;
    // Tiles defined once in the CSV and cloned per member (battle unit grid).
    std::vector<PanelGroup> panels;
    // Label text per row name. The shipped layout carries only the row's own name, so a screen that shows
    // real data has to inject it: this overrides the CSV/XML text and replaces the placeholder.
    std::map<std::string, std::string> texts;
    // Rows the CLIENT builds as a BITMAP number (`BitmapLabelEx`), not a TTF label: the unit-EXP card's numeric
    // rows are all one (`UnitDetailObj::setLayout` 0x26b9b20). Row -> font id (`BattleDamageDisplay::fontPath`).
    std::map<std::string, int> numberRows;

    // Rows the client draws TWICE: the original plus a BLACK copy at (+1,+1) behind it (the header bar's
    // `StringLabelList` shadow).
    std::vector<std::string> shadowRows;
    // Rows whose label gets the client's glow: `LayoutUtils::createTopLayoutBtnM` 0x1a4aa08 puts a
    // `commonR_btnSquare_textGlow.png` 9-slice behind each top button's text.
    std::vector<std::string> textGlowRows;
    // LIST-path rows (`createStringLabelList`): the size goes through `TextManager::adjustFontSize` (`max(size,6)-5`,
    // 24 draws 19) and align 4/5/6 centres on the ROW BOX's mid-line.
    std::vector<std::string> listPathRows;
    // Rows that are STATE-owned: built (the panel clones need them) then hidden, with one line naming the state
    // that shows them -- declared once, not remembered per screen.
    std::map<std::string, std::string> stateRows;

    // The client's three label entry points: raw CSV, List (`createStringLabelList`, adjustFontSize -5), and
    // the boxed FixWidth/FixSize paths (adjustFontSize -5 + auto-fit, align inside the row box). `align` is
    // the 3x3 enum; placement uses `uicommon::anchorFor(align)` at the reference point / box anchor.
    enum class LabelBoxFit
    {
        None,    // point/alignment path
        Width,   // createStringLabelListWithFixWidthSize (autoScaleMaxLine one pass)
        Height,  // createStringLabelListWithFixSize (autoScaleMaxHeight wrapped step-down)
    };
    struct LabelSpec
    {
        float ax           = 0.0f;               // reference point within the row, as a fraction of its w/h ...
        float ay           = 0.0f;               // ... in LAYOUT space (top-left origin, y increasing DOWNWARD)
        int align          = 0;                  // the client's alignment enum; 0/outside 2..9 = left-top
        bool hasFontSize   = false;              // the client passes an explicit point size for some rows and
        int pointSize      = 0;                  // reads the layout's own for others (`label_ver` is code 18, csv 20)
        LabelBoxFit boxFit = LabelBoxFit::None;  // boxed FixWidth/FixSize path: row rect = box, align inside
        bool hasColor      = false;
        int r = 0, g = 0, b = 0;
        bool hasShadow = false;  // the client draws a second, offset copy (its `shadowFlg` param)
        int shx = 0, shy = 0;    // shadow offset, layout space (y-down)
        int sr = 0, sg = 0, sb = 0;

        // The MINI-BUTTON path: a DIFFERENT function -- one
        // `StringLabel` anchored ANCHOR_MIDDLE (0x1f28120) at the BUTTON row's centre, so `align` is a compass
        // position; on tightContent it is NOT used. The (w,h)+(LEFT,CENTRE) passed are never read (0x2a63be8).
        std::string refRow;          // reference point comes from ANOTHER row's rect ("" = this row's own)
        bool boxFromRefRow = false;  // the client bound no label row here, so the box IS the refRow's rect
        // With `tightContent` the label is not dimensioned: its box IS the text, so it renders as the game
        // shows (centred), and only here does `createStringLabelScaleToFit` (SHRINK only, 0x1a4805c) do work:
        // 'Delete Account' 152 px in `Label_delete`'s 88 box -> 0.579; CENTRE-override rejected.
        bool tightContent = false;  // content box = the TEXT (no setDimensions); scale it into the box
    };
    std::map<std::string, LabelSpec> labelSpecs;
    // GAUGE rows and how full they are (0..1). A gauge row's box is the TRACK and the sprite is the FILL: the
    // client scales the fill (`UIHeader::setStaminaBarWidth` 0x209a36c, `setExpBarWidth` 0x209a904) rather than
    // drawing the whole frame, so a row named here is scaled to the box × the fraction instead of to the box.
    std::map<std::string, float> barFill;
    // The TRACK behind a gauge row (row name -> frame). The client builds TWO sprites per gauge --
    // `createGameScale9SpriteBySpriteFrameName(rect, "header_gauge_bar_base.png")`, then the fill
    // (0x2099104/0x209917c) -- so the dark back is NOT a row: draw rows only and the fill floats with no trough.
    std::map<std::string, std::string> barTrack;
    // A row built as ONE nine-slice sprite stretched to its own box, frame written in code (CSV frame empty),
    // cap 1 px as for `barTrack`: party HP gauges (`home_gauge_hp.png` 24x12 -> 85x12), main-menu plates
    // (`home_mainmenu_bg3.png` 54x166 -> 264x171/386x171) in `setMainMenuBackInfoLayout` 0x1e533e4. `barFill` sets w.
    std::map<std::string, std::string> scale9Rows;
    // Per-row cap insets for `scale9Rows`, in the engine's `Rect(left, top, width, height)` form where
    // width/height are the CENTRE region (`Scale9Sprite::setCapInsets` derives the far caps). The main-menu
    // plate halves carry `Rect(23,13,8,140)` on the 54x166 art. Unset = the 1 px default.
    std::map<std::string, std::array<float, 4>> scale9Insets;
    // A `scale9Rows` row the client builds at a size other than its authored box: the BGM title plate, one
    // nine-slice 334 px wide (0x43a70000) at the row's point while its CSV row is 82x44, in
    // `HomeScene::setOrnamentVisionCard` (0x1e52fc8-0x1e53044); the `ResizeBy` +-296 slide follows.
    std::map<std::string, std::array<float, 2>> rowSize;
    // Per-row local Z ORDER. Equal z draws in build order, so a row that must sit BEHIND its own block takes
    // a lower z: the client's `setMainMenuBackInfoLayout` adds the party readout at GameLayer z=0 and the
    // plate halves at z=1, i.e. the plate covers the names. Unset = 0.
    std::map<std::string, int> zRows;
    // A row that POPS IN at build: `setIconAnimation(delay)` 0x21e74ec -- setScale(0.8) + setOpacity(0), then
    // DelayTime -> Spawn(ScaleTo(0.2 s), FadeIn(0.2 s)); Row -> delay (per CALL SITE, 0.5..0.8 s on the four
    // tiles) after the manifest. 0.8 s was a MISREAD: 0x3e4ccccd = 0.2 (0.8 is Arms' 0x3f4ccccd, 0x21e7518).
    std::map<std::string, float> rowPopIn;
    // The FADE-ONLY variant: `setOrbAnimation` 0x21e7f68 / `setEventIconAnimation` 0x21e87e4 hide the row's
    // sprites, wait `delay + 0.15` (0x3e19999a), `FadeIn(0.1)` (0x3dcccccd). Row -> the same per-tile delay
    // as the icon; the +0.15 is the client's own helper offset, added by the loader. Orb parts and event strips.
    std::map<std::string, float> rowFadeIn;
    // Section composition: a shipped screen is authored in NESTED LOCAL SPACES -- the outer file anchors
    // each block (`unit_detail_statusbg_offset`), a block anchors what sits inside it
    // (`unit_statusframe_offset`). Rows of `csv` are drawn translated by `anchorRow`, whose csv comes EARLIER.
    struct Section
    {
        std::string csv;
        std::string anchorRow;
    };
    std::vector<Section> sections;
    // A frame the layout names but the extracted atlases lack -> a same-family substitute.
    std::map<std::string, std::string> frameAliases;
    // Rows whose frame is the client's centre-cropped backdrop: `BattleBgUtil::setBattleBgSprite` (0x1b30a70)
    // draws at NATURAL size, the row's point as TOP-LEFT, cropped to canvas width -- `x=(|texW-canvasW|)/2,
    // y=0, w=min(texW,canvasW), h=texH`, never stretched to the row box ("bigger, some cut off" fits).
    std::vector<std::string> centreCropRows;
    // A sprite at ANOTHER row's point and at the FRAME's own size -- w = h = -1 is the client's spelling of
    // "do NOT stretch into the row box" (`setSubHeaderUiBtn` 0x1e804c4 builds `middlebutton_label_return.png`,
    // positions both from `sub_header_back_btn`'s x/y, ignores the label row's 96x32; `setSubHeaderUi` 0x1e7f674).
    struct SpriteSpec
    {
        std::string refRow;       // take the position from THIS row's (x,y), layout space
        bool naturalSize = true;  // never scale to the row box (the client's w = h = -1)
        // Centre this sprite's FRAME on the reference row's box instead of pinning its top-left: `SpriteButton`
        // gives the label the button's anchor then applies `setLabelOffset` (0x1f32cc8) in `updatePosition`
        // (0x1f32340-0x1f32368), so it is placed relative to the BUTTON. Pinning left the text −12.5, −15.0 px off.
        bool centreOnRefRow = false;
    };
    std::map<std::string, SpriteSpec> spriteSpecs;
    // A design-space y delta per row, ADDED to the authored `y` -- so negative moves the row UP. It carries the
    // sub-header's derived translation (`makeTitleInfoUi`: `row.y - sub_header_back_btn.y + 13`), is logged
    // every run so a shifted row is never read as a reading, and is float because `Row::x/y/w/h` are.
    std::map<std::string, float> rowYOffset;
    // A GLOBAL layout-space Y delta added to EVERY row of this screen, AFTER the section anchor offset:
    // the client's `UnitMenuScene::setLayout` 0x26aaa6c positions the whole menu relative to the clicked
    // card's bottom (`row.y + cardBottomY`), not the root. Default 0 = every other screen unaffected.
    float layoutYOffset = 0.0f;
    // Pressable controls (bottom bar, command wheel).
    std::vector<ButtonSpec> buttons;
    // The state manifest: the screen's declared rows/properties/controllers. Applied at load (each controller
    // starts on `pages[0]`) and re-applied on every page move. A RUNTIME layer, never a load-time skip-list:
    // `hidden` is the wrong tool -- the client builds every row and then toggles it.
    UiStateManifest state;
};

class UiScene : public ax::Node, public UiTouchTarget
{
public:
    bool init() override;
    ~UiScene() override;
    void onEnter() override;
    void onExit() override;
    static UiScene* create();                              // the EarlyBird default
    static UiScene* create(const UiLayoutConfig& config);  // any shipped screen
    // The EarlyBird default's CONFIG, exposed so a fixture can derive from it (one offset row, no path copy).
    static UiLayoutConfig defaultConfig();
    // The layout frame every row/touch coordinate is expressed against: root = the design height (`_cfg.designH`).
    layout::LayoutFrame frame() const { return layout::LayoutFrame::root(_cfg.designH); }
    bool activate(const std::string& nodeName);
    // The first node built for a layout row, or nullptr. Needed where the client REPLACES a row's
    // content rather than adding beside it -- the title's SS5 animations take over `ffbe_logo` and
    // `touch_start`, so those rows must still be registered (for their rect) but not drawn.
    ax::Node* firstNode(const std::string& rowName) const;
    // Press/release a control (swaps the pressed frame and, on release, fires the trigger).
    void press(const std::string& rowName, bool down);
    // The UP phase of a press: restore the selection graphic and fire the row's function. The ONE trigger
    // point -- the pointer listener and `PROBE_TOUCH` both end here. `handleTouchAt` is the DOWN phase only;
    // a gesture layer calls `cancelTouch` when a swipe crosses its threshold.
    void releaseTouch();
    void cancelTouch();
    // The pointer MOVE phase and position-aware UP, in LAYOUT space (top-left, y-down); `releaseTouch` is the one
    // trigger site. `elapsedMs < 0` = measure wall time.
    void handlePointerMove(layout::LayoutPoint p);
    void handlePointerUp(layout::LayoutPoint p, float elapsedMs = -1.0f);
    // Show the `cfg.deferred` rows built hidden - the host's stand-in for the client's
    // `TitleScene::setLayout()`, which is only reached once the logo fade completes.
    void revealDeferred();
    // Show/hide a row's nodes at runtime -- how the client drives STATE: `UIHeader` builds its second-line
    // labels once and `setIsVisible` them from `updateBottomDispInfo` (0x209bb40). `cfg.hidden` is NOT that:
    // those rows are never built. The panel setters key on (panelRow, rowName) -- six `unit_panelN` share names.
    bool setPanelText(const std::string& panelRow, const std::string& rowName, const std::string& text);
    bool setPanelBar(const std::string& panelRow, const std::string& gaugeRow, float fraction);
    /**
     * The DIMMED tile, at runtime -- the client's `battle_unit_off.png` overlay (see `PanelMember::acted`).
     * The host's stand-in for the client's per-frame `MissionUnitPanel` state read; the host's `acted` flag is
     * the term it can evaluate (a reserved command this turn). Returns false (and says so) when not built.
     */
    bool setPanelActed(const std::string& panelRow, bool acted);

    void setRowVisible(const std::string& rowName, bool visible);
    // Replace a LABEL row's text at runtime, in place. The client does this on every header refresh
    // (`StringLabelList::changeString`), which is what makes the data *live* rather than build-time: a screen
    // that has already been built can be re-pointed at new values without being rebuilt.
    bool setRowText(const std::string& rowName, const std::string& text);
    /** A CODE-BUILT text row, the client's `LayoutUtils::createStringLabelList`: the payoff rows' captions and
     *  values are created at runtime, not laid out. Position is a LAYOUT-space TOP-LEFT; the label joins `setRowText`.
     */
    ax::Label* addTextRow(const std::string& rowName,
                          const std::string& text,
                          layout::LayoutPoint topLeft,
                          float fontSize);
    // Re-fill a GAUGE row (0..1 of its box) at runtime. Same "live" purpose as `setRowText`: the client recomputes
    // both gauges on every header refresh from the player's state, not once at build.
    bool setRowFill(const std::string& rowName, float fraction);
    // The fourth gear primitive: replace a SPRITE row's frame at runtime. The client writes a state-driven
    // row's art in code -- `setIcon` (0x21e6f58) builds each Main-bar tile from `getIconName(key)` or a blank
    // banner, `setupMailIcon` (0x21f0334) rewrites slot 9 -- which `Visible` alone cannot express.
    bool setRowFrame(const std::string& rowName, const std::string& frame);
    // The fifth gear primitive: tint a SPRITE row's colour. From `setIcon` 0x21e6f58 -- the unavailable tile
    // is not hidden but `setMask()` (0x21e7200) = `setColor(100,100,100)` (0x1f21004); the available branch
    // stays white (0x21e71a0), the revert value, so the gear is a white/grey page pair. Reported if no sprite.
    void setRowTint(const std::string& rowName, int r, int g, int b);
    /** The client's `setFinishLabelAction` 0x19f9e04 on a NUMBER row (a grow/shrink bump per digit). */
    bool bumpRow(const std::string& rowName);
    // Move a controller to a page and apply every gear bound to it. The page is session state the
    // screen owns; the manifest says what each page does. An unknown controller or page is REPORTED and
    // ignored, never guessed -- the same rule `setRowVisible` follows for an unbuilt row.
    void setControllerPage(const std::string& controller, const std::string& page);
    // The page a controller is on right now ("" = never set; "" = its `pages[0]`). Read back by the screen
    // so a run's log line and the tree agree about which page produced them.
    std::string controllerPage(const std::string& controller) const;
    // The APPLIED truth about a row, read off the nodes -- not what any gear asked for. These exist for
    // the round-trip check (`PROBE_MANIFEST_ROUNDTRIP`), and the distinction is the point: an assertion about
    // INTENT would have passed against the very defect they are here to catch.
    bool rowVisible(const std::string& rowName) const;
    // True when the row is out of `_rowHidden`, i.e. the touch walk will still hand it a tap (D5's check).
    bool rowTakesTouch(const std::string& rowName) const;
    // Take this screen out of the touch walk without removing the node. The client's scene change leaves the
    // screen below out of the handler chain entirely, so a stacked host must stop the one underneath.
    void setInputEnabled(bool on) { _inputEnabled = on; }
    // Move this screen's pointer handling onto the shared input surface: one listener owns the gesture, and
    // slot-ordered hit-testing calls this UiScene's own row walk. Direct modes (not under a slot) register a
    // direct target with this priority (host bridge; higher wins).
    void useInputSurface(UiInputSurface* surface, int priority = 0);
    // `UiTouchTarget`: the surface's phases map directly onto the existing row-walk API.
    bool touchDown(const ax::Vec2& local) override;
    void touchMove(const ax::Vec2& local) override;
    void touchUp(const ax::Vec2& local) override;
    void touchCancel() override;

    // The button press cue: `GameScene::playOkSe(bool)` 0x1e7c5c8 -> `LapisSoundPlayer::playOk`, whose press
    // path resolves to the System bank's cue 0 (`se_system_common_ok_1`) / cue 1 (`_no_1`) for a back. Empty =
    // silent (a screen that never opts in); a per-row empty string mutes just that row.
    void setButtonSe(const char* cue) { _buttonSe = cue ? cue : ""; }
    void setRowSe(const std::string& row, const char* cue) { _rowSe[row] = cue ? cue : ""; }
    // Set the activation handler after construction, where a screen needs to capture its own pointer.
    void setOnActivate(std::function<void(const std::string&)> f) { _cfg.onActivate = std::move(f); }
    // The current activation handler, read back so a caller can WRAP it: `MainScene::buildHomeScreen`
    // intercepts the footer's Home row (the hot-compare trigger) and passes every other
    // row through to the screen's own handler.
    const std::function<void(const std::string&)>& activateHandler() const { return _cfg.onActivate; }
    // The touch walk, in LAYOUT space (top-left, y-down), shared by the listener and `PROBE_TOUCH`. Returns the
    // row that took the touch, or "" if none. Only a CONSUMING row swallows.
    std::string handleTouchAt(layout::LayoutPoint p);
    // `moveRows`: MoveBy(0.1 s, (∓screenWidth,0)) per row, no easing, as the client does (0x1b42f30/0x1b4344c)
    // -- only EIGHT layers slide (0xf/0x10, 0x1a-0x1c, 0x17-0x19).
    void moveRows(const std::vector<std::string>& names, float dx, float seconds);

    // Row geometry queries, in LAYOUT space: `rowOrigin` = top-left after `rowYOffset`; `rowExplicitSize` =
    // nullopt if missing or a sentinel axis (w<0||h<0); `resolveRowRect` fills a sentinel axis from `drawn`.
    std::optional<layout::LayoutPoint> rowOrigin(const std::string& rowName) const;
    std::optional<layout::LayoutSize> rowExplicitSize(const std::string& rowName) const;
    std::optional<layout::LayoutRect> resolveRowRect(const std::string& rowName, layout::LayoutSize drawn) const;

    // Every row name the screen's PANEL GROUPS occupy -- each group's tile rows (`members[].panelRow`) plus
    // its `templateRows`. A slide must move the whole panel (one `GameLayer`, `0xf`): a hand-copied list
    // omitted `unit_thum` and the gauges, so the group is the single source of truth for its own rows.
    std::vector<std::string> panelRows() const;

    // Re-point a button's NORMAL frame while it stays a button (the client's stateful controls do this:
    // `updateSortFilterButton` 0x22798c8 swaps `button_mini1` <-> `button_mini_red1`). The pressed pair from
    // `cfg.buttons` is untouched, and a press-release then restores the NEW normal, not the built one.
    void setButtonFrame(const std::string& rowName, const std::string& frame);
    // Register a NON-layout touch target (home unit dots on `EdgeAnime` nodes). `rect` is LAYOUT-space; appended
    // to the walk (later = on top), dispatched to `cfg.onActivate`.
    void addTouchTarget(const std::string& name, layout::LayoutRect rect);
    // A code-built pressed graphic (the vortex tile's `commonR_btnSquare-on.png`, `setIconTapSprite` 0x21e7360;
    // its CSV frame is empty, so the `<X>_touch_effect` convention cannot bind it).
    void setPressSprite(const std::string& rowName, ax::Node* node);

    /** A CODE-BUILT ATLAS BUTTON in one call: nine-sliced face, its HELD face (`-off` -> `-on`), a centred caption,
     *  and the tap registration -- COMMON UI, so a page names its buttons and never wires pointer handling. `caps` is
     *  the nine-slice's (left, top, right, bottom); empty = 1 px. Dispatch by `name` through `setOnActivate`. */
    ax::Node* addAtlasButton(const std::string& name,
                             layout::LayoutRect rect,
                             const std::string& normalFrame,
                             const std::string& pressedFrame,
                             const std::string& caption,
                             float fontPx,
                             const ax::Rect& caps);

private:
    // Apply one gear's value for the page its controller is on (the page's override if it has one,
    // else the gear's base) and hand it to the runtime setter its property names.
    void applyGear(const Gear& gear);
    // The graphics half of a press (button frame / press sprite), without the trigger -- so a CANCELLED
    // press can restore a held control without firing it. Returns false when the row has no press graphic.
    bool setPressGraphic(const std::string& rowName, bool down);
    // "There is something to fire on this row" -- mirrors `activate()`'s cases (buttons, checkboxes,
    // the built-in specials, touch boxes). The DOWN walk holds such a row; `releaseTouch` fires it.
    bool activatable(const std::string& nodeName) const;
    // Recompute one row's applied visibility from `_rowVisIntent` AND `_frameHidden`, and push it
    // to its nodes, its `<row>#shadow` sibling and `_rowHidden`. Both `setRowVisible` and `setRowFrame` funnel
    // through here, which is what makes the two gears' order irrelevant.
    void applyRowVisibility(const std::string& rowName);
    // controller -> the page it is on. Seeded from `cfg.state` at load so a screen that never names a page
    // is on a defined one rather than in an undefined state.
    std::map<std::string, std::string> _controllerPage;
    UiLayoutConfig _cfg;
    // Layout-space hit boxes in build order (later nodes render on top); tested in reverse.
    std::vector<std::pair<std::string, layout::LayoutRect>> _hit;
    // Every node built for a row name (a row can be instantiated many times by a PanelGroup).
    std::map<std::string, std::vector<ax::Node*>> _byName;
    // The same nodes, keyed so ONE panel member can be updated mid-battle -- the six
    // `unit_panelN` members share their template row names, so a row name alone is ambiguous across panels.
    std::map<std::string, std::map<std::string, ax::Node*>> _panelTexts;
    std::map<std::string, std::map<std::string, ax::Sprite*>> _panelBars;
    // The dim overlay per panel -- `battle_unit_off.png` at the tile's own point, opacity 180.
    std::map<std::string, ax::Sprite*> _panelMasks;
    // Layout-space rect per row name (top-left origin, y-down); `rowYOffset` already folded into y.
    std::map<std::string, layout::LayoutRect> _rects;
    struct ButtonState
    {
        ax::Sprite* sprite = nullptr;
        std::string normal, pressed;
    };
    std::map<std::string, ButtonState> _buttons;
    // Press SPRITES by name convention: row `<X>_touch_effect` is the pressed graphic of `<X>`, built hidden
    // and shown only while `<X>` is held. The client toggles exactly this (`setVisibleEmblemTouchSprite`
    // 0x209baac, called false from `touchEnded` 0x1e50454), so the rule is the loader's -- see `registerNode`.
    std::map<std::string, ax::Node*> _pressSprites;
    std::string _pressedButton;
    // The press-cue policy (see the public setters): a screen default and per-row overrides.
    std::string _buttonSe;
    std::map<std::string, std::string> _rowSe;
    void playButtonSe(const std::string& rowName) const;
    // The DOWN phase's other hold -- a control with no press graphic (a touch box / checkbox / buy /
    // close). Cleared by `releaseTouch` (fires) or `cancelTouch` (does not).
    std::string _pressedAction;
    // The gesture state a press carries (`InterfaceLayer` 0x1f16828): start point, travel, hold time, in LAYOUT
    // px and ms (`setMoveRange` 0x1f16ff0, `setSwipeTime` 0x1f17030).
    layout::LayoutPoint _downPoint{};
    bool _downActive     = false;
    float _downMaxTravel = 0.0f;
    double _downTimeMs   = 0.0;
    // The box the DOWN walk took (csv/section/code-registered target), in LAYOUT space, for the slide-off test
    // in `handlePointerMove` -- `_rects` does not carry targets.
    layout::LayoutRect _heldRect;
    // The `cfg.onPointer` rule's claim for the press that is open (see the callback's doc).
    bool _ruleClaimed = false;
    std::set<std::string> _deferredPending;  // cfg.deferred rows built hidden, not yet revealed
    // TOUCH BOXES: rows named `*_touch_*area`, carrying no art, dispatched to `cfg.onActivate` instead of
    // being inert. The client's set is rows like `header_touch_rank_area` / `home_unit_explore_touch_area`,
    // hit-tested with `BaseScene::isTouchObject` and dispatched BY TAG -- minus code-named buttons.
    std::set<std::string> _touchBoxes;
    // Rows a screen has hidden at runtime (`setRowVisible`). Kept as a set rather than by rewriting `_hit`, so
    // the touch walk's container is never restructured from inside an `onActivate` handler. This is the
    // APPLIED visibility, derived -- never the value a caller asked for (that is `_rowVisIntent`).
    std::set<std::string> _rowHidden;
    // Rows `cfg.hidden` removes at LOAD. They are never built, so the M2 axis' gears for them (every class
    // page has one) must not report "row not built" -- that is the configured outcome, not a finding.
    std::set<std::string> _loadHidden;
    // A row's visibility is the AND of two INDEPENDENT things -- the Visibility gear's value, and whether a
    // Frame gear gave it art. Keeping them apart makes the two gears' ORDER irrelevant (`setRowFrame` used to
    // hide and never undo, so `blank` -> a page hid it). `_rowVisIntent`/`_frameHidden` -> `applyRowVisibility`.
    std::map<std::string, bool> _rowVisIntent;
    std::set<std::string> _frameHidden;
    std::vector<ax::Node*> _deferredNodes;          // their hidden nodes (incl. a label's shadow copy)
    ax::Sprite* _checkbox               = nullptr;  // row 'checkbox_off' -> toggles to 'checkbox_on'
    ax::Label* _buyLabel                = nullptr;  // row 'buy'          -> toggles its text
    bool _checkboxOn                    = false;
    bool _bought                        = false;
    bool _inputEnabled                  = true;
    ax::EventListener* _pointerListener = nullptr;
    UiInputSurface* _inputSurface       = nullptr;
    bool _inputSurfaceRegistered        = false;
    int _inputSurfacePriority           = 0;
};
