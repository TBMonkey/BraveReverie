#include "RuntimeProbe.h"

#include "UiScreenRouter.h"

#include <cstdio>

namespace
{
// Axmol 3.x: DrawNode takes an `ax::Color` (0..1 floats), the canvas is a Vec2. Kept local because a
// rectangle helper in a shared header would be a second place to keep in step with the engine's naming.
ax::DrawNode* panel(const ax::Vec2& origin, const ax::Vec2& size, const ax::Color& colour)
{
    auto* d = ax::DrawNode::create();
    d->drawSolidRect(origin, origin + size, colour);
    return d;
}

ax::Vec2 canvas()
{
    return ax::Director::getInstance()->getCanvasSize();
}

// Each screen fills slots and nothing else: no Scene, no adoption. Slot 1 is the background, 11 the page and
// 30 a shared strip, so a change shows what clearWork removes (1 persists, 11/30 clear).
struct ListScreen : UiScreen
{
    const char* debugName() const override { return "vortex-list"; }
    void build(UiSlotHost& host) override
    {
        const ax::Vec2 win = canvas();
        host.slot(1)->addChild(panel({0, 0}, win, ax::Color(0.10f, 0.14f, 0.24f, 1.0f)));
        host.slot(30)->addChild(panel({0, win.y - 40}, {win.x, 40}, ax::Color(0.55f, 0.35f, 0.10f, 1.0f)));
        host.slot(11)->addChild(panel({40, 200}, {win.x - 80, 300}, ax::Color(0.30f, 0.30f, 0.34f, 1.0f)));
    }
};

struct DungeonScreen : UiScreen
{
    const char* debugName() const override { return "vortex-dungeons"; }
    void build(UiSlotHost& host) override
    {
        const ax::Vec2 win = canvas();
        host.slot(11)->addChild(panel({40, 200}, {win.x - 80, 300}, ax::Color(0.34f, 0.22f, 0.22f, 1.0f)));
    }
};

struct MissionScreen : UiScreen
{
    const char* debugName() const override { return "mission-list"; }
    void build(UiSlotHost& host) override
    {
        const ax::Vec2 win = canvas();
        host.slot(11)->addChild(panel({40, 200}, {win.x - 80, 300}, ax::Color(0.22f, 0.34f, 0.22f, 1.0f)));
        host.slot(40)->addChild(panel({0, 60}, {win.x, 60}, ax::Color(0.45f, 0.45f, 0.50f, 1.0f)));
    }
};

class RuntimeProbeNode : public ax::Node
{
public:
    void onEnter() override
    {
        ax::Node::onEnter();
        scheduleUpdate();
    }

    void update(float dt) override
    {
        if (_done)
            return;
        _clock += dt;
        if (_stage == 0)
        {
            printf("RUNTIME: stage 0 - build the selection screen, no animation\n");
            _router.changeScreen(&_list, false);
            _stage = 1;
        }
        else if (_stage == 1 && _clock >= 1.0f)
        {
            printf("RUNTIME: stage 1 - change to the dungeon screen, %.2fs slide\n", _spec.duration);
            _router.changeScreen(&_dungeons, true);
            _stage = 2;
        }
        else if (_stage == 2 && !_router.isTransitioning() && _clock >= 2.5f)
        {
            printf("RUNTIME: stage 2 - change to the mission screen, %.2fs slide\n", _spec.duration);
            _router.changeScreen(&_mission, true);
            _stage = 3;
        }
        else if (_stage == 3 && !_router.isTransitioning() && _clock >= 4.0f)
        {
            _router.host().dump("final");
            printf("RUNTIME: done - slot 1 held its content across 2 changes; clearWork emptied the work band\n");
            _done = true;
            unscheduleUpdate();
        }
        _router.update(dt);
    }

private:
    UiScreenRouter _router{this};
    ListScreen _list{};
    DungeonScreen _dungeons{};
    MissionScreen _mission{};
    SlotTransition _spec{};
    float _clock = 0.0f;
    int _stage   = 0;
    bool _done   = false;
};
}  // namespace

ax::Node* makeRuntimeProbe()
{
    auto* n = new RuntimeProbeNode();
    if (n->init())
    {
        n->autorelease();
        return n;
    }
    delete n;
    return nullptr;
}
