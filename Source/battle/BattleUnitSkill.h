// BattleUnitSkill -- the client's per-invocation SKILL INSTANCE: the object `checkCounterAttack`'s raise builds
// (0x1bb4ca0 `operator new(0x270)` + the ctor 0x1b6e2b4), fills from the resolved row through
// `BattleUtils::setSkillParams` 0x1b3e358, and stores twice -- appended to the unit's `+0x620` list and pointed at
// by `+0x358`. Three bodies are ported here and one column reader; the struct's fields are the class's own
// getter/setter pairs (vtable 0x3926740), named by accessor with the client's byte offset beside them.

#pragma once

#include "ClientData.h"  // SkillEffectRow -- the one record type all three counter dictionaries answer

#include <string>
#include <vector>

struct BattleUnitState;

namespace battleSkill
{

// `BattleUnitSkill` (vtable 0x3926740; the caller allocates 0x270 B). The two non-zero defaults are the ctor's own
// stores, not choices: `stp wzr,w8=1,[x19,#0x3c]` at 0x1b6e3a8 makes the level 1 and `str w8=4,[x19,#0x13c]` at
// 0x1b6e3a0 the move type 4; every other field is zeroed there.
struct BattleUnitSkill
{
    // The eight `std::string` fields, 0x18 B apart at +0x58, in the order their accessors sit in the vtable.
    std::string processId;       // +0x58  setProcessID 0x1b6f67c, getProcessID
    std::string processParam;    // +0x70  setProcessParam 0x1b6f6c0, getProcessParam 0x1b6f6b4
    std::string targetType;      // +0x88  setTargetType 0x1b6f884 -- the row's `a4hXTIm0` (MST `getTarget()`)
    std::string targetRange;     // +0xa0  setTargetRange 0x1b6f97c -- MST `getTargetRange()`, a column we lack
    std::string effectFrame;     // +0xb8  setEffectFrame 0x1b6f40c, getEffectFrame 0x1b6f400
    std::string damageFrame;     // +0xd0  setDamageFrame 0x1b6f5f8, getDamageFrame 0x1b6f5ec
    std::string startFrame;      // +0xe8  setStartFrame 0x1b6fa88 -- MST `getProcessFrame()`, a column we lack
    std::string name;            // +0x100 getDescription 0x1b6f81c reads it; the row's `getName()` lands here
    std::string elemsCsv;        // +0x140 setElemsCsv 0x1b71134 (MST `getElemAtkCsv` = `Jn6BbR2P`)
    std::string spFunctionInfo;  // +0x180 setSpFunctionInfo 0x1b71208 (MST `getSpFunctionInfo` 0x1363050)

    // The scalars, by accessor. A missing offset is a field whose getter/setter body was not read -- the NAME is the
    // vtable's, so nothing here is a guess about what it means.
    long long skillId       = 0;      // +0x24  setSkillID 0x1b6f370, getSkillID 0x1b6f368 (`ldr w0,[x0,#0x24]`)
    long long useMp         = 0;      // +0x130 setUseMp 0x1b71100 (`str x1,[x0,#0x130]`), a 64-bit cost
    int useSummonPoint      = 0;      // setUseSummonPoint 0x1b71110
    int useLbPoint          = 0;      // setUseLbPoint 0x1b70dfc, called with the BattleUnit* beside the int
    int moveType            = 4;      // +0x13c
    int executeType         = 0;      // +0x158
    int targetFilterType    = 0;      // +0x15c
    int targetFilterParam   = 0;      // +0x160
    int attackType          = 0;      // +0x164 setAttackType 0x1b711a4 -- the damage gate's `L1` input
    int learningId          = 0;      // +0x168
    int skillKind           = 0;      // +0x16c
    int magicType           = 0;      // +0x170 setMagicType 0x1b711d4 -- `MagicMst+0x1bc`, the counter's level arg
    int motionType          = 0;      // +0x174
    int itemId              = 0;      // +0x178
    int skillLevel          = 1;      // +0x40  setSkillLevel 0x1b6fc54, getSkillLevel 0x1b6fc5c
    int skillType           = 0;      // +0x198 setSkillType 0x1b71248 (MST `getSkillType` = `yjY4GK3X`)
    int playerEffectPlayCnt = 0;      // +0x19c
    int enemyEffectPlayCnt  = 0;      // +0x1a0
    bool limitBurstFlg      = false;  // +0x1a4 (a byte)
    bool autoActionFlg      = false;  // setAutoActionFlg(bool)
    bool magicFlg           = false;  // setMagicFlg(bool)
    bool avoidDisable       = false;  // setAvoidDisable(bool), whose argument the row's value is masked to `& 1`
    int firstSkillId        = 0;      // setFirstSkillId 0x1b712e0
    int skillIndex          = 0;      // setSkillIndex 0x1b712f0

    // The seven `@`-split phase lists `createParams` 0x1b6eca0 builds, 0x18 B apart at +0x1c8. Each is a
    // `std::vector<std::string>` in the client; the pairing below is the parse call's own store target.
    std::vector<std::string> processIdPhases;     // +0x1c8 <- processId
    std::vector<std::string> processParamPhases;  // +0x1e0 <- processParam
    std::vector<std::string> effectFramePhases;   // +0x1f8 <- effectFrame
    std::vector<std::string> damageFramePhases;   // +0x210 <- damageFrame
    std::vector<std::string> targetTypePhases;    // +0x228 <- targetType
    std::vector<std::string> targetRangePhases;   // +0x240 <- targetRange
    std::vector<std::string> startFramePhases;    // +0x258 <- startFrame

    // @re[0x1b6e2b4] BattleUnitSkill::BattleUnitSkill
    // `Ref::Ref()` (0x1b6e2d8), the vptr (0x1b6e30c), ~90 zero or short stores over +0x24..+0x268, ten empty
    // string assigns: the defaults above are the port, the two containers (+0x1b8, +0x1c0) are left out.
    BattleUnitSkill() = default;

    // @re[0x1b6fc54] BattleUnitSkill::setSkillLevel
    // `str w1,[x0,#0x40] ; ret` -- the whole body, two instructions.
    void setSkillLevel(int level) { skillLevel = level; }

    // @re[0x1b711d4] BattleUnitSkill::setMagicType
    // `str w1,[x0,#0x170] ; ret`. Slot +0xb8, which is what 0x1bb4cd4 calls with `MagicMst+0x1bc`.
    void setMagicType(int type) { magicType = type; }
};

// @re[0x1b3e358] BattleUtils::setSkillParams
// The row's values copied onto the instance in the client's own order (each block cites its call sites), then
// `createParams` and the MP/LB tail, whose `unit` argument is its only reader. An unanswerable getter reports.
void setSkillParams(BattleUnitSkill& dst, const SkillEffectRow& row, const BattleUnitState* unit);

// @re[0x1b6eca0] BattleUnitSkill::createParams
// Seven `CommonUtils::parseList(field, "@")` calls replacing the seven phase lists; separator literal 0x2f39e85.
void createParams(BattleUnitSkill& skill);

// `MagicMst`'s magic type at `+0x1bc`, token `6X0fxsdw` -- the argument 0x1bb4cc8 loads for slot +0xb8. Read from
// the pack's `F_MAGIC_MST` row because no host record carries it; `found` says whether the row AND the column were
// there, so the caller reports a miss instead of passing a 0.
int magicTypeColumn(long long magicId, bool* found);

}  // namespace battleSkill
