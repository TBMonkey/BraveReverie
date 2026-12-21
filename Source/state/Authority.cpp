// state/Authority -- the write path: the rules, in code.
//
// The order is the contract: load, validate everything, apply in memory, then commit. A refusal returns before
// anything touches the disk, so a bad report cannot leave a half-applied save. The commit order:
// temp in the same directory, fsync, rotate `.bak`, replace, fsync the directory.

#include "Authority.h"

#include <rapidjson/document.h>
#include <rapidjson/prettywriter.h>
#include <rapidjson/stringbuffer.h>

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <set>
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
    // An already-cleared mission is not an error: the clear is a set and the GAINS still pay; `alreadyCleared`
    // below skips the duplicate append (the server's first-clear gate covers the lapis challenges only).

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

Outcome applyEquipChange(const std::string& slotDir, const EquipItemCommand& cmd, bool commit)
{
    Outcome out;
    const fs::path dir  = slotDir;
    const fs::path path = dir / "save.json";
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
    const bool isEquip = cmd.itemType == 0x15;
    if (!isEquip && cmd.itemType != 0x16)
        out.refusals.push_back("unknown item type " + std::to_string(cmd.itemType) + " (0x15 equip, 0x16 materia)");
    if (cmd.newItemId < 0)
        out.refusals.push_back("negative new item id " + std::to_string(cmd.newItemId));
    if (isEquip && (cmd.slot < 1 || cmd.slot > 6))
        out.refusals.push_back("equip slot " + std::to_string(cmd.slot) + " is outside 1..6");
    if (!isEquip && cmd.itemType == 0x16 && (cmd.slot < 0 || cmd.slot > 3))
        out.refusals.push_back("materia slot " + std::to_string(cmd.slot) + " is outside 0..3");
    auto roster = doc.FindMember("roster");
    if (roster == doc.MemberEnd() || !roster->value.IsArray())
        out.refusals.push_back("no `roster` array");
    rapidjson::Value* row = nullptr;
    if (roster != doc.MemberEnd() && roster->value.IsArray())
    {
        row = rosterRow(roster->value, cmd.instanceId);
        if (row == nullptr)
            out.refusals.push_back("instance " + std::to_string(cmd.instanceId) + " is not on the roster");
    }
    rapidjson::Value* wearerRow = nullptr;
    if (cmd.wearerId != 0 && cmd.wearerId != cmd.instanceId)
    {
        if (roster != doc.MemberEnd() && roster->value.IsArray())
        {
            wearerRow = rosterRow(roster->value, cmd.wearerId);
            if (wearerRow == nullptr)
                out.refusals.push_back("wearer instance " + std::to_string(cmd.wearerId) + " is not on the roster");
        }
    }
    auto party = doc.FindMember("party");
    if (party == doc.MemberEnd() || !party->value.IsObject() ||
        party->value.FindMember("active_deck") == party->value.MemberEnd())
        out.refusals.push_back("no `party.active_deck`");
    else if (!party->value["active_deck"].IsInt64() && !party->value["active_deck"].IsDouble())
        out.refusals.push_back("`party.active_deck` is not a number");
    if (cmd.newItemId > 0 && isEquip)
    {
        const std::string want = std::to_string(cmd.newItemId);
        long long held         = 0;
        if (auto inv = doc.FindMember("inventory"); inv != doc.MemberEnd() && inv->value.IsObject())
            if (auto eq = inv->value.FindMember("equipment"); eq != inv->value.MemberEnd() && eq->value.IsArray())
                for (const auto& e : eq->value.GetArray())
                {
                    if (!e.IsObject() || !e.HasMember("item_id") || !e.HasMember("count") || !e["count"].IsInt64())
                        continue;
                    const std::string id = e["item_id"].IsString()  ? e["item_id"].GetString()
                                           : e["item_id"].IsInt64() ? std::to_string(e["item_id"].GetInt64())
                                                                    : std::string();
                    if (id == want)
                        held = e["count"].GetInt64();
                }
        long long wornNow = 0;
        if (auto pe = doc.FindMember("party_equip"); pe != doc.MemberEnd() && pe->value.IsObject())
            for (const auto& ptm : pe->value.GetObject())
                if (ptm.value.IsObject())
                    for (const auto& dkm : ptm.value.GetObject())
                        if (dkm.value.IsObject())
                            for (const auto& inm : dkm.value.GetObject())
                                if (inm.value.IsObject())
                                    for (const auto& sm : inm.value.GetObject())
                                        if (sm.value.IsString() && want == sm.value.GetString())
                                            ++wornNow;
        // The union rule (equipment_rules.md rules 1/3): owned = held OR worn, and worn copies never
        // exceed the held count -- accounting for this write's steal clear and an already-worn target slot.
        bool stealClears = false;
        if (wearerRow != nullptr)
            if (auto pe = doc.FindMember("party_equip"); pe != doc.MemberEnd() && pe->value.IsObject())
                if (auto pt = pe->value.FindMember("1"); pt != pe->value.MemberEnd() && pt->value.IsObject())
                {
                    const std::string dk = std::to_string(numOf(party->value, "active_deck"));
                    if (auto dkm = pt->value.FindMember(dk.c_str());
                        dkm != pt->value.MemberEnd() && dkm->value.IsObject())
                        if (auto wr = dkm->value.FindMember(std::to_string(cmd.wearerId).c_str());
                            wr != dkm->value.MemberEnd() && wr->value.IsObject())
                            for (const auto& sm : wr->value.GetObject())
                                if (sm.value.IsString() && want == sm.value.GetString())
                                    stealClears = true;
                }
        bool targetHas = false;
        if (auto pe = doc.FindMember("party_equip"); pe != doc.MemberEnd() && pe->value.IsObject())
            if (auto pt = pe->value.FindMember("1"); pt != pe->value.MemberEnd() && pt->value.IsObject())
            {
                const std::string dk = std::to_string(numOf(party->value, "active_deck"));
                if (auto dkm = pt->value.FindMember(dk.c_str()); dkm != pt->value.MemberEnd() && dkm->value.IsObject())
                    if (auto wr = dkm->value.FindMember(std::to_string(cmd.instanceId).c_str());
                        wr != dkm->value.MemberEnd() && wr->value.IsObject())
                        if (auto sm = wr->value.FindMember(std::to_string(cmd.slot).c_str());
                            sm != wr->value.MemberEnd() && sm->value.IsString() && want == sm->value.GetString())
                            targetHas = true;
            }
        const long long wornAfter = wornNow - (stealClears ? 1 : 0) - (targetHas ? 1 : 0) + 1;
        if (held == 0 && wornNow == 0)
            out.refusals.push_back("item " + std::to_string(cmd.newItemId) + " is not in the owned equipment pool");
        else if (held > 0 && wornAfter > held)
            out.refusals.push_back("item " + std::to_string(cmd.newItemId) + ": worn " + std::to_string(wornAfter) +
                                   " would exceed held " + std::to_string(held) + " (ownership rules 1/3)");
        else if (held == 0 && wornAfter > wornNow)
            out.refusals.push_back("item " + std::to_string(cmd.newItemId) +
                                   ": no held count; only a transfer (worn-neutral) is allowed");
    }
    if (cmd.newItemId > 0 && !isEquip && cmd.itemType == 0x16)
    {
        bool wornByWearer = false;
        if (wearerRow != nullptr)
            if (auto mat = wearerRow->FindMember("materia"); mat != wearerRow->MemberEnd() && mat->value.IsArray())
                for (const auto& v : mat->value.GetArray())
                    if (v.IsString() && std::to_string(cmd.newItemId) == v.GetString())
                        wornByWearer = true;
        if (!wornByWearer)
            out.refusals.push_back(
                "materia: the save shape carries no owned materia pool -- equipping refuses "
                "unless the named wearer holds it (transfer); clears still apply");
    }
    if (!out.refusals.empty())
        return out;  // nothing written -- the whole-command rule

    // ---- apply in memory: the wearer's clear first (the wrapper's steal), then the slot write --------
    auto& alloc               = doc.GetAllocator();
    const std::string deckKey = std::to_string(numOf(party->value, "active_deck"));
    const std::string instKey = std::to_string(cmd.instanceId);
    const std::string newId   = std::to_string(cmd.newItemId);
    // The roster row's sparse `equipment` dict mirrors party_equip (both copies ship in the save;
    // projecting or validating from either must not diverge -- write both, every time).
    const auto mirrorEquip = [&](rapidjson::Value* rrow, const std::string& slotKey, const std::string& value) {
        auto eq = rrow->FindMember("equipment");
        if (eq == rrow->MemberEnd() || !eq->value.IsObject())
        {
            if (value.empty())
                return;
            if (eq == rrow->MemberEnd())
                rrow->AddMember("equipment", rapidjson::Value(rapidjson::kObjectType), alloc);
            else
                eq->value.SetObject();
            eq = rrow->FindMember("equipment");
        }
        if (value.empty())
            eq->value.RemoveMember(slotKey.c_str());
        else
        {
            auto sit = eq->value.FindMember(slotKey.c_str());
            if (sit == eq->value.MemberEnd())
                eq->value.AddMember(rapidjson::Value(slotKey.c_str(), alloc), rapidjson::Value(value.c_str(), alloc),
                                    alloc);
            else
                sit->value.SetString(value.c_str(), alloc);
        }
    };
    if (wearerRow != nullptr && cmd.newItemId > 0)
    {
        bool clearedStolen = false;
        if (isEquip)
        {
            if (auto pe = doc.FindMember("party_equip"); pe != doc.MemberEnd() && pe->value.IsObject())
                if (auto pt = pe->value.FindMember("1"); pt != pe->value.MemberEnd() && pt->value.IsObject())
                    if (auto dk = pt->value.FindMember(deckKey.c_str());
                        dk != pt->value.MemberEnd() && dk->value.IsObject())
                        if (auto wr = dk->value.FindMember(std::to_string(cmd.wearerId).c_str());
                            wr != dk->value.MemberEnd() && wr->value.IsObject())
                            for (auto& m : wr->value.GetObject())
                                if (m.value.IsString() && newId == m.value.GetString())
                                {
                                    const std::string stolenSlot = m.name.GetString();
                                    out.applied.push_back("party_equip[1][" + deckKey + "][" +
                                                          std::to_string(cmd.wearerId) + "]." + stolenSlot +
                                                          " cleared (steal)");
                                    wr->value.RemoveMember(stolenSlot.c_str());
                                    mirrorEquip(wearerRow, stolenSlot, "");
                                    out.applied.push_back("roster[" + std::to_string(cmd.wearerId) + "].equipment." +
                                                          stolenSlot + " cleared (mirror)");
                                    clearedStolen = true;
                                    break;
                                }
        }
        else if (cmd.itemType == 0x16)
        {
            if (auto mat = wearerRow->FindMember("materia"); mat != wearerRow->MemberEnd() && mat->value.IsArray())
                for (auto& v : mat->value.GetArray())
                    if (v.IsString() && newId == v.GetString())
                    {
                        v.SetString("0", alloc);
                        clearedStolen = true;
                        break;
                    }
        }
        if (clearedStolen)
            out.applied.push_back("steal: wearer " + std::to_string(cmd.wearerId) + " lost item " + newId);
        else
            out.deferred.push_back("steal clear for wearer " + std::to_string(cmd.wearerId) + ": no slot held item " +
                                   newId + " (the client's removeUnitEquipFirst is a no-op there)");
    }
    if (isEquip)
    {
        // Find-or-create with allocator-copied keys: rapidjson's operator[] on a MISSING member
        // returns a thread-local null buffer under -DNDEBUG (writes silently vanish -- measured).
        const auto ensureObj = [&](rapidjson::Value& parent, const std::string& key) -> rapidjson::Value* {
            auto it = parent.FindMember(key.c_str());
            if (it == parent.MemberEnd())
            {
                parent.AddMember(rapidjson::Value(key.c_str(), alloc), rapidjson::Value(rapidjson::kObjectType), alloc);
                it = parent.FindMember(key.c_str());
            }
            if (!it->value.IsObject())
                it->value.SetObject();
            return &it->value;
        };
        rapidjson::Value* pe = ensureObj(doc, "party_equip");
        // The projected party type: HostData.h's kProjectedPartyType, duplicated as a literal (state
        // cannot include app) -- the projection and this writer must agree on "1".
        rapidjson::Value* pt      = ensureObj(*pe, "1");
        rapidjson::Value* dk      = ensureObj(*pt, deckKey);
        rapidjson::Value* wr      = ensureObj(*dk, instKey);
        const std::string slotKey = std::to_string(cmd.slot);
        if (cmd.newItemId == 0)
        {
            wr->RemoveMember(slotKey.c_str());
            out.applied.push_back("party_equip[1][" + deckKey + "][" + instKey + "]." + slotKey + " cleared");
        }
        else
        {
            auto sit = wr->FindMember(slotKey.c_str());
            if (sit == wr->MemberEnd())
                wr->AddMember(rapidjson::Value(slotKey.c_str(), alloc), rapidjson::Value(newId.c_str(), alloc), alloc);
            else
                sit->value.SetString(newId.c_str(), alloc);
            out.applied.push_back("party_equip[1][" + deckKey + "][" + instKey + "]." + slotKey + " = " + newId);
        }
        mirrorEquip(row, slotKey, cmd.newItemId == 0 ? std::string() : newId);
        out.applied.push_back("roster[" + instKey + "].equipment." + slotKey +
                              (cmd.newItemId == 0 ? " cleared (mirror)" : " = " + newId + " (mirror)"));
    }
    else
    {
        auto mat = row->FindMember("materia");
        if (mat == row->MemberEnd() || !mat->value.IsArray())
        {
            rapidjson::Value arr(rapidjson::kArrayType);
            for (int i = 0; i < 4; ++i)
                arr.PushBack(rapidjson::Value("0", alloc), alloc);
            if (mat == row->MemberEnd())
                row->AddMember("materia", arr.Move(), alloc);
            else
                mat->value = arr.Move();
            mat = row->FindMember("materia");
        }
        while (mat->value.Size() <= static_cast<rapidjson::SizeType>(cmd.slot))
            mat->value.PushBack(rapidjson::Value("0", alloc), alloc);
        mat->value[static_cast<rapidjson::SizeType>(cmd.slot)].SetString(newId.c_str(), alloc);
        out.applied.push_back("roster[" + instKey + "].materia[" + std::to_string(cmd.slot) + "] = " + newId);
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

Outcome applyUnitFavorite(const std::string& slotDir, const UnitFavoriteCommand& cmd, bool commit)
{
    Outcome out;
    const fs::path dir  = slotDir;
    const fs::path path = dir / "save.json";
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

    // Validate before writing: favorite is binary, and the instance must be on the roster.
    if (cmd.favorite != 0 && cmd.favorite != 1)
        out.refusals.push_back("favorite " + std::to_string(cmd.favorite) + " is not 0 or 1");
    auto roster = doc.FindMember("roster");
    if (roster == doc.MemberEnd() || !roster->value.IsArray())
        out.refusals.push_back("no `roster` array");
    rapidjson::Value* row = nullptr;
    bool before           = false;
    if (roster != doc.MemberEnd() && roster->value.IsArray())
    {
        row = rosterRow(roster->value, cmd.instanceId);
        if (row == nullptr)
            out.refusals.push_back("instance " + std::to_string(cmd.instanceId) + " is not on the roster");
        else if (auto fav = row->FindMember("favourite"); fav != row->MemberEnd())
        {
            if (fav->value.IsBool())
                before = fav->value.GetBool();
            else if (fav->value.IsInt())
                before = fav->value.GetInt() != 0;
            else
                out.refusals.push_back("roster[" + std::to_string(cmd.instanceId) + "].favourite is not a bool");
        }
    }
    if (!out.refusals.empty())
        return out;

    const bool after = cmd.favorite != 0;
    auto fav         = row->FindMember("favourite");
    if (fav == row->MemberEnd())
        row->AddMember(rapidjson::Value("favourite", doc.GetAllocator()), rapidjson::Value(after), doc.GetAllocator());
    else
        fav->value.SetBool(after);
    out.applied.push_back("roster[" + std::to_string(cmd.instanceId) + "].favourite " + (before ? "true" : "false") +
                          " -> " + (after ? "true" : "false"));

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

// ---- gacha pull (contract gacha_pull.md section 3) ----------------------------------------------------------

namespace
{
/** A roster row's `master_id` as int (string digits or number); false when absent or not a whole number. */
bool rowMasterId(const rapidjson::Value& row, int& outId)
{
    const auto it = row.FindMember("master_id");
    if (it == row.MemberEnd())
        return false;
    long long v = 0;
    if (it->value.IsString())
    {
        const std::string s  = it->value.GetString();
        const char* first    = s.c_str();
        const auto [ptr, ec] = std::from_chars(first, first + s.size(), v);
        if (ec != std::errc{} || ptr != first + s.size())
            return false;
    }
    else if (it->value.IsInt64())
        v = it->value.GetInt64();
    else if (it->value.IsDouble())
        v = static_cast<long long>(it->value.GetDouble());
    else
        return false;
    if (v < INT_MIN || v > INT_MAX)
        return false;
    outId = static_cast<int>(v);
    return true;
}

/** A roster row's `instance_id` as a numeric value (string digits or number); false when not numeric. */
bool rowInstanceId(const rapidjson::Value& row, long long& outId)
{
    const auto it = row.FindMember("instance_id");
    if (it == row.MemberEnd())
        return false;
    if (it->value.IsString())
    {
        const std::string s  = it->value.GetString();
        const char* first    = s.c_str();
        const auto [ptr, ec] = std::from_chars(first, first + s.size(), outId);
        return ec == std::errc{} && ptr == first + s.size();
    }
    if (it->value.IsInt64())
    {
        outId = it->value.GetInt64();
        return true;
    }
    if (it->value.IsDouble())
    {
        outId = static_cast<long long>(it->value.GetDouble());
        return true;
    }
    return false;
}

/** A numeric JSON value as int64 (currencies members are numbers by contract). */
long long num64(const rapidjson::Value& v)
{
    return v.IsInt64() ? v.GetInt64() : static_cast<long long>(v.GetDouble());
}

/** An inventory row's numeric field as int64 (string digits or number); false when not numeric. */
bool rowNum64(const rapidjson::Value& row, const char* key, long long& out)
{
    const auto it = row.FindMember(key);
    if (it == row.MemberEnd())
        return false;
    if (it->value.IsString())
    {
        const std::string s  = it->value.GetString();
        const char* first    = s.c_str();
        const auto [ptr, ec] = std::from_chars(first, first + s.size(), out);
        return ec == std::errc{} && ptr == first + s.size();
    }
    if (it->value.IsInt64())
    {
        out = it->value.GetInt64();
        return true;
    }
    if (it->value.IsDouble())
    {
        out = static_cast<long long>(it->value.GetDouble());
        return true;
    }
    return false;
}

/** The sum of `inventory.items` counts whose (item_type, item_id) matches; a missing block sums to 0. */
long long itemSum(const rapidjson::Value& doc, int kind, int itemId)
{
    long long sum = 0;
    auto inv      = doc.FindMember("inventory");
    if (inv == doc.MemberEnd() || !inv->value.IsObject())
        return 0;
    auto items = inv->value.FindMember("items");
    if (items == doc.MemberEnd() || !items->value.IsArray())
        return 0;
    for (const auto& r : items->value.GetArray())
    {
        if (!r.IsObject())
            continue;
        long long type = 0, id = 0, count = 0;
        if (rowNum64(r, "item_type", type) && rowNum64(r, "item_id", id) && rowNum64(r, "count", count) &&
            type == kind && id == itemId)
            sum += count;
    }
    return sum;
}

/** The FIRST `inventory.items` row whose (item_type, item_id) matches, or nullptr. The host keeps one row
 *  per (type, id); the spend decrements that row's count and KEEPS it at 0 (the peer server's shape). */
rapidjson::Value* itemRowFind(rapidjson::Value& doc, int kind, int itemId)
{
    auto inv = doc.FindMember("inventory");
    if (inv == doc.MemberEnd() || !inv->value.IsObject())
        return nullptr;
    auto items = inv->value.FindMember("items");
    if (items == doc.MemberEnd() || !items->value.IsArray())
        return nullptr;
    for (auto& r : items->value.GetArray())
    {
        if (!r.IsObject())
            continue;
        long long type = 0, id = 0;
        if (rowNum64(r, "item_type", type) && rowNum64(r, "item_id", id) && type == kind && id == itemId)
            return &r;
    }
    return nullptr;
}
}  // namespace

GachaPullOutcome applyGachaPull(const std::string& slotDir, const GachaPullReport& report, bool commit)
{
    GachaPullOutcome out;
    Outcome& o          = out.outcome;
    const fs::path dir  = slotDir;
    const fs::path path = dir / "save.json";

    // 1. A fixture is a STARTING POINT, not a save: the same `.readonly` guard as every other writer here.
    if (fs::exists(dir / ".readonly"))
    {
        o.refusals.push_back(dir.string() + " is marked read-only (a fixture) -- nothing written");
        return out;
    }

    // 2. Read the save: object, `currencies.friend_point` (number), `roster` (array).
    bool readOk            = false;
    const std::string text = readFile(path, readOk);
    if (!readOk || text.empty())
    {
        o.refusals.push_back("cannot read " + path.string());
        return out;
    }
    rapidjson::Document doc;
    doc.Parse(text.c_str(), text.size());
    if (doc.HasParseError() || !doc.IsObject())
    {
        o.refusals.push_back(path.string() + " is not a JSON object");
        return out;
    }
    auto currencies               = doc.FindMember("currencies");
    const rapidjson::Value* fpVal = nullptr;
    if (currencies == doc.MemberEnd() || !currencies->value.IsObject())
        o.refusals.push_back("no `currencies` block");
    else
    {
        auto fp = currencies->value.FindMember("friend_point");
        if (fp == currencies->value.MemberEnd())
            o.refusals.push_back("no `currencies.friend_point`");
        else if (!fp->value.IsNumber())
            o.refusals.push_back("`currencies.friend_point` is not a number");
        else
            fpVal = &fp->value;
    }
    auto roster = doc.FindMember("roster");
    if (roster == doc.MemberEnd() || !roster->value.IsArray())
        o.refusals.push_back("no `roster` array");
    if (!o.refusals.empty())
        return out;  // the save itself is unusable -- nothing written

    // 3. Report structure (contract order: everything validates before anything is touched).
    if (report.gachaId <= 0)
        o.refusals.push_back("invalid report: gachaId must be > 0");
    if (report.detailId <= 0)
        o.refusals.push_back("invalid report: detailId must be > 0");
    // The cost rules are validated as a whole in step 6 (contract currency_matrix.md §2.3): entry count,
    // kind, shape, then affordability -- all before anything mutates.
    if (report.draws != 1)
        o.refusals.push_back("invalid report: draws must be 1");
    if (static_cast<int>(report.awards.size()) != report.draws)
        o.refusals.push_back("invalid report: awards.size() must equal draws");
    for (const auto& a : report.awards)
    {
        if (a.masterId <= 0)
            o.refusals.push_back("invalid report: award masterId must be > 0");
        if (a.grantedRarity < 1 || a.grantedRarity > 3)
            o.refusals.push_back("invalid report: grantedRarity must be 1..3");
        if (a.level < 1)
            o.refusals.push_back("invalid report: level must be >= 1");
        if (a.lbLevel < 0 || a.lbLevel > 1)
            o.refusals.push_back("invalid report: lbLevel must be 0..1");
    }
    if (report.provenance.empty())
        o.refusals.push_back("invalid report: provenance must be labelled");
    if (report.effectPatternId < 0)
        o.refusals.push_back("invalid report: effectPatternId must be >= 0");

    // 4. newIds consistency: the unique awarded master ids NOT among the pre-pull roster's master ids.
    std::set<int> preMasters;
    for (const auto& row : roster->value.GetArray())
    {
        if (!row.IsObject())
            continue;
        int mid = 0;
        if (rowMasterId(row, mid))
            preMasters.insert(mid);
    }
    {
        std::set<int> expectedSet;
        for (const auto& a : report.awards)
            if (preMasters.find(a.masterId) == preMasters.end())
                expectedSet.insert(a.masterId);
        const std::set<int> gotSet(report.newIds.begin(), report.newIds.end());
        // Set equality BOTH ways: no duplicates, nothing missing, nothing unexpected.
        const bool matches = gotSet.size() == report.newIds.size() && gotSet == expectedSet;
        if (!matches)
            o.refusals.push_back("newIds do not match the pre-pull roster");
    }

    // 5. Box limit (the client's single rule: DefineMst UNIT_GACHA_LIMIT against the roster count).
    if (static_cast<long long>(roster->value.Size()) + report.draws > kGachaUnitBoxLimit)
        o.refusals.push_back("unit box full (limit " + std::to_string(kGachaUnitBoxLimit) + ")");

    // 6. Cost (contract currency_matrix.md §2.3): the whole cost rule set validates BEFORE anything
    //    mutates -- entry count, kind, shape, then affordability against the save.
    const int costKind = report.costKind;
    const int costItem = report.costItem;
    if (report.costEntryCount > 1)
    {
        o.refusals.push_back("costInfo has " + std::to_string(report.costEntryCount) + " entries (single-entry only)");
    }
    const bool kindSupported =
        costKind == 0 || costKind == 20 || costKind == 23 || costKind == 30 || costKind == 50 || costKind == 51;
    if (!kindSupported)
        o.refusals.push_back("unsupported cost kind " + std::to_string(costKind));

    bool costShapeOk = o.refusals.empty();
    if (costShapeOk && costKind == 0)
    {
        if (costItem != 0 || report.costAmount != 0 || report.costEntryCount != 0)
            o.refusals.push_back("invalid report: free cost requires kind 0 item 0 amount 0 entryCount 0");
    }
    else if (costShapeOk)
    {
        if (report.costEntryCount != 1)
            o.refusals.push_back("invalid report: costEntryCount must be 1 for a costed pull");
        if (report.costAmount < 1)
            o.refusals.push_back("invalid report: costAmount must be >= 1");
        const bool itemlessKind = costKind == 30 || costKind == 50 || costKind == 51;
        if (itemlessKind ? costItem != 0 : costItem <= 0)
            o.refusals.push_back(std::string("invalid report: costItem must be ") + (itemlessKind ? "0" : "> 0") +
                                 " for kind " + std::to_string(costKind));
        costShapeOk = o.refusals.empty();
    }

    // Affordability -- only once the shape is legal; the held values come from the same document.
    long long haveFriend = 0, haveLapis = 0, haveGil = 0, haveItem = 0;
    if (costShapeOk && costKind != 0)
    {
        switch (costKind)
        {
        case 51:
            haveFriend = num64(*fpVal);
            if (haveFriend < report.costAmount)
                o.refusals.push_back("insufficient friend points: have " + std::to_string(haveFriend) + ", need " +
                                     std::to_string(report.costAmount));
            break;
        case 50:
        {
            auto freeIt = currencies->value.FindMember("lapis_free");
            auto paidIt = currencies->value.FindMember("lapis_paid");
            if (freeIt == currencies->value.MemberEnd() || !freeIt->value.IsNumber())
                o.refusals.push_back("no `currencies.lapis_free`");
            else if (paidIt == currencies->value.MemberEnd() || !paidIt->value.IsNumber())
                o.refusals.push_back("no `currencies.lapis_paid`");
            else
            {
                haveLapis = num64(freeIt->value) + num64(paidIt->value);  // total = free + paid
                if (haveLapis < report.costAmount)
                    o.refusals.push_back("insufficient lapis: have " + std::to_string(haveLapis) + ", need " +
                                         std::to_string(report.costAmount));
            }
            break;
        }
        case 30:
        {
            auto gilIt = currencies->value.FindMember("gil");
            if (gilIt == currencies->value.MemberEnd() || !gilIt->value.IsNumber())
                o.refusals.push_back("no `currencies.gil`");
            else
            {
                haveGil = num64(gilIt->value);
                if (haveGil < report.costAmount)
                    o.refusals.push_back("insufficient gil: have " + std::to_string(haveGil) + ", need " +
                                         std::to_string(report.costAmount));
            }
            break;
        }
        default:  // 20, 23: the item sum over (item_type, item_id)
            haveItem = itemSum(doc, costKind, costItem);
            if (haveItem < report.costAmount)
                o.refusals.push_back("insufficient item " + std::to_string(costKind) + ":" + std::to_string(costItem) +
                                     ": have " + std::to_string(haveItem) + ", need " +
                                     std::to_string(report.costAmount));
            break;
        }
    }

    if (!o.refusals.empty())
        return out;  // nothing written -- the whole-report rule

    // ---- apply in memory ------------------------------------------------------------------------------------
    auto& alloc = doc.GetAllocator();
    // The spend first (in the contract's per-kind order), then the roster mint lines as before.
    switch (costKind)
    {
    case 51:
    {
        auto& fp              = currencies->value["friend_point"];
        const long long after = haveFriend - report.costAmount;
        fp.SetInt64(after);
        o.applied.push_back("currencies.friend_point " + std::to_string(haveFriend) + " -> " + std::to_string(after));
        break;
    }
    case 50:
    {
        // Free-first (the client's decDia): take from lapis_free until it runs out, then lapis_paid.
        auto& freeV               = currencies->value["lapis_free"];
        auto& paidV               = currencies->value["lapis_paid"];
        const long long freeHave  = num64(freeV);
        const long long paidHave  = num64(paidV);
        const long long takeFree  = std::min(freeHave, static_cast<long long>(report.costAmount));
        const long long afterFree = freeHave - takeFree;
        const long long afterPaid = paidHave - (static_cast<long long>(report.costAmount) - takeFree);
        if (afterFree != freeHave)
        {
            freeV.SetInt64(afterFree);
            o.applied.push_back("currencies.lapis_free " + std::to_string(freeHave) + " -> " +
                                std::to_string(afterFree));
        }
        if (afterPaid != paidHave)
        {
            paidV.SetInt64(afterPaid);
            o.applied.push_back("currencies.lapis_paid " + std::to_string(paidHave) + " -> " +
                                std::to_string(afterPaid));
        }
        break;
    }
    case 30:
    {
        auto& gilV            = currencies->value["gil"];
        const long long after = haveGil - static_cast<long long>(report.costAmount);  // full int64
        gilV.SetInt64(after);
        o.applied.push_back("currencies.gil " + std::to_string(haveGil) + " -> " + std::to_string(after));
        break;
    }
    default:  // 20, 23: decrement the matching inventory.items row, KEEPING it at count 0
    {
        rapidjson::Value* row = itemRowFind(doc, costKind, costItem);
        if (row != nullptr)
        {
            long long before = 0;
            rowNum64(*row, "count", before);
            const long long after = before - static_cast<long long>(report.costAmount);
            setNum(*row, "count", after, alloc);
            o.applied.push_back("inventory.items[" + std::to_string(costKind) + ":" + std::to_string(costItem) + "] " +
                                std::to_string(before) + " -> " + std::to_string(after));
        }
        break;
    }
    }

    // The mint base: the max NUMERIC pre-pull instance_id (0 when the roster carries none).
    long long base = 0;
    for (const auto& row : roster->value.GetArray())
    {
        if (!row.IsObject())
            continue;
        long long id = 0;
        if (rowInstanceId(row, id) && id > base)
            base = id;
    }

    for (std::size_t i = 0; i < report.awards.size(); ++i)
    {
        const GachaAward& a    = report.awards[i];
        const long long instId = base + 1 + static_cast<long long>(i);
        out.assignedInstanceIds.push_back(instId);
        const std::string instStr   = std::to_string(instId);
        const std::string masterStr = std::to_string(a.masterId);
        // Exactly the served roster row's thirteen fields, in the served order.
        rapidjson::Value row(rapidjson::kObjectType);
        row.AddMember("instance_id", rapidjson::Value(instStr.c_str(), alloc), alloc);
        row.AddMember("master_id", rapidjson::Value(masterStr.c_str(), alloc), alloc);
        row.AddMember("level", a.level, alloc);
        row.AddMember("exp", 0, alloc);
        row.AddMember("lb_level", a.lbLevel, alloc);
        row.AddMember("nv_ex_level", 0, alloc);
        row.AddMember("favourite", 0, alloc);
        row.AddMember("mix_trust_point", 0, alloc);
        row.AddMember("limit_ex_level", 0, alloc);
        row.AddMember("equipment", rapidjson::Value(rapidjson::kObjectType), alloc);
        rapidjson::Value mat(rapidjson::kArrayType);
        for (int k = 0; k < 4; ++k)
            mat.PushBack(rapidjson::Value("0", alloc), alloc);
        row.AddMember("materia", mat, alloc);
        row.AddMember("vision_card", "", alloc);
        row.AddMember("storage", 0, alloc);
        roster->value.PushBack(row, alloc);
        o.applied.push_back("roster += instance " + instStr + " master " + masterStr);
    }

    o.ok   = true;
    o.path = path.string();
    if (!commit)
    {
        o.applied.push_back("(dry run: nothing written)");
        return out;
    }
    std::string err;
    if (!writeAtomic(path, pretty(doc), err))
    {
        o.ok = false;
        out.assignedInstanceIds.clear();
        o.refusals.push_back(err);
        return out;
    }
    o.backupPath = path.string() + ".bak";
    return out;
}

bool readRosterMasterIds(const std::string& slotDir, std::vector<int>& outMasterIds)
{
    outMasterIds.clear();
    const fs::path path    = fs::path(slotDir) / "save.json";
    bool readOk            = false;
    const std::string text = readFile(path, readOk);
    if (!readOk || text.empty())
        return false;
    rapidjson::Document doc;
    doc.Parse(text.c_str(), text.size());
    if (doc.HasParseError() || !doc.IsObject())
        return false;
    auto roster = doc.FindMember("roster");
    if (roster == doc.MemberEnd() || !roster->value.IsArray())
        return false;
    for (const auto& row : roster->value.GetArray())
    {
        if (!row.IsObject())
            continue;
        int mid = 0;
        if (rowMasterId(row, mid))
            outMasterIds.push_back(mid);
    }
    return true;
}

int runEquipAuthorityProbe()
{
    const char* specPath = std::getenv("PROBE_EQUIP_SPEC");
    const char* slotEnv  = std::getenv("PROBE_EQUIP_SAVE");
    if (!specPath || !*specPath || !slotEnv || !*slotEnv)
    {
        std::printf("EQUIPAUTH: need PROBE_EQUIP_SAVE=<slot dir> and PROBE_EQUIP_SPEC=<json>\n");
        return 2;
    }
    bool specOk            = false;
    const std::string spec = readFile(specPath, specOk);
    if (!specOk)
    {
        std::printf("EQUIPAUTH: cannot read spec %s\n", specPath);
        return 2;
    }
    rapidjson::Document s;
    s.Parse(spec.c_str(), spec.size());
    if (s.HasParseError() || !s.IsObject())
    {
        std::printf("EQUIPAUTH: spec %s is not a JSON object\n", specPath);
        return 2;
    }
    EquipItemCommand cmd;
    const auto fieldInt = [&](const char* name, long long& outv) -> bool {
        if (!s.HasMember(name))
            return true;
        if (!s[name].IsInt64())
        {
            std::printf("EQUIPAUTH: spec field %s must be an integer\n", name);
            return false;
        }
        outv = s[name].GetInt64();
        return true;
    };
    long long vInst = 0, vSlot = 0, vType = 0x15, vNew = 0, vWear = 0;
    if (!fieldInt("instance", vInst) || !fieldInt("slot", vSlot) || !fieldInt("type", vType) ||
        !fieldInt("newItem", vNew) || !fieldInt("wearer", vWear))
        return 2;
    if (vNew > INT_MAX || vNew < INT_MIN || vSlot > INT_MAX || vSlot < INT_MIN || vType > INT_MAX || vType < INT_MIN)
    {
        std::printf("EQUIPAUTH: spec numeric field out of range\n");
        return 2;
    }
    cmd.instanceId    = vInst;
    cmd.slot          = static_cast<int>(vSlot);
    cmd.itemType      = static_cast<int>(vType);
    cmd.newItemId     = static_cast<int>(vNew);
    cmd.wearerId      = vWear;
    const bool commit = s.HasMember("commit") && s["commit"].IsBool() && s["commit"].GetBool();

    std::printf("EQUIPAUTH: slot %s%s\n", slotEnv, commit ? "" : " (DRY RUN)");
    const Outcome o = applyEquipChange(slotEnv, cmd, commit);
    for (const auto& line : o.applied)
        std::printf("EQUIPAUTH: applied  %s\n", line.c_str());
    for (const auto& line : o.deferred)
        std::printf("EQUIPAUTH: deferred %s\n", line.c_str());
    for (const auto& line : o.refusals)
        std::printf("EQUIPAUTH: REFUSED  %s\n", line.c_str());
    if (o.ok && commit)
        std::printf("EQUIPAUTH: committed %s (backup %s)\n", o.path.c_str(), o.backupPath.c_str());
    std::printf("EQUIPAUTH: %s -- %zu applied, %zu deferred, %zu refusal(s)\n", o.ok ? "OK" : "REJECTED",
                o.applied.size(), o.deferred.size(), o.refusals.size());
    std::fflush(stdout);
    return o.ok ? 0 : 1;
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
