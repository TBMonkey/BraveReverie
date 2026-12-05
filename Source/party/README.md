# The party source folder -- the battle-prep scenes

**Status 2026-10-31: the folder itself still has no scene; the first battle-prep screen is the vortex's
mission-challenge page (the client's `MissionChallengeScene`), built in `VortexFlow.cpp` for the vortex
prototype and moved here when the shared prep replaces the vortex's router.** The work is `QUEUE.md`'s
**AX-154**, and its design home is [`docs/design/battle_prep/README.md`](../../../../docs/design/battle_prep/README.md).
Read that first; this file is the folder's contract, not the plan.

## What belongs here

The screens **between** the hub and the battle, and the screen after it -- the flow the user named on
2026-10-25: mission select, the pre-battle setup, and the result handoff.

| provisional file | the screen |
|---|---|
| `MissionSelectScene.{h,cpp}` | the world/area map and its mission list |
| `MissionDetailScene.{h,cpp}` | one mission's detail (rewards, objectives, stamina, the start button) |
| `PartyPrepScene.{h,cpp}` | party / formation / companion selection before the fight |
| `BattleResultScene.{h,cpp}` | the result screen, and the way back to the map |

A name is provisional until the design map settles the screen it belongs to. What is **not** provisional:
one `.cpp` with a matching `.h`, `#pragma once`, 4-space indent, 120 columns, English comments, no BOM -- the
workstream's file conventions (`docs/CONVENTIONS.md` §2.1), enforced by `health.py`.

## What must not go here

- **No data joins inline.** Screens read the resolved model (`HostData`/`ClientData`), the way `MainScene`
  does; a screen that parses a `.tsv` is a second source of truth.
- **No invented layout.** A page is built from the shipped layout CSV through the existing `UiScene` path;
  `docs/analysis/FFBE_UI_COMPOSITION_MODEL.md`'s idioms must be read before any row is placed.
- **No behaviour that departs from the client** without a `docs/DEPARTURES.md` row -- and where AX-154's
  screens are **not yet recovered**, the stand-in is named plainly in the design map, not tuned until it looks
  close.

## Build

**Nothing to add to CMake.** `app/BraveReverie/CMakeLists.txt:63-68` uses `file(GLOB_RECURSE ... Source/*.cpp
Source/*.h CONFIGURE_DEPENDS)`, so files here are picked up by their existence alone, and `health.py`'s
*source coverage* row fails if one is not compiled.
