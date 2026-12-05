// UiScreenRouter -- the client's scene verbs on a modern carrier.
// A screen here is a CONTROLLER that fills slots, not a Scene: that is the whole of departure D-8.
// The router BORROWS screens and never deletes them, so a screen may be a member of its owner. The verbs
// mirror BaseScene's (change / push / pop) and the runner mirrors the client's own order -- park, animate,
// empty the teardown band, mount the next -- but the adoption step is gone, because nothing re-parents.
// The client's numbers behind those verbs: docs/design/runtime/README.md (the lifecycle walk).

#pragma once

#include "UiSlotHost.h"

#include <vector>

class UiScreen
{
public:
    virtual ~UiScreen()                   = default;
    virtual const char* debugName() const = 0;
    // The per-screen title identity (slot 100). Recorded for the screens' own use; the transition does NOT
    // branch on it -- the client's `slideOutSubHeader` slides the bar whatever the next screen's title is.
    virtual const char* subHeaderKey() const { return ""; }
    virtual void build(UiSlotHost& host) = 0;
    virtual void teardown(UiSlotHost& host) {}
};

// The client's SCENE CHANGE (onSceneChange 0x1e79258 -> slideOutWorkLayer 0x1e793f8 + slideOutSubHeader
// 0x1e7959c): layers 2..98 but the sub-header -> +W+100 over `(W+100)*0.002*0.125` s; layer 100 -> -424 over
// `424*0.002/6` s; out eases 1.0 (`pow(t,1/rate)`), in 3.5, no fade. Slots 0/104/106 never move.
struct SlotTransition
{
    float duration    = 0.185f;   // work: (640 + 100) * 0.002 * 0.125
    float subDuration = 0.1413f;  // sub-header: 424 * 0.002 / 6
    ax::Vec2 travel   = {740.0f, 0.0f};
    bool fade         = false;
    float easeOut     = 1.0f;  // the outgoing half's EaseOut rate
    float easeIn      = 3.5f;  // the incoming half's
};

class UiScreenRouter
{
public:
    explicit UiScreenRouter(ax::Node* owner);

    void changeScreen(UiScreen* next, bool animate);
    void setTransition(const SlotTransition& spec) { _spec = spec; }
    void update(float dt);

    bool isTransitioning() const { return _phase != Phase::Idle; }
    const UiScreen* current() const { return _current; }
    UiSlotHost& host() { return _host; }

private:
    enum class Phase
    {
        Idle,
        Out,
        In
    };

    void finishOut();
    // `eased` is the EaseOut-mapped progress for the half being drawn; `sub` its own (shorter) progress.
    void step(float eased, float subEased, bool outgoing);

    UiSlotHost _host;
    SlotTransition _spec{};
    UiScreen* _current = nullptr;
    UiScreen* _pending = nullptr;
    Phase _phase       = Phase::Idle;
    float _elapsed     = 0.0f;
    float _subElapsed  = 0.0f;
};
