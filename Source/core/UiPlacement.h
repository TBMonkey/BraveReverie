// UiPlacement -- the ONE conversion boundary between the project's design space (LayoutTypes: top-left,
// y-down) and Axmol's scene space (y-up, anchor-based). Every `frame.height - y` flip in the codebase
// lives in UiPlacement.cpp; screens and content modules never flip y by hand.
#pragma once

#include "LayoutTypes.h"

#include "axmol/math/Rect.h"
#include "axmol/math/Vec2.h"
#include "axmol/scene/Node.h"

namespace layout
{
// The vertical extent a layout coordinate is expressed against. ROOT = the design height; a NESTED
// container = its own local height. designH is never hardcoded at a call site -- it arrives
// through the frame.
struct LayoutFrame
{
    float height{};

    static constexpr LayoutFrame root(float designH) { return {designH}; }
};

// Design point -> scene point: x passes through, y flips against the frame height.
ax::Vec2 toScenePoint(LayoutPoint p, LayoutFrame frame);
// Scene point -> design point (the touch boundary): the exact inverse of `toScenePoint`.
LayoutPoint fromScenePoint(ax::Vec2 scene, LayoutFrame frame);
// Design rect -> a y-up `ax::Rect` (origin = BOTTOM-left), for internal/legacy bridges only.
ax::Rect toSceneRect(LayoutRect r, LayoutFrame frame);

/** Place `node` so its DRAWN box (post-scale `drawn`) occupies the design box with top-left `topLeft`.
 *  `axmolAnchor` is Axmol's normalized bottom-left y-up anchor (top-left (0,1), center (0.5,0.5)):
 *  set as the node's anchor; position = anchor point in scene space. Ignore-anchor flag cleared. */
void placeNode(ax::Node* node, LayoutFrame frame, LayoutPoint topLeft, LayoutSize drawn, ax::Vec2 axmolAnchor);
// Same, with the box given as a design rect: the anchor is mapped inside `bounds`.
void placeNodeInRect(ax::Node* node, LayoutFrame frame, LayoutRect bounds, ax::Vec2 axmolAnchor);
// Place `node` so its ANCHOR (`axmolAnchor`, Axmol normalized bottom-left y-up) sits at the design point
// `anchorPoint`. Clears the ignore-anchor flag; position = toScenePoint(anchorPoint, frame).
void placeNodeAnchor(ax::Node* node, LayoutFrame frame, LayoutPoint anchorPoint, ax::Vec2 axmolAnchor);
// Scene rect -> design rect: the exact inverse of `toSceneRect`, for callers still holding a y-up `ax::Rect`
// (the PartyPrep picker's authored rects); screens convert once, here, and never by hand.
LayoutRect fromSceneRect(ax::Rect r, LayoutFrame frame);

// Resolve a box axis against the client's natural-size sentinel: an explicit axis wins; a NEGATIVE axis
// (the `w = h = -1` spelling, `setSubHeaderUiBtn`) means "the frame's own size" -> `drawn` fills it, per axis.
// Pure value math; `UiScene::resolveRowRect` is the only caller.
constexpr float resolveAxis(float explicitSize, float drawn)
{
    return explicitSize >= 0.0f ? explicitSize : drawn;
}
constexpr LayoutSize resolveSize(LayoutSize explicitSize, LayoutSize drawn)
{
    return {resolveAxis(explicitSize.w, drawn.w), resolveAxis(explicitSize.h, drawn.h)};
}

// The node's post-scale drawn size: `{contentSize.width * |scaleX|, contentSize.height * |scaleY|}`.
// Null node: `{0, 0}`.
LayoutSize drawnSize(const ax::Node* node);
}  // namespace layout
