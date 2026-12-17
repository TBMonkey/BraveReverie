#include "UiSlotHost.h"

#include "UiInputSurface.h"
#include "Resolution.h"
#include "core/UiChrome.h"
#include "core/UiScene.h"
#include "axmol/2d/ParticleSystem.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

UiSlotNode* UiSlotNode::create(UiSlotHost* host)
{
    auto* node = new UiSlotNode();
    if (node != nullptr && node->init())
    {
        node->host = host;
        node->autorelease();
        return node;
    }
    delete node;
    return nullptr;
}

// `_alpha` starts at 255 so `setOpacity` before a slot's lazy creation is preserved, not overwritten by
// `slot()`. Slide-enable defaults true; the arrays are value-initialised by their `{}`.
UiSlotHost::UiSlotHost(ax::Node* owner) : _owner(owner)
{
    _alpha.fill(255);
    _slideEnable.fill(true);
    _active.fill(true);
    _clip.fill(ax::Rect(0.0f, 0.0f, probeResW(), probeResH()));
    _chrome = std::make_unique<UiChrome>(*this);
}

UiChrome& UiSlotHost::chrome()
{
    return *_chrome;
}

const UiChrome& UiSlotHost::chrome() const
{
    return *_chrome;
}

void UiSlotHost::update(float dt)
{
    if (_chrome != nullptr)
        _chrome->update(dt);
}

void UiSlotHost::applySlot(int id)
{
    if (id < 0 || id >= kSlotCount)
        return;
    ax::Node* n = _slots[id];
    if (n == nullptr)
        return;
    n->setPosition(_origin + _home[id] + _offset[id]);
    // The container's opacity is the screen's own; the fade steps each child, never scales the container.
    n->setOpacity(_alpha[id]);
}

UiSlotHost::~UiSlotHost()
{
    _chrome.reset();
    for (auto* n : _slots)
        if (n != nullptr)
            n->removeFromParent();
    if (_inputSurface != nullptr)
    {
        _inputSurface->detachRack(this);
        _inputSurface = nullptr;
    }
}

namespace
{
bool recognizedFadeNode(const ax::Node* node)
{
    if (node == nullptr)
        return false;
    return dynamic_cast<const UiScene*>(node) != nullptr || dynamic_cast<const ax::Sprite*>(node) != nullptr ||
           dynamic_cast<const ax::Label*>(node) != nullptr ||
           dynamic_cast<const ax::SpriteBatchNode*>(node) != nullptr ||
           dynamic_cast<const ax::LayerColor*>(node) != nullptr || node->isCascadeOpacityEnabled();
}

bool gameSpriteLike(const ax::Node* node)
{
    return node != nullptr && dynamic_cast<const ax::Sprite*>(node) != nullptr &&
           dynamic_cast<const ax::SpriteBatchNode*>(node) == nullptr;
}

unsigned char clampOpacity(int opacity)
{
    return static_cast<unsigned char>(std::max(0, std::min(255, opacity)));
}

// Axmol Node cascade opacity defaults OFF; enable it across the fade tree so plain-Node composites
// (UnitDisplay, VisionCardUI, EdgeAnime, SS5) pass the slot fade to their leaf sprites.
void enableCascadeTree(ax::Node* node)
{
    if (node == nullptr)
        return;
    if (!node->isCascadeOpacityEnabled())
        node->setCascadeOpacityEnabled(true);
    for (auto* child : node->getChildren())
        enableCascadeTree(child);
}
}  // namespace

int UiSlotHost::getNodeOpacity(const ax::Node* node) const
{
    if (!recognizedFadeNode(node))
        return -1;
    return static_cast<int>(node->getOpacity());
}

void UiSlotHost::setNodeOpacity(ax::Node* node, int opacity)
{
    if (!recognizedFadeNode(node))
        return;
    enableCascadeTree(node);
    node->setOpacity(clampOpacity(opacity));
}

void UiSlotHost::setDefaultOpacity(ax::Node* node, int opacity)
{
    if (node == nullptr)
        return;
    if (opacity >= 255)
    {
        _defaultOpacity.erase(node);
        return;
    }
    const auto it = _defaultOpacity.find(node);
    if (it == _defaultOpacity.end())
        _defaultOpacity.emplace(node, NodeMeta{ax::RefPtr<ax::Node>(node), clampOpacity(opacity)});
    else
        it->second.value = clampOpacity(opacity);
}

int UiSlotHost::defaultOpacity(const ax::Node* node) const
{
    const auto it = _defaultOpacity.find(node);
    return it == _defaultOpacity.end() ? 255 : it->second.value;
}

void UiSlotHost::snapshotTransparent(bool addOnly, bool includeOpaque)
{
    for (int id = 0; id < kSlotCount; ++id)
    {
        if (id == 185)
            continue;
        ax::Node* layer = peek(id);
        if (layer == nullptr || !layer->isVisible() || layer->getChildrenCount() == 0)
            continue;
        for (auto* child : layer->getChildren())
        {
            const int op = getNodeOpacity(child);
            if (op < 0 || (!includeOpaque && op >= 255))
                continue;
            const auto it = _transparent.find(child);
            if (it != _transparent.end())
            {
                if (!addOnly)
                    it->second.value = op;
                continue;
            }
            _transparent.emplace(child, NodeMeta{ax::RefPtr<ax::Node>(child), op});
        }
    }
}

void UiSlotHost::clearTransparentList()
{
    _transparent.clear();
}

ax::Node* UiSlotHost::slot(int id)
{
    if (id < 0 || id >= kSlotCount || _owner == nullptr)
        return nullptr;
    ax::Node*& n = _slots[id];
    if (n == nullptr)
    {
        n = UiSlotNode::create(this);
        if (n == nullptr)
            return nullptr;
        n->setLocalZOrder(id);
        n->setCascadeOpacityEnabled(true);
        n->setCascadeColorEnabled(true);
        _owner->addChild(n);
    }
    applySlot(id);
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

void UiSlotHost::setActive(int id, bool on)
{
    if (id >= 0 && id < kSlotCount)
        _active[id] = on;
}

bool UiSlotHost::isActive(int id) const
{
    return id >= 0 && id < kSlotCount && _active[id];
}

void UiSlotHost::setOpacity(int id, unsigned char alpha)
{
    if (id < 0 || id >= kSlotCount)
        return;
    _alpha[id] = alpha;
    applySlot(id);
}

void UiSlotHost::setPosition(int id, const ax::Vec2& p)
{
    if (id < 0 || id >= kSlotCount)
        return;
    _home[id] = p;
    applySlot(id);
}

ax::Vec2 UiSlotHost::slotHome(int id) const
{
    if (id < 0 || id >= kSlotCount)
        return {};
    return _home[id];
}

void UiSlotHost::setClipRect(int id, const ax::Rect& rect)
{
    if (id >= 0 && id < kSlotCount)
        _clip[id] = rect;
}

ax::Rect UiSlotHost::clipRect(int id) const
{
    if (id < 0 || id >= kSlotCount)
        return {};
    return _clip[id];
}

bool UiSlotHost::clipContains(int id, float designX, float designY) const
{
    if (id < 0 || id >= kSlotCount)
        return false;
    return _clip[id].containsPoint(ax::Vec2{designX, designY});
}

void UiSlotHost::setScrollPosition(int id, const ax::Vec2& p)
{
    if (id < 0 || id >= kSlotCount)
        return;
    _scroll[id] = p;
}

ax::Vec2 UiSlotHost::scrollPosition(int id) const
{
    if (id < 0 || id >= kSlotCount)
        return {};
    return _scroll[id];
}

void UiSlotHost::setSlideEnable(int id, bool on)
{
    if (id < 0 || id >= kSlotCount)
        return;
    _slideEnable[id] = on;
}

bool UiSlotHost::slideEnabled(int id) const
{
    if (id < 0 || id >= kSlotCount)
        return false;
    return _slideEnable[id];
}

void UiSlotHost::setSubHeaderSlot(int id)
{
    if (id >= 0 && id < kSlotCount)
        _subHeaderSlot = id;
}

void UiSlotHost::setSlotOffset(int id, const ax::Vec2& delta)
{
    if (id < 0 || id >= kSlotCount)
        return;
    _offset[id] = delta;
    applySlot(id);
}

bool UiSlotHost::fadeOutStep(int id, int step)
{
    // GameLayer::fadeOut 0x1f147a8: 185/invisible/empty are done no-ops; each child's own opacity steps toward
    // 0 (a child at 0 is skipped; unknown types are -1, setNodeOpacity no-ops and done reads true).
    if (id == 185)
        return true;
    ax::Node* n = peek(id);
    if (n == nullptr || !n->isVisible() || n->getChildrenCount() == 0)
        return true;
    bool allDone = true;
    for (auto* child : n->getChildren())
    {
        if (child == nullptr)
            continue;
        const int op = getNodeOpacity(child);
        if (op == 0)
            continue;
        const int next = op - step;
        allDone        = allDone && (next < 1);
        setNodeOpacity(child, std::max(0, next));
    }
    if (allDone)
        _fadeActive = false;
    return allDone;
}

bool UiSlotHost::fadeInStep(int id, int step)
{
    // GameLayer::fadeIn 0x1f14910 (wrapper 0x1f14908 passes bool=true): target is the snapshot NodeStatus
    // opacity else 255; a Sprite with default opacity < 255 is done at that default; unknown types are skipped.
    if (id == 185)
        return true;
    ax::Node* n = peek(id);
    if (n == nullptr || !n->isVisible() || n->getChildrenCount() == 0)
        return true;
    bool allDone = true;
    for (auto* child : n->getChildren())
    {
        if (child == nullptr)
            continue;
        const int current = getNodeOpacity(child);
        if (current < 0)
            continue;
        int target    = 255;
        const auto it = _transparent.find(child);
        if (it != _transparent.end())
            target = it->second.value;
        const int stepped = current + step;
        const int val     = std::min(stepped, target);
        bool done         = true;
        if (gameSpriteLike(child) && defaultOpacity(child) < 255)
            done = defaultOpacity(child) <= val;
        else
            done = target <= stepped;
        allDone = allDone && done;
        setNodeOpacity(child, val);
    }
    if (allDone)
        _fadeActive = false;
    return allDone;
}

void UiSlotHost::startFadeIn(int id)
{
    // GameLayer::fadeInStart 0x1f14888: every direct child to 0 (no visibility gate).
    if (id == 185)
        return;
    ax::Node* n = peek(id);
    if (n == nullptr || n->getChildrenCount() == 0)
        return;
    for (auto* child : n->getChildren())
        if (child != nullptr)
            setNodeOpacity(child, 0);
    _fadeActive = true;
}

void UiSlotHost::startFadeOut(int id)
{
    // GameLayer::fadeOutStart 0x1f146ec: hides ParticleSystem direct children, then sets the fade flag.
    if (id == 185)
        return;
    ax::Node* n = peek(id);
    if (n == nullptr || n->getChildrenCount() == 0)
        return;
    for (auto* child : n->getChildren())
        if (auto* particles = dynamic_cast<ax::ParticleSystem*>(child))
            particles->setVisible(false);
    _fadeActive = true;
}

void UiSlotHost::offsetAll(const ax::Vec2& delta, const ax::Vec2& subHeaderDelta)
{
    for (int i = 0; i < kSlotCount; ++i)
    {
        if (_slots[i] == nullptr)
            continue;
        // Client slide: work 2..98 (skip subHeader id + slide-disabled), sub-header pair {id,id+1} by -424.
        if (i == _subHeaderSlot || i == _subHeaderSlot + 1)
            _offset[i] = subHeaderDelta;
        else if (i >= 2 && i <= 98 && _slideEnable[i])
            _offset[i] = delta;
        applySlot(i);
    }
}

void UiSlotHost::resetOffsets()
{
    for (int i = 0; i < kSlotCount; ++i)
    {
        if (i == UiChrome::kHeaderSlot || i == UiChrome::kFooterSlot || i == UiChrome::kStatusBarSlot)
            continue;
        _offset[i] = ax::Vec2{0.0f, 0.0f};
        applySlot(i);
    }
}

void UiSlotHost::setOrigin(const ax::Vec2& origin)
{
    _origin = origin;
    for (int i = 0; i < kSlotCount; ++i)
        applySlot(i);
}

void UiSlotHost::clearWork()
{
    // GameLayer::clearWork 0x1f14e50 -> clear(id,true) 0x1f14eb8 for 0..103 except 1/100.
    clearTransparentList();
    for (int i = 0; i <= 103; ++i)
    {
        if (i == 1 || i == 100 || _slots[i] == nullptr)
            continue;
        clearSlot(i);
    }
}

void UiSlotHost::stopWorkActions()
{
    // `BaseScene::changeScene` 0x1e3b460: for non-empty slots 2..99, stop grandchildren then child, skip
    // nonstop-list nodes and their descendants, then stop the layer itself; push (+0x379) skips all of it.
    const auto nonstop = [this](ax::Node* n) { return _nonstopAction && _nonstopAction(n); };
    for (int i = 2; i <= 99; ++i)
    {
        ax::Node* layer = _slots[i];
        if (layer == nullptr || layer->getChildrenCount() == 0)
            continue;
        for (auto* child : layer->getChildren())
        {
            if (child == nullptr || nonstop(child))
                continue;
            for (auto* grand : child->getChildren())
            {
                if (grand != nullptr && !nonstop(grand))
                    grand->stopAllActions();
            }
            child->stopAllActions();
        }
        layer->stopAllActions();
    }
}

void UiSlotHost::forgetDirectChildren(ax::Node* layer)
{
    if (layer == nullptr)
        return;
    for (auto* child : layer->getChildren())
    {
        if (child == nullptr)
            continue;
        _transparent.erase(child);
        _defaultOpacity.erase(child);
    }
}

void UiSlotHost::clearSlot(int id)
{
    if (id < 0 || id >= kSlotCount)
        return;
    removeMask(id);
    _home[id]   = ax::Vec2{0.0f, 0.0f};
    _offset[id] = ax::Vec2{0.0f, 0.0f};
    _scroll[id] = ax::Vec2{0.0f, 0.0f};
    _active[id] = true;
    _clip[id]   = ax::Rect(0.0f, 0.0f, probeResW(), probeResH());
    if (_slots[id] != nullptr)
    {
        forgetDirectChildren(_slots[id]);
        _slots[id]->removeAllChildren();
        _slots[id]->setVisible(true);
        applySlot(id);
    }
    if (_chrome != nullptr)
        _chrome->onSlotCleared(id);
}

void UiSlotHost::clearRange(int first, int last)
{
    if (first < 0)
        first = 0;
    if (last >= kSlotCount)
        last = kSlotCount - 1;
    for (int i = first; i <= last; ++i)
        clearSlot(i);
}

void UiSlotHost::clearSubHeader()
{
    clearRange(_subHeaderSlot, _subHeaderSlot + 1);
}

void UiSlotHost::clearAll()
{
    if (_chrome != nullptr)
    {
        _chrome->clearHeader();
        _chrome->clearFooter();
        _chrome->clearTicker();
    }
    removeMask();
    for (int i = 0; i < kSlotCount; ++i)
    {
        if (_slots[i] == nullptr)
            continue;
        forgetDirectChildren(_slots[i]);
        _slots[i]->removeAllChildren();
    }
    clearTransparentList();
}

ax::Node* UiSlotHost::setMask(const std::string& key,
                              int layerId,
                              const ax::Rect& rect,
                              const ax::Color32& color,
                              int localZ,
                              int opacity)
{
    if (key.empty() || layerId < 0 || layerId >= kSlotCount)
        return nullptr;
    const auto existing = _masks.find(key);
    if (existing != _masks.end())
        return existing->second.node.get();
    ax::Node* layer = slot(layerId);
    if (layer == nullptr)
        return nullptr;
    auto* mask = ax::LayerColor::create(ax::Color32(color.r, color.g, color.b, 255), std::max(0.0f, rect.size.width),
                                        std::max(0.0f, rect.size.height));
    if (mask == nullptr)
        return nullptr;
    mask->setAnchorPoint({0.0f, 0.0f});
    mask->setPosition(rect.origin);
    mask->setOpacity(clampOpacity(opacity));
    mask->setLocalZOrder(localZ);
    layer->addChild(mask);
    _masks.emplace(key, MaskEntry{ax::RefPtr<ax::Node>(mask), layerId});
    _masked[layerId] = true;
    return mask;
}

ax::Node* UiSlotHost::findMask(const std::string& key) const
{
    const auto it = _masks.find(key);
    return it == _masks.end() ? nullptr : it->second.node.get();
}

void UiSlotHost::removeMask(int layerId)
{
    if (layerId < 0 || layerId >= kSlotCount)
        return;
    for (auto it = _masks.begin(); it != _masks.end();)
    {
        if (it->second.layer == layerId)
        {
            if (it->second.node != nullptr)
                it->second.node->removeFromParent();
            it = _masks.erase(it);
        }
        else
            ++it;
    }
    _masked[layerId] = false;
}

void UiSlotHost::removeMask()
{
    for (int i = 0; i < kSlotCount; ++i)
        removeMask(i);
}

void UiSlotHost::removeMask(const std::string& key)
{
    const auto it = _masks.find(key);
    if (it == _masks.end())
        return;
    if (it->second.node != nullptr)
        it->second.node->removeFromParent();
    _masks.erase(it);
}

bool UiSlotHost::isMasked(int layerId) const
{
    return layerId >= 0 && layerId < kSlotCount && _masked[layerId];
}

int UiSlotHost::nextMaskTag() const
{
    int best = 0;
    for (const auto& [key, entry] : _masks)
    {
        (void)entry;
        const int v = std::atoi(key.c_str());
        best        = std::max(best, v);
    }
    return best + 1;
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
