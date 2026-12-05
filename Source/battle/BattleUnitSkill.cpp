// BattleUnitSkill.cpp -- the bodies BattleUnitSkill.h declares, each line paired with the instruction it came from.
// `setSkillParams` 0x1b3e358 is 341 instructions ending at 0x1b3e8ac and its cached C carries the tool's overrun
// warning (a label at 0x1b3e9c0), so the copy sequence below is read from the disassembly, where every source
// getter is a named `blr` through the row's own vtable slot. `createParams` 0x1b6eca0 and the ctor 0x1b6e2b4
// decompiled clean.

#include "BattleUnitSkill.h"

#include "BattleUnitTick.h"  // `unitTick::reportUnported`: the one `battle.unported` emitter, so a miss is one shape

#include "HostData.h"              // `envStr` / `jsonStr` -- the pack's own column readers
#include "res/ResourceProvider.h"  // `res::path`: a logical path resolved through the packs
#include "core/Log.h"

#include <cstdlib>
#include <map>
#include <sstream>
#include <string>

using namespace ax;  // the extracted readers name engine types unqualified

namespace battleSkill
{

void setSkillParams(BattleUnitSkill& dst, const SkillEffectRow& row, const BattleUnitState* unit)
{
    // 0x1b3e398-0x1b3e3b0: slot +0x50 `getName()` -> `setSkillName` 0x137c560, and `getSkillId()` 0x137b900 ->
    // `setSkillID` 0x1b6f370. The two values copied here are the record's own, read whole.
    dst.name    = row.name;
    dst.skillId = row.id;

    // 0x1b3e3e4-0x1b3e434: slot +0xb0 `getTargetRange()` -> `setTargetRange`, then slot +0xa0 `getTarget()` ->
    // `setTargetType`. The record carries the target column (`a4hXTIm0`, MST +0x70) and no range column.
    unitTick::reportUnported("SkillMstBase::getTargetRange", "0x1b3e3e4");
    dst.targetType = row.targetCodes;

    // 0x1b3e454-0x1b3e4a4: slots +0xd0 `getProcessType()` and +0xf0 `getProcessParam()` -- the two strings the
    // record keeps VERBATIM (`2kq0BpnD`, `Ha9G5sCS`) because `createParams` splits them per phase.
    dst.processId    = row.processTypeRaw;
    dst.processParam = row.paramCsv;

    // 0x1b3e4c4-0x1b3e514: slot +0xe0 `getProcessFrame()` -> `setStartFrame`, which no host column feeds, then slots
    // +0x110 `getDamageFrame()` and +0x100 `getEffectFrame()` -- `a9DvZ70c` and `5A8SmwyC`, carried whole.
    unitTick::reportUnported("SkillMstBase::getProcessFrame", "0x1b3e4c4");
    dst.damageFrame = row.damageRaw;
    dst.effectFrame = row.raw;

    // 0x1b3e564-0x1b3e5cc: `getSummonPointUse()` 0x130c6f0 -> slot +0x28, slot +0x168 `getMoveType()` -> slot +0x38,
    // slot +0x178 `getElemAtkCsv()` -> slot +0x48. Only the element CSV is in the record (`Jn6BbR2P`).
    unitTick::reportUnported("SkillMstBase::getSummonPointUse", "0x1b3e564");
    unitTick::reportUnported("SkillMstBase::getMoveType", "0x1b3e57c");
    dst.elemsCsv = row.elementCsv;

    // 0x1b3e5e0-0x1b3e644: slots +0x138 `getExecuteType()`, +0x148 `getAttackType()` and +0x80 `getSkillKind()` ->
    // slots +0x58, +0x88 and +0xa8. `attackType` is the one the damage gate's `L1` reads back (`Isb1GDe2`).
    unitTick::reportUnported("SkillMstBase::getExecuteType", "0x1b3e5e0");
    dst.attackType = row.attackType;
    unitTick::reportUnported("SkillMstBase::getSkillKind", "0x1b3e628");

    // 0x1b3e64c-0x1b3e6ec: `getSpFunctionInfo()` 0x1363050 -> slot +0xe8, slot +0x70 `getSkillType()` -> slot +0xf8,
    // slot +0x188 `getMotioinType()` -> slot +0xc8, and slot +0x198 `getAvoidDisable()` masked `& 1` -> slot +0x158.
    unitTick::reportUnported("SkillMstBase::getSpFunctionInfo", "0x1b3e64c");
    dst.skillType = row.skillType;
    unitTick::reportUnported("SkillMstBase::getMotioinType", "0x1b3e6a8");
    unitTick::reportUnported("SkillMstBase::getAvoidDisable", "0x1b3e6cc");

    // 0x1b3e6f0-0x1b3e70c: slot +0x20 `getFirstSkillId()` -> slot +0x178, then 0x1b3e714 `createParams()`.
    unitTick::reportUnported("SkillMstBase::getFirstSkillId", "0x1b3e6f0");
    createParams(dst);

    // 0x1b3e71c-0x1b3e7ac: `useMp` from `SkillMstBase::getMpUse` 0x135c2a0 / its `getMpUse(BattleUnit*)` 0x137c3e0,
    // then `setUseLbPoint(getLbPointUse() 0x13658f0, unit)` 0x1355260 -- the row's MP columns, which no record reads.
    unitTick::reportUnported("SkillMstBase::getMpUse", "0x1b3e748");
    unitTick::reportUnported("SkillMstBase::getLbPointUse", "0x1b3e764");
    // The non-null path also folds the unit's own slot +0xf30 (`BattleUnit::getMp` 0x1b5f858) 24-byte result into
    // the `long` argument at 0x1b3e734-0x1b3e748; that shape is not modelled, and the argument is not used here.
    unitTick::reportUnported("BattleUnit +0xf30 (getMpUse's unit-derived argument)", "0x1b3e730");
    (void)unit;
}

void createParams(BattleUnitSkill& skill)
{
    // 0x1b6ecb4-0x1b6eea0: the seven lists are emptied, then one `CommonUtils::parseList(field, separator)` per
    // field -- separator literal 0x2f39e85, the byte `@`; the pairing below is each call's store target.
    skill.processIdPhases    = clientdata::splitNonEmpty(skill.processId, '@');
    skill.processParamPhases = clientdata::splitNonEmpty(skill.processParam, '@');
    skill.effectFramePhases  = clientdata::splitNonEmpty(skill.effectFrame, '@');
    skill.damageFramePhases  = clientdata::splitNonEmpty(skill.damageFrame, '@');
    skill.targetTypePhases   = clientdata::splitNonEmpty(skill.targetType, '@');
    skill.targetRangePhases  = clientdata::splitNonEmpty(skill.targetRange, '@');
    skill.startFramePhases   = clientdata::splitNonEmpty(skill.startFrame, '@');
}

int magicTypeColumn(long long magicId, bool* found)
{
    if (found)
        *found = false;
    // Read ONCE for the process: `F_MAGIC_MST` is 491 rows of 36 columns and a fight may raise several counters.
    // The column is `6X0fxsdw` -- the token `MagicMstResponse::readParam` converts into `MagicMst+0x1bc`.
    static const std::map<long long, int> table = [] {
        std::map<long long, int> out;
        const std::string dir  = envStr("PROBE_MST_DIR", "mst_decoded");
        const std::string path = res::path(dir + "/F_MAGIC_MST.ndjson");
        std::istringstream in(FileUtils::getInstance()->getStringFromFile(path));
        std::string line;
        while (std::getline(in, line))
        {
            bool haveId            = false;
            bool haveType          = false;
            const std::string id   = jsonStr(line, "QV1HE7Wq", &haveId);
            const std::string type = jsonStr(line, "6X0fxsdw", &haveType);
            if (!haveId || !haveType || id.empty())
                continue;
            out[std::strtoll(id.c_str(), nullptr, 10)] = std::atoi(type.c_str());
        }
        return out;
    }();
    const auto it = table.find(magicId);
    if (it == table.end())
        return 0;
    if (found)
        *found = true;
    return it->second;
}

}  // namespace battleSkill
