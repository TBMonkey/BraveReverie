// BattleStartQueue.cpp -- see the header for the client's rules, the staged pieces and the trace's meaning.

#include "BattleStartQueue.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

#include "BattleContent.h"  // xorshift32 -- the host's one battle RNG (exposed there for this second user)
#include "MainScene.h"      // the Axmol umbrella (the project convention)

namespace
{
// `MST_PROCESS_PASSIVE_TYPE_EXPLAIN_LONG_103` = "[Start of Battle] / Auto-Ability" -- the only proc id that
// arms this queue. `catch` any other value is read and counted, never armed (the client's own filter).
constexpr int kAutoAbilityProcId = 103;

// The client's `csel` at 0x1bd3cf0 picks 3 or 8 off vcall slot 0x8b0 (identity unresolved) and a third path
// writes 2. The host writes 3 and the trace labels it STAGED.
constexpr int kActionTypeFired = 3;

constexpr int kMaxPasses = 64;  // a runaway guard only: every attempt removes, so passes are bounded by the
                                // instance count. Hitting it prints loudly rather than looping.

struct Row
{
    char side   = 'P';
    int slot    = 0;
    int procId  = 0;
    int skillId = 0;
    int param1  = 0;
    int param2  = 0;
    int chance  = 100;
    int line    = 0;
};

std::string trimmed(const std::string& s)
{
    const std::size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos)
        return std::string();
    const std::size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::vector<std::string> splitCommas(const std::string& s)
{
    std::vector<std::string> out;
    std::string cur;
    for (const char c : s)
    {
        if (c == ',')
        {
            out.push_back(trimmed(cur));
            cur.clear();
        }
        else
            cur.push_back(c);
    }
    out.push_back(trimmed(cur));
    return out;
}

/** The fixture rows, comments stripped. Reports a missing file rather than arming nothing quietly. */
std::vector<Row> readFixture(const std::string& path, int& rowCount, int& badLines)
{
    std::vector<Row> rows;
    rowCount = 0;
    badLines = 0;
    std::ifstream in(path);
    if (!in.good())
    {
        printf("TURNQUEUE: fixture '%s' could not be opened -- nothing armed\n", path.c_str());
        return rows;
    }
    std::string line;
    int lineNo = 0;
    while (std::getline(in, line))
    {
        ++lineNo;
        const std::size_t hash = line.find('#');
        if (hash != std::string::npos)
            line = line.substr(0, hash);
        line = trimmed(line);
        if (line.empty())
            continue;
        const std::vector<std::string> f = splitCommas(line);
        if (f.size() < 3 || f[0].empty())
        {
            printf("TURNQUEUE: fixture line %d has %zu field(s), need at least side,slot,procId -- skipped\n", lineNo,
                   f.size());
            ++badLines;
            continue;
        }
        Row r;
        r.line    = lineNo;
        r.side    = static_cast<char>(std::toupper(static_cast<unsigned char>(f[0][0])));
        r.slot    = std::atoi(f[1].c_str());
        r.procId  = std::atoi(f[2].c_str());
        r.skillId = f.size() > 3 ? std::atoi(f[3].c_str()) : 0;
        r.param1  = f.size() > 4 ? std::atoi(f[4].c_str()) : 0;
        r.param2  = f.size() > 5 ? std::atoi(f[5].c_str()) : 0;
        r.chance  = f.size() > 6 ? std::atoi(f[6].c_str()) : 100;
        rows.push_back(r);
        ++rowCount;
    }
    return rows;
}

/** The pass order -- the ONE rule the research could not settle (see the header's STAGED note). */
std::vector<BattleUnitState*> walkOrder(BattleState& state, bool block)
{
    std::vector<BattleUnitState*> out;
    const int nP = static_cast<int>(state.party().size());
    const int nE = static_cast<int>(state.enemies().size());
    if (block)
    {
        for (int i = 1; i <= nP; ++i)
            if (BattleUnitState* u = state.playerSlot(i))
                out.push_back(u);
        for (int i = 1; i <= nE; ++i)
            if (BattleUnitState* u = state.enemySlot(i))
                out.push_back(u);
    }
    else
    {
        const int n = std::max(nP, nE);
        for (int i = 1; i <= n; ++i)
        {
            if (i <= nP)
                if (BattleUnitState* u = state.playerSlot(i))
                    out.push_back(u);
            if (i <= nE)
                if (BattleUnitState* u = state.enemySlot(i))
                    out.push_back(u);
        }
    }
    return out;
}

/** "P1" / "E2" -- the fixture's key, which is also how every trace line names a unit. */
std::string unitKey(const BattleUnitState& u)
{
    return std::string(u.enemy ? "E" : "P") + std::to_string(u.slot);
}
}  // namespace

int BattleStartQueue::arm(BattleState& state, const std::string& fixturePath)
{
    int rowsRead = 0, badLines = 0;
    const std::vector<Row> rows = readFixture(fixturePath, rowsRead, badLines);

    printf("TURNQUEUE: arm -- %d row(s) from %s\n", rowsRead, fixturePath.c_str());
    printf(
        "TURNQUEUE:   the arm source is AUTHORED (this fixture): the host has no passive list, and our "
        "content carries no proc-103 passive -- see AX-118\n");
    printf(
        "TURNQUEUE:   filter: procId == %d only ([Start of Battle] Auto-Ability; "
        "`BattleUnitPassive::getList` 0x1c18124 compares `BattlePassiveParam::getProcID()`)\n",
        kAutoAbilityProcId);

    // The client rebuilds the list from scratch on every arm (`removeAllObjects` 0x1bd3a38).
    const std::vector<BattleUnitState*> all = walkOrder(state, true);
    for (BattleUnitState* u : all)
    {
        u->battleStart.clear();
        u->battleStartActive = false;
    }

    int armed = 0;
    for (const Row& r : rows)
    {
        BattleUnitState* unit = r.side == 'E' ? state.enemySlot(r.slot) : state.playerSlot(r.slot);
        if (unit == nullptr)
        {
            printf("TURNQUEUE:   line %d: side %c slot %d -- no such unit, skipped\n", r.line, r.side, r.slot);
            continue;
        }
        if (r.procId != kAutoAbilityProcId)
        {
            printf("TURNQUEUE:   line %d: %s procId=%d -- read and NOT armed (the client's filter)\n", r.line,
                   unitKey(*unit).c_str(), r.procId);
            continue;
        }
        BattleStartParam p;
        p.skillId  = r.skillId;
        p.param1   = r.param1;
        p.param2   = r.param2;
        p.chance   = r.chance;
        p.armed    = true;  // `mov w27,#1` at 0x1bd3ad4 -> `strb w27,[x23,#0x4d]`
        p.armOrder = static_cast<int>(unit->battleStart.size());
        unit->battleStart.push_back(p);
        ++armed;
    }

    // The arm table, per unit, in arm order -- the LIFO expectation is readable straight off it: the LAST
    // line for a unit is the FIRST to fire.
    printf("TURNQUEUE:   armed %d instance(s); per unit, in arm order (the last one fires first):\n", armed);
    for (BattleUnitState* u : all)
    {
        if (u->battleStart.empty())
            continue;
        printf("TURNQUEUE:     %s:", unitKey(*u).c_str());
        for (const BattleStartParam& p : u->battleStart)
            printf(" [%d] skill=%d params=(%d,%d) chance=%d", p.armOrder, p.skillId, p.param1, p.param2, p.chance);
        printf("\n");
    }
    return armed;
}

int BattleStartQueue::run(BattleState& state, bool block, unsigned seed)
{
    const int nowTurnBefore = state.nowTurn();
    const int turnCntBefore = state.turnCnt();

    printf("TURNQUEUE: drain -- mode=%s%s\n", block ? "block" : "alternate",
           block ? " (party by party: the alliance variant the research could read)"
                 : " (sides alternating per unit -- a STAND-IN for the client's unresolved sort-tag order, §9)");
    printf(
        "TURNQUEUE:   roll: the client's own inclusive `getRandom(1,100) <= chance` (0x1f44618, fcmp/b.ls); "
        "host generator xorshift32, seed=%u (PROBE_PRETURN_SEED)\n",
        seed);
    printf(
        "TURNQUEUE:   gates NOT consulted this slice (the host has no such list, so nothing is refused -- "
        "the client's own answer with empty lists): bad states {5,8,6,3}; nullify buffs {0x35,0x36,0x3d}\n");

    unsigned rng = seed == 0u ? 0x9e3779b9u : seed;
    int passes = 0, fired = 0, attempts = 0, refused = 0, skipped = 0;
    bool anyPending = true;
    while (anyPending && passes < kMaxPasses)
    {
        anyPending = false;
        ++passes;
        printf("TURNQUEUE:   pass %d\n", passes);
        for (BattleUnitState* u : walkOrder(state, block))
        {
            if (u->battleStart.empty())
                continue;
            // TAIL-FIRST: the last-armed instance is the next candidate (0x1bd3c70 starts at the end).
            BattleStartParam& p = u->battleStart.back();
            ++attempts;
            if (!p.armed)
            {
                // The client's `ldrb w8,[x20,#0x4d]; cbz w8` skip: the instance is passed over, not removed.
                ++skipped;
                printf(
                    "TURNQUEUE:     %s [%d] skill=%d -- armed flag 0: skipped (the client's `cbz`, left in "
                    "place)\n",
                    unitKey(*u).c_str(), p.armOrder, p.skillId);
                anyPending = true;
                continue;
            }
            const int roll = 1 + static_cast<int>(xorshift32(rng) % 100u);
            if (roll > p.chance)
            {
                // The client removes on the fail paths examined; the enumeration is not complete (header note).
                ++refused;
                printf("TURNQUEUE:     %s [%d] skill=%d -- roll=%d > chance=%d: NOT fired (instance removed)\n",
                       unitKey(*u).c_str(), p.armOrder, p.skillId, roll, p.chance);
                u->battleStart.pop_back();
                anyPending = true;
                continue;
            }
            // THE FIRE. The client's own write-back: the action type `+0x330`, the state via
            // `changeState(3,false)`, and the instance leaves the list.
            u->actionType        = kActionTypeFired;
            u->state             = 3;
            u->battleStartActive = true;
            u->battleStart.pop_back();
            ++fired;
            anyPending = true;
            printf(
                "TURNQUEUE:     %s [%d] skill=%d params=(%d,%d) -- roll=%d <= chance=%d: FIRED "
                "(actionType=%d STAGED: the client's `csel` 0x1bd3cf0 picks 3 or 8 off vcall 0x8b0, "
                "identity unresolved; state 3 = `changeState(3,false)`; the instance is out of the list)\n",
                unitKey(*u).c_str(), p.armOrder, p.skillId, p.param1, p.param2, roll, p.chance, kActionTypeFired);
        }
        if (passes >= kMaxPasses)
            printf(
                "TURNQUEUE:   pass limit %d reached -- the drain did NOT converge (instances left: report "
                "above)\n",
                kMaxPasses);
    }

    const int nowTurnAfter = state.nowTurn();
    const int turnCntAfter = state.turnCnt();
    printf("TURNQUEUE: counter -- nowTurn %d -> %d, turnCnt %d -> %d (%s)\n", nowTurnBefore, nowTurnAfter,
           turnCntBefore, turnCntAfter,
           (nowTurnBefore == nowTurnAfter && turnCntBefore == turnCntAfter)
               ? "unchanged: nothing in the host advances a turn, and the client's own gate holds it while a "
                 "list is non-empty -- `BattleManager::checkTurn` 0x1b0a7d8 refuses on either party's "
                 "`isBattleStartAbility` or `isRevivedAbility`, and on pending damage"
               : "MOVED -- that would be a bug this slice: no transition exists here");
    printf(
        "TURNQUEUE: drain done -- %d instance(s) fired, %d refused by the roll, %d skipped by the armed "
        "flag, in %d pass(es) over %d attempt(s)\n",
        fired, refused, skipped, passes, attempts);

    // THE `initTurn` GATE, both ways -- the audit's refuted polarity, exercised rather than trusted.
    printf(
        "TURNQUEUE: initTurn gate (the client's rule, `BattleUnit::initTurn` 0x1ba9eac -- polarity fixed by "
        "the 2026-10-11 audit: `0x1ba9f38 ldr x8,[x19,#0xa50]` / `cbz -> changeState` / `0x1ba9f40 ldrb "
        "w8,[x8,#0x4d]` / `cbz w8 -> SKIP`)\n");
    printf(
        "TURNQUEUE:   truth table: no active param -> action-ready (state 2); active param armed -> "
        "action-ready; active param spent (armed=0) -> WITHHELD\n");
    for (const char* side : {"P", "E"})
    {
        const bool enemy = side[0] == 'E';
        const int n      = static_cast<int>(enemy ? state.enemies().size() : state.party().size());
        for (int i = 1; i <= n; ++i)
        {
            const BattleUnitState* u = enemy ? state.enemySlot(i) : state.playerSlot(i);
            if (u == nullptr)
                continue;
            // Host model (header): a FIRED instance stays active with its armed flag cleared, so a firing
            // unit is the withheld case. The rule is the binary's; this lifecycle is ours, and the line says so.
            const bool ready = actionReadyAtTurnInit(u->battleStartActive, /*armed=*/false);
            printf("TURNQUEUE:   %s: active=%s -> %s%s\n", unitKey(*u).c_str(),
                   u->battleStartActive ? "yes (the host's model: the fired instance stays active with armed=0)" : "no",
                   ready ? "action-ready (state 2)" : "WITHHELD (a spent param suppresses it)",
                   u->battleStartActive ? " [the RULE is the binary's; the host's active-param lifecycle is a "
                                          "MODEL -- see the header]"
                                        : "");
        }
    }
    return fired;
}

bool BattleStartQueue::actionReadyAtTurnInit(bool paramActive, bool armed)
{
    // `if (activeParam == NULL || activeParam[0x4d] != 0) changeState(this, 2, false);` -- the polarity
    // the audit corrected (`turn_order_re.md` §9.1; §7.17's formula was right, its prose was not).
    return !paramActive || armed;
}
