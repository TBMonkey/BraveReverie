// UiInputSurface -- the client's input surface (InterfaceLayer) as a host core: ONE pointer listener on the
// owner, hit-testing in the client's slot order, one active gesture. Contract (libgame.so, binscan-verified):
// slots 0..185 ASCENDING first-hit-wins (getTouchNode 0x1e3afb8); within a slot, children FORWARD with the
// tag rule (getTag 0x2b8: {0,-1} container -> recurse when it has children; >=1 leaf -> test only, 0x1e3b074);
// per-node gates = leaf isVisible + ScrlLayer active + layer isVisible + scene countdown/pending (0x1e3ae50);
// began/moved/ended/cancelled gates = +0x3d8, isInitialize, runningActions (not cancel), isTouchEnable
// (0x1f170b0/0x1f17688/0x1f178a0/0x1f17ca0); moved/ended/cancelled route the recorded touch. Host deviations:
// single gesture; direct targets (battle/unit-detail bridge) are hit after slots by priority.

#pragma once

// Engine umbrella from core is base-layer (ClientText.h precedent); MainScene.h is app-layer debt, not
// repeated here -- UiSlotHost.h carries it for the rest of core.
#include "axmol/axmol.h"

#include "UiSlotHost.h"

#include <functional>
#include <map>

/** A registered touch target. `local` is the point in the target node's LOCAL design space (y-up, the same
 *  space as UiScene::handleTouchAt). touchDown's return decides consumption; the surface only routes. */
class UiTouchTarget
{
public:
    virtual ~UiTouchTarget()                      = default;
    virtual bool touchDown(const ax::Vec2& local) = 0;
    virtual void touchMove(const ax::Vec2& local) {}
    virtual void touchUp(const ax::Vec2& local) {}
    virtual void touchCancel() {}
};

class UiInputSurface
{
public:
    /** A null owner installs no listener (headless-only); the surface must not outlive the owner -- the
     *  listener lambdas capture `this`, the same ordering rule as UiScene's per-screen listener. */
    explicit UiInputSurface(ax::Node* owner);
    ~UiInputSurface();

    void attach(UiSlotHost* rack);
    // Called by ~UiSlotHost so the surface never dereferences a destroyed rack.
    void detachRack(UiSlotHost* rack);
    /** Borrowed: node and target must outlive the registration. The node must live under a slot of the rack
     *  (the client only hit-tests nodes inside slots); anything else is ignored and reported once. */
    void registerTarget(ax::Node* node, UiTouchTarget* target);
    void unregisterTarget(ax::Node* node);
    /** Slot target when the node is under a rack slot; otherwise a direct target (host bridge for direct modes).
     *  Higher priority wins; ties go to the later registration. Unlike `registerTarget`, off-slot is allowed. */
    void registerVisualTarget(ax::Node* node, UiTouchTarget* target, int priority = 0);
    void unregisterVisualTarget(ax::Node* node);
    static constexpr int kDirectSlot = -2;

    // InterfaceLayer+0x3d8 disableTouch and the BaseScene::isInitialize gate; the caller composes
    // GameScene::isTouchEnable 0x1e88e54's inputs (running actions, transitions, http) into the callback.
    void setDisabledTouch(bool on);
    bool isDisabledTouch() const;
    void setInitialized(bool on);
    bool isInitialized() const;
    /** Default: allow. Set a predicate for the client's isTouchEnable + running-action gates. */
    void setTouchEnableCallback(std::function<bool()> cb);

    // Headless design-space API (y-up, owner space). down returns the hit slot id or -1 and records the
    // active target/slot; a closed gate leaves no state. move/up/cancel route to the active target only and
    // are no-ops without one; up/cancel clear it. One gesture at a time (host gap: no multi-touch).
    int down(float designX, float designY);
    void move(float designX, float designY);
    void up(float designX, float designY);
    void cancel();
    bool hasActive() const;
    int activeSlot() const;
    bool activeIsDirect() const { return _activeSlot == kDirectSlot; }
    ax::Node* activeNode() const;
    // GameScene::isTouchLayerClip 0x1e88164: the per-layer clip-rect test (design-space point).
    bool isTouchLayerClip(float designX, float designY, int slot) const;

private:
    bool underSlot(ax::Node* node) const;
    bool gatesOpen() const;
    bool visibleInHierarchy(const ax::Node* node) const;
    int subtreePriority(ax::Node* node) const;
    ax::Node* walkChildren(ax::Node* container, const ax::Vec2& world) const;
    ax::Node* hitTest(float x, float y, int& slotOut) const;
    ax::Node* hitTestDirect(const ax::Vec2& world, int& slotOut) const;
    ax::Vec2 localOf(ax::Node* node, float x, float y) const;
    void clearActive();

    struct DirectTarget
    {
        UiTouchTarget* target = nullptr;
        int priority          = 0;
        unsigned long order   = 0;
    };
    ax::Node* _owner  = nullptr;
    UiSlotHost* _rack = nullptr;
    std::map<ax::Node*, UiTouchTarget*> _targets;
    std::map<ax::Node*, int> _targetPriority;
    std::map<ax::Node*, DirectTarget> _direct;
    unsigned long _directOrder          = 0;
    ax::PointerEventListener* _listener = nullptr;
    bool _disabledTouch                 = false;
    bool _initialized                   = true;
    bool _offRackReported               = false;
    std::function<bool()> _touchEnable;
    bool _active                 = false;
    int _activeSlot              = -1;
    ax::Node* _activeNode        = nullptr;
    UiTouchTarget* _activeTarget = nullptr;
};
