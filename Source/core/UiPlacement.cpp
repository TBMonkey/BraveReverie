// UiPlacement.cpp -- see UiPlacement.h. The ONLY module that flips y (`frame.height - y`); the
// health guard whitelists `UiPlacement.*` for that expression, so no other file may contain it.
#include "UiPlacement.h"

#include <cmath>

namespace layout
{
ax::Vec2 toScenePoint(LayoutPoint p, LayoutFrame frame)
{
    return {p.x, frame.height - p.y};
}

LayoutPoint fromScenePoint(ax::Vec2 scene, LayoutFrame frame)
{
    return {scene.x, frame.height - scene.y};
}

ax::Rect toSceneRect(LayoutRect r, LayoutFrame frame)
{
    // The design rect's BOTTOM edge (y + h, y-down) becomes the y-up rect's origin.y.
    return {r.x, frame.height - (r.y + r.h), r.w, r.h};
}

void placeNode(ax::Node* node, LayoutFrame frame, LayoutPoint topLeft, LayoutSize drawn, ax::Vec2 axmolAnchor)
{
    if (node == nullptr)
        return;  // safe no-op: a missing node is a build gap, not a crash here
    // Axmol anchors are bottom-left y-up; the layout box is top-left y-down, so the anchor's y-down
    // offset from the box top is (1 - anchor.y) * drawn.h.
    const float lx = topLeft.x + axmolAnchor.x * drawn.w;
    const float ly = topLeft.y + (1.0f - axmolAnchor.y) * drawn.h;
    if (node->isIgnoreAnchorPointForPosition())
        node->setIgnoreAnchorPointForPosition(false);  // Layer/Scene: honor the anchor we are about to set
    node->setAnchorPoint(axmolAnchor);
    node->setPosition(lx, frame.height - ly);
}

void placeNodeInRect(ax::Node* node, LayoutFrame frame, LayoutRect bounds, ax::Vec2 axmolAnchor)
{
    placeNode(node, frame, bounds.topLeft(), {bounds.w, bounds.h}, axmolAnchor);
}

void placeNodeAnchor(ax::Node* node, LayoutFrame frame, LayoutPoint anchorPoint, ax::Vec2 axmolAnchor)
{
    if (node == nullptr)
        return;  // safe no-op, as in placeNode
    if (node->isIgnoreAnchorPointForPosition())
        node->setIgnoreAnchorPointForPosition(false);  // honor the anchor we are about to set
    node->setAnchorPoint(axmolAnchor);
    node->setPosition(toScenePoint(anchorPoint, frame));
}

LayoutRect fromSceneRect(ax::Rect r, LayoutFrame frame)
{
    // The y-up rect's BOTTOM edge (origin.y) is the design rect's TOP (y + h), y-down.
    return {r.origin.x, frame.height - (r.origin.y + r.size.height), r.size.width, r.size.height};
}

LayoutSize drawnSize(const ax::Node* node)
{
    if (node == nullptr)
        return {};
    const ax::Vec2& cs = node->getContentSize();
    return {cs.width * std::fabs(node->getScaleX()), cs.height * std::fabs(node->getScaleY())};
}
}  // namespace layout
