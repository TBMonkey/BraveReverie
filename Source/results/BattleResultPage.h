// BattleResultPage -- one result screen, built from the shipped layout through `UiScene`.
//
// A page reads the model and its own form and nothing else: no parsing, no totals (invariants I1 and I3). The
// layout paths come from the form's `PageSpec`, so a different quality
// tier or a retired page is a different form row, never a branch here.
#pragma once

#include "UiScreenRouter.h"
#include "UiScrollList.h"

#include "results/BattleResultForm.h"
#include "results/BattleResultModel.h"
#include "results/BattleResultUnitCard.h"

#include <functional>
#include <string>
#include <vector>

class UiScene;
template <class MotionT>
class Ss5MotionT;
namespace qresult
{
struct Motion;
}
namespace ss5
{
class Clip;
}
namespace fx
{
class UiEffectLayer;
}

namespace result
{
/** The result-page hand-over used by the probe: fade to black, run `swap` at the darkest point, fade back in.
 *  The live path now uses UiScreenRouter's scrimFade transition (same observed 0.12 s fade). */
void swapWithFade(ax::Node* owner, std::function<void()> swap, float seconds = 0.12f);
class Page : public UiScreen
{
public:
    Page(const Model& model, const Form& form, PageKind kind);
    ~Page() override;

    const char* debugName() const override { return pageName(_kind); }
    void build(UiSlotHost& host) override;
    void teardown(UiSlotHost& host) override;
    void setInputEnabled(bool on) override;

    /** Rows the page tried to resolve, and how many of those resolved -- the build's own score, logged. */
    int rowsAsked() const { return _rowsAsked; }
    int rowsBuilt() const { return _rowsBuilt; }

    /** Appends every file a stem's family ships, in the client's load order: the design-height frame first, then
     *  the plain body. A page may need BOTH (unit EXP's frame is 9 rows, its card 50), so one path is not enough. */
    static void resolveStem(std::vector<std::string>& out, const char* stem, const char* tier);

    /** What the Next button does. The owner supplies it (a probe advances its Flow; the live path changes scene);
     *  unset = the button still draws and reports the tap. */
    void setNextAction(std::function<void()> action) { _nextAction = std::move(action); }
    /** Fires the Next button's action -- the same path a tap takes, so a headless run can prove the transition. */
    void pressNext();
    /** Drive the REAL tap walk at a point in the screen's LOCAL space (axmol y-up, converted once via
     *  `fromScenePoint`). Returns the row consumed ("" = nothing under the point). */
    std::string tapAt(float localX, float localY);

private:
    void buildSummary(UiSlotHost& host);
    void buildPointRows();
    // The loot block (`setLayoutItem` 0x244e614): one bar + icon + name + count per dropped item, 55 px pitch.
    void buildItemRows();
    // The unit-EXP page: chrome + the frame's rows; the per-unit card body is the next pass.
    void buildUnitExp(UiSlotHost& host);
    // The objective report-out (`ResultChallengeScene`): one row per `challenge_index` row, the achieved state
    // lit from the reply's `qdhWF7z9`.
    void buildChallenge(UiSlotHost& host);
    // The page's own state machine (`ResultChallengeScene::updateEvent` 0x2445058): the star effects, their finish
    // gate, the completion state and the hold.
    void challengeUpdate();
    // The footer (`setLayoutFooter` + `setRematchBtn`): the Repeat and Next buttons, and the companion plate.
    void buildFooter();
    // `ResultBaseScene::setGradation(103)` 0x2440230: the looping top-light effect in layer 103 on every result page.
    void buildGradation(UiSlotHost& host);
    // The shared result footer's three buttons (Repeat / Next / Helper), built onto the page from the rects in
    // `rows` (the base layout's `*_btn_offset` rows) -- the summary and the objective page both use this.
    void buildFooterButtons(UiScene& rows, bool companionLine = false);

    UiScrollList _loot;  // the loot viewport: drag/scroll state must outlive the frame
    std::function<void()> _nextAction;
    ax::Node* _nextBtn = nullptr;
    void collect(UiScene* scene);

    const Model& _model;
    const Form& _form;
    PageKind _kind;
    UiScene* _page               = nullptr;
    fx::UiEffectLayer* _topLight = nullptr;
    // The achieved stars: one player per just-completed row, created after its 0.5 s stagger.
    std::vector<Ss5MotionT<qresult::Motion>*> _challengeFx;
    std::vector<ax::RefPtr<ss5::Clip>> _compClips;  // state 3's per-row completion effects (the runtime player)
    int _challengeExpected = 0;

    // The star anchor of an achieved row, in the effect layer's space: the row's star rect through the row's own
    // world transform. False when the row or its star row does not resolve.
    bool challengeStarAnchor(int index, ax::Vec2& out) const;
    int _challengeState = 0;      // 1 start, 2 effects running, 3 completion, 4 hold
    float _tickDt       = 0.0f;   // the page scheduler's delta, for the runtime clip's own clock
    float _bannerY      = 88.0f;  // the sub-header plate's design top; the damage button's y IS this
    // One `UnitCard` per DECK SLOT: the client's `MissionResultUnitInfo`, in the page's `+0x6c0` array.
    std::vector<UnitCard*> _cards;
    UiScene* _plateScene = nullptr;
    // The effect layer is the page's PARENT (`setLvUpLayer` = GameLayer layer 5; page content is layer 3).
    ax::Node* _lvupParent = nullptr;
    int _plate            = 0;
    // `ResultUnitExpScene::updateEvent` 0x245324c: 0 build, 1 tick the cards, 2 hold, 3 fade, 4 changeNextScene.
    int _pageState       = 0;
    int _pagePhase       = 0;
    int _pagePending     = 0;
    bool _skipRequested  = false;  // +0x731: the state-1 tap, runs every card's `skip()`
    bool _leaveRequested = false;  // +0x730: the state-2 tap, the page's `changeNextScene`
    void pageUpdate();
    void requestSkip();

public:
    // The probe's Next path: fire `pressNext` again after `seconds` (the client's second tap, from state 2).
    void scheduleNext(float seconds);
    int _rowsAsked = 0;
    int _rowsBuilt = 0;
};
}  // namespace result