// LayoutTypes -- the layout-coordinate value types: plain, non-implicitly-convertible structs in the
// project's DESIGN space (top-left origin, y-down, design px). No Axmol, no engine headers: include-free
// and unit-testable. The ONE conversion to engine space lives in `UiPlacement.cpp`; nothing here flips y.
#pragma once

namespace layout
{
struct LayoutPoint
{
    float x{};
    float y{};
};

// w/h are NON-NEGATIVE by convention (a negative box is a bug, not a shape); `valid()` makes that
// checkable without throwing.
struct LayoutSize
{
    float w{};
    float h{};

    constexpr bool valid() const { return w >= 0.0f && h >= 0.0f; }
};

struct LayoutDelta
{
    float dx{};
    float dy{};
};

// Top-left origin, y-down: `y` is the TOP edge and grows downward.
struct LayoutRect
{
    float x{};
    float y{};
    float w{};
    float h{};

    constexpr LayoutPoint topLeft() const { return {x, y}; }
    constexpr LayoutPoint center() const { return {x + w * 0.5f, y + h * 0.5f}; }
    constexpr LayoutPoint bottomLeft() const { return {x, y + h}; }
    constexpr LayoutPoint bottomRight() const { return {x + w, y + h}; }
    constexpr LayoutRect offset(LayoutDelta d) const { return {x + d.dx, y + d.dy, w, h}; }
    // Inclusive on every edge: a point ON the boundary is inside.
    constexpr bool contains(LayoutPoint p) const { return p.x >= x && p.x <= x + w && p.y >= y && p.y <= y + h; }
};
}  // namespace layout
