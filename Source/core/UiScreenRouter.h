// UiScreenRouter -- the host controller for the client's screen stack and transitions.
// One persistent rack (UiSlotHost) across screens; change/push/pop mirror BaseScene's verbs. The client's
// slide/fade numbers are data; a change stops work actions and clearWork() clears the screens' work band.
#pragma once

#include "UiSlotHost.h"

#include <memory>
#include <vector>

class UiScreenRegistry;

// Per-screen slide flags: GameScene +0x450 work and +0x451 sub-header, both zero by default and opted in by
// the screen's initialize/onSceneVisible (e.g. ShopTopScene::onSceneVisible).
struct UiSlideFlags
{
    bool work      = false;
    bool subHeader = false;
};

class UiScreen
{
public:
    virtual ~UiScreen()                   = default;
    virtual const char* debugName() const = 0;
    virtual int sceneId() const { return 0; }
    virtual const char* subHeaderKey() const { return ""; }
    virtual void build(UiSlotHost& host) = 0;
    /** Called before Change/Pop tears the screen out. A PUSHED screen owns removing the nodes it added in
     *  `build` (parent content shares the rack and is not cleared on push/pop); Change then calls clearWork(). */
    virtual void teardown(UiSlotHost& host) {}
    virtual void setInputEnabled(bool) {}
    /** The screen's opt-in slide flags (+0x450/+0x451); the router ANDs them with SlotTransition. */
    virtual UiSlideFlags slideFlags() const { return {}; }
    /** Client BaseScene::setFadeIn(bool) 0x1e3a9c4 (+0x38f): request an incoming 20-step fade when not sliding. */
    virtual bool fadeInOnEnter() const { return false; }
    // Lifecycle hooks (BaseScene/GameScene onSceneVisible 0x1e78e24, onSceneChange 0x1e79258,
    // onSceneInitialize 0x1e78780, onSceneInvisible 0x1e79124, onScenePush 0x1e3a050).
    virtual void onEnter(UiSlotHost&) {}
    virtual void onExit(UiSlotHost&) {}
    virtual void onSceneInitialize(UiSlotHost&) {}
    virtual void onSceneVisible(UiSlotHost&) {}
    virtual void onSceneInvisible(UiSlotHost&) {}
    virtual void onSceneChange(UiSlotHost&) {}
    virtual void onScenePush(UiSlotHost&) {}
};

// Default = client GameScene work-band slide (no fade: onSceneChange clears +0x391 before sliding).
// fadeStep selects the fade path (GameLayer::fadeOut/fadeIn 0x1f147a8/0x1f14910; step 20; excludes
// {1,100,104,106,185}). Incoming slides target absolute 0 (GameScene::slideInWorkLayer 0x1e787e8).
struct SlotTransition
{
    bool slideWork      = true;
    bool slideSubHeader = true;
    ax::Vec2 travel{740.0f, 0.0f};
    float subTravel   = -424.0f;
    float duration    = 0.185f;
    float subDuration = 0.1413f;
    float easeOut     = 1.0f;
    float easeIn      = 3.5f;
    int fadeStep      = 0;
    // Observed result-page hand-over: a black scrim fades in/out over seconds while the page swaps at the
    // darkest point (the client's Result*::changeNextScene passes anim=0; the page's own fade is described in
    // flow.md §5, while the host implements the observed small fade as this router transition).
    float scrimFade = 0.0f;
};

class UiScreenRouter
{
public:
    explicit UiScreenRouter(ax::Node* owner);
    ~UiScreenRouter();

    void setRegistry(UiScreenRegistry* registry) { _registry = registry; }
    UiScreenRegistry* registry() const { return _registry; }

    void changeScreen(UiScreen* next, bool animate);
    void pushScreen(UiScreen* next, bool animate);
    // Owned variants: the router retains the screen until its stack entry is popped/replaced. Return false when
    // refused (busy transition or invalid op), in which case the passed screen is destroyed without building.
    bool changeScreenOwned(std::unique_ptr<UiScreen> next, bool animate);
    bool pushScreenOwned(std::unique_ptr<UiScreen> next, bool animate);
    bool popScreen(bool animate);
    bool changeScene(int sceneId, bool animate);
    bool pushScene(int sceneId, bool animate);
    bool pushModal(UiScreen* next);

    void setTransition(const SlotTransition& spec) { _spec = spec; }
    const SlotTransition& transition() const { return _spec; }
    void update(float dt);

    bool isTransitioning() const { return _phase != Phase::Idle; }
    const UiScreen* current() const;
    UiScreen* currentMutable() const;
    int depth() const { return static_cast<int>(_stack.size()); }
    UiSlotHost& host() { return _host; }

private:
    enum class Phase
    {
        Idle,
        Out,
        In
    };
    enum class Op
    {
        None,
        Change,
        Push,
        Pop
    };
    struct Entry
    {
        UiScreen* borrowed = nullptr;
        std::unique_ptr<UiScreen> owned;
        UiScreen* screen() const { return owned ? owned.get() : borrowed; }
    };

    bool begin(Entry next, Op op, bool animate);
    void runImmediate(Entry next, Op op);
    void finishOut();
    void finishIn();
    void finishPop();
    void snapshotPopOpacities();
    void snapshotNewPopOpacities();
    void restorePopOpacities();
    void step(float eased, float subEased, bool outgoing);
    void commitIncomingRest();
    void callInvisible(UiScreen* screen);
    void callExit(UiScreen* screen);
    void callEnter(UiScreen* screen);
    void fadeOutStep();
    void fadeInStep();
    void startIncomingFadeIn();
    void resetVisuals();
    void ensureScrim();
    void removeScrim();

    UiSlotHost _host;
    ax::Node* _owner            = nullptr;
    ax::Node* _scrim            = nullptr;
    UiScreenRegistry* _registry = nullptr;
    std::vector<Entry> _stack;
    struct OpacitySnapshot
    {
        ax::RefPtr<ax::Node> node;
        int opacity = -1;
    };
    std::vector<OpacitySnapshot> _popOpacity;
    Entry _pending;
    Op _op = Op::None;
    SlotTransition _spec{};
    SlotTransition _active{};
    bool _outSlideWork = false;
    bool _outSlideSub  = false;
    bool _inSlideWork  = false;
    bool _inSlideSub   = false;
    bool _outFade      = false;
    bool _inFade       = false;
    Phase _phase       = Phase::Idle;
    float _elapsed     = 0.0f;
    float _subElapsed  = 0.0f;
    bool _outFadeDone  = false;
    bool _inFadeDone   = false;
};
