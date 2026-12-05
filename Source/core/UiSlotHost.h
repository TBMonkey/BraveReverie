// UiSlotHost -- the client's layer rack as ONE owned container.
// The client paints into a global 186-slot singleton and re-parents the whole rack into each screen
// (GameLayer::addScene 0x1f13a38); that re-parent exists only because a screen IS the client's own Scene type.
// This host keeps one scene, so a screen fills slots instead of adopting them. Slot numbers, z == slot and the
// teardown band are the client's (departure D-8); the carrier is ours.
// Mechanism, census: docs/design/runtime/README.md. Contract and rulings: docs/design/runtime/ruling.md.

#pragma once

#include "MainScene.h"

#include <array>

class UiSlotHost
{
public:
    // The client's `0..0xba` bound, so a slot id read from the binary ports unchanged.
    static constexpr int kSlotCount = 186;
    // The generic teardown band. 0-1 and 100-185 survive a change in the client, so they survive here.
    static constexpr int kTeardownFirst = 2;
    static constexpr int kTeardownCount = 98;
    // The client's `subHeaderLayerID`, written by `GameScene::setSubHeader` 0x1e7e418 from its 4th int argument
    // (GOT 0x3976668 -> .data 0x3a4afc4; 233 of 237 call sites pass 101) -- NOT slot 100, which no writer names.
    // `slideOutSubHeader` 0x1e7959c moves this layer AND `+1` by -424, so the pair travels together.
    static constexpr int kSubHeaderSlot = 101;

    explicit UiSlotHost(ax::Node* owner);
    /** Leaving a scene DISPOSES of its slots: the nodes are children of the owner, so a host that only drops its
     *  pointers leaves the previous screen's chrome (its top bar, its sub-header) on screen behind the next one. */
    ~UiSlotHost();

    // Lazily created (z = id, cascade opacity/colour on). Null only for an out-of-range id or no owner.
    ax::Node* slot(int id);
    ax::Node* peek(int id) const;

    void setVisible(int id, bool on);
    void setOpacity(int id, unsigned char alpha);
    void setPosition(int id, const ax::Vec2& p);

    // The transition runner moves CONTENT slots from their own home positions. Slot 0 (ground), 104 (the
    // shared header) and 106 (footer) are fixed; slot 100 (sub-header/title) travels by its own 424 px,
    // the rest by the screen width. Home is stored, never inferred.
    void offsetAll(const ax::Vec2& delta, const ax::Vec2& subHeaderDelta, float alphaScale);
    void resetOffsets();

    // The client's layer offset lives here, not in a screen: `GameLayer::setDefaultLayerOffset` moves every
    // ordinary layer once, and a screen that re-derived it would drift.
    void setOrigin(const ax::Vec2& origin);
    const ax::Vec2& origin() const { return _origin; }

    void clearTeardownBand();
    // `setSubHeader` clears the pair before it re-labels it, so the box survives a screen change but its contents
    // do not. Callers: the router, before it builds the incoming screen.
    void clearSubHeader();
    void clearAll();

    int liveSlots() const;
    void dump(const char* why) const;

private:
    ax::Node* _owner = nullptr;
    std::array<ax::Node*, kSlotCount> _slots{};
    std::array<ax::Vec2, kSlotCount> _home{};
    std::array<unsigned char, kSlotCount> _alpha{};
    ax::Vec2 _origin{};
};
