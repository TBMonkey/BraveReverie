#pragma once

#include <string>

#include "axmol/axmol.h"

struct BmbRuntime;  // the C ABI of tools/bmbhost (bmb_runtime.h)

/** The `.bmb` adapter: plays a `.bmb` with the CLIENT'S OWN Bishamon runtime (`ml::bm`/`ml::bmfw`
 *  from `libgame.so` under Unicorn) in this app's GL context -- the A/B counterpart of
 *  `efk::EffectEmitter`. The guest pass queues as a CallbackCommand; the scene owns the clock. */
class BmbEffectEmitter : public ax::Node
{
public:
    static BmbEffectEmitter* create(const std::string& bmbPath, int designW, int designH);

    /** A runtime with NO animation yet -- the layer adds one per effect. The client holds a LIST of
     *  `BishamonData` (`BishamonDataList::addAnime`); ONE emitter = ONE guest runtime, and a second
     *  `BmbEffectEmitter` in the same process is NOT supported (its `bmbLoad` re-maps libgame). */
    static BmbEffectEmitter* createEmpty(int designW, int designH);

    /**
     * Add one `.bmb` to this runtime's scene at DESIGN-space (x, y); the client's field scale (BT-028) is
     * applied here -- the record's `EFFECT_MST.scale` is not (the adapter does not carry it yet). Returns
     * the slot index for `animationAlive`, or -1 when the animation could not be created.
     */
    int addAnimation(const std::string& bmbPath, float x, float y);
    /** False once this slot's one-shot life has ended (or the slot never existed). */
    bool animationAlive(int slot) const;

    bool ok() const { return _ok; }

    /** Restart every live animation slot (`Animation::Reset`): rewind a one-shot to its first frame. */
    void resetAnimations();

    /**
     * Drop every live slot (`Animation::Remove` via the ABI), so the next `addAnimation` starts from an empty
     * scene: the A/B viewer fires one effect per press, and without this each press ADDS a copy -- N presses are
     * N stacked copies, which read as seams. `BishamonDataList::removeAll` is the client's own equivalent.
     */
    void clearAnimations();

    /** One effect frame; `dtSeconds` is converted to the client's frame units (dt * 60). */
    void step(float dtSeconds);

    /** Move the effect in design space, keeping the client's own field scale (PROBE_FX_POS parity). */
    void setEffectPosition(float x, float y);

    void draw(const ax::SceneRenderState& state, const ax::Mat4& parentTransform, uint32_t parentFlags) override;

    BmbEffectEmitter();
    ~BmbEffectEmitter() override;

private:
    bool initRuntime(int designW, int designH);
    void guestPass();

    BmbRuntime* _rt    = nullptr;
    bool _ok           = false;
    bool _havePosition = false;
    int _slots         = 0;  // animations added to this runtime's scene (slot indices 0.._slots-1)
    float _x           = 0.0f;
    float _y           = 0.0f;
    float _fieldScale  = 1.0f;
    unsigned int _vao  = 0;
    bool _looping      = false;  // PROBE_FX_LOOP: restart expired slots instead of skipping them
};
