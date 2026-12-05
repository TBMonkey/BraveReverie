#include "UiScrollList.h"
#include "core/Log.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
// The client's constants, read from the binary (see the header).
constexpr float kBrake      = 0.92f;  // `setBrake`'s default, +0x54 of `ScrlObjectList`
constexpr float kStop       = 0.05f;  // the `update` threshold (`_UNK_0303f620` = 0.05)
constexpr float kFlickMin   = 8.0f;   // `touchEndedForScrlLayer` 0x1f191bc
constexpr float kFlickHalf  = 0.5f;   // `delta * 0.5`
constexpr float kAccelLimit = 17.0f;  // `getAccelLimit`, +0xbc
constexpr float kAccelCoeff = 4.0f;   // `getAccelCoefficient`, +0xb0
constexpr float kTapSlop    = 10.0f;  // host value: the button-vs-scroll deadzone
constexpr float kBarCap     = 8.0f;   // the `scroll_*` art's 8 px caps
constexpr float kHandleHalf = 15.0f;  // `scroll_handle.png` is 30 px tall
constexpr float kThumbMin   = 28.0f;  // the host's floor, kept from the banner list
constexpr int kFrameRing    = 5;      // `ScrlLayer`'s 5-point touch ring (+0x370..+0x3b8)
}  // namespace

bool UiScrollList::init(ax::Node* parent, const Spec& spec)
{
    if (parent == nullptr)
        return false;
    _clipRect   = spec.clip;
    _barRect    = spec.bar;
    _rowH       = spec.rowHeight;
    _topInset   = std::max(0.0f, spec.topInset);
    _clipH      = spec.clip.size.height;
    _barH       = spec.bar.size.height;
    _barW       = spec.bar.size.width;
    _barOriginY = spec.bar.origin.y;

    auto* clip = ax::ClippingNode::create();
    auto* stencil =
        ax::LayerColor::create(ax::Color32(255, 255, 255, 255), spec.clip.size.width, spec.clip.size.height);
    stencil->setAnchorPoint({0.0f, 0.0f});
    clip->setStencil(stencil);
    clip->setAlphaThreshold(0.05f);
    clip->setPosition({spec.clip.origin.x, spec.clip.origin.y});
    parent->addChild(clip);
    _clip = clip;

    _content = ax::Node::create();
    _clip->addChild(_content);
    if (spec.shadows)
    {
        const auto shadow = [&spec, this, parent](const char* file, bool top) {
            auto* s = ax::Sprite::create(spec.barArtDir + file);
            if (s == nullptr)
                return;
            s->setAnchorPoint({0.0f, top ? 1.0f : 0.0f});
            s->setScaleX(spec.clip.size.width / std::max(1.0f, s->getContentSize().width));
            s->setPosition({spec.clip.origin.x, spec.clip.origin.y + (top ? spec.clip.size.height : 0.0f)});
            parent->addChild(s, 5);
        };
        shadow("scrollarea_shadow_top.png", true);
        shadow("scrollarea_shadow_bottom.png", false);
    }

    std::vector<const char*> missing;
    const auto barSprite = [&spec, &missing](const char* file) -> ax::Sprite* {
        auto* s = ax::Sprite::create(spec.barArtDir + file);
        // A MISSING PART WAS SILENT: `Sprite::create` returns null and the callers skip the child, so the
        // bar's motion still worked while nothing drew. Name it instead of leaving it to look like a style bug.
        if (s == nullptr)
            missing.push_back(file);
        return s;
    };
    if (_barW <= 0.0f || _barH <= 0.0f)
        return true;
    _barLayer = ax::Node::create();
    _barLayer->setPosition({spec.bar.origin.x, spec.bar.origin.y});
    parent->addChild(_barLayer, 10);
    // The track is a 16 px column at the bar row's right edge; the parts are 16x10 / 16x16 / 16x8.
    const float trackX = _barW - 16.0f;
    if (auto* s = barSprite("scroll_bg_bottom.png"))
    {
        s->setAnchorPoint({0.0f, 0.0f});
        s->setPosition({trackX, 0.0f});
        _barLayer->addChild(s);
    }
    if (auto* s = barSprite("scroll_bg_center.png"))
    {
        s->setAnchorPoint({0.0f, 0.0f});
        s->setName("bgcenter");
        s->setScaleY((_barH - 18.0f) / 16.0f);
        s->setPosition({trackX, 10.0f});
        _barLayer->addChild(s);
    }
    if (auto* s = barSprite("scroll_bg_top.png"))
    {
        s->setAnchorPoint({0.0f, 0.0f});
        s->setPosition({trackX, _barH - 8.0f});
        _barLayer->addChild(s);
    }
    _thumb = ax::Node::create();
    _barLayer->addChild(_thumb);
    if (auto* s = barSprite("scroll_bar_bottom.png"))
    {
        s->setAnchorPoint({0.0f, 0.0f});
        _thumb->addChild(s);
    }
    if (auto* s = barSprite("scroll_bar_center.png"))
    {
        s->setAnchorPoint({0.0f, 0.0f});
        s->setPosition({0.0f, kBarCap});
        s->setName("center");
        _thumb->addChild(s);
    }
    if (auto* s = barSprite("scroll_bar_top.png"))
    {
        s->setAnchorPoint({0.0f, 0.0f});
        s->setName("top");
        _thumb->addChild(s);
    }
    if (auto* s = barSprite("scroll_handle.png"))
    {
        s->setAnchorPoint({0.0f, 0.0f});
        s->setScale(_barW / 32.0f, 0.75f);
        _barLayer->addChild(s);
        _handle = s;
    }
    if (!missing.empty())
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("SCROLL: %zu bar art part(s) UNRESOLVED in '%s':", missing.size(), spec.barArtDir.c_str()),
                   {{"logical", spec.barArtDir}, {"kind", "scroll_bar"}, {"count", std::to_string(missing.size())}});
        for (const char* file : missing)
            printf(" %s", file);
        printf(" - the bar still scrolls but draws nothing\n");
    }
    _barLayer->setVisible(false);
    return true;
}

void UiScrollList::setRows(int count)
{
    _contentH  = _topInset + static_cast<float>(count) * _rowH;
    _maxScroll = std::max(0.0f, _contentH - _clipH);
    _scrollPx  = std::max(0.0f, std::min(_scrollPx, _maxScroll));
    if (_barLayer != nullptr)
        _barLayer->setVisible(_maxScroll > 0.0f);
    apply();
}

float UiScrollList::thumbH() const
{
    if (_contentH <= 0.0f || _clipH <= 0.0f || _barH <= 0.0f)
        return _barH;
    const float th = _barH * _clipH / _contentH;
    return std::max(kThumbMin, std::min(th, _barH));
}

float UiScrollList::thumbBottom() const
{
    const float th     = thumbH();
    const float travel = std::max(0.0f, _barH - th);
    const float p      = _maxScroll > 0.0f ? _scrollPx / _maxScroll : 0.0f;
    return travel * (1.0f - p);
}

void UiScrollList::apply()
{
    if (_content != nullptr)
        _content->setPosition({0.0f, _clipH + _scrollPx});
    if (_barLayer == nullptr || _maxScroll <= 0.0f)
        return;
    const float th = thumbH();
    const float y  = thumbBottom();
    if (_thumb != nullptr)
    {
        _thumb->setPosition({(_barW - 8.0f) * 0.5f, y});
        if (auto* c = _thumb->getChildByName("center"))
            c->setScaleY((th - 16.0f) / 8.0f);
        if (auto* t = _thumb->getChildByName("top"))
            t->setPositionY(th - 8.0f);
    }
    if (_handle != nullptr)
        _handle->setPosition({0.0f, y + th * 0.5f - 15.0f});
}

void UiScrollList::scrollBy(float d)
{
    _velocity = 0.0f;
    _scrollPx = std::max(0.0f, std::min(_scrollPx + d, _maxScroll));
    apply();
}

void UiScrollList::update(float dt)
{
    if (_dragging)
    {
        for (int i = 0; i < kFrameRing; ++i)
            _ring[i] = i + 1 < kFrameRing ? _ring[i + 1] : _point;
        _ringFill = std::min(_ringFill + 1, kFrameRing);
        return;
    }
    if (_barDragging || std::fabs(_velocity) < kStop)
    {
        _velocity = 0.0f;
        return;
    }
    // The client integrates per frame at 60 Hz; `f` rescales for a variable frame time.
    const float f = dt * 60.0f;
    _scrollPx += _velocity * f;
    _velocity *= std::pow(kBrake, f);
    if (_scrollPx <= 0.0f || _scrollPx >= _maxScroll)
    {
        _scrollPx = std::max(0.0f, std::min(_scrollPx, _maxScroll));
        _velocity = 0.0f;
    }
    apply();
}

bool UiScrollList::inClip(const ax::Vec2& p) const
{
    return _clipRect.containsPoint(p);
}

bool UiScrollList::inBar(const ax::Vec2& p) const
{
    return _barLayer != nullptr && _barW > 0.0f && _barRect.containsPoint(p);
}

int UiScrollList::rowAt(const ax::Vec2& p) const
{
    if (!inClip(p) || _rowH <= 0.0f)
        return -1;
    const float local = (_clipRect.origin.y + _clipRect.size.height - p.y) + _scrollPx - _topInset;
    if (local < 0.0f)
        return -1;
    const int index = static_cast<int>(local / _rowH);
    return index >= 0 ? index : -1;
}

bool UiScrollList::startDrag(const ax::Vec2& p)
{
    if (_maxScroll <= 0.0f)
        return false;
    if (inBar(p))
    {
        const float th     = thumbH();
        const float travel = std::max(0.0f, _barH - th);
        const float tb     = _barRect.origin.y + thumbBottom();
        if (p.y >= tb && p.y <= tb + th)
            _barGrab = p.y - tb;
        else
        {
            _barGrab          = th * 0.5f;
            const float local = p.y - _barRect.origin.y - _barGrab;
            const float prog  = travel > 0.0f ? std::max(0.0f, std::min(local / travel, 1.0f)) : 0.0f;
            _scrollPx         = (1.0f - prog) * _maxScroll;
            apply();
        }
        _barDragging = true;
        _velocity    = 0.0f;
        return true;
    }
    if (!inClip(p))
        return false;
    _dragging        = true;
    _velocity        = 0.0f;
    _dragStartY      = p.y;
    _dragStartScroll = _scrollPx;
    _dragDist        = 0.0f;
    _point           = p;
    for (auto& r : _ring)
        r = p;
    _ringFill = 1;
    return true;
}

void UiScrollList::dragTo(const ax::Vec2& p)
{
    if (_barDragging)
    {
        const float th     = thumbH();
        const float travel = std::max(0.0f, _barH - th);
        if (travel <= 0.0f)
            return;
        const float local = p.y - _barRect.origin.y - _barGrab;
        const float prog  = std::max(0.0f, std::min(local / travel, 1.0f));
        _scrollPx         = (1.0f - prog) * _maxScroll;
        apply();
        return;
    }
    if (!_dragging)
        return;
    _dragDist = std::max(_dragDist, std::fabs(p.y - _dragStartY));
    _point    = p;
    _scrollPx = std::max(0.0f, std::min(_dragStartScroll + (p.y - _dragStartY), _maxScroll));
    apply();
}

bool UiScrollList::endDrag(const ax::Vec2& p)
{
    (void)p;
    if (_barDragging)
    {
        _barDragging = false;
        return false;
    }
    if (!_dragging)
        return false;
    _dragging = false;
    // The client: `newest - oldest` of the 5-sample ring, and only a delta over 8 px is a flick.
    const float delta = _ring[kFrameRing - 1].y - _ring[0].y;
    if (std::fabs(delta) > kFlickMin)
    {
        const float clamped = std::max(-kAccelLimit, std::min(delta * kFlickHalf, kAccelLimit));
        _velocity           = clamped * kAccelCoeff;
        if (_scrollPx <= 0.0f || _scrollPx >= _maxScroll)
            _velocity = 0.0f;
    }
    else
        _velocity = 0.0f;
    return _dragDist <= kTapSlop;
}

void UiScrollList::cancelDrag()
{
    _dragging    = false;
    _barDragging = false;
    _velocity    = 0.0f;
}
