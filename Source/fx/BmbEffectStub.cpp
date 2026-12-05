// BmbEffectStub.cpp -- the `.bmb` adapter when the oracle is NOT built (AX_ENABLE_BMB off, the default).
// Effekseer is the production path; the Bishamon runtime is a dev-only oracle
// needing bmbhost + libgame.so + unicorn. CMake compiles THIS instead of `BmbEffect.cpp`, so the A/B call
// sites are untouched. Every factory returns nullptr -- the same answer a failed `bmbLoad` gives -- so
// `PROBE_FX_IMPL=bishamon` reports the oracle as absent. Rebuild with -DAX_ENABLE_BMB=ON for the real thing.

#include "BmbEffect.h"

#include <cstdio>

namespace
{
void reportMissing(const char* what)
{
    std::fprintf(stderr,
                 "BMB: %s unavailable -- this build has no Bishamon oracle (AX_ENABLE_BMB=OFF).\n"
                 "BMB: rebuild with -DAX_ENABLE_BMB=ON to A/B against the client's own runtime.\n",
                 what);
}
}  // namespace

BmbEffectEmitter* BmbEffectEmitter::create(const std::string& bmbPath, int designW, int designH)
{
    (void)bmbPath;
    (void)designW;
    (void)designH;
    reportMissing("create");
    return nullptr;
}

BmbEffectEmitter* BmbEffectEmitter::createEmpty(int designW, int designH)
{
    (void)designW;
    (void)designH;
    reportMissing("createEmpty");
    return nullptr;
}

// Non-static members. No emitter can exist without a runtime, so these are unreachable in practice; they
// are defined (rather than inline) so the class's vtable and the call sites link.
int BmbEffectEmitter::addAnimation(const std::string& bmbPath, float x, float y)
{
    (void)bmbPath;
    (void)x;
    (void)y;
    return -1;
}

bool BmbEffectEmitter::animationAlive(int slot) const
{
    (void)slot;
    return false;
}

void BmbEffectEmitter::resetAnimations() {}

void BmbEffectEmitter::clearAnimations() {}

void BmbEffectEmitter::step(float dtSeconds)
{
    (void)dtSeconds;
}

void BmbEffectEmitter::setEffectPosition(float x, float y)
{
    (void)x;
    (void)y;
}

void BmbEffectEmitter::draw(const ax::SceneRenderState& state, const ax::Mat4& parentTransform, uint32_t parentFlags)
{
    (void)state;
    (void)parentTransform;
    (void)parentFlags;
}

BmbEffectEmitter::BmbEffectEmitter() = default;

BmbEffectEmitter::~BmbEffectEmitter() = default;