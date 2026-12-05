// BattleCounter.h -- the client's counter-attack queue: `CounterAttackData` (the type behind vtable 0x367c640,
// 0x58 bytes), the element `BattleUnit+0x1088` holds, and its two writers -- the decision slice of
// `BattleUnit::setDamage` 0x1bac520-0x1bac93c and the append that slice ends with at 0x1bac908. The queue is what
// makes the mechanic stateful: `checkCounterAttack` 0x1bb49c8 answers from its count (0x1bb49dc-0x1bb49ec), so an
// entry is one COMMITTED counter, not a flag -- and the queue holds SEVERAL at once (measured live: two counters,
// one unit, one fight), which is why the consumption side removes one entry and not the array.

#pragma once

struct BattlePassiveParam;
struct BattleUnitState;
struct BattleState;

namespace battleCounter
{

// The element, read from the class's own accessors 0x1c16d78-0x1c16e18 and from its factory
// `BattleUnit::getCounterAttackData` 0x1bcf6c8 (`mov w0,#0x58` -> `operator new`). `+0x00` is the client's `Ref`
// vptr and `+0x08` its reference count; the host carries the DATA, not the object or its vtable.
struct CounterAttackData
{
    // The two units: `+0x28` `get/setCounterUnit` (slots 2/3) and `+0x30` `get/setTargetUnit` (slots 4/5). Kept as
    // (side, slot) rather than a pointer because a unit lives inside `std::vector<BattleUnitState>`, so a pointer
    // into it would dangle on the next grow.
    bool counterEnemy    = false;
    int counterSlot      = -1;
    bool targetEnemy     = false;
    int targetSlot       = -1;
    int coefficient      = 0;      // `+0x38` slots 6/7 -- the counter's damage scale
    int monsterSkillId   = 0;      // `+0x3c` slots 8/9 -- the enemy-skill row
    int per              = 0;      // `+0x40` slots 10/11 -- the chance the roll at 0x1bac88c compares with
    int actType          = 0;      // `+0x44` slots 12/13 -- 2 magic / 3 ability / 4 monster skill (0x1bb4b9c)
    int skillId          = 0;      // `+0x48` slots 14/15 -- also the cap map's key when there is no party flag
    int refStatus        = 1;      // `+0x4c` slots 16/17 -- 1 at construction: 0x1bcf704 stores `0x100000000` at +0x48
    bool partyCounterFlg = false;  // `+0x50` slots 18/19 -- true keys the cap map as -2 (0x1bcfd50)
    int maxActCnt        = 0;      // `+0x54` slots 20/21 -- the per-key counter cap the filter compares with
};

// @re[0x1bcf6c8] BattleUnit::getCounterAttackData
// Read whole: `new` an entry, then a jump table over `getProcID() - 0xc` (table 0x2f4294c). Six arms fill fields --
// 12/41, 39/40, 49/50 -- and every OTHER proc id falls to 0x1bcf870, which returns the ctor's zeroes rather than null.
CounterAttackData entryFromPassive(const BattlePassiveParam& p);

// The `DamageData::getCategory()` domain as a type: the effect record's own `type` is a different domain and
// cannot be passed where a category belongs (that swap is what made every physical hit read as magical).
enum class DamageCategory
{
    Physical = 1,
    Magic    = 2,
    Both     = 3,
    Other    = 4,
};

// @re[0x1bac520] BattleUnit::setDamage
// The counter slice: guards, the TARGET's passives for the hit's kind, `canBe*`, the cap, the roll. The category is
// a typed ARGUMENT here rather than a getter call inside, which is a named divergence and a shape waiver.
void noteDamageLanded(BattleState& state,
                      BattleUnitState& actUnit,     // the client's x1, printed as ' act_unit=' at 0x1babacc
                      BattleUnitState& targetUnit,  // its x2, ' target_unit=' -- and the queue's owner at `+0x1088`
                      long long damage,             // stands for `DamageParam::getDamage()`, guard 0x1bac530
                      DamageCategory category,      // the client's first argument; 9 is refused at 0x1bac560
                      bool isReserve);              // its sixth, the trace's `is_reserve`, 0x1bac54c

// @re[0x1bac8f4] BattleUnit::setDamage
// The committed tail: appends an entry to the COUNTERING unit's `+0x1088`, parks it in 0x13 (whose exit is the 0x14
// `update`'s tail calls `checkCounterAttack` from); its entry filter and `incCounterActCnt` 0x1bcfd24 are unported.
void appendPendingCounter(BattleUnitState& counterUnit,
                          BattleUnitState& targetUnit,
                          CounterAttackData entry,
                          BattleState& state);

}  // namespace battleCounter
