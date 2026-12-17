// BattleResultUnitCard -- one unit-EXP card, the host's `MissionResultUnitInfo`.
// Its own module: the card is a 0..9 mode chain plus its handlers; `Page` owns only the page machine.
// @re[0x238f300] MissionResultUnitInfo::updateEvent
// The state table, the field offsets and the refuted readings are in the result-flow design notes.
// NOT modelled: affinity -- no `UnitAffinityInfo` in `unit_index.tsv`, so the client's own no-affinity branch runs.
// OURS: per-level stats come from `unitTotalStatAt` (the growth curve), not a re-decode of the client's copy.
// The learn chip is the unit widget `UnitBondsLearnPlate`; this card owns only its reveal sequence.
#pragma once

#include <string>
#include <vector>

#include "QuestResultAnimationData.h"
#include "Ss5Motion.h"
#include "UnitAbilities.h"
#include "UnitView.h"
#include "core/UiPlacement.h"  // layout:: value types (the effect anchors are layout points)
#include "results/BattleResultModel.h"

class UiScene;

namespace result
{
class UnitCard
{
public:
    UnitCard(UiScene* card, const UnitView& view, const UnitGain* gain, int slot, ax::Node* effectLayer);
    ~UnitCard();

    UnitCard(const UnitCard&)            = delete;
    UnitCard& operator=(const UnitCard&) = delete;

    void build();
    void updateEvent();
    void skip();
    bool isAppliedExp() const { return !_have || _state == 9; }

    int addExpFrame() const { return _expFrame; }
    int addLimitExpFrame() const { return _limitFrame; }
    int addAffinityFrame() const { return _affinityFrame; }
    int level() const { return _lv; }
    int limitLevel() const { return _lbLv; }
    const char* stateName() const;

private:
    void state0ExpPump();
    void state1LevelBeat();
    void state2LearnReveal();
    void state3LimitPump();
    void state4BlueMagicReveal();
    void state5BondPump();
    void state6TrustReward();
    void state7WaitReward();
    void state8Settle();
    void advance();

    // @re[0x239058c] addExp
    int addExp(int amount);
    // @re[0x2390894] applyExpGauge
    void applyExpGauge(int cur, int need, const char* barRow, const char* labelRow);
    // @re[0x2390cbc] onLevelupUnit
    void onLevelupUnit();
    // @re[0x2391740] addLimitExp
    int addLimitExp(int amount);
    // @re[0x23918f4] onLevelupLimit
    void onLevelupLimit();
    // @re[0x2391a38] addAffinityPoint
    void addAffinityPoint(int amount);
    // @re[0x2391f3c] setLevelUpEffect
    void setLevelUpEffect(int slot);
    // @re[0x23921c0] setLimitLevelUpEffect
    void setLimitLevelUpEffect(int slot);
    // @re[0x2392454] setAffinityMasterEffect
    void setAffinityMasterEffect(int slot);
    // @re[0x23913a8] playEndCallback
    void playEndCallback(Ss5MotionT<qresult::Motion>* player);

    Ss5MotionT<qresult::Motion>* spawn(const qresult::Motion* motion, layout::LayoutPoint at, const char* what);
    void retire(Ss5MotionT<qresult::Motion>*& player);
    void openLearnReveal(const LearnedAbility& learned);
    void closeLearnReveal();
    void setStat(int k, int value, bool rose);
    void setLevelText(int lv);
    void tickEffects();

    UiScene* _card         = nullptr;
    ax::Node* _effectLayer = nullptr;
    UnitView _view;
    const UnitGain* _gain = nullptr;
    bool _have            = false;
    int _slot             = 0;

    // +0x1c4 state, +0x1c0 phase, +0x1c8 pending, +0x1cc previous
    int _state    = 0;
    int _phase    = 0;
    int _pending  = 0;
    int _previous = 0;
    int _entered  = -1;

    // exp: +0x280 remaining, +0x284 frame, +0x1a0 second pool, +0x19c flag, +0xd8 need
    int _exp        = 0;
    int _expFrame   = 0;
    int _expSecond  = 0;
    bool _hasSecond = false;
    int _expNeed    = 0;
    int _expInLevel = 0;  // `UnitInfoBase::getExp()`: the carry the gauge and the next label show
    int _lv         = 0;

    // limit: +0x1a4 remaining, +0x288 frame, +0xdc need, +0x295 crossing
    int _limit      = 0;
    int _limitFrame = 0;
    int _limitNeed  = 0;
    int _lbLv       = 0;
    int _lbExp      = 0;  // `getLimitBurstExp()`: no source in the save yet, so it starts at 0
    bool _limitUp   = false;

    // affinity: +0x1a8 remaining, +0x28c frame, +0xe0 still needed, +0x1ac maxed
    int _affinity      = 0;
    int _affinityFrame = 0;
    int _affinityNeed  = 0;
    bool _bondMaxed    = false;

    // +0x168 at setup, +0x138 after, +0x108 shown; HP MP ATK DEF INT MND
    int _atSetup[6] = {};
    int _after[6]   = {};
    int _shown[6]   = {};

    // +0x296 paused, +0x1ad teardown, +0x1b0 the clock
    bool _paused                            = false;
    bool _teardown                          = false;
    float _teardownClock                    = 0.0f;
    Ss5MotionT<qresult::Motion>* _lvup      = nullptr;
    Ss5MotionT<qresult::Motion>* _lblvup    = nullptr;
    Ss5MotionT<qresult::Motion>* _bondsup   = nullptr;
    Ss5MotionT<qresult::Motion>* _learnClip = nullptr;
    Ss5MotionT<qresult::Motion>* _itemget   = nullptr;
    UiScene* _learnChip                     = nullptr;
    bool _learnLanded                       = false;
    bool _learnIsMagic                      = false;
    float _learnSlide                       = 0.0f;
    // The chip's TOP-LEFT y in the card's layout space (the card's unit_lv_num row + the plate row); the read is open.
    float _learnY = 0.0f;
    layout::LayoutPoint _learnTarget{};
    layout::LayoutPoint _lvupAt{};
    layout::LayoutPoint _limitAt{};
    layout::LayoutPoint _bondAt{};

    // +0x230/+0x248/+0x268, the lists the diff produced
    std::vector<LearnedAbility> _learnQueue;
};
}  // namespace result
