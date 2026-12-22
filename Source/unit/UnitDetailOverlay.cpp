// UnitDetailOverlay.cpp -- the overlay's pages, formatting and interaction. Geometry rules name the client
// address they mirror; the data is `unitDetailStatusBreakdown(view)` read once at attach -- no UI arithmetic.

#include "unit/UnitDetailOverlay.h"

#include "battle/BattleDamageDisplay.h"  // fontPath -- FONT_RESOURCE_PATH dispatch (ids 0/1/2/6/46)
#include "battle/BattlePassives.h"       // the More predicate's passive reads
#include "core/BitmapNumber.h"
#include "core/ClientText.h"
#include "core/Log.h"
#include "core/Resolution.h"
#include "core/Ss5Runtime.h"
#include "core/UiPlacement.h"
#include "res/ResourceProvider.h"
#include "unit/UnitView.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace
{
const char* const kStatSuffix[6] = {"hp", "mp", "atk", "def", "mag", "min"};
const int kMoreProcs[9]          = {17, 64, 21, 68, 31, 33, 22, 54, 77};

std::string absStr(long long v)
{
    return std::to_string(v < 0 ? -v : v);
}

// setLayoutStatusValue 0x25e5e84: font 46 when value >= 1 && rateUp, else 1 when >= 0, else 2.
int fontOfValue(long long value, bool rateUp)
{
    if (value >= 1 && rateUp)
        return 46;
    return value >= 0 ? 1 : 2;
}

// setLayoutStatusPer 0x25e5b6c: font 46 when cap >= 1 && per == cap, 2 when cap > 0 && per > cap, else 1.
int fontOfPer(int per, int cap)
{
    if (cap >= 1 && per == cap)
        return 46;
    if (cap > 0 && per > cap)
        return 2;
    return 1;
}

// The arrow frame for `value` (null = no arrow): uplimit when rate-up, else up/down by sign.
const char* arrowFrameFor(long long value, bool rateUp)
{
    if (value == 0)
        return nullptr;
    if (value >= 1 && rateUp)
        return "unit_status_uplimit_mini.png";
    return value >= 0 ? "unit_status_up_mini.png" : "unit_status_down_mini.png";
}

// One bitmap number at the row rect: MIDDLE_RIGHT (right edge) or MIDDLE_LEFT (row x), the row's own mid.
void placeNumber(UiScene* scene,
                 const std::string& row,
                 const std::string& text,
                 const std::optional<layout::LayoutRect>& rr,
                 bool right)
{
    auto* n = dynamic_cast<BitmapNumber*>(scene->firstNode(row));
    if (n == nullptr || !rr.has_value())
        return;
    const float mid = rr->y + rr->h * 0.5f;
    n->setString(text);
    layout::placeNodeAnchor(n, scene->frame(), {right ? rr->x + rr->w : rr->x, mid},
                            right ? ax::Vec2(1.0f, 0.5f) : ax::Vec2(0.0f, 0.5f));
}

// A code-built bitmap number (the client creates these rows in code, not from the CSV's frame column).
ax::Node* placeCodeNumber(UiScene* scene, const std::string& text, int font, float x, float mid, bool right)
{
    const std::string fnt = BattleDamageDisplay::fontPath(font);
    if (fnt.empty())
        return nullptr;
    auto* n = BitmapNumber::create(fnt, text);
    if (n == nullptr)
        return nullptr;
    layout::placeNodeAnchor(n, scene->frame(), {x, mid}, right ? ax::Vec2(1.0f, 0.5f) : ax::Vec2(0.0f, 0.5f));
    n->setLocalZOrder(50);
    scene->addChild(n, 50);
    return n;
}

// The value's arrow sprite at the row's right edge, vertically centred (natural size, never stretched).
ax::Node* placeArrow(UiScene* scene, long long value, bool rateUp, const std::optional<layout::LayoutRect>& rr)
{
    const char* frame = arrowFrameFor(value, rateUp);
    if (frame == nullptr || !rr.has_value())
        return nullptr;
    auto* s = ax::Sprite::createWithSpriteFrameName(frame);
    if (s == nullptr)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("UNITDETAIL: %s UNRESOLVED - overlay arrow not drawn", frame),
                   {{"logical", frame}, {"kind", "sprite_frame"}});
        return nullptr;
    }
    layout::placeNodeAnchor(s, scene->frame(), {rr->x + rr->w, rr->y + rr->h * 0.5f}, ax::Vec2(0.0f, 0.5f));
    s->setLocalZOrder(50);
    scene->addChild(s, 50);
    return s;
}

// One passive column cell: "<per>%" at the limit row's x, "/<cap>%" at its right edge, the value + arrow
// at the total row's right edge (setLayoutStatusPer 0x25e5b6c + setLayoutStatusValue 0x25e5e84).
void passiveColumn(UiScene* scene,
                   const layout::LayoutRect& numRow,
                   const layout::LayoutRect& totRow,
                   float mid,
                   int cap,
                   int per,
                   long long value,
                   bool rateUp,
                   std::vector<ax::Node*>& out)
{
    auto keep = [&out](ax::Node* n) {
        if (n != nullptr)
            out.push_back(n);
    };
    keep(placeCodeNumber(scene, std::to_string(per) + "%", fontOfPer(per, cap), numRow.x, mid, true));
    if (cap > 0)
        keep(placeCodeNumber(scene, "/" + std::to_string(cap) + "%", 0, numRow.x + numRow.w, mid, false));
    keep(placeCodeNumber(scene, absStr(value), fontOfValue(value, rateUp), totRow.x + totRow.w, mid, true));
    keep(placeArrow(scene, value, rateUp, totRow));
}
}  // namespace

UnitDetailOverlay* UnitDetailOverlay::create(const UnitView& view, const std::string& tag)
{
    auto* o = new (std::nothrow) UnitDetailOverlay(view, tag);
    if (o != nullptr)
        o->autorelease();
    return o;
}

UnitDetailOverlay::UnitDetailOverlay(const UnitView& view, std::string tag) : _view(view), _tag(std::move(tag))
{
    _bd = unitDetailStatusBreakdown(_view);
    // More predicate (contract): hasBothHand(false/true) || hasTrueDualWield || hasEnfeeblement ||
    // hasKillerDamage || hasPassive({17,64,21,68,31,33,22,54,77}); hasBothHand 0x1dca2e8 reads lists 13/70/10003.
    BattleUnitPassiveList passives;
    buildUnitPassiveList(_view, passives);
    auto hasBothHand = [&passives](bool isTrue) {
        for (const int list : {13, 70})
            for (const BattlePassiveParam* p : passives.getList(list))
            {
                const int flag = p->param(2);
                if (isTrue ? (flag == 1 || flag == 2) : flag == 0)
                    return true;
            }
        for (const BattlePassiveParam* p : passives.getList(10003))
            if (isTrue ? p->param(6) == 1 : p->param(6) == 0)
                return true;
        return false;
    };
    bool more = hasBothHand(false) || hasBothHand(true) || passives.exist(69);  // hasTrueDualWield 0x1dca374
    for (const int id : kMoreProcs)
        if (passives.exist(id))
            more = true;
    // hasEnfeeblement/hasKillerDamage: no recovered host read -- a named gap, false, said so.
    static bool gapLogged = false;
    if (!gapLogged)
    {
        gapLogged = true;
        printf(
            "UNITDETAIL: component gap: hasEnfeeblement/hasKillerDamage are not modelled -- the More "
            "predicate evaluates the modelled terms only\n");
    }
    _moreEnabled = more;
    scheduleUpdate();
}

const char* UnitDetailOverlay::pageName(Page p)
{
    return p == Page::Detail ? "detail" : "passive";
}

void UnitDetailOverlay::attach(UiScene* base, const std::string& initial)
{
    _base = base;
    base->addChild(this, 100);  // the overlay layer sits above every base row
    // loadFiles 0x25d5010 anchors both overlay CSVs at the base layout's `unit_detail_equip_resist_offset`
    // row (640x1136: y=215), below the page header's back button / green banner.
    if (const auto ar = base->resolveRowRect("unit_detail_equip_resist_offset", {}); ar.has_value())
    {
        _anchorY     = ar->y;
        _anchorValid = true;
        printf("%s: overlay anchor 'unit_detail_equip_resist_offset' at (%.0f,%.0f)\n", _tag.c_str(), ar->x, ar->y);
    }
    else
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("%s: overlay anchor 'unit_detail_equip_resist_offset' unresolved", _tag.c_str()),
                   {{"logical", "unit_detail_equip_resist_offset"}, {"kind", "csv_row"}});
    }
    // The flick rect: the base page's deferred flick-area row (rect registered, row invisible).
    if (const auto fr = base->resolveRowRect("unit_detail_flick_area", {}); fr.has_value())
        _flickRect = *fr;
    // The switch row toggles in both states (base+0x12); the ok SE is the client's playOkSe(true).
    if (const auto sr = base->resolveRowRect("unit_status_switch", {}); sr.has_value())
    {
        base->addTouchTarget("unit_status_switch", *sr);
        base->setRowSe("unit_status_switch", "se_system_common_ok_1");
    }
    base->setRowSe("unitdetail_arrow_r", "se_system_common_ok_1");
    base->setRowSe("unitdetail_arrow_l", "se_system_common_ok_1");
    base->setRowSe("unitdetail_more", "se_system_common_ok_1");
    if (initial == "detail")
        open(Page::Detail);
    else if (initial == "passive")
        open(Page::Passive);
}

void UnitDetailOverlay::open(Page p)
{
    _open = true;
    _page = p;
    setVisible(true);
    if (_scene == nullptr)
        buildScene();
    if (_scene == nullptr)
        return;  // the build FAILED line is the report; the overlay stays invisible
    applyPageRows();
    spawnArrowClip();
    // Arrow + More targets ride the open state; the rows are deferred anchors, so the walk consumes
    // code-named targets (the client's tags base+0x43/0x42/0x14).
    if (!_clipTargetsRegistered)
    {
        if (const auto rr = _scene->resolveRowRect("unit_status_detail_passive_arrow_r", {}); rr.has_value())
            _base->addTouchTarget("unitdetail_arrow_r", *rr);
        if (const auto lr = _scene->resolveRowRect("unit_status_detail_passive_arrow_l", {}); lr.has_value())
            _base->addTouchTarget("unitdetail_arrow_l", *lr);
        if (_moreEnabled)
            if (const auto mr = _scene->resolveRowRect("unit_status_detail_more_btn_off", {}); mr.has_value())
                _base->addTouchTarget("unitdetail_more", *mr);
        _clipTargetsRegistered = true;
    }
    printf("%s: overlay open page=%s\n", _tag.c_str(), pageName(p));
    fflush(stdout);
}

void UnitDetailOverlay::close()
{
    _open = false;
    setVisible(false);  // the client clears the overlay layer; hiding is the same observable result
    printf("%s: overlay close\n", _tag.c_str());
    fflush(stdout);
}

bool UnitDetailOverlay::goTo(Page p)
{
    if (!_open || _page == p)
        return false;
    _page = p;
    applyPageRows();
    spawnArrowClip();
    printf("%s: overlay page=%s\n", _tag.c_str(), pageName(p));
    fflush(stdout);
    return true;
}

bool UnitDetailOverlay::handleActivate(const std::string& row)
{
    if (row == "unit_status_switch")
    {
        if (_open)
            close();
        else
            open(Page::Detail);  // opening always defaults to the Detail page
        return true;
    }
    if (row == "unitdetail_arrow_r")
        return _open && _page == Page::Detail ? goTo(Page::Passive) : false;
    if (row == "unitdetail_arrow_l")
        return _open && _page == Page::Passive ? goTo(Page::Detail) : false;
    if (row == "unitdetail_more")
    {
        if (!_moreEnabled)
            return false;  // disabled consumes nothing
        // sgMoreDetailScene (0x260cf1c) is a separate family, out of scope: log the deferred route, never
        // build a fake screen.
        printf("%s: overlay more deferred (sgMoreDetailScene)\n", _tag.c_str());
        fflush(stdout);
        return true;
    }
    return false;
}

bool UnitDetailOverlay::onPointer(PointerPhase phase, float sceneX, float sceneY)
{
    if (_base == nullptr)
        return false;
    const layout::LayoutPoint p = layout::fromScenePoint({sceneX, sceneY}, _base->frame());
    if (phase == PointerPhase::Down)
    {
        // onFlick 0x25e8de4: open + down inside unit_detail_flick_area (the +0x828 guard is unmodelled).
        _flickDown  = _open && _flickRect.w > 0.0f && _flickRect.contains(p);
        _flickStart = p;
        _flickNow   = p;
        return _flickDown;  // claim the down so the move/up stream reaches the rule
    }
    if (!_flickDown)
        return false;
    if (phase == PointerPhase::Move)
    {
        _flickNow = p;
        return false;
    }
    // Up: a horizontal flick past the client's tap distance (TAP_DISTANCE 10.0) toggles the pages, no SE.
    const bool flick = std::fabs(_flickNow.x - _flickStart.x) > 10.0f;
    _flickDown       = false;
    if (flick)
        goTo(_page == Page::Detail ? Page::Passive : Page::Detail);
    return false;
}

void UnitDetailOverlay::rebuild()
{
    applyPageRows();
}

void UnitDetailOverlay::update(float dt)
{
    if (_clip != nullptr && _open)
        _clip->advance(dt);
}

void UnitDetailOverlay::buildScene()
{
    if (_scene != nullptr)
    {
        _clip.reset();
        _scene->removeFromParent();
        _scene = nullptr;
    }
    // The base UnitDetail page registered the unit image search paths globally; the overlay resolves its
    // atlases through those same FileUtils paths.
    UiLayoutConfig cfg;
    cfg.tag      = _tag;
    cfg.csvs     = {res::file("layout/unit", "layout_unit_detail_status_detail.csv"),
                    res::file("layout/unit", "layout_unit_detail_passive_detail.csv")};
    cfg.fontPath = ClientText::defaultFontPath();
    // unit_full LAST: its Ver172 frames win the duplicates (unit_unitdetailbg.png ships in ext2 too).
    cfg.atlases       = {{"unit_ext2.plist", "unit_ext2.png"},
                         {"unit_ext3.plist", "unit_ext3.png"},
                         {"common.plist", "common.png"},
                         {"unit_full.plist", "unit_full.png"}};
    cfg.designH       = probeResH();
    cfg.layoutYOffset = _anchorValid ? _anchorY : 0.0f;  // client section anchor (loadFiles 0x25d5010)
    cfg.interactive   = false;                           // the base page owns the pointer walk

    // Row usage: draw ONLY the contract's rows; the rest are hidden (more_btn_on follows the base page's
    // precedent -- the client swaps the button's frame, it never shows a second row).
    for (const char* s : kStatSuffix)
        for (const char* c : {"ability_num", "both_hand", "dual_hand", "equip", "friend", "ex_arrow", "esper_arrow",
                              "friend_arrow", "visions_arrow"})
            cfg.hidden.push_back(std::string("unit_status_detail_") + s + "_" + c);
    cfg.hidden.insert(cfg.hidden.end(), {"unit_status_detail_origin_title", "unit_status_detail_ability_title",
                                         "unit_status_detail_equip_ability_title", "unit_status_detail_friend_title",
                                         "unit_status_detail_detail_icon", "unit_status_detail_more_btn_on",
                                         "unit_passive_detail_more_btn_off", "unit_passive_detail_more_label"});
    for (const char* s : kStatSuffix)
    {
        cfg.hidden.push_back(std::string("unit_passive_detail_") + s + "_label");
        for (const char* c : {"stat_limit_max", "td_limit_max", "stat_arrow", "td_arrow"})
            cfg.hidden.push_back(std::string("unit_status_detail_") + s + "_" + c);
    }
    // The HP stat/td total + limit rows are geometry prototypes; every other per-stat stat/td row is hidden.
    // MP stat_limit_num is the pitch prototype and must build first (resolveRowRect, then hide its node).
    for (const char* s : {"mp", "atk", "def", "mag", "min"})
    {
        cfg.hidden.push_back(std::string("unit_status_detail_") + s + "_stat_total");
        cfg.hidden.push_back(std::string("unit_status_detail_") + s + "_td_total");
        if (std::string(s) != "mp")
            cfg.hidden.push_back(std::string("unit_status_detail_") + s + "_stat_limit_num");
        cfg.hidden.push_back(std::string("unit_status_detail_") + s + "_td_limit_num");
    }
    // Overlay backgrounds are backdrops: behind the labels/titles (both CSVs share one UiScene and load order
    // would otherwise paint passivebg over the status_detail label rows).
    cfg.zRows["unit_detail_statusbg"]  = -1;
    cfg.zRows["unit_detail_passivebg"] = -1;
    // The arrow rows are anchors only: the SS5 player replaces the static frame (deferred = rect, no draw).
    cfg.deferred = {"unit_status_detail_passive_arrow_r", "unit_status_detail_passive_arrow_l"};

    // Dynamic rows are bitmap numbers; the build-time font is the locked rule's pick for THIS state.
    const int leftCap = _view.master.nvType == 2 ? 600 : 400;
    for (int i = 0; i < 6; ++i)
    {
        const std::string s                                      = kStatSuffix[i];
        cfg.numberRows["unit_status_detail_" + s + "_total"]     = 6;
        cfg.numberRows["unit_status_detail_" + s + "_origin"]    = fontOfValue(_bd.origin[i], false);
        cfg.numberRows["unit_status_detail_" + s + "_ex"]        = fontOfValue(_bd.ex[i], _bd.rateUp[i]);
        cfg.numberRows["unit_status_detail_" + s + "_esper"]     = fontOfValue(_bd.esper[i], false);
        cfg.numberRows["unit_status_detail_" + s + "_visions"]   = fontOfValue(_bd.visions[i], false);
        cfg.numberRows["unit_status_detail_" + s + "_limit_num"] = 1;
        cfg.numberRows["unit_status_detail_" + s + "_limit_max"] = 0;
    }
    // The passive geometry prototypes: HP's four rows carry the locked fonts; the MP row only supplies the
    // 28 px pitch (its node is hidden after the build).
    cfg.numberRows["unit_status_detail_hp_stat_limit_num"] = fontOfPer(_bd.statPer[0], leftCap);
    cfg.numberRows["unit_status_detail_hp_stat_total"]     = fontOfValue(_bd.statValue[0], leftCap <= _bd.statPer[0]);
    cfg.numberRows["unit_status_detail_hp_td_limit_num"]   = fontOfPer(_bd.tdPer[0], 400);
    cfg.numberRows["unit_status_detail_hp_td_total"]       = fontOfValue(_bd.tdValue[0], _bd.tdPer[0] > 399);
    cfg.numberRows["unit_status_detail_mp_stat_limit_num"] = 1;

    _scene = UiScene::create(cfg);
    if (_scene == nullptr)
    {
        printf("%s: overlay page build FAILED (layouts %s)\n", _tag.c_str(), cfg.csvs[0].c_str());
        return;
    }
    addChild(_scene, 0);

    // Detail page: six columns MIDDLE_RIGHT at the row rects; limit_max MIDDLE_LEFT.
    for (int i = 0; i < 6; ++i)
    {
        const std::string s = kStatSuffix[i];
        const auto rowRect  = [&](const char* col) {
            return _scene->resolveRowRect("unit_status_detail_" + s + "_" + col, {});
        };
        const auto tot = rowRect("total");
        if (!tot.has_value())
            continue;
        placeNumber(_scene, "unit_status_detail_" + s + "_total", std::to_string(_bd.total[i]), tot, true);
        placeNumber(_scene, "unit_status_detail_" + s + "_origin", absStr(_bd.origin[i]), rowRect("origin"), true);
        placeNumber(_scene, "unit_status_detail_" + s + "_ex", absStr(_bd.ex[i]), rowRect("ex"), true);
        placeNumber(_scene, "unit_status_detail_" + s + "_esper", absStr(_bd.esper[i]), rowRect("esper"), true);
        placeNumber(_scene, "unit_status_detail_" + s + "_visions", absStr(_bd.visions[i]), rowRect("visions"), true);
        placeNumber(_scene, "unit_status_detail_" + s + "_limit_num", std::to_string(_bd.limitNum[i]),
                    rowRect("limit_num"), true);
        // limit_max: font 0 "/"+masterExt; "+delta" joins at the first label's width, font 46 when
        // delta >= master OverLimitMax (tuple slot 3), else 1.
        const auto lm = rowRect("limit_max");
        placeNumber(_scene, "unit_status_detail_" + s + "_limit_max", "/" + std::to_string(_bd.limitMaxBase[i]), lm,
                    false);
        if (_bd.overLimit[i] > 0 && lm.has_value())
            if (auto* first = dynamic_cast<BitmapNumber*>(_scene->firstNode("unit_status_detail_" + s + "_limit_max")))
            {
                const int overMax = statSlot(_view.master.stats[i], 3);
                if (auto* n = placeCodeNumber(_scene, "+" + std::to_string(_bd.overLimit[i]),
                                              _bd.overLimit[i] >= overMax ? 46 : 1, lm->x + first->textWidth(),
                                              lm->y + lm->h * 0.5f, false))
                    _detailNodes.push_back(n);
            }
        if (auto* n = placeArrow(_scene, _bd.ex[i], _bd.rateUp[i], rowRect("ex")))
            _detailNodes.push_back(n);
        if (auto* n = placeArrow(_scene, _bd.esper[i], false, rowRect("esper")))
            _detailNodes.push_back(n);
    }

    // Passive page: two columns over the HP geometry, 28 px pitch (the client's row pitch). The prototype
    // rows' own nodes are unused geometry: hide them (the code-built cells carry the text).
    const auto hpStatNum = _scene->resolveRowRect("unit_status_detail_hp_stat_limit_num", {});
    const auto hpStatTot = _scene->resolveRowRect("unit_status_detail_hp_stat_total", {});
    const auto hpTdNum   = _scene->resolveRowRect("unit_status_detail_hp_td_limit_num", {});
    const auto hpTdTot   = _scene->resolveRowRect("unit_status_detail_hp_td_total", {});
    const auto mpStatNum = _scene->resolveRowRect("unit_status_detail_mp_stat_limit_num", {});
    for (const char* r : {"unit_status_detail_hp_stat_limit_num", "unit_status_detail_hp_stat_total",
                          "unit_status_detail_hp_td_limit_num", "unit_status_detail_hp_td_total",
                          "unit_status_detail_mp_stat_limit_num"})
        _scene->setRowVisible(r, false);
    if (hpStatNum.has_value() && hpStatTot.has_value() && hpTdNum.has_value() && hpTdTot.has_value() &&
        mpStatNum.has_value())
    {
        const float pitch = mpStatNum->y - hpStatNum->y;
        int columns       = 0;
        for (int i = 0; i < 6; ++i)
        {
            const float midY = hpStatNum->y + pitch * (float)i + hpStatNum->h * 0.5f;
            passiveColumn(_scene, *hpStatNum, *hpStatTot, midY, leftCap, _bd.statPer[i], _bd.statValue[i],
                          leftCap <= _bd.statPer[i], _passiveNodes);
            passiveColumn(_scene, *hpTdNum, *hpTdTot, midY, 400, _bd.tdPer[i], _bd.tdValue[i], _bd.tdPer[i] > 399,
                          _passiveNodes);
            ++columns;
        }
        printf("%s: overlay passive columns=%d labels=6\n", _tag.c_str(), columns);
    }
    applyTitleSelection();
}

// The title the passive page shows: one of five rows, selected by checkEquipStatType 0x25e5aa0.
void UnitDetailOverlay::applyTitleSelection()
{
    const char* sel = "unit_status_detail_eqstats_title";
    switch (_bd.equipStatType)
    {
    case 2:
        sel = "unit_status_detail_dhtdh_title";
        break;
    case 0:
        sel = "unit_status_detail_dh_title";
        break;
    case 1:
        sel = "unit_status_detail_tdh_title";
        break;
    case 3:
        sel = "unit_status_detail_tdw_title";
        break;
    default:
        break;
    }
    for (const char* row :
         {"unit_status_detail_dh_title", "unit_status_detail_dhtdh_title", "unit_status_detail_tdh_title",
          "unit_status_detail_tdw_title", "unit_status_detail_eqstats_title"})
        _scene->setRowVisible(row, std::string(row) == sel);
}

void UnitDetailOverlay::applyPageRows()
{
    if (_scene == nullptr)
        return;
    // The client clears and rebuilds; the toggle is the same observable result -- no transition either way.
    const bool detail = _page == Page::Detail;
    auto toggle       = [this](const std::string& row, bool show) {
        if (_scene->firstNode(row) != nullptr)
            _scene->setRowVisible(row, show);
    };
    toggle("unit_detail_statusbg", detail);
    for (const char* s : kStatSuffix)
        toggle(std::string("unit_status_detail_") + s + "_label", true);
    for (const char* t : {"total", "equip", "esper", "visions", "limit"})
        toggle(std::string("unit_status_detail_") + t + "_title", detail);
    for (int i = 0; i < 6; ++i)
        for (const char* c : {"total", "origin", "ex", "esper", "visions", "limit_num", "limit_max"})
            toggle(std::string("unit_status_detail_") + kStatSuffix[i] + "_" + c, detail);
    toggle("unit_detail_passivebg", !detail);
    toggle("unit_status_detail_stat_title", !detail);
    for (const char* t : {"dh", "dhtdh", "tdh", "tdw", "eqstats"})
        toggle(std::string("unit_status_detail_") + t + "_title", !detail);
    toggle("unit_status_detail_more_btn_off", true);
    toggle("unit_status_detail_more_label", true);
    for (ax::Node* n : _detailNodes)
        n->setVisible(detail);
    for (ax::Node* n : _passiveNodes)
        n->setVisible(!detail);
    if (!detail)
        applyTitleSelection();
}

void UnitDetailOverlay::spawnArrowClip()
{
    _clip.reset();
    if (_scene == nullptr)
        return;
    // SS5 player at the arrow row (not the row's static frame): logical dir spritestudio/
    // loginbonus_st_animation; loop 0 = forever (the client's addPlayer argument is not recovered).
    const bool detail = _page == Page::Detail;
    const char* anime = detail ? "ins_arrowblue_r/anime" : "ins_arrowblue_l/anime";
    const char* row   = detail ? "unit_status_detail_passive_arrow_r" : "unit_status_detail_passive_arrow_l";
    const auto rr     = _scene->resolveRowRect(row, {});
    if (!rr.has_value())
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("%s: overlay arrow row '%s' unresolved -- no clip", _tag.c_str(), row),
                   {{"logical", row}, {"kind", "csv_row"}});
        return;
    }
    ax::RefPtr<ss5::Clip> clip(
        ss5::Clip::create("spritestudio/loginbonus_st_animation", "loginbonus_st_animation.ssbp", anime, 0));
    if (clip == nullptr)
        return;
    clip->node()->setPosition(layout::toScenePoint({rr->x + rr->w * 0.5f, rr->y + rr->h * 0.5f}, _scene->frame()));
    clip->node()->setLocalZOrder(60);
    _scene->addChild(clip->node(), 60);
    _clip = clip;
}