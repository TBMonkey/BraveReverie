// HostData.cpp -- the implementation; see HostData.h for why this is its own module and what it guarantees.
// Extracted verbatim from MainScene.cpp (ranges 231-236, 238-792, 2047-2236) with its section banners intact, so the
// original comments and derivations travel with the code they explain; the only edits were dropping `static` from
// the eighteen accessors the screen builders call. `applyPlayerSet` stayed file-internal.

#include "HostData.h"
#include "AppPaths.h"
#include "res/ResourceProvider.h"  // `res::path`: a logical path resolved through the packs
#include "core/Log.h"              // the structured stream (BOBS_LOG=...)

#include "DamageCalc.h"               // `calcPercent` -- the client's 0x1e2db8c, one home
#include "equip/UnitEquipInfoList.h"  // the gear store's container; the loader below is the projection's half
#include "unit/AffinityInfo.h"        // parseAffinityInfo, for toUnitMasterRow below
#include "party/PrepState.h"          // the departure page's loadout: the party's source when one ran

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>

using namespace ax;               // same as MainScene.cpp:29 -- the extracted code names ax:: types unqualified
using clientdata::splitNonEmpty;  // the shared splitters (ClientData.cpp) -- the AI-row parser uses them
using clientdata::splitOn;
#include <sstream>

// Out of line so the header carries no provider dependency: `validate()` resolves two table paths, and the
// oracle harnesses (damage_diff, scenario) compile this header without the provider or the engine.
int PlayerState::validate() const
{
    if (!ok)
    {
        printf("PROBE: player_state VALIDATE skipped - no class table loaded (%s)\n", dir.c_str());
        return -1;
    }
    const std::string lvPath  = res::envPath("PROBE_TEAM_LV_TABLE", "mst_decoded/F_TEAM_LV_MST.ndjson");
    const std::string defPath = res::envPath("PROBE_DEFINE_TABLE", "mst_decoded/F_DEFINE_MST.ndjson");
    const long long lv        = num("UserTeamInfo", "lv");
    const auto row            = teamLvRow(lv);
    const auto nextRow        = teamLvRow(lv + 1);
    const long long rowAp     = row.ap;
    const long long rowNeed   = row.needExp;
    const long long nextNeed  = nextRow.needExp;
    long long maxLv = -1, possession = -1;
    {
        std::istringstream in(ax::FileUtils::getInstance()->getStringFromFile(defPath));
        std::string line;
        while (std::getline(in, line))
        {
            if (line.find("\"MAX_TEAM_LV\"") != std::string::npos)
                maxLv = jsonNum(line, "YjIUDJ97");
            else if (line.find("\"ENERGY_POSSESSION_LIMIT\"") != std::string::npos)
                possession = jsonNum(line, "YjIUDJ97");
        }
    }
    int bad          = 0;
    const auto check = [&bad](bool pass, const char* what, long long got, long long want) {
        printf("PROBE: player_state VALIDATE %-42s %s (authored %lld vs %s %lld)\n", what, pass ? "[OK]" : "[MISMATCH]",
               got, pass ? "table" : "EXPECTED", want);
        if (!pass)
            ++bad;
    };
    if (rowAp < 0 || rowNeed < 0)
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("PROBE: player_state VALIDATE - rank %lld not found in %s; table checks skipped", lv,
                             lvPath.c_str()),
                   {{"logical", std::to_string(lv)}, {"kind", "rank"}, {"path", lvPath}});
    else
    {
        check(num("UserTeamInfo", "actionPointMax") == rowAp, "actionPointMax == rank's NRG cap",
              num("UserTeamInfo", "actionPointMax"), rowAp);
        const long long exp = num("UserTeamInfo", "exp");
        if (nextNeed > rowNeed)
            // exp is progress WITHIN the rank: a promotion zeroes it (the A/B account's own last_up records
            // 160 -> 0) and the client divides by the NEXT rank's threshold (setExpBarWidth 0x209a904 = [0, next).
            check(exp >= 0 && exp < nextNeed, "exp below the rank's next threshold", exp, nextNeed);
        else
            printf("PROBE: player_state VALIDATE %-42s [table has no next-rank threshold]\n",
                   "exp below the rank's next threshold");
    }
    if (possession > 0)
        check(num("UserTeamInfo", "actionPoint") <= possession, "actionPoint <= possession ceiling",
              num("UserTeamInfo", "actionPoint"), possession);
    if (maxLv > 0)
        check(lv <= maxLv, "lv <= MAX_TEAM_LV", lv, maxLv);
    printf("PROBE: player_state VALIDATE %d check(s) failed, table-driven\n", bad);
    return bad;
}

// The host's fixture/state files are deployed as the data pack's `host/`; the
// provider locates them on both platforms (a dev tree without packs keeps them beside Content).
const std::string& hostDir()
{
    static const std::string dir = [] {
        std::string d = res::dir("host");
        if (d == "host")
        {
            std::string beside = apppaths::contentDir() + "host";
            std::error_code ec;
            if (std::filesystem::is_directory(beside, ec))
                d = std::move(beside);
            else
                std::fprintf(stderr, "hostDir: no `host` pack and no Content/host beside the binary\n");
        }
        return d;
    }();
    return dir;
}

std::string unitArtDir(const std::string& assetDir)
{
    if (const auto cut = assetDir.find("cpk_extract/"); cut != std::string::npos)
        return res::dir(assetDir.substr(cut));
    return assetDir;
}

// One `key = value` parser for `session_fixture.txt` and `player_state.txt`, keys being the client's own getters;
// `unit_index.tsv` below (`scripts/unit_model.py --emit`): F_UNIT_MST joined to F_TEXT_UNITS_NAME, so no JSON parser.
bool loadKvFile(const std::string& path, std::map<std::string, std::string>& out)
{
    const std::string data = FileUtils::getInstance()->getStringFromFile(path);
    if (data.empty())
        return false;
    std::istringstream in(data);
    std::string line;
    while (std::getline(in, line))
    {
        const auto hash = line.find('#');
        if (hash != std::string::npos)
            line = line.substr(0, hash);
        const auto eq = line.find('=');
        if (eq == std::string::npos)
            continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        trimInPlace(k);
        trimInPlace(v);
        if (!k.empty())
            out[k] = v;
    }
    return true;
}

// Tab-splitting is shared by the two TSV readers below (the artifact and the row table): one
// implementation, two callers -- a second copy is how the two would drift.
static std::vector<std::string> splitTabs(const std::string& line)
{
    std::vector<std::string> f;
    for (std::size_t p = 0;;)
    {
        const std::size_t t = line.find('\t', p);
        if (t == std::string::npos)
        {
            f.push_back(line.substr(p));
            break;
        }
        f.push_back(line.substr(p, t - p));
        p = t + 1;
    }
    return f;
}

// ---- the LIST-class loader (row tables) ----
// Key = first column; a non-numeric key is COUNTED and skipped, never a row.
long long loadRowTable(const std::string& path, std::map<long long, std::map<std::string, std::string>>& out)
{
    out.clear();
    const std::string data = FileUtils::getInstance()->getStringFromFile(path);
    if (data.empty())
        return 0;
    std::istringstream in(data);
    std::string line;
    std::vector<std::string> cols;
    long long rows = 0;
    int skipped    = 0;
    while (std::getline(in, line))
    {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty() || line[0] == '#')
            continue;
        const auto f = splitTabs(line);
        if (cols.empty())
        {
            cols = f;  // the header: cols[0] is the key column, the rest are field names
            continue;
        }
        if (f.empty() || f[0].empty() || f[0].find_first_not_of("0123456789") != std::string::npos)
        {
            ++skipped;
            continue;
        }
        std::map<std::string, std::string> row;
        for (std::size_t i = 1; i < cols.size() && i < f.size(); ++i)
            if (!cols[i].empty() && !f[i].empty())
                row[cols[i]] = f[i];
        out[std::atoll(f[0].c_str())] = std::move(row);
        ++rows;
    }
    if (skipped)
        printf("PROBE: row table %s  = %d row(s) skipped: first field is not an id\n", path.c_str(), skipped);
    return rows;
}

// ---- the session: the login record's stand-in ----
// No wire encoding: this substitutes STATE for TRANSPORT; names are getters.

const Session& session()
{
    static const Session s = [] {
        Session out;
        out.path = envStr("PROBE_SESSION_FILE", hostDir() + "/session_fixture.txt");
        out.ok   = loadKvFile(out.path, out.kv);
        return out;
    }();
    return s;
}

void printSession(const char* tag)
{
    const auto& s = session();
    if (!s.ok)
    {
        printf("%s: session = NOT READABLE (%s) -- a screen needing one reports it rather than inventing one\n", tag,
               s.path.c_str());
        return;
    }
    printf("%s: session = %s  (%d field(s); names mirror the recovered UserInfo/ModelChangeUserInfo getters)\n", tag,
           s.path.c_str(), (int)s.kv.size());
    printf("%s:   userID=%s accountID=%s handleName='%s' signalKey=%s\n", tag, s.str("userID").c_str(),
           s.str("accountID").c_str(), s.str("handleName").c_str(), s.str("signalKey").c_str());
    // The client's post-startup decision inputs. The NAMES are recovered; their polarity and the exact
    // branch are not, so they are reported as inputs and no decision is asserted from them.
    printf(
        "%s:   post-startup inputs (names recovered, semantics NOT verified): tutoCheckFlg=%d "
        "deviceTransferEnable=%d accountType=%d\n",
        tag, s.num("tutoCheckFlg"), s.num("deviceTransferEnable"), s.num("accountType"));
}

// ---- the player's own state: the INSTANCE half of the client's data model ----
// Server-authoritative, no local save: OURS, keyed by the client's getters.
int needUnitExpByUnitId(int unitId, int lv)
{
    static bool loaded = false;
    static std::map<int, int> unitPattern;              // master id -> expPatternID
    static std::map<std::pair<int, int>, int> needExp;  // (pattern, level) -> need
    if (!loaded)
    {
        loaded                  = true;
        const std::string index = res::envPath("PROBE_UNIT_INDEX", "ffbe/unit_index.tsv");
        if (FILE* f = std::fopen(index.c_str(), "r"))
        {
            char buf[4096];
            while (std::fgets(buf, sizeof buf, f) != nullptr)
            {
                std::vector<std::string> cols;
                std::string cur;
                for (const char* p = buf; *p != '\0' && *p != '\n'; ++p)
                {
                    if (*p == '\t')
                        cols.push_back(cur), cur.clear();
                    else
                        cur.push_back(*p);
                }
                cols.push_back(cur);
                if (cols.size() > 11 && !cols[0].empty() && std::isdigit(static_cast<unsigned char>(cols[0][0])))
                    unitPattern[std::atoi(cols[0].c_str())] = std::atoi(cols[11].c_str());
            }
            std::fclose(f);
        }
        const std::string table = res::envPath("PROBE_UNIT_EXP_PATTERN", "mst_decoded/F_UNIT_EXP_PATTERN_MST.ndjson");
        if (FILE* f = std::fopen(table.c_str(), "r"))
        {
            char buf[4096];
            while (std::fgets(buf, sizeof buf, f) != nullptr)
            {
                const std::string line(buf);
                const int pattern = static_cast<int>(jsonNum(line, "0W7g6YXS"));
                const int level   = static_cast<int>(jsonNum(line, "7wV3QZ80"));
                const int value   = static_cast<int>(jsonNum(line, "93fnYUJG"));
                if (pattern > 0 && level > 0)
                    needExp[{pattern, level}] = value;
            }
            std::fclose(f);
        }
    }
    const auto u = unitPattern.find(unitId);
    if (u == unitPattern.end())
        return -1;
    const auto n = needExp.find({u->second, lv});
    return n == needExp.end() ? -1 : n->second;
}

int needLimitBurstExpByUnitId(int unitId, int lbLv)
{
    // `getNeedLimitBurstExp` 0x19edd08: UnitMst's LB id (`unit_index.tsv` f[26]) + `F_LIMITBURST_LV_MST`'s
    // `T3Zcf40Q` (the object's +0x40 `getNeedExp`, not the cost at +0x24). The LB twin of `needUnitExpByUnitId`.
    static bool loaded = false;
    static std::map<int, int> burstOf;
    static std::map<std::pair<int, int>, int> needExp;
    if (!loaded)
    {
        loaded                  = true;
        const std::string index = res::envPath("PROBE_UNIT_INDEX", "ffbe/unit_index.tsv");
        if (FILE* f = std::fopen(index.c_str(), "r"))
        {
            char buf[4096];
            while (std::fgets(buf, sizeof buf, f) != nullptr)
            {
                std::vector<std::string> cols;
                std::string cur;
                for (const char* p = buf; *p != '\0' && *p != '\n'; ++p)
                {
                    if (*p == '\t')
                        cols.push_back(cur), cur.clear();
                    else
                        cur.push_back(*p);
                }
                cols.push_back(cur);
                // f[26] is the LB id the identity loader reads (`limitBurstId`); f[5] is the series id.
                if (cols.size() > 26 && !cols[0].empty() && std::isdigit(static_cast<unsigned char>(cols[0][0])))
                    burstOf[std::atoi(cols[0].c_str())] = std::atoi(cols[26].c_str());
            }
            std::fclose(f);
        }
        const std::string table = res::envPath("PROBE_LIMITBURST_LV", "mst_decoded/F_LIMITBURST_LV_MST.ndjson");
        if (FILE* f = std::fopen(table.c_str(), "r"))
        {
            char buf[4096];
            while (std::fgets(buf, sizeof buf, f) != nullptr)
            {
                const std::string line(buf);
                const int burst = static_cast<int>(jsonNum(line, "PR2HIc71"));
                const int level = static_cast<int>(jsonNum(line, "7wV3QZ80"));
                const int value = static_cast<int>(jsonNum(line, "T3Zcf40Q"));
                if (burst > 0 && level > 0)
                    needExp[{burst, level}] = value;
            }
            std::fclose(f);
        }
    }
    const auto b = burstOf.find(unitId);
    if (b == burstOf.end())
        return -1;
    const auto n = needExp.find({b->second, lbLv});
    return n == needExp.end() ? -1 : n->second;
}

long long jsonNum(const std::string& line, const std::string& token, bool* found)
{
    const std::string pat = "\"" + token + "\":\"";
    const auto p          = line.find(pat);
    if (p == std::string::npos)
    {
        if (found)
            *found = false;
        return 0;
    }
    const auto b = p + pat.size();
    const auto e = line.find('"', b);
    if (found)
        *found = true;
    return (long long)std::atoll(line.substr(b, e - b).c_str());
}

// Pull a `"token":"value"` STRING out of one ndjson table row (the string twin of `jsonNum`).
std::string jsonStr(const std::string& line, const std::string& token, bool* found)
{
    const std::string pat = "\"" + token + "\":\"";
    const auto p          = line.find(pat);
    if (p == std::string::npos)
    {
        if (found)
            *found = false;
        return {};
    }
    const auto b = p + pat.size();
    const auto e = line.find('"', b);
    if (found)
        *found = true;
    // The NDJSON escapes `/` as `\/` (compact `json.dumps`); the effect spec carries slashes
    // (`...ssbp#cellmap,back/anime,0,216`), so unescape like `mstDefine` does.
    std::string v = line.substr(b, e - b);
    for (std::size_t i = 0; (i = v.find("\\/", i)) != std::string::npos;)
        v.replace(i, 2, "/");
    return v;
}

// `HomeScene::setBg` (0x1e54fd4) reads the last battle's BgID (`UserActualInfo+0x24`) through `BattleBgMstList`,
// falling back to **100022**; the row carries `BgImage` and the SS5 spec.
BattleBgRow battleBgRow(long long rowId)
{
    BattleBgRow out;
    if (rowId == 0)
        rowId = std::atoll(envStr("PROBE_BATTLE_BG_ROW", "100022").c_str());
    const std::string path = res::envPath("PROBE_BATTLE_BG_TABLE", "mst_decoded/F_BATTLE_BG_MST.ndjson");
    std::istringstream in(FileUtils::getInstance()->getStringFromFile(path));
    std::string line;
    while (std::getline(in, line))
    {
        bool have     = false;
        const auto id = jsonNum(line, "DYTx1Is3", &have);
        if (!have || id != rowId)
            continue;
        out.found      = true;
        out.rowId      = id;
        out.resourceId = jsonNum(line, "9ZCEWn0z");
        out.image      = jsonStr(line, "IS4s7uYk");
        out.effectInfo = jsonStr(line, "Dc5w1Yda");
        break;
    }
    return out;
}

// ---- a SOUND resource row (`F_RESOURCE_MST`): the phase row's BGM id -> the ACB name -------------------
BgmResourceRow bgmResourceRow(long long resourceId)
{
    BgmResourceRow out;
    if (resourceId <= 0)
        return out;
    const std::string path = res::envPath("PROBE_RESOURCE_MST", "mst_decoded/F_RESOURCE_MST.ndjson");
    std::istringstream in(FileUtils::getInstance()->getStringFromFile(path));
    std::string line;
    while (std::getline(in, line))
    {
        bool have     = false;
        const auto id = jsonNum(line, "9ZCEWn0z", &have);
        if (!have || id != resourceId)
            continue;
        out.found    = true;
        out.id       = id;
        out.dir      = jsonStr(line, "81fTkEDP");
        out.fileName = jsonStr(line, "pJ56sAEo");
        break;
    }
    return out;
}

SwitchRow switchRow(long long id)
{
    SwitchRow out;
    out.id                 = id;
    const std::string path = res::envPath("PROBE_SWITCH_MST", "mst_decoded/F_SWITCH_MST.ndjson");
    std::istringstream in(FileUtils::getInstance()->getStringFromFile(path));
    std::string line;
    while (std::getline(in, line))
    {
        bool have = false;
        if (jsonStr(line, "8vAYn3IX", &have) != std::to_string(id) || !have)
            continue;
        out.found = true;
        out.type  = std::atoi(jsonStr(line, "5opcUT9t").c_str());
        out.index = std::atoi(jsonStr(line, "QLfe23bu").c_str());
        break;
    }
    return out;
}

std::string userSwitchString(int type)
{
    // A viewing aid, never a write: `PROBE_SWITCHES=<type>:<hex>[;...]` overrides one type's string for this
    // process (a chain gated on story switches is otherwise untestable without editing the slot).
    const std::string probe = envStr("PROBE_SWITCHES", "");
    if (!probe.empty())
    {
        for (const std::string& kv : clientdata::splitNonEmpty(probe, ';'))
        {
            const std::size_t colon = kv.find(':');
            if (colon == std::string::npos)
                continue;
            if (std::atoi(kv.substr(0, colon).c_str()) == type)
            {
                static std::string announced;
                const std::string bits = kv.substr(colon + 1);
                const std::string key  = std::to_string(type) + ":" + bits;
                if (announced != key)
                {
                    announced = key;
                    printf("PROBE_SWITCHES: type %d = '%s' (in memory; the save is not written)\n", type, bits.c_str());
                }
                return bits;
            }
        }
    }
    const auto* row = playerState().listRow("UserSwitchInfo", type);
    if (row == nullptr)
        return {};
    const auto it = row->find("switches");
    return it == row->end() ? std::string() : it->second;
}

StoryEventRow storyEventRow(long long storyEventId)
{
    StoryEventRow out;
    out.id                 = storyEventId;
    const std::string path = res::envPath("PROBE_STORY_EVENT_MST", "mst_decoded/F_STORY_EVENT_MST.ndjson");
    std::istringstream in(FileUtils::getInstance()->getStringFromFile(path));
    std::string line;
    const std::string want = std::to_string(storyEventId);
    while (std::getline(in, line))
    {
        bool have = false;
        if (jsonStr(line, "4SWuwc0M", &have) != want || !have)
            continue;
        out.found          = true;
        out.nameJp         = jsonStr(line, "G4L0YIB2");
        out.missionId      = std::atoll(jsonStr(line, "6uIYE15X").c_str());
        out.mapScript      = jsonStr(line, "25oxcKwN");
        out.switchControll = jsonStr(line, "8aVAUgN5");
        break;
    }
    return out;
}

// The transcode beside the corpus is `<Ver<N>_><stem>.ogg`; the version prefix is the ACB pack's own, so the stem
// is the stable key and a scan (179 entries) is cheaper than guessing a version.
std::string resolveBgmOgg(const std::string& acbFileName)
{
    if (acbFileName.empty())
        return {};
    namespace fs           = std::filesystem;
    const std::string stem = fs::path(acbFileName).stem().string();
    static std::map<std::string, std::string> cache;
    if (const auto hit = cache.find(stem); hit != cache.end())
        return hit->second;
    const std::string suffix =
        stem + ".ogg";  // dir-site-exempt: a NAME used while iterating res::dir("audio"), not a dir composition
    const std::string dir = res::dir("audio");
    std::string found;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; it != end; it.increment(ec))
    {
        if (ec)
            break;
        if (!it->is_regular_file())
            continue;
        const std::string name = it->path().filename().string();
        if (name.size() <= suffix.size() || name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0)
            continue;
        const char before = name[name.size() - suffix.size() - 1];
        if (before == '_')
        {
            found = it->path().string();
            break;
        }
    }
    // The DIRECTORY-ITERATION fact: this lookup scanned a directory instead of asking for a name, so a partial audio
    // pack looks simply empty -- no per-file miss is possible. Reporting the scan lets a capability assert it ran.
    logx::emit(logx::Cat::Audio, logx::Level::Info, "audio.scan", "scanned the audio pack for a cue",
               {{"stem", stem}, {"found", found.empty() ? "0" : "1"}});
    cache[stem] = found;
    return found;
}

// The pack's own vintage ordering (`Ver<N>_...`), newest wins -- the same rule as `resolveItemFile` and
// `resolveMonsterArtDir`. `-1` means the directory carries no vintage and loses to any that does.
static int vintageOfDir(const std::filesystem::path& dir)
{
    const std::string name = dir.filename().string();
    if (name.rfind("Ver", 0) != 0 || !std::isdigit(static_cast<unsigned char>(name[3])))
        return -1;
    return std::atoi(name.c_str() + 3);
}

// `BgImage` is a bare filename the client resolves; the name is NOT unique across vintages (the Intangir plate is in
// Ver1, Ver17 and Ver19, and Ver1's art differs), so the first hit is a coin toss and the newest vintage is the rule.
std::string resolveBattleBgFile(const std::string& fileName)
{
    if (fileName.empty())
        return {};
    namespace fs          = std::filesystem;
    const std::string dir = res::dir("cpk_extract/common_lang/battlebg");
    std::error_code ec;
    // `follow_directory_symlink`: a recursive iterator does not descend symlinked pack dirs by default, and the
    // corpus is a symlink farm (without it the backdrop resolves to nothing and the screen goes black).
    std::string best;
    int bestVintage = -1;
    for (fs::recursive_directory_iterator it(dir, fs::directory_options::follow_directory_symlink, ec), end; it != end;
         it.increment(ec))
    {
        if (ec)
            break;
        if (!it->is_regular_file() || it->path().filename() != fileName)
            continue;
        const int vintage           = vintageOfDir(it->path().parent_path());
        const std::string candidate = it->path().string();
        if (best.empty() || vintage > bestVintage || (vintage == bestVintage && candidate < best))
        {
            best        = candidate;
            bestVintage = vintage;
        }
    }
    return best;
}

// An item id is not a file name: `F_ICON_MST.ndjson` maps it to art (`201000800` -> `item_8142.png`) in a
// version-scoped pack. One home for the pair; the pack list beside is built once, newest vintage first.
std::string itemIconPath(int itemId)
{
    if (itemId <= 0)
        return {};
    std::ifstream f(res::path("mst_decoded/F_ICON_MST.ndjson"));
    if (!f)
        return {};
    const std::string want = "\"0HUPxDf1\":\"" + std::to_string(itemId) + "\"";
    std::string line;
    while (std::getline(f, line))
    {
        if (line.find(want) == std::string::npos)
            continue;
        const auto k = line.find("\"qtkvrS60\"");
        const auto q = (k == std::string::npos) ? std::string::npos : line.find('"', line.find(':', k) + 1);
        const auto e = (q == std::string::npos) ? std::string::npos : line.find('"', q + 1);
        if (q == std::string::npos || e == std::string::npos)
            return {};
        return resolveItemFile(line.substr(q + 1, e - q - 1));
    }
    return {};
}

std::string resolveItemFile(const std::string& fileName)
{
    if (fileName.empty())
        return {};
    static const std::vector<std::string> packs = [] {
        namespace fs           = std::filesystem;
        const std::string root = res::dir("cpk_extract/common_lang/item") + "/";
        std::vector<std::pair<int, std::string>> found;
        std::error_code ec;
        for (fs::directory_iterator it(root, ec), end; it != end; it.increment(ec))
        {
            if (ec || !it->is_directory())
                continue;
            const std::string name = it->path().filename().string();
            if (name.rfind("Ver", 0) != 0 || name.find("_item") == std::string::npos)
                continue;
            found.emplace_back(std::atoi(name.c_str() + 3), it->path().string() + "/");
        }
        std::sort(found.begin(), found.end(),
                  [](const std::pair<int, std::string>& a, const std::pair<int, std::string>& b) {
            return a.first > b.first;  // newest vintage first
        });
        std::vector<std::string> dirs;
        for (const auto& f : found)
            dirs.push_back(f.second);
        printf("HOSTDATA: item packs searched newest-first: %zu pack(s)", dirs.size());
        for (const std::string& d : dirs)
            printf(" %s", d.substr(d.find_last_of('/', d.size() - 2) + 1).c_str());
        printf("\n");
        return dirs;
    }();
    for (const std::string& dir : packs)
    {
        const std::string cand = dir + fileName;
        if (std::ifstream(cand).good())
            return cand;
    }
    return {};
}

std::string resolveMonsterArtDir(int artId)
{
    if (artId == 0)
        return {};
    namespace fs           = std::filesystem;
    const char* monsterEnv = std::getenv("PROBE_MONSTER_ROOT");
    const std::string root =
        monsterEnv && *monsterEnv ? std::string(monsterEnv) : res::dir("cpk_extract/common_lang/monster");
    // The packs, newest vintage first -- the same ordering rule as `resolveItemFile`.
    std::vector<std::pair<int, std::string>> found;
    std::error_code ec;
    for (fs::directory_iterator it(root, ec), end; it != end; it.increment(ec))
    {
        if (ec || !it->is_directory())
            continue;
        const std::string name = it->path().filename().string();
        if (name.rfind("Ver", 0) != 0 || name.find("_monster") == std::string::npos)
            continue;
        found.emplace_back(std::atoi(name.c_str() + 3), it->path().string() + "/");
    }
    std::sort(found.begin(), found.end(),
              [](const std::pair<int, std::string>& a, const std::pair<int, std::string>& b) {
        return a.first > b.first;  // newest vintage first
    });
    const std::string file = "monster_anime_" + std::to_string(artId) + ".png";
    for (const auto& [version, dir] : found)
        if (std::ifstream(dir + file).good())
            return dir;
    return {};
}

// One scan per call, like the unit readers; each column is read INDEPENDENTLY (a missing token keeps its own default
// and is named in `why`) -- see `HostData.h` for the field map and why the battle wiring needs the join.
EffectRow effectRow(long long effectId)
{
    EffectRow out;
    out.id                 = effectId;
    const std::string path = res::envPath("PROBE_EFFECT_MST", "mst_decoded/F_EFFECT_MST.ndjson");
    std::istringstream in(FileUtils::getInstance()->getStringFromFile(path));
    std::string line;
    const std::string id = std::to_string(effectId);
    while (std::getline(in, line))
    {
        bool have = false;
        if (jsonStr(line, "h5t4yBm2", &have) != id || !have)
            continue;
        out.found     = true;
        bool haveName = false, haveType = false, haveParams = false, haveScale = false;
        out.name     = jsonStr(line, "o2ye8th6", &haveName);
        out.type     = (int)jsonNum(line, "I1B7wNWc", &haveType);
        out.params   = jsonStr(line, "2HjxCGo6", &haveParams);
        out.scalePct = (int)jsonNum(line, "avX1k34K", &haveScale);
        out.why = "F_EFFECT_MST " + id + " name='" + out.name + "' type=" + std::to_string(out.type) +
                  " scale=" + std::to_string(out.scalePct) + "% params='" + out.params + "'" +
                  (haveName && haveType && haveParams && haveScale ? " (all 4 tokens read)" : " (a token was ABSENT)");
        break;
    }
    if (!out.found)
        out.why = "F_EFFECT_MST has no row " + id;
    return out;
}

std::string resolveEffectAsset(long long effectId, EffectRow* row)
{
    const EffectRow r = effectRow(effectId);
    if (row)
        *row = r;
    if (!r.found || r.params.empty())
        return {};
    // The client's own branch: every type but 1 takes the Bishamon `.bmb` path; type 1 is an EdgeAnime
    // triple (`unit_anime_...png:cgg:..._cgs_...`) and is NOT a converted `.efkefc` in this corpus.
    if (r.type != 5)
    {
        if (row)
            row->why += "; type != 5 (not the Bishamon family) - no converted asset";
        return {};
    }
    // `parseList(params, ":")` element [0] is the ONLY filename; elements [1..3] are rotation angles.
    std::string file = r.params.substr(0, r.params.find(':'));
    trimInPlace(file);
    const auto dot         = file.rfind('.');
    const std::string stem = dot == std::string::npos ? file : file.substr(0, dot);
    // RESOLVED, never assumed: a hardcoded corpus root resolves nothing on another machine (a Windows package
    // reported "converted asset NOT on disk" for every effect). `PROBE_FX_ROOT` still points a probe at a checkout.
    std::string root = envStr("PROBE_FX_ROOT", res::dir("ffbe_corpus/converted/battle_effect") + "/");
    if (!root.empty() && root.back() != '/')
        root += '/';
    const std::string path = root + stem + ".efkefc";
    if (!FileUtils::getInstance()->isFileExist(path))
    {
        if (row)
            row->why += "; converted asset NOT on disk: " + path;
        return {};
    }
    if (row)
        row->why += " -> " + path;
    return path;
}

// ---- the AI table ----
// One parser, two ways in: `aiRows(aiId)` for the walk, `forEachAiRow` for the census (no second reader to drift).
static bool parseAiRow(const std::string& line, std::string& aiId, HostAiRow& r)
{
    bool haveId = false;
    aiId        = jsonStr(line, "8a6gAwN9", &haveId);
    if (!haveId)
        return false;
    r.id       = aiId;
    bool have  = false;
    r.priority = std::atoi(jsonStr(line, "w7VR6ypY", &have).c_str());
    // `B2FW5Qjq` = `partyTerms#actTerms`: party half `targetId:targetParam:termId:param` (4 fields), act half
    // `termId:param` (2) (`setAiTargetList` 0x1bdebe0 pads); 4-field read dropped every act term.
    const std::vector<std::string> halves = splitOn(jsonStr(line, "B2FW5Qjq", &have), '#');
    for (std::size_t h = 0; h < halves.size() && h < 2; ++h)
    {
        std::vector<HostAiTerm>& into = (h == 0) ? r.partyTerms : r.actTerms;
        const bool partyHalf          = (h == 0);
        for (const std::string& group : splitNonEmpty(halves[h], '@'))
        {
            const std::vector<std::string> f = splitOn(group, ':');
            if (partyHalf ? f.size() < 4 : f.size() < 2)
                continue;  // a malformed group is dropped, never guessed
            HostAiTerm t;
            t.targetId    = partyHalf ? std::atoi(f[0].c_str()) : 0;  // act terms pass targetId 0
            t.targetParam = partyHalf ? f[1] : std::string();         // ... and an empty target param
            t.termId      = partyHalf ? f[2] : f[0];
            t.param       = partyHalf ? f[3] : f[1];
            into.push_back(t);
        }
    }
    r.actTarget                           = std::atoi(jsonStr(line, "piK07TV4", &have).c_str());
    const std::vector<std::string> search = splitOn(jsonStr(line, "VuUTL8v6", &have), ':');
    if (!search.empty())
        r.searchTermId = search[0];
    if (search.size() > 1)
        r.searchTermParam = std::atoi(search[1].c_str());
    r.actionRaw                        = jsonStr(line, "z5hB3P01", &have);
    const std::vector<std::string> act = splitOn(r.actionRaw, '@');
    if (!act.empty())
        r.actionName = act[0];
    // The action's ints are NOT a skill slot (they go to per-slot tables at `[this+0xb38...]`). The SKILL is the
    // row's own `skill` TERM -- `[this+0x358]`, copied to `+0x360` -- and that term is 1-based (`skill:1` = first).
    r.skillIndex = -1;
    if (act.size() > 1)
    {
        std::vector<int> ints;
        for (const std::string& tok : splitNonEmpty(act[1], ','))
            ints.push_back(std::atoi(tok.c_str()));
        for (std::size_t k = 0; k + 1 < ints.size(); k += 2)
            if (ints[k] >= 1)
                r.actionPairs.emplace_back(ints[k], ints[k + 1]);
    }
    r.percent = std::strtof(jsonStr(line, "ixDq7yJ8", &have).c_str(), nullptr);
    return true;
}

// Streamed once per aiId and cached (`F_AI_MST` is ~50k rows); read like `skillEffectRow`, so the two cannot drift.
const std::vector<HostAiRow>& aiRows(const std::string& aiId)
{
    static std::map<std::string, std::vector<HostAiRow>> cache;
    const auto it = cache.find(aiId);
    if (it != cache.end())
        return it->second;

    std::vector<HostAiRow> rows;
    const std::string dir  = envStr("PROBE_MST_DIR", "mst_decoded");
    const std::string path = res::path(dir + "/F_AI_MST.ndjson");
    std::istringstream in(FileUtils::getInstance()->getStringFromFile(path));
    std::string line;
    while (std::getline(in, line))
    {
        HostAiRow r;
        std::string id;
        if (!parseAiRow(line, id, r) || id != aiId)
            continue;
        rows.push_back(std::move(r));
    }
    printf("BATTLEAI: F_AI_MST aiId='%s' -> %zu row(s) in file order (%s)\n", aiId.c_str(), rows.size(), path.c_str());
    return cache.emplace(aiId, std::move(rows)).first->second;
}

// Which aiIds the fixture can put on the field: the parts rows' `8a6gAwN9` column (index 11, one slice of
// `F_MONSTER_PARTS_MST` -- the same fixture `BattleContent` loads).
std::set<std::string> reachableAiIds()
{
    std::set<std::string> out;
    const std::string path = res::path("host/battle_content/parts.tsv");
    std::istringstream in(FileUtils::getInstance()->getStringFromFile(path));
    std::string line;
    while (std::getline(in, line))
    {
        if (line.empty() || line[0] == '#')
            continue;
        std::vector<std::string> f;
        std::size_t start = 0;
        while (true)
        {
            const std::size_t tab = line.find('\t', start);
            f.push_back(line.substr(start, tab == std::string::npos ? std::string::npos : tab - start));
            if (tab == std::string::npos)
                break;
            start = tab + 1;
        }
        if (f.size() > 11)
            out.insert(f[11]);
    }
    return out;
}

// The whole table in one pass, row by row, with no cache: what a census wants (it must not hold ~50k rows).
std::size_t forEachAiRow(const std::function<void(const std::string& aiId, const HostAiRow&)>& fn)
{
    const std::string dir  = envStr("PROBE_MST_DIR", "mst_decoded");
    const std::string path = res::path(dir + "/F_AI_MST.ndjson");
    std::istringstream in(FileUtils::getInstance()->getStringFromFile(path));
    std::string line;
    std::size_t n = 0;
    while (std::getline(in, line))
    {
        HostAiRow r;
        std::string id;
        if (!parseAiRow(line, id, r))
            continue;
        fn(id, r);
        ++n;
    }
    return n;
}

// The grammar, on its own: `skillEffectRow` parsed it, but only while reading a JSON line, so a record from elsewhere
// (the fixture's monster-skill row: `5A8SmwyC`/`a9DvZ70c`/`2kq0BpnD`/`Ha9G5sCS`) could not play. One home.

SkillEffectRow skillEffectRow(const std::string& table,
                              const std::string& idToken,
                              const std::string& nameToken,
                              long long id)
{
    SkillEffectRow out;
    out.id = id;
    // The three tables that carry this record live in the decoded MST directory under their own names;
    // `table` is the file stem (`F_LIMITBURST_MST`). PROBE_MST_DIR moves the whole set.
    const std::string dir  = envStr("PROBE_MST_DIR", "mst_decoded");
    const std::string path = res::path(dir + "/" + table + ".ndjson");
    std::istringstream in(FileUtils::getInstance()->getStringFromFile(path));
    std::string line;
    const std::string ids = std::to_string(id);
    while (std::getline(in, line))
    {
        bool have = false;
        if (jsonStr(line, idToken, &have) != ids || !have)
            continue;
        out.found     = true;
        bool haveName = false;
        out.name      = jsonStr(line, nameToken, &haveName);
        bool haveAf   = false;
        out.raw       = jsonStr(line, "5A8SmwyC", &haveAf);
        if (!haveAf)
        {
            out.why = table + " " + ids + " has no `5A8SmwyC` column";
            return out;
        }
        // Read HERE, parsed in `parseSkillEffectRecord`: damage schedule, target codes, process type and param. A
        // column nobody reads reads as absent, so the read stays with the reader.
        bool haveDf        = false;
        out.damageRaw      = jsonStr(line, "a9DvZ70c", &haveDf);
        bool haveTgt       = false;
        out.targetCodes    = jsonStr(line, "a4hXTIm0", &haveTgt);
        bool haveProc      = false;
        out.processTypeRaw = jsonStr(line, "2kq0BpnD", &haveProc);
        bool haveParam     = false;
        out.paramCsv       = jsonStr(line, "Ha9G5sCS", &haveParam);
        // The attack type, read here and set AFTER the parse overwrites `out` below (the grammar
        // function's signature stays as it is, and a column nobody reads is a column that reads as absent).
        bool haveAt                     = false;
        const std::string attackTypeRaw = jsonStr(line, "Isb1GDe2", &haveAt);
        // The skill's own element CSV, read here and set after the parse for the same reason.
        bool haveEc                     = false;
        const std::string elementCsvRaw = jsonStr(line, "Jn6BbR2P", &haveEc);
        // The skill's `skillType` (the fine before_turn family's kind), read here like the two above.
        bool haveSt                    = false;
        const std::string skillTypeRaw = jsonStr(line, "yjY4GK3X", &haveSt);
        // The grammar moved out (`parseSkillEffectRecord`), so a record from anywhere else can
        // become a `SkillEffectRow` -- this reader's job is to find the row and read its columns.
        const SkillEffectRow parsed = parseSkillEffectRecord(id, out.name, out.raw, out.damageRaw, out.targetCodes,
                                                             out.processTypeRaw, out.paramCsv, table + " " + ids);
        out                         = parsed;  // the parse carries its own `why`, hit or miss
        out.haveAttackType          = haveAt && !attackTypeRaw.empty();
        out.attackType              = out.haveAttackType ? std::atoi(attackTypeRaw.c_str()) : 0;
        out.haveElementCsv          = haveEc && !elementCsvRaw.empty();
        out.elementCsv              = out.haveElementCsv ? elementCsvRaw : std::string();
        out.haveSkillType           = haveSt && !skillTypeRaw.empty();
        out.skillType               = out.haveSkillType ? std::atoi(skillTypeRaw.c_str()) : 0;
        break;
    }
    if (!out.found)
        out.why = table + " has no row " + ids;
    else if (out.segments.empty())
        out.why += " (no parsable segment)";
    return out;
}

SkillEffectRow limitBurstEffectRow(long long lbId, int lbLevel)
{
    // `Ha9G5sCS` here is the LEVEL-1 param (`reserveLimitBurstAction` 0x1c2e184 -> `getLimitBurstLvMst()` +0x28):
    // param and cost only; base frames stand. Keys `PR2HIc71`/`G4L0YIB2`, and a miss = the id is absent.
    SkillEffectRow out = skillEffectRow("F_LIMITBURST_MST", "PR2HIc71", "G4L0YIB2", lbId);
    if (!out.found || lbLevel <= 0)
        return out;
    const std::string dir  = envStr("PROBE_MST_DIR", "mst_decoded");
    const std::string path = res::path(dir + "/F_LIMITBURST_LV_MST.ndjson");
    std::istringstream in(FileUtils::getInstance()->getStringFromFile(path));
    std::string line;
    const std::string ids = std::to_string(lbId);
    const std::string lvs = std::to_string(lbLevel);
    while (std::getline(in, line))
    {
        bool have = false;
        if (jsonStr(line, "PR2HIc71", &have) != ids || !have)
            continue;
        if (jsonStr(line, "7wV3QZ80", &have) != lvs || !have)
            continue;
        bool haveParam          = false;
        const std::string param = jsonStr(line, "Ha9G5sCS", &haveParam);
        bool haveCost           = false;
        // `7LIoPpG9` -> +0x24 = `getCost`, the GAUGE MAXIMUM (`parseObject` 0x1cd56b0); `T3Zcf40Q` (+0x40) =
        // `getNeedExp`, the level-up EXP. The cost that grew +50/level was the tell.
        const std::string cost = jsonStr(line, "7LIoPpG9", &haveCost);
        if (haveParam && !param.empty())
            out.paramCsv = param;
        out.lbLevel = lbLevel;
        out.lbCost  = haveCost ? std::atoi(cost.c_str()) : 0;
        out.why += " [level row " + lvs + ": param " + out.paramCsv + ", cost " + std::to_string(out.lbCost) + "]";
        return out;
    }
    out.why += " [F_LIMITBURST_LV_MST has no row " + ids + " level " + lvs + " -- the base row's level-1 param stands]";
    return out;
}

SkillEffectRow magicEffectRow(long long magicId)
{
    // `F_MAGIC_MST`: key `QV1HE7Wq`, name `G4L0YIB2`, all 491 rows carry the record; `a9DvZ70c` is the same damage
    // token as the LB rows, so the damage schedule comes through this parser unchanged.
    return skillEffectRow("F_MAGIC_MST", "QV1HE7Wq", "G4L0YIB2", magicId);
}

SkillEffectRow abilityEffectRow(long long abilityId)
{
    // `F_ABILITY_MST`: primary key `Ga5V42LZ`. 22,499 of 44,021 rows carry a >= 4-field `5A8SmwyC` (the
    // peer note's census) -- the rest are passive/empty rows, and a miss says so in `why`.
    return skillEffectRow("F_ABILITY_MST", "Ga5V42LZ", "G4L0YIB2", abilityId);
}

SkillEffectRow unitEffectRow(long long unitId)
{
    // The BASIC ATTACK uses the ATTACKER'S OWN `F_UNIT_MST` row (`3HriTp6B`): `procAttack` 0x1bc3cdc takes
    // slot 0xf18 (0x1c2c38c -> `UnitMst+0x158`; `playBattleEffect` 0x1bc3f80) -- NOT `F_ABILITY_MST` 120981.
    return skillEffectRow("F_UNIT_MST", "3HriTp6B", "G4L0YIB2", unitId);
}

EffectGroupRow effectGroupRow(long long groupId)
{
    EffectGroupRow out;
    out.id                 = groupId;
    const std::string path = res::envPath("PROBE_EFFECT_GROUP_MST", "mst_decoded/F_EFFECT_GROUP_MST.ndjson");
    std::istringstream in(FileUtils::getInstance()->getStringFromFile(path));
    std::string line;
    const std::string ids = std::to_string(groupId);
    while (std::getline(in, line))
    {
        bool have = false;
        if (jsonStr(line, "qIy86WvJ", &have) != ids || !have)
            continue;
        out.found     = true;
        bool haveName = false, haveAf = false, haveSnd = false, haveShk = false;
        std::string parseNotes;
        out.name       = jsonStr(line, "h9UFW3qt", &haveName);
        out.raw        = jsonStr(line, "5A8SmwyC", &haveAf);
        out.soundFrame = jsonStr(line, "1fVZ3rKd", &haveSnd);
        out.shakeFrame = jsonStr(line, "rPHs9p8F", &haveShk);
        if (haveShk && !out.shakeFrame.empty())
        {
            // Shake: 5 ints + 2 floats; fewer than 6 fields is an unknown shape -- say so, never default.
            const auto f = splitOn(out.shakeFrame, ':');
            if (f.size() >= 6)
            {
                out.shake.present = true;
                out.shake.frame   = (int)std::strtol(f[0].c_str(), nullptr, 10);
                out.shake.mode    = (int)std::strtol(f[1].c_str(), nullptr, 10);
                out.shake.rangeX  = (int)std::strtol(f[2].c_str(), nullptr, 10);
                out.shake.rangeY  = (int)std::strtol(f[3].c_str(), nullptr, 10);
                out.shake.count   = (int)std::strtol(f[4].c_str(), nullptr, 10);
                out.shake.time    = std::strtof(f[5].c_str(), nullptr) / 60.0f;  // frames -> seconds
                if (f.size() >= 7)
                    out.shake.time2 = std::strtof(f[6].c_str(), nullptr) / 60.0f;
            }
        }
        if (haveSnd && !out.soundFrame.empty())
        {
            // `frame:cue:kind`, comma-separated; the consumer adds the caller's frame to f0 (`add w2, w27,
            // w20` @0x19f5000). Fewer than 3 fields = a shape this reader does not know, said so.
            for (const std::string& seg : splitNonEmpty(out.soundFrame, ','))
            {
                const auto f = splitOn(seg, ':');
                if (f.size() < 3)
                {
                    parseNotes += "; soundFrame segment '" + seg + "' has fewer than 3 fields";
                    continue;
                }
                SoundCue s;
                s.frame = (int)std::strtol(f[0].c_str(), nullptr, 10);
                s.cue   = (int)std::strtol(f[1].c_str(), nullptr, 10);
                s.kind  = (int)std::strtol(f[2].c_str(), nullptr, 10);
                out.sounds.push_back(s);
            }
        }
        if (!haveAf)
        {
            out.why = "F_EFFECT_GROUP_MST " + ids + " has no `5A8SmwyC` column";
            return out;
        }
        for (const std::string& seg : splitNonEmpty(out.raw, ','))
        {
            const auto f = splitOn(seg, ':');
            if (f.size() < 8)
            {
                out.why = "F_EFFECT_GROUP_MST " + ids + " segment '" + seg + "' has " + std::to_string(f.size()) +
                          " fields, not 8";
                continue;
            }
            EffectGroupSegment s;
            s.frame    = (int)std::strtol(f[0].c_str(), nullptr, 10);
            s.effectId = std::strtoll(f[1].c_str(), nullptr, 10);
            s.field2   = (int)std::strtol(f[2].c_str(), nullptr, 10);
            s.field3   = (int)std::strtol(f[3].c_str(), nullptr, 10);
            s.anchorX  = (int)std::strtol(f[4].c_str(), nullptr, 10);
            s.anchorY  = (int)std::strtol(f[5].c_str(), nullptr, 10);
            s.offsetX  = (int)std::strtol(f[6].c_str(), nullptr, 10);
            s.offsetY  = (int)std::strtol(f[7].c_str(), nullptr, 10);
            out.segments.push_back(s);
        }
        out.why = "F_EFFECT_GROUP_MST " + ids + " name='" + out.name + "' 5A8SmwyC='" + out.raw + "' -> " +
                  std::to_string(out.segments.size()) + " segment(s)" +
                  (haveName && haveAf && haveSnd && haveShk ? "" : " (a token was ABSENT)");
        if (out.shake.present)
            out.why += "; shake frame " + std::to_string(out.shake.frame) + " mode " + std::to_string(out.shake.mode) +
                       " range (" + std::to_string(out.shake.rangeX) + "," + std::to_string(out.shake.rangeY) +
                       ") count " + std::to_string(out.shake.count) + " time " + std::to_string(out.shake.time) + "s";
        else if (haveShk && !out.shakeFrame.empty())
            out.why += "; shakeFrame '" + out.shakeFrame + "' NOT parsed (a shape this reader does not know)";
        if (!out.sounds.empty())
            out.why += "; soundFrame='" + out.soundFrame + "' -> " + std::to_string(out.sounds.size()) + " sound(s)";
        out.why += parseNotes;
        break;
    }
    if (!out.found)
        out.why = "F_EFFECT_GROUP_MST has no row " + ids;
    else if (out.segments.empty())
        out.why += " (no parsable segment)";
    return out;
}

float effectAnchorValue(int anchor, float origin, float size)
{
    // The corrected table from the peer note's audit box: arms 1 and 4 are both `origin`, 2/5 the
    // midpoint, 3/6 the far edge. The first implementation had 1/4 random and the audit overturned it.
    switch (anchor)
    {
    case 2:
    case 5:
        return origin + size * 0.5f;
    case 3:
    case 6:
        return origin + size;
    case 1:
    case 4:
        return origin;
    default:
        return 0.0f;  // not a value the game emits
    }
}

bool effectAnchorJitters(int anchor)
{
    return anchor > 3;  // `csel w8, wzr, wNN, gt` at 0x19f46a8 / 0x19f46fc
}

// `F_UNIT_MST`'s packed stand column -- see `HostData.h` for what it is and why the card needs it. One row
// per unit id (token `3HriTp6B`), one packed value (token `b42ICFMc`) `offsetX:offsetY:scale`.
UnitStandRow unitStandRow(int unitId)
{
    UnitStandRow out;
    const std::string path = res::envPath("PROBE_UNIT_MST", "mst_decoded/F_UNIT_MST.ndjson");
    std::istringstream in(FileUtils::getInstance()->getStringFromFile(path));
    std::string line;
    const std::string id = std::to_string(unitId);
    while (std::getline(in, line))
    {
        bool have = false;
        if (jsonStr(line, "3HriTp6B", &have) != id || !have)
            continue;
        const std::string packed = jsonStr(line, "b42ICFMc", &have);
        if (!have)
            break;
        if (std::sscanf(packed.c_str(), "%d:%d:%f", &out.offsetX, &out.offsetY, &out.scale) == 3)
        {
            out.scale /= 100.0f;  // the table stores hundredths (150 -> 1.5)
            out.found = true;
        }
        else
            printf("PROBE: unitStandRow %d - packed column '%s' is not x:y:scale\n", unitId, packed.c_str());
        break;
    }
    return out;
}

// The top-level members of one JSON object, by a depth walk: key -> raw value (strings unquoted, nested
// objects/arrays with brackets). A token search would read a nested key by mistake (`level` under `esper`).
static void jsonMembers(const std::string& obj, std::map<std::string, std::string>& out)
{
    std::size_t i = 0;
    int depth     = 0;
    while (i < obj.size())
    {
        const char c = obj[i];
        if (c == '"')
        {
            const std::size_t start = ++i;
            while (i < obj.size() && obj[i] != '"')
                i += obj[i] == '\\' ? 2 : 1;
            const std::string key = obj.substr(start, i - start);
            ++i;
            if (depth != 1)
                continue;
            while (i < obj.size() && (obj[i] == ' ' || obj[i] == ':' || obj[i] == '\n' || obj[i] == '\r'))
                ++i;
            if (i < obj.size() && obj[i] == '"')
            {
                const std::size_t s = ++i;
                while (i < obj.size() && obj[i] != '"')
                    i += obj[i] == '\\' ? 2 : 1;
                out[key] = obj.substr(s, i - s);
                ++i;
            }
            else if (i < obj.size() && (obj[i] == '{' || obj[i] == '['))
            {
                const char open     = obj[i];
                const char close    = open == '{' ? '}' : ']';
                int d               = 0;
                const std::size_t s = i;
                while (i < obj.size())
                {
                    if (obj[i] == '"')
                    {
                        ++i;
                        while (i < obj.size() && obj[i] != '"')
                            i += obj[i] == '\\' ? 2 : 1;
                    }
                    else if (obj[i] == open)
                        ++d;
                    else if (obj[i] == close && --d == 0)
                    {
                        ++i;
                        break;
                    }
                    ++i;
                }
                out[key] = obj.substr(s, i - s);
            }
            else
            {
                const std::size_t s = i;
                while (i < obj.size() && obj[i] != ',' && obj[i] != '}')
                    ++i;
                std::string v = obj.substr(s, i - s);
                while (!v.empty() && (v.back() == ' ' || v.back() == '\n' || v.back() == '\r'))
                    v.pop_back();
                out[key] = v;
            }
            continue;
        }
        if (c == '{' || c == '[')
            ++depth;
        else if (c == '}' || c == ']')
            --depth;
        ++i;
    }
}

static int jsonMemberInt(const std::map<std::string, std::string>& m, const char* key, int fallback = 0)
{
    const auto it = m.find(key);
    return it == m.end() || it->second.empty() || it->second == "null" ? fallback : std::atoi(it->second.c_str());
}

// The companion rows the synthetic server serves -- see `HostData.h`. Shape and provenance: the emulator
// harness's companion export; the client's `ReinforcementResponse` (`9Tp2fiyB`) is the payload they fill.
const std::vector<CompanionRow>& companionRows()
{
    static std::vector<CompanionRow> rows;
    static bool loaded = false;
    if (loaded)
        return rows;
    loaded                 = true;
    const std::string path = res::envPath("PROBE_COMPANIONS", "host/friends_rows.json");
    const std::string text = FileUtils::getInstance()->getStringFromFile(path);
    if (text.empty())
    {
        printf("PREP: companion rows NOT READABLE (%s) -- the picker has no rows\n", path.c_str());
        return rows;
    }
    const std::size_t key = text.find("\"companions\"");
    std::size_t i         = key == std::string::npos ? std::string::npos : text.find('[', key);
    if (i == std::string::npos)
    {
        printf("PREP: %s has no 'companions' array\n", path.c_str());
        return rows;
    }
    ++i;
    while (i < text.size())
    {
        if (text[i] != '{')
        {
            if (text[i] == ']')
                break;
            ++i;
            continue;
        }
        const std::size_t start = i;
        int depth               = 0;
        while (i < text.size())
        {
            if (text[i] == '"')
            {
                ++i;
                while (i < text.size() && text[i] != '"')
                    i += text[i] == '\\' ? 2 : 1;
            }
            else if (text[i] == '{')
                ++depth;
            else if (text[i] == '}' && --depth == 0)
            {
                ++i;
                break;
            }
            ++i;
        }
        std::map<std::string, std::string> m;
        jsonMembers(text.substr(start, i - start), m);
        CompanionRow r;
        r.friendId = jsonMemberInt(m, "friend_id");
        r.handle   = m.count("handle_name") ? m["handle_name"] : std::string();
        r.teamLv   = jsonMemberInt(m, "team_lv");
        r.emblemId = jsonMemberInt(m, "emblem_id");
        r.unitId   = jsonMemberInt(m, "unit_id");
        r.level    = jsonMemberInt(m, "level", 1);
        r.lbLevel  = jsonMemberInt(m, "lb_level");
        r.lbExp    = jsonMemberInt(m, "lb_exp");
        if (m.count("stats"))
        {
            std::map<std::string, std::string> s;
            jsonMembers(m["stats"], s);
            r.hp  = jsonMemberInt(s, "hp");
            r.mp  = jsonMemberInt(s, "mp");
            r.atk = jsonMemberInt(s, "atk");
            r.def = jsonMemberInt(s, "def");
            r.mag = jsonMemberInt(s, "mag");
            r.spr = jsonMemberInt(s, "spr");
        }
        if (m.count("esper") && m["esper"] != "null")
        {
            std::map<std::string, std::string> e;
            jsonMembers(m["esper"], e);
            r.hasEsper    = true;
            r.esperId     = jsonMemberInt(e, "id");
            r.esperRarity = jsonMemberInt(e, "rarity");
            r.esperLevel  = jsonMemberInt(e, "level");
        }
        if (m.count("vision_card") && m["vision_card"] != "null")
            r.visionCard = m["vision_card"];
        if (m.count("equipment"))
        {
            const std::string& eq = m["equipment"];
            for (std::size_t p = 0; p < eq.size(); ++p)
                if (eq[p] == '"')
                {
                    const std::size_t s = ++p;
                    while (p < eq.size() && eq[p] != '"')
                        ++p;
                    r.equipment.push_back(eq.substr(s, p - s));
                }
        }
        if (m.count("abilities"))
        {
            const std::string& ab = m["abilities"];
            for (std::size_t p = 0; p < ab.size(); ++p)
                if (std::isdigit(static_cast<unsigned char>(ab[p])))
                    r.abilities.push_back(std::atoi(ab.c_str() + p));
        }
        rows.push_back(std::move(r));
    }
    printf("PREP: %zu companion row(s) <- %s\n", rows.size(), path.c_str());
    printf(
        "PREP_STATE: companion rows are SERVER state -- friendId, handle, emblemId, teamLv, unitId, level, lbLevel,"
        " lbExp, abilities, equipment, esper(id/rarity/level), visionCard; the six stats and the esper CSV are"
        " derived server-side from master data\n");
    return rows;
}

// `F_UNIT_MST`'s MOVE columns (see `HostData.h` for the token map and the consumers). One scan per call,
// like `unitStandRow`; the caller is the actor registration, so it runs once per field unit at build.
UnitMoveRow unitMoveRow(int unitId)
{
    UnitMoveRow out;
    const std::string path = res::envPath("PROBE_UNIT_MST", "mst_decoded/F_UNIT_MST.ndjson");
    std::istringstream in(FileUtils::getInstance()->getStringFromFile(path));
    std::string line;
    const std::string id = std::to_string(unitId);
    while (std::getline(in, line))
    {
        bool have = false;
        if (jsonStr(line, "3HriTp6B", &have) != id || !have)
            continue;
        out.found = true;
        // Columns are read INDEPENDENTLY: chaining on `have` skipped the rest, and `found` was set either way.
        // `columns` bitmasks the tokens present, so a partial row is reported, never a full read.
        bool haveSpeed = false, haveType = false, haveEsc = false, haveOffset = false;
        out.moveSpeed          = (int)jsonNum(line, "rB70Ls63", &haveSpeed);
        out.attackMoveType     = (int)jsonNum(line, "rtw4F6hn", &haveType);
        out.escapeMoveType     = (int)jsonNum(line, "1AXeT8Hg", &haveEsc);
        const std::string pair = jsonStr(line, "LBye01Wi", &haveOffset);
        if (haveOffset)
        {
            // `x:y,x2:y2` -- the first pair is `+0x190` (the move offset) and the second `+0x198` (the
            // limit-burst twin). A single pair is valid (the second string's parse is size-gated).
            float x = 0.0f, y = 0.0f, x2 = 0.0f, y2 = 0.0f;
            const int n = std::sscanf(pair.c_str(), "%f:%f,%f:%f", &x, &y, &x2, &y2);
            if (n >= 2)
                out.moveOffset = ax::Vec2(x, y);
            if (n == 4)
                out.moveOffsetLb = ax::Vec2(x2, y2);
            else if (n < 2)
                printf("PROBE: unitMoveRow %d - column 'LBye01Wi' is not x:y[,x:y] ('%s')\n", unitId, pair.c_str());
        }
        out.columns = (haveSpeed ? 1 : 0) | (haveType ? 2 : 0) | (haveEsc ? 4 : 0) | (haveOffset ? 8 : 0);
        break;
    }
    return out;
}
// (`B6H34Mea`). Used by the account VALIDATION and by the exp gauge, so the table has exactly one reader.

TeamLvRow teamLvRow(long long level)
{
    TeamLvRow out;
    const std::string path = res::envPath("PROBE_TEAM_LV_TABLE", "mst_decoded/F_TEAM_LV_MST.ndjson");
    std::istringstream in(FileUtils::getInstance()->getStringFromFile(path));
    std::string line;
    while (std::getline(in, line))
    {
        bool have         = false;
        const long long l = jsonNum(line, "7wV3QZ80", &have);
        if (have && l == level)
        {
            out.ap      = jsonNum(line, "B6kyCQ9M");
            out.needExp = jsonNum(line, "B6H34Mea");
            break;
        }
    }
    return out;
}

// `PROBE_PLAYER_SET="gil=150000000;UserTeamInfo.actionPoint=1234567"` -- override values for one run, no file
// edit. Bare field names are resolved across classes; qualified ones name the class directly.
static void applyPlayerSet(PlayerState& out)
{
    const std::string sets = envStr("PROBE_PLAYER_SET", "");
    for (size_t p = 0; p < sets.size();)
    {
        const auto end = sets.find(';', p);
        std::string kv = sets.substr(p, end == std::string::npos ? std::string::npos : end - p);
        p              = (end == std::string::npos) ? sets.size() : end + 1;
        const auto eq  = kv.find('=');
        if (eq == std::string::npos)
            continue;
        std::string k = kv.substr(0, eq), v = kv.substr(eq + 1);
        trimInPlace(k);
        trimInPlace(v);
        const auto dot = k.find('.');
        if (dot != std::string::npos)
            out.byClass[k.substr(0, dot)][k.substr(dot + 1)] = v;
        else
        {
            const std::string cls                              = out.classOf(k);
            out.byClass[cls.empty() ? "UserTeamInfo" : cls][k] = v;
        }
    }
    if (!sets.empty())
        printf("PROBE: player_state overridden by PROBE_PLAYER_SET=%s\n", sets.c_str());
}

PlayerState& playerState()
{
    static PlayerState s = [] {
        PlayerState out;
        out.dir = envStr("PROBE_PLAYER_STATE", hostDir() + "/player_state");
        // ok stays false when no class table is readable, and every caller reports the absence rather than
        // defaulting to zeroes that would look like real state.
        out.load();
        if (!out.ok)
            return out;
        applyPlayerSet(out);
        if (envStr("PROBE_PLAYER_SAVE", "") == "1")
            out.save();
        out.validate();
        return out;
    }();
    return s;
}

// The header gauges' fill: `getActionPointRate()` (0x1d87b4c) = min(actionPoint/actionPointMax, 1); `UIHeader::
// setExpBarWidth` (0x209a904) = min(exp/getNeedUserExp(rank+1), 1), with `exp <= 0` empty and a max rank full.
float staminaRate()
{
    const auto& ps     = playerState();
    const long long ap = ps.num("UserTeamInfo", "actionPoint");
    const long long mx = ps.num("UserTeamInfo", "actionPointMax");
    return mx <= 0 ? 0.0f : std::min(1.0f, (float)ap / (float)mx);
}

float expRate()
{
    const auto& ps      = playerState();
    const long long lv  = ps.num("UserTeamInfo", "lv");
    const long long exp = ps.num("UserTeamInfo", "exp");
    if (exp <= 0)
        return 0.0f;
    const long long need = teamLvRow(lv + 1).needExp;
    if (need <= 0)
        return 1.0f;  // the client's max-rank path: no need-exp => full bar
    return std::min(1.0f, (float)exp / (float)need);
}

// The instance state, reported separately from the session because it is a different record: the
// client fills it from `UserTeamInfoResponse` / `UserDiamondInfo`'s writers, not from the login response.
void printPlayerState(const char* tag)
{
    const auto& p = playerState();
    if (!p.ok)
    {
        printf("%s: player_state = NOT READABLE (%s) -- the header's numbers have no source\n", tag, p.dir.c_str());
        return;
    }
    const std::string rows =
        p.listRowCount() ? ", " + std::to_string(p.listRowCount()) + " list row(s)" : std::string();
    printf("%s: player_state = %s  (%d class table(s), %lld field(s)%s; keys are the recovered client getter names)\n",
           tag, p.dir.c_str(), p.files, p.fieldCount(), rows.c_str());
    printf("%s:   UserTeamInfo: rank(lv)=%lld exp=%lld gil=%lld actionPoint=%lld/%lld\n", tag,
           p.num("UserTeamInfo", "lv"), p.num("UserTeamInfo", "exp"), p.num("UserTeamInfo", "gil"),
           p.num("UserTeamInfo", "actionPoint"), p.num("UserTeamInfo", "actionPointMax"));
    printf("%s:   lapis paid=%lld free=%lld -> total=%lld (getTotalDiamond sums the two)\n", tag,
           p.num("UserDiamondInfo", "diaPaid"), p.num("UserDiamondInfo", "diaFree"), p.totalDiamond());
}

// ---- the client's UI text ----
// Key -> English from `scripts/game_text.py`; the layout names a row, the code a loc key (`TitleScene::setLayout`).
const std::map<std::string, std::string>& uiTextTable()
{
    static const std::map<std::string, std::string> t = [] {
        std::map<std::string, std::string> out;
        const std::string path = res::envPath("PROBE_GAME_TEXT", "ffbe/game_text.tsv");
        std::istringstream in(FileUtils::getInstance()->getStringFromFile(path));
        std::string line;
        while (std::getline(in, line))
        {
            if (line.empty() || line[0] == '#')
                continue;
            const auto tab = line.find('\t');
            if (tab == std::string::npos)
                continue;
            out[line.substr(0, tab)] = line.substr(tab + 1);
        }
        return out;
    }();
    return t;
}

std::string uiText(const std::string& key)
{
    const auto& t = uiTextTable();
    const auto it = t.find(key);
    return it == t.end() ? std::string() : it->second;
}

std::string uiTextOr(const char* key, const char* fallback)
{
    const std::string text = uiText(key);
    return text.empty() ? std::string(fallback) : text;
}

// `TitleScene::setTitle` asks `DefineMst::isExists` (0x1e58f4c) for `ENABLE_TITLE_CUSTOM_BG` and takes CUSTOM when
// non-empty. `mst_decoded/F_DEFINE_MST.ndjson`: `AK8Nn7ta` key, `G4L0YIB2` desc, `YjIUDJ97` value, `\/` unescaped.
std::string mstDefine(const std::string& key)
{
    const std::string path = res::envPath("PROBE_DEFINE_MST", "mst_decoded/F_DEFINE_MST.ndjson");
    std::istringstream in(FileUtils::getInstance()->getStringFromFile(path));
    std::string line;
    while (std::getline(in, line))
    {
        // NOTE: the emitted NDJSON has NO space after the colon (`"AK8Nn7ta":"..."`) - `json.dumps` with
        // compact separators. Matching on `": "` silently finds nothing, which is exactly what happened first.
        if (line.find("\"AK8Nn7ta\":\"" + key + "\"") == std::string::npos)
            continue;
        const auto pos = line.find("\"YjIUDJ97\":\"");
        if (pos == std::string::npos)
            return std::string();
        const auto b  = pos + std::string("\"YjIUDJ97\":\"").size();
        const auto e  = line.find('"', b);
        std::string v = line.substr(b, e - b);
        for (std::size_t i = 0; (i = v.find("\\/", i)) != std::string::npos;)
            v.replace(i, 2, "/");
        return v;
    }
    return std::string();
}

// One value out of a `text_decoded/F_TEXT_*.ndjson` row: `{"key": "...", "v": ["EN", ...]}` -- a DIFFERENT shape
// from the MST ndjson `jsonStr` reads (`"token":"value"`), which is why this is its own reader.
std::string fTextValue(const std::string& path, const std::string& key)
{
    std::istringstream in(FileUtils::getInstance()->getStringFromFile(path));
    std::string line;
    const std::string pat = "\"key\": \"" + key + "\"";
    while (std::getline(in, line))
    {
        if (line.find(pat) == std::string::npos)
            continue;
        const auto v = line.find("\"v\": [");
        if (v == std::string::npos)
            return {};
        const auto q1 = line.find('"', v + 6);
        if (q1 == std::string::npos)
            return {};
        const auto q2 = line.find('"', q1 + 1);
        if (q2 == std::string::npos)
            return {};
        std::string s = line.substr(q1 + 1, q2 - q1 - 1);
        for (std::size_t i = 0; (i = s.find("\\/", i)) != std::string::npos;)
            s.replace(i, 2, "/");
        return s;
    }
    return {};
}

// Three gates, in the client's order, each REPORTED: the decorate id names an owned row, that row's master id resolves
// in the shipped MST, and the level is >= 1 -- level 0 derefs the grow row at -1 (`getGrowthRate`).
VisionCardState resolveHomeVisionCard()
{
    VisionCardState s;
    const std::string decorate = playerState().str("UserTeamInfo", "decorateHomeVcId");
    if (decorate.empty())
    {
        s.why = "decorateHomeVcId is empty -> none";
        return s;
    }
    // The key string is what `UserVisionCardInfoList::exist()` compares; the row's identity is its vc id.
    const std::map<std::string, std::string>* owned = nullptr;
    long long vcId                                  = 0;
    for (const auto& kv : playerState().listRows["UserVisionCardInfo"])
    {
        const auto k = kv.second.find("key");
        if (k != kv.second.end() && k->second == decorate)
        {
            owned = &kv.second;
            vcId  = kv.first;
            break;
        }
    }
    if (!owned && decorate.find_first_not_of("0123456789") == std::string::npos)
    {
        vcId  = std::atoll(decorate.c_str());  // the APK fixture's key defaults to the id string
        owned = playerState().listRow("UserVisionCardInfo", vcId);
    }
    if (!owned)
    {
        s.why = "decorateHomeVcId='" + decorate + "' names no UserVisionCardInfo row -> none";
        return s;
    }
    const auto lv = owned->find("level");
    s.level       = (lv == owned->end()) ? 0 : std::atoi(lv->second.c_str());
    if (s.level < 1)
    {
        s.why = "owned row " + std::to_string(vcId) + " has level " + std::to_string(s.level) +
                " (the client derefs the grow table at level-1) -> none";
        return s;
    }
    // The master row: DispType + the art-filename id. No row -> the client's `objectForKey` is null -> none.
    const std::string mst = res::envPath("PROBE_VISION_CARD_MST", "mst_decoded/F_VISION_CARD_MST.ndjson");
    std::istringstream in(FileUtils::getInstance()->getStringFromFile(mst));
    std::string line;
    bool found = false;
    while (std::getline(in, line))
    {
        bool have          = false;
        const long long id = jsonNum(line, "5giCMUd2", &have);
        if (!have || id != vcId)
            continue;
        s.dispType = (int)jsonNum(line, "8s9wNSpd");
        s.fileId   = jsonNum(line, "efb6J8AZ");
        found      = true;
        break;
    }
    if (!found)
    {
        s.why = "no F_VISION_CARD_MST row for " + std::to_string(vcId) + " -> none";
        return s;
    }
    if (s.fileId == 0)
        s.fileId = vcId;
    s.equipped = true;
    s.vcId     = vcId;
    s.nameEn   = fTextValue(res::envPath("PROBE_VC_NAME_TEXT", "text_decoded/F_TEXT_VISION_CARD_NAME.ndjson"),
                            "MST_VISION_CARD_NAME_" + std::to_string(vcId));
    s.bgmName  = fTextValue(res::envPath("PROBE_VC_BGM_TEXT", "text_decoded/F_TEXT_VISION_CARD_BGM.ndjson"),
                            "MST_VISION_CARD_BGM_NAME_" + std::to_string(vcId));
    s.why      = "equipped vc=" + std::to_string(vcId) + " level=" + std::to_string(s.level) +
                 " dispType=" + std::to_string(s.dispType) + " name='" + s.nameEn + "' bgm='" + s.bgmName + "'";
    return s;
}

const UnitIndex& unitIndex()
{
    static const UnitIndex ix = [] {
        UnitIndex out;
        const std::string path = res::envPath("PROBE_UNIT_INDEX", "ffbe/unit_index.tsv");
        const std::string data = FileUtils::getInstance()->getStringFromFile(path);
        if (data.empty())
        {
            printf("PROBE: unit_index  = NOT READABLE (%s)\n", path.c_str());
            return out;
        }
        out.ok          = true;
        std::size_t pos = 0;
        while (pos < data.size())
        {
            std::size_t eol = data.find('\n', pos);
            if (eol == std::string::npos)
                eol = data.size();
            std::string line = data.substr(pos, eol - pos);
            pos              = eol + 1;
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (line.empty())
                continue;
            if (line[0] == '#')
            {
                // `# define UNIT_ROLE_TYPE_FLG=1 table=... ` -- the switch `UnitDetailCommonScene::
                // setUnitLayoutUI()` branches on. Parsed here so the screen FOLLOWS the data.
                const std::string key = "# define UNIT_ROLE_TYPE_FLG=";
                if (line.rfind(key, 0) == 0)
                    out.roleTypeFlg = std::atoi(line.c_str() + key.size());
                continue;
            }

            // unitId \t nameEn \t nameJp \t rarity \t series \t titleId \t hasEn \t assetDir
            const auto f = splitTabs(line);
            if (f.size() < 8)
                continue;
            // A unit key is a 9-digit id; anything else is no record. A bare header row parses as a unit whose assetDir
            // is the literal "assetDir": it counts as "has art" and takes a party slot.
            if (f[0].empty() || f[0].find_first_not_of("0123456789") != std::string::npos)
            {
                ++out.skippedNonIdRows;
                continue;
            }
            UnitIdentity u;
            u.found       = true;
            u.nameEn      = f[1];
            u.nameJp      = f[2];
            u.rarity      = std::atoi(f[3].c_str());
            u.series      = f[4];
            u.gameTitleId = std::atoi(f[5].c_str());
            u.hasEn       = (f[6] == "1");
            u.assetDir    = f[7];  // still the table's path; `unitArtDir` resolves it at the draw site
            u.hasArt      = !u.assetDir.empty();
            // Stats + level, emitted AFTER the identity columns so these indices never move:
            //   f[8]=maxLv  f[9]=growthType  f[10]=materiaCnt  f[11]=expPatternID  f[12..17]=the six stats
            if (f.size() >= 18)
            {
                u.maxLv      = std::atoi(f[8].c_str());
                u.growthType = std::atoi(f[9].c_str());
                for (int i = 0; i < 6; ++i)
                    u.stats[i] = f[12 + i];
            }
            // Job/role, emitted after the stats: f[18]=jobId f[19]=jobEn f[20]=jobJp
            // f[21]=roleIds f[22]=roleEn f[23]=roleIcons
            if (f.size() >= 24)
            {
                u.jobId     = f[18];
                u.jobEn     = f[19];
                u.jobJp     = f[20];
                u.roleIds   = f[21];
                u.roleEn    = f[22];
                u.roleIcons = f[23];
            }
            // Appended last, so no index moves: f[24] = the SERIES ROOT's rare -- NOT read (not `getFirstGetRarity`);
            // f[25] = nvType, the unit's OWN NV type; the ability gate's attenuation.
            if (f.size() >= 26)
                u.nvType = std::atoi(f[25].c_str());
            //   f[26] = limitBurstId, f[27] = its EN name, f[28] = its ICON FILE - appended after nvType,
            //   read only when the artifact is long enough so an older emit cannot mis-assign a column.
            if (f.size() >= 28)
            {
                u.limitBurstId   = std::atoi(f[26].c_str());
                u.limitBurstName = f[27];
            }
            if (f.size() >= 29)
                u.limitBurstIcon = f[28];
            //   f[29] = tribe -- appended for the same reason as the others.
            if (f.size() >= 30)
                u.tribe = f[29];
            //   f[30] = the burst's DESCRIPTION text (`MST_LIMITBURST_DESCRIPTION_<id>`, the ability menu's
            //   `magic_text`); appended after tribe so an older emit cannot mis-assign a column.
            if (f.size() >= 31)
                u.limitBurstDesc = f[30];
            //   f[31] = the LB-crystal drop-check count (`UnitMst+0x170`, `DjNRx0d6`) -- appended after the
            //   description for the same reason as every other append: an older emit cannot mis-assign it.
            if (f.size() >= 32)
                u.dropCheckCnt = std::max(0, std::atoi(f[31].c_str()));
            //   f[32] = the material class (`UnitMst+0x138`, `2odVXyT8`) -- appended last, same reason.
            if (f.size() >= 33)
                u.useType = std::atoi(f[32].c_str());
            //   f[33] = the equip-category CSV (`yY7U9TsP`) -- appended after useType, same rule.
            if (f.size() >= 34)
                u.equipCategories = f[33];
            //   f[34] = `joinParty` (`UnitMst+0x100`, `wSB84Usi`) -- appended after equipCategories, same rule.
            if (f.size() >= 35)
                u.joinParty = std::atoi(f[34].c_str());
            //   f[35..38] = the remaining isComposable inputs, appended in the same rule: the six param-up
            //   counts as the CSV the table carries, then adjustParamMax, adjustMixLbExp, affinityType.
            if (f.size() >= 39)
            {
                u.adjustParamUp  = f[35];
                u.adjustParamMax = std::atoi(f[36].c_str());
                u.adjustMixLbExp = std::atoi(f[37].c_str());
                u.affinityType   = std::atoi(f[38].c_str());
            }
            //   f[39] = the series rarity the user-filter's arm 20 compares (derived; see ClientData.h).
            if (f.size() >= 40)
                u.seriesRarity = std::atoi(f[39].c_str());
            //   f[40] = four magic levels, one per magic type, as the CSV the table carries.
            //   f[41] = the leader-skill id (0 = none).
            if (f.size() >= 42)
                u.leaderSkillId = std::atoi(f[41].c_str());
            //   f[42], f[43] = the eight element and eight status resistances (CSVs; negatives are meaningful).
            if (f.size() >= 44)
            {
                for (auto [col, dest] : {std::pair{42, &u.elementResist}, std::pair{43, &u.statusResist}})
                {
                    std::size_t at = 0;
                    for (int slot = 0; slot < 8; ++slot)
                    {
                        const std::size_t comma = f[col].find(',', at);
                        (*dest)[slot]           = std::atoi(f[col].substr(at, comma - at).c_str());
                        if (comma == std::string::npos)
                            break;
                        at = comma + 1;
                    }
                }
            }
            //   f[44], f[45] = the two affinity entry strings (slot 0, slot 1): `9mu4boy7` / `C74EmZ1I`.
            if (f.size() >= 46)
            {
                u.affinityInfo  = f[44];
                u.affinityInfo2 = f[45];
            }
            //   f[46], f[47] = arm 25's class-up flags; their presence sets `classUpKnown`, so an older artifact
            //   makes the arm refuse instead of reading a default `false` as "no class-up row".
            if (f.size() >= 48)
            {
                u.has7StarClassUp   = f[46] != "0" && !f[46].empty();
                u.hasNvShiftClassUp = f[47] != "0" && !f[47].empty();
                u.classUpKnown      = true;
            }
            // f[48] = `dispOrder` (`UnitMst+0xe8`, `getDispOrder` 0x1cf9648), the detail header's "No."
            if (f.size() >= 49)
                u.dispOrder = std::atoi(f[48].c_str());
            if (f.size() >= 41)
            {
                std::size_t at = 0;
                for (int slot = 0; slot < 4; ++slot)
                {
                    const std::size_t comma = f[40].find(',', at);
                    u.magicLevels[slot]     = std::atoi(f[40].substr(at, comma - at).c_str());
                    if (comma == std::string::npos)
                        break;
                    at = comma + 1;
                }
            }
            out.order.push_back(f[0]);
            out.byId[f[0]] = u;
        }
        // `getMaxUnitRarityAtMst` 0x1cfd4a8: the client's per-`unitSeries` max of `getRare()` (`setMaxRarity`).
        std::map<std::string, int> seriesMax;
        for (const auto& kv : out.byId)
            if (!kv.second.series.empty())
                seriesMax[kv.second.series] = std::max(seriesMax[kv.second.series], kv.second.rarity);
        for (auto& kv : out.byId)
            if (!kv.second.series.empty())
                kv.second.seriesMaxRarity = seriesMax[kv.second.series];
        if (out.skippedNonIdRows)
            printf("PROBE: unit_index  = %d row(s) skipped: first field is not a unit id\n", out.skippedNonIdRows);
        return out;
    }();
    return ix;
}

UnitIdentity lookupUnit(int unitId)
{
    const auto& ix = unitIndex();
    const auto it  = ix.byId.find(std::to_string(unitId));
    return it == ix.byId.end() ? UnitIdentity{} : it->second;
}

// The converter (units_and_loadouts.md section 8a step 1). A lookup miss refuses: the client's miss
// is null (objectForKey 0x2b26824). The zero-maxLv refusal is a host guard (the client's byte is unwritten).
std::optional<UnitMasterRow> toUnitMasterRow(int unitId, const UnitIdentity& u)
{
    if (!u.found || (u.maxLv & 0xff) == 0)
        return std::nullopt;

    const auto byteOf = [](int v) { return v & 0xff; };  // readParam: `atoi` then `strb`, read by `ldrb`

    UnitMasterRow m;
    m.unitId            = unitId;
    m.unitType          = byteOf(u.useType);         // +0x138
    m.rarity            = byteOf(u.rarity);          // +0x84
    m.nvType            = u.nvType;                  // +0x210 (int32)
    m.joinParty         = byteOf(u.joinParty);       // +0x100
    m.maxLv             = byteOf(u.maxLv);           // +0x85
    m.affinityType      = byteOf(u.affinityType);    // +0x1b8
    m.adjustParamMax    = byteOf(u.adjustParamMax);  // +0xd8
    m.adjustMixLbExp    = u.adjustMixLbExp;          // +0xe0 (int32)
    m.leaderSkillId     = u.leaderSkillId;           // +0x218 (int32)
    m.gameTitleId       = u.gameTitleId;             // +0x134 (int32)
    m.seriesRarity      = u.seriesRarity;            // derived (unit_model.py), not a master field
    m.magicLevels       = u.magicLevels;
    m.has7StarClassUp   = u.has7StarClassUp;
    m.hasNvShiftClassUp = u.hasNvShiftClassUp;
    m.classUpKnown      = u.classUpKnown;

    // The six param-up counts (+0x4e..+0x58): toVector<short> on ',', strh-stored over the ctor zeros.
    // Ours caps at six where the client copies on into +0x5a; the corpus carries exactly six.
    const auto counts = splitOn(u.adjustParamUp, ',');
    for (std::size_t i = 0; i < m.adjustParamUp.size() && i < counts.size(); ++i)
        m.adjustParamUp[i] = static_cast<short>(std::atoi(counts[i].c_str()));

    // Equip categories: the client folds the CSV to a bitmask (1 << id, getEquipCategoriesBit
    // 0x1972bb4); the row holds the decoded ids, which the corpus tops at 60 -- lossless as a list.
    for (const std::string& tok : splitNonEmpty(u.equipCategories, ','))
        m.equipCategories.push_back(std::atoi(tok.c_str()));

    // Role ids: splitInt on ',', the handler drops ids < 1 (cmp 0x1972900) and addIdRole's gate --
    // the ctor's +0x22 short is 3 (strh 0x1cf70f4) -- stops the push at three entries.
    for (const std::string& tok : splitNonEmpty(u.roleIds, ','))
    {
        const int id = std::atoi(tok.c_str());
        if (id >= 1 && m.roleIds.size() < 3)
            m.roleIds.push_back(id);
    }

    // The affinity pair: two nullable slots client-side (empty or invalid -> null, setAffinityInfo
    // 0x1cf8d1c). Slot 1 is unreachable when slot 0 is null: getAffinityInfo's count gates it (0x1cf8e24).
    const auto slot = [](const std::string& s) {
        const UnitAffinityInfo info = parseAffinityInfo(s);
        return isValidAffinityInfo(info) ? info : UnitAffinityInfo{};
    };
    m.affinity = {slot(u.affinityInfo), slot(u.affinityInfo2)};
    if (m.affinity[0].itemType == 0)  // a valid entry never has itemType 0 (isValidAffinityInfo)
        m.affinity[1] = UnitAffinityInfo{};

    return m;
}

std::optional<UnitMasterRow> lookupUnitMasterRow(int unitId)
{
    return toUnitMasterRow(unitId, lookupUnit(unitId));
}

// ---- the party: resolved from data, never a literal table (the version axis's first rule) ----
// Sources: `PROBE_PARTY` ids, the loadout, or `PROBE_PARTY_FILE`; deck facts come from `party_deck.tsv`.

const std::vector<PartyDeckMember>& partyDeck()
{
    static const std::vector<PartyDeckMember> deck = [] {
        std::vector<PartyDeckMember> out;
        const std::string path = envStr("PROBE_PARTY_DECK", hostDir() + "/party_deck.tsv");
        const std::string data = FileUtils::getInstance()->getStringFromFile(path);
        if (data.empty())
        {
            logx::emit(
                logx::Cat::Content, logx::Level::Error, "content.missing",
                logx::fmt("PARTY_DECK: %s is unreadable -- no deck facts (no leader, no member type)", path.c_str()),
                {{"logical", path}, {"kind", "file"}});
            return out;
        }
        std::istringstream in(data);
        std::string line;
        std::map<std::string, int> col;
        while (std::getline(in, line))
        {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (line.empty() || line[0] == '#')
                continue;
            const auto f = splitTabs(line);
            if (col.empty())
            {
                for (std::size_t i = 0; i < f.size(); ++i)
                    col[f[i]] = static_cast<int>(i);
                continue;
            }
            const auto cell = [&](const char* name) -> std::string {
                const auto it       = col.find(name);
                const std::size_t i = (it == col.end()) ? f.size() : static_cast<std::size_t>(it->second);
                return i < f.size() ? f[i] : std::string();
            };
            if (cell("instanceId").empty())
                continue;
            PartyDeckMember m;
            m.deckId     = std::atoi(cell("deckId").c_str());
            m.memberType = std::atoi(cell("memberType").c_str());
            m.dispOrder  = std::atoi(cell("dispOrder").c_str());
            m.instanceId = std::atoll(cell("instanceId").c_str());
            m.unitId     = std::atoi(cell("unitId").c_str());
            m.beastId    = std::atoi(cell("beastId").c_str());  // absent column reads 0 (pre-beast artifacts)
            out.push_back(m);
        }
        return out;
    }();
    return deck;
}

int partyLeaderUnit()
{
    for (const PartyDeckMember& m : partyDeck())
        if (m.memberType == 0)
            return m.unitId;
    return 0;
}

int activeDeckNo()
{
    const std::string v = playerState().str("UserPartyDeckList", "currentDeckNo", "");
    return v.empty() ? -1 : std::atoi(v.c_str());
}

UnitEquipInfoList* equipStore()
{
    // The table is the projection's flattened party type and deck -- the pair the client's count reads. A row the
    // deck's map lacks falls back to the roster's legacy `equipment` block (0 rows in the nine shipped slots).
    const std::string path = res::file(playerState().dir, "UserUnitEquipInfo.tsv");
    std::map<long long, std::map<std::string, std::string>> rows;
    const long long read = loadRowTable(path, rows);

    UnitEquipInfoList* const list = UnitEquipInfoList::shared(kProjectedPartyType);
    list->removeAllObjects();  // invalidation = rebuild: the fixture, the battle and the (future) equip screen share one

    std::vector<UnitEquipInfoList::DeckRow> deckRows;
    deckRows.reserve(rows.size());
    for (const auto& [instance, fields] : rows)
    {
        UnitEquipInfoList::DeckRow row;
        row.instanceId = std::to_string(instance);
        for (std::size_t slot = 0; slot < row.slots.size(); ++slot)
        {
            const auto it = fields.find("slot" + std::to_string(slot + 1));
            if (it != fields.end())
                row.slots[slot] = std::atoi(it->second.c_str());
        }
        deckRows.push_back(std::move(row));
    }
    const int deck   = activeDeckNo();
    const auto filed = deck < 0 ? 0 : static_cast<UnitEquipInfoList::Deck>(deck);
    list->loadDeck(filed, deckRows);
    const auto bucket = list->store().find(filed);
    printf("EQUIPSTORE: %lld row(s) read, %zu worn record(s) at party type %d deck %lld <- %s\n", read,
           bucket == list->store().end() ? 0 : bucket->second.size(), kProjectedPartyType, filed, path.c_str());
    return list;
}

std::vector<PartySlot> resolveParty(std::size_t want, int actedSlot, std::string* source, int missionId)
{
    const auto& ix = unitIndex();
    // (unit id, instance id) -- the deck KNOWS the instance (`getObjectWithUserUnitID` keys on it), while a probe or
    // a fixture names only the master; 0 means "derive it from the roster", which is what the other branches do.
    std::vector<std::pair<int, long long>> picks;
    std::string src;

    if (const char* csv = std::getenv("PROBE_PARTY"))
    {
        std::istringstream in(csv);
        std::string id;
        while (std::getline(in, id, ','))
            if (!id.empty())
                picks.push_back({std::atoi(id.c_str()), 0});
        src = std::string("PROBE_PARTY=") + csv + " (a probe; the save is not read)";
    }
    else if (prep::loadout().set && !prep::loadout().party.empty() &&
             (missionId < 0 || prep::loadout().missionId == missionId))
    {
        for (int id : prep::loadout().party)
            picks.push_back({id, 0});
        // The companion is the battle's last slot (`PlayerParty::entry` -> `setUnitPosition(u, 5, 2)`), and it
        // is not one of the five party slots; a `want` of 5 (the home dots) drops it by the size check below.
        if (prep::loadout().companionId > 0)
            picks.push_back({prep::loadout().companionId, 0});
        printf("PREP: party %zu slot(s) + companion %d <- the departure page's loadout\n", prep::loadout().party.size(),
               prep::loadout().companionId);
        src = "prep::Loadout (the departure page; " + std::to_string(prep::loadout().party.size()) +
              " slot(s) + companion " + std::to_string(prep::loadout().companionId) + ")";
    }
    else if (!partyDeck().empty())
    {
        // The save's own deck, through the projection. `getCurrentDeckNo` 0x1d7c7a4 names it; a document that
        // projects no current deck falls back to the deck whose members are held, and says so.
        int deckNo       = activeDeckNo();
        std::size_t held = 0;
        if (deckNo < 0)
            deckNo = partyDeck().front().deckId;  // no projected current deck: the held deck stands in
        for (const PartyDeckMember& m : partyDeck())
            held += m.deckId == deckNo ? 1 : 0;
        if (held == 0 && partyDeck().front().deckId != deckNo)
            deckNo = partyDeck().front().deckId;
        std::vector<PartyDeckMember> members;
        for (const PartyDeckMember& m : partyDeck())
            if (m.deckId == deckNo)
                members.push_back(m);
        std::sort(members.begin(), members.end(),
                  [](const PartyDeckMember& a, const PartyDeckMember& b) { return a.dispOrder < b.dispOrder; });
        for (const PartyDeckMember& m : members)
            picks.push_back({m.unitId, m.instanceId});  // the deck's own instance, not a master-keyed guess
        printf("PARTY: %zu member(s) <- the save's deck %d (%s)\n", picks.size(), deckNo,
               activeDeckNo() < 0 ? "no current deck projected; the held deck stands in"
                                  : envStr("PROBE_PARTY_DECK", hostDir() + "/party_deck.tsv").c_str());
        src = envStr("PROBE_PARTY_DECK", hostDir() + "/party_deck.tsv") + " (deck " + std::to_string(deckNo) + ")";
    }
    else
    {
        const std::string fx = envStr("PROBE_PARTY_FILE", hostDir() + "/party_fixture.txt");
        std::istringstream in(FileUtils::getInstance()->getStringFromFile(fx));
        std::string line;
        while (std::getline(in, line))
        {
            const std::size_t hash = line.find('#');
            if (hash != std::string::npos)
                line.erase(hash);
            const std::size_t a = line.find_first_not_of(" \t\r");
            if (a == std::string::npos)
                continue;
            const std::size_t b = line.find_first_of(" \t\r", a);
            picks.push_back({std::atoi(line.substr(a, b == std::string::npos ? b : b - a).c_str()), 0});
        }
        if (picks.empty())
        {
            printf("BATTLE: no PROBE_PARTY and nothing readable at %s\n", fx.c_str());
            printf("BATTLE: falling back to the first %zu artifact rows that have art\n", want);
            for (const auto& id : ix.order)
            {
                if (!ix.byId.at(id).hasArt)
                    continue;
                picks.push_back({std::atoi(id.c_str()), 0});
                if (picks.size() >= want)
                    break;
            }
            src = "the first artifact rows with art (no party source was readable)";
        }
        else
            src = fx + " (a fixture; the save holds no usable deck)";
    }
    if (source != nullptr)
        *source = src;

    std::vector<PartySlot> out;
    for (const auto& [id, deckInstance] : picks)
    {
        if (out.size() >= want)
            break;
        if (id <= 0)
            continue;
        const UnitIdentity u = lookupUnit(id);
        PartySlot slot;
        slot.id  = id;
        slot.dir = unitArtDir(u.assetDir);
        if (!slot.dir.empty() && slot.dir.back() != '/')
            slot.dir += '/';
        slot.name  = u.found ? (u.hasEn ? u.nameEn : u.nameJp) : ("unit " + std::to_string(id));
        slot.acted = (static_cast<int>(out.size()) + 1) == actedSlot;
        // The save's identity for THIS copy: the deck's when it named one (two copies of a master stay distinct),
        // else the roster's first row for the master, and the slot says when there is none.
        slot.instanceId = deckInstance != 0 ? deckInstance : playerState().instanceOfUnit(id);
        // The instance is the client's key (`getObjectWithUserUnitID`), so it WINS; the master-id fallback is only
        // for a slot the roster cannot instance at all (a probe id the save does not hold).
        const auto match = [&](const PartyDeckMember& m) {
            return slot.instanceId != 0 ? m.instanceId == slot.instanceId : m.unitId == id;
        };
        const auto& deck = partyDeck();
        int slotDeckNo   = activeDeckNo();
        bool anyHeld     = false;
        for (const PartyDeckMember& m : deck)
            anyHeld = anyHeld || m.deckId == slotDeckNo;
        if (!anyHeld && !deck.empty())
            slotDeckNo = deck.front().deckId;  // no held member in the current deck: the held deck stands in
        const auto it = std::find_if(deck.begin(), deck.end(), match);
        if (it != deck.end())
        {
            slot.memberType = it->memberType;
            slot.dispOrder  = it->dispOrder;
            // The beast link alone is active-deck-scoped (the client's linkBeast); tagging is not.
            for (const PartyDeckMember& m : deck)
                if (m.instanceId == slot.instanceId && slot.instanceId != 0 && m.deckId == slotDeckNo)
                    slot.beastId = m.beastId;
        }
        else
        {
            slot.dispOrder = static_cast<int>(out.size());
            printf("PARTY: unit %d is not a deck member -- no member type, display order %zu\n", id, out.size());
        }
        if (slot.instanceId == 0)
            printf("PARTY: unit %d has no instance in the roster -- the slot carries none\n", id);
        if (slot.dir.empty())
            if (logx::once(std::to_string(id)))
                logx::emit(
                    logx::Cat::Content, logx::Level::Error, "content.missing",
                    logx::fmt("BATTLE: party slot %zu id=%d has no art directory -- it will not draw", out.size() + 1,
                              id),
                    {{"logical", std::to_string(id)}, {"kind", "dir"}, {"slot", std::to_string(out.size() + 1)}});
        out.push_back(slot);
    }
    if (!out.empty() && out.size() < want)
        printf("BATTLE: party resolved %zu of the %zu slots requested\n", out.size(), want);
    return out;
}
