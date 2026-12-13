// EquipSelfCheck -- the fixture the evidence ledger asks for: a run that FAILS if a reading of the gear
// record or the store is wrong. Every check below encodes a claim from docs/design/units_and_loadouts.md
// (section 9), so a wrong reading turns a [OK] into a [FAIL] instead of quietly shaping the host.
// Run with PROBE_MODE=equipcheck; returns the number of failed checks.
#pragma once

int equipSelfCheck();
