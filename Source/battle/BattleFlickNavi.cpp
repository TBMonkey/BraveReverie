#include "BattleFlickNavi.h"
#include "core/Log.h"

#include <cstdio>

namespace
{
// The client's own frames and sizes (verified in `battle_ext2.plist` / `battle.plist`).
constexpr float kIconSize   = 128.0f;                       // every `battle_flick_*_btn` frame
constexpr float kIconGap    = 52.0f;                        // the near edge's distance from the anchor
constexpr float kIconCentre = kIconGap + kIconSize * 0.5f;  // 116
constexpr float kBgSize     = 208.0f;                       // `battle_flick_bg.png`
// OURS (see the header): the chevrons' distance from the anchor. Nothing in the client positions them.
constexpr float kArrowDist = 70.0f;
}  // namespace

BattleFlickNavi* BattleFlickNavi::create()
{
    auto* p = new (std::nothrow) BattleFlickNavi();
    if (p && p->init())
    {
        p->autorelease();
        return p;
    }
    delete p;
    return nullptr;
}

bool BattleFlickNavi::init()
{
    if (!Node::init())
        return false;
    const struct
    {
        const char* frame;
        ax::Sprite** slot;
    } sprites[] = {
        {"battle_flick_bg.png", &_bg},
        {"battle_flickarrow_top.png", &_arrow[0]},
        {"battle_flickarrow_bottom.png", &_arrow[1]},
        {"battle_flickarrow_left.png", &_arrow[2]},
        {"battle_flickarrow_right.png", &_arrow[3]},
        {"battle_flick_attackt_btn1.png", &_attack},
        {"battle_flick_ability_btn1.png", &_ability},
        {"battle_flick_defense_btn1.png", &_defense},
        {"battle_flick_item_btn1.png", &_item},
    };
    int built = 0;
    for (const auto& s : sprites)
    {
        auto* sp = ax::Sprite::createWithSpriteFrameName(s.frame);
        if (!sp)
        {
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("FLICKNAVI: frame '%s' did not resolve -- the overlay cannot be built", s.frame),
                       {{"logical", s.frame}, {"kind", "sprite_frame"}});
            continue;
        }
        sp->setAnchorPoint(ax::Vec2(0.5f, 0.5f));
        addChild(sp);  // creation order is the client's, and equal z draws in that order
        *s.slot = sp;
        ++built;
    }
    printf("FLICKNAVI: built %d/%zu sprite(s) -- bg %.0fx%.0f, icons %.0fx%.0f at %.0f px from the anchor%s\n", built,
           sizeof(sprites) / sizeof(sprites[0]), kBgSize, kBgSize, kIconSize, kIconSize, kIconCentre,
           built == (int)(sizeof(sprites) / sizeof(sprites[0])) ? "" : "  <-- INCOMPLETE");
    hide();
    return built > 0;
}

void BattleFlickNavi::show(const ax::Rect& tile, int slot)
{
    const float cx = tile.origin.x + tile.size.width * 0.5f;
    const float cy = tile.origin.y + tile.size.height * 0.5f;
    // The client's nudge, in this host's y-up space: `pos < 3` adds +16 x (left column, toward the screen
    // centre); `pos == 2 || pos == 5` is `cy - 32` in the client's y-down space = +32 here (toward the field).
    const int pos  = slot - 1;
    const float ax = cx + (pos < 3 ? 16.0f : -16.0f);
    const float ay = cy + ((pos == 2 || pos == 5) ? 32.0f : 0.0f);
    if (_bg)
        _bg->setPosition(ax, ay);
    if (_attack)
        _attack->setPosition(ax, ay + kIconCentre);  // up
    if (_defense)
        _defense->setPosition(ax, ay - kIconCentre);  // down
    if (_ability)
        _ability->setPosition(ax + kIconCentre, ay);  // right
    if (_item)
        _item->setPosition(ax - kIconCentre, ay);  // left
    if (_arrow[0])
        _arrow[0]->setPosition(ax, ay + kArrowDist);
    if (_arrow[1])
        _arrow[1]->setPosition(ax, ay - kArrowDist);
    if (_arrow[2])
        _arrow[2]->setPosition(ax - kArrowDist, ay);
    if (_arrow[3])
        _arrow[3]->setPosition(ax + kArrowDist, ay);
    setVisible(true);
    printf("FLICKNAVI: show slot %d -- tile centre (%.0f,%.0f) -> anchor (%.0f,%.0f) (pos %d: x%+d y%+d)\n", slot, cx,
           cy, ax, ay, pos, pos < 3 ? 16 : -16, (pos == 2 || pos == 5) ? 32 : 0);
    fflush(stdout);
}

void BattleFlickNavi::hide()
{
    setVisible(false);
}
