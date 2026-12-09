# Contributing

Thanks for looking.

This repository is a **snapshot mirror**: each commit is one published snapshot of the source tree, and
there is no development history behind it. A pull request is therefore reviewed as a patch, applied
upstream, and carried by the next snapshot - so your change will land under a commit that is not yours.

Bug reports and screenshots are as useful as patches, especially about rendering.

## Building it

README.md has the engine pin, the requirements and the build command. Two things trip people up:

- the engine is a **pinned commit of a fork**, not upstream Axmol and not a branch;
- **there is no game data here.** Without a packs root the app starts to an empty shell, which is expected.

## What a change must look like

- **C++23**, four-space indent, 120 columns, `#pragma once`. Let `.clang-format` and `.editorconfig` own
  the whitespace rather than hand-tuning it.
- **`ax::` only.** New code uses the Axmol API; `cocos2d::` and `CC_*` are a review finding.
- **One file, one job.** Every `.cpp` has a matching `.h`.
- **No game assets, ever** - not in a commit, not in a test fixture, not as a base64 blob.
- **No secrets, and no absolute paths from somebody's machine.**

## Licence

By contributing you agree your contribution is licensed under the project's MIT licence.
