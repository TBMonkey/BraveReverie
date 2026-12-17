// BattleItemMenu - the battle's item menu: one panel per bag row, drawn from the client's own layout CSV,
// with the same per-entry build loop and return-button pair as its sibling BattleAbilityMenu.
// Its own module because it alone reads the bag fixture, the item master and the icon master; the bag is a
// FIXTURE (S-1, tools/host/item_bag.txt) and the item master the held copy of server data.
// The text/label rules and the face are ClientText.h's; the version-aware item-pack search is HostData.h's;
// the layout loader is UiScene.h's. NOT modelled: the bag stands in for the client's item list, and no row's
// state is drawn (the panel is on/off only). OURS: the 80 px return-swipe threshold.

#include "BattleItemMenu.h"
#include "core/Log.h"
#include "core/UiPlacement.h"      // layout:: placement helpers (the single y-flip boundary)
#include "res/ResourceProvider.h"  // `res::path`: a logical path resolved through the packs

#include "ClientText.h"  // the client's text metrics, supersampling and the face
#include "HostData.h"    // resolveItemFile: the version-aware item-pack search, one home
#include "UiScene.h"

#include <cstdio>
#include <cmath>
#include <fstream>
#include <iterator>
#include <vector>

namespace
{
// The client's own layout, and the two constants its empty-state draw uses (see the header).
constexpr const char* kItemMenuCsv = "cpk_extract/apk/layout/layout/battle/layout_battle_item_menu.csv";
// FACE: the platform sans the client's drawn labels use (`ClientText::defaultFontPath()`, measured on the live client;
// the header's font global comes from the same locale getter). `PROBE_FONT` overrides it for an A/B.
const std::string& fontPath()
{
    return ClientText::defaultFontPath();
}

// `GraphicUtils::drawString(27, TEXT, cx, cy - 14, Color3B(255,255,255), 5, 28, 0, 1)` -- the empty state's
// own numbers (0x2028d08..0x2028d68).
constexpr float kEmptyDy   = -14.0f;
constexpr int kEmptySize   = 28;
constexpr int kEmptyAlign  = 5;  // our recovered 3x3 enum: 5 = both centres (see UiScene.h's LabelSpec)
constexpr int kSlideMs     = 100;
constexpr const char* kCue = "se_menu_reel_slide_1";

// The string comes from the TEXT TABLE (`GameScene::getText`); we read the DECODED `UNKNOWN_0ThfQQWd.ndjson`
// (`text_en.csv` is all Japanese; the runtime copy is an encrypted `localized_texts/en/*.dat`). A miss shows the key.
constexpr const char* kTextNdjson = "text_decoded/UNKNOWN_0ThfQQWd.ndjson";  // logical: `res::path` at the open

std::string textLookup(const char* key)
{
    const std::string path = res::path(kTextNdjson);
    std::ifstream f(path);
    if (!f)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("ITEMMENU: text table %s is unreadable -- the label shows the key", path.c_str()),
                   {{"logical", path}, {"kind", "file"}});
        return key;
    }
    const std::string want = std::string("\"key\": \"") + key + "\"";
    std::string line;
    while (std::getline(f, line))
    {
        if (line.find(want) == std::string::npos)
            continue;
        const auto v = line.find("\"v\"");
        const auto q = (v == std::string::npos) ? std::string::npos : line.find('"', line.find('[', v) + 1);
        if (q == std::string::npos)
            break;
        std::string out;
        for (std::size_t i = q + 1; i < line.size(); ++i)
        {
            if (line[i] == '\\' && i + 1 < line.size())
            {
                out.push_back(line[++i]);
                continue;
            }
            if (line[i] == '"')
                break;
            out.push_back(line[i]);
        }
        return out;
    }
    printf("ITEMMENU: text key '%s' not in %s -- the label shows the key\n", key, path.c_str());
    return key;
}

// One row's rect from the client's layout CSV: `x,y,w,h,flags,name,frame,`, as a top-left LAYOUT rect (y-down);
// the empty state's `ay` fraction needs the ROW's height, so reading it keeps the -14 px exact for any bucket.
bool csvRowRect(const char* rowName, layout::LayoutRect& out)
{
    std::ifstream f(res::path(kItemMenuCsv));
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
        out = layout::LayoutRect{(float)std::atof(field[0].c_str()), (float)std::atof(field[1].c_str()),
                                 (float)std::atof(field[2].c_str()), (float)std::atof(field[3].c_str())};
        return true;
    }
    return false;
}

// The item MASTER for the display name: the client's own is server data (`ItemMstList`); the copy we hold is
// `ffbe_data/gl/item.json`, the global (EN) tree keyed by item id - a real read, not a table we typed.
constexpr const char* kItemMaster = "ffbe_data/gl/item.json";  // logical

std::string itemName(const std::string& id)
{
    std::ifstream f(res::path(kItemMaster));
    if (!f)
        return id;
    std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    const std::string key = "\"" + id + "\"";
    const auto k          = s.find(key);
    if (k == std::string::npos)
        return id;
    const auto n = s.find("\"name\"", k);
    if (n == std::string::npos)
        return id;
    const auto q = s.find('"', s.find(':', n) + 1);
    const auto e = (q == std::string::npos) ? std::string::npos : s.find('"', q + 1);
    return (q == std::string::npos || e == std::string::npos) ? id : s.substr(q + 1, e - q - 1);
}

// The ICON takes TWO masters, not the item id: `getIcon` 0x1b40588 (PLT 0x136aa50) -> `IconMstList::getFileName(id)`
// then a texture load; `F_ICON_MST.ndjson` id -> filename: 101000100 is `item_1000.png`, not `item_101000100.png`.
constexpr const char* kIconMaster = "mst_decoded/F_ICON_MST.ndjson";  // logical

// `kIconMaster` filename for an icon id ("" when the id is not in the table or the file is absent); the pack list
// now lives in `resolveItemFile` (`HostData`), ONE home for the version-aware search (three packs here, one there).
std::string iconFileName(const std::string& iconId)
{
    std::ifstream f(res::path(kIconMaster));
    if (!f)
        return std::string();
    const std::string want = "\"0HUPxDf1\":\"" + iconId + "\"";
    std::string line;
    while (std::getline(f, line))
    {
        if (line.find(want) == std::string::npos)
            continue;
        const auto k = line.find("\"qtkvrS60\"");
        const auto q = (k == std::string::npos) ? std::string::npos : line.find('"', line.find(':', k) + 1);
        const auto e = (q == std::string::npos) ? std::string::npos : line.find('"', q + 1);
        return (q == std::string::npos || e == std::string::npos) ? std::string() : line.substr(q + 1, e - q - 1);
    }
    return std::string();
}

std::string itemIcon(const std::string& id)
{
    const std::string fileName = iconFileName(id);
    if (fileName.empty())
        return std::string();
    return resolveItemFile(fileName);  // every item pack, newest vintage first (HostData.h)
}
}  // namespace

BattleItemMenu* BattleItemMenu::create(float designW, const std::vector<BattleItemInput>& bag)
{
    auto* p = new (std::nothrow) BattleItemMenu();
    if (p && p->build(designW, bag))
    {
        p->autorelease();
        return p;
    }
    delete p;
    return nullptr;
}

bool BattleItemMenu::build(float designW, const std::vector<BattleItemInput>& bag)
{
    if (!Node::init())
        return false;
    _w = designW;

    UiLayoutConfig cfg;
    cfg.tag       = "ITEMMENU";
    cfg.csvs      = {res::path(kItemMenuCsv)};
    cfg.fontPath  = fontPath();
    cfg.designH   = 960.0f;  // the 640x960 family this layout is authored in, like `layout_battle_common`
    cfg.assetDirs = {
        res::dir("cpk_extract/en/resources/Ver162_resources_tutorial/image/battle") + "/",
        res::dir("cpk_extract/common_lang/resources/Ver273_resources_common/image/battle") + "/",
        res::dir("cpk_extract/en/resources/Ver202_resources/image/battle") + "/",
        // The row panels are NOT in the battle atlases: `button_item1.png` / `_2` / `_off` are frames of the UI common
        // atlas (`apk/common/image/ui/common/common.plist`, 1,493 keys) - one family for both menus.
        res::dir("cpk_extract/apk/common/image/ui/common") + "/",
    };
    cfg.atlases = {{"battle.plist", "battle.png"},           {"battle_ext2.plist", "battle_ext2.png"},
                   {"battle_buff.plist", "battle_buff.png"}, {"common.plist", "common.png"},
                   {"common2.plist", "common2.png"},         {"common3.plist", "common3.png"}};

    // The per-entry TEMPLATES: the client creates one panel + icon + name + text per item, from these rows as
    // position sources, so with no items they must not be drawn (nor turned into placeholder labels).
    cfg.hidden = {"item_menu_panel1", "item_menu_panel2", "item_menu_panel3",    "item_menu_panel4",
                  "item_menu_panel5", "item_menu_panel6", "item_icon",           "item_name",
                  "item_text",        "item_num",         "item_menu_touch_area"};

    // The empty state at the scroll area's rect (client reference point + align 5); `ay` is a fraction of the row's
    // height, so -14 px scales with the layout; `forceLabel`, because the client draws it in code (`drawString`).
    cfg.forceLabel.push_back("item_menu_scrl_area");
    const std::string nothing        = textLookup("ITEM_NOTHING");
    cfg.texts["item_menu_scrl_area"] = nothing;
    layout::LayoutRect area;
    if (csvRowRect("item_menu_scrl_area", area) && area.h > 0.0f)
    {
        UiLayoutConfig::LabelSpec spec;
        spec.ax          = 0.5f;
        spec.ay          = 0.5f + kEmptyDy / area.h;  // the client's -14 px up, as a layout fraction
        spec.align       = kEmptyAlign;
        spec.hasFontSize = true;
        spec.pointSize   = kEmptySize;
        spec.hasColor    = true;
        spec.r = spec.g = spec.b              = 255;  // Color3B(255,255,255)
        cfg.labelSpecs["item_menu_scrl_area"] = spec;
        printf(
            "ITEMMENU: empty state '%s' in the scroll area (%.0fx%.0f): size %d, white, align %d, ay=%.4f "
            "(the client's -14 px)\n",
            nothing.c_str(), area.w, area.h, kEmptySize, kEmptyAlign, spec.ay);
    }
    else
        printf("ITEMMENU: 'item_menu_scrl_area' is not in %s -- the empty state has no home\n", kItemMenuCsv);

    // The return button (`item_menu_return`): the walk finds it by row (`isTouchRect`), but it must be DECLARED a
    // button or the walk treats it as inert art (a click reported `nothing`); the pair is `battle_list_return_btn1/2`.
    cfg.buttons    = {{returnRow(), "battle_list_return_btn1.png", "battle_list_return_btn2.png"}};
    cfg.onActivate = [this](const std::string& row) {
        printf("ITEMMENU: %s activated\n", row.c_str());
        fflush(stdout);
        if (row == returnRow())
            close(nullptr);
    };

    // Return by swipe: layers are slide-enabled on open (`setSlideEnable(0x17,0x1e,1)`, `onSceneVisible`
    // 0x2012cfc/0x2012d10); the triple's rest is +W, so RIGHTWARD reverses it (80 px flick); leftward is refused.
    cfg.onPointer = [this](PointerPhase phase, float x, float) -> bool {
        static bool tracking         = false;
        static float fromX           = 0.0f;
        constexpr float kReturnSwipe = 80.0f;
        if (phase == PointerPhase::Down)
        {
            tracking = true;
            fromX    = x;
            return false;
        }
        if (!tracking)
            return false;
        const float dx = x - fromX;
        if (phase == PointerPhase::Move && std::fabs(dx) < kReturnSwipe)
            return false;
        tracking = false;
        if (!_open)
            return false;
        printf("ITEMMENU: return swipe %s (%.0f px) -> back to the party panel\n", dx < 0 ? "LEFT" : "RIGHT", dx);
        fflush(stdout);
        close(nullptr);
        return true;
    };

    _menu = UiScene::create(cfg);
    if (_menu == nullptr)
    {
        printf("ITEMMENU: UiScene::create failed for %s -- no item menu\n", kItemMenuCsv);
        return false;
    }

    addChild(_menu, 0);
    _returnNode = _menu->firstNode(returnRow());
    if (_returnNode != nullptr)
        _returnHomeX = _returnNode->getPositionX();
    else
        printf("ITEMMENU: return row '%s' has no node -- the button will slide with the panel\n", returnRow());

    // ---- the entries ----
    // `BattleItemMenuScene` 0x2028c18: one panel per item; `getPanelPos` 0x2029a1c = x+(w+4)*(i%2), y+h*(i/2).
    const auto& rows = bag;
    if (rows.empty())
    {
        printf("ITEMMENU: 0 entries -- the empty state stands (the client draws no panel at zero)\n");
        return true;
    }
    _menu->setRowVisible("item_menu_scrl_area", false);  // the empty state is for zero items only

    layout::LayoutRect panel1, iconRow, nameRow, numRow;
    if (!csvRowRect("item_menu_panel1", panel1) || !csvRowRect("item_icon", iconRow) ||
        !csvRowRect("item_name", nameRow) || !csvRowRect("item_num", numRow))
    {
        printf("ITEMMENU: the layout is missing a template row -- no entries\n");
        return true;
    }
    // CSV rows are top-left LAYOUT rects (y-down) in the menu's own 960 design frame; every position below is
    // computed in that space and placed through UiPlacement -- no y-up conversion at the call site.
    const layout::LayoutFrame f = _menu->frame();
    const layout::LayoutPoint p1(panel1.x, panel1.y);
    const layout::LayoutDelta dIcon{iconRow.x - panel1.x, iconRow.y - panel1.y};
    const layout::LayoutDelta dName{nameRow.x - panel1.x, nameRow.y - panel1.y};
    const layout::LayoutDelta dNum{numRow.x - panel1.x, numRow.y - panel1.y};

    int built = 0;
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        const float col = static_cast<float>(i % 2);
        const float row = static_cast<float>(i / 2);
        // The strip runs DOWN in layout space (y grows downward): col = i%2, row = i/2.
        const layout::LayoutPoint p(p1.x + (panel1.w + 4.0f) * col, p1.y + panel1.h * row);

        auto* panel =
            ax::Sprite::createWithSpriteFrameName(rows[i].count > 0 ? "button_item1.png" : "button_item_off.png");
        if (panel == nullptr)
        {
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("ITEMMENU: panel frame did not resolve -- entry %zu skipped", i),
                       {{"logical", rows[i].count > 0 ? "button_item1.png" : "button_item_off.png"},
                        {"kind", "sprite_frame"},
                        {"entry", std::to_string(i)}});
            continue;
        }
        layout::placeNode(panel, f, p, layout::drawnSize(panel), {0.0f, 0.0f});
        addChild(panel, 1);

        const std::string icon = itemIcon(std::to_string(rows[i].id));
        if (!icon.empty())
        {
            auto* art = ax::Sprite::create(icon);
            if (art)
            {
                // The client's placement (0x2028fa8..0x2029064): anchor (0.5, 0.5), the icon CENTRED on the icon
                // row's box at the template offset, no scaling (112x112 art in a 74x68 box).
                layout::placeNodeAnchor(art, f, {p.x + dIcon.dx + iconRow.w * 0.5f, p.y + dIcon.dy + iconRow.h * 0.5f},
                                        {0.5f, 0.5f});
                addChild(art, 2);
            }
        }
        else
            printf("ITEMMENU: entry %zu (%d) has NO icon in the corpus -- panel drawn bare\n", i, rows[i].id);

        // The name: `createStringLabelList` 0x2029170 passes align 4 (v-centre) and size 0x12 = 18; supersampled
        // rasterisation + line metrics as on the ability menu; `adjustFontSize` here is NOT measured, so 18 stands.
        const std::string nm = itemName(std::to_string(rows[i].id));
        const float nameSize = 18.0f;
        auto* name           = ax::Label::createWithTTF(nm, fontPath(), ClientText::rasterSize(nameSize));
        if (name)
        {
            ClientText::applyTo(name, fontPath(), ClientText::rasterSize(nameSize), /*wordWrap=*/false);
            name->setScale(ClientText::designScale());
            layout::placeNodeAnchor(name, f, {p.x + dName.dx, p.y + dName.dy + nameRow.h * 0.5f}, {0.0f, 0.5f});
            addChild(name, 3);
        }
        // The count: `GraphicUtils::drawString(0x1b, "x " + N, ...)` at 0x2029260/0x2029280 with size 0x10 = 16,
        // drawn in the `item_num` box -- the text is "x N" WITH A SPACE, and 16 px, not the 18 this host used.
        const float countSize = 16.0f;
        auto* count           = ax::Label::createWithTTF("x " + std::to_string(rows[i].count), fontPath(),
                                                         ClientText::rasterSize(countSize));
        if (count)
        {
            ClientText::applyTo(count, fontPath(), ClientText::rasterSize(countSize), /*wordWrap=*/false);
            count->setScale(ClientText::designScale());
            layout::placeNodeAnchor(count, f, {p.x + dNum.dx + numRow.w * 0.5f, p.y + dNum.dy + numRow.h * 0.5f},
                                    {0.5f, 0.5f});
            addChild(count, 3);
        }
        ++built;
        printf("ITEMMENU: entry %zu '%s' x%d panel=(%.0f,%.0f) icon=%s\n", i, nm.c_str(), rows[i].count, p.x, p.y,
               icon.empty() ? "(missing)" : icon.c_str());
    }
    printf("ITEMMENU: %d entr(y/ies) built from the bag fixture (the strip runs DOWN: col = i%%2, row = i/2)\n", built);
    fflush(stdout);
    setPositionX(_w);  // the client's closed state: one screen width to the right
    setVisible(false);
    printf("ITEMMENU: built from %s -- closed at x=%.0f (the client's slide layers move by -screenWidth)\n",
           kItemMenuCsv, _w);
    return true;
}

// The return button slides ASYMMETRICALLY: `slideInUnitInfo` 0x1b43bf8 no-ops with layer 0x1e at 0 (it APPEARS);
// `slideOutUnitInfo` 0x1b43b44 moves it +screenWidth; the root's +w IS the slide-off, so open counter-moves `home - w`.
void BattleItemMenu::slideReturnButton(float sign)
{
    if (_returnNode == nullptr)
        return;
    const float t = kSlideMs / 1000.0f;
    _returnNode->stopAllActions();  // a fast open->close must not stack moves
    if (sign > 0.0f)
    {
        // This menu's root rests on the RIGHT and travels `+w -> 0`, so holding the button still means
        // counter-moving it the other way: local `home - w -> home`.
        _returnNode->setPositionX(_returnHomeX - _w);
        _returnNode->runAction(ax::MoveBy::create(t, ax::Vec2(+_w, 0.0f)));
        printf(
            "ITEMMENU: return button APPEARS at its place (client: slideInUnitInfo no-ops when the layer "
            "is already at 0) -- local %.0f -> %.0f over %.1f s\n",
            _returnNode->getPositionX(), _returnHomeX, t);
    }
    else
    {
        _returnNode->setPositionX(_returnHomeX);
        _returnNode->runAction(ax::MoveBy::create(t, ax::Vec2(+2.0f * _w, 0.0f)));
        // CLOSE: nothing local to do -- the root's own `+w` IS the button's slide-off to the right.
        _returnNode->setPositionX(_returnHomeX);
    }
}

void BattleItemMenu::open(const std::function<void()>& onOpened)
{
    if (_open)
        return;
    _open = true;
    setVisible(true);
    slideReturnButton(+1.0f);
    // `slideMenuLayerLeft`: `Sequence(MoveBy(0.1 s, (-screenWidth, 0)))` -- no easing, then the slide SE.
    runAction(ax::Sequence::create(ax::MoveBy::create(kSlideMs / 1000.0f, ax::Vec2(-_w, 0.0f)),
                                   ax::CallFunc::create([onOpened]() {
        if (onOpened)
            onOpened();
    }),
                                   nullptr));
    printf("ITEMMENU: slide IN -- MoveBy(%.1f s, (-%.0f,0)) + %s\n", kSlideMs / 1000.0f, _w, kCue);
    fflush(stdout);
    playRecoveredSe("item menu", kCue, "BattleUtils::slideInItemMenuLayer 0x1b43948 -> slideMenuLayerLeft 0x1b42f30");
}

void BattleItemMenu::close(const std::function<void()>& onClosed)
{
    if (!_open)
        return;
    _open = false;
    slideReturnButton(-1.0f);
    runAction(ax::Sequence::create(ax::MoveBy::create(kSlideMs / 1000.0f, ax::Vec2(_w, 0.0f)),
                                   ax::CallFunc::create([this, onClosed]() {
        setVisible(false);
        if (onClosed)
            onClosed();
        else if (_onClosed)
            _onClosed();
    }),
                                   nullptr));
    printf("ITEMMENU: slide OUT -- MoveBy(%.1f s, (+%.0f,0)) + %s\n", kSlideMs / 1000.0f, _w, kCue);
    fflush(stdout);
    playRecoveredSe("item menu", kCue,
                    "BattleUtils::slideInItemMenuLayer 0x1b43948 -> slideMenuLayerRight 0x1b4344c (close)");
}
