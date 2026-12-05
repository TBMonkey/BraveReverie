#include "UiScreenRouter.h"

#include <algorithm>
#include <cmath>
#include <cstring>

UiScreenRouter::UiScreenRouter(ax::Node* owner) : _host(owner) {}

void UiScreenRouter::changeScreen(UiScreen* next, bool animate)
{
    if (next == nullptr)
        return;
    if (isTransitioning())  // the client refuses a second change while one is running (`isChangeScene`)
        return;
    if (!animate)
    {
        _elapsed    = 0.0f;
        _subElapsed = 0.0f;
        if (_current != nullptr)
            _current->teardown(_host);  // the router does NOT own screens: the caller does (see the header)
        _host.clearTeardownBand();
        _current = next;
        _current->build(_host);
        _host.dump(_current->debugName());
        return;
    }
    _pending    = next;
    _phase      = Phase::Out;
    _elapsed    = 0.0f;
    _subElapsed = 0.0f;  // its OWN shorter clock: leaving it stale snapped the bar out in one frame
}

// `EaseOut::update` in the engine is `pow(t, 1/rate)` (CCActionEase): rate 1 is linear, 3.5 starts fast.
static float easeOut(float t, float rate)
{
    if (rate <= 0.0f)
        return t;
    return std::pow(std::max(0.0f, std::min(t, 1.0f)), 1.0f / rate);
}

void UiScreenRouter::update(float dt)
{
    if (_phase == Phase::Idle)
        return;
    _elapsed += dt;
    _subElapsed += dt;
    const float p  = _spec.duration <= 0.0f ? 1.0f : std::min(_elapsed / _spec.duration, 1.0f);
    const float ps = _spec.subDuration <= 0.0f ? 1.0f : std::min(_subElapsed / _spec.subDuration, 1.0f);
    if (_phase == Phase::Out)
    {
        step(easeOut(p, _spec.easeOut), easeOut(ps, _spec.easeOut), true);
        if (p >= 1.0f)
        {
            finishOut();
            _phase      = Phase::In;
            _elapsed    = 0.0f;
            _subElapsed = 0.0f;
            step(0.0f, 0.0f, false);
        }
        return;
    }
    step(easeOut(p, _spec.easeIn), easeOut(ps, _spec.easeIn), false);
    if (p >= 1.0f)
    {
        _host.resetOffsets();
        _phase = Phase::Idle;
        _host.dump(_current != nullptr ? _current->debugName() : "idle");
    }
}

void UiScreenRouter::step(float eased, float subEased, bool outgoing)
{
    // Both halves travel the SAME way in the client: the work leaves to +W+100 and the next screen's work
    // enters from +W+100 (`slideOutWorkLayer` / `slideInWorkLayer`), so this is not a push.
    const float work   = outgoing ? eased : 1.0f - eased;
    const float sub    = outgoing ? subEased : 1.0f - subEased;
    const ax::Vec2 off = _spec.travel * work;
    // The sub-header ALWAYS travels: `slideOutSubHeader` moves the layer -424 and `slideInSubHeader` brings the
    // next screen's back from -424 -- it has no same-title case (the host's old shortcut was an invention).
    const ax::Vec2 subOff = ax::Vec2(-424.0f * sub, 0.0f);
    const float alpha     = _spec.fade ? (outgoing ? 1.0f - eased : eased) : 1.0f;
    _host.offsetAll(off, subOff, alpha);
}

void UiScreenRouter::finishOut()
{
    if (_current != nullptr)
    {
        _current->teardown(_host);  // no delete: the concrete screen outlives the router
        _current = nullptr;
    }
    _host.clearTeardownBand();
    // The sub-header pair survives the change but its contents do not: `setSubHeader` clears both layers before it
    // re-labels them, and the pair sits OUTSIDE the teardown band (101/102 vs 2..99) exactly as in the client.
    _host.clearSubHeader();
    _host.resetOffsets();
    _current = _pending;
    _pending = nullptr;
    if (_current != nullptr)
        _current->build(_host);
}
