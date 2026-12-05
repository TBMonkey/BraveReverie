// BattleContent.cpp -- the battle-content fixture loader and the (mission, phase) resolver.
// The chain, the tokens and the client rules are `BattleContent.h`'s; this file keeps the two mechanical
// parts: the tables are read ONCE (and any shape drift is a loud failure, not a guess), and the pool roll
// is reproducible from its seed while printing everything it ran over.

#include "BattleContent.h"
#include "res/ResourceProvider.h"  // `res::path`: a logical path resolved through the packs

#include <algorithm>
#include <cstdlib>
#include <sstream>

#include "HostData.h"  // envStr, hostDir, fTextValue (the display-name text table)

namespace
{
constexpr const char* kContentDir = "/battle_content";

// The fixture's column counts, mirrored from `tools/battle_content_extract.py`'s COLUMNS: checked against the
// file's own `#cols` header AND every row -- a generator/reader drift must be a failed load, never a shifted read.
constexpr std::size_t kPhaseCols = 16;  // + turnLimit, unawares, rerunPermit, switches, condInfo, continue, afterEffect
constexpr std::size_t kPoolCols  = 3;
constexpr std::size_t kGroupCols = 7;
constexpr std::size_t kPartCols  = 23;             // + passiveSetId, damageFormula, the three resist lists
constexpr std::size_t kBreakPartCols         = 5;  // monsterPartId, atk, def, mag, spr
constexpr std::size_t kSkillSetCols          = 3;
constexpr std::size_t kMonsterPassiveSetCols = 3;   // setId, nameJp, passiveIds
constexpr std::size_t kMonsterPassiveCols    = 4;   // passiveId, nameJp, procTypes, params
constexpr std::size_t kMonsterSkillCols      = 10;  // + attackType; + elementCsv; + skillType

using Row = std::vector<std::string>;

void splitTab(const std::string& line, Row& out)
{
    out.clear();
    std::size_t start = 0;
    for (;;)
    {
        const std::size_t tab = line.find('\t', start);
        if (tab == std::string::npos)
        {
            out.push_back(line.substr(start));
            return;
        }
        out.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
}

int toInt(const std::string& s)
{
    return std::atoi(s.c_str());
}
long long toLongLong(const std::string& s)
{
    return std::atoll(s.c_str());
}

// One fixture file. `cols` is the generator's own count: the `#cols` header must match it, every data row
// must match it, and a missing header says how to regenerate. Returns false with the reason printed.
bool readTable(const std::string& path, const char* name, std::size_t cols, std::vector<Row>& out)
{
    const std::string text = ax::FileUtils::getInstance()->getStringFromFile(path);
    if (text.empty())
    {
        printf("BATTLECONTENT: cannot read %s -- the battle content is NOT loaded\n", path.c_str());
        return false;
    }
    bool headerChecked = false;
    std::istringstream in(text);
    std::string line;
    Row f;
    while (std::getline(in, line))
    {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty())
            continue;
        if (line[0] == '#')
        {
            splitTab(line, f);
            if (!f.empty() && f[0] == "#cols")
            {
                if (f.size() != cols + 1)
                {
                    printf(
                        "BATTLECONTENT: %s: the #cols header names %zu columns, this build expects %zu -- "
                        "the fixture and the reader have drifted; regenerate with "
                        "tools/battle_content_extract.py\n",
                        path.c_str(), f.size() - 1, cols);
                    return false;
                }
                headerChecked = true;
            }
            continue;
        }
        splitTab(line, f);
        if (f.size() != cols)
        {
            printf(
                "BATTLECONTENT: %s: a row has %zu fields, expected %zu -- regenerate with "
                "tools/battle_content_extract.py\n",
                path.c_str(), f.size(), cols);
            return false;
        }
        out.push_back(f);
    }
    if (!headerChecked)
    {
        printf("BATTLECONTENT: %s has no #cols header -- regenerate with tools/battle_content_extract.py\n",
               path.c_str());
        return false;
    }
    printf("BATTLECONTENT: %-10s %4zu rows <- %s\n", name, out.size(), path.c_str());
    return true;
}

// The loaded fixture, read once. `loaded` stays false if any table failed, and every resolver call then
// reports that rather than resolving against half a model.
struct Content
{
    bool loaded = false;
    std::string dir;
    std::vector<BattlePhaseRow> phases;
    std::vector<BattlePoolRow> pools;
    std::vector<BattleGroupRow> groups;
    std::vector<BattlePartsRow> parts;
    std::vector<BattleBreakRow> breakParts;  // the optional break-form table; empty = no break data
    std::vector<BattleSkillSetRow> skillsets;
    std::vector<MonsterSkillRow> monsterSkills;  // the skills the sets reference
    std::vector<MonsterPassiveSetRow> monsterPassiveSets;
    std::vector<MonsterPassiveRow> monsterPassives;
};

const Content& content()
{
    static const Content c = [] {
        Content out;
        // The fixture dir, overridable like every other data family (`PROBE_PLAYER_STATE`, `PROBE_SESSION_FILE`).
        out.dir = envStr("PROBE_BATTLE_CONTENT", hostDir() + kContentDir);
        std::vector<Row> rows;

        if (!readTable(res::file(out.dir, "phases.tsv"), "phases", kPhaseCols, rows))
            return out;
        for (const Row& r : rows)
        {
            BattlePhaseRow p;
            p.mission  = toInt(r[0]);
            p.phase    = toInt(r[1]);
            p.type     = toInt(r[2]);
            p.targetId = r[3];
            p.bg       = toInt(r[4]);
            p.bgm      = toInt(r[5]);
            p.scriptId = r[6];
            p.nameJp   = r[7];
            // The phase row's own battle fields. The booleans are the client's 0/1, not ours.
            p.turnLimit      = toInt(r[8]);
            p.unawares       = toInt(r[9]) != 0;
            p.rerunPermit    = toInt(r[10]) != 0;
            p.switchInfo     = r[11];
            p.switchNonInfo  = r[12];
            p.condInfo       = r[13];
            p.continuePermit = toInt(r[14]) != 0;
            p.afterEffect    = r.size() > 15 ? toInt(r[15]) : -1;
            out.phases.push_back(std::move(p));
        }
        rows.clear();

        if (!readTable(res::file(out.dir, "pools.tsv"), "pools", kPoolCols, rows))
            return out;
        for (const Row& r : rows)
            out.pools.push_back({r[0], r[1], toInt(r[2])});
        rows.clear();

        if (!readTable(res::file(out.dir, "groups.tsv"), "groups", kGroupCols, rows))
            return out;
        for (const Row& r : rows)
        {
            BattleGroupRow g;
            g.groupId       = r[0];
            g.order         = toInt(r[1]);
            g.monsterPartId = toInt(r[2]);
            g.x             = std::strtof(r[3].c_str(), nullptr);
            g.y             = std::strtof(r[4].c_str(), nullptr);
            g.show          = toInt(r[5]);
            g.deadEffect    = toInt(r[6]);
            out.groups.push_back(std::move(g));
        }
        rows.clear();

        if (!readTable(res::file(out.dir, "parts.tsv"), "parts", kPartCols, rows))
            return out;
        for (const Row& r : rows)
        {
            BattlePartsRow p;
            p.monsterPartId     = toInt(r[0]);
            p.partsNum          = toInt(r[1]);
            p.artId             = toInt(r[2]);
            p.nameJp            = r[3];
            p.level             = toInt(r[4]);
            p.hp                = toLongLong(r[5]);
            p.mp                = toInt(r[6]);
            p.atk               = toLongLong(r[7]);
            p.def               = toLongLong(r[8]);
            p.mag               = toLongLong(r[9]);
            p.spr               = toLongLong(r[10]);
            p.aiId              = r[11];
            p.skillSetId        = toInt(r[12]);
            p.attackEffectFrame = r[13];
            p.attackDamageFrame = r[14];
            p.attackMoveType    = toInt(r[15]);
            p.moveSpeed         = toInt(r[16]);
            p.moveOffset        = r[17];
            p.passiveSetId      = toInt(r[18]);
            p.damageFormula     = r[19];
            p.elemResist        = r[20];
            p.statusResist      = r[21];
            p.damageResists     = r[22];
            p.actMin            = r.size() > 23 ? toInt(r[23]) : 0;  // `4Y2DGP7m`'s first half -> +0x2d8
            p.actMax            = r.size() > 24 ? toInt(r[24]) : 0;  // its second half    -> +0x2d4
            out.parts.push_back(std::move(p));
        }
        rows.clear();

        // The BROKEN form's four bases (`MonsterPartsBreakMst`, server-sent): absent = normal bases stand.
        // Columns are the row's +0x40/+0x48/+0x50/+0x58.
        if (!res::file(out.dir, "breakparts.tsv").empty())
        {
            if (!readTable(res::file(out.dir, "breakparts.tsv"), "breakparts", kBreakPartCols, rows))
                return out;
            for (const Row& r : rows)
            {
                BattleBreakRow b;
                b.monsterPartId = toInt(r[0]);
                b.atk           = toLongLong(r[1]);
                b.def           = toLongLong(r[2]);
                b.mag           = toLongLong(r[3]);
                b.spr           = toLongLong(r[4]);
                out.breakParts.push_back(b);
            }
            rows.clear();
            for (BattlePartsRow& p : out.parts)
                for (const BattleBreakRow& b : out.breakParts)
                    if (b.monsterPartId == p.monsterPartId)
                    {
                        p.hasBreak = true;
                        p.breakAtk = b.atk;
                        p.breakDef = b.def;
                        p.breakMag = b.mag;
                        p.breakSpr = b.spr;
                        break;
                    }
        }
        else
            printf(
                "BATTLECONTENT: breakparts.tsv absent -- no broken-form bases; PROBE_BREAK keeps the normal stats\n");

        if (!readTable(res::file(out.dir, "skillsets.tsv"), "skillsets", kSkillSetCols, rows))
            return out;
        for (const Row& r : rows)
        {
            BattleSkillSetRow s;
            s.skillSetId = toInt(r[0]);
            s.nameJp     = r[1];
            std::istringstream csv(r[2]);
            std::string v;
            while (std::getline(csv, v, ','))
                if (!v.empty())
                    s.skills.push_back(toInt(v));
            out.skillsets.push_back(std::move(s));
        }

        // Monster skills the sets reference, from the same fixture; like every block above it CLEARS the shared scratch
        // vector first (`readTable` appends), or the loop re-parses 3-column rows past their end.
        rows.clear();
        if (!readTable(res::file(out.dir, "monsterskills.tsv"), "monsterskills", kMonsterSkillCols, rows))
            return out;
        for (const Row& r : rows)
        {
            MonsterSkillRow m;
            m.found          = true;
            m.id             = toInt(r[0]);
            m.nameJp         = r[1];
            m.targetCode     = r[2];
            m.processType    = toInt(r[3]);
            m.processTypeRaw = r[3];
            m.param          = r[4];
            m.effectFrame    = r[5];
            m.damageFrame    = r[6];
            m.attackType     = toInt(r[7]);
            m.skillType      = toInt(r[9]);
            m.elementCsv     = r[8];  // the enemy's own `getActElemsCsv` source
            m.haveElementCsv = !m.elementCsv.empty();
            out.monsterSkills.push_back(std::move(m));
        }
        rows.clear();

        if (!readTable(res::file(out.dir, "monsterpassivesets.tsv"), "monsterpassivesets", kMonsterPassiveSetCols,
                       rows))
            return out;
        for (const Row& r : rows)
        {
            MonsterPassiveSetRow m;
            m.found      = true;
            m.id         = toLongLong(r[0]);
            m.nameJp     = r[1];
            m.passiveIds = r[2];
            out.monsterPassiveSets.push_back(std::move(m));
        }
        rows.clear();

        if (!readTable(res::file(out.dir, "monsterpassives.tsv"), "monsterpassives", kMonsterPassiveCols, rows))
            return out;
        for (const Row& r : rows)
        {
            MonsterPassiveRow m;
            m.found     = true;
            m.id        = toLongLong(r[0]);
            m.nameJp    = r[1];
            m.procTypes = r[2];
            m.params    = r[3];
            out.monsterPassives.push_back(std::move(m));
        }

        out.loaded = true;
        return out;
    }();
    return c;
}

}  // namespace

// The battle RNG -- see `BattleContent.h` for why it is exposed and who else uses it: ONE implementation for the
// pool roll (a capture's stable composition, `PROBE_BATTLE_SEED`) and BattleStartQueue's `PROBE_PRETURN_SEED` roll.
unsigned xorshift32(unsigned& state)
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

MonsterSkillRow monsterSkillRow(long long id)
{
    const Content& c = content();
    for (const MonsterSkillRow& m : c.monsterSkills)
        if (m.id == id)
            return m;
    MonsterSkillRow miss;
    miss.id = id;
    return miss;
}

MonsterPassiveSetRow monsterPassiveSetRow(long long id)
{
    const Content& c = content();
    for (const MonsterPassiveSetRow& m : c.monsterPassiveSets)
        if (m.id == id)
            return m;
    MonsterPassiveSetRow miss;
    miss.id = id;
    return miss;
}

MonsterPassiveRow monsterPassiveRow(long long id)
{
    const Content& c = content();
    for (const MonsterPassiveRow& m : c.monsterPassives)
        if (m.id == id)
            return m;
    MonsterPassiveRow miss;
    miss.id = id;
    return miss;
}

std::string monsterDisplayName(int monsterPartId)
{
    const std::string path = res::envPath("PROBE_MONSTER_NAME_TEXT", "text_decoded/F_TEXT_MONSTER_NAME.ndjson");
    return fTextValue(path, "MST_MONSTER_NAME_" + std::to_string(monsterPartId));
}

std::vector<BattlePhaseRow> phaseRows(int mission)
{
    std::vector<BattlePhaseRow> out;
    const Content& c = content();
    for (const BattlePhaseRow& r : c.phases)
        if (r.mission == mission)
            out.push_back(r);
    std::sort(out.begin(), out.end(),
              [](const BattlePhaseRow& a, const BattlePhaseRow& b) { return a.phase < b.phase; });
    return out;
}

ResolvedBattle resolveBattle(int mission, int phase, unsigned seed)
{
    ResolvedBattle out;
    out.seed         = seed;
    const Content& c = content();
    if (!c.loaded)
    {
        printf(
            "BATTLE: battle content is NOT loaded (see BATTLECONTENT lines) -- mission %d phase %d cannot "
            "resolve\n",
            mission, phase);
        return out;
    }

    const BattlePhaseRow* p = nullptr;
    for (const BattlePhaseRow& r : c.phases)
        if (r.mission == mission && r.phase == phase)
        {
            p = &r;
            break;
        }
    if (p == nullptr)
    {
        printf(
            "BATTLE: mission %d phase %d is not in the fixture -- regenerate with "
            "tools/battle_content_extract.py --missions %d\n",
            mission, phase, mission);
        return out;
    }
    out.phase = *p;
    printf("BATTLE: phase m%d/p%d type=%d '%s' bg=%d bgm=%d script=%s\n", p->mission, p->phase, p->type,
           p->nameJp.c_str(), p->bg, p->bgm, p->scriptId.empty() ? "(none)" : p->scriptId.c_str());
    if (p->type != 2)
    {
        printf("BATTLE: phase %d/%d is a scene (type %d), not a battle -- no enemies to build\n", p->mission, p->phase,
               p->type);
        return out;
    }

    // THE POOL: the battle phase names a lottery id; only weighted rows can be drawn, and the walk order is
    // by group id so the same seed means the same battle whatever order the fixture happens to carry.
    for (const BattlePoolRow& r : c.pools)
        if (r.poolId == p->targetId && r.weight > 0)
            out.candidates.push_back(r);
    std::sort(out.candidates.begin(), out.candidates.end(),
              [](const BattlePoolRow& a, const BattlePoolRow& b) { return a.groupId < b.groupId; });
    if (out.candidates.empty())
    {
        printf("BATTLE: lottery %s has no weighted member in the fixture -- cannot build the enemy party\n",
               p->targetId.c_str());
        return out;
    }
    int total = 0;
    for (const BattlePoolRow& r : out.candidates)
        total += r.weight;
    unsigned state            = seed == 0 ? 0x9e3779b9u : seed;
    const int r               = static_cast<int>(xorshift32(state) % static_cast<unsigned>(total));
    int acc                   = 0;
    const BattlePoolRow* pick = &out.candidates.back();
    for (const BattlePoolRow& cand : out.candidates)
    {
        acc += cand.weight;
        if (r < acc)
        {
            pick = &cand;
            break;
        }
    }
    out.groupId = pick->groupId;
    // `PROBE_GROUP=<groupId>` pins the fight: an A/B compares nothing unless both sides spawn the same group, and the
    // pool roll is weighted-random (our roll picked Mandragora where the client's server resolved Aqua x2 + Toad).
    if (const char* e = std::getenv("PROBE_GROUP"))
    {
        if (*e != '\0' && std::string(e) != out.groupId)
            printf("BATTLE: PROBE_GROUP pins group %s (the pool roll said %s) -- a VIEWING aid for an A/B\n", e,
                   out.groupId.c_str());
        out.groupId = e;
    }
    printf("BATTLE: pool %s -> %zu weighted candidate(s) [", p->targetId.c_str(), out.candidates.size());
    for (std::size_t i = 0; i < out.candidates.size(); ++i)
        printf("%s%s w=%d", i == 0 ? "" : ", ", out.candidates[i].groupId.c_str(), out.candidates[i].weight);
    printf("] seed=%u roll=%d/%d -> group %s\n", seed, r, total, out.groupId.c_str());

    // THE GROUP: its member rows are the enemy slots; `show == 0` is the client's own skip.
    std::vector<BattleGroupRow> members;
    for (const BattleGroupRow& g : c.groups)
        if (g.groupId == out.groupId && g.show != 0)
            members.push_back(g);
    std::sort(members.begin(), members.end(),
              [](const BattleGroupRow& a, const BattleGroupRow& b) { return a.order < b.order; });
    if (members.empty())
    {
        printf("BATTLE: group %s has no visible member row -- cannot build the enemy party\n", out.groupId.c_str());
        return out;
    }

    // One unit per visible GROUP SLOT; a slot may repeat a monster, so the old "one unit per PARTS row" rule is
    // withdrawn -- it would over-spawn a multi-part monster. Evidence and the served group: `enemy_ai.md` §22.13.
    for (const BattleGroupRow& m : members)
    {
        std::vector<const BattlePartsRow*> prs;
        for (const BattlePartsRow& q : c.parts)
            if (q.monsterPartId == m.monsterPartId)
                prs.push_back(&q);
        std::sort(prs.begin(), prs.end(),
                  [](const BattlePartsRow* a, const BattlePartsRow* b) { return a->partsNum < b->partsNum; });
        if (prs.empty())
        {
            printf(
                "BATTLE: group %s member slot %d names MonsterPartId %d with no parts row -- the fixture "
                "is corrupt; regenerate with tools/battle_content_extract.py\n",
                out.groupId.c_str(), m.order, m.monsterPartId);
            return out;
        }
        if (prs.size() > 1)
            printf(
                "BATTLE: group %s slot %d names MonsterPartId %d with %zu parts rows -- the client makes ONE unit per "
                "slot, so only partsNum %d is used\n",
                out.groupId.c_str(), m.order, m.monsterPartId, prs.size(), prs.front()->partsNum);
        prs.resize(1);  // the slot IS the unit
        for (const BattlePartsRow* q : prs)
        {
            BattleEnemySpec s;
            s.monsterPartId           = q->monsterPartId;
            s.passiveSetId            = q->passiveSetId;
            s.actMin                  = q->actMin;
            s.actMax                  = q->actMax;
            s.damageFormula           = q->damageFormula;
            s.elemResist              = q->elemResist;
            s.statusResist            = q->statusResist;
            s.damageResists           = q->damageResists;
            s.partsNum                = q->partsNum;
            s.artId                   = q->artId;
            s.level                   = q->level;
            s.hpMax                   = q->hp;
            s.mpMax                   = q->mp;
            s.atk                     = q->atk;
            s.def                     = q->def;
            s.mag                     = q->mag;
            s.spr                     = q->spr;
            s.hasBreak                = q->hasBreak;
            s.breakAtk                = q->breakAtk;
            s.breakDef                = q->breakDef;
            s.breakMag                = q->breakMag;
            s.breakSpr                = q->breakSpr;
            s.aiId                    = q->aiId;
            s.skillSetId              = q->skillSetId;
            s.attackEffectFrame       = q->attackEffectFrame;  // the monster's own melee frame
            s.attackDamageFrame       = q->attackDamageFrame;
            s.attackMoveType          = q->attackMoveType;  // its move data
            s.moveSpeed               = q->moveSpeed;
            s.moveOffset              = q->moveOffset;
            s.authoredX               = m.x;
            s.authoredY               = m.y;
            s.groupOrder              = m.order;
            s.deadEffect              = m.deadEffect;  // the member row's `3t7pZM5V`
            const std::string display = monsterDisplayName(q->monsterPartId);
            if (!display.empty())
                s.name = display;
            else
            {
                s.name = q->nameJp;
                printf("BATTLE:   MST_MONSTER_NAME_%d not in the text table -- the oracle's JP name stands\n",
                       q->monsterPartId);
            }
            for (const BattleSkillSetRow& set : c.skillsets)
                if (set.skillSetId == q->skillSetId)
                {
                    s.skills = set.skills;
                    break;
                }
            if (q->skillSetId != 0 && s.skills.empty())
                printf("BATTLE:   skill set %d has no row/ids -- the unit carries no skills\n", q->skillSetId);
            printf(
                "BATTLE: enemy unit %zu part=%d partsNum=%d art=%d '%s' lv=%d HP %lld MP %d ATK %lld DEF "
                "%lld MAG %lld SPR %lld (the fixture's parts row, tools/host/battle_content/parts.tsv)\n",
                out.enemies.size() + 1, s.monsterPartId, s.partsNum, s.artId, s.name.c_str(), s.level, s.hpMax, s.mpMax,
                s.atk, s.def, s.mag, s.spr);
            printf(
                "BATTLE:   aiId=%s skillSet=%d skills=%zu group slot %d authored (%.0f,%.0f) -- the AI rows load "
                "at the unit's turn (`BattleAi` walks `F_AI_MST` in file order)\n",
                s.aiId.c_str(), s.skillSetId, s.skills.size(), s.groupOrder, s.authoredX, s.authoredY);
            out.enemies.push_back(std::move(s));
        }
    }
    out.ok = true;
    printf("BATTLE: resolve OK -- mission %d phase %d group %s, %zu enemy unit(s)\n", mission, phase,
           out.groupId.c_str(), out.enemies.size());
    return out;
}

int firstPhaseOf(int mission)
{
    const std::vector<BattlePhaseRow> rows = phaseRows(mission);  // already sorted by phase number
    return rows.empty() ? 0 : rows.front().phase;
}
