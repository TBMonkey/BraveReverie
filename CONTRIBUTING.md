# Contributing

Thanks for looking. This repository is a **public snapshot mirror**, generated from a private monorepo; the rules below are the same either way.

## This repository is a mirror, not a history

It is generated from a private monorepo, where the project's development history, build tooling, data
pipeline and research live. Each commit here is one **published snapshot**, the source tree as it stood on
that date, taken whole. There is deliberately no development history: `git log` reads as a release
timeline, and the diff between two snapshots is the change between two releases.

That has two consequences. A pull request is a **patch, not a branch**: it is reviewed as a diff, applied
upstream, and appears in the next snapshot, so expect your change to land under a commit that is not
yours. And a line's last change points at a snapshot rather than at whoever wrote it; the "why" lives in
the project's own records, not here.

Bug reports and screenshots are just as useful as patches, especially anything about rendering, because
the only trustworthy judge of "looks right" is a pair of eyes.

## Building it

`README.md` has the engine pin, the toolchain, and the build command. Two rules that trip people up:

- **the engine is a pinned commit of a fork**, not upstream Axmol and not a branch: a build against
  anything else is not the build this project tests;
- **there is no game data in this repository.** Without a packs root the app starts to an empty shell. That
  is expected, not a bug to report.

## What a change must look like

- **C++23**, four-space indent, 120 columns, `#pragma once`; `.clang-format` and `.editorconfig` own the
  whitespace, so run the formatter rather than hand-tuning it.
- **`ax::` only.** This is an Axmol-native project, not a cocos2d-x migration; `cocos2d::` and `CC_*` in new
  code is a review finding.
- **One file, one job.** Every `.cpp` has a matching `.h`, and a screen lives with its family.
- **No game assets, ever**: not in a commit, not in a test fixture, not as a base64 blob. A change that
  needs data belongs in the pack plan, which is where data is described and not stored.
- **No secrets, and no absolute paths from somebody's machine.** A default that only works on the author's
  disk is a bug.

## Licence

By contributing you agree your contribution is licensed under the project's MIT licence.
