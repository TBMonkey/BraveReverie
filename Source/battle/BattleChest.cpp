// BattleChest.cpp -- see the header. Every literal here was read from `BattleItemTreasureBox::initItem`
// (0x1b325f8, artifact: docs/decompiled/BattleItemTreasureBox__initItem.c).

#include "BattleChest.h"

#include "core/Log.h"

#include <cstdio>
#include <map>
#include <string>

#include "HostData.h"

#include "MainScene.h"
#include "res/ResourceProvider.h"
#include "ss5/SS5Player.h"

namespace
{
// `initItem`'s literals, in its own order.
constexpr const char* kChestSs5  = "spritestudio/treasure_animation/treasure_animation.ssbp";
constexpr const char* kChestKey  = "treasure_animation";
constexpr const char* kOpenAnime = "battle_treasure/anime";
// `initItem` line 68: vcall +0x80 (setScale) with 0x3f333333 = 0.7f.

namespace
{
/** `F_ICON_MST` (`0HUPxDf1` -> `qtkvrS60`): the item id -> icon png name map. Read once. */
const std::map<int, std::string>& iconNames()
{
    static const std::map<int, std::string> m = [] {
        std::map<int, std::string> out;
        const std::string path = hostDir() + "/item_icons.tsv";
        FILE* f                = std::fopen(path.c_str(), "r");
        if (f == nullptr)
        {
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("CHEST: icon name map '%s' NOT FOUND -- icons cannot be named", path.c_str()),
                       {{"logical", path}, {"kind", "file"}});
            return out;
        }
        int id = 0;
        char name[128];
        while (std::fscanf(f, "%d\t%127s", &id, name) == 2)
            out.emplace(id, name);
        std::fclose(f);
        return out;
    }();
    return m;
}

/** The served SD path (verbatim names; the HD tier appends `_HD`). */
std::string iconPath(int itemId)
{
    const auto it = iconNames().find(itemId);
    if (it == iconNames().end())
        return std::string();
    return "common_lang/sd/item/Ver167_item1_common/" + it->second;
}
}  // namespace

constexpr float kChestScale = 0.7f;
}  // namespace

BattleChest* BattleChest::create(ax::Node* canvas)
{
    if (canvas == nullptr)
        return nullptr;
    // The resource must exist before `setData` -- the order `BattleActionIcons` uses, for the same reason (a
    // `setData` on an unregistered key dereferences a null set).
    static bool dataAdded = false;
    auto* resman          = ss::ResourceManager::getInstance();
    if (!dataAdded)
    {
        dataAdded                 = true;
        const std::string ss5Path = res::path(kChestSs5);
        // GUARD FIRST: `addDataWithKey` dereferences the parsed data at SS5Player.cpp:554 with no null check, so a
        // missing .ssbp is a SIGSEGV in vendored code -- exactly what the first live run hit.
        const bool exists = ax::FileUtils::getInstance()->isFileExist(ss5Path);
        if (!exists)
            printf("CHEST: SS5 '%s' is ABSENT (looked at '%s') -- the chest cannot render; no crash taken\n", kChestSs5,
                   ss5Path.c_str());
        else
        {
            resman->addDataWithKey(kChestKey, ss5Path, ss::ResourceManager::s_null);
            printf("CHEST: SS5 data '%s' <- %s : %s\n", kChestKey, ss5Path.c_str(),
                   resman->getData(kChestKey) ? "RESOLVED" : "UNRESOLVED");
        }
        if (!exists || resman->getData(kChestKey) == nullptr)
            return nullptr;
    }
    if (resman->getData(kChestKey) == nullptr)
        return nullptr;

    auto* chest    = new BattleChest();
    chest->_player = ss::Player::create(resman);
    if (chest->_player == nullptr)
    {
        printf("CHEST: SS5 player CREATE failed -- no chest will show\n");
        delete chest;
        return nullptr;
    }
    chest->_player->setData(kChestKey);
    chest->_player->setScale(kChestScale);
    chest->_player->setLocalZOrder(3);  // over the tiles (0) and the action icons (2): the kill's own effect
    chest->_player->setVisible(false);
    // `GameLayer::addChild(layer 2, z 0x4b0 = 1200, node)`: layer 2 is the actor layer, so the FIELD node -- on the
    // canvas z 3 hides behind `_uiLayer` (5) and z 1200 draws over the UI. `BattleLbCrystal` does the same.
    chest->_canvas = canvas;
    canvas->addChild(chest->_player, 1200);
    // NOTE: `getMaxFrame()` is only meaningful AFTER `play()` -- before it the anime is unresolved and reads 0,
    // which is what made the first diagnostic claim a key mismatch on a perfectly good name.
    printf("CHEST: built -- SS5 '%s', scale %.2f, hidden until a kill\n", kOpenAnime, kChestScale);
    return chest;
}

void BattleChest::buildIconRow(const ax::Vec2& boxPos)
{
    // `initItem` 0x1b327c4..0x1b328e8 + `getTreasureItemAction` 0x1b329dc: one sprite per drop, shared point
    // `(X, Y-28)`, anchor (0.5,0.5), scale 0.7, hidden until its delay elapses.
    if (_canvas == nullptr)
        return;
    for (ax::Node* i : _icons)  // one row per opening: a wave-2 kill must get its own icons
        i->removeFromParent();
    _icons.clear();
    const float scale = 0.7f;
    for (size_t i = 0; i < _drops.size(); ++i)
    {
        const std::string path = iconPath(_drops[i].itemId);
        ax::Sprite* icon       = path.empty() ? nullptr : ax::Sprite::create(res::path(path));
        if (icon == nullptr)
        {
            if (path.empty())
                logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                           logx::fmt("CHEST: icon for drop %d NOT FOUND (%s at '%s')", _drops[i].itemId,
                                     "no name in item_icons.tsv", path.c_str()),
                           {{"logical", std::to_string(_drops[i].itemId)}, {"kind", "master_row"}});
            else
                logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                           logx::fmt("CHEST: icon for drop %d NOT FOUND (%s at '%s')", _drops[i].itemId,
                                     "name resolved", path.c_str()),
                           {{"logical", std::to_string(_drops[i].itemId)}, {"kind", "item_icon"}, {"path", path}});
            continue;
        }
        icon->setAnchorPoint(ax::Vec2(0.5f, 0.5f));
        icon->setScale(scale);
        // `initItem`'s `Y - 28` is y-DOWN, and positions go through `convertPosition` 0x1e2c630 = (x, H - y):
        // the icon is 28 px ABOVE the chest node. Subtracting in y-up mirrored it, under the box.
        icon->setPosition(ax::Vec2(boxPos.x, boxPos.y + 28.0f));
        icon->setVisible(false);
        _canvas->addChild(icon, 1200);  // same layer and z as the box, as `initItem` does
        _icons.push_back(icon);

        // `r = getRandom(24,32)`, sign by index parity; delay `i*0.1 + 0.8`; the first hop is EaseIn(1.2).
        const float r  = 24.0f + static_cast<float>((i * 7919u + 13u) % 9u);
        const float sn = (i % 2 == 0) ? 1.0f : -1.0f;
        icon->runAction(
            ax::Sequence::create(ax::DelayTime::create(static_cast<float>(i) * 0.1f + 0.8f),
                                 ax::CallFunc::create([icon] { icon->setVisible(true); }),
                                 ax::EaseIn::create(ax::JumpBy::create(0.3f, ax::Vec2(sn * r, -16.0f), 32.0f, 1), 1.2f),
                                 ax::JumpBy::create(0.2f, ax::Vec2(sn * 8.0f, -8.0f), 8.0f, 1),
                                 ax::JumpBy::create(0.1f, ax::Vec2(sn * 4.0f, -4.0f), 4.0f, 1),
                                 ax::JumpBy::create(0.05f, ax::Vec2(sn * 2.0f, -2.0f), 2.0f, 1),
                                 ax::DelayTime::create(1.0f), ax::FadeOut::create(0.5f), nullptr));
    }
    std::printf("CHEST: icon row built -- %zu of %zu drop(s) resolved\n", _icons.size(), _drops.size());
}

void BattleChest::registerItem(const ax::Vec2& fieldPos, std::vector<battleloot::Drop> drops)
{
    _pos   = fieldPos;
    _drops = std::move(drops);
    // `BattleItem::init` 0x1b314e8: `+0x335 = 0`, then `initItem`; the ctor 0x1b31458 had set `+0x2f8 = 1`.
    _armed     = false;
    _playing   = false;
    _armAge    = 0;
    _playAge   = 0;
    _enable    = true;
    _iconsDone = false;
    if (_player != nullptr)
    {
        // `SS5PlayerList::addPlayer` 0x1ee6a54 PLAYS -- `Player::create` -> `setData` -> `Player::play`
        // (0x1ee6ab8), loop=1/start=0 -- so the box OPENS here and the icons follow at +0.8 s.
        _player->setPosition(fieldPos);
        _player->setVisible(true);
        _player->play(kOpenAnime, 1, 0);
    }
    buildIconRow(fieldPos);
    std::printf(
        "CHEST: item registered at (%.0f,%.0f) -- %zu drop(s), `+0x2f8` enable ON (the battle end counts it); "
        "the box OPENS here (`addPlayer` plays), icons at +0.8 s\n",
        fieldPos.x, fieldPos.y, _drops.size());
    std::fflush(stdout);
}

void BattleChest::tick()
{
    // `BattleItem::update` 0x1b320cc, branch for branch: the `+0x350` age arms `+0x335` at 0x79, the play check
    // fires `+0x334` (and `+0x34c = 0`), and the play age clears `+0x2f8` at 0x79.
    if (_armed)
    {
        if (_playing)
        {
            if (_playAge >= 0x79)
                setEnabled(false);
            ++_playAge;
        }
    }
    else
    {
        if (_armAge >= 0x79)
            _armed = true;
        ++_armAge;
    }
    if (_enable && _armed && !_playing)
    {
        // `vt[0x588]` is `BattleItemTreasureBox::initItemMove` 0x1b32c98 -- a bare `ret`. The arm starts the
        // `+0x34c` countdown that clears `+0x2f8`; it does NOT touch the anime.
        _playing = true;
        _playAge = 0;
        std::printf(
            "CHEST: `+0x335` armed at `+0x350`=%d -> `initItemMove` 0x1b32c98 is a bare ret; `+0x34c` "
            "starts (`+0x2f8` clears at 121)\n",
            _armAge);
    }
    // `BattleItemTreasureBox::update` 0x1b32544: while any drop's sprite still runs an action, return; else
    // `BattleItem::setEnable(false)` -- and the box goes with it (the client's `getTreasureItemAction` CallFunc).
    if (!_icons.empty() && !_iconsDone)
    {
        bool running = false;
        for (ax::Node* icon : _icons)
            if (icon != nullptr && icon->getNumberOfRunningActions() > 0)
            {
                running = true;
                break;
            }
        if (!running)
        {
            _iconsDone = true;
            setEnabled(false);
            if (_player != nullptr)
                _player->setVisible(false);
            std::printf(
                "CHEST: no drop sprite still runs (`+0x34c`=%d) -> `setEnable(false)` -- the item leaves "
                "`BattleItemList`\n",
                _playAge);
            std::fflush(stdout);
        }
    }
}
