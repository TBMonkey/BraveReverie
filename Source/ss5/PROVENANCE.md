# Vendored: OPTPiX SpriteStudio SS5 player (`ss5/`)

**Do not edit these files without recording the change below.** They are a vendored third-party copy, and the
whole point of keeping them is that `diff` against upstream stays meaningful.

| | |
|---|---|
| Upstream | <https://github.com/SpriteStudio/SS5PlayerForCocos2d-x> |
| Pin | tag **`1.0.8_SS5.3.5`** @ `94ccefdee3b7318ff80db1447331358ebbcbfb3d` (2015-09-14) |
| Licence | **MIT** (`LICENSE`, copied verbatim) |
| Local path | the upstream checkout we diff against (a read-only input outside the repo, never tracked) |
| Why this tag | the newest of the nine `DATA_VERSION == 1` releases, and **all 1,467 corpus `.ssbp` are format version 1** -- `master` (`1.3.5_SS5.7.0`) is `DATA_VERSION = 4` and cannot load them. Evidence: `../../../../docs/ss5_port.md` §1-§2 |
| Provenance check | `SS5PlayerData.h` is **still byte-identical**; the other files carry the recorded deltas below. Re-check any file you have not touched with `sha256sum` against `git show 1.0.8_SS5.3.5:<path>` |

## Files

| File | Lines | Status |
|---|---|---|
| `SS5Player.h` | 743 | 4 deltas (include; `getMaxFrame` qualification; `getInstancePlayer`; `_parts` -> `Vector<Node*>`) |
| `SS5Player.cpp` | ~2,750 | adapted for 2.x (deltas 1-15), then 3.x + native `Ss5PartNode` (deltas 16-22) -- see below |
| `SS5PlayerData.h` | 117 | **verbatim** |
| `ssShader_frag.h` | 34 | **verbatim, unused until increment 3** (the `u_selector` colour-blend shader) |
| `ss5_compat.h` | -- | **ours** -- the 3.x bridge, not upstream |
| `Ss5Gate.{h,cpp}` | -- | **ours** -- the decoder gate (built on 3.x since AX-85) |
| `LICENSE` | -- | **verbatim** |

## Local changes (2026-09-13, increment 1)

All in `SS5Player.cpp` unless stated. Rationale and the wider plan: `../../../../docs/ss5_port.md` §7, §10.

| # | What | Why |
|---|---|---|
| 1 | `#include "cocos2d.h"` -> `#include "ss5_compat.h"` (`SS5Player.h:42`) | 3.x keeps the compat header under `axmol/`; the shim picks per line |
| 2 | `CustomSprite`'s GL members replaced (`GLProgram* _defaultShaderProgram`, the three `static unsigned int` uniform locations) by a `backend::ProgramState*`, a `CustomCommand` and a `bool _commandReady` | Axmol has no `GLProgram`/`GLProgramState` |
| 3 | `getCustomShaderProgram()` deleted | `GLProgram` + `bindAttribLocation`/`link` + raw `glGetUniformLocation`/`glUniform*` |
| 4 | `create()`: dropped `_defaultShaderProgram = pSprite->getGLProgram()` | `getGLProgram` is gone |
| 5 | `changeShaderProgram(bool)` reduced to recording the flag | With a single shader the selector is a *uniform*; increment 3 supplies the SS5 program here |
| 6 | **`draw()` rewritten** as a `CustomCommand` + `ProgramState` quad emitter fed from `&_quad` | Replaces `CC_NODE_DRAW_SETUP`/`ccGLBlendFunc`/`ccGLBindTexture2D`/`glUniform*`/`ccGLEnableVertexAttribs`/`glVertexAttribPointer`/`glDrawArrays`/`CC_INCREMENT_GL_DRAWS` -- none of which exist. `_quad` is **`Sprite`'s own inherited quad** (CustomSprite does not redeclare it), filled by `setTextureRect` and then edited by `Player::setFrame` |
| 7 | blend factor constants: `GL_*` -> `backend::BlendFactor::*`, `CC_BLEND_SRC/DST` -> `AX_BLEND_SRC/DST` (18 + 2 sites) | `BlendFunc` now carries `backend::BlendFactor`, not GL enums |
| 8 | `CC_DEGREES_TO_RADIANS` -> `AX_DEGREES_TO_RADIANS` (6 sites) | the `CC_` spelling is not defined |
| 9 | `GLubyte` -> `uint8_t` (6 sites) | `GLubyte` survives only in comments; `setOpacity` takes `uint8_t` |
| 10 | `int ResourceManager::getMaxFrame(` -> `int getMaxFrame(` (`SS5Player.h`) | an extra qualification GCC now rejects |
| 11 | **`addDataWithKey`: `getFileData` -> `getDataFromFile` + an owned copy**, and `ResourceSet` gained `void* ownedData` freed in its destructor | `FileUtils::getFileData` is gone. The naive swap was a **use-after-free**: `Data` frees its bytes on return, and every cache built below points into them (symptom: `map::at` throwing on a key that demonstrably exists). Upstream's `getFileData` buffer was caller-owned and simply leaked; this keeps the data alive for exactly the set's lifetime and frees it once, via `free()` -- not the `delete data` path, which this buffer is not allocated for |
| 12 | `getBuiltinProgramState()`/`setCommandState()` delegate to `ss5::` helpers (`ss5_compat.h`) | one place knows 2.x `getPipelineDescriptor()` vs 3.x `setWeakPSVL()`/`blendDesc()` |

## Local changes -- delta 23 (2026-10-24): the colour blend is NOT the sprite's alpha

Both footer indicator packs (`battle_auto_btn`, `battle_repeat_btn`) carry `COLOR_BLEND` on 80/80 part-frames,
and their label part pulses at `rate` 0.08...0.28. Upstream's reader encodes the pair as
`color4 = (blend rgb, rate * 255)` **because `ssShader_frag.h` reads `v_fragmentColor.a` as the rate and takes
the sprite's own alpha from `u_alpha`**. This host has no `u_selector` program (increment 3), so that alpha was
the sprite's alpha and the label rendered at 8 % opacity -- the "the overlay covers the text" report.

| # | What | Why |
|---|---|---|
| 23 | `applyColorBlendToVertex()` added next to `Player::setFrame`, and the `PART_FLAG_COLOR_BLEND` block now calls it instead of writing `color4.a = rate * 255`: the part's own opacity stays the vertex alpha, and the selector arithmetic (0 MIX, 1 MUL, 2 ADD, 3 SUB) is applied to the vertex colour | the reference program's formula, applied where the shader-less pipeline can carry it -- `pixel` := the vertex colour. Exact at texel = white; elsewhere it differs from the program only by the additive term's texture modulation. The upstream `rate -> alpha` line is what a future `u_selector` port must restore *with* the program attached, never without |

## Not changed, on purpose

`ssShader_frag.h` is carried untouched for increment 3. `SS5PlayerData.h` is untouched -- the gate's pass 1
depends on it matching the format bit-for-bit.

## Local changes -- increment 2 (2026-09-14): the render path

The frozen-render bug. Symptom: `Player::setFrame` advanced and the decoded part state moved
(`ffbe_logo_add_1/2` travelled x `-144 -> 784`, INVISIBLE toggled), **but every rendered frame was
byte-identical** -- the picture never changed while the animation ran underneath.

**Root cause (13 + 14 below): `CustomCommand` never applies a model-view.** In Axmol 2.11.4 `_mv` is
assigned only by `TrianglesCommand::init` and `MeshCommand::init`. `RenderCommand::init(gz, transform,
flags)` -- which `CustomCommand::init(gz, transform, flags)` delegates to -- uses the transform **only to
compute 3D depth**, so passing the node transform there silently drops it and every part draws at a fixed
place. Axmol's own `DrawNode::updateUniforms` shows the correct idiom: call `init(_globalZOrder)` with no
transform, then push `projection * transform` into the `u_MVPMatrix` uniform yourself.

| # | What | Why |
|---|---|---|
| 13 | `CustomSprite::draw()`: `init(_globalZOrder, transform, flags)` -> `init(_globalZOrder)`, then set `u_MVPMatrix` from `Director::getMatrix(MATRIX_STACK_PROJECTION) * transform` (the `DrawNode` idiom) | the transform argument to `init()` is dropped (`_mv` is never assigned for a CustomCommand) -- the cause of the freeze |
| 14 | `ss5::getBuiltinProgramState()` -> `ss5::makePartProgramState()`: a **per-part** `ProgramState` instead of one shared static | the MVP now varies per part, and a shared state would make every part draw at the *last* part's transform. (It has to be per-part for the texture too, though that was invisible here since all title cells share one atlas.) Caller now owns it and the destructor releases it. |
| 15 | `getNodeToParentTransform()`: promotes `_transformUpdated` -> `_transformDirty` before the dirty check | **This was investigated as the freeze cause and was NOT it** -- kept because it is a genuine latent defect for a different case: a part whose own S/R/T is unchanged but whose *parent's* `_mat` moved returns a stale transform. The title's packs have static parents, so it never bites there; an animation that moves a parent would. |

Supporting facts confirmed along the way (not changes):

- `Sprite::_quad` **is** the SS5 quad: `CustomSprite` does not redeclare `_quad`, so `getAttributeRef()`
  hands back the inherited `Sprite::_quad` that `setTextureRect()` fills. Uploading `&_quad.tl` is therefore
  the same geometry `Sprite::draw` would produce, plus SS5's per-frame colours and UV/vertex edits.
- The pack's SS5 coordinates are a **top-left origin with y increasing downward**, so a pack's origin is the
  layout row's top-left -- `(rect.x, rect.y + rect.height)` in Axmol's y-up design space.
- **The two title packs are anchored differently**, and the data says so: `title_logo`'s parts span x `0...640`
  (absolute canvas coordinates), `title_touchstart`'s span x `-360...+360` (authored around its own origin, so
  it must be centred on its row).
- `title_logo`'s `ffbe_logo` wordmark is **static by design**; the moving parts are the glow streaks. Time
  spent diagnosing a "frozen logo" that was never supposed to move.

## Local changes -- AX-85 (2026-10-05): the player on 3.x, native

The 2.x line is legacy and its tree is gone; this directory now builds **only** on 3.x, and the render
surface was replaced rather than shimmed.  Deltas 1-15 above are the 2.x adaptation, kept as history.

| # | What | Why |
|---|---|---|
| 16 | sources moved `tools/host/Source/ss5/` -> `app/BraveReverie/Source/ss5/`; the 2.x carve-out, every `#if AX_PROBE_LINE == 2` caller guard, and `health.py`'s vacuous ss5 exclusion are deleted | one canonical copy; the project's recursive source glob builds it; a line change is done when nothing selects for the old line |
| 17 | `ss5_compat.h` is 3.x-only: `#include "axmol/cocos2d.h"` + `namespace ax { namespace backend = rhi; }` (the vendored spellings keep `cocos2d::backend::*`), `getBuiltinProgram()` uses `ax::ProgramManager`, and `fmt/format.h` replaces the removed `StringUtils::format` | the old `#if SS5_AX_3X` branch was malformed -- it reopened a namespace alias -- and could never compile |
| 18 | **`CustomSprite` -> `Ss5PartNode`, a native `ax::Node` quad emitter** with `draw(const SceneRenderState&, const Mat4&, uint32_t) override` | the 2.x `draw(Renderer*, ...)` signature is not the 3.x virtual; the old override was a hiding overload that would have compiled and never run, rendering plain quads.  A real `override` makes the compiler enforce the seam |
| 19 | the quad is the engine's own `V3F_T2F_C4B_Quad`; member spellings follow 3.x (`.position` / `.texCoord` / `.color`); `setTextureRect`/flip/content-size replicate `Sprite`'s plain-cell geometry, including the content-scale convention `Player::setFrame` compensates for | the 2.x names (`V3F_C4B_T2F`, `.vertices`/`.texCoords`/`.colors`) do not exist, and the type change is a field-order change, not an alias |
| 20 | renames: `Color4B`->`Color32`, `CCLOG`/`CCLOGERROR`->`AXLOGI`/`AXLOGE`, `cocos2d::StringUtils::format`->`fmt::format`, `Mat4::IDENTITY`->`Mat4::identity`; `Player::_parts` is `Vector<Node*>` | the 3.x replacements (see `axmol/` at the pin) |
| 21 | `Player::getInstancePlayer(int)` added | the gate's instance check needs the sub-player a part owns; the emitter type stays file-local |
| 22 | `Ss5Gate` pass 2 drives `Player::update(1/fps)` instead of `setFrameNo` (which only assigns `_playingFrame`), and checks that every instance part owns a sub-player and that those sub-players move | the 2.x "7,404 frames" were 7,404 no-op assignments -- the AX-85 audit's most consequential finding.  The 3.x run: `framesDecoded=7404`, `instanceParts=50 missing=0 moved=25` |
| 23 | `SS5Player.h` forward-declares `ResourceSet` as `struct` (was `class`) | MSVC mangles a pointer to a class tag vs a struct tag differently (`PEAV` vs `PEAU`); the definition in `SS5Player.cpp` is `struct`, so the app TUs' `class` declaration would not link. GCC ignores the distinction. Found on the first win32 build (2026-11-16) |
