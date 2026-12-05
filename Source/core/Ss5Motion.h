// Plays one motion out of the game's own title pack (`spritestudio/title_animation/title_animation.ssbp`): the pack's
// parts as Axmol nodes, with its per-frame values written onto them. It is NOT a SpriteStudio runtime -- it reads a
// table `tools/ss5_bake_motion.py` produced from the pack, so nothing parses a format at load.
// The three rules it honours, each recovered from the vendored player: PART TREE -- a part's `x`/`y` are relative to
// its PARENT, so nodes nest by the pack's `parentIndex` (`SS5Player.cpp:1694` multiplies the parent matrix); DRAW
// ORDER -- the frame stream's order IS the paint order, last on top (`_partIndex`/`draw()`), not the part index;
// ALPHA -- each part's opacity is absolute, since `CustomSprite::setOpacity` (`SS5Player.cpp:2124`) never cascades.
// Axmol's anchor is the part's own: SS5 draws a cell centred on its origin (`SS5Player.cpp:1364`), so (0.5, 0.5).
#pragma once

#include "TitleAnimationData.h"

// MainScene.h is included for the Axmol umbrella + the AX_PROBE_LINE selection, the same way UiScene.h
// does it. Both lines must build, so the include has to come through the selector rather than naming
// `axmol/axmol.h` directly.
#include "MainScene.h"

#include <string>
#include <vector>

template <class MotionT>
class Ss5MotionT : public ax::Node
{
public:
    /** Build the part tree from `packDir/<motion.image>`, null (saying why) when the atlas or a cell is
     *  missing. `loop` is the client's `addPlayer` argument: 0 = forever, 1 = play once and HOLD the end. */
    static Ss5MotionT* create(const MotionT* motion, const std::string& packDir, int loop = 0);

    /** Build the motion WITHOUT its own clock -- for a part that plays another motion, whose frame the
     *  parent sets (the pack drives instances off the parent's frame, SS5Player.cpp:2316). */
    /** `drive == false` builds it WITHOUT its own clock: its parent sets its frame every tick. */
    static Ss5MotionT* createDriven(const MotionT* motion, const std::string& packDir, int loop = 0, bool drive = true);

    /** Restart from frame 0. */
    void restart();

    /** Put the playhead on `frame` now (a driven player's only clock). */
    void setFrameNumber(int frame);

    /** The frame currently applied, or -1 before the first update. */
    int currentFrame() const { return _frame; }

    /** True once the playhead has wrapped -- the motion has played through at least one full span. */
    bool wrappedOnce() const { return _wrapped; }

    void update(float dt) override;

private:
    bool build(const MotionT* motion, const std::string& packDir, bool drive, int loop);
    void apply(int frame);
    void driveInstance(int i, int frame);
    bool _drive = true;              // false = a driven child: its frame comes from the parent's instance rule
    int _loop   = 0;                 // 0 = forever; N = play N spans, then hold the last frame
    bool _done  = false;             // a finite loop has finished: no further frames
    bool _trace = false;             // PROBE_SS5_TRACE: print each instance part's playhead
    std::vector<Ss5MotionT*> _subs;  // parallel to _motion->parts; non-null where a part plays another motion

    const MotionT* _motion = nullptr;
    // Two nodes per part: `_nodes` is the part's ORIGIN (position + scale), `_sprites` its cell around that origin.
    // Axmol puts a child at the parent's ANCHOR POINT; the pack puts it at the parent's POSITION
    // (`SS5Player.cpp:1390`/`:1857`), half a cell wrong for a 168x40 part.
    std::vector<ax::Node*> _nodes;    // parallel to _motion->parts, in draw order
    std::vector<ax::Node*> _sprites;  // the cell of each part, or null for a part that draws nothing
    ax::Texture2D* _atlas = nullptr;
    float _elapsed        = 0.0f;
    int _frame            = -1;
    bool _wrapped         = false;
};

// The title pack was the first user; the battle packs instantiate the same class (`template class
// Ss5MotionT<...>` lives in the .cpp, so every pack's Motion type is a legal argument).
using Ss5Motion = Ss5MotionT<titlepack::Motion>;
