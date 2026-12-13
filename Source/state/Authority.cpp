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
#include <climits>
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
