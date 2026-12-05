// BattleClearBanner.cpp -- see the header. Every literal here is `initWaveBattleClear`'s own.

#include "BattleClearBanner.h"

#include <cstdio>
#include <string>

#include "res/ResourceProvider.h"
#include "ss5/SS5Player.h"

namespace
{
// `addPlayer`'s two names, verbatim from 0x2050050..0x2050074 (`battle_animation` / `battle_win/anime`).
constexpr const char* kBannerSs5 =
    "cpk_extract/en/resources/Ver162_resources_tutorial/spritestudio/battle/battle_animation.ssbp";
constexpr const char* kBannerKey = "battle_animation";
// The anime is the CALLER's: `initWaveBattleClear` 0x2050004..0x20500f0 branches on the mission kind.
}  // namespace

BattleClearBanner* BattleClearBanner::create(ax::Node* layer)
{
    if (layer == nullptr)
        return nullptr;
    static bool dataAdded = false;
    auto* resman          = ss::ResourceManager::getInstance();
    if (!dataAdded)
    {
        dataAdded                 = true;
        const std::string ss5Path = res::path(kBannerSs5);
        // GUARD FIRST: `addDataWithKey` dereferences the parsed data with no null check (SS5Player.cpp:554).
        if (!ax::FileUtils::getInstance()->isFileExist(ss5Path))
        {
            std::printf("CLEAR: SS5 '%s' is ABSENT (looked at '%s') -- the banner cannot render\n", kBannerSs5,
                        ss5Path.c_str());
            return nullptr;
        }
        resman->addDataWithKey(kBannerKey, ss5Path, ss::ResourceManager::s_null);
        std::printf("CLEAR: SS5 data '%s' <- %s : %s\n", kBannerKey, ss5Path.c_str(),
                    resman->getData(kBannerKey) ? "RESOLVED" : "UNRESOLVED");
        if (resman->getData(kBannerKey) == nullptr)
            return nullptr;
    }
    if (resman->getData(kBannerKey) == nullptr)
        return nullptr;

    auto* banner    = new BattleClearBanner();
    banner->_player = ss::Player::create(resman);
    if (banner->_player == nullptr)
    {
        std::printf("CLEAR: SS5 player CREATE failed -- no banner will show\n");
        delete banner;
        return nullptr;
    }
    banner->_player->setData(kBannerKey);
    banner->_player->setVisible(false);
    // The client's play-end callback (`setPlayEndCallback` 0x20501e4): `loopWaveBattleClear` is what reads the
    // flag in the client; here it is the log line that says the composite finished.
    banner->_player->setPlayEndCallback([banner](ss::Player*) {
        banner->_ended = true;
        std::printf("CLEAR: `battle_win` ended (the client's play-end callback; `loopWaveBattleClear` may leave)\n");
        std::fflush(stdout);
    });
    layer->addChild(banner->_player, 5);  // the client's layer 5, z -1
    return banner;
}

void BattleClearBanner::playAt(const ax::Vec2& pos, const char* anime)
{
    if (_player == nullptr)
        return;
    _player->setPosition(pos);
    _player->setVisible(true);
    // `addPlayer`'s own `play(anime, loop=0, start=0)` happens inside `addPlayer`; the scene then calls
    // `setLoop(1)` (play once) at 0x2050218.
    _player->play(anime, 0, 0);
    _player->setLoop(1);
    _playing = true;
    _ended   = false;
    std::printf("CLEAR: `%s` at (%.0f,%.0f) -- layer 5, z -1, loop 1; %d frame(s) @30fps = %.2f s\n", anime, pos.x,
                pos.y, _player->getMaxFrame(), _player->getMaxFrame() / 30.0f);
    std::fflush(stdout);
}