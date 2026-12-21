// UiScrollList -- the client's scrolling list, one component: `ScrlLayer` 0x1f18514 (clip, drag, flick) +
// `ScrlObjectList` 0x1f2bcec (inertia) + `ScrollBar` 0x1f2e260 (the three-part bar). Physics read from the binary:
// a flick is a >8.0 px newest-minus-oldest delta, its velocity is `delta*0.5` clamped to ±17.0 and ×4.0
// (`setAccel` 0x1f2db18), each update multiplies by the 0.92 brake and stops below 0.05 (`update` 0x1f2beb8).
// Not modelled: page snapping, horizontal scroll, auto-scroll, the gold handle's own drag, and the bar's exact
// thumb-length formula (`ScrollBar::update` 0x1f2e90c is a rate table; the host keeps the area/content ratio).
// BOUNDARY: Spec clip/bar are LAYOUT rects (top-left, y-down) against `Spec::frame`; inputs take LayoutPoint.
// The only layout<->scene conversion is here, via UiPlacement; bar-internal math stays y-up scene-local.

#pragma once

#include "MainScene.h"
#include "core/UiPlacement.h"  // layout:: value types + the single y-flip boundary

#include <string>
#include <vector>

class UiScrollList
{
public:
    struct Spec
    {
        layout::LayoutRect clip;    // the client's `*_scroll_clip` row, LAYOUT space (top-left origin, y-down)
        layout::LayoutRect bar;     // the client's `*_scroll_bar` row, LAYOUT space
        layout::LayoutFrame frame;  // the vertical extent the layout rects are expressed against (page->frame())
        float rowHeight = 0.0f;     // the list's pitch (its objects' height)
        // The first row's top offset inside the clip (the client's `*_banner` y inside `clip_area`).
        float topInset = 0.0f;
        std::string barArtDir;  // the directory the plain `scroll_*` PNGs live in
        // The client's per-screen viewport fades (`scrollarea_shadow_top/bottom.png`, 16 px).
        bool shadows = true;
    };

    bool init(ax::Node* parent, const Spec& spec);
    // Content = rows × rowHeight; the bar only shows when the content exceeds the clip.
    void setRows(int count);
    // Variable-height rows (mixed banner bands); the caller places each row at its own cumulative top.
    void setRowHeights(const std::vector<float>& heights);

    // Top-origin content node (`LayoutFrame{0.0f}`: layout (x,y) -> local (x,-y)); `placeContentNode` places/adds
    // through it, raw children keep local y-up. It sits at `{0, _clipH + _scrollPx}` in the clip.
    ax::Node* content() const { return _content; }
    void placeContentNode(ax::Node* node, layout::LayoutPoint topLeft, layout::LayoutSize drawn, ax::Vec2 axmolAnchor);

    void scrollBy(float d);
    void update(float dt);

    // Gesture, in LAYOUT space (top-left, y-down). `endDrag` returns true when the gesture was a TAP (never moved
    // past 10 px), which is the client's button-vs-scroll split (`ScrlLayer::isScrl`).
    bool startDrag(layout::LayoutPoint p);
    void dragTo(layout::LayoutPoint p);
    bool endDrag(layout::LayoutPoint p);
    void cancelDrag();

    bool isDragging() const { return _dragging || _barDragging; }
    bool inClip(layout::LayoutPoint p) const;
    bool inBar(layout::LayoutPoint p) const;
    float scrollPx() const { return _scrollPx; }
    float maxScroll() const { return _maxScroll; }
    // The row index under a point (clip-space), or -1.
    int rowAt(layout::LayoutPoint p) const;
    // The clip rect itself, and the content's size: width = clip width, height = topInset + rows × rowHeight.
    layout::LayoutRect viewport() const { return _clipRect; }
    layout::LayoutSize contentSize() const { return {_clipRect.w, _contentH}; }
    // The scroll offset: `{0, _scrollPx}`, 0 = top and y increasing DOWNWARD (layout).
    layout::LayoutPoint scrollOffset() const { return {0.0f, _scrollPx}; }
    // A view point -> the content point under it: `viewPoint - viewport.topLeft() + scrollOffset`.
    layout::LayoutPoint contentPoint(layout::LayoutPoint viewPoint) const
    {
        return {viewPoint.x - _clipRect.x, viewPoint.y - _clipRect.y + _scrollPx};
    }

private:
    layout::LayoutFrame _frame{};
    float _clipH = 0.0f;
    float _rowH  = 0.0f;
    std::vector<float> _rowHeights;
    float _topInset        = 0.0f;
    float _contentH        = 0.0f;
    float _maxScroll       = 0.0f;
    float _scrollPx        = 0.0f;
    float _barH            = 0.0f;
    float _barW            = 0.0f;
    float _dragStartY      = 0.0f;
    float _dragStartScroll = 0.0f;
    float _dragDist        = 0.0f;
    float _velocity        = 0.0f;  // px per client frame (1/60 s)
    layout::LayoutPoint _point{};
    layout::LayoutPoint _ring[5]{};
    int _ringFill     = 0;
    bool _dragging    = false;
    bool _barDragging = false;
    float _barGrab    = 0.0f;
    layout::LayoutRect _clipRect{};
    layout::LayoutRect _barRect{};
    ax::Node* _clip     = nullptr;
    ax::Node* _content  = nullptr;
    ax::Node* _barLayer = nullptr;
    ax::Node* _thumb    = nullptr;
    ax::Node* _handle   = nullptr;

    float thumbH() const;
    float thumbBottom() const;
    void apply();
};
