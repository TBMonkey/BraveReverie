#include "UiSlotHost.h"

#include <cstdio>

// `_alpha` starts at 0 so a lazily created slot is not read as "opaque but unset"; `slot()` fixes it on
// creation. The arrays are value-initialised by their `{}`.
UiSlotHost::UiSlotHost(ax::Node* owner) : _owner(owner) {}

UiSlotHost::~UiSlotHost()
{
    for (auto* n : _slots)
        if (n != nullptr)
            n->removeFromParent();
}

ax::Node* UiSlotHost::slot(int id)
{
    if (id < 0 || id >= kSlotCount || _owner == nullptr)
        return nullptr;
    ax::Node*& n = _slots[id];
    if (n == nullptr)
    {
        n = ax::Node::create();
        n->setLocalZOrder(id);
        n->setCascadeOpacityEnabled(true);
        n->setCascadeColorEnabled(true);
        n->setPosition(_origin);
        _owner->addChild(n);
        _alpha[id] = 255;
    }
    return n;
}

ax::Node* UiSlotHost::peek(int id) const
{
    if (id < 0 || id >= kSlotCount)
        return nullptr;
    return _slots[id];
}

void UiSlotHost::setVisible(int id, bool on)
{
    if (ax::Node* n = peek(id))
        n->setVisible(on);
}

void UiSlotHost::setOpacity(int id, unsigned char alpha)
{
    if (id < 0 || id >= kSlotCount)
        return;
    _alpha[id] = alpha;
    if (ax::Node* n = _slots[id])
        n->setOpacity(alpha);
}

void UiSlotHost::setPosition(int id, const ax::Vec2& p)
{
    if (id < 0 || id >= kSlotCount)
        return;
    _home[id] = p;
    if (ax::Node* n = _slots[id])
        n->setPosition(_origin + p);
}

void UiSlotHost::offsetAll(const ax::Vec2& delta, const ax::Vec2& subHeaderDelta, float alphaScale)
{
    for (int i = 0; i < kSlotCount; ++i)
    {
        if (_slots[i] == nullptr)
            continue;
        // 0 is the ground; 104/106 are the shared header/footer. They are the same element on both screens
        // and stay put. The sub-header pair travels 424 px rather than the full width.
        if (i == 0 || i == 104 || i == 106)
            continue;
        const ax::Vec2 travel = (i == kSubHeaderSlot || i == kSubHeaderSlot + 1) ? subHeaderDelta : delta;
        _slots[i]->setPosition(_origin + _home[i] + travel);
        _slots[i]->setOpacity(static_cast<unsigned char>(_alpha[i] * alphaScale + 0.5f));
    }
}

void UiSlotHost::resetOffsets()
{
    for (int i = 0; i < kSlotCount; ++i)
    {
        if (_slots[i] == nullptr)
            continue;
        _slots[i]->setPosition(_origin + _home[i]);
        _slots[i]->setOpacity(_alpha[i]);
    }
}

void UiSlotHost::setOrigin(const ax::Vec2& origin)
{
    _origin = origin;
    for (int i = 0; i < kSlotCount; ++i)
        if (_slots[i] != nullptr)
            _slots[i]->setPosition(_origin + _home[i]);
}

void UiSlotHost::clearTeardownBand()
{
    for (int i = kTeardownFirst; i < kTeardownFirst + kTeardownCount; ++i)
        if (_slots[i] != nullptr)
            _slots[i]->removeAllChildren();
}

void UiSlotHost::clearSubHeader()
{
    for (int i = kSubHeaderSlot; i <= kSubHeaderSlot + 1; ++i)
        if (_slots[i] != nullptr)
            _slots[i]->removeAllChildren();
}

void UiSlotHost::clearAll()
{
    for (auto* n : _slots)
        if (n != nullptr)
            n->removeAllChildren();
}

int UiSlotHost::liveSlots() const
{
    int n = 0;
    for (int i = 0; i < kSlotCount; ++i)
        if (_slots[i] != nullptr && _slots[i]->getChildrenCount() > 0)
            ++n;
    return n;
}

void UiSlotHost::dump(const char* why) const
{
    printf("SLOTS: %s - %d live\n", why, liveSlots());
    for (int i = 0; i < kSlotCount; ++i)
    {
        const ax::Node* n = _slots[i];
        if (n == nullptr || n->getChildrenCount() == 0)
            continue;
        const ax::Vec2 p = n->getPosition();
        const bool moved = p.x != _home[i].x || p.y != _home[i].y;
        printf("SLOT: %-3d children=%-2d pos=(%.0f,%.0f)%s opacity=%u%s\n", i, static_cast<int>(n->getChildrenCount()),
               p.x, p.y, moved ? " *moved" : "", static_cast<unsigned>(n->getOpacity()),
               n->isVisible() ? "" : " hidden");
    }
    fflush(stdout);
}
