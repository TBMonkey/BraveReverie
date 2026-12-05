#include "BattleActionIcons.h"

#include "core/Log.h"

#include "ss5/SS5Player.h"
#include "res/ResourceProvider.h"

#include <cstdio>

namespace
{
// The cued change's own animation: `changeReserveCmdIcon` 0x1b02e48 asks `getUnitSsbpAnime(0x2f, pos)`, the
// cache key `battle_ui_47` = `battle_com_set/anime` of `battle_animation` (30 frames @ 30fps, the command halo).
constexpr const char* kChangeDataKey = "battle_animation";
constexpr const char* kChangeSs5Path =
    "cpk_extract/en/resources/Ver162_resources_tutorial/spritestudio/battle/battle_animation.ssbp";
constexpr const char* kChangePack = "battle_com_set/anime";

// The client anchors the balloon and the icon TOP-LEFT (`createWithSpriteFrameName` 0x1f1ff0c calls `setAnchorPoint`
// with 0x2f31d90 = (0.0f, 1.0f)); this host anchors bottom-left at the same point and flips the -2 px nudge's y.
constexpr float kIconDX = -2.0f;
constexpr float kIconDY = +2.0f;

// The change's SE: `changeReserveCmdIcon` 0x1b02e48 (the `b.ne` at 0x1b02f44) reaches `mov w1,#0x56; bl
// playSystemSe` (0x1b032a8) -- cue 86 `se_system_select_abirity` (1300 ms; the bank's own Cue table is the source).
const char* kCueChanged = "se_system_select_abirity";

// The `setScale(5.0)` + `ScaleTo`/`FadeIn`/`FadeOut` (0x1b031d8..0x1b03290) acts on the SS5 PLAYER, not the icon:
// the emulator shows the icon just changing (halo + SE play). Whether OUR halo takes the 5.0 zoom is open.
}  // namespace

const char* BattleActionIcons::frameForCommand(int cmd)
{
    // Cache ids 6..12 from `setUnitPanel`, in the client's RESERVE-COMMAND order as `changeReserveCmdIcon`
    // remaps it (0->6 attack, 1->7 guard, 2->10 magic, 3->11 special, 4->8 beast, 5->9 item, 6->12 limit).
    static const char* kFrames[] = {
        "battle_com_mini_attack.png",   // 0 attack
        "battle_com_mini_defense.png",  // 1 guard
        "battle_com_mini_magic.png",    // 2 magic
        "battle_com_mini_special.png",  // 3 special
        "battle_com_mini_summon.png",   // 4 beast (summon)
        "battle_com_mini_item.png",     // 5 item
        "battle_com_mini_limit.png",    // 6 limit
    };
    if (cmd < 0 || cmd > 6)
        return "";
    return kFrames[cmd];
}

BattleActionIcons* BattleActionIcons::create()
{
    auto* p = new (std::nothrow) BattleActionIcons();
    if (p && p->init())
    {
        p->autorelease();
        return p;
    }
    delete p;
    return nullptr;
}

bool BattleActionIcons::init()
{
    if (!Node::init())
        return false;
    // One balloon + one icon per party slot, hidden until `layout` places them. The BALLOON is the client's
    // `battle_com_mini_baloon.png` (it carries the dark disc the icon sits on).
    for (int i = 0; i < 6; ++i)
    {
        auto* balloon = ax::Sprite::createWithSpriteFrameName("battle_com_mini_baloon.png");
        auto* icon    = ax::Sprite::createWithSpriteFrameName("battle_com_mini_attack.png");
        if (!balloon || !icon)
        {
            if (!balloon)
                logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                           logx::fmt("ACTIONICONS: frame did not resolve (balloon=%p icon=%p) -- the pair is not built",
                                     (void*)balloon, (void*)icon),
                           {{"logical", "battle_com_mini_baloon.png"}, {"kind", "sprite_frame"}});
            if (!icon)
                logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                           logx::fmt("ACTIONICONS: frame did not resolve (balloon=%p icon=%p) -- the pair is not built",
                                     (void*)balloon, (void*)icon),
                           {{"logical", "battle_com_mini_attack.png"}, {"kind", "sprite_frame"}});
            return false;
        }
        balloon->setAnchorPoint(ax::Vec2(0.0f, 0.0f));  // the client's position is the bottom-left corner
        icon->setAnchorPoint(ax::Vec2(0.0f, 0.0f));
        balloon->setVisible(false);
        icon->setVisible(false);
        addChild(balloon, 0);
        addChild(icon, 1);
        _balloon.push_back(balloon);
        _icon.push_back(icon);
        _cmd.push_back(0);  // the client's default is attack; every unit shows an icon from the start
        _anchor.push_back(ax::Vec2(0.0f, 0.0f));
        // The SS5 change layer for this slot. The player is created here; its DATA is set in `layout`, once
        // the resource is registered -- `setData` on an unregistered key dereferences a null set.
        ss::Player* ss5 = ss::Player::create(ss::ResourceManager::getInstance());
        if (ss5 == nullptr)
        {
            printf("ACTIONICONS: SS5 change layer player CREATE failed for slot %d\n", i + 1);
            continue;
        }
        ss5->setLocalZOrder(2);  // over the balloon (0) and the icon (1): the halo is the change's own effect
        ss5->setVisible(false);
        addChild(ss5);
        _changeLayer.push_back(ss5);
    }
    printf("ACTIONICONS: %zu pairs built (balloon + the static icon set + the SS5 change layer)\n", _balloon.size());
    return true;
}

void BattleActionIcons::layout(const std::vector<ax::Rect>& tiles,
                               const ax::Vec2& templateOffset,
                               const ax::Vec2& miniOffset)
{
    _miniOffset         = miniOffset;
    const std::size_t n = std::min(tiles.size(), _balloon.size());
    for (std::size_t i = 0; i < n; ++i)
    {
        const ax::Vec2 p(tiles[i].origin.x + templateOffset.x, tiles[i].origin.y + templateOffset.y);
        _anchor[i] = p;
        _balloon[i]->setPosition(p);
        _icon[i]->setPosition(p.x + kIconDX, p.y + kIconDY);
        _balloon[i]->setVisible(true);
        _icon[i]->setVisible(true);
        printf("ACTIONICONS: slot %zu anchor=(%.0f,%.0f) icon=(%.0f,%.0f) frame=%s\n", i + 1, p.x, p.y, p.x + kIconDX,
               p.y + kIconDY, frameForCommand(_cmd[i]));
    }
    const std::size_t rest = _balloon.size() - n;
    if (rest)
        printf("ACTIONICONS: %zu slot(s) without a tile stay hidden\n", rest);

    // The change layer: one SpriteStudio player per slot, over the pair, hidden until a cued change plays
    // it. Registered here (not in `init`) because the resource must exist before any `setData`.
    static bool dataAdded = false;
    auto* resman          = ss::ResourceManager::getInstance();
    if (!dataAdded)
    {
        dataAdded                 = true;
        const std::string ss5Path = res::path(kChangeSs5Path);
        resman->addDataWithKey(kChangeDataKey, ss5Path, ss::ResourceManager::s_null);
        printf("ACTIONICONS: SS5 change layer data '%s' <- %s : %s\n", kChangeDataKey, ss5Path.c_str(),
               resman->getData(kChangeDataKey) ? "RESOLVED" : "UNRESOLVED (no layer)");
    }
    if (resman->getData(kChangeDataKey) == nullptr)
        return;
    for (std::size_t i = 0; i < n; ++i)
    {
        if (i >= _changeLayer.size())
            break;
        auto* p = _changeLayer[i];
        if (p == nullptr)
            continue;
        p->setData(kChangeDataKey);
        const ax::Vec2 at(tiles[i].origin.x + miniOffset.x, tiles[i].origin.y + miniOffset.y);
        p->setPosition(at);
        p->setVisible(false);
        if (i < _miniAnchor.size())
            _miniAnchor[i] = at;
        else
            _miniAnchor.push_back(at);
        printf("ACTIONICONS: slot %zu SS5 change layer at (%.0f,%.0f) pack=%s\n", i + 1, at.x, at.y, kChangePack);
    }
}

void BattleActionIcons::playChangeLayer(int slot)
{
    if (slot < 1 || slot > (int)_changeLayer.size())
        return;
    ss::Player* p = _changeLayer[slot - 1];
    if (p == nullptr)
        return;
    if (slot <= (int)_miniAnchor.size())
        p->setPosition(_miniAnchor[slot - 1]);
    p->setVisible(true);
    // `play` from frame 0 IS the client's `replay` (0x1b0310c), and `loop = 1` is the state its player is built
    // in (`SS5PlayerList::addPlayer` + `setLoop(1)`); `loop = 0` loops forever here (SS5Player.cpp:1200).
    p->play(kChangePack, 1, 0);
    printf("ACTIONICONS: slot %d SS5 change layer -> play %s (maxFrame=%d)\n", slot, kChangePack, p->getMaxFrame());
}

void BattleActionIcons::setUnitAnchors(const std::vector<ax::Vec2>& feetPerSlot)
{
    _unitFeet = feetPerSlot;
    printf("ACTIONICONS: field anchors set for %zu slot(s) -- the change's icon pop goes over the unit\n",
           _unitFeet.size());
}

// The client's per-unit icon pop on a cued CHANGE: `battle_com_icon_<cmd>.png` centred over the unit,
// `setScale(5.0)` then `EaseIn(ScaleTo(0.1, 1.0), 0.6)` + `EaseIn(FadeIn(0.1), 0.6)`, then `FadeOut(0.1)`.
void BattleActionIcons::playUnitIconPop(int slot, int cmd)
{
    if (slot < 1 || (std::size_t)slot > _unitFeet.size())
        return;
    // The client's own remap, as `frameForCommand` says: `battle_com_icon_*` types 14..20 in reserve-command
    // order (`changeReserveCmdIcon` 0x1b02ed4..0x1b02f1c: 0->14, 1->15, 2->18, 3->19, 4->16, 5->17, 6->20).
    static const char* kIconFrames[] = {
        "battle_com_icon_attack.png",   // 0 attack
        "battle_com_icon_defense.png",  // 1 guard
        "battle_com_icon_magic.png",    // 2 magic
        "battle_com_icon_special.png",  // 3 special
        "battle_com_icon_summon.png",   // 4 beast (summon)
        "battle_com_icon_item.png",     // 5 item
        "battle_com_icon_limit.png",    // 6 limit
    };
    if (cmd < 0 || cmd > 6)
        return;
    if (_unitIcon.size() < _unitFeet.size())
        _unitIcon.resize(_unitFeet.size(), nullptr);
    ax::Sprite*& pop = _unitIcon[slot - 1];
    if (pop == nullptr)
    {
        pop = ax::Sprite::createWithSpriteFrameName(kIconFrames[cmd]);
        if (pop == nullptr)
        {
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("ACTIONICONS: field pop frame '%s' did not resolve -- no pop", kIconFrames[cmd]),
                       {{"logical", kIconFrames[cmd]}, {"kind", "sprite_frame"}});
            return;
        }
        pop->setAnchorPoint(ax::Vec2(0.5f, 0.5f));  // the client sets (0.5,0.5) explicitly
        addChild(pop, 3);                           // over the pair (0/1) and the halo (2)
    }
    else
        pop->setSpriteFrame(kIconFrames[cmd]);
    // The client's position is the unit's OWN centre: `setPosition(getX(), getY() - getAnimeHeight() * 0.5)` at
    // anchor (0.5,0.5) (0x1b03190..0x1b031b0); the height is the active cgs's bbox (`animeSize`, sampled once).
    const ax::Vec2 at = _unitFeet[slot - 1];
    pop->stopAllActions();
    pop->setPosition(at.x, at.y);
    pop->setVisible(true);
    pop->setOpacity(255);
    pop->setScale(5.0f);
    const auto in = ax::Spawn::create(ax::EaseIn::create(ax::ScaleTo::create(0.1f, 1.0f), 0.6f),
                                      ax::EaseIn::create(ax::FadeIn::create(0.1f), 0.6f), nullptr);
    pop->runAction(in);
    pop->runAction(ax::Sequence::create(ax::DelayTime::create(0.5f), ax::FadeOut::create(0.1f),
                                        ax::CallFunc::create([&pop]() { pop->setVisible(false); }), nullptr));
    printf(
        "ACTIONICONS: slot %d field pop -> %s at (%.0f,%.0f) over the unit (5.0->1.0 in 0.1 s, EaseIn 0.6, "
        "hold 0.5, out 0.1)\n",
        slot, kIconFrames[cmd], at.x, at.y);
    fflush(stdout);
}

void BattleActionIcons::applyFrame(int slot)
{
    if (slot < 1 || slot > (int)_icon.size())
        return;
    const char* frame = frameForCommand(_cmd[slot - 1]);
    auto* icon        = _icon[slot - 1];
    if (!frame[0] || !icon)
        return;
    // The icon just changes -- no scale, no fade, no motion: the recovered `setScale(5.0)` chain acts on the SS5
    // player (0x1b031d8..0x1b03290), and the emulator shows the icon merely changing while halo + SE play.
    icon->setSpriteFrame(frame);
    printf("ACTIONICONS: slot %d -> %s (frame swap only; the halo + SE are on the change)\n", slot, frame);
}

void BattleActionIcons::setCommandSilent(int slot, int cmd)
{
    if (slot < 1 || slot > (int)_cmd.size())
        return;
    if (_cmd[slot - 1] == cmd)
        return;  // `updateReserveIcon` re-reads the reserve every frame; a same-value pass redraws nothing
    _cmd[slot - 1] = cmd;
    applyFrame(slot);
    printf(
        "ACTIONICONS: slot %d -> %s (SILENT -- `updateReserveIcon` 0x1b00048: the frame only; no pop, no halo, "
        "no SE)\n",
        slot, frameForCommand(cmd));
    fflush(stdout);
}

void BattleActionIcons::setCommand(int slot, int cmd)
{
    if (slot < 1 || slot > (int)_cmd.size())
        return;
    const bool changed = (_cmd[slot - 1] != cmd);
    if (changed)
    {
        _cmd[slot - 1] = cmd;
        applyFrame(slot);
    }
    else
    {
        // The unchanged path is not "do nothing": `changeReserveCmdIcon`'s guard at 0x1b02f4c is `cbz w0, 0x1b03168`
        // on the icon's running-action count (0x1b02f40): a still-playing pop is not restarted; past 0.7 s both replay.
        if (_unitIcon.size() > (std::size_t)(slot - 1) && _unitIcon[slot - 1] != nullptr &&
            _unitIcon[slot - 1]->getNumberOfRunningActions() > 0)
        {
            printf("ACTIONICONS: slot %d command unchanged and its pop is still running -- nothing plays\n", slot);
            fflush(stdout);
            return;
        }
        printf("ACTIONICONS: slot %d command unchanged, pop idle -- the client replays pop + halo + SE\n", slot);
    }
    // The client's ORDER, from the same reading: the pop's action chain runs first (Path B), then it jumps back
    // into the shared block for the BALLOON (the SS5 halo), whose tail plays the one SE.
    playUnitIconPop(slot, cmd);
    playChangeLayer(slot);
    playRecoveredSe("action icon", kCueChanged,
                    "changeReserveCmdIcon 0x1b02e48 -> playSystemSe(0x56) = SystemSe 86 (the shared tail both "
                    "paths reach; one SE per call)");
}

int BattleActionIcons::command(int slot) const
{
    if (slot < 1 || slot > (int)_cmd.size())
        return -1;
    return _cmd[slot - 1];
}
