#include "BattleFooterIndicators.h"
#include "core/Log.h"

#include "ss5/SS5Player.h"

using namespace ax;

namespace
{
// `MissionBattleManager::initializeChild` 0x1aefd94 passes the same logical project name to every
// `SS5PlayerList::addPlayer` call; the file is the one `BattleActionIcons` already registers (`kChangeDataKey`).
constexpr const char* kDataKey    = "battle_animation";
constexpr const char* kSs5Path    = "spritestudio/battle/battle_animation.ssbp";
constexpr const char* kAutoPack   = "battle_auto_btn/anime";
constexpr const char* kRepeatPack = "battle_repeat_btn/anime";
}  // namespace

BattleFooterIndicators* BattleFooterIndicators::create()
{
    auto* n = new BattleFooterIndicators();
    if (n->init())
        return n;
    n->release();
    return nullptr;
}

bool BattleFooterIndicators::init()
{
    if (!Node::init())
        return false;

    auto* resman = ss::ResourceManager::getInstance();
    _dataReady   = resman->getData(kDataKey) != nullptr;
    if (!_dataReady)
    {
        resman->addDataWithKey(kDataKey, kSs5Path, ss::ResourceManager::s_null);
        _dataReady = resman->getData(kDataKey) != nullptr;
        if (_dataReady)
        {
            printf("FOOTER: SS5 data '%s' <- %s : %s\n", kDataKey, kSs5Path, "RESOLVED");
        }
        else
        {
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("FOOTER: SS5 data '%s' <- %s : %s", kDataKey, kSs5Path, "UNRESOLVED"),
                       {{"logical", kSs5Path}, {"kind", "ss5_pack"}});
        }
    }

    _auto   = ss::Player::create(resman);
    _repeat = ss::Player::create(resman);
    if (_auto != nullptr)
    {
        _auto->setVisible(false);
        addChild(_auto);
    }
    if (_repeat != nullptr)
    {
        _repeat->setVisible(false);
        addChild(_repeat);
    }
    if (_auto == nullptr || _repeat == nullptr)
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   "FOOTER: a footer indicator did not build",
                   {{"logical", "footer_indicators"}, {"kind", "sprite_frame"}});
    printf("FOOTER: indicators built -- auto player %s, repeat player %s\n", _auto != nullptr ? "ok" : "absent",
           _repeat != nullptr ? "ok" : "absent");
    return true;
}

int BattleFooterIndicators::layout(const ax::Vec2& autoPoint, const ax::Vec2& repeatPoint)
{
    _autoPoint   = autoPoint;
    _repeatPoint = repeatPoint;
    int resolved = 0;
    if (!_dataReady)
    {
        logx::emit(
            logx::Cat::Content, logx::Level::Error, "content.missing",
            logx::fmt("FOOTER: indicators NOT laid out -- '%s' did not load (no indicator is possible)", kSs5Path),
            {{"logical", kSs5Path}, {"kind", "ss5_pack"}});
        return 0;
    }
    const auto startOne = [this, &resolved](ss::Player* p, const char* pack, const ax::Vec2& at) {
        if (p == nullptr)
            return;
        p->setData(kDataKey);
        p->setPosition(at);
        // The client never calls `setLoop` on these two, so the runtime default applies: 0 = loop forever. Started
        // here (the client's `addPlayer` -> `ss::Player::init` too), so it is cycling when the mode switches on.
        p->play(pack, /*loop=*/0, /*startFrame=*/0);
        p->setVisible(false);
        ++resolved;
        printf("FOOTER: indicator '%s' at (%.0f,%.0f) loop=0 (forever, the client never sets a loop) maxFrame=%d\n",
               pack, at.x, at.y, p->getMaxFrame());
    };
    startOne(_auto, kAutoPack, _autoPoint);
    startOne(_repeat, kRepeatPack, _repeatPoint);
    return resolved;
}

// `MissionBattleManager::updateAutoBtn` 0x1af3098: `autoPlayer.setVisible(isAutoBattle())`; if visible, the repeat
// player is hidden and both repeat flags cleared, then `autoBtn.setIsEnable(true)` (named -- no enable state here).
void BattleFooterIndicators::updateAutoBtn(BattleState& state)
{
    if (_auto == nullptr)
        return;
    const bool on = state.autoBattle();
    _auto->setVisible(on);
    if (on && _repeat != nullptr)
    {
        _repeat->setVisible(false);
        state.setIsAutoRepeatBattle(false);
        state.setIsUserAutoRepeatBattle(false);
        printf("FOOTER: AUTO on -> the REPEAT mode is cleared (updateAutoBtn 0x1af3098 clears +0x12c/+0x12d)\n");
    }
    printf("FOOTER: updateAutoBtn -> auto indicator %s (BattleState+0x64=%d), repeat indicator %s\n", on ? "ON" : "off",
           on ? 1 : 0, repeatVisible() ? "ON" : "off");
}

// `MissionBattleManager::updateAutoRepeatButton` 0x1af3130, the mirror:
// `repeatPlayer.setVisible(isAutoRepeatBattle())`; if visible, the auto player is hidden and both auto flags cleared.
void BattleFooterIndicators::updateAutoRepeatButton(BattleState& state)
{
    if (_repeat == nullptr)
        return;
    const bool on = state.autoRepeatBattle();
    _repeat->setVisible(on);
    if (on && _auto != nullptr)
    {
        _auto->setVisible(false);
        state.setAutoBattleFlg(false);
        state.setUserAutoBattleFlg(false);
        printf("FOOTER: REPEAT on -> the AUTO mode is cleared (updateAutoRepeatButton 0x1af3130 clears +0x64/+0x65)\n");
    }
    printf("FOOTER: updateAutoRepeatButton -> repeat indicator %s (BattleState+0x12c=%d), auto indicator %s\n",
           on ? "ON" : "off", on ? 1 : 0, autoVisible() ? "ON" : "off");
}

bool BattleFooterIndicators::autoVisible() const
{
    return _auto != nullptr && _auto->isVisible();
}

bool BattleFooterIndicators::repeatVisible() const
{
    return _repeat != nullptr && _repeat->isVisible();
}
