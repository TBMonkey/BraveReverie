// BattleWave.cpp -- the phase walk. Every rule names the client instruction it comes from; a step the host
// cannot take (a scene, a gated phase) is REPORTED, never skipped silently.

#include "BattleWave.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>

#include "core/Log.h"     // `content.missing`, the one shape a missing phase has
#include "BattleState.h"  // the wave counters live on the battle's own state (`+0xc0`/`+0xc4`)
#include "ClientData.h"   // `CommonUtils::parseList`'s shape, for the two switch csvs
#include "HostData.h"     // `switchRow` / `userSwitchString` / `storyEventRow`

namespace
{
/** The client's `CommonUtils::parseIntList`: a comma csv of ids, empty segments ignored. */
std::vector<long long> parseIntList(const std::string& csv)
{
    std::vector<long long> out;
    for (const std::string& s : clientdata::splitNonEmpty(csv, ','))
        out.push_back(std::atoll(s.c_str()));
    return out;
}
}  // namespace

BattleWave::Step BattleWave::init(int mission, int startPhase)
{
    _mission = mission;
    _rows    = phaseRows(mission);
    _order   = 0;
    // `_phase` is the row BEFORE the first one visited: `progress()` increments first (0x204e6d4). The test is
    // against `startPhase`, not `_phase` -- testing the already-decremented value made every phase 1 look absent.
    _phase = startPhase > 1 ? startPhase - 1 : 0;
    // The fixture is a SLICE of what the mission serves, so its first row may be numbered above 1; starting past
    // every row we hold would refuse the fight, so the walk starts at the lowest row we do hold -- named, never silent.
    if (!_rows.empty())
    {
        bool any = false;
        for (const BattlePhaseRow& r : _rows)
            if (r.phase == startPhase)
                any = true;
        if (!any)
        {
            _phase = _rows.front().phase - 1;
            logx::emit(
                logx::Cat::Content, logx::Level::Warn, "content.missing",
                "the mission's phase row is not in the fixture; starting at the lowest row we hold",
                {logx::Field{"mission", std::to_string(mission)}, logx::Field{"phase", std::to_string(startPhase)},
                 logx::Field{"start", std::to_string(_phase + 1)}});
        }
    }
    if (_rows.empty())
    {
        printf("WAVEBATTLE: mission %d has no phase rows in the fixture (phases.tsv) -- the chain cannot run\n",
               mission);
        return Step::End;
    }
    printf(
        "WAVEBATTLE: mission %d, %zu phase row(s), %d battle(s); starting at phase %d (`WaveBattleScene` walks "
        "`MissionPhaseMstList` by phase NUMBER, not by list order -- 0x204dba4)\n",
        mission, _rows.size(), battleCount(), _phase + 1);
    for (const BattlePhaseRow& r : _rows)
        printf("WAVEBATTLE:   phase %-2d type=%d '%s' target=%s%s\n", r.phase, r.type, r.nameJp.c_str(),
               r.targetId.c_str(), r.phase == _phase + 1 ? "  <- start" : "");
    // The client enters at state 0x3b and walks; a scene carries no encounter, so the caller's build starts at
    // the first step that is not one. A disabled phase never stops the walk (progress() skips it).
    for (int guard = 0; guard < 64; ++guard)
    {
        const Advance a = progress();
        if (a.step != Step::Scene)
            return a.step;
    }
    return Step::Blocked;
}

int BattleWave::battleCount() const
{
    int n = 0;
    for (const BattlePhaseRow& r : _rows)
        if (r.type == 2)
            ++n;
    return n;
}

int BattleWave::maxPhaseNum() const
{
    int m = 0;
    for (const BattlePhaseRow& r : _rows)
        if (r.phase > m)
            m = r.phase;
    return m;
}

bool BattleWave::isLastPhase() const
{
    return maxPhaseNum() < _phase;
}

const BattlePhaseRow* BattleWave::rowOf(int phase) const
{
    for (const BattlePhaseRow& r : _rows)
        if (r.phase == phase)
            return &r;
    return nullptr;
}

const BattlePhaseRow* BattleWave::nextRow() const
{
    return rowOf(_phase + 1);
}

BattleWave::SwitchState BattleWave::switchState(long long switchId, std::string& why)
{
    const SwitchRow row = switchRow(switchId);
    if (!row.found)
    {
        why = "switch " + std::to_string(switchId) + " has no F_SWITCH_MST row";
        return SwitchState::Unknown;
    }
    const std::string bits  = userSwitchString(row.type);
    const std::string where = "switch " + std::to_string(switchId) + " = type " + std::to_string(row.type) + " index " +
                              std::to_string(row.index);
    if (bits.empty())
    {
        why = where + "; type " + std::to_string(row.type) + " has no string in progress.switches (all off)";
        return SwitchState::Off;
    }
    const std::size_t nib = static_cast<std::size_t>(row.index) / 4;
    if (nib >= bits.size())
    {
        why = where + "; index is past the type's " + std::to_string(bits.size()) + " char(s) (off)";
        return SwitchState::Off;
    }
    const char hex   = bits[nib];
    const int nibble = static_cast<int>(std::strtol(std::string(1, hex).c_str(), nullptr, 16));
    if (!std::isxdigit(static_cast<unsigned char>(hex)))
    {
        why = where + "; type " + std::to_string(row.type) + " char '" + hex + "' is not hex";
        return SwitchState::Unknown;
    }
    // MSB-first inside the char: bit 0 lands on the LAST of the four positions (0x1a8a638 writes bit3 to data[0]).
    return ((nibble >> (3 - (row.index % 4))) & 1) != 0 ? SwitchState::On : SwitchState::Off;
}

bool BattleWave::enablePhase(const BattlePhaseRow& p, std::string& why) const
{
    const std::vector<long long> on  = parseIntList(p.switchInfo);
    const std::vector<long long> off = parseIntList(p.switchNonInfo);
    printf("WAVEBATTLE:   isEnablePhase 0x204d730 on phase %d -- switchInfo '%s' (%zu), switchNonInfo '%s' (%zu)\n",
           p.phase, p.switchInfo.c_str(), on.size(), p.switchNonInfo.c_str(), off.size());
    for (long long id : on)
    {
        std::string detail;
        const SwitchState s = switchState(id, detail);
        if (s != SwitchState::On)
        {
            why = "phase " + std::to_string(p.phase) + " needs switch " + std::to_string(id) + " SET (" +
                  (s == SwitchState::Unknown ? "unreadable: " : "off: ") + detail + ")";
            return false;
        }
        printf("WAVEBATTLE:     switch %lld is ON (required)\n", id);
    }
    for (long long id : off)
    {
        std::string detail;
        const SwitchState s = switchState(id, detail);
        if (s != SwitchState::Off)
        {
            why = "phase " + std::to_string(p.phase) + " needs switch " + std::to_string(id) +
                  (s == SwitchState::Unknown ? " unreadable: " + detail : std::string(" set, and it is"));
            return false;
        }
        printf("WAVEBATTLE:     switch %lld is OFF (required unset)\n", id);
    }
    return true;
}

BattleWave::Advance BattleWave::progress()
{
    Advance out;
    if (_rows.empty())
    {
        out.step = Step::End;
        out.why  = "no phase rows";
        return out;
    }
    // `progressWaveBattlePhase` increments FIRST (0x204e6d4 `incWaveBattlePhase`), and state 0x3b is dispatched
    // EVERY update -- so a refused or absent phase costs one frame and is SKIPPED, never retried.
    for (int guard = 0; guard < 64; ++guard)
    {
        ++_phase;
        const int cur = _phase;
        printf("WAVEBATTLE: progressWaveBattlePhase 0x204e688 -- `incWaveBattlePhase` -> PHASE=%d (max %d)\n", cur,
               maxPhaseNum());
        if (isLastPhase())
        {
            out.step  = Step::End;
            out.phase = cur;
            out.why   = "the phase number ran past the list's maximum -- the client's state 0x44 (the result)";
            return out;
        }
        const BattlePhaseRow* row = rowOf(cur);
        std::string why;
        if (row == nullptr)
        {
            printf(
                "WAVEBATTLE:   no row carries phase %d -- the client's null phase is refused and the next "
                "update's increment moves on\n",
                cur);
            continue;
        }
        if (!enablePhase(*row, why))
        {
            printf(
                "WAVEBATTLE:   phase %d is SKIPPED -- %s (the state stays 0x3b and the next update increments "
                "again)\n",
                cur, why.c_str());
            continue;
        }
        out.phase = cur;
        if (row->type == 2)
        {
            ++_order;  // 0x204eb10 `incWaveBattleOrder` -- one per BATTLE phase, the wave's own count
            printf(
                "WAVEBATTLE:   BATTLE phase %d, order %d/%d -- `BattleState+0x70` = group %s, the unawares byte "
                "= %d, state 0x%02x (`initWaveBattleReady`; the 0x38-vs-0x3c choice also reads +0x80, which the "
                "fixture does not carry, so this assumes order 1 unless order > 1)\n",
                cur, _order, battleCount(), row->targetId.c_str(), row->unawares ? 1 : 0, _order == 1 ? 0x38 : 0x3c);
            if (row->scriptId.empty())
                printf("WAVEBATTLE:   no battle script on this phase -- `BattleScriptList::parse` skipped\n");
            else
                printf(
                    "WAVEBATTLE:   `BattleScriptList::parse(%s)` -- carried, not executed (the script VM is "
                    "unbuilt)\n",
                    row->scriptId.c_str());
            out.step = Step::Battle;
            return out;
        }
        if (row->type == 1)
        {
            // 0x204eae4-0x204eb1c: the scene id is the phase's target; a `StoryEventMst` row is looked up by it and
            // `controllStorySwitch` applies the row's `id:on/off` list. The host writes NO save, so it reports both.
            const StoryEventRow ev = storyEventRow(std::atoll(row->targetId.c_str()));
            printf(
                "WAVEBATTLE:   SCENE phase %d -> client state 0x42 (`initWaveBattleMapScript` 0x204f788); story event "
                "%s '%s'\n",
                cur, row->targetId.c_str(), ev.found ? ev.nameJp.c_str() : "(no F_STORY_EVENT_MST row)");
            if (ev.found && !ev.switchControll.empty())
                printf(
                    "WAVEBATTLE:   `controllStorySwitch` 0x19f9198 would apply '%s' -- NOT applied: the host never "
                    "writes the save (set it in the slot's progress.switches to pass a gate)\n",
                    ev.switchControll.c_str());
            out.step = Step::Scene;
            out.why  = "the host has no story scene; the step is reported and the walk continues";
            return out;
        }
        printf("WAVEBATTLE:   phase %d type %d is neither a battle (2) nor a scene (1) -- skipped\n", cur, row->type);
    }
    out.step = Step::Blocked;
    out.why  = "the walk guard tripped (64 steps) -- the phase list is pathological";
    return out;
}

BattleWave::Advance BattleWave::afterClear()
{
    // `loopWaveBattleClear` 0x204f590: passed-maximum -> 0x44 (the result), else 0x3b (this call). The special
    // `BattleState+0x130` time-limit guard (0x204e8a0) is not modelled -- no content here carries it.
    printf("WAVEBATTLE: loopWaveBattleClear 0x204f590 -> 0x3b (progress) -- the wave cleared, not the mission\n");
    return progress();
}
