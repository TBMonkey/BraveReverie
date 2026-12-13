// BattleFieldEffect* -- the battle FIELD EFFECT area: the client's per-battle singleton that `BattleCalc`'s element
// term and `BattleUnit::getDamageUpPer` both read. It recovers `BattleFieldEffectAreaList` (0x58 B, an `__Array` of
// `+0x28`): each `BattleFieldEffectArea` (0x48 B) holds an `__Array` of `BattleFieldEffectParam` at `+0x28` plus
// `+0x30` restTurn, `+0x34` fieldType, `+0x38` mstId, `+0x3c` dispelFlg; reached via
// `BattleUnit::getBattleFieldEffectArea` 0x1bab684 -> `BattleManager+0x320`, created lazily. At most ONE area per
// fieldType (0/1/2): `createFieldEffect` 0x1ada0d8 calls `checkDuplicationFieldEffect` 0x1ada1ac, which removes a
// same-type area first. The fieldType is the CALLER's, not the row's (`addFieldEffectArea` 0x1b0ac6c).

#pragma once

#include "MainScene.h"  // the Axmol umbrella + the AX_PROBE_LINE selection (the project convention)

#include <string>
#include <vector>

/** One proc's entry in an area -- `BattleFieldEffectParam`, whose `+0x28` vector is the comma fields of that
 *  proc's CSV (the master's `Ha9G5sCS` split on `@`, one entry per proc id). */
struct BattleFieldEffectParam
{
    int procId = 0;                  // `create(procIDs[i])` -- the proc this entry belongs to (10 = physics
                                     // element attributes, 11 = magic; other ids carry other meanings)
    std::vector<std::string> slots;  // the comma fields of this entry

    /**
     * `getParam(int elem, int side)` 0x1ad9af0, read whole: out of range -> 0; else split `slots[elem]` on `&`
     * (0x309cc46) -- with fewer than two items the whole string applies to BOTH sides -- and take item `side`, so item
     * 0 is the PLAYER side, item 1 the non-player, and a bare value is symmetric.
     */
    int param(int elem, int side) const;
};

/** One area. The element getters read the params whose procId is 10 (physics) or 11 (magic); the non-element
 *  pair reads param index 0 of EVERY param, with no proc filter at all -- both read at the instruction. */
struct BattleFieldEffectArea
{
    int mstId      = 0;      // `+0x38` -- `getFieldID()`, the master's `Kj4V1iGe`
    int fieldType  = 0;      // `+0x34` -- the CALLER's argument (script 0; summon-beast 1 or 2)
    int restTurn   = 0;      // `+0x30` -- the master's `k6Y8ysMA`; `decTurn` decrements only while >= 0
    bool dispelFlg = false;  // `+0x3c` -- the master's `HrM87jye`
    std::vector<BattleFieldEffectParam> params;

    /** `BattleFieldEffectArea::getElemPhysicsDmgUpPer(slot, side)` 0x1ad81d0 / the magic twin 0x1ad8264: a
     *  FLOAT sum over the params whose procId is 10 (physics) / 11 (magic). No clamp here. */
    float elemDmgUpPer(int slot, int side, bool magic) const;
    /** `BattleFieldEffectArea::getElemResist` 0x1ad7d28: proc-2 entries, `getParam(elem-1, side)`
     *  float-summed and truncated to int here (per area); no clamp. */
    int elemResist(int elem, int side) const;
    /** `getPhysicsDmgUpPer(side)` 0x1ad8020 / magic 0x1ad80b0: `getParam(0, side)` summed as **int**
     *  (truncated per area), over EVERY param -- the element getters' proc filter does not apply. */
    int dmgUpPer(int side, bool magic) const;
};

/** The per-battle singleton (`BattleManager+0x320`). A static here rather than a member of `BattleState`
 *  because the client reaches it through the manager, not through a unit -- and the model is small. */
class BattleFieldEffectList
{
public:
    static BattleFieldEffectList& shared();

    void clear() { _areas.clear(); }
    const std::vector<BattleFieldEffectArea>& areas() const { return _areas; }
    /** The writer's own rule: adding an area REMOVES any area with the same fieldType first. Returns the
     *  area added, or nullptr when its param list is empty (the 0x1ada0ec-0x1ada100 guard: an empty
     *  `getProcessType` creates nothing). */
    BattleFieldEffectArea* add(const BattleFieldEffectArea& area);
    /** The reader's side of the same coin: drop an area by field type (`removeEffectFieldType`). */
    int removeByFieldType(int fieldType);

    /** `BattleFieldEffectAreaList::decTurn(int)` 0x1ada750 (called ONCE per turn, from `checkTurn` 0x1b0a7d8+0x190
     *  -> `0x1b0a968`): each area's `decTurn` 0x1ad7a00 decrements `restTurn`, saturating at zero; the list then
     *  removes areas whose `getRestTurn()` is 0 (0x1ada7b0). Filter 0x1ada7e0..0x1ada818 skips type 0, 1/2 by turn. */
    int decTurn(int nowTurn);

    /** `getElemPhysicsDmgUpPer` 0x1adb61c / magic 0x1adb708: walk the areas with `side = !unit->isPlayerUnit()`,
     * include an area iff `fieldType == 0`, or a player unit and type 1, or a non-player and type 2; sum that slot's
     * float and return `min(sum, 10000.0f)` (0x1adb6e0). So types 1/2 pin the side. */
    float elemDmgUpPer(int slot, bool isPlayer, bool magic) const;

    /** `BattleFieldEffectAreaList::getElemResist` 0x1adaf04: the same include walk as `elemDmgUpPer`
     *  (type 0 always; type 1 player-only; type 2 non-player-only), `side = !isPlayer`, per-area
     *  truncation, NO clamp (unlike the damage-up family's 10000). */
    int elemResist(int elem, bool isPlayer) const;

    /** `getPhysicsDmgUpPer(BattleUnit*)` 0x1adb358 / magic 0x1adb444: the same walk, int accumulation with a
     *  per-area truncation, clamped at **9999** (0x1adb414-0x1adb424) -- a different clamp from the element
     *  family's, and this is the term `BattleUnit::getDamageUpPer` returns. */
    int dmgUpPer(bool isPlayer, bool magic) const;

    /** `getLbDmgUpPer(BattleUnit*)` 0x1adb530 -- `BattleCalc::getLbDamageUpPer`'s FIELD third (0x1b28e90-9c),
     *  taken only when that function's bool argument is set (the LB path does). Same walk and same
     *  `getParam(0, side)` per area as the physics/magic pair, clamped at **9999** (0x1adb5f0-5f8). */
    int lbDmgUpPer(bool isPlayer) const;

private:
    std::vector<BattleFieldEffectArea> _areas;
};

/**
 * The reader -- `F_FIELD_EFFECT_MST` (494 rows; the token set verified at its `readParam` 0x195fa88): `Kj4V1iGe` =
 * field id, `2kq0BpnD` = the proc ids split on `@`, `Ha9G5sCS` = one CSV per proc (`,` fields), `k6Y8ysMA` = restTurn,
 * `HrM87jye` = dispelFlg; `fieldType` is the caller's, not the row's. False + `why` when the table or row is missing.
 */
bool loadFieldEffectRow(int fieldId, int fieldType, BattleFieldEffectArea* out, std::string* why);
