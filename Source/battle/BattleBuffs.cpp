// BattleBuffs.cpp -- the status (buff / debuff) layer: the client's shape, the address of every rule and what it
// deliberately does not claim are in the header; nothing here is invented, each function names its instruction.
// Why its own module: `BattleUnitBuff` / `BattleUnitBuffList` are the client's own classes, and the shared damage
// cores (`statTotalWithBuffs`, the element compositions, `applyStatusTokens`) sit beside `DamageCalc`'s draw.
// Not here: the passive list (`BattlePassives`), the owner's fields (`BattleState`), the draw's generator.
// Rules and evidence: the client's status rules, each traced at its site. OURS: `actorSlot` (the host's slot id), the
// `params` split on ',' (the client's separator is unread), and one shared RNG draw so a seed reproduces a run.
// NOT modelled: the formula's own modifier sources, the field effect, the morale bar, the bad-state floor.

#include "BattleBuffs.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "BattlePassives.h"      // elementCoefficientPer reads the passive lists 91-94
#include "BattleState.h"         // the owner's fields (the resist gate reads the owner's own list)
#include "DamageCalc.h"          // `damageDraw1To100()` -- `judgePercent`'s draw, one generator for the whole battle
#include "BattleFieldEffects.h"  // the field singleton the element ladder reads
#include "BattleUnitTick.h"      // `reportUnported` -- the TFA tail's named stand-in

namespace
{
/** `getParam(i)` is a bounds-checked `StrToInt` in the client; the host's params are strings for the same reason
 *  (a token can be non-numeric), parsed on demand -- an empty/garbage token reads 0, as the client's does. */
int strToInt(const std::string& s)
{
    if (s.empty())
        return 0;
    return std::atoi(s.c_str());
}

/** The client's `setParamsCsv` splits the string into the vector `getParam(i)` indexes. The SEPARATOR is not
 *  read (the header says so); ',' is the one the name and the appliers' single-value form both agree with. */
std::vector<std::string> splitParams(const std::string& csv)
{
    std::vector<std::string> out;
    std::string cur;
    for (char c : csv)
    {
        if (c == ',')
        {
            out.push_back(cur);
            cur.clear();
        }
        else
            cur.push_back(c);
    }
    if (!cur.empty() || !csv.empty())
        out.push_back(cur);
    return out;
}

/** `getEvaluation()`'s id -> parameter-index exceptions, from the second read (the audit corrected the first): 0
 *  by default; `215` goes through the client's 64-bit parser, and the index is what matters to the host. */
int evaluationIndex(int id)
{
    switch (id)
    {
    case 200:
        return 7;
    case 201:
        return 3;
    case 202:
        return 5;
    case 203:
        return 3;
    case 215:
        return 1;
    case 218:
        return 6;
    case 219:
        return 4;
    case 287:
        return 8;
    case 382:
        return 2;
    case 384:
        return 4;
    case 5009:
        return 0;
    case 5010:
        return 4;
    case 5011:
        return 4;
    default:
        return 0;
    }
}

/** The evaluation table's rowtype==2 id set -- GENERATED: the client's 409 x 20-byte rows
 *  at 0x2f3f774 (`getTableIndex` 0x1b7d950 BY BUFF ID, `getEvaluation` 0x1b7e254 reads `[+4]`); only these negate. */
constexpr int kEvaluationRowType2[] = {
    5,    6,    7,    8,    10,   31,   32,   33,   34,   35,   36,   37,   38,   53,   54,   61,   216,  216,  216,
    216,  216,  216,  216,  216,  216,  216,  217,  217,  217,  217,  217,  217,  217,  217,  217,  217,  220,  222,
    223,  224,  225,  226,  227,  228,  229,  230,  255,  256,  257,  258,  259,  260,  261,  262,  263,  264,  265,
    266,  267,  268,  269,  270,  271,  272,  273,  274,  275,  276,  277,  278,  287,  288,  289,  290,  291,  292,
    293,  294,  303,  304,  305,  306,  307,  308,  309,  310,  319,  320,  321,  322,  323,  324,  325,  326,  335,
    336,  337,  338,  339,  340,  341,  342,  344,  345,  346,  347,  348,  349,  350,  351,  352,  353,  354,  355,
    356,  357,  358,  359,  360,  378,  1004, 1005, 1006, 1007, 5009, 5024, 5025, 5026, 5027, 5028, 5029, 5030, 5031,
    5048, 5049, 5050, 5051, 5052, 5053, 5054, 5055, 5056, 5057, 5058, 5059, 5060, 5061, 5062, 5063,
};
constexpr int kEvaluationRowType2Count = sizeof(kEvaluationRowType2) / sizeof(kEvaluationRowType2[0]);

/** The same table's rowtype==1 id set -- what `BattleUnitBuff::isUpBuff` 0x1b7e09c tests (`[+4] == 1`); its
 *  sibling `isDownBuff` 0x1b7e0f4 tests `== 2` (the set above). Same generation, same table. */
constexpr int kRowType1[] = {
    1,    2,    3,    4,    9,    12,   13,   14,   15,   16,   17,   18,   19,   20,   21,   22,   23,   24,   25,
    26,   27,   28,   29,   30,   39,   40,   41,   42,   47,   49,   50,   51,   52,   55,   57,   58,   62,   63,
    64,   65,   66,   67,   68,   69,   70,   71,   72,   73,   74,   75,   76,   77,   78,   79,   80,   81,   82,
    83,   84,   85,   86,   87,   88,   89,   90,   91,   92,   93,   94,   95,   96,   97,   98,   99,   100,  102,
    200,  204,  205,  206,  207,  208,  209,  219,  221,  231,  232,  233,  234,  235,  236,  237,  238,  239,  240,
    241,  242,  243,  244,  245,  246,  247,  248,  249,  250,  251,  252,  253,  254,  279,  280,  281,  282,  283,
    284,  285,  286,  295,  296,  297,  298,  299,  300,  301,  302,  311,  312,  313,  314,  315,  316,  317,  318,
    327,  328,  329,  330,  331,  332,  333,  334,  343,  361,  362,  363,  364,  365,  366,  367,  368,  369,  370,
    371,  372,  373,  374,  375,  376,  377,  382,  384,  385,  1000, 1001, 1002, 1003, 1008, 1009, 1010, 1011, 1012,
    1013, 1014, 1015, 1016, 1017, 1018, 1019, 1020, 1021, 1022, 1023, 1024, 1025, 1026, 1027, 1028, 1029, 1030, 1031,
    1032, 1033, 1034, 1035, 1036, 1037, 1038, 1039, 1040, 1041, 1042, 1043, 1044, 1045, 1046, 1047, 5001, 5002, 5003,
    5004, 5005, 5006, 5007, 5008, 5010, 5011, 5012, 5013, 5014, 5015, 5016, 5017, 5018, 5019, 5020, 5021, 5022, 5023,
    5032, 5033, 5034, 5035, 5036, 5037, 5038, 5039, 5040, 5041, 5042, 5043, 5044, 5045, 5046, 5047,
};
constexpr int kRowType1Count = sizeof(kRowType1) / sizeof(kRowType1[0]);

/** `BattleUnitBuff::isSystem` 0x1b7e124 tests the ROW INDEX, not the id: `getTableIndex() == 43`. This is that
 *  row's id (the 43rd row of the same table). */
constexpr int kSystemRowId = 47;

/** `enableLine()` 0x1b802c4: TRUE for exactly these ten ids (`and w0,w8,#1` over an id chain at
 *  0x1b802c8-0x1b80324) -- the families whose params carry a line; `set` gates `setLine(arg6)` on it (0x1b84fec). */
bool enableLineForId(int id)
{
    switch (id)
    {
    case 201:
    case 202:
    case 203:
    case 218:
    case 219:
    case 382:
    case 383:
    case 384:
    case 5010:
    case 5011:
        return true;
    default:
        return false;
    }
}

/** THE RESIST FAMILIES' OWN ID SPACE, and the correction that matters: the family's *value* is
 *  `CSV + list(id = 95 + k) + passive`, so the ids below are the *checked* ids, not the resist ids. */
constexpr int kResistIdBase = 95;

/** The client's `CommonUtils::IntToString` (the int overloads format their value before calling the string
 *  `set`). */
std::string intToString(int v)
{
    return std::to_string(v);
}
}  // namespace

// ---- BattleUnitBuff ------------------------------------------------------------------------------------

int BattleUnitBuff::param(int i) const
{
    if (i < 0 || static_cast<std::size_t>(i) >= params.size())
        return 0;  // the client's own bounds test, 0x1b7dafc-adjacent
    return strToInt(params[static_cast<std::size_t>(i)]);
}

const std::string& BattleUnitBuff::strParam(int i) const
{
    static const std::string empty;
    if (i < 0 || static_cast<std::size_t>(i) >= params.size())
        return empty;
    return params[static_cast<std::size_t>(i)];
}

int BattleUnitBuff::evaluation() const
{
    int v = param(evaluationIndex(id));
    // Two negations: `cneg x20,x20,ne` 0x1b7e254 for a rowtype-2 row (`getTableIndex` 0x1b7d950, BY BUFF ID) whose
    // id is outside 0x1b7e228's bitmap ([287,360], [5048,5063]); `cneg x0,x20,lo` 0x1b7e258 then 361..376 -> twice.
    const bool rowType2 = std::binary_search(kEvaluationRowType2, kEvaluationRowType2 + kEvaluationRowType2Count, id);
    if (rowType2 && !(id >= 287 && id <= 360) && !(id >= 5048 && id <= 5063))
        v = -v;
    if (id >= 361 && id <= 376)
        v = -v;
    return v;
}

int BattleUnitBuff::restTurnCount() const
{
    // `getCopyRestTurn` 0x1b7db14: the shifted form is the packed one; the flag-true branch stored it raw.
    if (decMyTurnFlg)
        return restTurn;
    return restTurn >> 1;
}

std::string BattleUnitBuff::describe() const
{
    char buf[256];
    std::snprintf(buf, sizeof(buf), "id %d type %d params '%s' storedRest %d (count %d, %s) line %d eval %d%s", id,
                  type, paramsCsv.c_str(), restTurn, restTurnCount(), decMyTurnFlg ? "raw" : "packed", line,
                  evaluation(), enable ? "" : " [getEnable()==false]");
    return buf;
}

// ---- the resist gate -----------------------------------------------------------------------------------

int BattleUnitBuffList::resistFamily(int buffId)
{
    // The client's own table at 0x2f41bf1 (index `id - 5`, target = base 0x1b84e30 + entry*4), read byte by
    // byte. Every entry for an id that is not listed below points at the CONSTRUCTION block: no check.
    switch (buffId)
    {
    case 5:
    case 43:
        return 0;  // `getDebuffResistPer(0)`, gimmick `existGimmickType(5,1)`
    case 6:
    case 44:
        return 1;  // (1), gimmick (5,2)
    case 7:
    case 45:
        return 2;  // (2), gimmick (5,3)
    case 8:
    case 10:
    case 46:
        return 3;  // (3), gimmick (5,4) -- the table's own 0x00 entry
    default:
        return -1;
    }
}

int BattleUnitBuffList::debuffResistPer(int family) const
{
    const int resistId = kResistIdBase + family;
    int total          = 0;
    for (const BattleUnitBuff* b : _active)
        if (b->id == resistId)
            total += b->param(0);
    return total;
}

bool BattleUnitBuffList::judgePercent(int per) const
{
    // `BattleUnit::judgePercent(int)` 0x1bab5cc (read whole): the unit's RNG draws 1..100 and the result is
    // `roll <= per` (`fcmp`/`cset w0,ls`). The host draws from the battle's shared generator.
    const int roll = damageDraw1To100();
    const bool hit = roll <= per;
    printf("BATTLEBUFF: judgePercent(%d): roll %d -> %s\n", per, roll, hit ? "RESISTED" : "no resist");
    return hit;
}

// ---- the model -----------------------------------------------------------------------------------------

BattleUnitBuff* BattleUnitBuffList::set(int buffId,
                                        int type,
                                        const std::string& paramsCsv,
                                        int restTurn,
                                        int dispIconTimer,
                                        int line,
                                        bool runResistChecks,
                                        int actorSlot)
{
    // 1. The resist gate. `tbz w8,#0x0,0x1b84f94` (0x1b84e08): the 8th argument false means the whole gate is
    //    skipped -- an applier's own "this always lands".
    if (runResistChecks)
    {
        const int family = resistFamily(buffId);
        if (family >= 0)
        {
            const int per = debuffResistPer(family);
            printf(
                "BATTLEBUFF: id %d is resistable (family %d): the victim's own resist buffs (id %d) give %d "
                "percent -- the `DebuffResists` CSV and the passive term are NOT modelled (BattleUnit::"
                "getDebuffResistPer 0x1bb7e7c adds both)\n",
                buffId, family, kResistIdBase + family, per);
            if (judgePercent(per))
            {
                printf(
                    "BATTLEBUFF: id %d REFUSED -- `mov x27,xzr; b <epilogue>` (0x1b84f5c): `set` returns null "
                    "and NOTHING is constructed\n",
                    buffId);
                return nullptr;
            }
        }
        else
        {
            printf(
                "BATTLEBUFF: id %d is not in the resist table (only 5/43, 6/44, 7/45, 8+10/46 are) -- straight "
                "to construction\n",
                buffId);
        }
    }
    else
    {
        printf("BATTLEBUFF: id %d -- the resist gate is OFF (the 8th argument is false: this always lands)\n", buffId);
    }

    // 2. CONSTRUCTION -- `new BattleUnitBuff` (192 B), then the field writes in the client's order.
    _owned.push_back(std::unique_ptr<BattleUnitBuff>(new BattleUnitBuff()));
    BattleUnitBuff* b = _owned.back().get();
    b->id             = buffId;
    b->type           = type;
    b->paramsCsv      = paramsCsv;
    b->params         = splitParams(paramsCsv);
    // `set` gates `setLine(arg6)` on `enableLine()` (0x1b84fec): only the ten ids whose params carry a line
    // store one; every other id stores NONE (the host encodes that as -1, named in the header).
    b->line          = enableLineForId(buffId) ? line : -1;
    b->dispIconTimer = dispIconTimer;
    b->actorSlot     = actorSlot;
    // The client's own special case: a buff id of 203 sets `setDecMyTurnFlg(true)` (vtable +0x98, 0x1b85004).
    b->decMyTurnFlg = (buffId == 203);

    // 3. The rest turn -- the clamp, then the packing (both at 0x1b85020-0x1b85064).
    int stored = restTurn;
    if (stored > 9998)
        stored = -1;  // `csinv w23,w23,wzr,le` -- above 9998 becomes the "forever" encoding
    if (!b->decMyTurnFlg)
        stored = (stored << 1) | (b->vcall920 ? 0 : 1);  // `bfi #1,#31` with `!unit->vcall(+0x920)`

    b->restTurn = stored;

    // 4. APPEND to ALL, then the derivation (and `onBuffSet`, which the host logs).
    _all.push_back(b);
    printf("BATTLEBUFF: set %s -> ALL=%zu\n", b->describe().c_str(), _all.size());
    printf("BATTLEBUFF: onBuffSet %d (the client's own notify, next to the append)\n", b->id);
    updateActiveList();
    return b;
}

BattleUnitBuff* BattleUnitBuffList::setInts(int buffId,
                                            int type,
                                            int value,
                                            int restTurn,
                                            int dispIconTimer,
                                            int line,
                                            bool runResistChecks,
                                            int actorSlot)
{
    // The int overload the appliers call: the client `IntToString`s its value and reaches the string `set`.
    return set(buffId, type, intToString(value), restTurn, dispIconTimer, line, runResistChecks, actorSlot);
}

bool BattleUnitBuffList::contains(const BattleUnitBuff* b) const
{
    return std::find(_active.begin(), _active.end(), b) != _active.end();
}

std::vector<BattleUnitBuff*> BattleUnitBuffList::activeByType(int type) const
{
    std::vector<BattleUnitBuff*> out;
    for (BattleUnitBuff* b : _active)
        if (b->type == type)
            out.push_back(b);
    return out;
}

void BattleUnitBuffList::updateActiveList()
{
    // 1. snapshot ACTIVE, then clear it (the client keeps the old copy to diff against, 0x1b84728-0x1b84738).
    const std::vector<BattleUnitBuff*> wasActive = _active;
    _active.clear();

    // 2. PRUNE: a buff whose `getEnable()` (vtable +0x50) is false leaves ALL **for good** (0x1b84770).
    for (std::size_t i = 0; i < _all.size();)
    {
        if (!_all[i]->enable)
        {
            printf("BATTLEBUFF: prune -- id %d has getEnable()==false; removed from ALL permanently\n", _all[i]->id);
            _all.erase(_all.begin() + static_cast<long>(i));
        }
        else
            ++i;
    }

    // 3. PER ID -- `getList(ALL, id)` claims the family; the type-7 members are dropped from that copy; the
    //    winners of `getMaxEvaluationBuffList` become ACTIVE (0x1b8479c-0x1b84870).
    std::vector<BattleUnitBuff*> claimed;
    for (BattleUnitBuff* b : _all)
    {
        if (std::find(claimed.begin(), claimed.end(), b) != claimed.end())
            continue;
        std::vector<BattleUnitBuff*> group;
        for (BattleUnitBuff* o : _all)
            if (o->id == b->id)
            {
                group.push_back(o);
                claimed.push_back(o);
            }
        // The type-7 members are removed from the GROUP (a new array in the client -- `getList` is not a view).
        std::vector<BattleUnitBuff*> eligible;
        for (BattleUnitBuff* o : group)
            if (o->type != 7)
                eligible.push_back(o);

        // `getMaxEvaluationBuffList` 0x1b87d58: group by `getLine()`, keep the largest `getEvaluation()`; on an
        // equal evaluation the LARGER `getRestTurn()` wins (0x1b87e60-0x1b87e94).
        std::vector<std::pair<int, BattleUnitBuff*>> perLine;
        for (BattleUnitBuff* o : eligible)
        {
            auto it = std::find_if(perLine.begin(), perLine.end(),
                                   [o](const std::pair<int, BattleUnitBuff*>& p) { return p.first == o->line; });
            if (it == perLine.end())
            {
                perLine.emplace_back(o->line, o);
                continue;
            }
            BattleUnitBuff* cur = it->second;
            if (o->evaluation() > cur->evaluation())
                it->second = o;
            else if (o->evaluation() == cur->evaluation() && o->rawRestTurn() > cur->rawRestTurn())
                it->second = o;
        }
        for (const std::pair<int, BattleUnitBuff*>& p : perLine)
            _active.push_back(p.second);
    }

    // 4. Type 7 bypasses the contest: a second pass over ALL adds every type-7 buff that is not already active
    //    (0x1b84874-0x1b848d0). It is never a contestant, and it is always active.
    for (BattleUnitBuff* b : _all)
        if (b->type == 7 && std::find(_active.begin(), _active.end(), b) == _active.end())
            _active.push_back(b);

    // 5. The deactivated are notified, not removed -- and they keep ageing in ALL.
    for (BattleUnitBuff* b : wasActive)
        if (std::find(_active.begin(), _active.end(), b) == _active.end())
            printf("BATTLEBUFF: onBuffRemove %d -- deactivated (it STAYS in ALL and still ages)\n", b->id);

    printf("BATTLEBUFF: updateActiveList -- ALL=%zu -> ACTIVE=%zu\n", _all.size(), _active.size());
}

void BattleUnitBuffList::update()
{
    // `update` 0x1b845c4's own three conditions, in its own order, then the byte is cleared.
    if (!_all.empty() && _active.empty())
        updateActiveList();
    if (_all.empty() && !_active.empty())
        _active.clear();
    if (_stale)
        updateActiveList();
    _stale = false;
}

void BattleUnitBuffList::decTurn()
{
    // `decTurn` 0x1b85abc -- walks **ALL** (`ldr x0,[x19,#0x28]`), decrements every buff, collects those whose
    // `getRestTurn()` is 0, removes them, sets the stale byte; it does NOT rebuild ACTIVE (the next `update()`).
    std::vector<BattleUnitBuff*> expired;
    for (BattleUnitBuff* b : _all)
    {
        b->decRestTurn(1);
        if (b->rawRestTurn() == 0)
            expired.push_back(b);
    }
    for (BattleUnitBuff* e : expired)
    {
        printf("BATTLEBUFF: expiry -- id %d reached getRestTurn()==0 and left ALL\n", e->id);
        _all.erase(std::find(_all.begin(), _all.end(), e));
    }
    _stale = true;
    printf("BATTLEBUFF: decTurn -- %zu buff(s) ticked, %zu expired; the +0x40 stale byte is now set\n", _all.size(),
           expired.size());
}

// ---- the stat total ------------------------------------------------------------------------------------

float BattleUnitBuffList::elemResist(int elem) const
{
    // `getElemResist` 0x1b86d3c: four passes over the ACTIVE list (the ids elem+22/+30/+5015/+5023),
    // each float-summing `getParam(0)` and truncating to int between passes; returned as float.
    float total = 0.0f;
    for (const int id : {elem + 22, elem + 30, elem + 5015, elem + 5023})
    {
        float sum = 0.0f;
        for (const BattleUnitBuff* b : _active)
            if (b->id == id)
                sum += static_cast<float>(b->param(0));
        total += static_cast<float>(static_cast<int>(sum));
    }
    return total;
}

bool BattleUnitBuffList::counteractUnitStatusResist(int statusId) const
{
    // `getCounteractUnitStatusResist` 0x1b87354 over `convBuffResistDown` 0x1b733c0: status 2..9 ->
    // buff status+221, anything else -> 222; an active buff with that id zeroes the status total.
    const int target = (statusId >= 2 && statusId <= 9) ? statusId + 221 : 222;
    for (const BattleUnitBuff* b : _active)
        if (b->id == target)
            return true;
    return false;
}

int totalElementResist(const BattleUnitState& u,
                       const BattleUnitBuffList& buffs,
                       const std::vector<EquipForPassive>& equip,
                       int elem)
{
    // `getTotalElementResist` 0x1bd64ac, term order exact: percent stage (ONE truncation), beast,
    // equip+VC, passive flat, buff float (truncated on the add), field (state >= 0 only). No clamp.
    const auto at  = [](const int* arr, int e) { return e >= 1 && e <= 8 ? arr[e - 1] : 0; };
    const int base = at(u.ownElemResist, elem);
    const int per  = u.passives.elemResistPer(elem);
    int running =
        static_cast<int>(calcPercent(static_cast<double>(base), static_cast<float>(per)) + static_cast<double>(base));
    running += at(u.beastElemResist, elem);
    running += at(u.equipVcElemResist, elem);
    running += u.passives.elemResist(elem, equip);
    running = static_cast<int>(static_cast<float>(buffs.elemResist(elem)) + static_cast<float>(running));
    if (u.state >= 0)
        running += BattleFieldEffectList::shared().elemResist(elem, !u.enemy);
    unitTick::reportUnported("BattleUnit::getTotalElementResist TFA tail",
                             "0x1bd661c");  // no host TFA/gambit state yet
    return running;
}

int totalStatusResist(const BattleUnitState& u, const BattleUnitBuffList& buffs, int statusId)
{
    // `getTotalStatusResist` 0x1bd2a64: own (bad-state mapped) + beast (direct idx) + equip+VC +
    // passive proc 2; upper clamp 100 BEFORE the counteract zero; lower clamp -100 AFTER the tail.
    const int slot = statusId >= 1 && statusId <= 9 ? statusId - 1 : -1;
    int running    = slot >= 0 ? u.ownStatusResist[slot] : 0;
    running += slot >= 0 ? u.beastStatusResist[slot] : 0;
    running += slot >= 0 ? u.equipVcStatusResist[slot] : 0;
    running += u.passives.statusResist(statusId);
    if (running > 100)
        running = 100;
    if (buffs.counteractUnitStatusResist(statusId))
        running = 0;
    unitTick::reportUnported("BattleUnit::getTotalStatusResist TFA tail", "0x1bd2b80");  // no host TFA/gambit state yet
    if (running < -100)
        running = -100;
    return running;
}

int totalStatusResistDeath(const BattleUnitState& u)
{
    // `getTotalStatusResistDeath` 0x1bd6a10: equip + VC shorts (the snapshot's death term), signed,
    // capped at 100 above; no lower clamp, no other terms.
    return u.deathResistTerm > 100 ? 100 : u.deathResistTerm;
}

long long statTotalWithBuffs(long long total,
                             long long base,
                             float buffPer,
                             long long buffFlat,
                             long long reviseAdd,
                             long long equip,
                             float equipPer,
                             float equipPer2,
                             float badStatePer)
{
    // The client's order (0x1bd4eac-0x1bd50a4): revise add, then the percent + running total, then the flat.
    // `badStatePer` is disease's -10 (`isBadState(7)`; Atk 0x1bd4fa0, Def 0x1bd53f0, Intl 0x1bd57ec, Mnd 0x1bd5bb4).
    total += reviseAdd;
    const float per = buffPer + badStatePer;
    const long long pct =
        (per == 0.0f)
            ? total
            : static_cast<long long>(calcPercent(static_cast<double>(base), per) + static_cast<double>(total));
    // The equipment term -- the client's two percents on the equip FLAT, each step truncated into an integer
    // (`0x1bcbff0/0x1bcc01c` perA, `0x1bcc02c/0x1bcc038` perB): `E = equip -> +equip*perA/100 -> +that*perB/100`.
    long long equipTerm = equip;
    if (equipPer != 0.0f)
        equipTerm =
            static_cast<long long>(calcPercent(static_cast<double>(equip), equipPer) + static_cast<double>(equipTerm));
    if (equipPer2 != 0.0f)
        equipTerm = static_cast<long long>(calcPercent(static_cast<double>(equipTerm), equipPer2) +
                                           static_cast<double>(equipTerm));
    const long long value = pct + equipTerm + buffFlat;
    // The tail (`checkStatusValue` 0x1b4534c-58) is a FLOOR: `max(container-nonempty ? 1 : 0, value)`.
    // Disease is the modelled container; the other per-stat bad-state containers are not modelled.
    const long long floor = (badStatePer != 0.0f) ? 1 : 0;
    return value < floor ? floor : value;
}

// ---- the client's table-driven predicates --------------------------------------------------------------

bool BattleUnitBuff::isUpBuff() const
{
    return std::binary_search(kRowType1, kRowType1 + kRowType1Count, id);
}

bool BattleUnitBuff::isDownBuff() const
{
    return std::binary_search(kEvaluationRowType2, kEvaluationRowType2 + kEvaluationRowType2Count, id);
}

bool BattleUnitBuff::isSystem() const
{
    return id == kSystemRowId;  // `getTableIndex() == 43` -- the row index, which for this table is this id
}

// ---- the removal API -----------------------------------------------------------------------------------

bool BattleUnitBuffList::canRemove(const BattleUnitBuff& b, int mode, bool b1, bool b2, bool b3, bool b4) const
{
    if (b.isSystem() && !b2)
        return false;
    if (b.type == 6 && !b3)
        return false;
    if (b.type == 7 && !b4)
        return false;
    if (b1)
    {
        // The client also requires `isRemoveByDispel()` and `id != 0xcb`; `isRemoveByDispel`'s body is NOT read, so
        // this port REFUSES a b1 removal rather than guessing (only the unported `removeByBuffIdList` passes b1).
        printf("BATTLEBUFF: canRemove(b1) -- the client's `isRemoveByDispel` test is NOT read; refusing\n");
        return false;
    }
    if (mode == 1 && b.isDownBuff())
        return false;
    if (mode == 2 && (b.isUpBuff() || b.id == 0xd7 || b.id == 0x38))
        return false;
    return true;
}

int BattleUnitBuffList::remove(int mode, bool b1, bool b2, bool b3, bool b4, int count)
{
    std::vector<BattleUnitBuff*> picked;
    for (BattleUnitBuff* b : _all)
        if (canRemove(*b, mode, b1, b2, b3, b4))
            picked.push_back(b);
    if (picked.empty())
        return 0;
    if (count > 0 && count < static_cast<int>(picked.size()))
    {
        printf(
            "BATTLEBUFF: remove(count=%d) -- the client picks that many AT RANDOM (`getRandom`, min(count, "
            "matches)); the host takes the first %d and says so (no recorded entry point uses count > 0)\n",
            count, count);
        picked.resize(static_cast<std::size_t>(count));
    }
    for (BattleUnitBuff* b : picked)
    {
        // The client notifies BEFORE it removes (`bl onBuffRemove` 0x1b88834, then the erases).
        printf("BATTLEBUFF: onBuffRemove %d -- via remove(mode %d)\n", b->id, mode);
        _all.erase(std::find(_all.begin(), _all.end(), b));
    }
    updateActiveList();  // `remove`'s own tail branch
    return static_cast<int>(picked.size());
}

int BattleUnitBuffList::removeById(int id)
{
    // The tail is a direct `b updateActiveList` (0x1b8851c) -- this one REBUILDS, it does not use `+0x40`.
    int removed = 0;
    for (std::size_t i = 0; i < _all.size();)
        if (_all[i]->id == id)
        {
            printf("BATTLEBUFF: removeById %d -- leaving ALL (then a rebuild, not the stale byte)\n", id);
            _all.erase(_all.begin() + static_cast<long>(i));
            ++removed;
        }
        else
            ++i;
    if (removed > 0)
        updateActiveList();
    return removed;
}

int BattleUnitBuffList::removeByType(int type, int actorSlot)
{
    int removed = 0;
    for (std::size_t i = 0; i < _all.size();)
        if (_all[i]->type == type && _all[i]->actorSlot == actorSlot)
        {
            printf("BATTLEBUFF: removeByType %d (actor slot %d) -- leaving ALL; the +0x40 stale byte is set\n", type,
                   actorSlot);
            _all.erase(_all.begin() + static_cast<long>(i));
            ++removed;
        }
        else
            ++i;
    if (removed > 0)
        _stale = true;  // 0x1b885d8 `strb w8=1,[x19,#0x40]` -- the rebuild is the next `update()`'s
    return removed;
}

int BattleUnitBuffList::removeByDead()
{
    return remove(/*mode=*/0, /*b1=*/false, /*b2=*/true, /*b3=*/true, /*b4=*/false, /*count=*/0);
}

// ---- the pt=3 applier ----------------------------------------------------------------------------------

int applyStatusTokens(BattleUnitBuffList& list,
                      const std::vector<std::string>& tokens,
                      int type,
                      bool overdriveAction,
                      int actorSlot)
{
    int applied = 0;
    for (int i = 0; i < 4; ++i)
    {
        const int value = (i < static_cast<int>(tokens.size())) ? strToInt(tokens[static_cast<std::size_t>(i)]) : 0;
        if (value == 0)
        {
            printf("BATTLEBUFF: pt=3 stat %d -- value 0 -> NO buff (the client's `cbz w2` returns before `set`)\n",
                   i + 1);
            continue;
        }
        const int id       = (i + 1) + (value > 0 ? 0 : 4) + (overdriveAction ? 999 : 0);
        const int restTurn = (4 < static_cast<int>(tokens.size())) ? strToInt(tokens[4]) : 0;
        const int icon     = (5 < static_cast<int>(tokens.size())) ? strToInt(tokens[5]) : 0;
        printf(
            "BATTLEBUFF: pt=3 stat %d value %+d -> id %d (%s%s), restTurn %d, icon %d; the string `set` receives "
            "runResistChecks=1 (a constant on this path)\n",
            i + 1, value, id, value > 0 ? "up" : "down", overdriveAction ? ", overdrive block" : "", restTurn, icon);
        // The token is stored AS GIVEN: the id carries the direction and the PARAM the sign, so a debuff stores a
        // NEGATIVE param -- what makes id 1 + id 5 sum right and `getEvaluation`'s "more negative is stronger".
        if (list.setInts(id, type, value, restTurn, icon, /*line=*/0, /*runResistChecks=*/true, actorSlot) != nullptr)
        {
            ++applied;
            if (overdriveAction)
                printf("BATTLEBUFF: `BattleUnitState::setOverDriveFlg(true)` -- carried, not executed\n");
        }
    }
    // `pt=3`'s own token count: tokens 4 and 5 are the duration pair, and the arm's extra tokens beyond 5 are
    // the remove-dispel flag's source (`StrToInt(token[6]) == 0`), which is a setter this host does not model.
    if (tokens.size() > 6)
        printf("BATTLEBUFF: token[6] present ('%s') -- the client reads it for `setRemoveDispelFlg`, NOT modelled\n",
               tokens[6].c_str());
    return applied;
}

// ---- the aggregation -----------------------------------------------------------------------------------

namespace
{
/** One pass of the client's per-id sum: every ACTIVE buff with this id, contributing `getParam(0)`, with the
 *  pass's own type-7 requirement. */
int passSum(const std::vector<BattleUnitBuff*>& active, int id, bool type7)
{
    int total = 0;
    for (const BattleUnitBuff* b : active)
        if (b->id == id && (b->type == 7) == type7)
            total += b->param(0);
    return total;
}

/** The four stat getters' shared shape (pt-independent): five passes in the client's own order. */
int statUpPer(const std::vector<BattleUnitBuff*>& active, int upId, int downId, int familyId)
{
    return passSum(active, upId, false) + passSum(active, downId, false) + passSum(active, upId, true) +
           passSum(active, downId, true) + passSum(active, familyId, false);
}
}  // namespace

int BattleUnitBuffList::atkUpPer() const
{
    return statUpPer(_active, 1, 5, 5012);
}

int BattleUnitBuffList::defUpPer() const
{
    return statUpPer(_active, 2, 6, 5013);
}

int BattleUnitBuffList::intlUpPer() const
{
    return statUpPer(_active, 3, 7, 5014);
}

int BattleUnitBuffList::mndUpPer() const
{
    return statUpPer(_active, 4, 8, 5015);
}

namespace
{
/** The flat siblings' shared shape: `getParam(0)` over every ACTIVE buff with this id, as int64. */
long long flatSum(const std::vector<BattleUnitBuff*>& active, int id)
{
    long long total = 0;
    for (const BattleUnitBuff* b : active)
        if (b->id == id)
            total += b->param(0);
    return total;
}

namespace
{
/** The four resist getters' shared body: `getParam(0)` summed over ACTIVE buffs carrying exactly one id. */
int resistSum(const std::vector<BattleUnitBuff*>& active, int id)
{
    int total = 0;
    for (const BattleUnitBuff* b : active)
        if (b->id == id)
            total += b->param(0);
    return total;
}
}  // namespace
}  // namespace

long long BattleUnitBuffList::atkUp() const
{
    return flatSum(_active, 39);
}

long long BattleUnitBuffList::defUp() const
{
    return flatSum(_active, 40);
}

long long BattleUnitBuffList::intlUp() const
{
    return flatSum(_active, 41);
}

long long BattleUnitBuffList::mndUp() const
{
    return flatSum(_active, 42);
}

std::string BattleUnitBuffList::addElementsCsv() const
{
    // The client's own return: a comma-joined flag string, one per element (`getAddElements` 0x1b890e4: the loop
    // variable IS the element number, `add w26,w24,#0x56` = 86+e, e = 1..8 -> ids 87..94).
    std::string out;
    for (int e = 1; e <= 8; ++e)
    {
        bool on = false;
        for (const BattleUnitBuff* b : _active)
            if (b->id == 86 + e)  // 86 + element NUMBER (87..94); buff 88 is ICE, thunder is 89
                on = true;
        if (!out.empty())
            out += ",";
        out += on ? "1" : "0";
    }
    return out;
}

// The element SLOT vs the ELEMENT NUMBER: RESIST families are keyed by the 0-based CSV SLOT
// (`getElementSkillResistUp` 0x1b8b374), the ADD-ELEMENT family by the NUMBER (`86+e`) -- two keys, one per family.

std::vector<int> BattleUnitBuffList::addElements() const
{
    std::vector<int> out;
    for (int e = 1; e <= 8; ++e)
        for (const BattleUnitBuff* b : _active)
            if (b->id == 86 + e)  // 86 + element NUMBER
            {
                out.push_back(e);
                break;
            }
    return out;
}

int BattleUnitBuffList::elementSkillDmgUpPer(int slot) const
{
    const int a = std::min(1000, resistSum(_active, slot + 0x117));  // 279, clamped
    const int b = resistSum(_active, slot + 0x13a8);                 // 5032, the second family, UNCLAMPED
    return a + b;
}

int BattleUnitBuffList::elementSkillDmgDownPer(int slot) const
{
    return std::min(300, resistSum(_active, slot + 0x11f));  // 287
}

int BattleUnitBuffList::elementMagicDmgUpPer(int slot) const
{
    const int a = std::min(1000, resistSum(_active, slot + 0x127));  // 295
    const int b = resistSum(_active, slot + 0x13b0);                 // 5040
    return a + b;
}

int BattleUnitBuffList::elementMagicDmgDownPer(int slot) const
{
    return std::min(300, resistSum(_active, slot + 0x12f));  // 303
}

int BattleUnitBuffList::elementSkillResistUp(int slot) const
{
    // the argument is the client's own 0-BASED CSV SLOT (`add w23, w1, #0x137`); the mask's element NUMBERS
    // are converted once, at the entry points -- see the SLOT-vs-NUMBER note above.
    return resistSum(_active, slot + 0x137);
}
int BattleUnitBuffList::elementSkillResistDown(int slot) const
{
    // the argument is the client's own 0-BASED CSV SLOT (`add w23, w1, #0x137`); the mask's element NUMBERS
    // are converted once, at the entry points -- see the SLOT-vs-NUMBER note above.
    return resistSum(_active, slot + 0x13f);
}
int BattleUnitBuffList::elementMagicResistUp(int slot) const
{
    // the argument is the client's own 0-BASED CSV SLOT (`add w23, w1, #0x137`); the mask's element NUMBERS
    // are converted once, at the entry points -- see the SLOT-vs-NUMBER note above.
    return resistSum(_active, slot + 0x147);
}
int BattleUnitBuffList::elementMagicResistDown(int slot) const
{
    // the argument is the client's own 0-BASED CSV SLOT (`add w23, w1, #0x137`); the mask's element NUMBERS
    // are converted once, at the entry points -- see the SLOT-vs-NUMBER note above.
    return resistSum(_active, slot + 0x14f);
}

bool coeffGateMatches(const std::vector<std::string>& l0,
                      const std::vector<std::string>& l1,
                      const std::vector<std::string>& l2,
                      int skillId,
                      int attackType,
                      int processType,
                      bool isLb,
                      bool b2,
                      bool attackTypeKnown,
                      bool moraleForm)
{
    const auto has = [](const std::vector<std::string>& l, int v) {
        if (l.empty() || std::atoi(l[0].c_str()) == 0)
            return false;  // a list that starts with 0 is ABSENT (the client's own guard)
        for (const std::string& t : l)
            if (std::atoi(t.c_str()) == v)
                return true;
        return false;
    };
    const auto allZero = [](const std::vector<std::string>& a, const std::vector<std::string>& b,
                            const std::vector<std::string>& c) {
        const auto one = [](const std::vector<std::string>& v) { return v.size() == 1 && v[0] == "0"; };
        return one(a) && one(b) && one(c);
    };
    if (moraleForm)
    {
        if (!attackTypeKnown)
            return false;  // an AND over three tests cannot be satisfied by an unknown
        const auto passes = [&has](const std::vector<std::string>& l, int v) {
            return l.empty() || std::atoi(l[0].c_str()) == 0 || has(l, v);
        };
        return passes(l0, skillId) && passes(l1, attackType) && passes(l2, processType);
    }
    if (isLb && has(l0, skillId))
        return true;
    if (b2)
        return allZero(l0, l1, l2);
    return has(l1, attackTypeKnown ? attackType : -1) || has(l2, processType) || allZero(l0, l1, l2);
}

int BattleUnitBuffList::coefficientUpGated(int id,
                                           bool moraleForm,
                                           int skillId,
                                           int processType,
                                           int attackType,
                                           bool isLb,
                                           bool b2,
                                           bool attackTypeKnown) const
{
    int total = 0;
    for (const BattleUnitBuff* b : _active)
    {
        if (b->id != id)
            continue;
        const auto split = [](const std::string& csv) {
            std::vector<std::string> out;
            std::string cur;
            for (char c : csv)
            {
                if (c == '#')
                {
                    out.push_back(cur);
                    cur.clear();
                }
                else
                    cur.push_back(c);
            }
            out.push_back(cur);
            return out;
        };
        // `getStrParam(i)` = element i of the SAME vector `getParam(i)` reads (out of range -> empty string)
        const auto strAt = [b](std::size_t i) { return b->params.size() > i ? b->params[i] : std::string(); };
        const std::vector<std::string> l0 = split(strAt(0));
        const std::vector<std::string> l1 = split(strAt(1));
        const std::vector<std::string> l2 = split(strAt(2));
        if (coeffGateMatches(l0, l1, l2, skillId, attackType, processType, isLb, b2, attackTypeKnown, moraleForm))
            total += b->param(3);
    }
    return total;
}

int coefficientUpPer(const BattleUnitPassiveList& passives,
                     const BattleUnitBuffList& buffs,
                     CoefficientUpKind kind,
                     int field330,
                     bool isLb,
                     bool b2,
                     int skillId,
                     int processType,
                     int attackType,
                     bool attackTypeKnown)
{
    // The `+0x330` predicate (0x1bf8724-0x1bf8730 / 0x1bf8acc-0x1bf8ad4 / 0x1bf8d40-0x1bf8d4c /
    // 0x1bf8fc4-0x1bf8fcc): the two plain getters bail on 0 and 6, the two LB getters run ONLY on 6.
    const bool lbForm = kind == CoefficientUpKind::Lb || kind == CoefficientUpKind::LbMorale;
    if (lbForm ? field330 != 6 : (field330 == 0 || field330 == 6))
        return 0;
    int total = 0;
    if (kind == CoefficientUpKind::Or)
        total += passives.coefficientUp(skillId, processType, attackType, isLb, b2, attackTypeKnown);
    const bool morale = kind == CoefficientUpKind::Morale || kind == CoefficientUpKind::LbMorale;
    const int buffId  = kind == CoefficientUpKind::Or       ? 219
                        : kind == CoefficientUpKind::Lb     ? 384
                        : kind == CoefficientUpKind::Morale ? 5010
                                                            : 5011;
    total += buffs.coefficientUpGated(buffId, morale, skillId, processType, attackType, isLb, b2, attackTypeKnown);
    return total;
}

ElementBuffTerms elementDamageBuffTermsAt(const BattleUnitBuffList& list, const std::vector<int>& attackerElements)
{
    ElementBuffTerms t;
    for (int e : attackerElements)
    {
        const int slot = e - 1;
        if (slot < 0 || slot > 7)
            continue;
        t.skillUp[slot]   = list.elementSkillDmgUpPer(slot);
        t.skillDown[slot] = list.elementSkillDmgDownPer(slot);
        t.magicUp[slot]   = list.elementMagicDmgUpPer(slot);
        t.magicDown[slot] = list.elementMagicDmgDownPer(slot);
    }
    return t;
}

ElementBuffTerms elementResistBuffTermsAt(const BattleUnitBuffList& list, const std::vector<int>& attackerElements)
{
    ElementBuffTerms t;
    for (int e : attackerElements)
    {
        const int slot = e - 1;
        if (slot < 0 || slot > 7)
            continue;
        t.skillUp[slot]   = list.elementSkillResistUp(slot);
        t.skillDown[slot] = list.elementSkillResistDown(slot);
        t.magicUp[slot]   = list.elementMagicResistUp(slot);
        t.magicDown[slot] = list.elementMagicResistDown(slot);
    }
    return t;
}

ElementPassiveTerms elementPassiveTermsAt(const BattleUnitPassiveList& list, const std::vector<int>& attackerElements)
{
    ElementPassiveTerms t;
    for (int e : attackerElements)
    {
        const int slot = e - 1;
        if (slot < 0 || slot > 7)
            continue;
        t.skillUp[slot]   = list.elementDmgUpPer(slot, /*magic=*/false);
        t.skillDown[slot] = list.elementDmgDownPer(slot, false);
        t.magicUp[slot]   = list.elementDmgUpPer(slot, true);
        t.magicDown[slot] = list.elementDmgDownPer(slot, true);
    }
    return t;
}

int elementResistPerSlots(const std::vector<int>& attackerSlots, int attackType, const ElementBuffTerms& target)
{
    if (attackerSlots.empty())
        return 0;
    int acc   = 0;
    int count = 0;
    for (int slot : attackerSlots)
    {
        // `s = down - up` (0x1c14798 `sub w8, w21, w23` = acc - UP, then `add` + DOWN): the params are
        // POSITIVE MAGNITUDES and the direction lives in the getter.
        const int sk = target.skillDown[slot] - target.skillUp[slot];
        const int mg = target.magicDown[slot] - target.magicUp[slot];
        if (attackType == 3)
        {
            acc += sk + mg;
            // the halving is on the RUNNING TOTAL and its test is `!= 0`, NOT the coefficient's `> 0`
            // (0x1c148b4-0x1c148c8 vs 0x1c2f9e4-0x1c2f9f0): `cinc` then `asr #1` = truncation toward zero.
            if (sk != 0 && mg != 0)
                acc /= 2;
        }
        else if (attackType == 2)
            acc += mg;
        else if (attackType == 1)
            acc += sk;
        // any other type adds nothing but STILL COUNTS (the client increments per processed element)
        ++count;
    }
    if (count > 1)
        acc /= count;  // `sdiv`, only when the count is > 1
    return acc;
}

int elementCoefficientPerSlots(const std::vector<int>& attackerSlots,
                               int attackType,
                               const ElementPassiveTerms& passives,
                               const ElementBuffTerms& buffs)
{
    if (attackerSlots.empty())
        return 0;
    int acc   = 0;
    int count = 0;
    for (int slot : attackerSlots)
    {
        const int sk =
            (passives.skillUp[slot] - passives.skillDown[slot]) + (buffs.skillUp[slot] - buffs.skillDown[slot]);
        const int mg =
            (passives.magicUp[slot] - passives.magicDown[slot]) + (buffs.magicUp[slot] - buffs.magicDown[slot]);
        if (attackType == 3)
        {
            const int sPos = sk > 0 ? sk : 0;  // `bic w10,w8,w8,asr#31` = max(s,0)
            const int mPos = mg > 0 ? mg : 0;
            acc += sPos + mPos;
            if (sk > 0 && mg > 0)  // the coefficient's test IS `> 0` (`ccmp w8,#0,#4,gt`)
                acc /= 2;          // the same `cinc`+`asr` pair = truncation toward zero (0x1c2f9e0-0x1c2f9f0)
        }
        else if (attackType == 2)
            acc += mg;
        else if (attackType == 1)
            acc += sk;
        ++count;
    }
    if (count > 1)
        acc /= count;
    return acc;
}

float criticalChancePer(const BattleUnitPassiveList& passives, float reviseCritical)
{
    // The client's order (0x1bc6b7c-0x1bc6bbc): s8 = revise, then += the buff term (a constant 0 stub here),
    // then += the passive term, base (10.0f) LAST; `fmin` caps at 70.0f (0x1bc6c00: `mov w8,#0x428c0000`).
    float chance =
        reviseCritical + static_cast<float>(passives.criticalUpPer()) + static_cast<float>(kBaseCriticalChance);
    return chance >= 70.0f ? 70.0f : chance;
}

int elementResistPer(const std::vector<int>& attackerElements, int attackType, const BattleUnitBuffList& target)
{
    std::vector<int> slots;
    slots.reserve(attackerElements.size());
    for (int e : attackerElements)
        slots.push_back(e - 1);
    return elementResistPerSlots(slots, attackType, elementResistBuffTermsAt(target, attackerElements));
}

int elementCoefficientPer(const std::vector<int>& attackerElements,
                          int attackType,
                          const BattleUnitBuffList& buffs,
                          const BattleUnitPassiveList& passives)
{
    std::vector<int> slots;
    slots.reserve(attackerElements.size());
    for (int e : attackerElements)
        slots.push_back(e - 1);
    return elementCoefficientPerSlots(slots, attackType, elementPassiveTermsAt(passives, attackerElements),
                                      elementDamageBuffTermsAt(buffs, attackerElements));
}

int BattleUnitBuffList::lbDamageUpPer() const
{
    // `getLbDamageUpPer` 0x1b28e58-6c reads this family through `getObjectWithBuffID(221)` -- ONE buff object --
    // and takes its `getParam(0)`: the FIRST match, not the sum the host computed (a latent divergence).
    for (const BattleUnitBuff* b : _active)
        if (b->id == 0xdd)
            return b->param(0);
    return 0;
}

int BattleUnitBuffList::equipDamageUp(int cat) const
{
    const int a = std::max(0, std::min(300, resistSum(_active, cat + 0x158)));   // cat + 344
    const int b = std::max(0, std::min(300, resistSum(_active, cat + 0x13b7)));  // cat + 5047
    return a + b;
}

int BattleUnitBuffList::equipDamageDown(int cat) const
{
    return std::max(-300, std::min(0, resistSum(_active, cat + 0x168)));  // cat + 360
}

float BattleUnitBuffList::mdefUpPer() const
{
    // ids 9 and 10, summed as float and returned as float (the client's own `fadd s0,s8,s9`, no conversion).
    float total = 0.0f;
    for (const BattleUnitBuff* b : _active)
        if (b->id == 9 || b->id == 10)
            total += static_cast<float>(b->param(0));
    return total;
}

int BattleUnitBuffList::hpUpPer() const
{
    // `BattleUnit::getTotalMaxHp` 0x1ba9760 reads this at 0x1ba9930 and applies it with `calcPercent` against
    // the unit's `getMaxHp()` (vtab +0x8e0), exactly like the ATK total.
    return passSum(_active, 49, false);
}

long long BattleUnitBuffList::hpUp() const
{
    // ... and the FLAT sibling `BattleUnitBuffList::getHpUp` 0x1b870a0 (id 0x32 = 50) is added right after
    // (0x1ba9968), the same shape as the ATK side.
    return flatSum(_active, 50);
}

int BattleUnitBuffList::mpUpPer() const
{
    return passSum(_active, 51, false);  // `getTotalMaxMp` 0x1bcafec (id 0x33)
}

long long BattleUnitBuffList::mpUp() const
{
    return flatSum(_active, 52);  // `getMpUp` 0x1b871e8 (id 0x34), added after the percent
}

int BattleUnitBuffList::dmgUpPer() const
{
    return passSum(_active, 62, false);
}

int BattleUnitBuffList::lbGageUpPer() const
{
    const int total = passSum(_active, 47, false);
    // The client's own clamp: `fcvtzs` then `csel`(=min, 300) then `bic`(=max, 0).
    return std::max(0, std::min(300, total));
}

void BattleUnitBuffList::dump(const char* why) const
{
    printf("BATTLEBUFF: [%s] ALL=%zu ACTIVE=%zu%s\n", why, _all.size(), _active.size(),
           _stale ? " (STALE -- +0x40 set)" : "");
    for (const BattleUnitBuff* b : _all)
    {
        const bool act = std::find(_active.begin(), _active.end(), b) != _active.end();
        printf("BATTLEBUFF:   %s %s\n", act ? "ACTIVE " : "dormant", b->describe().c_str());
    }
}
