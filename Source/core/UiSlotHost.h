// UiSlotHost -- the client's layer rack as ONE owned container.
// The client paints into a global 186-slot singleton and re-parents the whole rack into each screen
// (GameLayer::addScene 0x1f13a38); that re-parent exists only because a screen IS the client's own Scene type.
// This host keeps one scene, so a screen fills slots instead of adopting them. Slot numbers, z == slot and the
// client's clear/action-stop bands are the client's (departure D-8); the carrier is ours.

#pragma once

#include "MainScene.h"

#include <array>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>

class UiSlotHost;
class UiInputSurface;
class UiChrome;

// A slot node knows its owning rack, so a screen added to it can attach to the rack's input surface.
class UiSlotNode : public ax::Node
{
public:
    static UiSlotNode* create(UiSlotHost* host);
    UiSlotHost* host = nullptr;
};

class UiSlotHost
{
public:
    // The client's `0..0xba` bound, so a slot id read from the binary ports unchanged.
    static constexpr int kSlotCount = 186;
    // Client default `subHeaderLayerID` (`GameScene::setSubHeader` 0x1e7e418 4th arg; 233/237 sites pass 101,
    // not slot 100). `slideOutSubHeader` 0x1e7959c moves this layer and `+1` by -424; setSubHeaderSlot() sets it.
    static constexpr int kSubHeaderSlot = 101;

    explicit UiSlotHost(ax::Node* owner);
    /** Leaving a scene DISPOSES of its slots: the nodes are children of the owner, so a host that only drops its
     *  pointers leaves the previous screen's chrome (its top bar, its sub-header) on screen behind the next one. */
    ~UiSlotHost();

    // Lazily created (z = id, cascade opacity/colour on). Null only for an out-of-range id or no owner.
    ax::Node* slot(int id);
    ax::Node* peek(int id) const;

    void setVisible(int id, bool on);
    // ScrlLayer active flag 0x1f18dd8/0x1f19828: an inactive layer is skipped by the touch walk (0x1e3aeb4).
    void setActive(int id, bool on);
    bool isActive(int id) const;
    void setOpacity(int id, unsigned char alpha);
    void setPosition(int id, const ax::Vec2& p);
    ax::Vec2 slotHome(int id) const;
    // ScrlLayer::setClip(float,float,float,float) 0x1f195b0 / getClipRect 0x1f19a2c: per-layer design-space clip.
    void setClipRect(int id, const ax::Rect& rect);
    ax::Rect clipRect(int id) const;
    bool clipContains(int id, float designX, float designY) const;
    // ScrlLayer scroll state (`setScrollPosition` 0x1f181e0); `clear(id,true)` resets it to zero.
    void setScrollPosition(int id, const ax::Vec2& p);
    ax::Vec2 scrollPosition(int id) const;
    // `ScrlLayer::getSlideEnable()`: a disabled work-band layer is skipped by the client's slideOut loop.
    void setSlideEnable(int id, bool on);
    bool slideEnabled(int id) const;
    // Dynamic `subHeaderLayerID`: the sub-header pair is {id, id+1}; work-band slides skip the id itself.
    void setSubHeaderSlot(int id);
    int subHeaderSlot() const { return _subHeaderSlot; }
    // The one input surface for this rack (set by UiInputSurface::attach); screens in a slot find it on enter.
    void setInputSurface(UiInputSurface* surface) { _inputSurface = surface; }
    UiInputSurface* inputSurface() const { return _inputSurface; }
    // The header/footer/ticker singleton state on slots 104/106/185 (persists across screen changes).
    UiChrome& chrome();
    const UiChrome& chrome() const;
    void update(float dt);

    // The transition runner moves CONTENT slots from their own home positions. Client slide bands: work
    // 2..98 travels by the screen width; the sub-header pair 101/102 travels -424; slot 0/1/100/104/106 and
    // 99/103/105.. stay put. Home is stored, never inferred. Slides never touch opacity.
    void offsetAll(const ax::Vec2& delta, const ax::Vec2& subHeaderDelta);
    void resetOffsets();
    // Per-slot transition state (the router drives slides; fades step each child's opacity directly).
    void setSlotOffset(int id, const ax::Vec2& delta);

    // Per-child additive fade -- GameLayer::fadeOut 0x1f147a8 / fadeIn 0x1f14910 step EACH CHILD's own
    // opacity; gates: slot != 185, visible, non-empty (done+no-op otherwise); type-dispatched via getNodeOpacity.
    bool fadeOutStep(int id, int step);
    bool fadeInStep(int id, int step);
    // GameLayer::fadeInStart 0x1f14888 (onSceneEnter 0x1e39f20): every direct child to 0, AFTER the incoming
    // screen is built; fade-in then climbs to 255 or its snapshot NodeStatus target.
    void startFadeIn(int id);
    // GameLayer::fadeOutStart 0x1f146ec: hides direct ParticleSystem children and sets the fade flag.
    void startFadeOut(int id);
    bool fadeActive() const { return _fadeActive; }

    // GameLayer::getNodeOpacity 0x1f1443c / setNodeOpacity 0x1f13d64: recognized visual types only;
    // -1 for unknown nodes (set is a no-op). Host mapping: Sprite/Label/SpriteBatchNode/LayerColor/UiScene.
    int getNodeOpacity(const ax::Node* node) const;
    void setNodeOpacity(ax::Node* node, int opacity);
    // GameSprite::setDefaultOpacity 0x1f210dc / getDefaultOpacity 0x1f210e4: a Sprite with a default < 255
    // completes a fade-in once its opacity reaches that default.
    void setDefaultOpacity(ax::Node* node, int opacity);
    int defaultOpacity(const ax::Node* node) const;
    // GameLayer::setTransParentNodeList 0x1f14bcc / clearTrnsList 0x1f14e48: snapshot direct children with
    // 0 <= opacity < 255 as fade-in targets; addOnly keeps an existing node's target; includeOpaque also
    // seeds 255 (host Push keeps surviving parent targets across its out phase); clearWork clears the list.
    void snapshotTransparent(bool addOnly = false, bool includeOpaque = false);
    void clearTransparentList();
    int transparentCount() const { return static_cast<int>(_transparent.size()); }

    // GameLayer::setMask 0x1f15f64 / removeMask (id 0x1f131b0, all 0x1f16070, name 0x1f160bc), getMask
    // 0x1f16148, getNextMaskTag 0x1f16150. The layer masked flag models ScrlLayer::setMasked 0x1f199c0.
    ax::Node* setMask(const std::string& key,
                      int layerId,
                      const ax::Rect& rect,
                      const ax::Color32& color,
                      int localZ  = 0xffff,
                      int opacity = 180);
    ax::Node* findMask(const std::string& key) const;
    void removeMask(int layerId);
    void removeMask();
    void removeMask(const std::string& key);
    bool isMasked(int layerId) const;
    int nextMaskTag() const;

    // The client's layer offset lives here, not in a screen: `GameLayer::setDefaultLayerOffset` moves every
    // ordinary layer once, and a screen that re-derived it would drift.
    void setOrigin(const ax::Vec2& origin);
    const ax::Vec2& origin() const { return _origin; }

    // `GameLayer::clearWork` 0x1f14e50: clear the NodeStatus transparent list then clear(id,true) for
    // 0..103 except 1/100 (mask, children, offsets, visibility, active/clip/scroll/position reset; see
    // `GameLayer::clear(int,bool)` 0x1f14eb8).
    void clearWork();
    // `BaseScene::changeScene` 0x1e3b460: for each non-empty slot 2..99, stop actions on its children,
    // grandchildren and the layer node itself, skipping a node in `UserState::getNonstopAnimeList()` (and
    // that child's grandchildren). The guard reproduces the nonstop-list membership test.
    void stopWorkActions();
    void setNonstopActionGuard(std::function<bool(ax::Node*)> guard) { _nonstopAction = std::move(guard); }
    void clearSlot(int id);
    void clearRange(int first, int last);
    // `setSubHeader` clears the pair before it re-labels it, so the box survives a screen change but its contents
    // do not. No router caller today: Change's `clearWork()` clears 101/102, while Push clears only slot 102
    // (`GameScene::pushScene`'s `GameLayer::clear(102, true)`). Kept for the screens that re-label the pair.
    void clearSubHeader();
    void clearAll();

    int liveSlots() const;
    void dump(const char* why) const;

private:
    struct NodeMeta
    {
        ax::RefPtr<ax::Node> ref;
        int value = 0;
    };
    struct MaskEntry
    {
        ax::RefPtr<ax::Node> node;
        int layer = -1;
    };
    void applySlot(int id);
    void forgetDirectChildren(ax::Node* layer);

    ax::Node* _owner = nullptr;
    std::array<ax::Node*, kSlotCount> _slots{};
    std::array<ax::Vec2, kSlotCount> _home{};
    std::array<ax::Vec2, kSlotCount> _offset{};
    std::array<unsigned char, kSlotCount> _alpha{};
    std::array<bool, kSlotCount> _slideEnable{};
    std::array<bool, kSlotCount> _masked{};
    std::array<bool, kSlotCount> _active{};
    std::array<ax::Rect, kSlotCount> _clip{};
    std::array<ax::Vec2, kSlotCount> _scroll{};
    std::function<bool(ax::Node*)> _nonstopAction;
    std::unordered_map<const ax::Node*, NodeMeta> _defaultOpacity;
    std::unordered_map<ax::Node*, NodeMeta> _transparent;
    std::unordered_map<std::string, MaskEntry> _masks;
    int _subHeaderSlot = kSubHeaderSlot;
    ax::Vec2 _origin{};
    UiInputSurface* _inputSurface = nullptr;
    std::unique_ptr<UiChrome> _chrome;
    bool _fadeActive = false;
};
