// BattleWave -- the client's WAVE/PHASE machine (`WaveBattleScene`), the mission's own sequence of steps.
// One `MissionPhaseMst` row is one step: type 2 is a battle (an encounter), type 1 a scene. The walk is
// `progressWaveBattlePhase` 0x204e688 -- increment, find the row whose number is current, gate it through
// `isEnablePhase` 0x204d730, then branch on the type. A clear returns to it (`loopWaveBattleClear` 0x204f590).
// NOT here: the transition's own screens/effects (states 0x3b..0x43, `animationWaveBattle` 0x20505f8) and the
// story scenes themselves -- the host has neither, and each step says so instead of inventing one.

#pragma once

#include "BattleContent.h"

#include <string>
#include <vector>

class BattleState;

class BattleWave
{
public:
    enum class Step
    {
        Battle,  // type 2 -- the encounter the phase names
        Scene,   // type 1 -- a story scene (the client's map script, state 0x42)
        End,     // `maxPhaseNo < current` -- the mission's battle chain is over
        Blocked  // the gate refused, the row is absent, or the type is unknown
    };
    struct Advance
    {
        Step step = Step::End;
        int phase = 0;
        std::string why;
    };

    /** The mission's phase list, then the walk to the first step that is not a scene (`initWaveBattlePhase`). */
    Step init(int mission, int startPhase = 0);
    /** `loopWaveBattleClear` 0x204f590 -> `progressWaveBattlePhase` 0x204e688: the step AFTER a cleared battle. */
    Advance afterClear();

    int phase() const { return _phase; }           // `BattleState+0xc0` `getWaveBattlePhase`
    int order() const { return _order; }           // `+0xc4` `getWaveBattleOrder` -- battle phases only
    int maxPhaseNum() const;                       // `MissionPhaseMstList::getMaxPhaseNum` 0x1d0b938
    int battleCount() const;                       // `getBattlePhaseCnt` 0x204d99c -- rows with type 2
    bool isLastPhase() const;                      // 0x204da3c -- `maxPhaseNo < current`
    const BattlePhaseRow* rowOf(int phase) const;  // `getPhaseMst` 0x204dba4
    const BattlePhaseRow* nextRow() const;         // `getNextPhaseMst` 0x204db40 -- phaseNo == current + 1
    const std::vector<BattlePhaseRow>& rows() const { return _rows; }

    /** `isEnablePhase` 0x204d730 -- `switchInfo` all ON and `switchNonInfo` all OFF; `why` names the first miss. */
    bool enablePhase(const BattlePhaseRow& p, std::string& why) const;
    /** A switch id's state: `F_SWITCH_MST` gives (type, index); the type's string is read at `index >> 2`.
     *  `Unknown` is an error (no row, no string, a non-hex char) and fails BOTH lists -- never "off". */
    enum class SwitchState
    {
        On,
        Off,
        Unknown
    };
    static SwitchState switchState(long long switchId, std::string& why);

private:
    Advance progress();

    int _mission = 0;
    int _phase   = 0;  // +0xc0, 0 before the first progress
    int _order   = 0;  // +0xc4, counts BATTLE phases only
    std::vector<BattlePhaseRow> _rows;
};
