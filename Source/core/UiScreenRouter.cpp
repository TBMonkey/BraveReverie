#include "UiScreenRouter.h"

#include "Resolution.h"
#include "UiChrome.h"
#include "UiScreenRegistry.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace
{
// EaseOut::update in the engine is pow(t, 1/rate); rate 1 is linear, 3.5 starts fast.
float easeOut(float t, float rate)
{
    if (rate <= 0.0f)
        return t;
    return std::pow(std::max(0.0f, std::min(t, 1.0f)), 1.0f / rate);
}

bool fadesWithStep(int slot)
{
    // BaseScene fades every slot except 1, 100, 104, 106; the fade functions treat 185 as already done.
    if (slot == 1 || slot == 100 || slot == 104 || slot == 106 || slot == 185)
        return false;
    return slot >= 0 && slot < UiSlotHost::kSlotCount;
}

}  // namespace

UiScreenRouter::UiScreenRouter(ax::Node* owner) : _host(owner), _owner(owner) {}

UiScreenRouter::~UiScreenRouter()
{
    removeScrim();
}

void UiScreenRouter::ensureScrim()
{
    if (_scrim != nullptr || _owner == nullptr)
        return;
    auto* layer = ax::LayerColor::create(ax::Color32(0, 0, 0, 0), probeResW(), probeResH());
    if (layer == nullptr)
        return;
    layer->setAnchorPoint({0.0f, 0.0f});
    layer->setPosition({0.0f, 0.0f});
    layer->setLocalZOrder(9000);
    layer->setOpacity(0);
    _owner->addChild(layer);
    _scrim = layer;
}

void UiScreenRouter::removeScrim()
{
    if (_scrim != nullptr)
    {
        _scrim->removeFromParent();
        _scrim = nullptr;
    }
}

const UiScreen* UiScreenRouter::current() const
{
    return _stack.empty() ? nullptr : _stack.back().screen();
}

UiScreen* UiScreenRouter::currentMutable() const
{
    return _stack.empty() ? nullptr : _stack.back().screen();
}

void UiScreenRouter::changeScreen(UiScreen* next, bool animate)
{
    if (next == nullptr)
        return;
    Entry e;
    e.borrowed = next;
    begin(std::move(e), Op::Change, animate);
}

void UiScreenRouter::pushScreen(UiScreen* next, bool animate)
{
    if (next == nullptr)
        return;
    Entry e;
    e.borrowed = next;
    begin(std::move(e), Op::Push, animate);
}

bool UiScreenRouter::changeScreenOwned(std::unique_ptr<UiScreen> next, bool animate)
{
    if (!next)
        return false;
    Entry e;
    e.owned = std::move(next);
    return begin(std::move(e), Op::Change, animate);
}

bool UiScreenRouter::pushScreenOwned(std::unique_ptr<UiScreen> next, bool animate)
{
    if (!next)
        return false;
    Entry e;
    e.owned = std::move(next);
    return begin(std::move(e), Op::Push, animate);
}

bool UiScreenRouter::pushModal(UiScreen* next)
{
    if (next == nullptr || isTransitioning() || _stack.empty())
        return false;
    pushScreen(next, false);
    return depth() > 0 && current() == next;
}

bool UiScreenRouter::popScreen(bool animate)
{
    if (_stack.size() < 2)
        return false;
    return begin(Entry{}, Op::Pop, animate);
}

bool UiScreenRouter::changeScene(int sceneId, bool animate)
{
    if (isTransitioning())
        return false;
    const char* name                 = _registry != nullptr ? _registry->nameFor(sceneId) : nullptr;
    std::unique_ptr<UiScreen> screen = _registry != nullptr ? _registry->create(sceneId) : nullptr;
    if (!screen)
    {
        std::printf("NAV: changeScene %d (%s) is not implemented in the host\n", sceneId, name ? name : "unknown");
        fflush(stdout);
        return false;
    }
    Entry e;
    e.owned = std::move(screen);
    return begin(std::move(e), Op::Change, animate);
}

bool UiScreenRouter::pushScene(int sceneId, bool animate)
{
    if (isTransitioning())
        return false;
    const char* name                 = _registry != nullptr ? _registry->nameFor(sceneId) : nullptr;
    std::unique_ptr<UiScreen> screen = _registry != nullptr ? _registry->create(sceneId) : nullptr;
    if (!screen)
    {
        std::printf("NAV: pushScene %d (%s) is not implemented in the host\n", sceneId, name ? name : "unknown");
        fflush(stdout);
        return false;
    }
    Entry e;
    e.owned = std::move(screen);
    return begin(std::move(e), Op::Push, animate);
}

bool UiScreenRouter::begin(Entry next, Op op, bool animate)
{
    if (isTransitioning())
        return false;
    if (op == Op::Pop && _stack.size() < 2)
        return false;
    if (_stack.empty())
        animate = false;
    UiScreen* cur               = currentMutable();
    UiScreen* incoming          = next.screen();
    const UiSlideFlags curFlags = cur != nullptr ? cur->slideFlags() : UiSlideFlags{};
    const UiSlideFlags inFlags  = incoming != nullptr ? incoming->slideFlags() : UiSlideFlags{};
    _active                     = _spec;
    _outSlideWork               = false;
    _outSlideSub                = false;
    _inSlideWork                = false;
    _inSlideSub                 = false;
    _outFade                    = false;
    _inFade                     = false;
    if (op == Op::Change)
    {
        _outSlideWork = _spec.slideWork && curFlags.work;
        _outSlideSub  = _spec.slideSubHeader && curFlags.subHeader;
        _inSlideWork  = _spec.slideWork && inFlags.work;
        _inSlideSub   = _spec.slideSubHeader && inFlags.subHeader;
        if (_active.fadeStep > 0)
        {
            _outFade = true;
            _inFade  = true;
        }
        else if (_active.scrimFade <= 0.0f)
        {
            if (!_outSlideWork && !_outSlideSub && !_inSlideWork && !_inSlideSub)
            {
                _active.fadeStep = 20;
                _outFade         = true;
                _inFade          = true;
            }
            else
            {
                // onSceneChange clears +0x391 only on the outgoing +0x450 work slide; incoming fade-in
                // needs BaseScene::setFadeIn (+0x38f) and never runs during a slide.
                _outFade = !_outSlideWork;
                _inFade  = incoming != nullptr && incoming->fadeInOnEnter() && !_inSlideWork && !_inSlideSub;
                if ((_outFade || _inFade) && _active.fadeStep <= 0)
                    _active.fadeStep = 20;
            }
        }
    }
    else if (op == Op::Push)
    {
        // Push skips slides; an animated push takes the client's 20-step fade (BaseScene::pushScene).
        _active.slideWork      = false;
        _active.slideSubHeader = false;
        if (_active.fadeStep <= 0)
            _active.fadeStep = 20;
        _outFade = true;
        _inFade  = true;
    }
    else if (op == Op::Pop)
    {
        // Pop checks the outgoing screen's +0x450/+0x451: a slide clears +0x391 and skips the fade.
        _outSlideWork = _spec.slideWork && curFlags.work;
        _outSlideSub  = _spec.slideSubHeader && curFlags.subHeader;
        if (_outSlideWork || _outSlideSub)
        {
            _active.slideWork      = _outSlideWork;
            _active.slideSubHeader = _outSlideSub;
            _active.fadeStep       = 0;
        }
        else
        {
            _active.slideWork      = false;
            _active.slideSubHeader = false;
            if (_active.fadeStep <= 0 && _active.scrimFade <= 0.0f)
                _active.fadeStep = 20;
            _outFade = _active.fadeStep > 0;
        }
        _inFade = false;
    }
    const bool animates =
        _outSlideWork || _outSlideSub || _inSlideWork || _inSlideSub || _outFade || _inFade || _active.scrimFade > 0.0f;
    if (!animate || !animates)
    {
        runImmediate(std::move(next), op);
        return true;
    }
    _host.chrome().onSceneChange();
    resetVisuals();
    _pending = std::move(next);
    _op      = op;
    if (op == Op::Push)
        _host.snapshotTransparent(false, true);  // keep surviving parent targets across the out phase
    else if (op == Op::Pop)
        snapshotPopOpacities();
    if (cur != nullptr)
    {
        callInvisible(cur);
        if (op == Op::Push)
            cur->onScenePush(_host);
        else
            cur->onSceneChange(_host);
    }
    if (_outFade)
        for (int i = 0; i < UiSlotHost::kSlotCount; ++i)
            if (fadesWithStep(i))
                _host.startFadeOut(i);
    if (_active.scrimFade > 0.0f)
    {
        ensureScrim();
        if (_scrim != nullptr)
            _scrim->setOpacity(0);
    }
    _phase       = Phase::Out;
    _elapsed     = 0.0f;
    _subElapsed  = 0.0f;
    _outFadeDone = !_outFade;
    if (cur != nullptr)
        cur->setInputEnabled(false);
    if (op == Op::Change)
        _host.stopWorkActions();
    if (op == Op::Push)
        _host.clearSlot(_host.subHeaderSlot() + 1);  // GameScene::pushScene clears slot 102
    return true;
}

void UiScreenRouter::callInvisible(UiScreen* screen)
{
    if (screen != nullptr)
        screen->onSceneInvisible(_host);
}

void UiScreenRouter::callExit(UiScreen* screen)
{
    if (screen == nullptr)
        return;
    screen->onExit(_host);
    screen->teardown(_host);
}

void UiScreenRouter::callEnter(UiScreen* screen)
{
    if (screen == nullptr)
        return;
    screen->onEnter(_host);
    screen->onSceneInitialize(_host);
}

void UiScreenRouter::runImmediate(Entry next, Op op)
{
    _host.chrome().onSceneChange();
    removeScrim();
    if (op == Op::Change)
    {
        if (UiScreen* cur = currentMutable())
        {
            callInvisible(cur);
            cur->onSceneChange(_host);
            cur->setInputEnabled(false);
            callExit(cur);
            _stack.pop_back();
        }
        _host.stopWorkActions();
        _host.clearWork();
        _host.resetOffsets();
        _stack.push_back(std::move(next));
        if (UiScreen* s = currentMutable())
        {
            s->build(_host);
            callEnter(s);
            _host.snapshotTransparent();
            s->setInputEnabled(true);
            s->onSceneVisible(_host);
        }
    }
    else if (op == Op::Push)
    {
        if (UiScreen* cur = currentMutable())
        {
            callInvisible(cur);
            cur->onScenePush(_host);
            cur->setInputEnabled(false);
        }
        _host.resetOffsets();
        _host.clearSlot(_host.subHeaderSlot() + 1);
        _stack.push_back(std::move(next));
        if (UiScreen* s = currentMutable())
        {
            s->build(_host);
            callEnter(s);
            s->setInputEnabled(true);
            s->onSceneVisible(_host);
        }
    }
    else if (op == Op::Pop)
    {
        if (UiScreen* cur = currentMutable())
        {
            callInvisible(cur);
            cur->onSceneChange(_host);
            cur->setInputEnabled(false);
            callExit(cur);
        }
        _stack.pop_back();
        _host.resetOffsets();
        if (UiScreen* s = currentMutable())
        {
            s->setInputEnabled(true);
            s->onSceneVisible(_host);
        }
    }
    _op    = Op::None;
    _phase = Phase::Idle;
    _host.dump(current() != nullptr ? current()->debugName() : "idle");
}

void UiScreenRouter::resetVisuals()
{
    _host.resetOffsets();
}

void UiScreenRouter::startIncomingFadeIn()
{
    // Client order (BaseScene::onSceneEnter 0x1e39f20): the incoming screen is BUILT first, then fadeInStart
    // zeroes its children, then the update loop climbs them. Callers must run this after build().
    if (!_inFade)
    {
        _inFadeDone = true;
        return;
    }
    for (int i = 0; i < UiSlotHost::kSlotCount; ++i)
        if (fadesWithStep(i))
            _host.startFadeIn(i);
    _inFadeDone = false;
}

void UiScreenRouter::finishOut()
{
    if (_scrim != nullptr)
        _scrim->setOpacity(255);
    if (_op == Op::Change || _op == Op::Pop)
    {
        if (UiScreen* cur = currentMutable())
            callExit(cur);
        if (!_stack.empty())
            _stack.pop_back();
        if (_op == Op::Pop)
            restorePopOpacities();
        if (_op == Op::Change)
            _host.clearWork();
    }
    _host.resetOffsets();
    if (_op == Op::Pop)
        return;
    _stack.push_back(std::move(_pending));
    if (UiScreen* s = currentMutable())
    {
        s->build(_host);
        callEnter(s);
        if (_op == Op::Change)
            _host.snapshotTransparent();
        else if (_op == Op::Push)
            _host.snapshotTransparent(true);  // add incoming partial targets; keep parent's pre-out targets
        s->setInputEnabled(true);
        s->onSceneVisible(_host);
    }
    startIncomingFadeIn();
    if (UiScreen* s = currentMutable())
        s->setInputEnabled(true);
    // Set the incoming half's start state immediately, so the first drawn frame is at the travel origin.
    step(0.0f, 0.0f, false);
}

void UiScreenRouter::finishIn()
{
    commitIncomingRest();
    _host.resetOffsets();
    removeScrim();
    _pending      = Entry{};
    _op           = Op::None;
    _phase        = Phase::Idle;
    _active       = SlotTransition{};
    _outSlideWork = false;
    _outSlideSub  = false;
    _inSlideWork  = false;
    _inSlideSub   = false;
    _outFade      = false;
    _inFade       = false;
    _host.dump(current() != nullptr ? current()->debugName() : "idle");
}

void UiScreenRouter::commitIncomingRest()
{
    // Client slideInWorkLayer/slideInSubHeader MoveTo absolute 0; commit that rest position as the slot home.
    const float restX = -_host.origin().x;
    if (_inSlideWork)
        for (int i = 2; i <= 98; ++i)
            if (_host.slideEnabled(i))
            {
                const ax::Vec2 home = _host.slotHome(i);
                _host.setPosition(i, ax::Vec2{restX, home.y});
            }
    if (_inSlideSub)
    {
        const int id = _host.subHeaderSlot();
        for (int i = id; i <= id + 1; ++i)
        {
            const ax::Vec2 home = _host.slotHome(i);
            _host.setPosition(i, ax::Vec2{restX, home.y});
        }
    }
}

void UiScreenRouter::snapshotPopOpacities()
{
    _popOpacity.clear();
    snapshotNewPopOpacities();
}

void UiScreenRouter::snapshotNewPopOpacities()
{
    for (int i = 0; i < UiSlotHost::kSlotCount; ++i)
    {
        ax::Node* n = _host.peek(i);
        if (n == nullptr)
            continue;
        for (auto* child : n->getChildren())
        {
            const int op = _host.getNodeOpacity(child);
            if (op < 0)
                continue;
            bool seen = false;
            for (const OpacitySnapshot& snap : _popOpacity)
                if (snap.node.get() == child)
                {
                    seen = true;
                    break;
                }
            if (!seen)
                _popOpacity.push_back(OpacitySnapshot{ax::RefPtr<ax::Node>(child), op});
        }
    }
}

void UiScreenRouter::restorePopOpacities()
{
    for (const OpacitySnapshot& snap : _popOpacity)
        if (snap.node != nullptr && snap.node->getParent() != nullptr)
            _host.setNodeOpacity(snap.node.get(), snap.opacity);
    _popOpacity.clear();
}

void UiScreenRouter::finishPop()
{
    _host.resetOffsets();
    removeScrim();
    _popOpacity.clear();
    _pending      = Entry{};
    _op           = Op::None;
    _phase        = Phase::Idle;
    _active       = SlotTransition{};
    _outSlideWork = false;
    _outSlideSub  = false;
    _inSlideWork  = false;
    _inSlideSub   = false;
    _outFade      = false;
    _inFade       = false;
    if (UiScreen* s = currentMutable())
    {
        s->setInputEnabled(true);
        s->onSceneVisible(_host);
    }
    _host.dump(current() != nullptr ? current()->debugName() : "idle");
}

void UiScreenRouter::fadeOutStep()
{
    // The client steps EVERY fading slot each frame and ANDs the per-slot results (isChangeScene 0x1e3a984);
    // no short-circuit -- each slot's children must be stepped on every update.
    bool allDone = true;
    for (int i = 0; i < UiSlotHost::kSlotCount; ++i)
    {
        if (!fadesWithStep(i))
            continue;
        const bool done = _host.fadeOutStep(i, _active.fadeStep);
        allDone         = allDone && done;
    }
    _outFadeDone = allDone;
}

void UiScreenRouter::fadeInStep()
{
    bool allDone = true;
    for (int i = 0; i < UiSlotHost::kSlotCount; ++i)
    {
        if (!fadesWithStep(i))
            continue;
        const bool done = _host.fadeInStep(i, _active.fadeStep);
        allDone         = allDone && done;
    }
    _inFadeDone = allDone;
}

void UiScreenRouter::update(float dt)
{
    _host.update(dt);
    if (_phase == Phase::Idle)
        return;
    _elapsed += dt;
    _subElapsed += dt;
    const float p        = _active.duration <= 0.0f ? 1.0f : std::min(_elapsed / _active.duration, 1.0f);
    const float ps       = _active.subDuration <= 0.0f ? 1.0f : std::min(_subElapsed / _active.subDuration, 1.0f);
    const float scrimP   = _active.scrimFade <= 0.0f ? 1.0f : std::min(_elapsed / _active.scrimFade, 1.0f);
    const bool scrimDone = _active.scrimFade <= 0.0f || scrimP >= 1.0f;
    if (_phase == Phase::Out)
    {
        const bool workDone = !_outSlideWork || p >= 1.0f;
        const bool subDone  = !_outSlideSub || ps >= 1.0f;
        if (_op == Op::Pop)
            snapshotNewPopOpacities();
        if (_scrim != nullptr)
            _scrim->setOpacity(static_cast<unsigned char>(255.0f * scrimP + 0.5f));
        if (_outFade && !_outFadeDone)
            fadeOutStep();
        step(easeOut(p, _active.easeOut), easeOut(ps, _active.easeOut), true);
        if (workDone && subDone && (!_outFade || _outFadeDone) && scrimDone)
        {
            finishOut();
            if (_op == Op::Pop)
            {
                finishPop();
                return;
            }
            _phase      = Phase::In;
            _elapsed    = 0.0f;
            _subElapsed = 0.0f;
            _inFadeDone = !_inFade;
            step(0.0f, 0.0f, false);
        }
        return;
    }
    const bool workDone = !_inSlideWork || p >= 1.0f;
    const bool subDone  = !_inSlideSub || ps >= 1.0f;
    if (_scrim != nullptr)
        _scrim->setOpacity(static_cast<unsigned char>(255.0f * (1.0f - scrimP) + 0.5f));
    if (_inFade && !_inFadeDone)
        fadeInStep();
    step(easeOut(p, _active.easeIn), easeOut(ps, _active.easeIn), false);
    if (workDone && subDone && (!_inFade || _inFadeDone) && scrimDone)
        finishIn();
}

void UiScreenRouter::step(float eased, float subEased, bool outgoing)
{
    const bool workActive = outgoing ? _outSlideWork : _inSlideWork;
    const bool subActive  = outgoing ? _outSlideSub : _inSlideSub;
    const int subId       = _host.subHeaderSlot();
    for (int i = 0; i < UiSlotHost::kSlotCount; ++i)
    {
        const float baseX = _host.origin().x + _host.slotHome(i).x;
        if (i == subId || i == subId + 1)
        {
            float off = 0.0f;
            if (subActive)
                off = outgoing ? _active.subTravel * subEased : _active.subTravel * (1.0f - subEased) - baseX;
            _host.setSlotOffset(i, ax::Vec2{off, 0.0f});
            continue;
        }
        if (i >= 2 && i <= 98)
        {
            if (!workActive || !_host.slideEnabled(i))
            {
                _host.setSlotOffset(i, ax::Vec2{0.0f, 0.0f});
                continue;
            }
            // Outgoing MoveTo targets absolute W+100; incoming MoveTo targets absolute 0.
            const float off = outgoing ? (_active.travel.x - baseX) * eased : _active.travel.x * (1.0f - eased) - baseX;
            _host.setSlotOffset(i, ax::Vec2{off, 0.0f});
        }
    }
}
