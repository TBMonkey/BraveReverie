// BattleUnitBuff / BattleUnitBuffList -- the client's status layer, `libgame.so` v9.0.0; each rule names its
// instruction; the list's own rule took three adversarial audits to settle. TWO
// collections: ALL append-only (`set` 0x1b84db8 resists, constructs, appends); ACTIVE is DERIVED (`updateActiveList`
// 0x1b846f4: per id, per line, max `getEvaluation()`; type 7 always active; `getEnable` +0x50 false pruned). Losers
// stay in ALL and AGE (`decTurn`): a "refresh" does not match. NOT modelled: `get*UpPer` is not the formula's source
// (`getCoefficientUp` 0x1bf86f0 fetches by id itself); it feeds the STAT TOTAL (`getTotalUnitAtk`); `getMdefUpPer` a
// term (`calcMagic` 0x1b27f50); not `DamageCalc`. `restTurn` DUAL-ENCODED: low bit = `!isMyTurn` +0x920 (0x1c327c8 /
// 0x1b634f0), false here. `enableLine()` 0x1378570 unread (`line < 0` = none). OURS: `actorSlot`.

#pragma once

#include "MainScene.h"  // the Axmol umbrella + the AX_PROBE_LINE selection (the project convention)

#include <string>
#include <vector>

struct BattleUnitState;  // BattleState.h -- the list's owner. Forward-declared: BattleState.h includes THIS header.
struct EquipForPassive;  // BattlePassives.h -- the resist ladders' proc-76 gate input

/** The client's `BattleUnitBuff` -- one status effect. Field names follow the client's own getters. */
struct BattleUnitBuff
{
    int id   = 0;  // `getBuffID` 0x1b7dafc (`[buff+0x4c]`)
    int type = 0;  // `getType` 0x1b7db80 (`[buff+0x54]`) -- 7 is the "always active, never a contestant" type
    // `getParamsCsv`/`setParamsCsv` 0x1b7dc6c: the vector at +0x58 (stride 24), `getParam(i)` a bounds-checked
    // `StrToInt` of element i, 0 when out of range. The splitter's separator is NOT read -- the host splits on ','
    // (what the `paramsCsv` name and the int overload's single-value form both agree with).
    std::string paramsCsv;
    std::vector<std::string> params;
    // The stored rest turn holds TWO things: `set` 0x1b85020-0x1b85064 clamps above 9998 to -1 ("forever"), then
    // -- ONLY when `getDecMyTurnFlg()` is FALSE -- packs `(count << 1) | !unit->vcall(0x920)` (`mvn`/`bfi #1,#31`);
    // the flag-true branch stores the RAW count. `decTurn` subtracts 1 from whatever is stored, expires at 0.
    int restTurn      = 0;      // the raw stored field, as `getRestTurn` 0x1b7db0c returns it
    bool decMyTurnFlg = false;  // vtable +0x90/+0x98 (`get/setDecMyTurnFlg`) -- selects the encoding
    bool vcall920     = false;  // the unread term of the packing's low bit (see the header note)
    int dispIconTimer = 0;      // `setDispIconTimer` -- the icon's own frame timer (UI)
    int line          = -1;     // `getLine`/`setLine` vtable +0xb0/+0xb8 -- the grouping key inside an id
    bool enable       = true;   // vtable +0x50 = `BattleUnitState::getEnable` -- false => pruned from ALL
    int tableIndex    = 0;      // `getTableIndex` 0x1b7d950 -- a stored index; its SOURCE is not read (below)
    int actorSlot     = 0;      // `get/setActUnit` vtable +0x80/+0x88 -- who applied it (the host's slot id)

    /** `getParam(i)` -- the i-th params entry as an int; 0 when out of range (the client's own bounds test). */
    int param(int i) const;
    /** `getStrParam(i)` -- the i-th entry verbatim (what the token-parsing getters read). */
    const std::string& strParam(int i) const;

    /**
     * `getEvaluation()` 0x1b7e1b0 -- the stacking comparator's value: `StrToInt(params[i])`, where `i` is 0 by
     * default and per-id otherwise. The exceptions below were enumerated twice (a first read and an audit that
     * corrected it), and the value is NEGATED for the families where "more negative is stronger".
     */
    int evaluation() const;

    /** `getRestTurn()` 0x1b7db0c -- the raw stored field (what `decTurn`'s expiry test reads). */
    int rawRestTurn() const { return restTurn; }
    /** `getCopyRestTurn()` 0x1b7db14 -- the UN-PACKED count: `restTurn >> 1`, or the raw value when the flag is
     *  set (`set` stored it raw on that branch). Readers that mean "how many turns are left" must use THIS. */
    int restTurnCount() const;
    /** `decRestTurn(n)` 0x1b7db30 -- subtracts from the RAW stored field, exactly as the client does. */
    void decRestTurn(int n) { restTurn -= n; }

    /** One line of run evidence: id, type, params, the stored rest turn, the line, the evaluation. */
    std::string describe() const;

    // The three table-driven predicates, all through `getTableIndex`, the 409-row table at 0x2f3f774 searched BY
    // BUFF ID: `isUpBuff` 0x1b7e09c tests the row's `[+4] == 1`, `isDownBuff` 0x1b7e0f4 `== 2`, `isSystem` 0x1b7e124
    // the ROW INDEX `== 43` (that row's id is generated below). `canRemove` and the removal modes consult them.
    bool isUpBuff() const;
    bool isDownBuff() const;
    bool isSystem() const;
};

/**
 * The client's `BattleUnitBuffList` -- one per unit (the client's at `BattleUnit+0x600`). The owner is a
 * forward-declared `BattleUnitState`, so the resist gate can read the owner's own resist buffs and the
 * player/enemy side (the client's `isPlayerUnit`).
 */
class BattleUnitBuffList
{
public:
    // ---- The model ------------------------------------------------------------------------------------
    void setOwner(BattleUnitState* owner) { _owner = owner; }
    BattleUnitState* owner() const { return _owner; }

    // `set` 0x1b84db8 (the STRING form): the RESIST GATE when `runResistChecks` (0x1b84e08 `tbz w8,#0,0x1b84f94`,
    // ten ids; false skips it = "always lands"). A refused buff is NOT constructed (`mov x27,xzr`) -- this returns
    // nullptr and callers MUST handle it. Then the fields (203 sets `setDecMyTurnFlg`), clamp+pack, append, derive.
    BattleUnitBuff* set(int buffId,
                        int type,
                        const std::string& paramsCsv,
                        int restTurn,
                        int dispIconTimer,
                        int line,
                        bool runResistChecks,
                        int actorSlot);

    /**
     * The INT overload the appliers actually call -- `BattleUnitBuffList::set(int×6, BattleUnit*)` 0x1b85420,
     * reached from `BattleUtils::setStatusBuff` 0x1b40a40. It `IntToString`s its value argument and calls the
     * string form with `runResistChecks` **1** -- a constant on that path (0x1b85494), never the caller's bool.
     */
    BattleUnitBuff* setInts(int buffId,
                            int type,
                            int value,
                            int restTurn,
                            int dispIconTimer,
                            int line,
                            bool runResistChecks,
                            int actorSlot);

    /**
     * `updateActiveList()` 0x1b846f4 -- rebuild ACTIVE from ALL. The five steps, in order: snapshot+clear;
     * prune disabled buffs out of ALL; per id (via `getList`) drop type-7 members and append the max-evaluation
     * winners; add every type-7 buff of ALL that is not already active; notify the newly-deactivated.
     */
    void updateActiveList();

    /**
     * `update()` 0x1b845c4 -- the client's per-frame list upkeep, and the reason ACTIVE can be STALE: several
     * removals only set the `+0x40` byte. Three separate rebuild conditions, in the client's order:
     * ALL non-empty while ACTIVE is empty; ALL empty -> clear ACTIVE; `+0x40` set -> rebuild; then clear `+0x40`.
     */
    void update();

    // `decTurn()` 0x1b85abc -- expiry over **ALL** (a dormant buffer still ages): `decRestTurn(1)`, drop those at
    // `getRestTurn() == 0`, set the `+0x40` stale byte (no rebuild here; the next `update()`). Timing:
    // `checkTurn` 0x1b0a7d8 -> `exitTurn` once per turn, ACTING party only (0x1b0a950) -> `decStateTurn` 0x1bb02a8.
    void decTurn();

    // ---- The removal API --------------------------------------------------------------------------------
    // `removeById(int)` 0x1b88490 -- matches `getBuffID() == id`, removes them from ALL, then **REBUILDS** (a direct
    // `b updateActiveList`; the `+0x40` byte is not its instrument); the deactivated are notified in the rebuild.
    int removeById(int id);
    /**
     * `removeByType(int, BattleUnit*)` 0x1b88520 -- matches `getType() == type` **AND** `getActUnit() == unit`
     * (`ldr x8,[x8,#0x80]` / `blr` / `cmp`), and then **only sets the `+0x40` STALE byte** -- the rebuild is
     * deferred to `update()`.
     */
    int removeByType(int type, int actorSlot);
    /** `removeByDead()` 0x1b888c4 -- `remove(mode 0, b1 0, b2 1, b3 1, b4 0, count 0)`: system buffs ARE
     *  removable here (b2), and so are type 6 (b3) and type 7 (b4); count 0 means every match. */
    int removeByDead();
    // `remove(int mode, bool b1..b4, int count)` 0x1b88700 -- the shared remove: walks ALL, keeps what `canRemove`
    // accepts, calls `BattleUnit::onBuffRemove` per PICK (0x1b88834), removes and rebuilds. `count > 0` picks that
    // many AT RANDOM (`getRandom`, `min(count, matches)`) -- not modelled here (no recorded entry point passes it).
    int remove(int mode, bool b1, bool b2, bool b3, bool b4, int count);
    /** `canRemove(BattleUnitBuff*, mode, b1..b4)` 0x1b88c24, read whole: a system buff is refused unless b2, a
     *  type-6 buff unless b3, a type-7 buff unless b4; mode 1 refuses a down-buff, mode 2 an up-buff or ids
     *  0xd7/0x38; b1 additionally requires the (NOT READ) `isRemoveByDispel` and `id != 0xcb`. */
    bool canRemove(const BattleUnitBuff& b, int mode, bool b1, bool b2, bool b3, bool b4) const;

    // ---- The lists ------------------------------------------------------------------------------------
    const std::vector<BattleUnitBuff*>& all() const { return _all; }
    const std::vector<BattleUnitBuff*>& active() const { return _active; }
    bool stale() const { return _stale; }
    /** The client's `getActiveList()` 0x1b85ab4 -- the list every reader uses. */
    std::vector<BattleUnitBuff*> activeByType(int type) const;
    bool contains(const BattleUnitBuff* b) const;

    // ---- The resist gate (0x1b84e08-0x1b84f90) -----------------------------------------------------------
    // Family from the 42-byte table at 0x2f41bf1 (base 0x1b84e30, index `id - 5`): **5/43 -> 0 · 6/44 -> 1 ·
    // 7/45 -> 2 · 8+10/46 -> 3**, nothing else resistable (-1); the `id | 2 == 0xa` re-check sits in the 7/45 arm.
    static int resistFamily(int buffId);

    // `getDebuffResistPer(id)` = `getParam(0)` summed over ACTIVE buffs carrying `id`. The client calls it with
    // `index + 95` from 0x1bb7e7c (`add w1,w20,#0x5f`), which ADDS two terms this host lacks (`DebuffResists` CSV
    // via `CommonUtils::splitInt`; `BattleUnitPassive::getDebuffResist`) -- ours is the buff term alone.
    int debuffResistPer(int family) const;

    // `BattleUnitBuffList::getElemResist` 0x1b86d3c: four passes over the active list (buff ids
    // elem+22/+30/+5015/+5023), each float-summing `getParam(0)` with a truncation between passes.
    float elemResist(int elem) const;
    // `getCounteractUnitStatusResist` 0x1b87354: the target is `convBuffResistDown(status)` 0x1b733c0
    // (status 2..9 -> status+221, else 222); any active buff with that id zeroes the status total.
    bool counteractUnitStatusResist(int statusId) const;

    /**
     * `BattleUnit::judgePercent(int)` 0x1bab5cc, read whole: `getRandom(1,100) <= per`, drawn from the unit's
     * own RNG (`[unit+0xe58]`). The host draws from the shared damage RNG so one seed knob (`PROBE_DMG_SEED`)
     * reproduces a run; the client's per-unit stream is not reproducible and is not attempted.
     */
    bool judgePercent(int per) const;

    // ---- The aggregation (per-id, in the client's own pass order) -----------------------------------------
    // Each reads ACTIVE, only ADDS `getParam(0)` (the LIST's getters, not the damage formula's sources); the four
    // stat pairs run FIVE passes (up/down x type != 7 / == 7, then 5012), `fcvtzs`-truncated between = an int sum.
    int atkUpPer() const;   // ids 1 and 5 (+ 5012)
    int defUpPer() const;   // ids 2 and 6 (+ 5013)
    int intlUpPer() const;  // ids 3 and 7 (+ 5014)
    int mndUpPer() const;   // ids 4 and 8 (+ 5015)

    // The flat siblings -- four 156-byte functions differing ONLY in their id constant (39/40/41/42, a different
    // family from the percents), each `getParam(0)` over ACTIVE as `fcvtzs x0` (int64), added FLAT right after the
    // percent step in the same total: `getTotalUnitAtk` 0x1bd508c (`add x22,x0,x22`), the same for the other three.
    long long atkUp() const;   // id 39
    long long defUp() const;   // id 40
    long long intlUp() const;  // id 41
    long long mndUp() const;   // id 42
    int hpUpPer() const;       // id 49  -- its percent lands on `getMaxHp()`
    long long hpUp() const;    // id 50  -- the flat, added after the percent
    int mpUpPer() const;       // id 51  -- on `getMaxMp()`
    long long mpUp() const;    // id 52

    // The element terms -- the two halves the damage formula's element slots need.
    /** `getAddElements` 0x1b890e4 -- the client's own comma-joined "0"/"1" flag CSV over ids **86+e** (e = 1..8). */
    std::string addElementsCsv() const;
    /** ... and the same thing as the flagged element indices, which is the domain the resist getters use. */
    std::vector<int> addElements() const;
    // The coefficient family's buff half, token-gated: **219** (`getCoefficientUp` 0x1bf86f0, OR), **384**
    // (`getLBCoefficientUp` 0x1bf8a9c, OR), **5010**/**5011** (AND). Value `getParam(3)`; token lists = the buff's
    // own params 0..2 on '#' (after the `&`->`#` rewrite). The element family is NOT gated (id + `getParam(0)`).
    int coefficientUpGated(int id,
                           bool moraleForm,
                           int skillId,
                           int processType,
                           int attackType,
                           bool isLb,
                           bool b2,
                           bool attackTypeKnown) const;
    // The element coefficient's buff third (`getElementSkillDmgUp` 0x1b8af94 / `Down` 0x1b8b0d8 / `MagicUp`
    // 0x1b8b184 / `MagicDown` 0x1b8b2c8): `slot+0x117` (279) <=1000 plus `slot+0x13a8` (5032) unclamped, `slot+0x11f`
    // (287) <=300, `slot+0x127` (295) <=1000 plus `slot+0x13b0` (5040), `slot+0x12f` (303) <=300; slot is 0-based.
    int elementSkillDmgUpPer(int slot) const;
    int elementSkillDmgDownPer(int slot) const;
    int elementMagicDmgUpPer(int slot) const;
    int elementMagicDmgDownPer(int slot) const;
    // The four element-resist getters, each read whole: `getParam(0)` over ACTIVE buffs carrying ONE id -- skill
    // up = e + 311, skill down = e + 319, magic up = e + 327, magic down = e + 335 (the `add w23,w1` immediates
    // `#0x137`, `#0x13f`, `#0x147`, `#0x14f` at 0x1b8b3a8, 0x1b8b510, 0x1b8b5bc, 0x1b8b668).
    int elementSkillResistUp(int e) const;
    int elementSkillResistDown(int e) const;
    int elementMagicResistUp(int e) const;
    int elementMagicResistDown(int e) const;

    // `getLbDamageUpPer` 0x1b28df8's BUFF term: `getParam(0)` over ACTIVE id **0xdd (221)**, capped by
    // `RateUpLimitUtil::limitLbDmgUpBuff` (rule unread -- the host does not cap, and says so). NOT modelled: the
    // PASSIVE term (`getTotalParam(0x44,0,-1)`, `limitLbDmgUpPassive`) and the field area's `getLbDmgUpPer`.
    int lbDamageUpPer() const;

    // `getEquipDamageUp(int cat)` 0x1b8b6e0 / `getEquipDamageDown(int cat)` 0x1b8b814 -- the formula's
    // `equipDamageChangePer` halves (slot 0xce0, 0x1c14990): UP sums `getParam(0)` over **cat + 344** and
    // **cat + 5047** (each [0,300]), DOWN over **cat + 360** ([-300,0]); `cat` = the weapon's EquipmentTypeId.
    int equipDamageUp(int cat) const;
    int equipDamageDown(int cat) const;
    float mdefUpPer() const;  // ids 9 and 10, summed as float and returned as float (no conversion)
    int dmgUpPer() const;     // id 62
    int lbGageUpPer() const;  // id 47, then clamped to [0,300] by the client's own csel/bic pair

    // ---- The run's evidence ---------------------------------------------------------------------------
    /** `BattleUnitBuffList::removeAll` -- the wave boundary's clear (`BattleUnit::exitBattle` 0x1ba94cc); no notify. */
    void removeAll()
    {
        _owned.clear();
        _all.clear();
        _active.clear();
        _stale = false;
    }

    /** One line: how many in ALL, how many active, and each active buff. `why` names the call site. */
    void dump(const char* why) const;

private:
    std::vector<std::unique_ptr<BattleUnitBuff>> _owned;  // ALL's storage (the client's Ref owns them)
    std::vector<BattleUnitBuff*> _all;                    // the client's +0x28, append-only, in insert order
    std::vector<BattleUnitBuff*> _active;                 // the client's +0x30, the derived working set
    bool _stale             = false;                      // the client's +0x40
    BattleUnitState* _owner = nullptr;                    // the client's +0x38
};

// `getTotalUnitAtk` 0x1bd4e34: `getAtkUpPer` 0x1bd4ed8 joins the revise/leader/field/morale/N-gauge percents,
// `calcPercent` 0x1bd5078 truncates ONCE (`fcvtzs` 0x1bd5084) BEFORE the flat `getAtkUp` 0x1bd508c (the orders
// differ by a unit). Equipment is NOT in `total`; `badStatePer` is disease's -10 (`isBadState(7)`).
long long statTotalWithBuffs(long long total,
                             long long base,
                             float buffPer,
                             long long buffFlat,
                             long long reviseAdd,
                             long long equip   = 0,
                             float equipPer    = 0.0f,
                             float equipPer2   = 0.0f,
                             float badStatePer = 0.0f);

// The resist ladders, in the client's term order: `getTotalElementResist` 0x1bd64ac (no clamp; the
// TFA gambit tail is unported -- no host state), `getTotalStatusResist` 0x1bd2a64 (clamps split
// around the counteract zero), `getTotalStatusResistDeath` 0x1bd6a10 (capped at 100).
int totalElementResist(const BattleUnitState& u,
                       const BattleUnitBuffList& buffs,
                       const std::vector<EquipForPassive>& equip,
                       int elem);
int totalStatusResist(const BattleUnitState& u, const BattleUnitBuffList& buffs, int statusId);
int totalStatusResistDeath(const BattleUnitState& u);

// The element terms the two composition functions consume -- the exact per-SLOT values the client's getters
// return; the walk stays in the lists and `damage_oracle.py`'s `ELEM_GETTERS` stubs the same values, so the
// cores below get execution parity. `slot` is 0-based (`mov w1,w21`, e.g. 0x1c1482c) -- NOT the element number.
struct ElementBuffTerms
{
    int skillUp[8]   = {};
    int skillDown[8] = {};
    int magicUp[8]   = {};
    int magicDown[8] = {};
};

struct ElementPassiveTerms
{
    int skillUp[8]   = {};
    int skillDown[8] = {};
    int magicUp[8]   = {};
    int magicDown[8] = {};
};

/** The compositions themselves, over the terms above and the attacker's nonzero mask SLOTS (0-based).
 *  A type whose value is not 1/2/3 adds nothing but still counts toward the element divisor. */
int elementCoefficientPerSlots(const std::vector<int>& attackerSlots,
                               int attackType,
                               const ElementPassiveTerms& passives,
                               const ElementBuffTerms& buffs);
int elementResistPerSlots(const std::vector<int>& attackerSlots, int attackType, const ElementBuffTerms& target);

// `getElementResistCoefficient` 0x1c146f0 -- the formula's `elementResistPer` slot: per element of the
// ATTACKER's mask, `d = up - down` by type. The value is a SIGNED percent and a resistance is NEGATIVE -- what
// makes `d *= 1 + per/100` reduce damage. NOT modelled: `calcDamageResist` (from `setDamage`) and +0x15f0.
int elementResistPer(const std::vector<int>& attackerElements, int attackType, const BattleUnitBuffList& target);

// `getTotalCriticalPer` 0x1bc6b14: `min(70, actionStatus->getReviseCritical() +
// BattleUnitPassive::getCriticalUpPer() + 10.0f)` -- the cap is 0x428c0000 = 70.0f, NOT 100 -- on the base
// `10 - calcPercent(10, baseResist)` (crit/resist getters are stubs); FLOAT out (0x1bc3d90); no TFA branch.
class BattleUnitPassiveList;  // BattlePassives.h (forward-declared there too, earlier for some readers)
float criticalChancePer(const BattleUnitPassiveList& passives, float reviseCritical);

// The coefficient family's composition (`damage_oracle.py --mode coefup|lbcoefup|coefupmorale|lbcoefupmorale`):
// 0x1bf86f0 `getCoefficientUp` (buff 219 + passive 73), 0x1bf8a9c `getLBCoefficientUp` (384), 0x1bf8d10 /
// 0x1bf8f98 the morale pair (5010/5011, AND). `+0x330` decides whether it runs (plain: != 0 and != 6; LB: == 6).
enum class CoefficientUpKind
{
    Or,        // `getCoefficientUp` -- passive 73 + buff 219
    Lb,        // `getLBCoefficientUp` -- buff 384
    Morale,    // `getCoefficientUpByMorale` -- buff 5010
    LbMorale,  // `getLBCoefficientUpByMorale` -- buff 5011
};

int coefficientUpPer(const BattleUnitPassiveList& passives,
                     const BattleUnitBuffList& buffs,
                     CoefficientUpKind kind,
                     int field330,
                     bool isLb,
                     bool b2,
                     int skillId,
                     int processType,
                     int attackType,
                     bool attackTypeKnown);

// `checkEnableCoefficientUp` 0x1b45aac (OR) / `...Morale` 0x1b45f58 (AND) over three pre-split lists
// (passives `&` 0x309cc46, buffs `#` 0x2f3855a, after `strReplace` 0x1b9e428-0x1b9e460): OR takes any hit, else
// all `"0"`, `b2` short-circuiting; AND needs every list. `attackTypeKnown = false` skips / refuses `L1`.
bool coeffGateMatches(const std::vector<std::string>& l0,
                      const std::vector<std::string>& l1,
                      const std::vector<std::string>& l2,
                      int skillId,
                      int attackType,
                      int processType,
                      bool isLb,
                      bool b2,
                      bool attackTypeKnown,
                      bool moraleForm);

class BattleUnitPassiveList;

// `getElementDamageCoefficient` 0x1c2f7dc (`MonsterUnit::` twin 0x1b6c0ec): type 3 adds max(s,0) + max(m,0) and
// **iff s > 0 AND m > 0** halves the RUNNING TOTAL (0x1c2f9c8, 0x1c2f9e0-0x1c2f9f0). The resist twin:
// `s = down - up`, halves when **s != 0 && m != 0** (0x1c148b4-0x1c148c8).
int elementCoefficientPer(const std::vector<int>& attackerElements,
                          int attackType,
                          const BattleUnitBuffList& buffs,
                          const BattleUnitPassiveList& passives);

/** The adapters' own step: build the terms from the lists at the mask's slots. The coefficient's buff
 *  family is the DAMAGE one; the resist twin's is the RESIST one. (The differential's corpus mirrors this
 *  layer as per-slot values -- the cores, not these adapters, are what it compares.) */
ElementBuffTerms elementDamageBuffTermsAt(const BattleUnitBuffList& list, const std::vector<int>& attackerElements);
ElementBuffTerms elementResistBuffTermsAt(const BattleUnitBuffList& list, const std::vector<int>& attackerElements);
ElementPassiveTerms elementPassiveTermsAt(const BattleUnitPassiveList& list, const std::vector<int>& attackerElements);

// pt=3 arm: `setStatusBuff` 0x1b40a40, four `procCommand` sites (0x1b91a2c/0x1b91a7c/0x1b91acc/0x1b91b1c): ids
// 1..4, SIGN-DRIVEN (0x1b40a5c-0x1b40aa8) -- 0 = none, > 0 = i, <= 0 = i + 4 (resistable); overdrive +999;
// `runResistChecks` = CONSTANT 1 (0x1b85494); `setRestTurn`/`setDispIconTimer` 0x1b8505c/0x1b85070.
int applyStatusTokens(BattleUnitBuffList& list,
                      const std::vector<std::string>& tokens,
                      int type,
                      bool overdriveAction,
                      int actorSlot);
