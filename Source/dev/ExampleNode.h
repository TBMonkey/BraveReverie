// ExampleNode -- R9's reference shape (CONVENTIONS.md §2.1): the ax::Node subclass, distilled from
// the battle screen's command overlay (its recovered geometry is BattleFlickNavi.h's). A shape, not
// game code: it compiles so the conventions stay exercised; nothing else includes it.
// What: one sprite placed at a point, plus a one-shot callback fired through a CallFunc.
// Why its own module: one concern, named for its client counterpart (the command overlay).
// Not modelled: touch handling, z-order, art -- the real overlay's concerns live in its own header.

#pragma once

#include "MainScene.h"  // the Axmol umbrella + the AX_PROBE_LINE selection (the project convention)

#include <functional>

class ExampleNode : public ax::Node
{
public:
    static ExampleNode* create();
    bool init() override;
    // Place the sprite at (x, y) and fire the one-shot callback on the next frame (no-op if unset).
    void show(float x, float y, std::function<void()> onShown);
    void hide();

private:
    ax::Sprite* _sprite = nullptr;
};
