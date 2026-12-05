# The result-sequence source folder -- hand-off, summary, unit EXP, challenges, exit

The screens after a win: the hand-off, the summary, unit EXP, the challenges, and the way out. Their design home
is [`docs/design/battle_results/`](../../../docs/design/battle_results/README.md) -- read that first; this file is
the folder's contract, not the plan.

## The three layers, and the one rule that shapes the folder

`BattleResultModel` is the **data** (one mission's settled facts, in the client's own shape); `BattleResultForm`
is the **presentation identity** (layout stems, tier, page list, row switches); the pages read both. The rule:
**a form may name layouts, tiers, rows and pages and nothing else**, so a retired presentation costs layouts and
never a data change ([`architecture.md`](../../../docs/design/battle_results/architecture.md) §The invariants).

| file | what it is |
|---|---|
| `BattleResultModel.{h,cpp}` | the accumulator's shape and its projections; no layout, no parse |
| `BattleResultForm.{h,cpp}` | the form table: `modern` (default), `vintage`, `legacy` |
| `BattleResultProbe.{h,cpp}` | `PROBE_MODE=result`: prints every form and whether its layouts are packed |
| `BattleResult*Page.{h,cpp}` | (next) one `UiScreen` per page -- summary, unit EXP, challenges |

## What must not go here

- **No parsing.** The reply adapter and the `tsv` readers live with the data they read (`HostData`, `ClientData`);
  a page that parses is a second source of truth.
- **No invented layout.** A page is built from the shipped layout CSV through `UiScene`; the composition idioms
  in [`FFBE_UI_COMPOSITION_MODEL.md`](../../../../docs/analysis/FFBE_UI_COMPOSITION_MODEL.md) are read before any
  row is placed.
- **No form-driven data.** If a mode needs a fact the model lacks, that is a model change and a decision, not a
  form row.
- **No departure without a `DEPARTURES.md` row.** The purchase branch (`changeChargeScene`) and the retired
  `legacy` design are the two known ones; neither is built.

## Build

Nothing to add to CMake: `app/BraveReverie/CMakeLists.txt` globs `Source/*.cpp` recursively, so a file here is
compiled by its existence alone, and `health.py`'s *source coverage* row fails if one is not.