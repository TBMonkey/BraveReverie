// UiScrollList -- the client's scrolling list, one component: `ScrlLayer` 0x1f18514 (clip, drag, flick) +
// `ScrlObjectList` 0x1f2bcec (inertia) + `ScrollBar` 0x1f2e260 (the three-part bar). Physics read from the binary:
// a flick is a >8.0 px newest-minus-oldest delta, its velocity is `delta*0.5` clamped to ±17.0 and ×4.0
// (`setAccel` 0x1f2db18), each update multiplies by the 0.92 brake and stops below 0.05 (`update` 0x1f2beb8).
// Not modelled: page snapping, horizontal scroll, auto-scroll, the gold handle's own drag, and the bar's exact
// thumb-length formula (`ScrollBar::update` 0x1f2e90c is a rate table; the host keeps the area/content ratio).

#pragma once

#include "MainScene.h"

#include <string>

class UiScrollList
{
public:
    struct Spec
    {
        ax::Rect clip;           // the client's `*_scroll_clip` row, design space (bottom-left origin)
        ax::Rect bar;            // the client's `*_scroll_bar` row, design space
        float rowHeight = 0.0f;  // the list's pitch (its objects' height)
        // The first row's top offset inside the clip (the client's `*_banner` y inside `clip_area`).
        float topInset = 0.0f;
        std::string barArtDir;  // the directory the plain `scroll_*` PNGs live in
        // The client's per-screen viewport fades (`scrollarea_shadow_top/bottom.png`, 16 px).
        bool shadows = true;
    };

    bool init(ax::Node* parent, const Spec& spec);
    // Content = rows × rowHeight; the bar only shows when the content exceeds the clip.
    void setRows(int count);

    // Rows are added to this node at `y = -designH - index*rowHeight` (a layout-screen row's own origin is its
    // bottom-left, so the caller compensates by the design height it built the row with).
    ax::Node* content() const { return _content; }

    void scrollBy(float d);
    void update(float dt);

    // Gesture, in the PARENT's space. `endDrag` returns true when the gesture was a TAP (never moved past 10 px),
    // which is the client's button-vs-scroll split (`ScrlLayer::isScrl`).
    bool startDrag(const ax::Vec2& p);
    void dragTo(const ax::Vec2& p);
    bool endDrag(const ax::Vec2& p);
    void cancelDrag();

    bool isDragging() const { return _dragging || _barDragging; }
    bool inClip(const ax::Vec2& p) const;
    bool inBar(const ax::Vec2& p) const;
    float scrollPx() const { return _scrollPx; }
    float maxScroll() const { return _maxScroll; }
    // The row index under a point (clip-space), or -1.
    int rowAt(const ax::Vec2& p) const;

private:
    float _clipH           = 0.0f;
    float _rowH            = 0.0f;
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
    ax::Vec2 _point{};
    ax::Vec2 _ring[5]{};
    int _ringFill     = 0;
    bool _dragging    = false;
    bool _barDragging = false;
    float _barGrab    = 0.0f;
    float _barOriginY = 0.0f;
    ax::Rect _clipRect{};
    ax::Rect _barRect{};
    ax::Node* _clip     = nullptr;
    ax::Node* _content  = nullptr;
    ax::Node* _barLayer = nullptr;
    ax::Node* _thumb    = nullptr;
    ax::Node* _handle   = nullptr;

    float thumbH() const;
    float thumbBottom() const;
    void apply();
};
