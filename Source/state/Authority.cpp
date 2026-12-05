// state/Authority -- the write path. The rules are docs/design/game_state/authority.md's; this file is them.
//
// The order is the contract: load, validate everything, apply in memory, then commit. A refusal returns before
// anything touches the disk, so a bad report cannot leave a half-applied save. The commit is the one in §5:
// temp in the same directory, fsync, rotate `.bak`, replace, fsync the directory.

#include "Authority.h"

#include <rapidjson/document.h>
#include <rapidjson/prettywriter.h>
#include <rapidjson/stringbuffer.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>

#if defined(_WIN32)
#    include <io.h>
#else
#    include <fcntl.h>
#    include <unistd.h>
#endif

namespace state
{
namespace
{
namespace fs = std::filesystem;

std::string readFile(const fs::path& path, bool& ok)
{
    ok           = false;
    std::FILE* f = std::fopen(path.string().c_str(), "rb");
    if (!f)
        return {};
    std::string out;
    char buf[65536];
    std::size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0)
        out.append(buf, n);
    ok = std::ferror(f) == 0;
    std::fclose(f);
    return out;
}

bool syncFile(std::FILE* f)
{
    if (std::fflush(f) != 0)
        return false;
#if defined(_WIN32)
    return _commit(_fileno(f)) == 0;
#else
    return ::fsync(::fileno(f)) == 0;
#endif
}

/** A rename is only durable once the DIRECTORY entry is on disk; that is the step people skip. */
void syncDirectory(const fs::path& dir)
{
#if !defined(_WIN32)
    const int fd = ::open(dir.string().c_str(), O_RDONLY);
    if (fd >= 0)
    {
        ::fsync(fd);
        ::close(fd);
    }
#else
    (void)dir;  // MoveFileEx with WRITE_THROUGH is the nearest equivalent; fs::rename already replaces.
#endif
}

bool writeAtomic(const fs::path& path, const std::string& text, std::string& err)
{
    const fs::path tmp = path.string() + ".tmp";
    std::FILE* f       = std::fopen(tmp.string().c_str(), "wb");
    if (!f)
    {
        err = "cannot open " + tmp.string() + ": " + std::strerror(errno);
        return false;
    }
    const bool wrote  = std::fwrite(text.data(), 1, text.size(), f) == text.size();
    const bool synced = wrote && syncFile(f);
    std::fclose(f);
    if (!synced)
    {
        err = "cannot write " + tmp.string();
        std::error_code ignored;
        fs::remove(tmp, ignored);
        return false;
    }
    // Rotate before the replace: for a moment both files exist, and never neither.
    if (fs::exists(path))
    {
        std::error_code ec;
        fs::copy_file(path, path.string() + ".bak", fs::copy_options::overwrite_existing, ec);
        if (ec)
        {
            err = "cannot rotate " + path.string() + ".bak: " + ec.message();
            return false;
        }
    }
    std::error_code ec;
    fs::rename(tmp, path, ec);
    if (ec)
    {
        err = "cannot replace " + path.string() + ": " + ec.message();
        return false;
    }
    syncDirectory(path.parent_path());
    return true;
}

std::string pretty(const rapidjson::Document& doc)
{
    rapidjson::StringBuffer buf;
    rapidjson::PrettyWriter<rapidjson::StringBuffer> w(buf);
    w.SetIndent(' ', 2);
    doc.Accept(w);
    std::string out(buf.GetString(), buf.GetSize());
    out.push_back('\n');
    return out;
}

/** The roster row whose `instance_id` is `id`, or nullptr. The client keys the roster by the INSTANCE. */
rapidjson::Value* rosterRow(rapidjson::Value& roster, long long id)
{
    for (auto& row : roster.GetArray())
    {
        if (!row.IsObject())
            continue;
        const auto it = row.FindMember("instance_id");
        if (it == row.MemberEnd())
            continue;
        const std::string want = std::to_string(id);
        if (it->value.IsString() && want == it->value.GetString())
            return &row;
        if (it->value.IsInt64() && it->value.GetInt64() == id)
            return &row;
    }
    return nullptr;
}

long long numOf(const rapidjson::Value& row, const char* key)
{
    const auto it = row.FindMember(key);
    if (it == row.MemberEnd())
        return 0;
    if (it->value.IsInt64())
        return it->value.GetInt64();
    if (it->value.IsDouble())
        return static_cast<long long>(it->value.GetDouble());
    return 0;
}

void setNum(rapidjson::Value& row, const char* key, long long value, rapidjson::Document::AllocatorType& alloc)
{
    // `int64_t` explicitly: on LP64, `long long` matches both rapidjson's 64-bit and its double constructor.
    const int64_t v = static_cast<int64_t>(value);
    auto it         = row.FindMember(key);
    if (it == row.MemberEnd())
        row.AddMember(rapidjson::StringRef(key), rapidjson::Value(v).Move(), alloc);
    else
        it->value.SetInt64(v);
}
}  // namespace

Outcome applyMissionComplete(const std::string& slotDir, const MissionReport& report, bool commit)
{
    Outcome out;
    const fs::path dir  = slotDir;
    const fs::path path = dir / "save.json";

    // A fixture is a STARTING POINT, not a save: a slot carrying `.readonly` refuses every write, so a test run
    // always begins from the committed state instead of drifting until someone remembers to roll it back.
    if (fs::exists(dir / ".readonly"))
    {
        out.refusals.push_back(dir.string() + " is marked read-only (a fixture) -- nothing written");
        return out;
    }

    bool readOk            = false;
    const std::string text = readFile(path, readOk);
    if (!readOk || text.empty())
    {
        out.refusals.push_back("cannot read " + path.string());
        return out;
    }
    rapidjson::Document doc;
    doc.Parse(text.c_str(), text.size());
    if (doc.HasParseError() || !doc.IsObject())
    {
        out.refusals.push_back(path.string() + " is not a JSON object");
        return out;
    }

    // ---- validate everything before touching anything -------------------------------------------------
    if (report.missionId.empty())
        out.refusals.push_back("the report names no mission");
    if (report.gil < 0)
        out.refusals.push_back("negative gil in the report");

    auto progress = doc.FindMember("progress");
    if (progress == doc.MemberEnd() || !progress->value.IsObject())
        out.refusals.push_back("no `progress` block");
    auto cleared = progress != doc.MemberEnd() ? progress->value.FindMember("cleared_missions") : doc.MemberEnd();
    if (progress != doc.MemberEnd() && (cleared == progress->value.MemberEnd() || !cleared->value.IsArray()))
        out.refusals.push_back("no `progress.cleared_missions` array");
    if (!report.missionId.empty() && cleared != progress->value.MemberEnd() && cleared->value.IsArray())
        for (const auto& m : cleared->value.GetArray())
            if (m.IsString() && report.missionId == m.GetString())
                ;  // an already-cleared mission is not an error: the clear is a set and the GAINS still pay
                   // (the synthetic server's own rule: its first-clear gate covers the lapis challenges only)

    auto currencies = doc.FindMember("currencies");
    if (currencies == doc.MemberEnd() || !currencies->value.IsObject() ||
        currencies->value.FindMember("gil") == currencies->value.MemberEnd())
        out.refusals.push_back("no `currencies.gil`");

    auto roster = doc.FindMember("roster");
    if (roster == doc.MemberEnd() || !roster->value.IsArray())
        out.refusals.push_back("no `roster` array");
    for (const auto& g : report.units)
    {
        if (g.exp < 0 || g.lbExp < 0 || g.trust < 0)
            out.refusals.push_back("negative gain for instance " + std::to_string(g.instanceId));
        if (roster != doc.MemberEnd() && roster->value.IsArray() && rosterRow(roster->value, g.instanceId) == nullptr)
            out.refusals.push_back("instance " + std::to_string(g.instanceId) + " is not on the roster");
        // The reply states what the unit WAS: if that is not what the row IS, the report is stale or another
        // account's, and every number in it is suspect. The decided level below the row's is the same fault.
        if (g.level > 0 && roster != doc.MemberEnd() && roster->value.IsArray())
            if (rapidjson::Value* row = rosterRow(roster->value, g.instanceId); row != nullptr)
            {
                const long long have = numOf(*row, "level");
                if (g.levelBefore > 0 && have > 0 && g.levelBefore != have)
                    out.refusals.push_back("instance " + std::to_string(g.instanceId) + ": the report describes Lv " +
                                           std::to_string(g.levelBefore) + " but the save is Lv " +
                                           std::to_string(have) + " \u2014 a stale or mismatched reply");
                else if (have > 0 && g.level < have)
                    out.refusals.push_back("instance " + std::to_string(g.instanceId) + ": the report's level " +
                                           std::to_string(g.level) + " is below the save's " + std::to_string(have) +
                                           " -- a mission cannot lower a level");
            }
    }

    if (!out.refusals.empty())
        return out;  // nothing written -- the whole-report rule

    // ---- apply in memory -----------------------------------------------------------------------------
    auto& alloc = doc.GetAllocator();

    const bool alreadyCleared =
        !report.missionId.empty() && cleared != progress->value.MemberEnd() && cleared->value.IsArray() &&
        std::any_of(cleared->value.GetArray().Begin(), cleared->value.GetArray().End(),
                    [&](const auto& m) { return m.IsString() && report.missionId == m.GetString(); });
    if (!report.missionId.empty() && !alreadyCleared && cleared != progress->value.MemberEnd() &&
        cleared->value.IsArray())
    {
        rapidjson::Value id(report.missionId.c_str(), alloc);
        // APPEND, never sort: the served list is not in lexicographic order, so re-ordering it turns one clear
        // into thirty diff lines and hides the change a reader is looking for.
        cleared->value.PushBack(id, alloc);
        out.applied.push_back("progress.cleared_missions += " + report.missionId);
    }

    if (report.gil != 0 && currencies != doc.MemberEnd())
    {
        auto& gil              = currencies->value["gil"];
        const long long before = gil.GetInt64();
        gil.SetInt64(before + report.gil);
        out.applied.push_back("currencies.gil " + std::to_string(before) + " -> " +
                              std::to_string(before + report.gil));
    }

    for (const auto& g : report.units)
    {
        rapidjson::Value* row = rosterRow(roster->value, g.instanceId);
        if (row == nullptr)
            continue;  // validated above; belt and braces
        const std::string who = "roster[" + std::to_string(g.instanceId) + "]";
        if (g.exp != 0)
        {
            const long long before = numOf(*row, "exp");
            setNum(*row, "exp", before + g.exp, alloc);
            // `total_exp` is DERIVED (cumulative(level) + residual) and a consumer repairs it; writing
            // 0 + gained fabricated a wrong total for an absent field. Update it only where it exists.
            if (row->HasMember("total_exp"))
                setNum(*row, "total_exp", numOf(*row, "total_exp") + g.exp, alloc);
            else
                out.deferred.push_back("total_exp for " + std::to_string(g.instanceId) +
                                       ": absent and DERIVED -- left absent rather than fabricated");
            out.applied.push_back(who + ".exp " + std::to_string(before) + " -> " + std::to_string(before + g.exp));
        }
        if (g.level > 0)
        {
            const long long before = numOf(*row, "level");
            setNum(*row, "level", g.level, alloc);
            out.applied.push_back(who + ".level " + std::to_string(before) + " -> " + std::to_string(g.level));
        }
        else if (g.exp != 0)
            out.deferred.push_back("level for " + std::to_string(g.instanceId) +
                                   ": exp moved but the report carries no decided level, and the curve "
                                   "(F_UNIT_EXP_PATTERN_MST) is not in the host's tables");
        if (g.lbExp != 0)
        {
            const long long before = numOf(*row, "lb_exp");
            setNum(*row, "lb_exp", before + g.lbExp, alloc);
            out.applied.push_back(who + ".lb_exp " + std::to_string(before) + " -> " +
                                  std::to_string(before + g.lbExp));
        }
        if (g.trust != 0)
        {
            // `mix_trust_point` is the trust integer (our recorded extension). `affinity_points` is NOT it -- it is
            // a LIST in the served document, and writing an int there destroys its shape (seen in the first run).
            if (row->HasMember("mix_trust_point"))
            {
                const long long before = numOf(*row, "mix_trust_point");
                setNum(*row, "mix_trust_point", before + g.trust, alloc);
                out.applied.push_back(who + ".mix_trust_point " + std::to_string(before) + " -> " +
                                      std::to_string(before + g.trust));
            }
            else
                out.deferred.push_back("trust for " + std::to_string(g.instanceId) +
                                       ": this document carries no `mix_trust_point`, and `affinity_points` is a "
                                       "different field (a list) -- not written");
        }
    }

    out.ok   = true;
    out.path = path.string();
    if (!commit)
    {
        out.applied.push_back("(dry run: nothing written)");
        return out;
    }
    std::string err;
    if (!writeAtomic(path, pretty(doc), err))
    {
        out.ok = false;
        out.refusals.push_back(err);
        return out;
    }
    out.backupPath = path.string() + ".bak";
    return out;
}

int runAuthorityProbe()
{
    const char* specPath = std::getenv("PROBE_AUTHORITY_SPEC");
    const char* slotEnv  = std::getenv("PROBE_AUTHORITY_SAVE");
    if (!specPath || !*specPath || !slotEnv || !*slotEnv)
    {
        std::printf("AUTHORITY: need PROBE_AUTHORITY_SAVE=<slot dir> and PROBE_AUTHORITY_SPEC=<json>\n");
        return 2;
    }
    bool specOk            = false;
    const std::string spec = readFile(specPath, specOk);
    if (!specOk)
    {
        std::printf("AUTHORITY: cannot read spec %s\n", specPath);
        return 2;
    }
    rapidjson::Document s;
    s.Parse(spec.c_str(), spec.size());
    if (s.HasParseError() || !s.IsObject())
    {
        std::printf("AUTHORITY: spec %s is not a JSON object\n", specPath);
        return 2;
    }

    MissionReport r;
    if (s.HasMember("mission") && s["mission"].IsString())
        r.missionId = s["mission"].GetString();
    if (s.HasMember("gil") && s["gil"].IsInt64())
        r.gil = s["gil"].GetInt64();
    if (s.HasMember("units") && s["units"].IsArray())
        for (const auto& u : s["units"].GetArray())
        {
            UnitGain g;
            if (u.HasMember("instance") && u["instance"].IsInt64())
                g.instanceId = u["instance"].GetInt64();
            if (u.HasMember("exp") && u["exp"].IsInt64())
                g.exp = u["exp"].GetInt64();
            if (u.HasMember("lbExp") && u["lbExp"].IsInt64())
                g.lbExp = u["lbExp"].GetInt64();
            if (u.HasMember("trust") && u["trust"].IsInt64())
                g.trust = u["trust"].GetInt64();
            r.units.push_back(g);
        }
    const bool commit = s.HasMember("commit") && s["commit"].IsBool() && s["commit"].GetBool();

    std::printf("AUTHORITY: slot %s%s\n", slotEnv, commit ? "" : " (DRY RUN)");
    const Outcome o = applyMissionComplete(slotEnv, r, commit);
    for (const auto& line : o.applied)
        std::printf("AUTHORITY: applied  %s\n", line.c_str());
    for (const auto& line : o.deferred)
        std::printf("AUTHORITY: deferred %s\n", line.c_str());
    for (const auto& line : o.refusals)
        std::printf("AUTHORITY: REFUSED  %s\n", line.c_str());
    if (o.ok && commit)
        std::printf("AUTHORITY: committed %s (backup %s)\n", o.path.c_str(), o.backupPath.c_str());
    std::printf("AUTHORITY: %s -- %zu applied, %zu deferred, %zu refusal(s)\n", o.ok ? "OK" : "REJECTED",
                o.applied.size(), o.deferred.size(), o.refusals.size());
    std::fflush(stdout);
    return o.ok ? 0 : 1;
}
}  // namespace state
