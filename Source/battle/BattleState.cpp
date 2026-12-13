// BattleState.cpp -- the battle's own state (BattleState.h carries the client-side shape and the addresses).
// The build is the client's "battle config": both parties once, before anything renders, every value's source
// reported so a fixture never reads as served data.

#include "BattleState.h"
#include "core/Log.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>
#include <set>

#include "BattleInputs.h"  // the handover record -- the ONLY input this build reads
#include "DamageCalc.h"    // `damageDrawInclusive` -- the weapon fluctuation's own draw
#include "HostData.h"      // `limitBurstEffectRow` (the gauge's cost) -- a table read, not save state

void BattleSetup::print(const char* tag) const
{
    // An absent id prints as '-', never as a zero that reads like a value (the numeric mst ids are not carried
    // by our content rows, which key by the string).
    const std::string groupId = battleGroupId ? std::to_string(battleGroupId) : "-";
    const std::string script  = battleScriptId ? std::to_string(battleScriptId) : "-";
    printf("%s: mission=%d phase=%d group='%s' (mst id %s) script='%s' (id %s) bg=%d bgm=%d\n", tag, missionId, phase,
           battleGroupKey.c_str(), groupId.c_str(), battleScriptKey.c_str(), script.c_str(), battleBgId, battleBgmId);
    printf("%s: battleNum=%d wave=%s/%d boss=%s scenario=%d (event=%s, continue=%s) unawares=%s contentSeed=%u\n", tag,
           battleNum, waveBattle ? "yes" : "no", totalWaveBattleCnt, boss ? "yes" : "no", scenarioBattleId,
           isEventBattle() ? "yes" : "no", scenarioBattleContinueEnable ? "yes" : "no", unawares ? "yes" : "no",
           contentSeed);
    printf("%s: party <- %s; bag <- %s\n", tag, partySource.c_str(), bagSource.c_str());
    printf("%s: phase row: turnLimit=%d rerunPermit=%s continuePermit=%s cond='%s' switch='%s' switchNon='%s'\n", tag,
           turnLimit, rerunPermit ? "yes" : "no", continuePermit ? "yes" : "no", condInfo.c_str(), switchInfo.c_str(),
           switchNonInfo.c_str());
}

int BattleState::buildPlayerParty(const BattleInputs& inputs)
{
    _party.clear();
    for (const BattleUnitInput& in : inputs.units)
    {
        BattleUnitState s;
        s.slot         = in.slot;
        s.enemy        = false;
        s.dispOrder    = in.slot - 1;  // `getDispOrder` is 0-based; a player's display index is its party slot
        s.unitId       = in.masterId;
        s.instanceId   = in.instanceId;
        s.leader       = in.leader;
        s.memberType   = in.memberType;
        s.tribeCsv     = in.tribeCsv;
        s.nvType       = in.nvType;
        s.name         = in.name;
        s.level        = in.level;
        s.limitExLv    = in.limitExLv;
        s.lbId         = in.lbId;     // the master's burst id and the instance's level drive both the action's
        s.lbLevel      = in.lbLevel;  // coefficient and the gauge's cost
        s.dropCheckCnt = in.dropCheckCnt;
        if (s.lbId > 0 && s.lbLevel > 0)
            s.lbpMax = limitBurstEffectRow(s.lbId, s.lbLevel).lbCost;
        // The stat components are the record's, summed there: the base is the level curve, the flat is the
        // equipped items' own, and the three absent components are named in `BATTLEINPUTS` (the total is short).
        s.hpMax         = std::max<long long>(0, in.total[0]);
        s.mpMax         = static_cast<int>(std::max<long long>(0, in.total[1]));
        s.atk           = std::max<long long>(0, in.total[2]);
        s.def           = std::max<long long>(0, in.total[3]);
        s.mag           = std::max<long long>(0, in.total[4]);
        s.spr           = std::max<long long>(0, in.total[5]);
        s.hpBase        = std::max<long long>(0, in.base[0]);
        s.mpBase        = std::max<long long>(0, in.base[1]);
        s.atkBase       = std::max<long long>(0, in.base[2]);
        s.defBase       = std::max<long long>(0, in.base[3]);
        s.magBase       = std::max<long long>(0, in.base[4]);
        s.sprBase       = std::max<long long>(0, in.base[5]);
        s.hpTotalNoBuff = s.hpMax;
        s.mpTotalNoBuff = s.mpMax;
        // The equipment flat, kept apart: the client adds it outside the stat getter and applies the equip percents
        // to it, so the damage assembly must see the two separately.
        s.atkEquip = in.equipFlat[2];
        s.defEquip = in.equipFlat[3];
        s.magEquip = in.equipFlat[4];
        s.sprEquip = in.equipFlat[5];
        // The carrier (`setHp(getNowHp())` 0x1c236e4): absent from the record, so the unit enters at FULL total --
        // the unsynced case, which the client also treats as full (G7).
        s.hp    = in.carrierKnown ? std::min(in.nowHp, s.hpMax) : s.hpMax;
        s.mp    = in.carrierKnown ? std::min<long long>(in.nowMp, s.mpMax) : s.mpMax;
        s.acted = in.acted;
        // The equipment terms the damage path reads, resolved at the handover.
        s.hasWeaponRange = in.hasWeaponRange;
        s.weaponRangeLo  = in.weaponRangeLo;
        s.weaponRangeHi  = in.weaponRangeHi;
        s.equipElements  = in.equipElements;
        s.handCategories = in.handCategories;
        for (int i = 0; i < 8; ++i)
        {
            s.ownElemResist[i]     = in.ownElemResist[i];
            s.equipVcElemResist[i] = in.equipVcElemResist[i];
            s.beastElemResist[i]   = in.beastElemResist[i];
        }
        for (int i = 0; i < 9; ++i)
        {
            s.ownStatusResist[i]     = in.ownStatusResist[i];
            s.equipVcStatusResist[i] = in.equipVcStatusResist[i];
            s.beastStatusResist[i]   = in.beastStatusResist[i];
        }
        s.deathResistTerm = in.deathResistTerm;
        if (s.hpMax <= 0 || s.mpMax < 0)
            printf("BATTLE: unit %d has no derivable HP/MP at lv %d -- the state carries 0 and says so\n", s.unitId,
                   s.level);
        std::size_t equipped = 0;
        for (int id : in.equip)
            equipped += id != 0 ? 1 : 0;
        printf(
            "BATTLE: unit state slot %d id=%d inst=%lld leader=%s '%s' lv=%d HP %lld/%lld MP %d/%d ATK %lld DEF "
            "%lld MAG %lld SPR %lld%s (the handover record's components + %zu equipped item(s))\n",
            s.slot, s.unitId, s.instanceId, s.leader ? "yes" : "no", s.name.c_str(), s.level, s.hp, s.hpMax, s.mp,
            s.mpMax, s.atk, s.def, s.mag, s.spr, s.acted ? " [acted]" : "", equipped);
        printf(
            "BATTLE:   base HP %lld MP %lld ATK %lld DEF %lld MAG %lld SPR %lld · the total adds the "
            "equipment's flat stats (owned slots only)\n",
            in.base[0], in.base[1], in.base[2], in.base[3], in.base[4], in.base[5]);
        _party.push_back(s);
    }
    // The status lists, built with the party: one list per unit, its owner pointer set here because the unit
    // vector is settled -- a pointer taken earlier would dangle on the next push_back.
    _partyBuffs.clear();
    _partyBuffs.resize(_party.size());
    for (std::size_t i = 0; i < _party.size(); ++i)
        _partyBuffs[i].setOwner(&_party[i]);
    printf(
        "BATTLE: %zu status list(s) created (the client's `BattleUnitBuffList` at `BattleUnit+0x600`, one per unit)\n",
        _partyBuffs.size());

    // The configuration record (`BattleState`'s identity block), filled from the same handover: one input, so a
    // screen cannot reach the battle's state directly.
    applyWaveSetup(inputs);
    return static_cast<int>(_party.size());
}

void BattleState::applyWaveSetup(const BattleInputs& inputs)
{
    const BattlePhaseRow& phase = inputs.battle.phase;
    BattleSetup setup           = _setup;  // the party/bag provenance survives; the phase fields are replaced
    setup.missionId             = inputs.missionId;
    setup.phase                 = inputs.phase;
    setup.battleGroupKey        = inputs.battle.groupId;
    setup.battleScriptKey       = phase.scriptId;
    setup.battleScriptId        = 0;  // our row carries the STRING id; the client's +0xf4 is numeric
    setup.battleBgId            = phase.bg;
    setup.battleBgmId           = phase.bgm;
    setup.turnLimit             = phase.turnLimit;
    setup.rerunPermit           = phase.rerunPermit;
    setup.continuePermit        = phase.continuePermit;
    setup.switchInfo            = phase.switchInfo;
    setup.switchNonInfo         = phase.switchNonInfo;
    setup.condInfo              = phase.condInfo;
    setup.unawares              = phase.unawares;
    setup.contentSeed           = inputs.contentSeed;
    setup.partySource           = inputs.partySource;
    setup.bagSource             = inputs.bagSource;
    setSetup(setup);
}

int BattleState::buildEnemyParty(const BattleInputs& inputs, float canvasH)
{
    _enemies.clear();
    const ResolvedBattle& battle = inputs.battle;
    if (!battle.ok)
    {
        const std::string why =
            "BATTLE: enemy party NOT built -- the content did not resolve: ok=" + std::to_string(battle.ok ? 1 : 0) +
            ", enemies=" + std::to_string(battle.enemies.size()) + ", group=" + battle.groupId +
            " (see the BATTLE lines above)";
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing", why,
                   {logx::Field{"logical", "battle_content"}, logx::Field{"kind", "battle_content"},
                    logx::Field{"enemies", std::to_string(battle.enemies.size())}});
        return 0;
    }
    for (const BattleEnemySpec& spec : battle.enemies)
    {
        BattleUnitState s;
        s.slot  = static_cast<int>(_enemies.size()) + 1;
        s.enemy = true;
        // The group row's `order` is 1-based (`Z0EN6jSh`); `getDispOrder` is 0-based.
        s.dispOrder       = spec.groupOrder > 0 ? spec.groupOrder - 1 : s.slot - 1;
        s.unitId          = spec.monsterPartId;
        s.partsNum        = spec.partsNum;
        s.artId           = spec.artId;
        s.passiveSetId    = spec.passiveSetId;
        s.actMin          = spec.actMin;
        s.actMax          = spec.actMax;
        s.deadEffect      = spec.deadEffect;  // `3t7pZM5V` -- the dead-effect column
        s.damageFormula   = spec.damageFormula;
        s.elemResist      = spec.elemResist;
        const auto parse8 = [](const std::string& csv, int* out) {
            std::size_t at = 0;
            for (int i = 0; i < 8; ++i)
            {
                const std::size_t comma = csv.find(',', at);
                out[i]                  = std::atoi(csv.substr(at, comma - at).c_str());
                if (comma == std::string::npos)
                    break;
                at = comma + 1;
            }
        };
        parse8(spec.elemResist, s.ownElemResist);      // index 0 = element 1 (the parts row's convention)
        parse8(spec.statusResist, s.ownStatusResist);  // slots by bad-state id - 1; slot 8 stays 0 (its
                                                       // ctor-zero is proven player-side only; parts ctor unchecked)
        s.damageResists     = spec.damageResists;
        s.attackEffectFrame = spec.attackEffectFrame;
        s.attackDamageFrame = spec.attackDamageFrame;
        s.attackMoveType    = spec.attackMoveType;
        s.moveSpeed         = spec.moveSpeed;
        s.moveOffset        = spec.moveOffset;
        s.name              = spec.name;
        s.level             = spec.level;
        s.hpMax             = spec.hpMax;
        s.mpMax             = spec.mpMax;
        s.hp                = s.hpMax;  // the client's spawn rule: `setHp(getMaxHp())` 0x1b63e00
        s.mp                = s.mpMax;
        s.atk               = spec.atk;
        s.def               = spec.def;
        s.mag               = spec.mag;
        s.spr               = spec.spr;
        // The monster side HAS no equipment: its `MonsterUnit::getAtk` 0x1b65f74 IS the `MonsterPartsMst`
        // value, so base and total coincide here -- said explicitly rather than left to look like an oversight.
        s.atkBase  = s.atk;
        s.defBase  = s.def;
        s.magBase  = s.mag;
        s.sprBase  = s.spr;
        s.hasBreak = spec.hasBreak;
        s.breakAtk = spec.breakAtk;
        s.breakDef = spec.breakDef;
        s.breakMag = spec.breakMag;
        s.breakSpr = spec.breakSpr;
        if (s.hasBreak)
            printf("BATTLE: break row part=%d ATK %lld DEF %lld MAG %lld SPR %lld (used while broken)\n", s.unitId,
                   s.breakAtk, s.breakDef, s.breakMag, s.breakSpr);
        s.hpBase        = s.hpMax;
        s.mpBase        = s.mpMax;
        s.hpTotalNoBuff = s.hpMax;
        s.mpTotalNoBuff = s.mpMax;
        s.aiId          = spec.aiId;
        s.skillSetId    = spec.skillSetId;
        s.skills        = spec.skills;
        s.reserveCmd    = 0;
        s.acted         = false;
        // The group row's `x,y` is the AUTHORED 640x960 TOP-LEFT space; the canvas is
        // axmol bottom-left. The party path converts its `unit_dot` rows, the ENEMY path is NOT traced -- FLAGGED.
        s.home = ax::Vec2(spec.authoredX, canvasH - spec.authoredY);
        printf(
            "BATTLE: enemy state slot %d part=%d partsNum=%d art=%d '%s' lv=%d HP %lld/%lld MP %d/%d ATK "
            "%lld DEF %lld MAG %lld SPR %lld (spawned full) authored (%.0f,%.0f) -> (%.0f,%.0f) [feet "
            "convention FLAGGED]\n",
            s.slot, s.unitId, s.partsNum, s.artId, s.name.c_str(), s.level, s.hp, s.hpMax, s.mp, s.mpMax, s.atk, s.def,
            s.mag, s.spr, spec.authoredX, spec.authoredY, s.home.x, s.home.y);
        _enemies.push_back(std::move(s));
    }
    _enemyBuffs.clear();
    _enemyBuffs.resize(_enemies.size());
    for (std::size_t i = 0; i < _enemies.size(); ++i)
        _enemyBuffs[i].setOwner(&_enemies[i]);
    printf("BATTLE: %zu enemy status list(s) created\n", _enemyBuffs.size());
    return static_cast<int>(_enemies.size());
}

int BattleState::resetForNextWave()
{
    // The client's per-wave teardown (`BattleUnit::exitBattle` 0x1ba94cc) over the PLAYER party: the enemy party
    // is removed and re-entered from the next phase's group (`clearBattle(true)` -> `removeEnemyParty`).
    int n = 0;
    for (std::size_t i = 0; i < _party.size(); ++i)
    {
        BattleUnitState& u = _party[i];
        if (i < _partyBuffs.size())
            _partyBuffs[i].removeAll();
        u.badStates.clear();
        u.aiRecords.clear();
        u.aiFlags.fill(0);
        u.actionTypes.clear();
        u.receivedActions.clear();
        u.receivedDamages.clear();
        u.battleStart.clear();
        u.battleStartActive = false;
        u.acted             = false;
        u.reserveCmd        = 0;
        u.guarding          = false;
        u.state             = 0;
        u.actionType        = 0;
        ++n;
    }
    // `getTotalMaxHp`/`getTotalMaxMp` are getters over the buff list, so a cleared list means the stored maxima
    // must be recomputed -- otherwise an HP-up buff's max survives the wave that ended it.
    const int vitals = refreshVitals();
    printf(
        "WAVEBATTLE: the wave boundary reset %d player unit(s) -- buffs and bad states cleared, the AI execute list "
        "cleared, %d vital total(s) recomputed; HP/MP and the LB gauge carry (`BattleUnit::exitBattle` 0x1ba94cc)\n",
        n, vitals);
    return n;
}

float weaponFluctuation(const BattleUnitState& u)
{
    if (u.enemy || !u.hasWeaponRange)
        return 100.0f;  // the monster side has no equipment, and 100 is the client's own no-range fallback
    // The first equipped item with a range (the client's `byte[item+0xd8]==1` test), resolved at the handover.
    // A `0` bound is legal, which is why the flag -- not `lo == 0` -- says whether a range was found.
    return static_cast<float>(damageDrawInclusive(u.weaponRangeLo, u.weaponRangeHi));
}

std::vector<int> elementMaskOf(const BattleUnitState& u, const BattleUnitBuffList& buffs)
{
    std::vector<int> mask = buffs.addElements();  // ids 86+e, the buff half
    // the equipment half: `Jn6BbR2P` (eight flags, position i = element i+1), resolved at the handover
    for (int idx : u.equipElements)
        if (std::find(mask.begin(), mask.end(), idx) == mask.end())
            mask.push_back(idx);
    std::sort(mask.begin(), mask.end());
    return mask;
}

int equipDamageChangePer(const BattleUnitState& attacker, const BattleUnitBuffList& targetBuffs)
{
    if (attacker.enemy)
        return 0;  // `getEquipWeaponCategory`'s BattleUnit slot is a 12-byte EMPTY-vector stub: no enemy reaches it
    // The client reads the equip vector's first two entries (the right and left hand); resolved at the handover.
    const std::vector<int>& cats = attacker.handCategories;
    if (cats.empty())
        return 0;
    int total = 0;
    for (int c : cats)
        total += targetBuffs.equipDamageUp(c) + targetBuffs.equipDamageDown(c);
    if (cats.size() > 1)
        total /= static_cast<int>(cats.size());
    return total;
}

int BattleState::refreshVitals()
{
    // `getTotalMaxHp`/`getTotalMaxMp` are GETTERS over the buff list, so a buff landing mid-battle moves the maximum
    // on the next read; the host stores the totals, so re-derive them (percent on the base, then the flat), clamped.
    int changed  = 0;
    auto refresh = [&changed](BattleUnitState& u, BattleUnitBuffList& l) {
        const long long hp =
            statTotalWithBuffs(u.hpTotalNoBuff, u.hpBase, static_cast<float>(l.hpUpPer()), l.hpUp(), 0);
        const long long mp =
            statTotalWithBuffs(u.mpTotalNoBuff, u.mpBase, static_cast<float>(l.mpUpPer()), l.mpUp(), 0);
        if (hp != u.hpMax || mp != u.mpMax)
        {
            printf(
                "BATTLEBUFF: %s max HP %lld -> %lld, max MP %d -> %lld (the client recomputes both from its buff "
                "list on every read; ids 49/50 and 51/52)\n",
                u.name.empty() ? "unit" : u.name.c_str(), u.hpMax, hp, u.mpMax, mp);
            u.hpMax = hp;
            u.mpMax = static_cast<int>(mp);
            if (u.hp > u.hpMax)
                u.hp = u.hpMax;
            if (u.mp > u.mpMax)
                u.mp = u.mpMax;
            ++changed;
        }
    };
    for (std::size_t i = 0; i < _party.size() && i < _partyBuffs.size(); ++i)
        refresh(_party[i], _partyBuffs[i]);
    for (std::size_t i = 0; i < _enemies.size() && i < _enemyBuffs.size(); ++i)
        refresh(_enemies[i], _enemyBuffs[i]);
    return changed;
}

long long BattleState::heal(BattleUnitState& unit, long long amount)
{
    if (amount <= 0)
        return 0;
    const long long before = unit.hp;
    unit.hp                = std::min(unit.hpMax, unit.hp + amount);
    return unit.hp - before;
}

bool BattleState::absorbsElement(const BattleUnitState& unit, const std::vector<int>& elements) const
{
    if (elements.empty() || unit.hasBadState(9))  // `isBadState(9)` at 0x1b2c980 vetoes the re-label
        return false;
    // TWO gates: the passive (proc 42) and a per-element BUFF family 5001..5008 (`getObjectWithBuffID` 0x1b2c9ac
    // `mov w1,#0x1389`, one unrolled arm per element). The buff path never calls `getTotalParam`.
    const bool hasPassive          = unit.passives.exist(42);
    const BattleUnitBuffList& list = buffs(unit.enemy, unit.slot);
    for (std::size_t k = 0; k < elements.size(); ++k)
    {
        const int element = elements[k];
        if (element < 1 || element > 8)
            continue;
        // `getTotalParam(42, element-1, -1)`: the existing primitive, unclamped (`max = -1`). The flags are 1-based.
        if (hasPassive && unit.passives.totalParam(42, element - 1, /*max=*/-1) != 0)
            return true;
        // `getObjectWithBuffID(0x1389 + element - 1)` = 5000 + element, searched in ACTIVE
        for (const BattleUnitBuff* b : list.active())
            if (b->id == 5000 + element)
                return true;
    }
    return false;
}

bool BattleState::decHp(BattleUnitState& unit, long long damage)
{
    // `clampDamage` 0x1b2b8bc: min(max(v,0), 9,999,999,999) -- the client's own constant, one home in
    // DamageCalc so the oracle can test it against the instruction.
    const long long clamped = clampDamage(damage);
    // The dummy's HP write is the one skip (0x1bd12a8-0x1bd12c0): `isDmgRankTarget()` makes the term 0, so the HP
    // stands, while `noteReceivedDamage` still accrues the full value into `totalDamage`/`turnTotalDamage`.
    if (unit.dmgRankTarget)
    {
        printf(
            "BATTLEDMG: '%s' is a DmgRankTarget (vtable slot 457) -- HP held at %lld/%lld, the counters still take "
            "the hit\n",
            unit.name.c_str(), unit.hp, unit.hpMax);
        return unit.hp > 0;
    }
    // `decHp(long long)` 0x1bd24b0: floor the NEW HP at 0, then cap it at the total max.
    unit.hp = std::min<long long>(std::max<long long>(unit.hp - clamped, 0), unit.hpMax);
    return unit.hp > 0;
}

long long BattleState::noteReceivedDamage(BattleUnitState& unit, long long damage, bool categoryIsOne)
{
    // `decHp(DamageData*)` 0x1bd0768: `x25` = `checkBarrierEx`'s remainder 0x1bd10b4, clamped to [0, HP-1] at
    // 0x1bd1278-0x1bd1284, written by `setDamage(x25)` 0x1bd1290, accumulated 0x1bd12ac-0x1bd12e4 (overkill: HP-1).
    if (damage <= 0)
        return 0;
    const long long cap = unit.hp > 0 ? unit.hp - 1 : 0;
    long long rec       = damage < cap ? damage : cap;
    if (rec < 0)
        rec = 0;
    const auto add = [](long long& dst, long long v) {
        if (dst > std::numeric_limits<long long>::max() - v)
            dst = std::numeric_limits<long long>::max();
        else
            dst += v;
    };
    add(unit.totalDamage, rec);
    add(unit.turnTotalDamage, rec);
    // `+0x958` is the SAME value but ONLY for Category 1 (0x1bd0810 `cmp w0,#1; b.ne` before 0x1bd0818), and it is
    // the AI's `before_turn_hit_attack` input.
    if (categoryIsOne)
        add(unit.turnAttackDamage, rec);
    return rec;
}

int BattleState::clearTurnDamage(bool enemy)
{
    int n = 0;
    for (BattleUnitState& u : (enemy ? _enemies : _party))
    {
        if (u.turnTotalDamage != 0)
            ++n;
        u.turnTotalDamage  = 0;
        u.turnAttackDamage = 0;  // `exitTurn` 0x1baf894 zeroes `+0x958` for every unit of the party whose turn ends
    }
    return n;
}

namespace
{
/** The host's battle RNG draw, `lo..hi` inclusive -- the same shape as the client's `getBattleRandom(lo,hi)`.
 *  `xorshift32` is the workstream's one generator (`BattleContent.h`), reused rather than a second one. */
int drawInclusive(unsigned& state, int lo, int hi)
{
    if (hi <= lo)
        return lo;
    return lo + static_cast<int>(xorshift32(state) % static_cast<unsigned>(hi - lo + 1));
}
}  // namespace

bool BattleState::addLimitBurstCrystal(BattleUnitState& unit)
{
    // `addLimitBurstCrystal()` 0x1becd4c: `gain = 100 + calcPercent(100.0, gaugeUp)`, gaugeUp the buff (0x2f) plus
    // passive (0x1f) terms (neither read here: 100), clamped at `getLimitBurstCost()` 0x1c2b78c; crossing SE 0x2e (46).
    if (unit.lbpMax <= 0)
        return false;
    const int before  = unit.lbp;
    unit.lbp          = std::min(unit.lbpMax, unit.lbp + 100);
    const bool filled = before < unit.lbpMax && unit.lbp >= unit.lbpMax;
    printf("LBCRYSTAL: %s slot %d lbp %d -> %d/%d%s\n", unit.enemy ? "enemy" : "party", unit.slot, before, unit.lbp,
           unit.lbpMax, filled ? "  ** FULL -- the LB unlocks (SE 0x2e / 46)" : "");
    if (filled)
        playRecoveredSe("LB gauge", "se_battle_limitmax_1",
                        "BattleUnit::addLimitBurstCrystal 0x1bece74 (SE 0x2e = 46)");
    return filled;
}

std::vector<int> BattleState::rollLbCrystals(BattleUnitState& enemy, bool overkill, int checks)
{
    // `DamageData::update()` 0x1b2cf98: `per = getDropLbCrystalPer() + revision + list-90 terms` (0 here),
    // `*= 1.5` ONLY on the overkill `fcsel` 0x1b2d1b8 (vcall 0x1380); count `getDropCheckCnt()` 0x1b2d010.
    std::vector<int> out;
    const int n   = checks > 0 ? checks : 1;
    const int per = overkill ? 52 : 35;
    for (int i = 0; i < n; ++i)
    {
        if (enemy.lbDropped >= 20)  // `isDropLbCrystal` 0x1b667e8: `turnCnt < 20` (the part limit is >= 200 here)
            break;
        const int roll = drawInclusive(_battleRng, 1, 100);
        printf("LBCRYSTAL: drop check %d/%d on %s slot %d -- per %d%%%s, roll %d -> %s\n", i + 1, n,
               enemy.enemy ? "enemy" : "party", enemy.slot, per, overkill ? " (overkill x1.5)" : "", roll,
               roll <= per ? "DROP" : "none");
        if (roll > per)
            continue;
        // The destination: a UNIFORM living member of the OTHER party (`getActiveUnitForRandom` 0x1aec8e0 filters
        // `getHp() >= 1` and picks a uniform index).
        std::vector<BattleUnitState*> alive;
        for (BattleUnitState& u : _party)
            if (u.hp > 0)
                alive.push_back(&u);
        if (alive.empty())
            break;
        BattleUnitState& dst =
            *alive[static_cast<std::size_t>(drawInclusive(_battleRng, 0, static_cast<int>(alive.size()) - 1))];
        ++enemy.lbDropped;
        printf("LBCRYSTAL:   destination party slot %d (uniform among %zu living; budget %d/20 used)\n", dst.slot,
               alive.size(), enemy.lbDropped);
        out.push_back(dst.slot);
    }
    // The GAUGE is NOT touched here: `BattleItemLimitBurstCrystal::exitItemMove` 0x1b33660 hands it to the unit
    // only when the crystal ARRIVES, so the caller owns the landing (`addLimitBurstCrystal`).
    return out;
}

int BattleState::spendLb(BattleUnitState& unit)
{
    // `BattleUnit::initAction` 0x1bbbee0 subtracts the burst's cost when the action executes.
    unit.lbp = std::max(0, unit.lbp - unit.lbpMax);
    printf("LBCRYSTAL: `initAction` spend -- %s slot %d lbp -> %d/%d\n", unit.enemy ? "enemy" : "party", unit.slot,
           unit.lbp, unit.lbpMax);
    return unit.lbp;
}

void BattleState::report() const
{
    // The result enum is `BattleManager+0x3a4` (1 victory, 2 defeat); the counters are `BattleState+0x104` and
    // `+0x108`. Nothing here is invented: a field with no client owner is absent, not defaulted.
    printf("BATTLEREPORT: result=%d turns=%d playerTurns=%d ticks=%d wave=%d/%d\n", _battleResult, _turnCnt,
           _playerTurnCnt, _battleTimer, _wavePhase, _waveOrder);
    const auto line = [](const char* side, const std::vector<BattleUnitState>& units) {
        printf("BATTLEREPORT:   %s", side);
        for (const BattleUnitState& u : units)
            printf(" [%d %s hp=%lld/%lld taken=%lld turn=%lld lbp=%d/%d]", u.slot,
                   u.name.empty() ? "unit" : u.name.c_str(), u.hp, u.hpMax, u.totalDamage, u.turnTotalDamage, u.lbp,
                   u.lbpMax);
        printf("\n");
    };
    line("party", _party);
    line("enemy", _enemies);
    printf(
        "BATTLEREPORT: the evaluator is NOT built -- the client logs in battle (`MissionChallengeLog`) and the\n"
        "              SERVER decides mission goals; a single-player host must own that scorer\n");
}

void BattleState::setNowTurn(int side)
{
    _nowTurn = side;
}

bool BattleState::sideEnded(bool enemy) const
{
    // `BattleParty::isEndBattle` 0x1aebad8: every `BattleUnit::isEndBattle` 0x1bd4460 true (empty = true). The OR
    // modelled (0x1bd44cc..0x1bd4568): state 0xe either side; a dead CHARACTER at `+0xfa0 > 0x78` (0x1bd44a8).
    const std::vector<BattleUnitState>& units = enemy ? _enemies : _party;
    if (enemy && units.empty())
    {
        // `isEndBattle` answers TRUE for an empty party: faithful, and unreachable in the client, where a battle always
        // has enemies. Here it is reachable -- content that did not resolve -- and it hands a free VICTORY.
        static bool said = false;
        if (!said)
        {
            said = true;
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       "the enemy party is EMPTY: `isEndBattle` would read that as ended and hand a free victory; "
                       "reporting unresolved instead",
                       {});
        }
        return false;
    }
    for (const BattleUnitState& u : units)
    {
        if (u.state == 0xe)
            continue;
        if (!u.alive() && !enemy && u.badStateFrames > 0x78)
            continue;
        return false;
    }
    return true;
}

// ---- the status lists ---------------------------------------------------------------------------------

BattleUnitBuffList& BattleState::partyBuffs(int slot)
{
    static BattleUnitBuffList empty;
    if (slot < 1 || static_cast<std::size_t>(slot) > _partyBuffs.size())
        return empty;
    return _partyBuffs[static_cast<std::size_t>(slot) - 1];
}

BattleUnitBuffList& BattleState::enemyBuffs(int index)
{
    static BattleUnitBuffList empty;
    if (index < 1 || static_cast<std::size_t>(index) > _enemyBuffs.size())
        return empty;
    return _enemyBuffs[static_cast<std::size_t>(index) - 1];
}

const BattleUnitBuffList& BattleState::partyBuffs(int slot) const
{
    return const_cast<BattleState*>(this)->partyBuffs(slot);
}

const BattleUnitBuffList& BattleState::enemyBuffs(int index) const
{
    return const_cast<BattleState*>(this)->enemyBuffs(index);
}

BattleUnitBuffList& BattleState::buffs(bool enemy, int index)
{
    return enemy ? enemyBuffs(index) : partyBuffs(index);
}

const BattleUnitBuffList& BattleState::buffs(bool enemy, int index) const
{
    return enemy ? enemyBuffs(index) : partyBuffs(index);
}

int BattleState::bumpTurnCnt()
{
    return ++_turnCnt;
}

BattleUnitState* BattleState::playerSlot(int slot)
{
    for (auto& u : _party)
        if (u.slot == slot)
            return &u;
    return nullptr;
}

BattleUnitState* BattleState::enemySlot(int index)
{
    if (index < 1 || static_cast<std::size_t>(index) > _enemies.size())
        return nullptr;
    return &_enemies[static_cast<std::size_t>(index) - 1];
}
