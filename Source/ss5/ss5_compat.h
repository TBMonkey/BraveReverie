#pragma once
// ss5_compat.h — the 3.x bridge for the vendored SpriteStudio SS5 sources (AX-85).
//
// The vendored player is written against cocos2d-x 3.x and spells the engine `cocos2d::`
// throughout.  Axmol ships a compatibility header for exactly that (`axmol/cocos2d.h` ends with
// `namespace cocos2d = ax;`), so those spellings resolve unchanged.
//
// The 2.x-era shim also carried a `#if SS5_AX_3X` split, because the two pinned Axmol lines
// differed.  That is gone: 2.x is legacy, this directory is built on 3.x only, and a branch that
// can no longer be compiled is rot rather than portability (the AX-85 audit, `PROVENANCE.md`).

#include "axmol/cocos2d.h"
#include "axmol/base/UTF8.h"  // `ax::StringUtils` (an alias of `text_utils`)
#include "fmt/format.h"       // 3.x removed `StringUtils::format`; the engine uses vendored fmt

namespace ax
{
// 3.x renamed the backend namespace `backend` -> `rhi`.  The vendored blend/usage/format spellings
// are kept as-is (`cocos2d::backend::BlendFactor`, ...) so the decoder's diff against upstream
// stays small; the native per-part emitter in `SS5Player.cpp` names `ax::rhi` directly.
namespace backend = rhi;
}  // namespace ax

namespace ss5
{

/// The builtin POSITION_TEXTURE_COLOR program.  Its vertex layout is the sprite quad layout
/// (`V3F_T2F_C4B`), which is exactly what the SS5 part quad uses, so no vertex layout has to be
/// authored.  Increment 3 swaps this for the SS5 colour-blend program.
inline ax::rhi::Program* getBuiltinProgram()
{
    static ax::rhi::Program* p = nullptr;
    if (p == nullptr)
    {
        p = ax::ProgramManager::getInstance()->getBuiltinProgram(
            static_cast<uint32_t>(ax::rhi::ProgramType::POSITION_TEXTURE_COLOR));
    }
    return p;
}

/// A ProgramState for ONE SS5 part.  It must be per-part, not shared: a CustomCommand carries no
/// model-view of its own (only TrianglesCommand/MeshCommand do) and RenderCommand::init()'s
/// transform argument is used for 3D depth only — so the MVP has to be pushed into the program
/// state, and a shared state would leave every part drawing at the last part's transform.
/// The caller owns the result (released in the emitter's destructor).
inline ax::rhi::ProgramState* makePartProgramState()
{
    return new ax::rhi::ProgramState(getBuiltinProgram());
}

/// Wire a CustomCommand's pipeline: program state plus the SS5 part's blend factors.
/// The blend operation is left at its default (ADD).
inline void setCommandState(ax::CustomCommand& cmd, ax::rhi::ProgramState* ps, const ax::BlendFunc& bf)
{
    cmd.setWeakPSVL(ps, ps->getVertexLayout());
    auto& blend                = cmd.blendDesc();
    blend.blendEnabled         = true;
    blend.sourceRGBBlendFactor = blend.sourceAlphaBlendFactor = bf.src;
    blend.destinationRGBBlendFactor = blend.destinationAlphaBlendFactor = bf.dst;
}

}  // namespace ss5
