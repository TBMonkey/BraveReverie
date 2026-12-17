// UiNavSelfCheck.cpp -- see UiNavSelfCheck.h. The spine's contract is node state (children, positions,
// opacity, actions), so the fixture runs on plain ax::Node objects: no scene, no renderer, no pixels.

#include "core/UiNavSelfCheck.h"

#include "Resolution.h"
#include "core/LayoutTypes.h"
#include "core/UiChrome.h"
#include "core/UiPlacement.h"
#include "core/UiScene.h"
#include "core/UiScrollList.h"
#include "core/UiInputSurface.h"
#include "core/UiScreenRegistry.h"
#include "core/UiScreenRouter.h"
#include "core/UiSlotHost.h"
#include "axmol/2d/Layer.h"
#include "axmol/2d/ParticleSystemQuad.h"

#include <cstdio>
#include <memory>
#include <string>

namespace
{
struct ScreenLog
{
    int builds     = 0;
    int teardowns  = 0;
    bool input     = false;
    int enters     = 0;
    int exits      = 0;
    int inits      = 0;
    int visibles   = 0;
    int invisibles = 0;
    int changes    = 0;
    int pushes     = 0;
    std::string seq;
};

// One marker child per screen; A also drops a work child in slot 11, the band a change clears.
struct TestScreen : UiScreen
{
    TestScreen(ScreenLog* log, int markerSlot, bool workChild, bool cleanupMarker = false)
        : _log(log), _markerSlot(markerSlot), _workChild(workChild), _cleanupMarker(cleanupMarker)
    {}

    void build(UiSlotHost& host) override
    {
        ++_log->builds;
        _marker = ax::Sprite::create();
        host.slot(_markerSlot)->addChild(_marker);
        if (_workChild)
            host.slot(11)->addChild(ax::Sprite::create());
    }
    void teardown(UiSlotHost&) override
    {
        ++_log->teardowns;
        if (_cleanupMarker && _marker != nullptr)
        {
            _marker->removeFromParent();
            _marker = nullptr;
        }
    }
    void setInputEnabled(bool on) override { _log->input = on; }
    UiSlideFlags slideFlags() const override { return _slideFlags; }
    void onEnter(UiSlotHost&) override
    {
        ++_log->enters;
        _log->seq.push_back('n');
    }
    void onExit(UiSlotHost&) override
    {
        ++_log->exits;
        _log->seq.push_back('x');
    }
    void onSceneInitialize(UiSlotHost&) override
    {
        ++_log->inits;
        _log->seq.push_back('i');
    }
    void onSceneVisible(UiSlotHost&) override
    {
        ++_log->visibles;
        _log->seq.push_back('v');
    }
    void onSceneInvisible(UiSlotHost&) override
    {
        ++_log->invisibles;
        _log->seq.push_back('h');
    }
    void onSceneChange(UiSlotHost&) override
    {
        ++_log->changes;
        _log->seq.push_back('c');
    }
    void onScenePush(UiSlotHost&) override
    {
        ++_log->pushes;
        _log->seq.push_back('p');
    }

    ScreenLog* _log;
    int _markerSlot;
    bool _workChild;
    bool _cleanupMarker;
    UiSlideFlags _slideFlags{true, true};
    ax::Node* _marker = nullptr;
};

struct TestScreenA : TestScreen
{
    explicit TestScreenA(ScreenLog* log) : TestScreen(log, 1, true) {}
    const char* debugName() const override { return "nav-a"; }
};

struct TestScreenB : TestScreen
{
    explicit TestScreenB(ScreenLog* log) : TestScreen(log, 50, false, true) { _slideFlags = {}; }
    const char* debugName() const override { return "nav-b"; }
};

struct TestScreenC : TestScreen
{
    explicit TestScreenC(ScreenLog* log) : TestScreen(log, 60, false) {}
    const char* debugName() const override { return "nav-c"; }
};

bool isName(const UiScreen* screen, const char* name)
{
    return screen != nullptr && std::string(screen->debugName()) == name;
}
}  // namespace

int navSelfCheck()
{
    int fails        = 0;
    const auto check = [&fails](const char* name, bool ok) {
        std::printf("NAVCHECK: %s %s\n", ok ? "PASS" : "FAIL", name);
        if (!ok)
            ++fails;
    };
    const float kDt = 1.0f / 60.0f;

    // ---- clearWork band: GameLayer::clearWork 0x1f14e50 clears 0..103 except 1 and 100 ----
    {
        ax::Node* owner = ax::Node::create();
        UiSlotHost host(owner);
        const int ids[] = {0, 1, 2, 50, 99, 100, 101, 102, 103, 104, 185};
        for (int id : ids)
            host.slot(id)->addChild(ax::Node::create());
        host.clearWork();
        bool kept    = true;
        bool emptied = true;
        for (int id : ids)
        {
            const int n = static_cast<int>(host.peek(id)->getChildrenCount());
            if (id == 1 || id == 100 || id == 104 || id == 185)
                kept = kept && n == 1;
            else
                emptied = emptied && n == 0;
        }
        check("clearWork: 1/100/104/185 keep children, 0/2/50/99/101/102/103 emptied", kept && emptied);
    }

    // ---- stopWorkActions band: changeScene 0x1e3b460 stops children, grandchildren and the layer ----
    {
        ax::Node* owner = ax::Node::create();
        UiSlotHost host(owner);
        ax::Node* layer = host.slot(5);
        auto* child     = ax::Node::create();
        auto* grand     = ax::Node::create();
        layer->addChild(child);
        child->addChild(grand);
        auto* chrome = ax::Node::create();
        host.slot(104)->addChild(chrome);
        layer->runAction(ax::DelayTime::create(10.0f));
        child->runAction(ax::DelayTime::create(10.0f));
        grand->runAction(ax::DelayTime::create(10.0f));
        chrome->runAction(ax::DelayTime::create(10.0f));
        const bool armed = layer->getNumberOfRunningActions() == 1 && child->getNumberOfRunningActions() == 1 &&
                           grand->getNumberOfRunningActions() == 1 && chrome->getNumberOfRunningActions() == 1;
        host.stopWorkActions();
        check("stopWorkActions: layer/child/grandchild stop, slot 104 child keeps",
              armed && layer->getNumberOfRunningActions() == 0 && child->getNumberOfRunningActions() == 0 &&
                  grand->getNumberOfRunningActions() == 0 && chrome->getNumberOfRunningActions() == 1);

        auto* keepChild = ax::Node::create();
        auto* keepGrand = ax::Node::create();
        keepChild->addChild(keepGrand);
        host.slot(6)->addChild(keepChild);
        keepChild->runAction(ax::DelayTime::create(10.0f));
        keepGrand->runAction(ax::DelayTime::create(10.0f));
        host.setNonstopActionGuard([keepChild](ax::Node* n) { return n == keepChild; });
        host.stopWorkActions();
        check("stopWorkActions: a nonstop child keeps its own and its grandchild's action",
              keepChild->getNumberOfRunningActions() == 1 && keepGrand->getNumberOfRunningActions() == 1);
        if (ax::Node* empty = host.slot(7))
        {
            empty->runAction(ax::DelayTime::create(10.0f));
            host.setNonstopActionGuard(nullptr);
            host.stopWorkActions();
            check("stopWorkActions: an empty layer is not stopped (client cbz on count 0)",
                  empty->getNumberOfRunningActions() == 1);
        }
    }

    // ---- per-slot state: offset rides on origin+home; resetOffsets restores position ----
    {
        ax::Node* owner = ax::Node::create();
        UiSlotHost host(owner);
        host.setOrigin(ax::Vec2{10.0f, 20.0f});
        host.setOpacity(7, 128);
        host.slot(7);
        check("per-slot: setOpacity before lazy slot creation is preserved", host.peek(7)->getOpacity() == 128);
        host.setPosition(7, ax::Vec2{5.0f, 6.0f});
        host.setSlotOffset(7, ax::Vec2{1.0f, 2.0f});
        const ax::Vec2 p = host.peek(7)->getPosition();
        check("per-slot: offset applies over origin+home", p.x == 16.0f && p.y == 28.0f);
        host.resetOffsets();
        const ax::Vec2 r = host.peek(7)->getPosition();
        check("resetOffsets: position back to origin+home", r.x == 15.0f && r.y == 26.0f);
        const int moved[] = {1, 11, 12, 100, 101, 104};
        for (int id : moved)
            host.slot(id);
        host.offsetAll(ax::Vec2{740.0f, 0.0f}, ax::Vec2{-424.0f, 0.0f});
        check("offsetAll: work 11 and subheader 101 move, 1/100/104 stay",
              host.peek(11)->getPosition().x == 750.0f && host.peek(101)->getPosition().x == -414.0f &&
                  host.peek(1)->getPosition().x == 10.0f && host.peek(100)->getPosition().x == 10.0f &&
                  host.peek(104)->getPosition().x == 10.0f);
        host.resetOffsets();
        check("resetOffsets after offsetAll: positions back to origin",
              host.peek(11)->getPosition().x == 10.0f && host.peek(101)->getPosition().x == 10.0f);
        host.setSlideEnable(11, false);
        host.offsetAll(ax::Vec2{740.0f, 0.0f}, ax::Vec2{-424.0f, 0.0f});
        check("offsetAll: slide-disabled work slot 11 stays, slot 12 moves",
              host.peek(11)->getPosition().x == 10.0f && host.peek(12)->getPosition().x == 750.0f &&
                  host.peek(101)->getPosition().x == -414.0f);
        host.resetOffsets();
        host.setSlideEnable(11, true);
        host.setSubHeaderSlot(29);
        host.slot(29);
        host.slot(30);
        host.offsetAll(ax::Vec2{740.0f, 0.0f}, ax::Vec2{-424.0f, 0.0f});
        check("offsetAll: dynamic subHeader slot 29 uses the sub-header band, not work",
              host.peek(29)->getPosition().x == 10.0f - 424.0f && host.peek(30)->getPosition().x == 10.0f - 424.0f);
        host.resetOffsets();
        host.setSubHeaderSlot(UiSlotHost::kSubHeaderSlot);
    }

    // ---- per-child additive fade (AX-234a): GameLayer::fadeOut/fadeIn 0x1f147a8/0x1f14910 step each
    // child's OWN opacity; the old container-factor model rendered 128*235/255=117, the client steps 108. ----
    {
        ax::Node* owner = ax::Node::create();
        UiSlotHost host(owner);
        ax::Node* layer = host.slot(11);
        auto* full      = ax::Sprite::create();
        auto* half      = ax::Sprite::create();
        full->setOpacity(255);
        half->setOpacity(128);
        layer->addChild(full);
        layer->addChild(half);
        const bool out1 = host.fadeOutStep(11, 20);
        check("fade: additive step 255->235 and 128->108, not multiplicative (117)",
              !out1 && full->getOpacity() == 235 && half->getOpacity() == 108 && layer->getOpacity() == 255);
        full->setOpacity(0);
        const bool out2 = host.fadeOutStep(11, 20);
        check("fade: a child at 0 is skipped, slot not done while the other is at 88",
              !out2 && full->getOpacity() == 0 && half->getOpacity() == 88);
        bool outDone = false;
        for (int k = 0; k < 10 && !outDone; ++k)
            outDone = host.fadeOutStep(11, 20);
        check("fade: done when all children reach 0; 8 floors at 0, never negative",
              outDone && full->getOpacity() == 0 && half->getOpacity() == 0);
        host.startFadeIn(11);
        check("fadeInStart: every direct child to 0", full->getOpacity() == 0 && half->getOpacity() == 0);
        bool inDone = false;
        for (int k = 0; k < 20 && !inDone; ++k)
            inDone = host.fadeInStep(11, 20);
        check("fadeIn: climbs to 255 clamped and reports done",
              inDone && full->getOpacity() == 255 && half->getOpacity() == 255);
        auto* s185   = host.slot(185);
        auto* kid185 = ax::Sprite::create();
        s185->addChild(kid185);
        auto* hidden  = host.slot(9);
        auto* kidHide = ax::Sprite::create();
        hidden->addChild(kidHide);
        host.setVisible(9, false);
        check("fade: 185 no-op, invisible slot skipped, empty slot done (all return true)",
              host.fadeOutStep(185, 20) && kid185->getOpacity() == 255 && host.fadeOutStep(9, 20) &&
                  kidHide->getOpacity() == 255 && host.fadeOutStep(55, 20));
        host.setVisible(9, true);
        host.setOpacity(11, 128);
        host.fadeOutStep(11, 20);
        check("fade: container alpha 128 survives a child fade untouched",
              layer->getOpacity() == 128 && full->getOpacity() == 235);
        host.setOpacity(11, 255);
    }

    // ---- stack/registry: push preserves the parent's work band, change clears it, an id miss is refused ----
    {
        ax::Node* owner = ax::Node::create();
        UiScreenRegistry reg;
        ScreenLog la;
        ScreenLog lb;
        ScreenLog lc;
        reg.registerScreen(9001, [&la]() { return std::make_unique<TestScreenA>(&la); });
        reg.registerScreen(9002, [&lb]() { return std::make_unique<TestScreenB>(&lb); });
        reg.registerScreen(9003, [&lc]() { return std::make_unique<TestScreenC>(&lc); });
        UiScreenRouter router(owner);
        router.setRegistry(&reg);
        UiSlotHost& host = router.host();

        TestScreenB bEmpty(&lb);
        check("stack: pushModal on an empty stack is refused", !router.pushModal(&bEmpty) && router.depth() == 0);

        router.changeScene(9001, false);
        check("stack: changeScene(9001) -> depth 1, A built, A input on",
              router.depth() == 1 && isName(router.current(), "nav-a") && la.builds == 1 && la.input);
        check("stack: A holds a slot 1 (persistent) and a slot 11 (work) child",
              host.peek(1)->getChildrenCount() == 1 && host.peek(11)->getChildrenCount() == 1);

        router.pushScene(9002, false);
        check("stack: pushScene(9002) -> depth 2, B current, A input off, B input on",
              router.depth() == 2 && isName(router.current(), "nav-b") && !la.input && lb.input);
        check("stack: push keeps A whole and A's slot 11 work child, B marker built in slot 50",
              la.teardowns == 0 && host.peek(11)->getChildrenCount() == 1 && host.peek(50)->getChildrenCount() == 1);

        check("stack: popScreen -> depth 1, A current, B torn down and cleaned, A input on, work kept",
              router.popScreen(false) && router.depth() == 1 && isName(router.current(), "nav-a") &&
                  lb.teardowns == 1 && la.input && host.peek(11)->getChildrenCount() == 1 &&
                  host.peek(50)->getChildrenCount() == 0);

        host.slot(104)->addChild(ax::Node::create());  // chrome probe: outside the change teardown band
        router.changeScene(9003, false);
        check("stack: changeScene(9003) -> depth 1, C current, A torn down, C built",
              router.depth() == 1 && isName(router.current(), "nav-c") && la.teardowns == 1 && lc.builds == 1);
        check("stack: change clears A's slot 11, keeps slot 1 and the slot 104 probe",
              host.peek(11)->getChildrenCount() == 0 && host.peek(1)->getChildrenCount() == 1 &&
                  host.peek(104)->getChildrenCount() == 1);

        check("stack: real client id 65 resolves from the table, unimplemented -> refused",
              reg.nameFor(65) != nullptr && !reg.implemented(65) && !router.changeScene(65, false) &&
                  router.depth() == 1 && isName(router.current(), "nav-c"));
        check("stack: unknown id 65000 refused, current stays C",
              reg.nameFor(65000) == nullptr && !router.changeScene(65000, false) && router.depth() == 1 &&
                  isName(router.current(), "nav-c"));

        TestScreenB bModal(&lb);
        check("stack: pushModal(B) on C -> depth 2, unanimated", router.pushModal(&bModal) && router.depth() == 2 &&
                                                                     isName(router.current(), "nav-b") &&
                                                                     !router.isTransitioning());
        check("stack: popScreen restores C at depth 1 and cleans B's marker",
              router.popScreen(false) && router.depth() == 1 && isName(router.current(), "nav-c") &&
                  host.peek(50)->getChildrenCount() == 0);
    }

    // ---- transitions: the client's per-update fade (20 per step, 13 updates each way, chrome excluded) ----
    {
        ax::Node* owner = ax::Node::create();
        UiScreenRegistry reg;
        ScreenLog la;
        ScreenLog lb;
        ScreenLog lc;
        reg.registerScreen(9001, [&la]() { return std::make_unique<TestScreenA>(&la); });
        reg.registerScreen(9003, [&lc]() { return std::make_unique<TestScreenC>(&lc); });
        UiScreenRouter router(owner);
        router.setRegistry(&reg);
        router.changeScene(9001, false);

        SlotTransition fade{};
        fade.slideWork      = false;
        fade.slideSubHeader = false;
        fade.fadeStep       = 20;
        router.setTransition(fade);
        TestScreenB bTrans(&lb);
        // Excluded-slot probes: children the fade must never touch (loop skips 1/100/104/106; 185 is done).
        auto* keep100 = ax::Sprite::create();
        auto* keep104 = ax::Sprite::create();
        auto* keep106 = ax::Sprite::create();
        auto* keep185 = ax::Sprite::create();
        router.host().slot(100)->addChild(keep100);
        router.host().slot(104)->addChild(keep104);
        router.host().slot(106)->addChild(keep106);
        router.host().slot(185)->addChild(keep185);
        router.changeScreen(&bTrans, true);
        check("fade: transition begins, A input off", !la.input && router.isTransitioning());
        check("fade: changeScene during a transition is refused", !router.changeScene(9003, false));
        router.update(kDt);
        check("fade: work child steps 255 -> 235 in one update (additive)",
              router.host().peek(11)->getChildren()[0]->getOpacity() == 235);
        check("fade: excluded slots 1/100/104/106/185 children untouched at 255",
              router.host().peek(1)->getChildren()[0]->getOpacity() == 255 && keep100->getOpacity() == 255 &&
                  keep104->getOpacity() == 255 && keep106->getOpacity() == 255 && keep185->getOpacity() == 255);
        int updates = 1;
        for (; updates < 13 && router.isTransitioning(); ++updates)
            router.update(kDt);
        // finishOut order (onSceneEnter 0x1e39f20): B is built, THEN its marker is zeroed -- not 255.
        check("fade: finishOut by update 13 -- B current, B input on, B marker zeroed after build",
              updates == 13 && isName(router.current(), "nav-b") && lb.input &&
                  router.host().peek(11)->getChildrenCount() == 0 &&
                  router.host().peek(50)->getChildren()[0]->getOpacity() == 0);
        for (; updates < 100 && router.isTransitioning(); ++updates)
            router.update(kDt);
        bool allAt255 = true;
        for (int i = 0; i < UiSlotHost::kSlotCount; ++i)
            if (ax::Node* n = router.host().peek(i))
                for (auto* c : n->getChildren())
                    allAt255 = allAt255 && c->getOpacity() == 255;
        const bool offsetsZero = router.host().peek(1)->getPosition().x == 0.0f &&
                                 router.host().peek(11)->getPosition().x == 0.0f &&
                                 router.host().peek(50)->getPosition().x == 0.0f;
        check("fade: idle at 24-28 updates total, every child 255, offsets zero",
              !router.isTransitioning() && updates >= 24 && updates <= 28 && allAt255 && offsetsZero);
        std::printf("NAVCHECK: fade updates=%d\n", updates);

        // Owned screen via registry with the same fade path; B's marker must be cleaned on the change.
        check("fade: registry changeScene(9003) animates from idle",
              router.changeScene(9003, true) && router.isTransitioning());
        int ownedUpdates = 0;
        for (; ownedUpdates < 80 && router.isTransitioning(); ++ownedUpdates)
            router.update(kDt);
        check("fade: owned scene C current after registry transition, B torn down/cleaned, C marker 255",
              !router.isTransitioning() && isName(router.current(), "nav-c") && lc.input &&
                  router.host().peek(50)->getChildrenCount() == 0 &&
                  router.host().peek(60)->getChildren()[0]->getOpacity() == 255);

        // Animated push: push skips the work slide and takes a 20-step fade; parent content stays.
        TestScreenB bPush(&lb);
        TestScreenA aOwner(&la);
        router.changeScreen(&aOwner, false);
        SlotTransition pushFade{};
        pushFade.fadeStep = 20;
        router.setTransition(pushFade);
        router.pushScreen(&bPush, true);
        router.update(kDt);
        check("push: animated push fades parent's work child (235) and does not slide it",
              router.isTransitioning() && router.host().peek(11)->getChildren()[0]->getOpacity() == 235 &&
                  router.host().peek(11)->getPosition().x == 0.0f);
        for (int i = 0; i < 80 && router.isTransitioning(); ++i)
            router.update(kDt);
        check("push: animated push completes with B current and parent's work child kept at 255",
              !router.isTransitioning() && isName(router.current(), "nav-b") &&
                  router.host().peek(11)->getChildrenCount() == 1 &&
                  router.host().peek(11)->getChildren()[0]->getOpacity() == 255);
        router.popScreen(false);

        // ---- transitions: the client's slide (work band +W, subheader pair -424, no fade) ----
        router.host().slot(100);
        router.host().slot(101);
        router.host().slot(104);
        SlotTransition slide{};
        slide.slideWork      = true;
        slide.slideSubHeader = true;
        slide.fadeStep       = 0;
        slide.duration       = 0.185f;
        slide.subDuration    = 0.1413f;
        router.setTransition(slide);
        ScreenLog la2;
        TestScreenA aTrans(&la2);
        router.changeScreen(&aTrans, true);
        check("slide: transition begins, B input off", !lb.input && router.isTransitioning());
        router.update(kDt);
        check("slide: after 1 update work 11 moves +x, subheader 101 moves -x, 1/100/104 stay",
              router.host().peek(11)->getPosition().x > 0.0f && router.host().peek(101)->getPosition().x < 0.0f &&
                  router.host().peek(1)->getPosition().x == 0.0f && router.host().peek(100)->getPosition().x == 0.0f &&
                  router.host().peek(104)->getPosition().x == 0.0f);
        int slideUpdates = 1;
        for (; slideUpdates < 100 && router.isTransitioning(); ++slideUpdates)
            router.update(kDt);
        bool slideIntact = true;
        for (int i = 0; i < UiSlotHost::kSlotCount; ++i)
            if (ax::Node* n = router.host().peek(i))
                for (auto* c : n->getChildren())
                    slideIntact = slideIntact && c->getOpacity() == 255;
        check("slide: idle, offsets zero, every child untouched at 255",
              !router.isTransitioning() && router.host().peek(11)->getPosition().x == 0.0f &&
                  router.host().peek(101)->getPosition().x == 0.0f && slideIntact);
        check("slide: 24 updates (0.185 s out + in at 60 fps)", slideUpdates == 24);
        std::printf("NAVCHECK: slide updates=%d\n", slideUpdates);

        router.host().setPosition(11, ax::Vec2{10.0f, 0.0f});
        ScreenLog laHome;
        TestScreenA aHome(&laHome);
        router.changeScreen(&aHome, true);
        router.update(kDt);
        const float homeX = router.host().peek(11)->getPosition().x;
        check("slide: with home x=10, outgoing work slot moves from home toward absolute W+100",
              router.isTransitioning() && homeX > 10.0f && homeX < 740.0f);
        for (int i = 0; i < 100 && router.isTransitioning(); ++i)
            router.update(kDt);
        check("slide: with home x=10, incoming slide ends at absolute 0 (not home 10)",
              !router.isTransitioning() && router.host().peek(11)->getPosition().x == 0.0f);
        router.host().setPosition(11, ax::Vec2{0.0f, 0.0f});
    }

    // ---- owned screens: changeScreenOwned frees the replaced screen after teardown (no unbounded pool) ----
    {
        struct OwnedScreen : TestScreen
        {
            int* destroyed;
            OwnedScreen(ScreenLog* log, int* count) : TestScreen(log, 10, false), destroyed(count) {}
            ~OwnedScreen() override { ++*destroyed; }
            const char* debugName() const override { return "owned"; }
        };
        ax::Node* owner = ax::Node::create();
        UiScreenRouter router(owner);
        ScreenLog first;
        ScreenLog second;
        int destroyed = 0;
        router.changeScreenOwned(std::make_unique<OwnedScreen>(&first, &destroyed), false);
        router.changeScreenOwned(std::make_unique<OwnedScreen>(&second, &destroyed), false);
        check("router: changeScreenOwned tears down and destroys the replaced screen",
              destroyed == 1 && first.teardowns == 1 && second.builds == 1 && router.depth() == 1);
    }

    // ---- scrim fade (result-page hand-over): full-screen handle, monotonic both ways, swap at full black ----
    {
        ax::Node* owner = ax::Node::create();
        UiScreenRouter router(owner);
        ScreenLog la;
        ScreenLog lb;
        TestScreenA a(&la);
        TestScreenB b(&lb);
        router.changeScreen(&a, false);
        SlotTransition spec;
        spec.slideWork      = false;
        spec.slideSubHeader = false;
        spec.fadeStep       = 0;
        spec.scrimFade      = 0.10f;
        router.setTransition(spec);
        const auto findScrim = [](ax::Node* root) -> ax::LayerColor* {
            for (ax::Node* c : root->getChildren())
                if (c != nullptr && c->getLocalZOrder() == 9000)
                    return dynamic_cast<ax::LayerColor*>(c);
            return nullptr;
        };
        router.changeScreen(&b, true);
        ax::LayerColor* scrim = findScrim(owner);
        check("scrim: start has a full-screen LayerColor at opacity 0, old screen still up, teardown not yet",
              scrim != nullptr && scrim->getOpacity() == 0 && scrim->getContentSize().width == probeResW() &&
                  scrim->getContentSize().height == probeResH() && router.isTransitioning() && router.current() == &a &&
                  la.teardowns == 0 && lb.builds == 0);
        bool outMono = true, teardownEarly = false, swapped = false, swapAtBlack = false, workCleared = false;
        bool inMono = true, inDropped = false;
        unsigned char prev   = 0;
        unsigned char prevIn = 255;
        int updates          = 0;
        while (router.isTransitioning() && updates < 200)
        {
            router.update(kDt);
            ++updates;
            ax::LayerColor* s = findScrim(owner);
            if (router.current() == &a)
            {
                if (la.teardowns != 0 || lb.builds != 0)
                    teardownEarly = true;
                if (s == nullptr)
                    outMono = false;
                else
                {
                    const unsigned char o = s->getOpacity();
                    if (o < prev)
                        outMono = false;
                    prev = o;
                }
                continue;
            }
            if (!swapped)
            {
                swapped     = true;
                swapAtBlack = s != nullptr && s->getOpacity() == 255 && la.teardowns == 1 && lb.builds == 1;
                workCleared = router.host().peek(11) != nullptr && router.host().peek(11)->getChildrenCount() == 0;
                prevIn      = 255;
                continue;
            }
            if (s != nullptr)
            {
                const unsigned char o = s->getOpacity();
                if (o > prevIn)
                    inMono = false;
                if (o < prevIn)
                    inDropped = true;
                prevIn = o;
            }
            else if (router.isTransitioning())
                inMono = false;
        }
        check("scrim: out rises monotonically to full black; swap, teardown and work clear happen at that point",
              outMono && swapped && swapAtBlack && workCleared && !teardownEarly);
        check("scrim: in fades down and the scrim is removed when idle",
              inMono && inDropped && !router.isTransitioning() && router.current() == &b && !findScrim(owner));
    }
    {
        ax::Node* owner = ax::Node::create();
        UiScreenRouter router(owner);
        ScreenLog la;
        ScreenLog lb;
        TestScreenA a(&la);
        TestScreenB b(&lb);
        router.changeScreen(&a, false);
        SlotTransition spec;
        spec.slideWork      = false;
        spec.slideSubHeader = false;
        spec.fadeStep       = 0;
        spec.scrimFade      = 0.10f;
        router.setTransition(spec);
        router.changeScreen(&b, false);
        bool none = true;
        for (ax::Node* c : owner->getChildren())
            if (c != nullptr && c->getLocalZOrder() == 9000)
                none = false;
        check("scrim: an immediate change creates no scrim",
              none && router.current() == &b && !router.isTransitioning());
    }
    {
        ax::Node* owner = ax::Node::create();
        bool started    = false;
        {
            UiScreenRouter router(owner);
            ScreenLog la;
            ScreenLog lb;
            TestScreenA a(&la);
            TestScreenB b(&lb);
            router.changeScreen(&a, false);
            SlotTransition spec;
            spec.slideWork      = false;
            spec.slideSubHeader = false;
            spec.fadeStep       = 0;
            spec.scrimFade      = 0.10f;
            router.setTransition(spec);
            router.changeScreen(&b, true);
            for (ax::Node* c : owner->getChildren())
                if (c != nullptr && c->getLocalZOrder() == 9000)
                    started = true;
        }
        check("scrim: router destruction removes an in-flight scrim", started && owner->getChildrenCount() == 0);
    }

    // ---- fade type dispatch / transparent targets / masks / animated pop ----
    {
        ax::Node* owner = ax::Node::create();
        UiSlotHost host(owner);
        auto* spr   = ax::Sprite::create();
        auto* plain = ax::Node::create();
        host.slot(11)->addChild(spr);
        host.slot(12)->addChild(plain);
        host.setNodeOpacity(plain, 10);
        auto* comp = ax::Node::create();
        comp->setCascadeOpacityEnabled(true);
        host.slot(14)->addChild(comp);
        check("fade: getNodeOpacity recognizes Sprite and cascade composites, -1 for plain Node, set no-ops",
              host.getNodeOpacity(spr) == 255 && host.getNodeOpacity(plain) == -1 && plain->getOpacity() == 255 &&
                  host.getNodeOpacity(comp) == 255);

        spr->setOpacity(180);
        host.snapshotTransparent();
        host.startFadeIn(11);
        const bool zeroed = spr->getOpacity() == 0;
        bool done         = false;
        for (int i = 0; i < 40 && !done; ++i)
            done = host.fadeInStep(11, 20);
        check("fade: snapshot target 180 survives fadeInStart and stops the climb at 180",
              zeroed && done && spr->getOpacity() == 180 && host.transparentCount() == 1);

        auto* mask = host.setMask("m1", 11, ax::Rect{10.0f, 20.0f, 300.0f, 400.0f}, ax::Color32(0, 0, 0, 255), 7, 180);
        const bool maskOk = mask != nullptr && host.findMask("m1") == mask && host.isMasked(11) &&
                            mask->getLocalZOrder() == 7 && mask->getOpacity() == 180 &&
                            host.getNodeOpacity(mask) == 180;
        check("mask: setMask creates a LayerColor at layer/z/opacity and marks the layer masked", maskOk);
        host.startFadeOut(12);
        auto* ps      = ax::ParticleSystemQuad::create();
        bool psHidden = false;
        if (ps != nullptr)
        {
            host.slot(13)->addChild(ps);
            host.startFadeOut(13);
            psHidden = !ps->isVisible();
        }
        check("fade: startFadeOut sets the layer fade flag and hides ParticleSystem children",
              host.fadeActive() && psHidden);
        host.setSlotOffset(11, ax::Vec2{5.0f, 0.0f});
        host.setVisible(11, false);
        host.clearWork();
        check("clearWork: clears transparent list, masks, children and resets offset/visibility",
              host.transparentCount() == 0 && host.findMask("m1") == nullptr && !host.isMasked(11) &&
                  host.peek(11)->getChildrenCount() == 0 && host.peek(11)->isVisible() &&
                  host.peek(11)->getPosition().x == 0.0f);
        host.setActive(11, false);
        host.setScrollPosition(11, ax::Vec2{7.0f, 9.0f});
        host.setClipRect(11, ax::Rect{1.0f, 2.0f, 3.0f, 4.0f});
        host.setPosition(11, ax::Vec2{8.0f, 0.0f});
        host.clearSlot(11);
        check("clear(int,true): resets active, scroll, clip, home and visibility; clip rect reset",
              host.isActive(11) && host.scrollPosition(11).x == 0.0f && host.scrollPosition(11).y == 0.0f &&
                  host.clipRect(11).size.width > 3.0f && host.slotHome(11).x == 0.0f && host.peek(11)->isVisible());

        auto* def = ax::Sprite::create();
        host.slot(11)->addChild(def);
        host.setDefaultOpacity(def, 180);
        def->setOpacity(160);
        const bool defDone = host.fadeInStep(11, 20);
        check("fade: a Sprite with default opacity 180 reports done at 180 (target 255)",
              defDone && def->getOpacity() == 180 && host.defaultOpacity(def) == 180);
        host.clearSlot(11);

        host.setMask("2", 20, ax::Rect{0, 0, 10, 10}, ax::Color32(255, 0, 0, 255));
        auto* m3 = host.setMask("3", 21, ax::Rect{0, 0, 10, 10}, ax::Color32(0, 255, 0, 255));
        host.removeMask(20);
        const bool byId = host.findMask("2") == nullptr && !host.isMasked(20) && host.isMasked(21);
        host.removeMask("3");
        const bool byName = host.findMask("3") == nullptr && m3 != nullptr && host.isMasked(21);
        auto* m4          = host.setMask("4", 22, ax::Rect{0, 0, 10, 10}, ax::Color32(0, 0, 255, 255));
        host.removeMask();
        check("mask: removeMask(id/name/all) drops nodes; name keeps masked until all removal",
              byId && byName && m4 != nullptr && host.findMask("4") == nullptr && !host.isMasked(21) &&
                  !host.isMasked(22) && host.nextMaskTag() == 1);
        host.setMask("7", 23, ax::Rect{0, 0, 4, 4}, ax::Color32(0, 0, 0, 255));
        host.setMask("2", 24, ax::Rect{0, 0, 4, 4}, ax::Color32(0, 0, 0, 255));
        check("mask: nextMaskTag returns max numeric key + 1", host.nextMaskTag() == 8);
        host.removeMask();
    }
    {
        ax::Node* owner = ax::Node::create();
        UiScreenRouter router(owner);
        ScreenLog la;
        ScreenLog lb;
        TestScreenA a(&la);
        TestScreenB b(&lb);
        router.changeScreen(&a, false);
        router.setTransition(SlotTransition{});
        router.pushScreen(&b, false);
        const bool pushOk =
            router.depth() == 2 && router.current() == &b && router.host().peek(11)->getChildrenCount() == 1;
        router.host().peek(11)->getChildren()[0]->setOpacity(200);
        router.popScreen(true);
        router.update(kDt);
        const bool mid = router.isTransitioning() && router.current() == &b &&
                         router.host().peek(11)->getChildren()[0]->getOpacity() == 180;
        int n          = 0;
        while (router.isTransitioning() && n < 100)
        {
            router.update(kDt);
            ++n;
        }
        check("pop: animated pop is out-only, B torn down, parent content opacity + input restored",
              pushOk && mid && !router.isTransitioning() && router.current() == &a && router.depth() == 1 &&
                  lb.teardowns == 1 && la.input && n == 12 && router.host().peek(11)->getChildrenCount() == 1 &&
                  router.host().peek(11)->getChildren()[0]->getOpacity() == 200);
    }
    {
        ax::Node* owner = ax::Node::create();
        UiScreenRouter router(owner);
        ScreenLog la;
        ScreenLog lb;
        TestScreenA a(&la);
        TestScreenB b(&lb);
        router.changeScreen(&a, false);
        auto* work = router.host().peek(11)->getChildren()[0];
        work->setOpacity(200);
        SlotTransition pushFade{};
        pushFade.slideWork      = false;
        pushFade.slideSubHeader = false;
        pushFade.fadeStep       = 20;
        router.setTransition(pushFade);
        router.pushScreen(&b, true);
        int n = 0;
        while (router.isTransitioning() && n < 100)
        {
            router.update(kDt);
            ++n;
        }
        check("push: pre-existing partial parent opacity survives the animated push out/in",
              !router.isTransitioning() && router.current() == &b && lb.input && work->getOpacity() == 200);
    }

    // ---- input surface (AX-234a): getTouchNode 0x1e3afb8 -- slots 0..185 ascending, first hit wins; child
    // rule 0x1e3b074: registered = tagged leaf, unregistered = container (getTag 0x2b8 / getChildrenCount). ----
    {
        struct Probe : UiTouchTarget
        {
            int downs = 0, moves = 0, ups = 0, cancels = 0;
            bool consume = true;
            ax::Vec2 last{};
            bool touchDown(const ax::Vec2& p) override
            {
                ++downs;
                last = p;
                return consume;
            }
            void touchMove(const ax::Vec2& p) override
            {
                ++moves;
                last = p;
            }
            void touchUp(const ax::Vec2& p) override
            {
                ++ups;
                last = p;
            }
            void touchCancel() override { ++cancels; }
        };
        ax::Node* owner = ax::Node::create();
        UiSlotHost host(owner);
        UiInputSurface surface(owner);
        surface.attach(&host);

        // slot order: the lower slot wins even though the higher slot is top-most in z (z == slot).
        ax::Node* n2   = ax::Node::create();
        ax::Node* n104 = ax::Node::create();
        host.slot(2)->addChild(n2);
        host.slot(104)->addChild(n104);
        Probe p2;
        Probe p104;
        surface.registerTarget(n2, &p2);
        surface.registerTarget(n104, &p104);
        check("input: slot order 0..185 ascending -- slot 2 wins over 104 under the same point",
              surface.down(50.0f, 50.0f) == 2 && p2.downs == 1 && p104.downs == 0 && surface.activeSlot() == 2 &&
                  surface.activeNode() == n2);

        // phases route to the active target only; up ends the gesture, cancel restores it.
        Probe other;
        ax::Node* n60 = ax::Node::create();
        host.slot(60)->addChild(n60);
        surface.registerTarget(n60, &other);
        surface.move(60.0f, 60.0f);
        surface.up(60.0f, 60.0f);
        check("input: move/up reach the active target only; up clears the gesture",
              p2.moves == 1 && p2.ups == 1 && other.moves == 0 && other.ups == 0 && !surface.hasActive());
        surface.up(60.0f, 60.0f);
        check("input: a second up with no active target is a no-op", p2.ups == 1 && other.ups == 0);
        surface.down(50.0f, 50.0f);
        surface.cancel();
        check("input: cancel reaches the active target and clears it", p2.cancels == 1 && !surface.hasActive());

        // gates: disabled touch, a failing enable callback and the initialized gate all block down.
        surface.setDisabledTouch(true);
        const int gatedDisabled = surface.down(50.0f, 50.0f);
        surface.setDisabledTouch(false);
        surface.setTouchEnableCallback([] { return false; });
        const int gatedCb = surface.down(50.0f, 50.0f);
        surface.setTouchEnableCallback(nullptr);
        surface.setInitialized(false);
        const int gatedInit = surface.down(50.0f, 50.0f);
        surface.setInitialized(true);
        check("input: disabled touch / failing callback / uninitialized block down and leave no state",
              gatedDisabled == -1 && gatedCb == -1 && gatedInit == -1 && !surface.hasActive() && p2.downs == 2);
        check("input: the gate reopens -- down hits again", surface.down(50.0f, 50.0f) == 2 && p2.downs == 3);
        surface.up(50.0f, 50.0f);
        surface.unregisterTarget(n104);
        surface.unregisterTarget(n60);

        // ScrlLayer active=false skips the slot in the hit walk (0x1e3ae50/0x1e3aeb4).
        host.setActive(2, false);
        const int inactiveSlot = surface.down(50.0f, 50.0f);
        host.setActive(2, true);
        check("input: an inactive layer (ScrlLayer::isActive=false) is skipped",
              inactiveSlot == -1 && !surface.hasActive() && p2.downs == 3);

        // hidden leaf and hidden slot are skipped; unregister removes the leaves.
        n2->setVisible(false);
        const int hiddenLeaf = surface.down(50.0f, 50.0f);
        n2->setVisible(true);
        host.setVisible(2, false);
        const int hiddenSlot = surface.down(50.0f, 50.0f);
        host.setVisible(2, true);
        check("input: a hidden leaf and a hidden slot are skipped (leaf + layer isVisible)",
              hiddenLeaf == -1 && hiddenSlot == -1);
        surface.unregisterTarget(n2);
        check("input: unregisterTarget removes the leaf -- nothing left to hit",
              surface.down(50.0f, 50.0f) == -1 && p2.downs == 3);

        // within-slot: container recursion, a declining leaf, and forward child order.
        ax::Node* owner2 = ax::Node::create();
        UiSlotHost host2(owner2);
        UiInputSurface surface2(owner2);
        surface2.attach(&host2);
        ax::Node* wrap  = ax::Node::create();  // unregistered container
        ax::Node* leafA = ax::Node::create();  // registered, declines first
        ax::Node* leafB = ax::Node::create();  // registered, consumes
        host2.slot(7)->addChild(wrap);
        wrap->addChild(leafA);
        wrap->addChild(leafB);
        Probe pa;
        Probe pb;
        pa.consume = false;
        surface2.registerTarget(leafA, &pa);
        surface2.registerTarget(leafB, &pb);
        const int d1 = surface2.down(0.0f, 0.0f);
        check("input: container recursion finds the leaf; a declining leaf passes the point on",
              d1 == 7 && pa.downs == 1 && pb.downs == 1);
        pa.consume = true;
        surface2.down(0.0f, 0.0f);
        check("input: within-slot forward child order -- the first consuming leaf wins",
              pa.downs == 2 && pb.downs == 1);

        // a node outside a rack slot is ignored (reported once) and safe to unregister.
        ax::Node* stray = ax::Node::create();
        owner2->addChild(stray);
        Probe ps;
        surface2.registerTarget(stray, &ps);
        surface2.unregisterTarget(stray);
        check("input: a node outside a rack slot is ignored -- down still hits the registered leaf",
              surface2.down(0.0f, 0.0f) == 7 && ps.downs == 0);

        // move/up/cancel re-check the gates (InterfaceLayer 0x1f17688/0x1f178a0/0x1f17ca0); a closed gate
        // holds the gesture open and a reopened gate delivers the up.
        surface2.up(0.0f, 0.0f);
        pa.moves = pa.ups = pa.cancels = 0;
        surface2.down(0.0f, 0.0f);
        surface2.setDisabledTouch(true);
        surface2.move(1.0f, 1.0f);
        surface2.up(1.0f, 1.0f);
        surface2.cancel();
        const bool gatedHeld = surface2.hasActive() && pa.moves == 0 && pa.ups == 0 && pa.cancels == 0;
        surface2.setDisabledTouch(false);
        surface2.up(1.0f, 1.0f);
        check("input: a closed gate holds move/up/cancel; the reopened up delivers and clears",
              gatedHeld && !surface2.hasActive() && pa.ups == 1);
    }
    {
        // direct targets (host bridge for battle/unit-detail): priority, hierarchy visibility, slot precedence.
        struct DirectProbe : UiTouchTarget
        {
            int downs = 0, ups = 0;
            bool consume = true;
            bool touchDown(const ax::Vec2&) override
            {
                ++downs;
                return consume;
            }
            void touchUp(const ax::Vec2&) override { ++ups; }
        };
        ax::Node* owner = ax::Node::create();
        UiInputSurface surface(owner);
        ax::Node* lowWrap = ax::Node::create();
        ax::Node* lowNode = ax::Node::create();
        lowWrap->addChild(lowNode);
        owner->addChild(lowWrap);
        ax::Node* highNode = ax::Node::create();
        owner->addChild(highNode);
        DirectProbe low;
        DirectProbe high;
        surface.registerVisualTarget(lowNode, &low, 0);
        surface.registerVisualTarget(highNode, &high, 10);
        const int d1 = surface.down(5.0f, 5.0f);
        check("input: direct targets hit with kDirectSlot; higher priority wins",
              d1 == UiInputSurface::kDirectSlot && high.downs == 1 && low.downs == 0 && surface.activeIsDirect() &&
                  surface.activeNode() == highNode);
        surface.up(5.0f, 5.0f);
        highNode->setVisible(false);
        const int d2 = surface.down(5.0f, 5.0f);
        check("input: a hidden direct target is skipped -- the next direct target takes it",
              d2 == UiInputSurface::kDirectSlot && low.downs == 1 && high.downs == 1);
        surface.up(5.0f, 5.0f);
        lowWrap->setVisible(false);
        check("input: a direct target under a hidden ancestor is skipped",
              surface.down(5.0f, 5.0f) == -1 && low.downs == 1);
        lowWrap->setVisible(true);
        highNode->setVisible(true);

        ax::Node* slotOwner = ax::Node::create();
        UiSlotHost host(slotOwner);
        UiInputSurface slotSurface(slotOwner);
        slotSurface.attach(&host);
        ax::Node* slotNode = ax::Node::create();
        ax::Node* direct   = ax::Node::create();
        host.slot(4)->addChild(slotNode);
        slotOwner->addChild(direct);
        DirectProbe slotProbe;
        DirectProbe directProbe;
        slotSurface.registerTarget(slotNode, &slotProbe);
        slotSurface.registerVisualTarget(direct, &directProbe, 100);
        check("input: a slot hit wins over a direct target (client slot walk first)",
              slotSurface.down(0.0f, 0.0f) == 4 && slotProbe.downs == 1 && directProbe.downs == 0);
        slotSurface.up(0.0f, 0.0f);
        host.setActive(4, false);
        check("input: an inactive slot falls through to the direct target",
              slotSurface.down(0.0f, 0.0f) == UiInputSurface::kDirectSlot && directProbe.downs == 1);
        slotSurface.unregisterVisualTarget(direct);
        check("input: unregisterVisualTarget clears the active direct target", !slotSurface.hasActive());
        host.setClipRect(4, ax::Rect{10.0f, 20.0f, 30.0f, 40.0f});
        check("input: isTouchLayerClip uses the layer clip rect (GameScene::isTouchLayerClip 0x1e88164)",
              slotSurface.isTouchLayerClip(15.0f, 25.0f, 4) && !slotSurface.isTouchLayerClip(5.0f, 25.0f, 4) &&
                  !slotSurface.isTouchLayerClip(-5.0f, -5.0f, 5));
        host.setActive(4, true);
        ax::Node* highSlotNode = ax::Node::create();
        host.slot(4)->addChild(highSlotNode);
        DirectProbe highSlotProbe;
        slotSurface.registerVisualTarget(highSlotNode, &highSlotProbe, 31);
        const int slotNow = slotSurface.down(0.0f, 0.0f);
        check("input: a positive slot-target priority wins over an earlier lower-priority leaf",
              slotNow == 4 && slotSurface.activeNode() == highSlotNode && highSlotProbe.downs == 1);
        slotSurface.up(0.0f, 0.0f);
    }
    {
        // Lifecycle hooks + per-screen slide flags (+0x450/+0x451): Change/Push/Pop call order.
        struct NamedScreen : TestScreen
        {
            const char* name;
            NamedScreen(ScreenLog* log, int slot, bool cleanup, const char* n)
                : TestScreen(log, slot, false, cleanup), name(n)
            {}
            const char* debugName() const override { return name; }
        };
        ax::Node* owner = ax::Node::create();
        UiScreenRouter router(owner);
        ScreenLog la;
        ScreenLog lb;
        NamedScreen parent(&la, 11, false, "nav-parent");
        NamedScreen child(&lb, 60, true, "nav-child");
        router.changeScreen(&parent, false);
        const bool changeHooks = la.builds == 1 && la.seq == "niv";
        router.pushScreen(&child, false);
        const bool pushHooks = la.seq == "nivhp" && lb.seq == "niv" && child.slideFlags().work;
        router.popScreen(false);
        const bool popHooks = lb.seq == "nivhcx" && la.seq == "nivhpv" && la.input;
        check("lifecycle: Change/Push/Pop call enter/init/visible/invisible/change/push/exit in order",
              changeHooks && pushHooks && popHooks);
        SlotTransition slide{true, true, ax::Vec2{740.0f, 0.0f}, -424.0f, 0.185f, 0.1413f, 1.0f, 3.5f, 0, 0.0f};
        router.setTransition(slide);
        TestScreenB bNoSlide(&lb);
        router.pushScreen(&bNoSlide, false);
        router.popScreen(true);
        router.update(kDt);
        const bool noSlideFaded =
            router.isTransitioning() && router.host().peek(11)->getChildren()[0]->getOpacity() == 235;
        for (int i = 0; i < 100 && router.isTransitioning(); ++i)
            router.update(kDt);
        NamedScreen fadeParent(&la, 11, false, "nav-fade-parent");
        fadeParent._slideFlags = {};
        router.changeScreen(&fadeParent, false);
        NamedScreen fadeChild(&lb, 60, true, "nav-fade-child");
        fadeChild._slideFlags = {};
        router.changeScreen(&fadeChild, true);
        router.update(kDt);
        const bool changeFaded =
            router.isTransitioning() && router.host().peek(11)->getChildren()[0]->getOpacity() == 235;
        for (int i = 0; i < 100 && router.isTransitioning(); ++i)
            router.update(kDt);
        check("change/pop: a screen with no slide flags uses the 20-step fade (not immediate)",
              noSlideFaded && changeFaded && !router.isTransitioning() && isName(router.current(), "nav-fade-child"));
        NamedScreen slideParent(&la, 11, false, "nav-slide-parent");
        router.changeScreen(&slideParent, false);
        NamedScreen slideChild(&lb, 60, true, "nav-slide-child");
        router.pushScreen(&slideChild, false);
        router.popScreen(true);
        const bool popSlideStarted = router.isTransitioning();
        router.update(kDt);
        const bool slideNotFaded = router.host().peek(11)->getChildren()[0]->getOpacity() == 255 &&
                                   router.host().peek(60)->getPosition().x > 0.0f;
        for (int i = 0; i < 100 && router.isTransitioning(); ++i)
            router.update(kDt);
        check("pop: a screen with +0x450/+0x451 slides out without fading (no incoming build/fade)",
              popSlideStarted && slideNotFaded && !router.isTransitioning() &&
                  isName(router.current(), "nav-slide-parent"));
    }

    {
        // Client Change mix (Home -> UnitTop): clear slide flags fade the old screen; incoming flags slide
        // work right/sub-header left with no fade-in, fixed ground (0) and status bar (185) stay put.
        struct MixedOut : TestScreen
        {
            explicit MixedOut(ScreenLog* log) : TestScreen(log, 1, true) { _slideFlags = {}; }
            const char* debugName() const override { return "nav-mixed-out"; }
        };
        struct MixedIn : TestScreen
        {
            explicit MixedIn(ScreenLog* log) : TestScreen(log, 0, true) { _slideFlags = {true, true}; }
            const char* debugName() const override { return "nav-mixed-in"; }
        };
        ax::Node* owner = ax::Node::create();
        UiScreenRouter router(owner);
        ScreenLog la;
        ScreenLog lb;
        MixedOut out(&la);
        MixedIn in(&lb);
        router.changeScreen(&out, false);
        router.host().slot(101);
        auto* bar = ax::Sprite::create();
        router.host().slot(185)->addChild(bar);
        router.setTransition(SlotTransition{});
        router.changeScreen(&in, true);
        router.update(kDt);
        const bool outFaded = router.isTransitioning() && router.current() == &out &&
                              router.host().peek(11)->getChildren()[0]->getOpacity() == 235 &&
                              router.host().peek(11)->getPosition().x == 0.0f && bar->getOpacity() == 255;
        int n               = 1;
        for (; n < 100 && router.current() == &out; ++n)
            router.update(kDt);
        const bool arrived        = router.current() == &in && router.host().peek(0)->getChildrenCount() == 1 &&
                                    router.host().peek(11)->getChildrenCount() == 1;
        ax::Node* workIn          = arrived ? router.host().peek(11)->getChildren()[0] : nullptr;
        const bool inSlidesNoFade = arrived && workIn != nullptr && workIn->getOpacity() == 255 &&
                                    router.host().peek(0)->getPosition().x == 0.0f &&
                                    router.host().peek(11)->getPosition().x > 700.0f &&
                                    router.host().peek(101)->getPosition().x < -400.0f;
        for (; n < 100 && router.isTransitioning(); ++n)
            router.update(kDt);
        const bool ended = !router.isTransitioning() && workIn != nullptr &&
                           router.host().peek(0)->getPosition().x == 0.0f &&
                           router.host().peek(11)->getPosition().x == 0.0f &&
                           router.host().peek(101)->getPosition().x == 0.0f && bar->getOpacity() == 255;
        check("change: no-slide outgoing fades; incoming slides from right/left with no fade-in",
              outFaded && inSlidesNoFade && ended);
    }
    {
        // Incoming fadeInOnEnter (+0x38f) with outgoing slides but no incoming slide: the fade-in step
        // must be 20 even through the mixed branch, or fadeInStep(0) hangs the In phase.
        struct WantFade : TestScreen
        {
            explicit WantFade(ScreenLog* log) : TestScreen(log, 60, false) { _slideFlags = {}; }
            bool fadeInOnEnter() const override { return true; }
            const char* debugName() const override { return "nav-want-fade"; }
        };
        ax::Node* owner = ax::Node::create();
        UiScreenRouter router(owner);
        struct OutSlide : TestScreen
        {
            explicit OutSlide(ScreenLog* log) : TestScreen(log, 11, false) {}
            const char* debugName() const override { return "nav-out-slide"; }
        };
        ScreenLog la;
        ScreenLog lb;
        OutSlide outSlide(&la);
        WantFade fadeIn(&lb);
        router.changeScreen(&outSlide, false);
        router.setTransition(SlotTransition{});
        router.changeScreen(&fadeIn, true);
        int n = 0;
        for (; n < 100 && router.isTransitioning(); ++n)
            router.update(kDt);
        const bool done = !router.isTransitioning() && router.current() == &fadeIn &&
                          router.host().peek(60)->getChildrenCount() == 1 &&
                          router.host().peek(60)->getChildren()[0]->getOpacity() == 255;
        check("change: incoming fadeInOnEnter with outgoing slide completes the 20-step fade-in", done);
    }
    {
        // Slot fades reach through composite wrappers whose Node cascade is off by default (UnitDisplay /
        // VisionCardUI / EdgeAnimePlayer / SS5 players): the leaf must fade, not just the wrapper.
        ax::Node* owner = ax::Node::create();
        UiSlotHost host(owner);
        // A recognised composite root (UiScene-like), then wrappers with Node's default cascade OFF.
        auto* root    = ax::Node::create();
        auto* wrapper = ax::Node::create();
        auto* inner   = ax::Node::create();
        auto* leaf    = ax::Sprite::create();
        root->setCascadeOpacityEnabled(true);
        root->addChild(wrapper);
        wrapper->addChild(inner);
        inner->addChild(leaf);
        host.slot(11)->addChild(root);
        const bool first      = host.fadeOutStep(11, 128);
        const bool outerFaded = !first && root->getDisplayedOpacity() == 127 && wrapper->getDisplayedOpacity() == 127 &&
                                inner->getDisplayedOpacity() == 127 && leaf->getDisplayedOpacity() == 127;
        const bool outDone    = host.fadeOutStep(11, 128) && leaf->getDisplayedOpacity() == 0;
        host.startFadeIn(11);
        const bool zeroIn = leaf->getDisplayedOpacity() == 0;
        bool inDone       = false;
        for (int i = 0; i < 40 && !inDone; ++i)
            inDone = host.fadeInStep(11, 20);
        check("fade: nested composite wrappers cascade to leaf sprites (EdgeAnime/UnitDisplay/VC)",
              outerFaded && outDone && zeroIn && inDone && leaf->getDisplayedOpacity() == 255);
    }

    {
        // Chrome singletons: header/footer/ticker sit on slots 104/106 and slides use the client's offsets.
        ax::Node* owner = ax::Node::create();
        UiSlotHost host(owner);
        UiChrome& chrome = host.chrome();
        check("chrome: no header/footer/ticker by default", !chrome.existsHeader() && !chrome.existsFooter() &&
                                                                !chrome.hasTicker() && !chrome.headerHidden() &&
                                                                !chrome.footerHidden());

        UiScene* hdr = UiScene::create();
        chrome.setHeader(hdr);
        check("chrome: setHeader puts the singleton in slot 104 and existsHeader reads it",
              chrome.existsHeader() && chrome.header() == hdr && host.peek(104)->getChildrenCount() == 1);
        chrome.slideOutHeader();
        host.update(0.085f);
        const float headerMid = chrome.headerOffset();
        host.update(0.085f);
        check("chrome: header slides out 0 -> 170 over 0.17s (half of 170*0.002)",
              chrome.headerHidden() && headerMid > 0.0f && headerMid < 170.0f && chrome.headerOffset() == 170.0f);
        chrome.slideOutHeader();
        check("chrome: repeated slideOutHeader is a no-op", chrome.headerOffset() == 170.0f);
        chrome.slideInHeader();
        host.update(0.17f);
        check("chrome: header slides back 170 -> 0 and clears hidden",
              !chrome.headerHidden() && chrome.headerOffset() == 0.0f);
        chrome.clearHeader();
        check("chrome: clearHeader removes the singleton", !chrome.existsHeader() && chrome.header() == nullptr);

        UiScene* ftr = UiScene::create();
        chrome.setFooter(ftr);
        chrome.slideOutFooter();
        host.update(0.1f);
        const bool footerLiveMidSlide = host.isActive(106);
        host.update(0.154f);
        check("chrome: footer slides out 0 -> -254 over 0.254s and disables input on arrival",
              chrome.footerHidden() && chrome.footerOffset() == -254.0f && footerLiveMidSlide && !host.isActive(106));
        chrome.slideInFooter();
        host.update(0.254f);
        check("chrome: footer slides back to 0 and re-enables input",
              !chrome.footerHidden() && chrome.footerOffset() == 0.0f && host.isActive(106));
        chrome.slideInstantOutFooter();
        check("chrome: slideInstantOutFooter parks at -254 with no animation",
              chrome.footerHidden() && chrome.footerOffset() == -254.0f && !host.isActive(106));

        // resetOffsets (router transitions) must preserve the chrome slots while clearing the work band.
        host.slot(11);
        host.setSlotOffset(11, ax::Vec2{9.0f, 0.0f});
        host.resetOffsets();
        check("chrome: resetOffsets leaves header/footer offsets untouched and resets work slots",
              host.peek(106)->getPositionY() == -254.0f && host.peek(11)->getPosition().x == 0.0f);

        chrome.setTickerMessage("Hello ticker");
        const bool tickerStarted = chrome.hasTicker() && chrome.tickerVisible() && chrome.tickerInfoVisible() &&
                                   chrome.tickerText() == "Hello ticker" && !chrome.tickerActionFinished();
        host.update(2.0f);
        const bool tickerHolding = !chrome.tickerActionFinished() && chrome.tickerInfoVisible();
        host.update(3.0f);
        check("chrome: ticker enters, holds, and scrolls out to completion",
              tickerStarted && tickerHolding && chrome.tickerActionFinished());
        chrome.setTickerInvisibleInfo();
        check("chrome: setTickerInvisibleInfo hides the info nodes only",
              !chrome.tickerInfoVisible() && chrome.tickerVisible());
        chrome.setTickerVisible(true);
        chrome.onSceneChange();
        check("chrome: onSceneChange hides ticker info", !chrome.tickerInfoVisible());
        chrome.setTickerType(2);
        chrome.setTickerVisible(true);
        check("chrome: type 2 enables the news ticker variant", chrome.tickerType() == 2 && chrome.tickerInfoVisible());
        chrome.setTickerEntries({UiTickerEntry{1, "first log"}, UiTickerEntry{2, "news flash"}});
        const bool firstEntry =
            chrome.tickerType() == 1 && chrome.tickerText() == "first log" && chrome.tickerInfoVisible();
        host.update(4.0f);
        check("chrome: ticker feed advances entries and switches type",
              firstEntry && chrome.tickerType() == 2 && chrome.tickerText() == "news flash");
        chrome.clearTicker();
        check("chrome: clearTicker removes the ticker", !chrome.hasTicker() && !chrome.tickerInfoVisible());

        // Header/footer slide skip when ScrlLayer slide-enable is off (GameScene::slideLayer 0x1e851cc).
        chrome.setHeader(UiScene::create());
        host.setSlideEnable(104, false);
        chrome.slideOutHeader();
        host.update(0.2f);
        check("chrome: a slide-disabled header layer is not moved", chrome.headerOffset() == 0.0f);
    }

    // ---- layout coordinates (stage 1): LayoutTypes values, the UiPlacement conversion boundary ----
    {
        const layout::LayoutRect r{10.0f, 20.0f, 100.0f, 40.0f};
        const bool pts = r.topLeft().x == 10.0f && r.topLeft().y == 20.0f && r.center().x == 60.0f &&
                         r.center().y == 40.0f && r.bottomLeft().y == 60.0f && r.bottomRight().x == 110.0f;
        const layout::LayoutRect off = r.offset(layout::LayoutDelta{5.0f, -7.0f});
        const bool moved = off.x == 15.0f && off.y == 13.0f && off.w == 100.0f && off.h == 40.0f && r.x == 10.0f &&
                           r.y == 20.0f;  // offset copies; the source is untouched
        const bool inside =
            r.contains(layout::LayoutPoint{10.0f, 20.0f}) && r.contains(layout::LayoutPoint{110.0f, 60.0f}) &&
            r.contains(layout::LayoutPoint{60.0f, 40.0f}) && !r.contains(layout::LayoutPoint{9.0f, 20.0f}) &&
            !r.contains(layout::LayoutPoint{111.0f, 61.0f});
        check("layout: LayoutRect points/offset/contains -- inclusive edges, offset copies", pts && moved && inside);

        const bool sizeValid = layout::LayoutSize{120.0f, 50.0f}.valid() && layout::LayoutSize{}.valid() &&
                               !layout::LayoutSize{-1.0f, 50.0f}.valid() && !layout::LayoutSize{1.0f, -0.5f}.valid();
        check("layout: LayoutSize validity is explicit (non-negative by convention, no throwing)", sizeValid);
    }
    {
        const layout::LayoutFrame root = layout::LayoutFrame::root(1136.0f);
        const bool flip                = layout::toScenePoint(layout::LayoutPoint{0.0f, 0.0f}, root).y == 1136.0f &&
                                         layout::toScenePoint(layout::LayoutPoint{640.0f, 1136.0f}, root).y == 0.0f &&
                                         layout::toScenePoint(layout::LayoutPoint{320.0f, 568.0f}, root).y == 568.0f;
        const layout::LayoutPoint corners[] = {
            {0.0f, 0.0f},
            {640.0f, 1136.0f},
            {320.0f, 568.0f},
            {640.0f, 0.0f},
        };
        bool roundTrip = true;
        for (const auto& p : corners)
        {
            const ax::Vec2 s = layout::toScenePoint(p, root);
            const auto q     = layout::fromScenePoint(s, root);
            roundTrip        = roundTrip && q.x == p.x && q.y == p.y;
        }
        const layout::LayoutFrame f100{100.0f};
        const ax::Rect yr = layout::toSceneRect(layout::LayoutRect{10.0f, 20.0f, 30.0f, 40.0f}, f100);
        const bool rectOk = yr.origin.x == 10.0f && yr.origin.y == 40.0f && yr.size.width == 30.0f &&
                            yr.size.height == 40.0f;  // bottom edge y+h flips to origin.y
        check("layout: toScenePoint/fromScenePoint flip + boundary round-trip; toSceneRect is y-up",
              flip && roundTrip && rectOk);
    }
    {
        const layout::LayoutFrame f{1000.0f};
        const layout::LayoutPoint tl{37.0f, 11.0f};
        const layout::LayoutSize drawn{120.0f, 50.0f};  // non-square on purpose
        const float anchors[][2] = {{0.0f, 0.0f}, {0.5f, 0.0f}, {1.0f, 0.0f}, {0.0f, 0.5f}, {0.5f, 0.5f},
                                    {1.0f, 0.5f}, {0.0f, 1.0f}, {0.5f, 1.0f}, {1.0f, 1.0f}};
        bool allOk               = true;
        layout::placeNode(nullptr, f, tl, drawn, ax::Vec2{});  // null node: safe no-op, must not crash
        for (const auto& a : anchors)
        {
            ax::Node* n = ax::Node::create();
            layout::placeNode(n, f, tl, drawn, ax::Vec2{a[0], a[1]});
            const float lx = tl.x + a[0] * drawn.w;
            const float ly = tl.y + (1.0f - a[1]) * drawn.h;
            allOk          = allOk && n->getAnchorPoint().x == a[0] && n->getAnchorPoint().y == a[1] &&
                             n->getPositionX() == lx && n->getPositionY() == f.height - ly;
        }
        ax::Node* nTop = ax::Node::create();
        layout::placeNode(nTop, f, tl, drawn, ax::Vec2{0.0f, 1.0f});
        const bool topLeftOk = nTop->getPositionY() == f.height - tl.y && nTop->getPositionX() == tl.x;
        check("placement: all 9 Axmol anchors place the drawn box; top-left sits at frame.height - topLeft.y",
              allOk && topLeftOk);
    }
    {
        const layout::LayoutFrame f{1000.0f};
        ax::Sprite* spr = ax::Sprite::create();
        spr->setContentSize(ax::Size{100.0f, 40.0f});
        spr->setScaleX(2.0f);
        spr->setScaleY(0.5f);
        const layout::LayoutSize drawn = layout::drawnSize(spr);  // post-scale: 200 x 20
        const bool dsOk                = drawn.w == 200.0f && drawn.h == 20.0f;
        layout::placeNode(spr, f, layout::LayoutPoint{50.0f, 100.0f}, drawn, ax::Vec2{0.5f, 0.5f});
        const bool centerOk = spr->getPositionX() == 150.0f && spr->getPositionY() == 890.0f;
        layout::placeNodeInRect(spr, f, layout::LayoutRect{50.0f, 100.0f, 200.0f, 20.0f}, ax::Vec2{1.0f, 0.0f});
        const bool brOk = spr->getPositionX() == 250.0f && spr->getPositionY() == 880.0f;
        check("placement: scaled sprite uses post-scale drawn size (100x40 @ 2x0.5 -> 200x20), center + bottom-right",
              dsOk && centerOk && brOk);
    }
    {
        ax::Layer* layer       = ax::Layer::create();  // Layer's default ignore-anchor flag is true
        const bool flagDefault = layer->isIgnoreAnchorPointForPosition();
        layout::placeNode(layer, layout::LayoutFrame{1000.0f}, layout::LayoutPoint{10.0f, 20.0f},
                          layout::LayoutSize{100.0f, 50.0f}, ax::Vec2{0.5f, 0.5f});
        const bool ok = flagDefault && !layer->isIgnoreAnchorPointForPosition() && layer->getAnchorPoint().x == 0.5f &&
                        layer->getAnchorPoint().y == 0.5f && layer->getPositionX() == 60.0f &&
                        layer->getPositionY() == 955.0f;
        check("placement: a Layer's ignore-anchor flag is cleared so the anchor is honored", ok);
    }

    // ---- layout coordinates (stage 2): placeNodeAnchor, fromSceneRect, the UiScene row queries ----
    {
        const layout::LayoutFrame f{1000.0f};
        ax::Node* n = ax::Node::create();
        layout::placeNodeAnchor(n, f, layout::LayoutPoint{100.0f, 200.0f}, ax::Vec2{0.5f, 0.5f});
        const ax::Vec2 expect = layout::toScenePoint(layout::LayoutPoint{100.0f, 200.0f}, f);
        const bool anchorOk   = n->getAnchorPoint().x == 0.5f && n->getAnchorPoint().y == 0.5f &&
                                n->getPositionX() == expect.x && n->getPositionY() == expect.y;
        layout::placeNodeAnchor(nullptr, f, layout::LayoutPoint{}, ax::Vec2{});  // null: safe no-op
        const ax::Rect sceneRect{30.0f, 40.0f, 50.0f, 60.0f};                    // y-up bottom-left
        const layout::LayoutRect back = layout::fromSceneRect(sceneRect, f);
        const ax::Rect fwd            = layout::toSceneRect(back, f);
        const bool invOk = back.x == 30.0f && back.w == 50.0f && back.h == 60.0f &&
                           fwd.origin.x == sceneRect.origin.x && fwd.origin.y == sceneRect.origin.y &&
                           fwd.size.width == sceneRect.size.width && fwd.size.height == sceneRect.size.height;
        check("placement: placeNodeAnchor sets anchor+position (y-flip); fromSceneRect inverts toSceneRect",
              anchorOk && invOk);
    }
    {
        UiScene* ui          = UiScene::create();  // EarlyBird default, 640x960; earlybird_bg authored (14,69,612,782)
        const bool missOrg   = !ui->rowOrigin("no_such_row").has_value();
        const bool missSize  = !ui->rowExplicitSize("no_such_row").has_value();
        const bool missRect  = !ui->resolveRowRect("no_such_row", layout::LayoutSize{1.0f, 1.0f}).has_value();
        const auto org       = ui->rowOrigin("earlybird_bg");
        const auto sz        = ui->rowExplicitSize("earlybird_bg");
        const bool originOk  = org.has_value() && org->x == 14.0f && org->y == 69.0f;
        const bool sizeOk    = sz.has_value() && sz->w == 612.0f && sz->h == 782.0f;
        const auto resolved  = ui->resolveRowRect("earlybird_bg", layout::LayoutSize{1.0f, 1.0f});
        const bool resolveOk = resolved.has_value() && resolved->x == 14.0f && resolved->y == 69.0f &&
                               resolved->w == 612.0f && resolved->h == 782.0f;  // explicit axes win over `drawn`
        check("layout: UiScene row queries -- missing row nullopt; earlybird_bg origin/explicit/resolve",
              missOrg && missSize && missRect && originOk && sizeOk && resolveOk);
    }
    {
        // Layout point -> touch walk roundtrip: the EarlyBird close button is a layout rect at (572,67,56,56).
        UiScene* ui           = UiScene::create();
        const std::string hit = ui->handleTouchAt(layout::LayoutPoint{600.0f, 95.0f});
        ui->handlePointerUp(layout::LayoutPoint{600.0f, 95.0f});
        const std::string miss = ui->handleTouchAt(layout::LayoutPoint{5.0f, 5.0f});
        ui->cancelTouch();
        check(
            "layout: handleTouchAt(LayoutPoint) roundtrip -- layout point hits EarlyBird btn_close; empty point misses",
            hit == "btn_close" && miss.empty());
    }
    {
        // `rowYOffset` folds into the STORED y, so query, resolve and the old y-up reading agree:
        // H - (y + offset) - h. The fixture is the default config plus one offset row.
        UiLayoutConfig c             = UiScene::defaultConfig();
        c.tag                        = "NAVCHECK_OFFSET";
        c.rowYOffset["earlybird_bg"] = -20.0f;  // moves the row UP 20 design px
        UiScene* ui                  = UiScene::create(c);
        const bool built             = ui != nullptr;
        const auto org               = built ? ui->rowOrigin("earlybird_bg") : std::nullopt;
        const bool offOk             = org.has_value() && org->x == 14.0f && org->y == 49.0f;  // 69 + (-20)
        const auto resolved = built ? ui->resolveRowRect("earlybird_bg", layout::LayoutSize{1.0f, 1.0f}) : std::nullopt;
        const bool resOk    = resolved.has_value() && resolved->y == 49.0f && resolved->w == 612.0f;
        const auto scene    = layout::toSceneRect(layout::LayoutRect{14.0f, 49.0f, 612.0f, 782.0f},
                                                  built ? ui->frame() : layout::LayoutFrame::root(960.0f));
        const bool oldForm  = scene.origin.y == 960.0f - (69.0f + (-20.0f)) - 782.0f && scene.origin.y == 129.0f;
        const auto plain    = built ? ui->rowOrigin("btn_close") : std::nullopt;
        const bool plainOk  = plain.has_value() && plain->y == 67.0f;  // no offset: untouched
        check("layout: rowYOffset shifts the stored row (origin/resolve) and matches the old H-(y+off)-h form",
              built && offOk && resOk && oldForm && plainOk);
    }
    {
        // The natural-size sentinel (the client's `w = h = -1` spelling, `setSubHeaderUiBtn`): resolveAxis/
        // resolveSize fill a negative axis from `drawn`, per axis; explicit axes win; the result is always valid.
        const bool axisOk =
            layout::resolveAxis(120.0f, 999.0f) == 120.0f && layout::resolveAxis(-1.0f, 999.0f) == 999.0f;
        const auto full   = layout::resolveSize(layout::LayoutSize{-1.0f, -1.0f}, layout::LayoutSize{64.0f, 32.0f});
        const auto half   = layout::resolveSize(layout::LayoutSize{100.0f, -1.0f}, layout::LayoutSize{64.0f, 32.0f});
        const auto none   = layout::resolveSize(layout::LayoutSize{10.0f, 20.0f}, layout::LayoutSize{1.0f, 1.0f});
        const bool sizeOk = full.w == 64.0f && full.h == 32.0f && full.valid() && half.w == 100.0f && half.h == 32.0f &&
                            half.valid() && none.w == 10.0f && none.h == 20.0f;
        check("layout: resolveSize fills the -1 sentinel per axis; explicit axes win; result valid", axisOk && sizeOk);
    }
    {
        // UiScrollList, headless: no bar (zero track -> no art), no shadows; clip/rows are the geometry.
        ax::Node* owner = ax::Node::create();
        UiScrollList list;
        UiScrollList::Spec spec;
        spec.frame        = layout::LayoutFrame::root(1136.0f);
        spec.clip         = layout::LayoutRect{10.0f, 100.0f, 640.0f, 400.0f};
        spec.bar          = layout::LayoutRect{};
        spec.rowHeight    = 50.0f;
        spec.shadows      = false;
        const bool initOk = list.init(owner, spec);
        list.setRows(10);  // content 500 > clip 400 -> maxScroll 100
        const bool geoOk = initOk && list.viewport().y == 100.0f && list.viewport().w == 640.0f &&
                           list.contentSize().h == 500.0f && list.maxScroll() == 100.0f &&
                           list.scrollOffset().x == 0.0f && list.scrollOffset().y == 0.0f;
        const bool cpOk  = list.contentPoint(layout::LayoutPoint{10.0f, 200.0f}).y == 100.0f &&
                           list.contentPoint(layout::LayoutPoint{10.0f, 100.0f}).y == 0.0f;
        const bool rowOk = list.rowAt(layout::LayoutPoint{10.0f, 150.0f}) == 1 &&  // content y 50 -> row 1
                           list.rowAt(layout::LayoutPoint{10.0f, 499.0f}) == 7 &&  // content y 399 -> row 7
                           list.rowAt(layout::LayoutPoint{5.0f, 150.0f}) == -1;    // outside the clip
        check("scroll: viewport/contentSize/maxScroll; scrollOffset {0,0}; contentPoint; rowAt maps the clip point",
              geoOk && cpOk && rowOk);
        // Finger UP (layout y decreases) -> scroll grows, clamped at maxScroll; 200 px travel is not a tap.
        const bool dragOk = list.startDrag(layout::LayoutPoint{320.0f, 300.0f}) &&
                            (list.dragTo(layout::LayoutPoint{320.0f, 250.0f}), list.scrollOffset().y == 50.0f) &&
                            (list.dragTo(layout::LayoutPoint{320.0f, 100.0f}), list.scrollOffset().y == 100.0f) &&
                            !list.endDrag(layout::LayoutPoint{320.0f, 100.0f});
        list.startDrag(layout::LayoutPoint{320.0f, 300.0f});
        list.dragTo(layout::LayoutPoint{320.0f, 295.0f});
        const bool tapOk = list.endDrag(layout::LayoutPoint{320.0f, 295.0f});  // 5 px: a TAP
        list.startDrag(layout::LayoutPoint{320.0f, 300.0f});
        list.dragTo(layout::LayoutPoint{320.0f, 150.0f});
        list.cancelDrag();
        const bool cancelOk = !list.isDragging() && list.scrollOffset().y == 100.0f;  // cancel does not rewind
        check("scroll: finger-up drag grows the offset (clamped), long drag is no tap, short drag is, cancel keeps",
              dragOk && tapOk && cancelOk);
    }
    {
        // The deck pager's conventions (PrepUi.cpp buildDeckPager / getMarkPosition) as pure placement math on
        // the 1136 root: mark TOP = rowTop - 3; arrows centre on the row (rowTop + 2).
        const layout::LayoutFrame f = layout::LayoutFrame::root(1136.0f);
        constexpr float kRowTop     = 306.0f;  // the mission's mark row top (layout, y-down)
        ax::Node* mark              = ax::Node::create();
        layout::placeNodeAnchor(mark, f, layout::LayoutPoint{100.0f, kRowTop - 3.0f}, ax::Vec2{0.0f, 1.0f});
        const bool markOk = mark->getPositionY() == 1136.0f - (kRowTop - 3.0f) && mark->getPositionY() == 833.0f;
        ax::Node* left    = ax::Node::create();
        ax::Node* right   = ax::Node::create();
        layout::placeNodeAnchor(left, f, layout::LayoutPoint{439.0f, kRowTop + 2.0f}, ax::Vec2{0.5f, 0.5f});
        layout::placeNodeAnchor(right, f, layout::LayoutPoint{611.0f, kRowTop + 2.0f}, ax::Vec2{0.5f, 0.5f});
        const bool arrowOk = left->getPositionX() == 439.0f && left->getPositionY() == 828.0f &&
                             right->getPositionX() == 611.0f && right->getPositionY() == 828.0f;
        check("pager: mark top = rowTop - 3 (306 -> 303 -> y-up 833); arrow centres (439/611, 308) -> (..., 828)",
              markOk && arrowOk);
    }

    std::printf("NAVCHECK: %d failure(s)\n", fails);
    return fails;
}
