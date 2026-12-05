// BattleScript -- the client's battle SCRIPT (`BattleScriptList` + `BattleScriptCmd`): a mission phase's command
// list, run at an event (1 = start, fired from `BattleScene::readyBattle`; 2 = win). The commands are a `:`-list of
// ids and a parallel `:`-list of params. THIS SLICE executes the ones our content uses (1 dialogue, 2 hide,
// 3 wait, 4 wait-for-tap, 100 batch end) plus 17 `setAiFlg`; anything else stops the batch and says so.

#pragma once

#include "BattleContent.h"  // the fixture loader pattern; the rows come from `scripts.tsv`

#include <functional>
#include <string>
#include <vector>

struct BattleScriptRow
{
    bool found   = false;
    long long id = 0;  // `V2mCH5UR`
    int event    = 0;  // `BnpTPm95` -- 1 start, 2 win, 7 aiFlg, 8 turn
    int cmdCount = 0;
    std::vector<int> cmds;            // `LPE9gQ8I`, `:`-separated
    std::vector<std::string> params;  // `c1GnEF38`, one string per command
    std::string why;                  // provenance / parse note
};

/** Every fixture row for a script id, in file order. One id names a GROUP: the table carries one row per
 *  event (111010106 has both 1 and 2), and `getScript(event, ...)` picks by the term. */
std::vector<BattleScriptRow> battleScriptRows(long long id);

/** The walker. `load` is the client's `BattleScriptList::parse(id)` + the event getter's match; `begin` is
 *  `checkCmd`; `tick` is `BattleScene::loopBattleScript` -> `BattleScriptCmd::process`, one frame. */
class BattleScript
{
public:
    /** Load the script id for an event, with the getter's FALLBACK chain (`getStartEvent` tries 1 then 2,
     *  `getWinEvent` 2 then 3). Prints which id in the chain matched. */
    bool load(long long scriptId, int event);
    void begin();
    void abort();

    bool active() const { return _row.found && _pc < static_cast<int>(_row.cmds.size()); }
    /** The page on screen, if any -- the caller draws it (`BattleScene::setTalkWindow` is the client's path). */
    bool page(std::string& speaker, std::string& text) const;
    /** One frame -- ONE call site (the walk advances at most one command per frame). `tapped` is the player's
     *  advance press; no call site supplies one yet, so every wait is its timed hold. */
    bool tick(int frame, bool tapped);
    /** `setAiFlg` (cmd 17) reaches the state through the caller: `(dispOrder, index)` writes the block entry. */
    using SetAiFlg = std::function<void(int, int)>;
    void setAiFlgHook(SetAiFlg fn) { _setAiFlg = std::move(fn); }
    /** Stop waiting: the page/waits the host models are all released (a probe or a scene teardown). */
    void release()
    {
        _busy = false;
        _text.clear();
        _speaker.clear();
    }

    const BattleScriptRow& row() const { return _row; }
    int pc() const { return _pc; }
    /** The batch ended (cmd 100 or the list ran out) -- distinct from "never loaded". */
    bool finished() const { return _row.found && _pc >= static_cast<int>(_row.cmds.size()); }

private:
    bool runOne(int frame);

    BattleScriptRow _row;
    int _pc     = 0;      // the command the walk is on
    int _busyTo = -1;     // the frame a wait/page ends at (cmd 3's `+0x44`, and the page's own hold)
    bool _busy  = false;  // `+0x40`: the command has not completed
    std::string _speaker, _text;
    SetAiFlg _setAiFlg;
};
