# `state/` -- the one writer of a save slot

**The rule:** this domain is the only thing that writes `save/slots/<name>/save.json`. A screen reads; a screen
emits a command; the authority decides and commits. Everything else in `Source/` is a consumer.

**Why it exists** (the design, not this file): one in-process
headless writer, commands in, validated state out, atomic commit. `persistence.md` owns the file's shape.

## What is here

| file | owns |
|---|---|
`Authority.h` | the command/outcome types and the two entry points: `applyMissionComplete`, `runAuthorityProbe` |
`Authority.cpp` | load -> validate **everything** -> apply in memory -> commit (temp, fsync, rotate `.bak`, replace, dir-fsync), and the headless probe |

**Zero Axmol headers, on purpose.** The slot's directory is a parameter, so the same code can run in the game,
in a probe, and (later) in the differential harness against the APK reference implementation.

## The first command -- `MissionCompleteReport`

Applies: `progress.cleared_missions` (append, never sort), `currencies.gil`, and per unit `exp` and `lb_exp`.
`total_exp` is **derived** (cumulative(level) + residual) and a consumer repairs it -- it is updated only where the
document already carries it, and left absent (named in the output) where it does not. Writing `0 + gained` there
fabricated a wrong total, which is what the synthetic server loader found in a document of ours. Refuses the WHOLE report on any of: a missing mission id, a negative amount, an instance that is not on the
roster, **a reply whose BEFORE level disagrees with the save's** (a stale or mismatched report -- the assertion the
synthetic server asked for, and it fires before the decided-level check), a decided level BELOW the row's, or a
**slot carrying a `.readonly` marker** -- a fixture is a starting point, not a save.

**A repeat pays.** An already-cleared mission appends no clear (the list is a set) and still credits the gains --
the synthetic server's own rule, whose first-clear gate covers the lapis challenges only. We refused that case
until 2026-11-29, which would have made a repeat run produce two different accounts.

**Deferred, and named in the output rather than skipped silently:**

- **the level** -- `exp`/`total_exp` move, but the level curve (`F_UNIT_EXP_PATTERN_MST`) is not in the host's
  tables yet, so a level-up is not derived here;
- **trust** -- `mix_trust_point` is the trust integer and is written when the document carries it; the served A/B
  document does not, and `affinity_points` is a *list* (a first run wrote an int there and corrupted its shape --
  the reason this is a named deferral).
- **`total_exp` where it is absent** -- derived, so never fabricated (see above).

## Proof (2026-11-28, the first real write)

```
AUTHORITY: applied  progress.cleared_missions += 8991101
AUTHORITY: applied  currencies.gil 42066 -> 42316
AUTHORITY: applied  roster[1791674366959].exp 0 -> 1200
AUTHORITY: committed .../save.json (backup .../save.json.bak)

$ dev_save.py diff authority baseline
  ~ currencies.gil: 42066 -> 42316
  + progress.cleared_missions.35 = '8991101'
  ~ roster.12.exp: 0 -> 1200
  ~ roster.12.total_exp: 1000000 -> 1001200
```

Replaying the same report is **refused** ("already cleared"), and `roll` returns the document to zero diffs.

## The caller (2026-11-28, second slice)

`results/BattleResultSave` builds the report from the settled model and calls `applyMissionComplete`, once, at
mission end -- in the client's own order (apply the reply, then draw). Two gates keep a screen test from writing:
the model must have come from a real reply (`Model::fromReply`), and `PROBE_SLOT_DIR` must name the slot the
launcher projected. A projection-only run prints why it wrote nothing.

**The level is DECIDED, not derived.** The client shows the reply's own `levelAfter`, so the report carries it and
the authority writes it -- no curve is recomputed here. `exp`/`total_exp` still accumulate; a report that carries
no level defers it by name.

**A mission cannot lower a level.** A decided level below the row's refuses the whole report: that is another
account or an older save. Found live, not theorised -- a Lv-1 fixture reply applied to the Lv-80 roster wrote
`80 -> 2` before the guard existed.

## The favorite command (2026-12-17)

`applyUnitFavorite(slotDir, UnitFavoriteCommand{instanceId, favorite}, commit)` mirrors the reply half of
`UnitFavoriteRequest`: validates `.readonly`, the roster instance and 0/1, writes `roster[].favourite` bool,
commits atomically. `UnitDetailScreen` calls it when leaving with a changed favorite and mirrors the reply in
`PlayerState` only when the authority accepts.

## Not here yet

`session.json` (in-battle state), migrations, `ext`, and the shared rule table are `authority.md` §3/§5/§11.
