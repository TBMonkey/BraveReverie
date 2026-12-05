// Ss5Runtime -- the ONE SS5 consumer seam (DECISION_LOG, Path A): the vendored runtime (`ss::Player`) behind a thin
// facade, so a consumer asks for a motion, advances it, and never touches the runtime's internals. The player's own
// scheduler is OFF: the facade owns the clock, wall-clock or fixed-step, so a probe can be deterministic.
#pragma once

#include "MainScene.h"

#include <functional>
#include <string>

namespace ss
{
class Player;
}

namespace ss5
{
class Clip : public ax::Object
{
public:
    /** `packDir` is a LOGICAL directory (resolved through the pack); `packFile` the .ssbp in it; `anime` the motion
     *  key (`<pack name>/anime`). Null (saying why) when the pack is not staged or the player cannot be built. The
     *  anime name is the caller's contract: the runtime asserts, and a release build would crash, on a typo. */
    static Clip* create(const std::string& packDir,
                        const std::string& packFile,
                        const std::string& anime,
                        int loop = 1);
    ~Clip() override;

    ax::Node* node() const { return _node; }

    /** Wall-clock advance, for a consumer that ticks per frame. */
    void advance(float dt);
    /** Deterministic advance: one frame, never the wall clock. The player's own scheduler is already off. */
    void step();
    int frame() const;

    void setEndCallback(std::function<void()> cb) { _onEnd = std::move(cb); }
    bool finished() const { return _finished; }

private:
    ss::Player* _player = nullptr;
    ax::Node* _node     = nullptr;
    bool _finished      = false;
    std::function<void()> _onEnd;
};
}  // namespace ss5
