// BattleScript.cpp -- the reader and the walk. Each command names the arm that implements it; a command the host
// does not execute STOPS the batch (never a silent skip -- a later page would then play out of order).

#include "BattleScript.h"

#include <cstdio>
#include <cstdlib>
#include <sstream>

#include "ClientData.h"  // `splitNonEmpty`, the client's `parseList` shape
#include "HostData.h"    // `hostDir`, `envStr`

using namespace ax;  // `FileUtils`, the same umbrella the other readers use

namespace
{
std::string field(const std::string& line, const std::string& token, bool* found = nullptr)
{
    if (found != nullptr)
        *found = false;
    const std::string key = "\"" + token + "\":\"";
    const std::size_t at  = line.find(key);
    if (at == std::string::npos)
        return {};
    const std::size_t from = at + key.size();
    const std::size_t to   = line.find('"', from);
    if (to == std::string::npos)
        return {};
    if (found != nullptr)
        *found = true;
    return line.substr(from, to - from);
}

/** `param` as an int: the client's `StrToInt` on a `,`-split member, 0 when absent. */
int paramInt(const std::string& param, std::size_t i)
{
    const std::vector<std::string> f = clientdata::splitOn(param, ',');
    return i < f.size() ? std::atoi(f[i].c_str()) : 0;
}

std::string paramStr(const std::string& param, std::size_t i, std::size_t limit = 0)
{
    const std::vector<std::string> f = clientdata::splitOn(param, ',');
    if (limit > 0 && i + 1 == limit && f.size() > limit)
    {
        // The LAST field keeps its commas: a dialogue text is free prose, and the fixture carries it verbatim.
        std::string rest = f[i];
        for (std::size_t k = limit; k < f.size(); ++k)
            rest += "," + f[k];
        return rest;
    }
    return i < f.size() ? f[i] : std::string();
}
}  // namespace

std::vector<BattleScriptRow> battleScriptRows(long long id)
{
    std::vector<BattleScriptRow> out;
    const std::string path = envStr("PROBE_SCRIPT_FIXTURE", hostDir() + "/battle_content/scripts.tsv");
    std::istringstream in(FileUtils::getInstance()->getStringFromFile(path));
    std::string line;
    std::vector<std::string> cols;
    while (std::getline(in, line))
    {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty())
            continue;
        if (line[0] == '#')
        {
            // The fixture's header is the extractor's own `#cols` line; a plain `#` line is prose.
            if (line.rfind("#cols\t", 0) == 0)
                cols = clientdata::splitOn(line.substr(6), '\t');
            continue;
        }
        const std::vector<std::string> f = clientdata::splitOn(line, '\t');
        if (cols.empty())
            continue;  // a fixture without its #cols line: no ids can be trusted

        if (f.empty() || std::atoll(f[0].c_str()) != id)
            continue;
        auto col = [&f, &cols](const char* name) {
            for (std::size_t i = 0; i < cols.size() && i < f.size(); ++i)
                if (cols[i] == name)
                    return f[i];
            return std::string();
        };
        BattleScriptRow row;
        row.found = true;
        row.id    = id;
        row.event = std::atoi(col("event").c_str());
        for (const std::string& c : clientdata::splitNonEmpty(col("cmds"), ':'))
            row.cmds.push_back(std::atoi(c.c_str()));
        row.params   = clientdata::splitOn(col("params"), ':');
        row.cmdCount = static_cast<int>(row.cmds.size());
        row.why      = "scripts.tsv row " + std::to_string(id) + ", event " + std::to_string(row.event);
        out.push_back(std::move(row));
    }
    return out;
}

bool BattleScript::load(long long scriptId, int event)
{
    _pc     = 0;
    _busy   = false;
    _busyTo = -1;
    _speaker.clear();
    _text.clear();
    const std::vector<BattleScriptRow> rows = battleScriptRows(scriptId);
    if (rows.empty())
    {
        printf("BATTLESCRIPT: no scripts.tsv row for script %lld\n", scriptId);
        _row = BattleScriptRow{};
        return false;
    }
    // One row per event, matched exactly (`getScript(type, ...)`). NO fallback: each getter issues one `getScript`,
    // and the two-call decompiler shape is the NEXT function glued on (getStartEvent is 160 B, then getWinEvent).
    _row = BattleScriptRow{};
    for (const BattleScriptRow& r : rows)
        if (r.event == event)
        {
            _row = r;
            break;
        }
    if (!_row.found)
    {
        printf("BATTLESCRIPT: script %lld has %zu row(s), none for event %d (events", scriptId, rows.size(), event);
        for (const BattleScriptRow& r : rows)
            printf(" %d", r.event);
        printf(") -- not run (`getScript` returns null)\n");
        return false;
    }
    printf("BATTLESCRIPT: script %lld (event %d) -- %d command(s): ", scriptId, _row.event, _row.cmdCount);
    for (std::size_t i = 0; i < _row.cmds.size(); ++i)
        printf("%s%d", i == 0 ? "" : ":", _row.cmds[i]);
    printf("\n");
    return true;
}

void BattleScript::begin()
{
    _pc   = 0;
    _busy = false;
    printf("BATTLESCRIPT: begin -- `checkCmd` moves the batch in; the first command runs on the next tick\n");
}

void BattleScript::abort()
{
    _row.found = false;
    _pc        = 0;
    _busy      = false;
    _speaker.clear();
    _text.clear();
}

bool BattleScript::page(std::string& speaker, std::string& text) const
{
    if (_text.empty())
        return false;
    speaker = _speaker;
    text    = _text;
    return true;
}

bool BattleScript::runOne(int frame)
{
    if (_pc >= static_cast<int>(_row.cmds.size()))
        return false;
    const int cmd = _row.cmds[static_cast<std::size_t>(_pc)];
    const std::string& param =
        _pc < static_cast<int>(_row.params.size()) ? _row.params[static_cast<std::size_t>(_pc)] : std::string();
    switch (cmd)
    {
    case 1:  // `0x1b5a7cc`: `setTalkWindow(speakerId, name, text, flag)` -- a dialogue page
        _speaker = paramStr(param, 1, 3);
        _text    = paramStr(param, 2, 3);
        _busy    = true;
        // The host's stand-in: the page lives as long as the message plate it is drawn on (`setSystemMsg`'s 60).
        _busyTo = frame + std::atoi(envStr("PROBE_SCRIPT_HOLD", "60").c_str());
        printf("BATTLESCRIPT:   cmd 1 page -- speaker %d '%s': %s\n", paramInt(param, 0), _speaker.c_str(),
               _text.c_str());
        return true;
    case 2:  // `0x1b5b050`: `setTalkWindowVisible(0)` -- hide, not busy
        _text.clear();
        _speaker.clear();
        printf(
            "BATTLESCRIPT:   cmd 2 -- talk window hidden (`setTalkWindowVisible(0)`); the caller clears the plate\n");
        ++_pc;
        return true;
    case 3:  // `0x1b5af44`: `+0x44 = frames`, `process` decrements
        _busy   = true;
        _busyTo = frame + paramInt(param, 0);
        printf("BATTLESCRIPT:   cmd 3 -- wait %d frame(s)\n", paramInt(param, 0));
        return true;
    case 4:  // `0x1b5afe0`: `setTouchFlg(0)` -- wait for the tap (the host also times out, named)
        _busy   = true;
        _busyTo = frame + std::atoi(envStr("PROBE_SCRIPT_TAP_HOLD", "90").c_str());
        printf("BATTLESCRIPT:   cmd 4 -- wait for a tap (host: also a %s-frame timeout)\n",
               envStr("PROBE_SCRIPT_TAP_HOLD", "90").c_str());
        return true;
    case 17:  // `0x1b5a9b0`: `setAiFlg(param0 dispOrder, param1 slot, 1)` -> `+0xb38[index]`
        if (_setAiFlg)
            _setAiFlg(paramInt(param, 0), paramInt(param, 1));
        else
            printf("BATTLESCRIPT:   cmd 17 -- setAiFlg(%d, %d, 1) has NO hook: the flag is NOT written\n",
                   paramInt(param, 0), paramInt(param, 1));
        ++_pc;
        return true;
    case 100:  // the batch terminator `checkCmd` synthesises (0x1b5e5e0)
        printf("BATTLESCRIPT:   cmd 100 -- batch end\n");
        _pc   = static_cast<int>(_row.cmds.size());
        _busy = false;
        return false;
    default:
        printf("BATTLESCRIPT:   cmd %d is NOT executed by this host -- the batch stops here (no silent skip)\n", cmd);
        _pc   = static_cast<int>(_row.cmds.size());
        _busy = false;
        return false;
    }
}

bool BattleScript::tick(int frame, bool tapped)
{
    if (!active())
        return false;
    if (_busy)
    {
        const bool released = tapped || (_busyTo >= 0 && frame >= _busyTo);
        if (!released)
            return true;
        _busy = false;
        if (!_text.empty())
        {
            printf("BATTLESCRIPT:   page cleared (%s)\n", tapped ? "tap" : "hold elapsed");
            _text.clear();
            _speaker.clear();
        }
        ++_pc;  // the page/wait completed; the next command runs on the following tick
        return active();
    }
    return runOne(frame);
}
