#include "ExampleNode.h"
#include "core/Log.h"

#include <cstdio>

namespace
{
// The reference frame's own size -- the shape's only constant, and the k-prefix's one job.
constexpr float kSpriteSize = 128.0f;
}  // namespace

ExampleNode* ExampleNode::create()
{
    auto* p = new (std::nothrow) ExampleNode();
    if (p && p->init())
    {
        p->autorelease();
        return p;
    }
    delete p;
    return nullptr;
}

bool ExampleNode::init()
{
    if (!Node::init())
        return false;
    auto* sp = ax::Sprite::createWithSpriteFrameName("example_shape.png");
    if (!sp)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("EXAMNODE: frame 'example_shape.png' did not resolve -- the shape cannot be built"),
                   {{"logical", "example_shape.png"}, {"kind", "sprite_frame"}});
        return false;
    }
    sp->setAnchorPoint(ax::Vec2(0.5f, 0.5f));
    addChild(sp);
    _sprite = sp;
    hide();
    printf("EXAMNODE: built -- sprite %.0fx%.0f, anchor 0.5/0.5\n", kSpriteSize, kSpriteSize);
    return true;
}

void ExampleNode::show(float x, float y, std::function<void()> onShown)
{
    if (!_sprite)
        return;
    _sprite->setPosition(x, y);
    setVisible(true);
    // The one-shot callback, the engine's own way: a CallFunc on the action queue, not a timer.
    runAction(ax::CallFunc::create([onShown] {
        if (onShown)
            onShown();
    }));
    printf("EXAMNODE: show @%.0f,%.0f\n", x, y);
}

void ExampleNode::hide()
{
    setVisible(false);
}
