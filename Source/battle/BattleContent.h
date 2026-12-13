// BattleContent -- WHAT battle the host is showing: the client's own composition chain as data
// (`MissionPhaseMst.BattleGroupID` -> `BattleGroupMst` -> `MonsterMst` -> `MonsterPartsMst`). It loads
// `tools/host/battle_content/*.tsv` (emitted by `tools/battle_content_extract.py` from the JP oracle), resolves
// (mission, phase) to an enemy list and hands it to `BattleState`, which builds units and never touches a table.
// Rules kept: `6uIYE15X` is a LOTTERY id (rolled here, `PROBE_BATTLE_SEED`); weight-0 rows never drawn; `WJdBp9f0 == 0`
// skipped; every parts row is a separate UNIT.

#pragma once

#include "MainScene.h"  // the Axmol umbrella + the AX_PROBE_LINE selection (the project convention)

#include <string>
#include <vector>

/**
 * The host's battle RNG -- xorshift32, seeded by the caller, in ONE implementation because it has two users: the
 * encounter pool roll (`resolveBattle`, `PROBE_BATTLE_SEED`) and the battle-start queue's chance roll
 * (`BattleStartQueue`, `PROBE_PRETURN_SEED`). The client's own is `CommonUtils::getRandom(min,max)` -- INCLUSIVE.
 */
unsigned xorshift32(unsigned& state);

struct BattlePhaseRow
{
    int mission = 0;       // `qo3PECw6`
    int phase   = 0;       // `6v7y3QcJ`
    int type    = 0;       // `gou39JeI`: 2 = battle, 1 = scene
    std::string targetId;  // `6uIYE15X`: battle -> lottery id (F_BATTLE_LOTTERY_MST.c2gnh6Jd), scene -> scene id
    int bg  = 0;           // `DYTx1Is3` (F_BATTLE_BG_MST)
    int bgm = 0;           // `YS9kfCX7`
    std::string scriptId;  // `V2mCH5UR` (F_BATTLE_SCRIPT_MST) -- carried, not executed
    std::string nameJp;    // `G4L0YIB2`
    // The phase row's own battle fields. They were on the oracle row all along and absent from the tree; the
    // client reads them from the phase object, so a tree without them was a thinner record than the client's.
    int turnLimit    = 0;       // `k6Y8ysMA` (+0xdc) -- `WaveBattleScene::getTurnLimit` 0x2052184; 0 = no limit
    bool unawares    = false;   // `4K8t5dVh` (+0xa4) -- WaveBattleScene only; no mission reader; absent from the oracle
    bool rerunPermit = false;   // `Us0znif6` (+0xd8) -- a STORY phase's gate (0x204ea84), not the battle's
    std::string switchInfo;     // `juA0Z4m7` (+0xa8) -- `isEnablePhase` 0x204d730: every id must be set
    std::string switchNonInfo;  // `1C7GDEv4` (+0xc0) -- every id must be unset
    std::string condInfo;       // `wTMK0x5p` -- `unwaresPer:backAttackPer:escapeFlg:losePermitFlg`, verbatim
    // `T03qgLWA` -> +0x90, the continue-after-a-wipe permit: the phase machine stores `!= 0` at scene+0x8e9 and
    // the base mission battle never reads it back (carried for the result leg).
    bool continuePermit = false;
    // `5LZN8C9I` -> `MissionPhaseMst+0x84` afterEffectType, read only by `progressWaveBattlePhase` 0x204e984.
    // 1 -> +0x8f8 = 0x0101, 2 -> 0x0001, 3 -> 0 (OFF); 0 and 4..8 leave the ctor's 1, so the win anime plays.
    int afterEffect = -1;
};

struct BattlePoolRow
{
    std::string poolId, groupId;
    int weight = 0;  // `ixDq7yJ8`; 0 is never drawn
};

struct BattleGroupRow
{
    std::string groupId;    // `2fY1IomW`
    int order         = 0;  // `Z0EN6jSh`
    int monsterPartId = 0;  // `xqartN26` -- the MonsterPartId (the battle id)
    float x = 0, y = 0;     // `MxLFKZ13`, parsed: the AUTHORED 640x960 top-left field position
    int show       = 1;     // `WJdBp9f0`; 0 = the client skips the slot
    int deadEffect = 0;     // `3t7pZM5V` (boss-defeat animation) -- carried, not consumed
};

struct BattlePartsRow
{
    int monsterPartId = 0;  // `xqartN26`
    int partsNum      = 0;  // `6Yc4RkdM`: 1 = body, 2..N limbs -- one unit each
    int artId         = 0;  // `V9j8wJcC` (F_MONSTER_MST) -- the DICTIONARY art id, a different space
    std::string nameJp;
    int level     = 0;                             // `7wV3QZ80`
    long long hp  = 0;                             // `fh31sk7B`
    int mp        = 0;                             // `PC97pWQj`
    long long atk = 0, def = 0, mag = 0, spr = 0;  // 9NBV1XCS / Pn5w9dfh / 84FJM3PD / T8xMDAZ4
    // The BROKEN form's four bases, when a break row was loaded (`MonsterPartsBreakMst` +0x40/+0x48/+0x50/+0x58;
    // `MonsterUnit::getAtk` 0x1b65f74 chooses this row while `isBreak()`). false = no break row; the host keeps the
    // normal bases and says so. The break row is server-sent, not in the shipped parts table.
    bool hasBreak      = false;
    long long breakAtk = 0, breakDef = 0, breakMag = 0, breakSpr = 0;
    std::string aiId;    // `8a6gAwN9` -- a STRING in the client, not always numeric
    int skillSetId = 0;  // `A5x02C6a` -> BattleSkillSetRow (0 = none)
    // The monster's basic attack: a monster's melee is NOT `F_UNIT_MST` -- its two records live on the same parts row
    // as its stats, under the same tokens every skill table uses (`getEffectFrame` 0x1b65968, `getDamageFrame`
    // 0x1b657cc); the coefficient is the client's attack default (100.0f).
    std::string attackEffectFrame;  // `5A8SmwyC`
    std::string attackDamageFrame;  // `a9DvZ70c`
    // The monster's move data: the tokens are the PLAYER's own (`HostData::unitMoveRow` reads the same two from
    // `F_UNIT_MST`), so one reader covers both. `attackMoveType` 0/4 vetoes the dash (`(type & ~4) == 0`), and a unit
    // without the `move` CGS cannot move either (`existCgs(2)`; the host's `ensureAction("move")` is that gate).
    int attackMoveType = 1;  // `rtw4F6hn` -> setAttackMoveType (+0x118)
    int moveSpeed      = 0;  // `rB70Ls63` -> setMoveSpeed (+0x114) -- carried, not consumed
    std::string moveOffset;  // `LBye01Wi` -> setMoveOffset (+0x1b8), `x:y[,x:y]`
    // `jmKe42Yg` -> `MonsterPartsMst+0x68`, the monster's passive-set key. 0 = none (15,928 of
    // 17,147 rows); a real set resolves through monsterpassivesets.tsv -> monsterpassives.tsv.
    int passiveSetId = 0;
    // `G5HbL0vM` -> `MonsterPartsMst+0x2e8`, the `changeDamageWithCalculationFormula` gate string
    // (`<mode>:<base>,<a>[,<b>]`; only mode 1 acts, b only when dual-wielding). Every row of the only full parts
    // table we hold (JP 11.1.1, 17,147) carries "0" -- the retired "New Damage Formula" era.
    std::string damageFormula;
    // The row's three resist lists. `elemResist` is read by `calcDamageResist`; the other two are carried with
    // no reader yet (the flat-resist block and the bad-state family). Index 0 = element 1.
    std::string elemResist;
    // The action budget, `MonsterPartsMst +0x2d8` / `+0x2d4` (`minActCnt`/`maxActCnt`). Those two columns have no
    // recoverable token, so the values are MEASURED from the client (measured_actcnt.tsv); 0 = unmeasured.
    int actMin = 0;
    int actMax = 0;
    std::string statusResist;
    std::string damageResists;
};

struct BattleBreakRow
{
    int monsterPartId = 0;
    long long atk = 0, def = 0, mag = 0, spr = 0;  // the break row's +0x40/+0x48/+0x50/+0x58
};

struct BattleSkillSetRow
{
    int skillSetId = 0;  // `A5x02C6a`
    std::string nameJp;
    std::vector<int> skills;  // `7qxLC5hP`, the comma list; CARRIED -- executions are the turn engine's
};

/**
 * One enemy BATTLE UNIT: a parts row placed at its group slot (`BattleState` copies these into its own rows). The
 * monster skill id (`7qxLC5hP`) exists in no decoded table -- `F_MONSTER_SKILL_MST` is not in `mst_decoded/` -- so the
 * referenced rows come from the same JP/Memorial oracle as the rest of the fixture (VINTAGE FLAGGED).
 */
struct MonsterSkillRow
{
    bool found   = false;
    long long id = 0;
    std::string nameJp;
    std::string targetCode;  // `a4hXTIm0` -- the same per-phase target token as the other skill tables
    int processType = 0;     // `2kq0BpnD` -- 1 = physical damage (an arm the host implements), 2 = recover, ...
    // The same column VERBATIM: the client stores the CSV and splits it per `@` phase, so `15@95` is two -- and
    // `processType` above is only the first as an int.
    std::string processTypeRaw;
    std::string param;        // `Ha9G5sCS` -- the param CSV; for pt=1 the coefficient is token[6]
    std::string effectFrame;  // `5A8SmwyC` -- the effect record the generic driver plays
    std::string damageFrame;  // `a9DvZ70c` -- the damage schedule
    // `Isb1GDe2` -> `SkillMstBase::getAttackType` (+0x144), the coefficient gate's `L1` input: the gate compares it
    // against a passive's `getStrParam(1)` list, legend 1 = physics, 2 = magic, 3 = BOTH (`getCalcDmgType` 0x1b451b4),
    // and the column is carried VERBATIM (4 is the dominant master value and maps to no damage type).
    int attackType = 0;
    // `Jn6BbR2P` -> `SkillMstBase+0x150`, the same eight 0/1 element fields as the player skills' table -- the enemy's
    // own mask for `getActElemsCsv` 0x1befbf4 (types 1/3 merge it over equipment+buff, others use it ALONE). 5,542 of
    // the table's 17,926 rows carry a nonzero CSV (Megavolt 150040 = `0,0,1,0,0,0,0,0`).
    std::string elementCsv;
    bool haveElementCsv = false;
    // `yjY4GK3X` -> `SkillMstBase::getSkillType` (slot 14, `+0x64`), copied onto the action by
    // `BattleUtils::setSkillParams` 0x1b3e6a4. The kind the fine `before_turn_<family>_<kind>` terms compare.
    int skillType = 0;
};
MonsterSkillRow monsterSkillRow(long long id);

/** The monster passive ASSIGNMENT's two tables (both sliced by the parts' `jmKe42Yg`). */
struct MonsterPassiveSetRow
{
    bool found   = false;
    long long id = 0;  // `jmKe42Yg` -- the parts' own key value
    std::string nameJp;
    std::string passiveIds;  // `4kVnNws6`, the set's passive-skill ids
};
MonsterPassiveSetRow monsterPassiveSetRow(long long id);

struct MonsterPassiveRow
{
    bool found   = false;
    long long id = 0;  // `6oWt9bL3`
    std::string nameJp;
    std::string procTypes;  // `2kq0BpnD`, `@`-separated when phased
    std::string params;     // `Ha9G5sCS`, the `setPassiveParam` pair's second half
};
MonsterPassiveRow monsterPassiveRow(long long id);

struct BattleEnemySpec
{
    int monsterPartId = 0;
    int partsNum      = 0;
    int artId         = 0;
    std::string name;  // the DISPLAY name (text table; JP fallback reported)
    int level       = 0;
    long long hpMax = 0;
    int mpMax       = 0;
    long long atk = 0, def = 0, mag = 0, spr = 0;
    // The broken form (`MonsterPartsBreakMst`), when the server/fixture supplied it; false = the normal bases stand.
    bool hasBreak      = false;
    long long breakAtk = 0, breakDef = 0, breakMag = 0, breakSpr = 0;
    std::string aiId;
    int actMin = 0, actMax = 0;  // the measured action budget (`minActCnt`/`maxActCnt`); 0 = unmeasured
    int skillSetId   = 0;
    int passiveSetId = 0;       // the parts row's `jmKe42Yg`, carried to the state for the assignment
    std::string damageFormula;  // the `G5HbL0vM` gate (every row we hold is "0")
    std::string elemResist;     // `hn42BL3Q` -- the element list (index 0 = element 1)
    std::string damageResists;  // `tPh7ue1c` -- the `id:percent` special-resist map
    std::string statusResist;   // `D9Nb7jgd` -- read by the enemy spawn into the resist snapshot (slots by id - 1)
    std::vector<int> skills;
    // The monster's own basic-attack records, straight off its parts row.
    std::string attackEffectFrame;
    std::string attackDamageFrame;
    // Its move data, for the same reason.
    int attackMoveType = 1;
    int moveSpeed      = 0;
    std::string moveOffset;
    float authoredX = 0, authoredY = 0;  // the group row's own -- TOP-LEFT space, converted by the caller
    int groupOrder = 0;
    int deadEffect = 0;  // the group MEMBER row's `3t7pZM5V` -- the enemy death animation
};

struct ResolvedBattle
{
    bool ok = false;
    BattlePhaseRow phase;
    std::string groupId;                    // the pool roll's outcome
    std::vector<BattlePoolRow> candidates;  // the weighted rows the roll ran over (logged, reproducible)
    unsigned seed = 0;
    std::vector<BattleEnemySpec> enemies;  // one per visible GROUP SLOT (a slot may repeat a monster), group order
};

/**
 * Load (once) and resolve `(mission, phase)` into the enemy list the battle will spawn. `seed` drives the weighted
 * pool roll; the same seed and fixture reproduce the same group, and every candidate set is printed. A missing or
 * non-battle phase, an empty pool or a group with no visible member returns `ok == false` and says why.
 */
ResolvedBattle resolveBattle(int mission, int phase, unsigned seed);

/** The LOWEST phase number the fixture holds for a mission, or 0 when it holds none. The served replies number
 *  single-phase missions `1` (APK_emulator_work's phase census), so a caller must not assume a fixed start. */
int firstPhaseOf(int mission);

/**
 * Every phase row of one mission, in phase order -- the walk `WaveBattleScene` makes (`getPhaseMst` 0x204dba4,
 * `getNextPhaseMst` 0x204db40, `MissionPhaseMstList::getMaxPhaseNum` 0x1d0b938). Empty when the fixture has none.
 */
std::vector<BattlePhaseRow> phaseRows(int mission);

/**
 * The client's display name for a monster: `MST_MONSTER_NAME_<monsterPartId>` out of the decoded text
 * tables (path override `PROBE_MONSTER_NAME_TEXT`). Empty when the key is absent -- the caller decides the
 * fallback; this function never invents a name.
 */
std::string monsterDisplayName(int monsterPartId);
