// BattleAi.cpp -- the walk described in the header, with a trace instead of assumptions.

#include "BattleAi.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "BattleContent.h"  // xorshift32 -- the ONE battle RNG (`CommonUtils::getRandom`'s family)
#include "BattleTurn.h"     // unitCanBeDamaged / unitCanBeMoved -- the self check's two predicates

namespace
{
enum class TermResult
{
    Pass,
    Fail,
    Blocked,  // the arm is unread / needs state the host does not carry -- the row must NOT fire
};

struct TermOutcome
{
    TermResult result = TermResult::Blocked;
    std::string note;
    // The `skill` arm's SIDE EFFECT (`checkAiActionTerm` `0x1be0234`): it stores the item at `[unit+0x358]` (the
    // active skill the `skill` ACTION copies to `+0x360`) and its id at `+0x338`; the slot travels out for `skill@-1`.
    int selectedSkillSlot = -1;
    // `turn_act`'s two operands: the interval offset `d` and the 1..100 draw. -1 = the arm does not report them,
    // and they are carried out so the pattern can be CHECKED on the stream instead of inferred from it.
    int d = -1, draw = -1;
    // A Blocked has two causes and they are not the same claim: this is TRUE only when the EVALUATOR has no arm at
    // all (a state-independent hole a porter can close); a state-blocked arm exists and merely found nothing here.
    bool unread = false;
    // A third class: the arm EXISTS but this sub-case does not (`alive` by monster id, the `isAiBadState` map). Kept
    // apart from `unread` -- folding ~1,031 `alive` rows into "no arm at all" would hide the arms that truly are absent.
    bool subUnread = false;
};

/** The row's record (`[unit+0x638]`), created on commit like the client's `addAIExecuteList` 0x1be89cc. */
BattleUnitState::AiRecord& recordFor(BattleUnitState& self, int rowIndex)
{
    for (BattleUnitState::AiRecord& r : self.aiRecords)
        if (r.rowIndex == rowIndex)
            return r;
    self.aiRecords.push_back(BattleUnitState::AiRecord{rowIndex, 0, 0});
    return self.aiRecords.back();
}

const BattleUnitState::AiRecord* findRecord(const BattleUnitState& self, int rowIndex)
{
    for (const BattleUnitState::AiRecord& r : self.aiRecords)
        if (r.rowIndex == rowIndex)
            return &r;
    return nullptr;
}

// `checkAiActionTerm` 0x1bdfcbc's arms, only the ones this build reads (`targetId == 0` = the client's own `{this}`;
// 1..8 are refused by name). The client's body: docs/decompiled/BattleUnit__checkAiActionTerm.c.
TermOutcome evalTerm(const HostAiTerm& t,
                     const BattleUnitState& self,
                     const BattleState& state,
                     int rowIndex,
                     unsigned& rng)
{
    const int param = std::atoi(t.param.c_str());
    // A blank ACT term (`':'`): 42 rows, 8 aiIds, all unreachable -- the client matches no literal and its default
    // return is unread, so Blocked (never fires) is the safe direction. See `enemy_ai.md` §22.13.
    if (t.termId.empty())
        return {
            TermResult::Blocked,
            "empty term slot: matches no client literal, and the default return is unread (8 aiIds, none reachable)",
            -1,
            -1,
            -1,
            true};
    // The `before_turn_*` terms are the only ones we read that arrive with a party target (the rows use `5:0:`).
    const bool beforeTurn = t.termId.rfind("before_turn_", 0) == 0;
    // The arms that resolve their own target from the jump table at 0x2f42a10 (candidates below).
    const bool isElement      = t.termId.rfind("physics_", 0) == 0 || t.termId.rfind("magic_", 0) == 0;
    const bool isState        = t.termId == "abnormal_state" || t.termId == "normal_state" || t.termId == "stup_buff" ||
                                t.termId == "stdown_buff" || t.termId == "rifrect_mode";
    const bool resolvesTarget = t.termId == "alive" || isElement || isState;
    // Candidates: 0/1 = `this`, 4 = own party, 5 = the other, 3 = own[i], 7 = player[i-1]; 2 = one unit by monster
    // id; 6/8/9/10 unbuilt. An empty BUILT array is FALSE; only an unbuilt one is unknown (`arrayUnbuilt`).
    bool arrayUnbuilt     = false;
    const auto candidates = [&]() {
        std::vector<const BattleUnitState*> out;
        const int idx                           = std::atoi(t.targetParam.c_str());
        const std::vector<BattleUnitState>& own = self.enemy ? state.enemies() : state.party();
        const std::vector<BattleUnitState>& foe = self.enemy ? state.party() : state.enemies();
        switch (t.targetId)
        {
        case 0:
        case 1:
            out.push_back(&self);
            break;
        case 3:
            if (idx >= 0 && static_cast<std::size_t>(idx) < own.size())
                out.push_back(&own[static_cast<std::size_t>(idx)]);
            break;
        case 4:
            for (const BattleUnitState& u : own)
                out.push_back(&u);
            break;
        // 2 = ONE unit of the other party, looked up by MonsterID (`getBattleUnitWithMonsterID(StrToInt(arg3))`), not
        // the whole party -- `enemy_ai.md` §22.14. 6 needs `vcall 0x8d0`, which is not identified, so it stays absent.
        case 2:
            for (const BattleUnitState& u : foe)
                if (u.unitId == idx)
                    out.push_back(&u);
            break;
        case 5:
            for (const BattleUnitState& u : foe)
                out.push_back(&u);
            break;
        case 7:  // `getPlayerParty().getBattleUnitWithDispOrder(arg3 - 1)`: ONE unit, by display order
            if (idx >= 1 && static_cast<std::size_t>(idx - 1) < foe.size())
                out.push_back(&foe[static_cast<std::size_t>(idx - 1)]);
            break;
        case 8:
        {
            // §22.14: `getEnemyParty` filtered by the `&`-separated MonsterParts id list (53 instances); the arm at
            // 0x1bdfe80 builds a std::string, which is what a list parse looks like.
            std::size_t start       = 0;
            const std::string& spec = t.targetParam;
            while (start <= spec.size())
            {
                const std::size_t amp = spec.find('&', start);
                const std::string piece =
                    spec.substr(start, amp == std::string::npos ? std::string::npos : amp - start);
                if (!piece.empty())
                {
                    const int want = std::atoi(piece.c_str());
                    for (const BattleUnitState& u : own)
                        if (u.unitId == want)
                            out.push_back(&u);
                }
                if (amp == std::string::npos)
                    break;
                start = amp + 1;
            }
            break;
        }
        default:  // 6 = the `vcall 0x8d0` join, 9/10 = past the table's 8 entries: NOT built
            arrayUnbuilt = true;
            break;
        }
        return out;
    };
    // The arms that read a UNIT's state evaluate over the term's candidate array -- checkAiActionTerm does the
    // same (`0x1be05d0` reads x25, the element) -- and `targetParam == "all"` requires every candidate.
    const auto perUnit = [&](auto&& pred) -> TermOutcome {
        const std::vector<const BattleUnitState*> picked = candidates();
        const bool all                                   = t.targetParam == "all";
        int seen = 0, hits = 0;
        std::string who;
        for (const BattleUnitState* u : picked)
        {
            ++seen;
            if (pred(*u))
            {
                ++hits;
                if (who.empty())
                    who = (u->enemy ? "E" : "P") + std::to_string(u->slot);
            }
        }
        if (seen == 0)
            return arrayUnbuilt
                       ? TermOutcome{TermResult::Blocked, t.termId + ": targetID " + std::to_string(t.targetId) +
                                                              " is a candidate array the host does not build"}
                       : TermOutcome{TermResult::Fail, t.termId + ": no candidate -- the array is built and empty"};
        const bool pass = all ? (hits == seen) : hits > 0;
        return {pass ? TermResult::Pass : TermResult::Fail, t.termId + ": " + std::to_string(hits) + "/" +
                                                                std::to_string(seen) + " candidate(s) match" +
                                                                (who.empty() ? "" : " (" + who + " first)")};
    };
    const auto perUnitArm = [](const std::string& id) {
        return id.rfind("flg", 0) == 0 || id.rfind("hp", 0) == 0 || id.rfind("lb_pr_", 0) == 0 ||
               id.rfind("total_damage_", 0) == 0 || id.rfind("turn_damage_", 0) == 0 || id == "limited_act";
    };
    // Only these read `this` alone (or block regardless); the rest resolve an array or a unit state.
    const auto selfOnly = [](const std::string& id) {
        return id == "non" || id == "act" || id == "actbetween" || id == "party_members" || id == "turn_act" ||
               id == "elem" || id == "skill" || id == "party_alive_num" || id == "join_party" ||
               id.rfind("lb_pr_", 0) == 0 || id.rfind("outside_field", 0) == 0 || id.rfind("breaking", 0) == 0 ||
               id.rfind("normal_state", 0) == 0;
    };
    if (t.targetId != 0 && !beforeTurn && !resolvesTarget && !selfOnly(t.termId) && !perUnitArm(t.termId))
    {
        return {TermResult::Blocked,
                "targetID " + std::to_string(t.targetId) + " selects a candidate array this host does not build"};
    }
    if (t.termId == "non")
        return {TermResult::Pass, "non (always true)"};
    if (t.termId == "act")
    {
        const bool pass = state.turnCnt() == param;
        return {pass ? TermResult::Pass : TermResult::Fail,
                "act: turnCnt " + std::to_string(state.turnCnt()) + (pass ? " == " : " != ") + std::to_string(param)};
    }
    if (t.termId == "actbetween")
    {
        if (param == 0)
            return {TermResult::Blocked, "actbetween: param 0 would divide by zero"};
        const bool pass = (state.turnCnt() % param) == 0;
        return {pass ? TermResult::Pass : TermResult::Fail, "actbetween: turnCnt " + std::to_string(state.turnCnt()) +
                                                                " % " + std::to_string(param) +
                                                                (pass ? " == 0" : " != 0")};
    }
    // The flag-block families: one 185-int block (flags/b38, timers/b84, counters/b98, flags2/bc4, its counters/d28).
    // Counter/timer params are TWO ints (`:1,0` = raw index 1, compare 0); `flg*_on/off` are 1-based.
    {
        const bool isTimer = t.termId.rfind("flg_timer_", 0) == 0 || t.termId.rfind("flg2_timer_", 0) == 0;
        const bool isCnt   = t.termId.rfind("flg_cntup_", 0) == 0 || t.termId.rfind("flg2_cntup_", 0) == 0;
        const bool isOnOff = t.termId == "flg2_on" || t.termId == "flg2_off";
        if (isTimer || isCnt || isOnOff)
        {
            int idx = 0;
            int cmp = 0;
            if (isOnOff)
                idx = param - 1;
            else
            {
                const std::size_t comma = t.param.find(',');
                idx                     = std::atoi(t.param.c_str()) + (t.termId.rfind("flg2_cntup_", 0) == 0 ? 89 : 0);
                cmp                     = comma == std::string::npos ? 0 : std::atoi(t.param.c_str() + comma + 1);
            }
            if (idx < 0 || static_cast<std::size_t>(idx) > self.aiFlags.size())
                return {TermResult::Fail, t.termId + ": index " + std::to_string(idx) + " is outside the flag block"};
            // The view's base inside the one 185-int block (int offsets from `+0xb38`).
            const bool second = t.termId.rfind("flg2_", 0) == 0;
            // `flg2_timer_*` is NOT `+0xbc4 + n`: the arm adds 0x3b ints, i.e. block[94 + n] (`+0xcb0`).
            const bool f2timer     = t.termId.rfind("flg2_timer_", 0) == 0;
            const std::size_t base = f2timer ? 94 : (second ? 35 : (isTimer ? 19 : 24));
            if (base + static_cast<std::size_t>(idx) >= self.aiFlags.size())
                return {TermResult::Fail, t.termId + ": index " + std::to_string(idx) + " runs past the block"};
            const std::size_t slot = base + static_cast<std::size_t>(idx);
            // `_act` = `== cmp`; `_over` = `>= cmp`; `_under` = `< cmp`, and the TIMER's arm adds `> 0`
            // (`ccmp w8,#0,#4,lt` -> "running and below"). `flg2_on/off` are the nonzero test on `+0xbc4`.
            const std::string tail = t.termId.substr(t.termId.find_last_of('_') + 1);
            if (tail == "between")
                return {TermResult::Blocked,
                        t.termId + ": the `_between` arm's two-sided compare is unread",
                        -1,
                        -1,
                        -1,
                        false,
                        true};
            return perUnit([&](const BattleUnitState& u) {
                const int v = u.aiFlags[slot];
                if (isOnOff)
                    return (t.termId == "flg2_on") ? v != 0 : v == 0;
                if (tail == "act")
                    return v == cmp;
                if (tail == "over")
                    return v >= cmp;
                return isTimer ? (v > 0 && v < cmp) : v < cmp;
            });
        }
    }
    if (t.termId == "alive")
    {
        // `0x1be08b0` is a DEATH TEST (`getHp` 0xf28, decoded `word2-word1 ^ word0`): `param` 1 = alive, 0 = dead.
        // The UNIT is the group's `targetParam` (jump table 0x2f42a10): 3 = enemy party[i], 7 = player party[i-1].
        const int targetIndex                    = std::atoi(t.targetParam.c_str());
        const auto& enemySide                    = state.enemies();  // absolute, as the binary's getEnemyParty()
        const auto& playerSide                   = state.party();    // absolute, as getPlayerParty()
        const std::vector<BattleUnitState>* side = nullptr;
        int index                                = -1;
        if (t.targetId == 3)
        {
            side  = &enemySide;
            index = targetIndex;
        }
        else if (t.targetId == 7)
        {
            side  = &playerSide;
            index = targetIndex - 1;
        }
        else if (t.targetId == 2)
        {
            // `getBattleUnitWithMonsterID(StrToInt(arg3))` over the ENEMY party (§22.14's table): one unit or none, and
            // "none" is a FAIL -- the same rule the term candidates now follow.
            const int want             = targetIndex;
            const BattleUnitState* hit = nullptr;
            for (const BattleUnitState& u : enemySide)
                if (u.unitId == want)
                    hit = &u;
            if (hit == nullptr)
                return {TermResult::Fail, "alive: no enemy unit with monster id " + std::to_string(want)};
            const bool alive = hit->alive();
            const bool want1 = std::atoi(t.param.c_str()) != 0;
            return {alive == want1 ? TermResult::Pass : TermResult::Fail,
                    "alive: enemy " + std::to_string(want) + (alive ? " is alive" : " is dead")};
        }
        if (side == nullptr || index < 0 || static_cast<std::size_t>(index) >= side->size())
            return {TermResult::Fail, "alive: targetID " + std::to_string(t.targetId) + " index " +
                                          std::to_string(index) + " resolves no unit"};
        const bool isAlive = (*side)[static_cast<std::size_t>(index)].hp > 0;
        const bool pass    = (param != 0) == isAlive;  // the client's param is 1 = alive, 0 = dead
        return {pass ? TermResult::Pass : TermResult::Fail,
                "alive: targetID " + std::to_string(t.targetId) + "[" + std::to_string(index) + "] hp " +
                    std::to_string((*side)[static_cast<std::size_t>(index)].hp) + (isAlive ? " alive" : " dead")};
    }
    // The state families over the same candidate list: `abnormal_state:N` = `isBadState(+0x448)` (the `+0x9e0`
    // reserve list is not carried), `st*_buff:0` = any up/down, `rifrect_mode:N` = `exist(60) == N`.
    if (isState)
    {
        // The parameter-level arms the host cannot evaluate: Blocked, never a silent Fail.
        if (t.termId == "normal_state")
            return {TermResult::Blocked,
                    "normal_state: isAiBadState iterates SingletonBadStateManager's runtime map (0x1beac10)",
                    -1,
                    -1,
                    -1,
                    false,
                    true};
        if (t.termId == "abnormal_state" && param == 0)
            return {TermResult::Blocked,
                    "abnormal_state:0 is isAiBadState (the manager's runtime map)",
                    -1,
                    -1,
                    -1,
                    false,
                    true};
        if ((t.termId == "stup_buff" || t.termId == "stdown_buff") && param != 0)
            return {TermResult::Blocked,
                    t.termId + ": param " + std::to_string(param) +
                        " is a per-stat predicate (1 Hp, 2 Mp, 3 Atk, 4 Def, 5 Intl, 6 Mnd) whose buff ids are unread"};
        const std::vector<const BattleUnitState*> cand = candidates();
        if (cand.empty())
            return arrayUnbuilt
                       ? TermOutcome{TermResult::Blocked, t.termId + ": targetID " + std::to_string(t.targetId) +
                                                              " is a candidate array the host does not build"}
                       : TermOutcome{TermResult::Fail, t.termId + ": targetID " + std::to_string(t.targetId) +
                                                           " -- the array is built and empty"};
        const bool all = t.targetParam == "all";
        int seen = 0, hits = 0;
        for (const BattleUnitState* u : cand)
        {
            ++seen;
            bool hit = false;
            if (t.termId == "abnormal_state")
                hit = u->hasBadState(param);  // the `+0x448` half; the `+0x9e0` reserve list is not carried
            else if (t.termId == "stup_buff" || t.termId == "stdown_buff")
            {
                const BattleUnitBuffList& list = state.buffs(u->enemy, u->slot);
                for (const BattleUnitBuff* b : list.active())
                    if (b != nullptr && (t.termId == "stup_buff" ? b->isUpBuff() : b->isDownBuff()))
                        hit = true;
            }
            else if (t.termId == "rifrect_mode")
            {
                const BattleUnitBuffList& list = state.buffs(u->enemy, u->slot);
                bool has60                     = false;
                for (const BattleUnitBuff* b : list.active())
                    if (b != nullptr && b->id == 60)
                        has60 = true;
                hit = (has60 ? 1 : 0) == param;  // exact equality, not "nonzero == present"
            }
            if (hit)
                ++hits;
        }
        const bool pass = all ? (seen > 0 && hits == seen) : hits > 0;
        return {pass ? TermResult::Pass : TermResult::Fail,
                t.termId + ": " + std::to_string(hits) + "/" + std::to_string(seen) + " candidate(s) match"};
    }
    if (t.termId == "breaking")
    {
        // 0x1be6d48 = `getType()!=1 && byte[+0x1045]!=0 && vcall(0xd38)`: not a player (`getType` 0x1b635fc is 2
        // for a monster, 0x1c32f84 is 1 for a player), plus "has parts data" (our `hasBreak`) and `bp <= 0`.
        if (!self.enemy)
            return {TermResult::Fail, t.termId + ": a player unit (`getType` 1) -- the arm cannot pass"};
        if (!self.hasBreak)
            return {TermResult::Fail, t.termId + ": no parts data (`+0x1045` is 0) -> `isBreak` cannot be true"};
        if (self.bp < 0)
            return {TermResult::Blocked,
                    t.termId +
                        ": parts data present, but `bp` is not carried -- its initial value is "
                        "`MonsterPartsExtStatusMst`+0x28 via `getMaxBp` 0x1b6c650 (enemy_ai.md §22.9)"};
        return {self.bp <= 0 ? TermResult::Pass : TermResult::Fail,
                t.termId + ": bp=" + std::to_string(self.bp) + " (`isBreak` 0x1b6c5d0 is `bp <= 0`)"};
    }
    if (t.termId == "turn_act")
    {
        // 0x1be09fc..0x1be0b50: reject `getActionCount() > 1`; `d = partyTurnCount - record.+0x34`; `lo <= d <= hi`,
        // where the 1..100 draw under 51 applies ONLY inside `lo <= d < hi` (`d == hi` passes outright).
        if (self.actionCount > 1)
            return {TermResult::Fail,
                    t.termId + ": `getActionCount()` is " + std::to_string(self.actionCount) + " (> 1)"};
        int lo = 0, hi = 0;
        if (std::sscanf(t.param.c_str(), "%d,%d", &lo, &hi) != 2)
            return {TermResult::Blocked, t.termId + ": param '" + t.param +
                                             "' is not `lo,hi` -- the client's "
                                             "`parseList` on ',' splits it"};
        // The two sides read different parties (0x1bdffa0 vs 0x1be8a80): this arm reads
        // `getPlayerParty()->getTurnCount()`; the record was stamped from the acting unit's own party.
        const BattleUnitState::AiRecord* rec = findRecord(self, rowIndex);
        const int d                          = state.partyTurnCnt(false) - (rec != nullptr ? rec->lastTurn : 0);
        const int draw = 1 + static_cast<int>(xorshift32(rng) % 100u);  // always drawn: 0x1be0af4 draws even for
        // `d == hi` and discards it, so skipping it would shift the client's RNG stream.
        if (d < lo || d > hi)
            return {TermResult::Fail, t.termId + ":" + t.param + ": d=" + std::to_string(d) + " outside the interval"};
        TermOutcome out;
        out.d    = d;
        out.draw = draw;
        if (d == hi)
        {
            out.result = TermResult::Pass;
            out.note   = t.termId + ": d=" + std::to_string(d) + " == hi (the draw is taken and discarded)";
            return out;
        }
        out.result = draw < 51 ? TermResult::Pass : TermResult::Fail;
        out.note   = t.termId + ": d=" + std::to_string(d) + " draw=" + std::to_string(draw) + " (1..100, <51 passes)";
        return out;
    }
    if (t.termId == "party_alive_num")
    {
        // 0x1be1538: `lo,hi` from the param, then `BattleParty::getAliveCnt()` on the PLAYER party (`[sp+0x18]`,
        // the same slot `turn_act` reads) within the inclusive range: `ccmp w0,w19,#8,le` + `csinc ... lt`.
        int lo = 0, hi = 0;
        if (std::sscanf(t.param.c_str(), "%d,%d", &lo, &hi) != 2)
            return {TermResult::Blocked, t.termId + ": param '" + t.param + "' is not `lo,hi`"};
        int alive = 0;
        for (const BattleUnitState& u : state.party())
            if (u.hp > 0)
                ++alive;
        const bool pass = lo <= alive && alive <= hi;
        return {pass ? TermResult::Pass : TermResult::Fail,
                t.termId + ":" + t.param + ": player party alive " + std::to_string(alive)};
    }
    if (t.termId == "lb_pr_over" || t.termId == "lb_pr_under")
    {
        // 0x1be0478: `getLimitBurstCost()` (vcall 0xa40) + `getLbp()` (vcall 0xf40) through `getPercentEff`; `over` is
        // `>=`. The numerator order is unsettled (the call passes cost, lbp), so `lbp` is read as a percent of cost.
        const int pct   = self.lbpMax > 0 ? static_cast<int>(self.lbp * 100 / self.lbpMax) : 0;
        const bool over = t.termId == "lb_pr_over";
        const bool pass = over ? pct >= param : pct < param;
        return {pass ? TermResult::Pass : TermResult::Fail,
                t.termId + ":" + t.param + ": lbp " + std::to_string(pct) + "% of " + std::to_string(self.lbpMax)};
    }
    if (t.termId == "join_party")
    {
        // 0x1be399c: `getCallReinforceFlg()` (vcall 0x1430, slot 646) — `tst w0,#1; csinc ... eq` sets the flag when
        // the bit is SET, i.e. the term passes for a called reinforcement.
        return {TermResult::Blocked,
                "join_party: `getCallReinforceFlg` (slot 646) is not carried — this host has no reinforcement slot"};
    }
    if (t.termId.rfind("outside_field", 0) == 0)
    {
        // 0x1be4b30: one value from three bytes compared to `list[0]` — 0 if attracted (`+0xa80`), else 1 if the
        // skill-jump is enabled (`[+0x4f8]->+0x21`) or `isTargetSelect` (`+0xf38`), else 0.
        const int want  = std::atoi(t.param.c_str());
        const int value = self.attracted ? 0 : ((self.skillJump || self.targetSelect) ? 1 : 0);
        return {value == want ? TermResult::Pass : TermResult::Fail, t.termId + ":" + t.param + ": value " +
                                                                         std::to_string(value) +
                                                                         (self.attracted      ? " (attracted)"
                                                                          : self.skillJump    ? " (skill-jump)"
                                                                          : self.targetSelect ? " (target-select)"
                                                                                              : " (none)")};
    }
    // The element family (physics_* 0x1be3b00 / magic_* 0x1be41e0): the target's RECEIVED-DAMAGE list (`+0x1110`)
    // with `getDamageType()` 1/2 and `isElem(n)`; targetId 1 = `getMyParty()`, so ANY member may satisfy it.
    {
        struct ElemArm
        {
            const char* name;
            int damageType;
            int elemId;
        };
        static const ElemArm kArms[] = {
            {"physics_fire", 1, 1},
            {"physics_ice", 1, 2},
            {"physics_thunder", 1, 3},
            {"physics_water", 1, 4},
            {"physics_aero", 1, 5},
            {"physics_quake", 1, 6},
            {"physics_light", 1, 7},
            {"physics_dark", 1, 8},
            {"magic_fire", 2, 1},
            {"magic_ice", 2, 2},
            {"magic_thunder", 2, 3},
            {"magic_water", 2, 4},
            {"magic_aero", 2, 5},
            {"magic_quake", 2, 6},
            {"magic_light", 2, 7},
            {"magic_dark", 2, 8},
            // elemId 0 = "no element": `*_elem_none` 0x1be4120 tests `ReceivedDamageInfo::isElemNone()` where its
            // siblings test `isElem(n)`; both spellings exist, and `*_none_lb` reaches these by the alias above.
            {"physics_elem_none", 1, 0},
            {"magic_elem_none", 2, 0},
            {"physics_none", 1, 0},
            {"magic_none", 2, 0},
            // damageType 3 = "either, by the SKILL": 0x1be5d38 tests `vcall+0x70 == 3` (= `getSkillDmgType`, the
            // pre-expansion 3 "both") where its siblings test the expanded `damageType` 1/2.
            {"physics_and_magic_elem_fire", 3, 1},
            {"physics_and_magic_elem_ice", 3, 2},
            {"physics_and_magic_elem_thunder", 3, 3},
            {"physics_and_magic_elem_water", 3, 4},
            {"physics_and_magic_elem_aero", 3, 5},
            {"physics_and_magic_elem_quake", 3, 6},
            {"physics_and_magic_elem_light", 3, 7},
            {"physics_and_magic_elem_dark", 3, 8},

        };
        // `_lb` = the same element predicate AND `getActionType() == 6` (vtable slot 12 = the limit command;
        // 27 sites) -- `enemy_ai.md` §22.13. Not an alias: the conjunct is real.
        std::string elemName = t.termId;
        if (elemName.size() > 3 && elemName.compare(elemName.size() - 3, 3, "_lb") == 0)
            elemName.resize(elemName.size() - 3);
        const bool lbOnly  = elemName != t.termId;
        const ElemArm* arm = nullptr;
        for (const ElemArm& a : kArms)
            if (elemName == a.name)
                arm = &a;
        if (arm != nullptr)
        {
            const std::vector<BattleUnitState>& own = self.enemy ? state.enemies() : state.party();
            const std::vector<BattleUnitState>& foe = self.enemy ? state.party() : state.enemies();
            const int bit                           = 1 << arm->elemId;
            const auto matches                      = [&](const BattleUnitState& u) {
                for (const BattleUnitState::ReceivedDamage& d : u.receivedDamages)
                    if ((arm->damageType == 3 ? d.skillDmgType == 3 : d.damageType == arm->damageType) &&
                        (!lbOnly || d.actionType == 6) &&
                        (arm->elemId == 0 ? d.elemMask == 0 : (d.elemMask & bit) != 0))
                        return true;
                return false;
            };
            // Candidates (0x2f42a10): 0/1 = `this` alone, 4 = the whole own party, 5 = the other; `targetParam`
            // "all" requires every candidate, otherwise one is enough.
            if (t.targetId != 0 && t.targetId != 1 && t.targetId != 4 && t.targetId != 5)
                return arrayUnbuilt
                           ? TermOutcome{TermResult::Blocked, t.termId + ": targetID " + std::to_string(t.targetId) +
                                                                  " is a candidate array the host does not build"}
                           : TermOutcome{TermResult::Fail, t.termId + ": targetID " + std::to_string(t.targetId) +
                                                               " -- the array is built and empty"};
            const bool all                           = t.targetParam == "all";
            const std::vector<BattleUnitState>& side = t.targetId == 4 ? own : (t.targetId == 5 ? foe : own);
            const bool selfOnly                      = t.targetId == 0 || t.targetId == 1;
            int seen = 0, hits = 0;
            const auto visit = [&](const BattleUnitState& u) {
                ++seen;
                if (matches(u))
                    ++hits;
            };
            if (selfOnly)
                visit(self);
            else
                for (const BattleUnitState& u : side)
                    visit(u);
            const bool pass = all ? (seen > 0 && hits == seen) : hits > 0;
            return {pass ? TermResult::Pass : TermResult::Fail,
                    t.termId + ": " + std::to_string(hits) + "/" + std::to_string(seen) +
                        " candidate(s) with damageType " + std::to_string(arm->damageType) + " element " +
                        std::to_string(arm->elemId) + (all ? " (all required)" : "")};
        }
    }
    // The damage counters (`total_damage_over` 0x1be2ee0, `turn_damage_over_new` 0x1be6c20, `turn_damage_over`
    // 0x1be6b58) read the unit's own `getTotalDamage` / `getTurnTotalDamage` with three different comparisons.
    if (t.termId == "total_damage_over" || t.termId == "turn_damage_over_new" || t.termId == "turn_damage_over")
    {
        const long long v = t.param.empty() ? 0 : std::atoll(t.param.c_str());
        const bool strict = t.termId == "turn_damage_over";  // that arm alone is `>`, the other two are `>=`
        const bool total  = t.termId == "total_damage_over";
        return perUnit([&](const BattleUnitState& u) {
            const long long d = total ? u.totalDamage : u.turnTotalDamage;
            return strict ? d > v : d >= v;
        });
    }
    if (t.termId == "party_members")
    {
        // 0x1be0f48: `BattleParty::getAliveCnt()` on the unit's own party, `== param`.
        int n                                    = 0;
        const std::vector<BattleUnitState>& side = self.enemy ? state.enemies() : state.party();
        for (const BattleUnitState& u : side)
            if (u.hp > 0)
                ++n;
        const bool pass = n == param;
        return {pass ? TermResult::Pass : TermResult::Fail,
                "party_members: own party " + std::to_string(n) + " == " + std::to_string(param)};
    }
    if (t.termId == "elem")
    {
        // 0x1be2e64 compares `getElement()` (MonsterUnit/BattleCharacter slot 279) to the param. The host carries no
        // unit element, so this stays Blocked rather than being guessed from a skill's mask.
        return {TermResult::Blocked, "elem: the unit's own element is not carried (MonsterUnit::getElement)"};
    }
    if (t.termId == "limited_act")
    {
        // Per CANDIDATE: the record lives on the unit (`[x25+0x638]`), not on the caster.
        return perUnit([&](const BattleUnitState& u) {
            const BattleUnitState::AiRecord* rec = findRecord(u, rowIndex);
            return (rec ? rec->count : 0) < param;
        });
    }
    if (t.termId == "hp_under" || t.termId == "hp_over")
    {
        // Raw HP (the client's `hp_under/over`), with the client's `[unit+0x9d8]` reserve damage noted: the host
        // carries no pending-damage term for the AI, so this is the raw comparison and the note says so.
        const bool under = t.termId == "hp_under";
        return perUnit([&](const BattleUnitState& u) { return under ? (u.hp < param) : (u.hp > param); });
    }
    if (t.termId == "skill")
    {
        // 1-BASED (`sub x9,x9,#1` at 0x1be0180, PROVEN -- §22.10); `param == 0` is `getBattleRandom(0,count-1)`.
        // HOLDS iff the item exists, `getSkillID() != 0`, `+0x310 != 0xe`; the commit is `+0x358`/`+0x338`.
        int slot = 0;
        if (param == 0)
        {
            if (self.skills.empty())
                return {TermResult::Fail,
                        "skill:" + t.param + ": the random draw's domain is EMPTY -- this unit carries no skill"};
            slot = static_cast<int>(xorshift32(rng) % self.skills.size());
        }
        else
            slot = param - 1;
        if (slot < 0 || static_cast<std::size_t>(slot) >= self.skills.size())
            return {TermResult::Fail, "skill:" + t.param + ": the unit's list has " +
                                          std::to_string(self.skills.size()) + " entr(y|ies) -- no slot " +
                                          std::to_string(param) + " (1-based)"};
        const long long id = self.skills[static_cast<std::size_t>(slot)];
        if (id == 0)
            return {TermResult::Fail, "skill:" + t.param + ": slot " + std::to_string(slot + 1) +
                                          " holds skill id 0 (the client's `getSkillID() == 0` guard)"};
        TermOutcome out;
        out.result            = TermResult::Pass;
        out.selectedSkillSlot = slot;
        out.note = "skill:" + t.param + (param == 0 ? " (random draw)" : "") + ": SELECTS '" + std::to_string(id) +
                   "' at slot " + std::to_string(slot + 1) + " (the client's own +0x358/+0x338 write)";
        return out;
    }
    if (t.termId == "hp_pr_under" || t.termId == "hp_pr_over")
    {
        // The client's percent form: the same integer percent `getPercentEff` prints, compared strictly.
        const bool und = t.termId == "hp_pr_under";
        return perUnit([&](const BattleUnitState& u) {
            const int pct = u.hpMax > 0 ? static_cast<int>(u.hp * 100 / u.hpMax) : 0;
            return und ? pct < param : pct > param;
        });
    }
    if (t.termId == "lb_pr_under" || t.termId == "lb_pr_over")
        return {TermResult::Blocked, t.termId + ": the LB-gauge percent form is unmodelled here"};
    if (t.termId == "flg_on" || t.termId == "flg_off")
    {
        // `BattleUnit+0xb38 + (param-1)*4`, one-based: `flg_on:20` reads the slot the action pair `(20,1)` wrote.
        if (param < 1 || static_cast<std::size_t>(param) > self.aiFlags.size())
            return {TermResult::Fail, t.termId + ":" + t.param + " is outside the 185-int flag array"};
        const bool on   = t.termId == "flg_on";
        TermOutcome out = perUnit([&](const BattleUnitState& u) {
            const int v = u.aiFlags[static_cast<std::size_t>(param - 1)];
            return on ? v != 0 : v == 0;
        });
        // The VALUE goes into the note: a flag disagreement with the client is otherwise unreadable (a stale flag, a
        // wrong index and a missing write all look identical from the verdict alone).
        for (std::size_t k = 0; k < self.aiFlags.size(); ++k)
            if (static_cast<int>(k) == param - 1)
                out.note += " [self.aiFlags[" + std::to_string(k) + "]=" + std::to_string(self.aiFlags[k]) + "]";
        return out;
    }
    if (beforeTurn)
    {
        // `before_turn_hit_attack` (0x1be2dcc): `vcall 0x12a0` on the CANDIDATE (`+0x958`-ward), tested
        // `p == 0 ? v == 0 : p == 1 ? v > 0 : false`, ORed over the candidate set.
        if (t.termId == "before_turn_hit_attack")
        {
            const int p                                      = std::atoi(t.param.c_str());
            const std::vector<const BattleUnitState*> picked = candidates();
            if (picked.empty())
                return arrayUnbuilt
                           ? TermOutcome{TermResult::Blocked, t.termId + ": targetID " + std::to_string(t.targetId) +
                                                                  " is a candidate array the host does not build"}
                           : TermOutcome{TermResult::Fail, t.termId + ": targetID " + std::to_string(t.targetId) +
                                                               " -- the array is built and empty"};
            for (const BattleUnitState* u : picked)
            {
                const long long v = u->turnAttackDamage;
                const bool passes = p == 0 ? v == 0 : (p == 1 ? v > 0 : false);
                if (passes)
                    return {TermResult::Pass, t.termId + ":" + t.param + ": " + (u->enemy ? "E" : "P") +
                                                  std::to_string(u->slot) + " has taken " + std::to_string(v) +
                                                  " damage this turn (`+0x958`)"};
            }
            return {TermResult::Fail, t.termId + ":" + t.param + ": no candidate matches (`+0x958`)"};
        }
        // The coarse family scans the CANDIDATE's `+0xe98` for a type (mg=2, sm=4, attack=0, ab=3, lb=6) -- see
        // `0x1be12ac` (`ldr [x8,#0xe98]` on the element); the arrays are the term's `targetId`, not "my side".
        int want = -1;
        if (t.termId == "before_turn_mg")
            want = 2;
        else if (t.termId == "before_turn_sm")
            want = 4;
        else if (t.termId == "before_turn_attack")
            want = 0;
        else if (t.termId == "before_turn_ab")
            want = 3;
        else if (t.termId == "before_turn_lb")
            want = 6;
        if (want >= 0)
        {
            const std::vector<const BattleUnitState*> picked = candidates();
            if (picked.empty())
                return arrayUnbuilt
                           ? TermOutcome{TermResult::Blocked, t.termId + ": targetID " + std::to_string(t.targetId) +
                                                                  " is a candidate array the host does not build"}
                           : TermOutcome{TermResult::Fail, t.termId + ": targetID " + std::to_string(t.targetId) +
                                                               " -- the array is built and empty"};
            for (const BattleUnitState* u : picked)
                for (int type : u->actionTypes)
                    if (type == want)
                        return {TermResult::Pass, t.termId + ": saw action type " + std::to_string(want) + " in " +
                                                      (u->enemy ? "E" : "P") + std::to_string(u->slot)};
            return {TermResult::Fail, t.termId + ": no action type " + std::to_string(want) + " since the last turn"};
        }
        // A `before_turn_<family>_<kind>` name falls through to the fine block below; the coarse `want < 0` path
        // used to sit HERE and return Blocked, which is why that whole family never ran.
    }
    // The FINE `before_turn_<family>_<kind>` family reads the RECEIVED-action list (`BattleUnit+0x1108`) instead:
    // family from the action's `+0x330`, kind from the skill's `BattleUnitSkill::getSkillType` (slot 30).
    if (t.termId.rfind("before_turn_", 0) == 0)
    {
        int family             = -1;
        int kind               = -1;  // 1 attack · 3 heal · 4 support (the values the arms compare)
        const std::string rest = t.termId.substr(std::string("before_turn_").size());
        if (rest == "limit_attack")
            family = 6;
        else if (rest == "guard")  // `before_turn_guard` has no kind; guard is action type 1
            family = 1;
        else
        {
            const std::size_t us  = rest.find('_');
            const std::string fam = us == std::string::npos ? rest : rest.substr(0, us);
            const std::string knd = us == std::string::npos ? std::string() : rest.substr(us + 1);
            if (fam == "magic")
                family = 2;
            else if (fam == "special")
                family = 3;
            else if (fam == "beast")
                family = 4;
            else if (fam == "item")
                family = 5;
            if (knd == "attack")
                kind = 1;
            else if (knd == "heal")
                kind = 3;
            else if (knd == "support")
                kind = 4;
        }
        if (family < 0)
            return {TermResult::Blocked, t.termId + " -- arm unread (hit_attack uses a different field)"};
        // `0x1be3270` reads `[x21+0x1108]` -- the CANDIDATE's received list, the term's `targetId` array again.
        bool sawFamily                                   = false;
        const std::vector<const BattleUnitState*> picked = candidates();
        if (picked.empty())
            return arrayUnbuilt
                       ? TermOutcome{TermResult::Blocked, t.termId + ": targetID " + std::to_string(t.targetId) +
                                                              " is a candidate array the host does not build"}
                       : TermOutcome{TermResult::Fail, t.termId + ": targetID " + std::to_string(t.targetId) +
                                                           " -- the array is built and empty"};
        for (const BattleUnitState* u : picked)
            for (const BattleUnitState::ReceivedAction& ra : u->receivedActions)
                if (ra.type == family)
                {
                    sawFamily = true;
                    if (kind < 0 || ra.kind == kind)
                        return {TermResult::Pass, t.termId + ": received action family " + std::to_string(family) +
                                                      " kind " + std::to_string(ra.kind) + " in " +
                                                      (u->enemy ? "E" : "P") + std::to_string(u->slot)};
                }
        if (sawFamily)
            return {TermResult::Blocked, t.termId +
                                             ": family matched but the skill's `skillType` is not recorded "
                                             "(BattleUnitSkill::getSkillType 0x1b3e6a4 chain)"};
        return {TermResult::Fail, t.termId + ": no received action of family " + std::to_string(family)};
    }
    // `*_skill_use_possible` (`getAiSkillList` 0x1beb79c): the list comes from the magic/ability id lists
    // (`+0xc00`/`+0xc08`), which are EMPTY for a monster (`getMagicList` 0x1c2f58c) -- so the arm is FALSE.
    if (t.termId == "atk_skill_use_possible" || t.termId == "support_skill_use_possible" ||
        t.termId == "heal_skill_use_possible" || t.termId == "abnormal_state_heal_skill_use_possible" ||
        t.termId == "lb_skill_use_possible" || t.termId == "beast_skill_use_possible")
    {
        if (!self.enemy)
            return {TermResult::Blocked,
                    t.termId + ": the magic/ability id lists are player state the host does not model"};
        return {TermResult::Fail, t.termId +
                                      ": the candidate list is empty -- `getMagicList` 0x1c2f58c returns an "
                                      "empty string for a monster and the monster-skill ids are in no list it reads"};
    }

    return {TermResult::Blocked, "term '" + t.termId + "' -- arm unread", -1, -1, -1, true};
}

std::vector<const BattleUnitState*> candidatesFor(int actTarget, const BattleUnitState& self, const BattleState& state)
{
    // `searchAiTarget` 0x1be8b3c's own switch: 1 = the unit's party (vcall 0x890), 2/5/6/7 = the other party
    // (vcall 0x898), 4 = `{this}`; 3/8/9/10 = the action's stored list `+0xfa8`, which this host does not carry.
    std::vector<const BattleUnitState*> out;
    const auto party = [&](bool enemies) {
        for (const BattleUnitState& u : enemies ? state.enemies() : state.party())
            out.push_back(&u);
    };
    switch (actTarget)
    {
    case 1:
        party(self.enemy);  // the unit's OWN party -- 396 rows, the self-side arm
        break;
    case 2:
    case 5:
    case 6:
    case 7:
        party(!self.enemy);  // the other party -- arm 2 alone is 27,846 rows, a monster attacking
        break;
    case 4:
        out.push_back(&self);  // `{this}` -- 11,785 rows; the PARTY arms are 1/5, and 1 used to be SELF here
        break;
    default:  // 3/8/9/10: `[unit+0xfa8]`, the skill's own target list, is not carried here
        break;
    }
    return out;
}

// `getSkillTargetList` 0x1bc8280, the pool `actTarget == -1` asks for: the skill's `mainTargetType` (its row's
// `targetCode` through StrToInt). 1 = other party, 2 = my party, 3 = self, 4/6 = both, 5 = my party minus self.
std::vector<const BattleUnitState*> skillTargetList(const BattleUnitState& self,
                                                    const BattleState& state,
                                                    int mainTargetType)
{
    std::vector<const BattleUnitState*> out;
    const auto add = [&](bool enemies) {
        for (const BattleUnitState& u : enemies ? state.enemies() : state.party())
            out.push_back(&u);
    };
    switch (mainTargetType)
    {
    case 1:
        add(!self.enemy);
        break;
    case 2:
        add(self.enemy);
        break;
    case 3:
        out.push_back(&self);
        break;
    case 4:
    case 6:
        add(self.enemy);
        add(!self.enemy);
        break;
    case 5:
        add(self.enemy);
        out.erase(std::remove(out.begin(), out.end(), &self), out.end());
        break;
    default:  // absent from the client's switch too
        break;
    }
    return out;
}

// `searchAiTarget`'s metric families: `_max` keeps the biggest, `_min` the smallest, first-best on a tie.
int searchMetric(const std::string& term, bool& wantMax)
{
    static const struct
    {
        const char* name;
        int metric;
        bool max;
    } kArms[] = {
        {"hp_max", 0, true},  {"hp_min", 0, false},  {"mp_max", 1, true},   {"mp_min", 1, false},
        {"atk_max", 2, true}, {"atk_min", 2, false}, {"def_max", 3, true},  {"def_min", 3, false},
        {"int_max", 4, true}, {"int_min", 4, false}, {"mind_max", 5, true}, {"mind_min", 5, false},
    };
    for (const auto& a : kArms)
        if (term == a.name)
        {
            wantMax = a.max;
            return a.metric;
        }
    return -1;
}

long long statOf(const BattleUnitState& u, int metric)
{
    switch (metric)
    {
    case 0:
        return u.hp;
    case 1:
        return u.mp;
    case 2:
        return u.atk;
    case 3:
        return u.def;
    case 4:
        return u.mag;  // the client's INTL
    case 5:
        return u.spr;  // the client's MND
    default:
        return 0;
    }
}

// `searchAiTarget`'s candidate filter: state 0xc/0xe, HP <= 0, and bad state 8 only when NOT a BattleCharacter
// (`0x1be8e10` gates it on vcall 0xc48). Its `+0x954`/`+0x955`/`+0x577`, SkillJump and `getAttracted` terms are absent.
void dropUnpickable(std::vector<const BattleUnitState*>& list)
{
    list.erase(std::remove_if(list.begin(), list.end(),
                              [](const BattleUnitState* u) {
        const bool erased   = u->state == 0xe || u->state == 0xc;
        const bool badState = !u->enemy && u->hasBadState(8);  // `isBattleCharacter` == our party side
        return u->hp <= 0 || erased || badState;
    }),
               list.end());
}
}  // namespace

namespace
{
std::map<std::string, int> s_blockedTerms;
long long s_termsEvaluated = 0;
long long s_termsPassed    = 0;
long long s_termsFailed    = 0;
long long s_termsBlocked   = 0;
}  // namespace

void battleAiResetTermStats()
{
    s_blockedTerms.clear();
    s_termsEvaluated = 0;
    s_termsPassed    = 0;
    s_termsFailed    = 0;
    s_termsBlocked   = 0;
}

/** One line per term CALL, so the client's own stream has a counterpart to be diffed against. `result` is `1` pass,
 *  `0` fail, `?` blocked -- an unmodelled arm must not read as a disagreement. */
void aiTermLine(const BattleUnitState& self,
                const BattleState& state,
                const HostAiTerm& t,
                const TermOutcome& o,
                int rowIndex)
{
    static const char* path = std::getenv("PROBE_AI_TERMS");
    if (path == nullptr || *path == '\0')
        return;
    std::ofstream out(path, std::ios::app);
    // `row` is the walk's own row index (1-based). Without it a stream records term NAMES only, and names cannot
    // tell you HOW MANY rows a decision walked -- the gap an independent term stream caught on the 1110503 run.
    out << "TERM turn=" << state.turnCnt() << " side=" << (self.enemy ? "E" : "P") << " unit=" << self.slot
        << " row=" << (rowIndex + 1) << " term=" << t.termId << " param=" << (t.param.empty() ? "?" : t.param)
        << " result="
        << (o.result == TermResult::Pass   ? "1"
            : o.result == TermResult::Fail ? "0"
                                           : "?");
    if (!o.note.empty())
    {
        // the note carries the VALUE behind the verdict (a flag's slot value, a candidate count, a draw); without it a
        // disagreement names the arm but not the reason
        std::string note = o.note;
        for (char& c : note)
            if (c == ' ')
                c = '|';
        out << " note=" << (note.size() > 140 ? note.substr(0, 140) : note);
    }
    if (o.d >= 0)
        out << " d=" << o.d;
    if (o.draw >= 0)
        out << " draw=" << o.draw;
    out << "\n";
    out.flush();
}

std::string battleAiTermStatsLine()
{
    std::string out = std::to_string(s_termsEvaluated) + " term call(s): " + std::to_string(s_termsPassed) + " pass, " +
                      std::to_string(s_termsFailed) + " fail, " + std::to_string(s_termsBlocked) + " blocked";
    if (!s_blockedTerms.empty())
    {
        out += " (";
        bool first = true;
        for (const auto& kv : s_blockedTerms)
        {
            if (!first)
                out += ", ";
            first = false;
            out += kv.first + " x" + std::to_string(kv.second);
        }
        out += ")";
    }
    return out;
}

// Every `F_AI_MST` row through THIS file's `evalTerm`, once (`PROBE_AI_CENSUS=1`); the coverage number is a
// by-product of the deciding code, not a doc count. Why that matters: `enemy_ai.md` §22.13.
void battleAiCensus(const BattleState& state, int* rowsOut, int* termsOut, int* blockedRowsOut)
{
    battleAiResetTermStats();
    const std::vector<BattleUnitState>& enemies = state.enemies();
    if (enemies.empty())
    {
        printf("AICENSUS: no enemy in the state -- nothing to stand in for the acting unit\n");
        return;
    }
    BattleUnitState self = enemies.front();  // a copy: the census must not disturb the unit's real memory
    self.aiRecords.clear();
    unsigned rng = 1;  // the arms that draw (a few) are counted, not replayed; a fixed seed keeps it stable
    int rows = 0, terms = 0, blockedRows = 0, unreadRows = 0, subUnreadRows = 0, noAction = 0;
    int unreadReachable = 0, subUnreadReachable = 0;
    // Which aiIds our own content can put on the field: a gap no mission can spawn is a different fact from one we
    // could run into, and the two used to be a single number.
    const std::set<std::string> reachable = reachableAiIds();
    std::map<std::string, int> blockedByArm, unreadByArm, subUnreadByArm;
    std::map<std::string, std::string> exampleAiId, exampleNote;
    std::map<std::string, int> ids;
    forEachAiRow([&](const std::string& aiId, const HostAiRow& row) {
        ++rows;
        ++ids[aiId];
        bool rowBlocked = false, rowUnread = false, rowSub = false;
        const auto walk = [&](const std::vector<HostAiTerm>& list) {
            for (const HostAiTerm& t : list)
            {
                const TermOutcome o = evalTerm(t, self, state, 0, rng);
                // the tally is keyed by a NAME: a blank term is a case of its own, not an empty backtick
                const std::string armName = t.termId.empty() ? std::string("(empty term slot)") : t.termId;
                ++terms;
                if (o.result == TermResult::Blocked)
                {
                    ++blockedByArm[armName];
                    if (o.unread)
                        ++unreadByArm[armName];
                    if (o.subUnread)
                        ++subUnreadByArm[armName];
                    if (exampleAiId.find(armName) == exampleAiId.end())
                        exampleAiId[armName] = aiId;
                    if (exampleNote.find(armName) == exampleNote.end())
                        exampleNote[armName] = o.note;  // WHY it blocked, not just that it did
                    rowBlocked = true;
                    rowUnread  = rowUnread || o.unread;
                    rowSub     = rowSub || o.subUnread;
                }
            }
        };
        walk(row.partyTerms);
        walk(row.actTerms);
        if (rowBlocked)
            ++blockedRows;
        if (rowUnread)
        {
            ++unreadRows;
            if (reachable.count(aiId) != 0)
                ++unreadReachable;
        }
        if (rowSub)
        {
            ++subUnreadRows;
            if (reachable.count(aiId) != 0)
                ++subUnreadReachable;
        }
        if (row.actionName.empty())
            ++noAction;
    });
    printf(
        "AICENSUS: rows=%d termCalls=%d aiIds=%zu blockedRows=%d unreadRows=%d reachableUnreadRows=%d "
        "subUnreadRows=%d reachableSubUnreadRows=%d noActionRow=%d\n",
        rows, terms, ids.size(), blockedRows, unreadRows, unreadReachable, subUnreadRows, subUnreadReachable, noAction);
    printf("AICENSUS: of the blocked rows, %d are UNREAD ARMS (state-independent) -- the rest found no state here\n",
           unreadRows);
    for (const auto& kv : unreadByArm)
        printf("AICENSUS: unread arm `%s` x%d (first aiId %s)\n", kv.first.c_str(), kv.second,
               exampleAiId[kv.first].c_str());
    for (const auto& kv : subUnreadByArm)
        printf("AICENSUS: sub-arm unread `%s` x%d (first aiId %s)\n", kv.first.c_str(), kv.second,
               exampleAiId[kv.first].c_str());
    for (const auto& kv : blockedByArm)
        if (unreadByArm.find(kv.first) == unreadByArm.end() && subUnreadByArm.find(kv.first) == subUnreadByArm.end())
            printf("AICENSUS: state-blocked arm `%s` x%d (first aiId %s) -- %s\n", kv.first.c_str(), kv.second,
                   exampleAiId[kv.first].c_str(), exampleNote[kv.first].c_str());
    if (rowsOut != nullptr)
        *rowsOut = rows;
    if (termsOut != nullptr)
        *termsOut = terms;
    if (blockedRowsOut != nullptr)
        *blockedRowsOut = blockedRows;
}

BattleAiDecision battleAiDecide(BattleUnitState& self, BattleState& state, unsigned seed)
{
    BattleAiDecision d;
    // `autoCmdInput` 0x1bbf7ac calls `setAiTargetList` (slot 0xde8) only when `buffList.exist(0x35)` and
    // `badStateList.isBadState(6)` are BOTH false; `+0x954 != 0` is a second no-AI path, not carried.
    {
        const BattleUnitBuffList& own = state.buffs(self.enemy, self.slot);
        bool buff35                   = false;
        for (const BattleUnitBuff* b : own.active())
            if (b != nullptr && b->id == 0x35)
                buff35 = true;
        if (buff35 || self.hasBadState(6))
        {
            d.gated = true;
            d.why   = std::string("the client's `autoCmdInput` gate (0x1bbf7ac): ") +
                      (buff35 ? "buff 0x35" : "bad state 6") +
                      " -- the AI is not consulted, so no row is walked and no action is issued";
            return d;
        }
    }
    // A viewing aid, never state: `PROBE_AI_ID=<id>` walks a different row set for THIS unit, so an arm that
    // only certain AI ids carry (`*_skill_use_possible` lives on 500000001..4) can be exercised on our content.
    static const std::string aiOverride = envStr("PROBE_AI_ID", "");
    static bool saidOverride            = false;
    if (!aiOverride.empty() && self.enemy && !saidOverride)
    {
        saidOverride = true;
        printf("PROBE_AI_ID: the enemy's aiId '%s' is overridden to '%s' for this run (the row set follows)\n",
               self.aiId.c_str(), aiOverride.c_str());
    }
    const std::string aiId            = aiOverride.empty() || !self.enemy ? self.aiId : aiOverride;
    const std::vector<HostAiRow> rows = aiRows(aiId);
    d.why = "aiId='" + aiId + "' (the host's own field) -> " + std::to_string(rows.size()) +
            " `F_AI_MST` row(s), walked in FILE ORDER (`getPriority` has zero call sites in the client)";
    if (rows.empty())
    {
        d.why +=
            "; no row to walk -- nothing happens. NOTE: `F_MONSTER_PARTS_MST` (WW) is not decoded here, so "
            "whether the WW client would give this part a different `8a6gAwN9` is UNRESOLVED";
        return d;
    }
    // The client draws from the battle's own RNG (`[this+0xe58]->random(1,100)`, the `0x1f44618` family).
    unsigned rng = seed == 0u ? 0x9e3779b9u : seed;
    int traced   = 0;
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        const HostAiRow& row = rows[i];
        const int rowIndex   = static_cast<int>(i);
        std::string line     = "row " + std::to_string(i + 1) + "/" + std::to_string(rows.size()) + ": ";
        bool skip            = false;
        std::string reason;

        // 3. every party-act term, then every act term (the client ANDs them; both lists are walked).
        int selectedSlot = -1;  // the `skill` arm's selection, if a term made one
        for (const HostAiTerm& t : row.partyTerms)
        {
            const TermOutcome o = evalTerm(t, self, state, rowIndex, rng);
            aiTermLine(self, state, t, o, rowIndex);
            ++s_termsEvaluated;
            ++(o.result == TermResult::Pass   ? s_termsPassed
               : o.result == TermResult::Fail ? s_termsFailed
                                              : s_termsBlocked);
            if (o.result == TermResult::Blocked)
                ++s_blockedTerms[t.termId];
            if (o.selectedSkillSlot >= 0)
                selectedSlot = o.selectedSkillSlot;
            line += "party[" + t.termId + "] " + o.note + " · ";
            if (o.result != TermResult::Pass)
            {
                skip   = true;
                reason = "party term " + t.termId + " " + (o.result == TermResult::Fail ? "false" : "BLOCKED");
                break;
            }
        }
        if (!skip)
            for (const HostAiTerm& t : row.actTerms)
            {
                const TermOutcome o = evalTerm(t, self, state, rowIndex, rng);
                aiTermLine(self, state, t, o, rowIndex);
                ++s_termsEvaluated;
                ++(o.result == TermResult::Pass   ? s_termsPassed
                   : o.result == TermResult::Fail ? s_termsFailed
                                                  : s_termsBlocked);
                if (o.result == TermResult::Blocked)
                    ++s_blockedTerms[t.termId];
                if (o.selectedSkillSlot >= 0)
                    selectedSlot = o.selectedSkillSlot;
                line += "act[" + t.termId + "] " + o.note + " · ";
                if (o.result != TermResult::Pass)
                {
                    skip   = true;
                    reason = "act term " + t.termId + " " + (o.result == TermResult::Fail ? "false" : "BLOCKED");
                    break;
                }
            }

        // 6. the self check (0x1bceda8 / 0x1bc9838) on the unit's OWN list -- `partyBuffs(slot)` read a PLAYER's
        // for an enemy, latent only because `canBeDamaged` ignores its argument while `canBeMoved` does not.
        const BattleUnitBuffList& ownBuffs = state.buffs(self.enemy, self.slot);
        if (!skip && !BattleTurn::unitCanBeDamaged(self, ownBuffs))
        {
            skip   = true;
            reason = "canBeDamaged() false";
        }
        if (!skip && !BattleTurn::unitCanBeMoved(self, ownBuffs))
        {
            skip   = true;
            reason = "canBeMoved() false";
        }
        if (skip)
        {
            if (traced < 4)
                printf("TURN:     %s-> skip (%s)\n", line.c_str(), reason.c_str());
            else if (traced == 4)
                printf("TURN:     ... further rows skipped (the trace keeps the first four)\n");
            ++traced;
            continue;
        }

        // 7. the percent roll: `random(1,100) > trunc(getPercent)` skips the row. `PROBE_AI_ROLL=<1..100>` pins
        // it -- an A/B aid: the client seeds its own state from /dev/urandom, so the SHAPE compares, not the rolls.
        static const int pinnedRoll = []() {
            const char* e = std::getenv("PROBE_AI_ROLL");
            return e != nullptr ? std::atoi(e) : 0;
        }();
        const int roll = pinnedRoll > 0 ? pinnedRoll : 1 + static_cast<int>(xorshift32(rng) % 100u);
        const int pct  = static_cast<int>(row.percent);  // the client truncates (`trunc([row+0x90])`)
        if (roll > pct)
        {
            if (traced < 4)
                printf("TURN:     %spercent %.2f (roll %d > %d -> SKIP)\n", line.c_str(), row.percent, roll, pct);
            else if (traced == 4)
                printf("TURN:     ... further rows skipped (the trace keeps the first four)\n");
            ++traced;
            continue;
        }

        // 8-9. the action, then the target. A matched row ENDS the walk (`setAiTargetList` 0x1bdf688: a match sets
        // `w20 = 8` and returns; only the no-match `w20 == 0xa` loops). `wait`/`turn_end` are matches too -- 9/10.
        const bool endRow = (row.actionName == "wait" || row.actionName == "turn_end");
        d.decided         = !endRow;
        d.endTurn         = endRow;
        d.rowIndex        = rowIndex;
        d.actionName      = row.actionName;
        d.percent         = row.percent;
        d.roll            = roll;
        d.why += "\nTURN:     " + line + "percent " + std::to_string(pct) + " (roll " + std::to_string(roll) +
                 " -> PASS) · action `" + row.actionRaw + "`";
        if (endRow)
            d.why += " -> the client's own state " + std::string(row.actionName == "wait" ? "9" : "10") +
                     " (no action; the walk STOPS here)";
        else
        {
            // `skill@-1,...` -- every ActionID slot unset -- means "the ACTIVE skill", the value the `skill` term
            // selected above (`[unit+0x358]`); no selection falls to slot 0, and the trace names which one decided.
            d.skillIndex        = selectedSlot;
            d.skillSlotFromTerm = selectedSlot >= 0;
            if (selectedSlot < 0)
                d.why +=
                    "\nTURN:     no `skill` term selected a skill -- the row names none, so the consumer uses slot 0 "
                    "(`" +
                    row.actionRaw + "`)";
            d.actTarget = row.actTarget;
        }

        std::vector<const BattleUnitState*> cand =
            endRow ? std::vector<const BattleUnitState*>{} : candidatesFor(row.actTarget, self, state);
        if (!endRow && row.actTarget == -1)
        {
            // `-1` = the skill's own pool, keyed on `[unit+0x358]` -- the skill the `skill` TERM selected.
            const bool haveSlot = selectedSlot >= 0 && static_cast<std::size_t>(selectedSlot) < self.skills.size();
            if (haveSlot)
            {
                const MonsterSkillRow ms = monsterSkillRow(self.skills[static_cast<std::size_t>(selectedSlot)]);
                if (ms.found)
                {
                    const int mt = std::atoi(ms.targetCode.c_str());
                    cand         = skillTargetList(self, state, mt);
                    d.why += "\nTURN:     actTarget -1 -> skill " + std::to_string(ms.id) + " `" + ms.targetCode +
                             "` (mainTargetType " + std::to_string(mt) + ")";
                }
            }
        }
        const std::size_t found = cand.size();
        dropUnpickable(cand);
        if (!endRow && cand.empty())
        {
            d.why +=
                "\nTURN:     actTarget " + std::to_string(row.actTarget) +
                " resolved no target (`-1`: no skill at `+0x358`, no skill ROW for it, or a `targetCode` that maps "
                "to no arm; 3/8/9/10: `[unit+0xfa8]` is not carried; or every candidate was unpickable)";
            recordFor(self, rowIndex).count += 1;
            recordFor(self, rowIndex).lastTurn = state.partyTurnCnt(self.enemy);
            return d;
        }
        const BattleUnitState* target = nullptr;
        bool wantMax                  = false;
        int matched                   = -1;  // >= 0 when a filtering search ran: how many candidates passed
        const int metric              = row.searchTermId == "random" ? -1 : searchMetric(row.searchTermId, wantMax);
        if (!endRow && row.searchTermId == "random")
            target = cand[xorshift32(rng) % cand.size()];
        else if (!endRow && metric >= 0)
        {
            for (const BattleUnitState* u : cand)  // the FIRST best wins a tie, as the client's strict compare does
                if (target == nullptr || (wantMax ? statOf(*u, metric) > statOf(*target, metric)
                                                  : statOf(*u, metric) < statOf(*target, metric)))
                    target = u;
        }
        else if (!endRow && (row.searchTermId == "disp_order" || row.searchTermId == "stup_buff" ||
                             row.searchTermId == "stdown_buff" || row.searchTermId == "good_status" ||
                             row.searchTermId == "bad_status" || row.searchTermId == "refrect_up" ||
                             row.searchTermId == "hp_pr_over" || row.searchTermId == "hp_pr_under"))
        {
            // The FILTER family (a predicate per candidate, not a ranking): see §22.3 for the eight arms' sites.
            std::vector<const BattleUnitState*> keep;
            for (const BattleUnitState* u : cand)
            {
                const BattleUnitBuffList& list = state.buffs(u->enemy, u->slot);
                bool anyUp = false, anyDown = false, refl = false;
                for (const BattleUnitBuff* b : list.active())
                {
                    if (b == nullptr)
                        continue;
                    if (b->id == 60)
                        refl = true;
                    anyUp   = anyUp || b->isUpBuff();
                    anyDown = anyDown || b->isDownBuff();
                }
                const int pct = u->hpMax > 0 ? static_cast<int>(u->hp * 100 / u->hpMax) : 0;
                bool ok       = false;
                if (row.searchTermId == "disp_order")
                    ok = u->dispOrder == row.searchTermParam;
                else if (row.searchTermId == "stup_buff")
                    ok = row.searchTermParam == 0 && anyUp;
                else if (row.searchTermId == "stdown_buff")
                    ok = row.searchTermParam == 0 && anyDown;
                else if (row.searchTermId == "good_status")
                    ok = u->badStates.empty();
                else if (row.searchTermId == "bad_status")
                    ok = row.searchTermParam == 0 ? !u->badStates.empty() : u->hasBadState(row.searchTermParam);
                else if (row.searchTermId == "refrect_up")
                    ok = (refl ? 1 : 0) == row.searchTermParam;
                else if (row.searchTermId == "hp_pr_over")
                    ok = pct >= row.searchTermParam;
                else
                    ok = pct < row.searchTermParam;  // hp_pr_under
                if (ok)
                    keep.push_back(u);
            }
            matched = static_cast<int>(keep.size());
            if (keep.empty() && row.searchTermId == "disp_order")
            {
                std::string seen;
                for (const BattleUnitState* u : cand)
                    seen += " " + std::string(u->enemy ? "E" : "P") + std::to_string(u->slot) + "=" +
                            std::to_string(u->dispOrder);
                d.why += "\nTURN:     disp_order:" + std::to_string(row.searchTermParam) + " matched none of" + seen;
            }
            if (!keep.empty())
                target = keep[xorshift32(rng) % keep.size()];
        }
        if (!endRow && target == nullptr)
        {
            d.why += matched == 0
                         ? "\nTURN:     search `" + row.searchTermId + "` matched none of " + std::to_string(found) +
                               " -- NO target resolved"
                         : "\nTURN:     search term '" + row.searchTermId +
                               "' is not modelled (the row still counts as decided, as the client's commit does)";
            recordFor(self, rowIndex).count += 1;
            recordFor(self, rowIndex).lastTurn = state.partyTurnCnt(self.enemy);
            return d;
        }
        if (target != nullptr)
        {
            d.targetSlot      = target->slot;
            d.targetIsOwnSide = (target->enemy == self.enemy);  // the client's 1/4 arms are the own side
            d.why += "\nTURN:     actTarget " + std::to_string(row.actTarget) +
                     (metric >= 0    ? " + search `" + row.searchTermId + "` -> best of " + std::to_string(found)
                      : matched >= 0 ? " + search `" + row.searchTermId + "` -> " + std::to_string(matched) +
                                           " matched of " + std::to_string(found) + ", draw"
                                     : " + search `random:` -> uniform draw of " + std::to_string(found)) +
                     " -> slot " + std::to_string(target->slot) + " '" + target->name + "'" +
                     (d.targetIsOwnSide ? " (OWN SIDE -- the issue path has no destination for it)" : "");
        }
        // 6 (commit). `addAIExecuteList` 0x1be89cc counts the row (increment above, which `limited_act` reads);
        // the (slot,value) pairs are the script's flag writes (0x1bdef18): 26..35 count, the rest store.
        for (const auto& pair : row.actionPairs)
        {
            if (pair.first < 1 || static_cast<std::size_t>(pair.first) > self.aiFlags.size())
                continue;
            int& f = self.aiFlags[static_cast<std::size_t>(pair.first - 1)];
            // Two increment ranges, read from the two loops in `setAiTargetList`: slots 26..35 (0x1bdef18) and
            // 91..150 (0x1bdf1a0); every other slot stores.
            const bool counts = (pair.first >= 26 && pair.first <= 35) || (pair.first >= 91 && pair.first <= 150);
            f                 = counts ? (pair.second != 0 ? f + 1 : 0) : pair.second;
        }
        if (!row.actionPairs.empty())
        {
            std::string flags;
            for (int k = 0; k < 25; ++k)
                if (self.aiFlags[static_cast<std::size_t>(k)] != 0)
                    flags +=
                        " " + std::to_string(k + 1) + "=" + std::to_string(self.aiFlags[static_cast<std::size_t>(k)]);
            printf("TURN:     AI flags now:%s\n", flags.empty() ? " (none)" : flags.c_str());
        }
        recordFor(self, rowIndex).count += 1;
        recordFor(self, rowIndex).lastTurn = state.partyTurnCnt(self.enemy);
        return d;
    }

    d.why += "\nTURN:     every row was skipped -- the client leaves the unit with no action (its `w20 == 0xa` exit)";
    return d;
}

void battleAiTurnInit(BattleUnitState& self)
{
    // FIRST the reset: `initTurn` zeroes `+0xb60..+0xb87` (block[10..19] = flags 11..20 and timer 0) and
    // `+0xbb0..+0xbc3` (block[30..34] = flags 31..35) for the opening side's units -- per-turn state, not damage.
    for (int i = 10; i <= 19; ++i)
        self.aiFlags[static_cast<std::size_t>(i)] = 0;
    for (int i = 30; i <= 34; ++i)
        self.aiFlags[static_cast<std::size_t>(i)] = 0;
    // THEN the five guards, in order: `+0xb88` (timer 1) and `+0xb8c` (timer 2) compare against 1 and 0; the
    // three after them all `>= 1`. Base 19 is the timer view, 24 the counter view.
    auto bump = [&self](int index, bool needPositive) {
        int& v = self.aiFlags[static_cast<std::size_t>(index)];
        if (needPositive ? v > 0 : v >= 1)
            ++v;
    };
    bump(20, false);  // timer 1, `+0xb88`: `v >= 1`
    bump(21, true);   // timer 2, `+0xb8c`: `v > 0`
    bump(22, false);  // timer 3, `+0xb90`: `v >= 1`
    bump(23, false);  // timer 4, `+0xb94`: `v >= 1`
    bump(24, false);  // counter 0, `+0xb98`: `v >= 1`
}
