#include "UiInputSurface.h"

#include <algorithm>
#include <cstdio>
#include <utility>
#include <vector>

UiInputSurface::UiInputSurface(ax::Node* owner) : _owner(owner)
{
    if (_owner == nullptr)
        return;  // headless-only: no listener, the headless API still works
    // The client installs ONE listener per scene (setTouchEventDispatcher 0x1e3b7b8); nodes own none.
    _listener                = ax::PointerEventListener::create();
    _listener->onPointerDown = [this](ax::PointerEvent* e) -> bool {
        const ax::Vec2 p = _owner->convertToNodeSpace(e->getWorldPoint());
        return down(p.x, p.y) != -1;  // claim only what a target took (direct targets return kDirectSlot)
    };
    _listener->onPointerMove = [this](ax::PointerEvent* e) {
        const ax::Vec2 p = _owner->convertToNodeSpace(e->getWorldPoint());
        move(p.x, p.y);
    };
    _listener->onPointerUp = [this](ax::PointerEvent* e) {
        const ax::Vec2 p = _owner->convertToNodeSpace(e->getWorldPoint());
        up(p.x, p.y);
    };
    _listener->onPointerCancel = [this](ax::PointerEvent*) { cancel(); };
    _owner->getEventDispatcher()->addEventListenerWithSceneGraphPriority(_listener, _owner);
}

UiInputSurface::~UiInputSurface()
{
    // The surface must not outlive its owner (the lambdas capture `this`); removal ordering is the caller's.
    if (_listener != nullptr && _owner != nullptr)
        _owner->getEventDispatcher()->removeEventListener(_listener);
    if (_rack != nullptr && _rack->inputSurface() == this)
        _rack->setInputSurface(nullptr);
}

void UiInputSurface::attach(UiSlotHost* rack)
{
    if (_rack != nullptr && _rack->inputSurface() == this)
        _rack->setInputSurface(nullptr);
    _rack = rack;
    if (_rack != nullptr)
        _rack->setInputSurface(this);
}

void UiInputSurface::detachRack(UiSlotHost* rack)
{
    if (_rack == rack)
        _rack = nullptr;
}

bool UiInputSurface::underSlot(ax::Node* node) const
{
    if (_rack == nullptr || node == nullptr)
        return false;
    // Walk up to the owner: a slot node on the path means "under that slot" (the client only hit-tests
    // inside slots). The slot node itself is not registrable -- the client tests a slot's CHILDREN.
    for (ax::Node* p = node->getParent(); p != nullptr && p != _owner; p = p->getParent())
        for (int i = 0; i < UiSlotHost::kSlotCount; ++i)
            if (_rack->peek(i) == p)
                return true;
    return false;
}

void UiInputSurface::registerTarget(ax::Node* node, UiTouchTarget* target)
{
    if (node == nullptr || target == nullptr)
        return;
    if (!underSlot(node))
    {
        if (!_offRackReported)
        {
            _offRackReported = true;
            printf("INPUT: registerTarget ignored -- node is not under a rack slot (reported once)\n");
            fflush(stdout);
        }
        return;
    }
    _targets[node]        = target;
    _targetPriority[node] = 0;
}

void UiInputSurface::registerVisualTarget(ax::Node* node, UiTouchTarget* target, int priority)
{
    if (node == nullptr || target == nullptr)
        return;
    if (underSlot(node))
    {
        _targets[node]        = target;
        _targetPriority[node] = priority;
        return;
    }
    const auto it = _direct.find(node);
    if (it == _direct.end())
        _direct.emplace(node, DirectTarget{target, priority, _directOrder++});
    else
    {
        it->second.target   = target;
        it->second.priority = priority;
    }
}

void UiInputSurface::unregisterTarget(ax::Node* node)
{
    if (node == nullptr)
        return;
    _targets.erase(node);
    _targetPriority.erase(node);
    _direct.erase(node);
    if (node == _activeNode)  // the borrowed target may go away: never hold a dangling pointer
        clearActive();
}

void UiInputSurface::unregisterVisualTarget(ax::Node* node)
{
    unregisterTarget(node);
}

bool UiInputSurface::gatesOpen() const
{
    if (_disabledTouch || !_initialized)
        return false;
    return !_touchEnable || _touchEnable();
}

bool UiInputSurface::visibleInHierarchy(const ax::Node* node) const
{
    for (const ax::Node* p = node; p != nullptr; p = p->getParent())
    {
        if (!p->isVisible())
            return false;
        if (p == _owner)
            break;
    }
    return true;
}

void UiInputSurface::setDisabledTouch(bool on)
{
    _disabledTouch = on;
}

bool UiInputSurface::isDisabledTouch() const
{
    return _disabledTouch;
}

void UiInputSurface::setInitialized(bool on)
{
    _initialized = on;
    if (_listener != nullptr)
        _listener->setEnabled(on);
}

bool UiInputSurface::isInitialized() const
{
    return _initialized;
}

void UiInputSurface::setTouchEnableCallback(std::function<bool()> cb)
{
    _touchEnable = std::move(cb);
}

void UiInputSurface::clearActive()
{
    _active       = false;
    _activeSlot   = -1;
    _activeNode   = nullptr;
    _activeTarget = nullptr;
}

bool UiInputSurface::hasActive() const
{
    return _active;
}

int UiInputSurface::activeSlot() const
{
    return _activeSlot;
}

ax::Node* UiInputSurface::activeNode() const
{
    return _activeNode;
}

bool UiInputSurface::isTouchLayerClip(float designX, float designY, int slot) const
{
    return _rack != nullptr && _rack->clipContains(slot, designX, designY);
}

ax::Vec2 UiInputSurface::localOf(ax::Node* node, float x, float y) const
{
    const ax::Vec2 world = _owner != nullptr ? _owner->convertToWorldSpace(ax::Vec2{x, y}) : ax::Vec2{x, y};
    return node->convertToNodeSpace(world);
}

int UiInputSurface::subtreePriority(ax::Node* node) const
{
    if (node == nullptr)
        return 0;
    const auto it = _targets.find(node);
    if (it != _targets.end())
    {
        const auto pr = _targetPriority.find(node);
        return node->isVisible() && pr != _targetPriority.end() ? std::max(0, pr->second) : 0;
    }
    int best = 0;
    for (auto* child : node->getChildren())
        best = std::max(best, subtreePriority(child));
    return best;
}

// Client walk 0x1e3afb8/0x1e3b074: children FORWARD; leaf isVisible only. Host bridge: positive priorities first.
ax::Node* UiInputSurface::walkChildren(ax::Node* container, const ax::Vec2& world) const
{
    std::vector<ax::Node*> ordered(container->getChildren().begin(), container->getChildren().end());
    bool anyPriority = false;
    for (auto* child : ordered)
        if (subtreePriority(child) > 0)
        {
            anyPriority = true;
            break;
        }
    if (anyPriority)
        std::stable_sort(ordered.begin(), ordered.end(),
                         [this](ax::Node* a, ax::Node* b) { return subtreePriority(a) > subtreePriority(b); });
    for (auto* child : ordered)
    {
        if (child == nullptr)
            continue;
        const auto it = _targets.find(child);
        if (it != _targets.end())
        {
            if (!child->isVisible())
                continue;
            if (it->second->touchDown(child->convertToNodeSpace(world)))
                return child;
            continue;  // declined: keep walking (host mapping of the geometric test)
        }
        if (child->getChildrenCount() > 0)
        {
            if (ax::Node* hit = walkChildren(child, world))
                return hit;
        }
    }
    return nullptr;
}

ax::Node* UiInputSurface::hitTestDirect(const ax::Vec2& world, int& slotOut) const
{
    struct Candidate
    {
        ax::RefPtr<ax::Node> node;
        UiTouchTarget* target = nullptr;
        int priority          = 0;
        unsigned long order   = 0;
    };
    std::vector<Candidate> candidates;
    candidates.reserve(_direct.size());
    for (const auto& entry : _direct)
        candidates.push_back(Candidate{ax::RefPtr<ax::Node>(entry.first), entry.second.target, entry.second.priority,
                                       entry.second.order});
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
        if (a.priority != b.priority)
            return a.priority > b.priority;
        return a.order > b.order;
    });
    for (const Candidate& candidate : candidates)
    {
        ax::Node* node = candidate.node.get();
        if (node == nullptr || !visibleInHierarchy(node))
            continue;
        const auto live = _direct.find(node);
        if (live == _direct.end() || live->second.target != candidate.target)
            continue;
        if (candidate.target != nullptr && candidate.target->touchDown(node->convertToNodeSpace(world)))
        {
            slotOut = kDirectSlot;
            return node;
        }
    }
    return nullptr;
}

ax::Node* UiInputSurface::hitTest(float x, float y, int& slotOut) const
{
    slotOut              = -1;
    const ax::Vec2 world = _owner != nullptr ? _owner->convertToWorldSpace(ax::Vec2{x, y}) : ax::Vec2{x, y};
    for (int id = 0; id < UiSlotHost::kSlotCount; ++id)
    {
        ax::Node* slotNode = _rack != nullptr ? _rack->peek(id) : nullptr;
        // Client: layer isVisible + ScrlLayer::isActive (0x1e3ae50/0x1e3aeb4).
        if (slotNode == nullptr || !slotNode->isVisible() || (_rack != nullptr && !_rack->isActive(id)))
            continue;
        if (ax::Node* hit = walkChildren(slotNode, world))
        {
            slotOut = id;
            return hit;
        }
    }
    return hitTestDirect(world, slotOut);  // host bridge for direct modes (battle/unit detail)
}

int UiInputSurface::down(float x, float y)
{
    const bool enabled = _touchEnable ? _touchEnable() : true;
    if (_disabledTouch || !_initialized || !enabled)
    {
        printf("INPUT: down (%.0f,%.0f) -> gated (disabled=%d initialized=%d enable=%d)\n", x, y,
               _disabledTouch ? 1 : 0, _initialized ? 1 : 0, enabled ? 1 : 0);
        fflush(stdout);
        return -1;
    }
    int slot      = -1;
    ax::Node* hit = hitTest(x, y, slot);
    if (hit == nullptr)
    {
        printf("INPUT: down (%.0f,%.0f) -> miss\n", x, y);
        fflush(stdout);
        return -1;
    }
    UiTouchTarget* target = nullptr;
    if (slot == kDirectSlot)
    {
        const auto it = _direct.find(hit);
        if (it != _direct.end())
            target = it->second.target;
    }
    else
    {
        const auto it = _targets.find(hit);
        if (it != _targets.end())
            target = it->second;
    }
    if (target == nullptr)
    {
        printf("INPUT: down (%.0f,%.0f) -> target vanished during touchDown\n", x, y);
        fflush(stdout);
        return -1;
    }
    _active       = true;
    _activeSlot   = slot;
    _activeNode   = hit;
    _activeTarget = target;
    if (slot == kDirectSlot)
        printf("INPUT: down (%.0f,%.0f) -> direct\n", x, y);
    else
        printf("INPUT: down (%.0f,%.0f) -> slot %d\n", x, y, slot);
    fflush(stdout);
    return slot;
}

void UiInputSurface::move(float x, float y)
{
    if (!gatesOpen() || !_active)
        return;
    _activeTarget->touchMove(localOf(_activeNode, x, y));
}

void UiInputSurface::up(float x, float y)
{
    if (!gatesOpen() || !_active)
        return;
    _activeTarget->touchUp(localOf(_activeNode, x, y));
    clearActive();
}

void UiInputSurface::cancel()
{
    if (!gatesOpen() || !_active)
        return;
    _activeTarget->touchCancel();
    clearActive();
}
