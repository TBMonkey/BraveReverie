// BmbEffect.cpp -- the Axmol adapter for the extracted Bishamon runtime.
// See BmbEffect.h for the contract. The design and the engine facts it rests on are documented
// separately, and the adapter deliberately carries no copy of them.

#include "BmbEffect.h"

#include "AppPaths.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "axmol/platform/GL.h"
#include "axmol/rhi/opengl/OpenGLState.h"  // ax::rhi::gl::OpenGLState::reset()

#include "bmb_runtime.h"  // tools/bmbhost's C ABI (same source the CLI oracle builds)

namespace
{

// `std::string` fallback, not `const char*`: a default may now be BUILT (apppaths::dataPath), and a
// `.c_str()` at each call site would be a temporary whose lifetime the reader has to check.
std::string envOr(const char* key, std::string fallback)
{
    const char* v = std::getenv(key);
    return (v && *v) ? std::string(v) : std::move(fallback);
}

bool fileReadable(const std::string& path)
{
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f)
        return false;
    std::fclose(f);
    return true;
}

/**
 * The 777 KB shader pack has no tracked home yet -- its tracked-vs-extracted packaging is an open user
 * decision -- so the lookup is explicit first and then the known locations, each checked.
 */
std::string findShaderPack()
{
    const std::string fromEnv = envOr("BMB_SHADER_PACK", "");
    if (!fromEnv.empty() && fileReadable(fromEnv))
        return fromEnv;
    // No machine-specific candidate: the pack's tracked-vs-extracted home is still an open decision, so a
    // run that needs it says so and points at BMB_SHADER_PACK. Nothing here may name somebody's checkout.
    const char* candidates[] = {
        "assets/bmshaderpack.bin",
        nullptr,
    };
    for (int i = 0; candidates[i]; ++i)
        if (fileReadable(candidates[i]))
            return candidates[i];
    return {};
}

}  // namespace

// The middleware CACHES GL state across frames; the app's engine drawing between passes invalidates that, so each pass
// swaps both ways (middleware in, run, re-capture, ours back) and the VAO with it, via the cache reset.
namespace
{
struct GlSnapshot
{
    GLint program = 0, vao = 0, abuf = 0, ebuf = 0, active = 0;
    GLint tex[4] = {0, 0, 0, 0};
    GLint blend = 0, blendSrc = 0, blendDst = 0, blendEq = 0;
    GLint depthTest = 0, depthFunc = 0, depthMask = 0;
    GLint cull = 0, cullMode = 0, frontFace = 0;
    GLint scissor      = 0;
    GLint colorMask[4] = {0, 0, 0, 0};
    GLint unpackAlign  = 4;

    void capture()
    {
        glGetIntegerv(GL_CURRENT_PROGRAM, &program);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &abuf);
        glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &ebuf);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
        for (int i = 0; i < 4; ++i)
        {
            glActiveTexture(GL_TEXTURE0 + i);
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex[i]);
        }
        glActiveTexture(static_cast<GLenum>(active));
        blend = glIsEnabled(GL_BLEND);
        glGetIntegerv(GL_BLEND_SRC, &blendSrc);
        glGetIntegerv(GL_BLEND_DST, &blendDst);
        glGetIntegerv(GL_BLEND_EQUATION, &blendEq);
        depthTest = glIsEnabled(GL_DEPTH_TEST);
        glGetIntegerv(GL_DEPTH_FUNC, &depthFunc);
        glGetIntegerv(GL_DEPTH_WRITEMASK, &depthMask);
        cull = glIsEnabled(GL_CULL_FACE);
        glGetIntegerv(GL_CULL_FACE_MODE, &cullMode);
        glGetIntegerv(GL_FRONT_FACE, &frontFace);
        scissor = glIsEnabled(GL_SCISSOR_TEST);
        glGetIntegerv(GL_COLOR_WRITEMASK, colorMask);
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &unpackAlign);
    }

    void restore() const
    {
        glUseProgram(static_cast<GLuint>(program));
        glBindVertexArray(static_cast<GLuint>(vao));
        glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(abuf));
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLuint>(ebuf));
        for (int i = 0; i < 4; ++i)
        {
            glActiveTexture(GL_TEXTURE0 + i);
            glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(tex[i]));
        }
        glActiveTexture(static_cast<GLenum>(active));
        if (blend)
            glEnable(GL_BLEND);
        else
            glDisable(GL_BLEND);
        glBlendFunc(static_cast<GLenum>(blendSrc), static_cast<GLenum>(blendDst));
        glBlendEquation(static_cast<GLenum>(blendEq));
        if (depthTest)
            glEnable(GL_DEPTH_TEST);
        else
            glDisable(GL_DEPTH_TEST);
        glDepthFunc(static_cast<GLenum>(depthFunc));
        glDepthMask(static_cast<GLboolean>(depthMask));
        if (cull)
            glEnable(GL_CULL_FACE);
        else
            glDisable(GL_CULL_FACE);
        glCullFace(static_cast<GLenum>(cullMode));
        glFrontFace(static_cast<GLenum>(frontFace));
        if (scissor)
            glEnable(GL_SCISSOR_TEST);
        else
            glDisable(GL_SCISSOR_TEST);
        glColorMask(static_cast<GLboolean>(colorMask[0]), static_cast<GLboolean>(colorMask[1]),
                    static_cast<GLboolean>(colorMask[2]), static_cast<GLboolean>(colorMask[3]));
        glPixelStorei(GL_UNPACK_ALIGNMENT, unpackAlign);
    }
};

GlSnapshot g_guestState;  // what the middleware last saw (one runtime at a time)
bool g_haveGuestState = false;

struct GuestPassGuard
{
    GlSnapshot engine;
    GuestPassGuard()
    {
        engine.capture();
        if (g_haveGuestState)
            g_guestState.restore();
    }
    ~GuestPassGuard()
    {
        g_guestState.capture();
        g_haveGuestState = true;
        engine.restore();
        ax::rhi::gl::OpenGLState::reset();  // the engine re-issues whatever it needs next
    }
};
}  // namespace

BmbEffectEmitter::BmbEffectEmitter() = default;

BmbEffectEmitter::~BmbEffectEmitter()
{
    if (_rt)
        bmbDestroy(_rt);
}

BmbEffectEmitter* BmbEffectEmitter::create(const std::string& bmbPath, int designW, int designH)
{
    BmbEffectEmitter* node = createEmpty(designW, designH);
    if (node == nullptr)
        return nullptr;
    // `bmbCreate`'s own default: the scene centre, the client's field scale (BT-028). Slot 0.
    if (node->addAnimation(bmbPath, (float)designW * 0.5f, (float)designH * 0.5f) != 0)
    {
        node->release();
        return nullptr;
    }
    return node;
}

BmbEffectEmitter* BmbEffectEmitter::createEmpty(int designW, int designH)
{
    auto* node = new BmbEffectEmitter();
    if (!node->init() || !node->initRuntime(designW, designH))
    {
        node->release();
        return nullptr;
    }
    return node;
}

int BmbEffectEmitter::addAnimation(const std::string& bmbPath, float x, float y)
{
    if (!_ok || _rt == nullptr)
        return -1;
    // `CreateAnimation` does GL work (it uploads the effect's textures), so it takes the same host-state contract as
    // every guest call: engine aside, middleware's last-seen state in, both restored -- else a dead vertex pointer.
    GuestPassGuard guard;
    const int slot = bmbAddAnimation(_rt, bmbPath.c_str(), x, y, _fieldScale, 1.0f);
    if (slot < 0)
        return -1;
    if (slot + 1 > _slots)
        _slots = slot + 1;
    std::printf("BMB: +animation slot %d '%s' at (%.1f,%.1f) scale %.4f\n", slot, bmbPath.c_str(), x, y, _fieldScale);
    std::fflush(stdout);
    return slot;
}

bool BmbEffectEmitter::animationAlive(int slot) const
{
    return _ok && slot >= 0 && slot < _slots && !bmbAnimExpired(_rt, slot);
}

bool BmbEffectEmitter::initRuntime(int w, int h)
{
    const std::string libgame = envOr("BMB_LIBGAME", apppaths::dataPath("ffbe/libgame.so"));
    const std::string corpus  = envOr("BMB_CORPUS", apppaths::dataPath("FFBE_Corpus/pre_convert"));
    const std::string pack    = findShaderPack();
    if (pack.empty())
    {
        std::fprintf(stderr, "BMB: no shaderpack found; set BMB_SHADER_PACK\n");
        return false;
    }
    // Printed before the load so a failed load still says what it was reading.
    std::printf("BMB: libgame=%s\nBMB: corpus=%s\nBMB: shaderpack=%s\nBMB: scene %dx%d\n", libgame.c_str(),
                corpus.c_str(), pack.c_str(), w, h);
    std::fflush(stdout);

    GuestPassGuard guard;  // the guest's texture loading and shader work must not leak engine state
    _rt = bmbLoad(libgame.c_str(), corpus.c_str(), pack.c_str());
    if (!_rt)
    {
        std::fprintf(stderr, "BMB: bmbLoad failed\n");
        return false;
    }
    bmbSetGlProfile(1);  // desktop core profile: allow the ES1.00 shader-form fallback chain
    // The LOGICAL scene is the client's own (640x1136 at the battle anchor); field scale (1136/min(w,h), BT-028) and
    // placement derive from it, so `PROBE_RES`/`PROBE_CSF` must not move it; `BMB_LOGICAL=WxH` overrides.
    int lw = w, lh = h;
    const bool clientFamily = (w == 640 && (h == 960 || h == 1024 || h == 1136));
    if (!clientFamily)
    {
        lw = 640;
        lh = 1136;
    }
    if (const char* v = std::getenv("BMB_LOGICAL"))
    {
        int a = 0, b = 0;
        if (std::sscanf(v, "%dx%d", &a, &b) == 2 && a > 0 && b > 0)
        {
            lw = a;
            lh = b;
        }
    }
    if (lw != w || lh != h)
        std::printf("BMB: logical scene %dx%d (app design %dx%d)\n", lw, lh, w, h);
    if (std::getenv("BMB_TRACE"))
        bmbSetTrace(1);  // the CLI's --trace, for a like-for-like draw log against the oracle
    if (!bmbInit(_rt))
    {
        std::fprintf(stderr, "BMB: bmbInit failed\n");
        return false;
    }
    if (!bmbCreateScene(_rt, lw, lh))
    {
        std::fprintf(stderr, "BMB: bmbCreateScene failed\n");
        return false;
    }
    // PROBE_FX_LOOP matches the Effekseer path's semantics (unset/0 = one-shot, as the client plays it).
    if (const char* v = std::getenv("PROBE_FX_LOOP"); v && *v && std::string(v) != "0")
    {
        bmbSetLoop(_rt, 1);
        _looping = true;
    }
    _fieldScale = 1136.0f / static_cast<float>(std::min(lw, lh));  // the client's own field scale (BT-028)
    glGenVertexArrays(1, &_vao);  // a core profile cannot draw with raw attribs and no VAO
    _ok = true;
    return true;
}

void BmbEffectEmitter::step(float dtSeconds)
{
    if (!_ok)
        return;
    GuestPassGuard guard;  // bmbUpdate is simulation, but the guard costs nothing and keeps the rule total
    bmbSetDeltaFrames(_rt, dtSeconds * 60.0f);  // the client's delta is in frames (dt * 60)
    if (_havePosition)
        for (int i = 0; i < _slots; ++i)
            bmbSetAnimTransform(_rt, i, _x, _y, _fieldScale, 1.0f);
    // Every LIVE slot advances; a one-shot that has ended is left alone (the client's own end test). Except
    // when looping: `bmbUpdateAnim` restarts an expired slot itself, so skipping it made a loop play once.
    for (int i = 0; i < _slots; ++i)
        if (!bmbAnimExpired(_rt, i) || _looping)
            bmbUpdateAnim(_rt, i);
}

void BmbEffectEmitter::resetAnimations()
{
    if (!_ok || _rt == nullptr)
        return;
    // `Animation::Reset` on every slot: the middleware's own rewind, the only thing that replays a finished
    // one-shot. A no-op on a removed slot, so it is safe to call unconditionally.
    for (int i = 0; i < _slots; ++i)
    {
        const int wasExpired = bmbAnimExpired(_rt, i);  // what the trace reports as rewound
        bmbAnimReset(_rt, i);
        if (std::getenv("BMB_TRACE"))
            std::printf("BMB: reset slot %d (expired before=%d)\n", i, wasExpired);
    }
    std::fflush(stdout);
}

void BmbEffectEmitter::clearAnimations()
{
    if (!_ok || _rt == nullptr)
        return;
    // Remove the HIGHEST slot first: the ABI tombstones a slot and `bmbAddAnimation` reuses the lowest free
    // index, so removing from the top keeps the lower indices valid while the loop runs.
    for (int i = _slots - 1; i >= 0; --i)
        bmbRemoveAnimation(_rt, i);
    _slots = 0;
    if (std::getenv("BMB_TRACE"))
        std::printf("BMB: cleared all animation slots\n");
}

void BmbEffectEmitter::setEffectPosition(float x, float y)
{
    _x            = x;
    _y            = y;
    _havePosition = true;
}

void BmbEffectEmitter::draw(const ax::SceneRenderState& state,
                            const ax::Mat4& /*parentTransform*/,
                            uint32_t /*parentFlags*/)
{
    if (!_ok)
        return;
    // Raw GL must run in COMMAND ORDER, not during the visit pass: a CallbackCommand flushes what came
    // before it and executes during Renderer::render (the same hook Grid.cpp uses for its blit).
    state.getRenderer()->addCallbackCommand([this]() { guestPass(); }, getGlobalZOrder());
}

void BmbEffectEmitter::guestPass()
{
    if (std::getenv("BMB_TRACE"))
    {
        static int s_draw = 0;
        std::fprintf(stderr, "  [app draw f%d]\n", ++s_draw);
    }
    GuestPassGuard guard;  // swaps the engine's state out and the middleware's last-seen state in
    glBindVertexArray(_vao);
    for (int i = 0; i < _slots; ++i)
        if (!bmbAnimExpired(_rt, i))
            bmbDrawAnim(_rt, i);
}
