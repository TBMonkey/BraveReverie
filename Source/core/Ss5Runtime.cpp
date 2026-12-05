#include "Ss5Runtime.h"

#include <cstdio>
#include <set>

#include "ss5/SS5Player.h"
#include "res/ResourceProvider.h"

namespace ss5
{
namespace
{
// `addDataWithKey` parses the .ssbp into a ResourceSet; each LOGICAL path loads once. The key is the logical path,
// not the file name: 734 .ssbp basenames repeat, so a bare-name key binds the wrong pack.
std::set<std::string>& loadedKeys()
{
    static std::set<std::string> keys;
    return keys;
}
}  // namespace

Clip* Clip::create(const std::string& packDir, const std::string& packFile, const std::string& anime, int loop)
{
    const std::string logical = packDir + "/" + packFile;
    if (!res::Provider::instance().exists(logical))
    {
        std::printf("SS5RUNTIME: '%s' is not in any pack; no clip\n", logical.c_str());
        return nullptr;
    }
    auto* resman = ss::ResourceManager::getInstance();
    if (loadedKeys().insert(logical).second)
        resman->addDataWithKey(logical, res::path(logical), res::dir(packDir) + "/");
    ss::Player* player = ss::Player::create(resman);
    if (player == nullptr)
    {
        std::printf("SS5RUNTIME: Player::create failed for '%s'\n", packFile.c_str());
        return nullptr;
    }
    player->setData(logical);
    player->play(anime, loop, 0);
    // The facade owns the clock: the player's own update would advance by the wall clock, and a probe must not.
    player->unscheduleUpdate();
    auto* clip    = new Clip();
    clip->_player = player;
    clip->_node   = player;
    player->setPlayEndCallback([clip](ss::Player*) {
        clip->_finished = true;
        if (clip->_onEnd)
            clip->_onEnd();
    });
    clip->autorelease();
    std::printf("SS5RUNTIME: '%s' from %s (%d frames)\n", anime.c_str(), packFile.c_str(), player->getMaxFrame());
    return clip;
}

Clip::~Clip()
{
    if (_node != nullptr)
        _node->removeFromParent();
}

void Clip::advance(float dt)
{
    if (_player != nullptr)
        _player->update(dt);
}

int Clip::frame() const
{
    return _player != nullptr ? _player->getFrameNo() : -1;
}

void Clip::step()
{
    if (_player == nullptr)
        return;
    // `setFrameNo` only moves the playhead; `update(0)` applies it (`updateFrame`'s tail calls `setFrame` even at a
    // zero delta). The end is the facade's: the runtime's own play-end lives in the advance path a fixed step skips.
    const int frames = _player->getMaxFrame();
    int next         = _player->getFrameNo() + 1;
    if (frames > 0 && next >= frames)
    {
        next = frames - 1;
        if (!_finished)
        {
            _finished = true;
            if (_onEnd)
                _onEnd();
        }
    }
    _player->setFrameNo(next);
    _player->update(0.0f);
}
}  // namespace ss5
