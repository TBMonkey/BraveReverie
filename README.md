# Brave Reverie

A playable, Axmol-native derivative of **FINAL FANTASY BRAVE EXVIUS (WW)**, built against the game's own
layouts, tables and art.

**Source only: this repository contains no game assets.** The data a run needs is extracted from your own
copy of the game; see [Data](#data).

Brave Reverie is the reference implementation of **BOBS**, the Brave Open Battle System, and the project
that builds it out. The engine is not extracted from it yet: today the reusable parts are the UI
framework in the core domain and the content-pack provider, and the rest is this game.

> Not affiliated with Square Enix. FINAL FANTASY BRAVE EXVIUS is a trademark of Square Enix. The WW service
> ended on 2024-10-30, and nothing here is a replacement for a product that can be bought or played.

**Status: in development.** Every area below exists in the source and renders from the game's own data;
none of them is finished. The single source of truth for what is open is the project's work queue, which
lives in the upstream repository and is not published here.

## Download and run

The release packages are built for Linux x86-64 and Windows x86-64. They carry the executable, the engine's
shaders and the app's own `Content/` (the label face and one intro card). **They carry no game data:**
`packs/` is empty by design, and `docs/registry.tsv` lists what a complete extraction looks like. Extract
the packs from your own copy of the game (see [Data](#data)) into `packs/`, or point `PROBE_PACKS` at them.

- **Windows**: extract the zip, open the extracted folder, and double-click `BraveReverie.exe`. No console,
  no script, no flags.
- **Linux**: extract the zip and run `./run.sh` (or `./BraveReverie` directly).

The first launch shows the splash and the title screen. With no packs the shell is empty, which is the
expected state of a fresh package.

## What this is

The rendering half of the original client, reimplemented on **Axmol 3.x** (a cocos2d-x descendant): its
layouts, its composition rules, its fonts, its animation formats and its battle arithmetic, running as a
native desktop program instead of the shipped Android build.

| Area | State |
|---|---|
| shell (splash logos, title, home) | built |
| unit detail, unit card, party prep | built |
| battle (units, turn order, abilities, buffs, damage, AI, waves) | built, under active work |
| results (forms, pages, level-up) | built |
| Dimensional Vortex flow | built |
| player state and save slots (one writer, in the state domain) | built |
| effects | Effekseer `.efkefc` via the engine; the Bishamon (`.bmb`) adapter is a dev-only oracle, off by default |
| video openings | probe only, opt-in (FFmpeg; the default build is the stub) |

## What it is not

- **Not the client.** This is a derivative with features added and monetisation removed, not a
  reimplementation of the APK.
- **Not a server.** There is no network code and no backend; the player state is local and one process owns
  the write path.
- **Not a distribution of the game.** No APK, no asset archive, no extracted data, no art, no audio from the
  game is in this repository.

## Requirements

| | |
|---|---|
| Engine | **Axmol 3.x**, pinned to a commit of a fork; see [Engine](#engine) |
| Language | **C++23**, the engine's own floor rather than a preference |
| Build | CMake ≥ 3.22, a C++23 compiler (GCC 13+, Clang 16+, MSVC 19.39+), Python 3 |
| CLI | PowerShell 7, because the `axmol` wrapper is bash and shells out to `pwsh` |
| Linux extras | OpenAL (audio); the five FFmpeg development packages only for the opt-in video probe (`-DAX_ENABLE_VIDEO_PROBE=ON`; the default is OFF on every platform), plus Axmol's own list below |
| Windows | Visual Studio 2022 (v14.39+); a win32 build is refused from a Linux host by design |
| macOS | Xcode 16.4+ |

Axmol's own Linux dependency list is the `$DEPENDS` array in the engine's `setup.ps1`. On top of it, this
project requires OpenAL; the five FFmpeg modules are needed only when `AX_ENABLE_VIDEO_PROBE` is ON, and
every platform defaults it OFF (the video openings are a stub until a build opts in):

```
libavformat-dev libavcodec-dev libavutil-dev libswscale-dev libswresample-dev libopenal-dev
```

On Debian/Ubuntu that is, in one line:

```bash
sudo apt install libx11-dev libxmu-dev libxi-dev libxxf86vm-dev libglu1-mesa-dev libgl1-mesa-dev \
  libegl1-mesa-dev libwayland-dev wayland-protocols libwayland-cursor0 libwayland-egl1 \
  libwayland-egl-backend-dev libfontconfig1-dev libasound2-dev cmake g++ automake libtool binutils \
  libavformat-dev libavcodec-dev libavutil-dev libswscale-dev libswresample-dev libopenal-dev
```

*(That list is Axmol's own plus the six above; it has not been verified on a clean machine; report a missing
package rather than guessing.)*

## Engine

The pin is a **commit**, never a branch, because a moving target cannot be bisected. The build rests on an
engine fork; two of the pin's commits are upstream pull requests and one is a GL diagnostic:

```
TBMonkey/axmol   branch pin/current   commit f931c6d27
  297b254de  Shader build: make the axslcc version an input of every output
  a31d37038  Effekseer: build and bind the advanced sprite path
  f931c6d27  GL: dump the failing shader's source from the site that actually compiles it
```

That branch is a moving name, so **check out the SHA**:

```bash
git clone https://github.com/TBMonkey/axmol.git axmol-engine
cd axmol-engine && git checkout f931c6d27
export AX_ROOT="$PWD"
export PATH="$AX_ROOT/tools/cmdline:$PATH"
```

A different fork is one variable: substitute the clone URL and the SHA.

## Build

```bash
cd BraveReverie
axmol build                    # host platform (linux, mac, win32 on its own OS)
axmol build -p android         # cross-platform verbs exist; android needs the NDK
```

`axmol build` configures and compiles the engine and the app into `build/`. There is one build tree; a second
one is a mistake, not an option. Two options decide which body of a file is compiled:

| Option | Default | What it does |
|---|---|---|
| `AX_ENABLE_BMB` | **OFF** | builds the Bishamon (`.bmb`) adapter instead of its stub. Dev-only: it needs the game binary and Unicorn, and is an A/B oracle, and Effekseer is the production effect path |
| `AX_ENABLE_VIDEO_PROBE` | ON (non-Windows) | builds the FFmpeg video probe. `OFF` compiles a stub that reports the gap |

## Run

```bash
./build/bin/BraveReverie/BraveReverie
```

An unset `PROBE_MODE` means a **player** launch: splash -> title -> home. Every probe names its own mode
(`PROBE_MODE=title`, `=battle`, `=vortex`, `=unitdetail`, `=result`, ...), and they are documented where they
are implemented, in the mode switch at the top of the probe router. `PROBE_LIVE=1` holds the window open
with captures off, and **never** wrap a live run in `xvfb-run`.

The variables a fresh checkout needs:

| Variable | Meaning |
|---|---|
| `PROBE_PACKS` | the content-pack root (see [Data](#data)) |
| `PROBE_MODE` | which screen or probe to build; unset = the player launch |
| `PROBE_LIVE` | `1` = human mode, window held open |
| `PROBE_FRAMES` | advance N frames then exit (used by the capture tooling) |
| `PROBE_STRICT_RES` | `1` (default) makes an unresolved resource a loud failure instead of a silent miss |
| `PROBE_TRACE` | write every resource lookup to this file |
| `PROBE_FONT` | override the label face (default: the face in `Content/fonts/`) |

## Data

The app reads the game through a **content-pack provider**. Game code never asks for a file path: it asks for
a **logical path**, and the provider returns whichever mounted pack declares that prefix. The `cpk_extract/`
prefix is the namespace of the extracted client asset trees: a name, not a location. It exists because a
lookup should read like the tree it came from, and because the original's asset paths were shaped that way.

A pack is a directory plus a manifest, `pack.json`:

| field | meaning |
|---|---|
| `id` | the pack's name, used in traces and errors |
| `priority` | which mount wins when two packs declare the same prefix |
| `requires` | packs that must be mounted first |
| `provides` | the logical prefixes this pack satisfies |

None of that payload is tracked, because it is the game's data. The provider looks for a packs root in this
order:

1. `$PROBE_PACKS`, if set: **the portable way**, and the only one a fresh clone should need;
2. `content/packs`, walking up from the current directory;
3. `content/packs`, `Content/packs` or `packs` beside the executable (the packaged layout).

With no packs root the provider prints `RES: no packs root; provider idle` and the app starts to a shell
with nothing in it. Staging is a separate, data-side job: extract the asset archives from your own copy of the
game and lay them out under the prefixes a manifest declares. This repository ships the **format**, not the
plan; the project's own plan maps its prefixes to a local corpus and is not part of the source tree.

A **release package** puts an empty `packs/` beside the executable and carries `docs/registry.tsv`, the
asset-free manifest of what a complete set looks like. Drop your own extraction there, or set `PROBE_PACKS`;
the app is the binary, the packs are yours.

## Layout

```
Source/
  app/         entry point, probe router, app paths, host data, runtime probe
  core/        the UI framework: scene runtime, rows, text, numbers, scrolling
  res/         the content-pack provider
  battle/      units, turn order, abilities, buffs, damage, AI, waves, touch
  party/       unit detail, party prep, support select
  results/     result flow, forms, pages
  unit/        sprite animation, equipment, bonds
  visioncard/  the vision-card plate
  modes/       Dimensional Vortex
  home/        the shipped home screen
  state/       the player state's single writer and its schema
  fx/          the effect adapter (Effekseer; the Bishamon oracle behind BMB)
  dev/         dev-only viewers
  ss5/         vendored OPTPiX SpriteStudio player (MIT, unmodified; its provenance is recorded beside it)
Content/       what ships beside the binary: the label face and one intro card (the title theme is pack content)
```

## Repository

This is a **snapshot mirror**. Each commit is one published snapshot of the source tree, taken whole, with no
development history behind it: `git log` is a release timeline and the diff between two commits is what
changed between releases. `CONTRIBUTING.md` says what that means for a patch.

## Licence

Source: **MIT** (`LICENSE`). Third-party components keep their own licences and are listed in `CREDITS.md` --
notably the engine (MIT), the vendored SS5 player (MIT), and the label font (Apache-2.0).

**No game assets are licensed to you by this repository, because none are included.**
