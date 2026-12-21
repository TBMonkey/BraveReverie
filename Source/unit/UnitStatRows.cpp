// UnitStatRows.cpp -- the shared six-stat block: the client's two builders, one loop.

#include "unit/UnitStatRows.h"

#include "battle/BattleDamageDisplay.h"  // fontPath 1/2: the green/red mini-number faces
#include "battle/BattleUnitStatus.h"     // UnitStatusTotals -- the fold's output
#include "core/BitmapNumber.h"
#include "core/Log.h"
#include "core/UiPlacement.h"
#include "core/UiScene.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace unitstats
{
namespace
{
constexpr const char* kStats[6] = {"hp", "mp", "attack", "defense", "magic", "mnd"};

// @re[0x19df4f4] GameUtils::setAnimeFlashing -> RepeatForever(Delay 1.0, FadeOut 0.6, FadeIn 0.3); a fresh
// instance per target, all built in one frame, so arrow + glyphs share one phase.
ax::FiniteTimeAction* flashAction()
{
    return ax::RepeatForever::create(ax::Sequence::create(ax::DelayTime::create(1.0f), ax::FadeOut::create(0.6f),
                                                          ax::FadeIn::create(0.3f), nullptr));
}
}  // namespace

void setNumberText(UiScene* ui, const std::string& row, const std::string& value, const char* tag)
{
    if (ax::Node* n = ui->firstNode(row))
        if (auto* bmp = dynamic_cast<BitmapNumber*>(n))
        {
            bmp->setString(value);
            return;
        }
    printf("%s: %s - no bitmap number row built\n", tag, row.c_str());
}

void drawStatusBlock(UiScene* ui, const UnitStatusTotals& totals, MiniAnchor anchor, const char* tag)
{
    for (int i = 0; i < 6; ++i)
    {
        const std::string stat = kStats[i];
        setNumberText(ui, "unit_status_" + stat + "_number", std::to_string(totals.total[i]), tag);
        const std::string mini = "unit_status_up_mini_" + stat;
        if (totals.add[i] == 0)
        {
            // The client draws nothing at add==0 (both builders gate on the value); hide the arrow row.
            ui->setRowVisible(mini, false);
            printf("%s: %s add=0 - no bonus mini drawn\n", tag, mini.c_str());
            continue;
        }
        ui->setRowVisible(mini, true);
        // @re[0x19df078] GameUtils::getUnitStatusReviseArrow -> up for >=1, down for <1; the rate-up-limit
        // frame + font 0x2e are NOT modelled (gap AX-246a).
        const char* frame = totals.add[i] > 0 ? "unit_status_up_mini.png" : "unit_status_down_mini.png";
        ax::Node* arrow   = ui->firstNode(mini);
        if (arrow == nullptr || !ui->setRowFrame(mini, frame))
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("%s: %s UNRESOLVED - the bonus arrow draws blank", tag, mini.c_str()),
                       {{"logical", frame}, {"kind", "sprite_frame"}, {"row", mini}});
        const auto rr = ui->resolveRowRect(mini + "_number", {});
        if (!rr.has_value())
        {
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("%s: %s_number has no rect - the bonus number is not drawn", tag, mini.c_str()),
                       {{"logical", mini + "_number"}, {"kind", "layout_row"}});
            continue;
        }
        // @re[0x19dece4] GameUtils::getUnitStatusReviseLabel -> font 1 green / 2 red, text = abs(value).
        auto* bmp = BitmapNumber::create(BattleDamageDisplay::fontPath(totals.add[i] > 0 ? 1 : 2),
                                         std::to_string(std::llabs(totals.add[i])));
        if (bmp == nullptr)
        {
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("%s: %s_number - the font did not load, no bonus number", tag, mini.c_str()),
                       {{"logical", mini + "_number"}, {"kind", "font"}});
            continue;
        }
        const bool top = anchor == MiniAnchor::TopRight;
        layout::placeNodeAnchor(
            bmp, ui->frame(),
            top ? layout::LayoutPoint{rr->x + rr->w, rr->y} : layout::LayoutPoint{rr->x + rr->w, rr->y + rr->h},
            top ? ax::Vec2(1.0f, 1.0f) : ax::Vec2(1.0f, 0.0f));
        ui->addChild(bmp, 0);  // z 0 with the rows
        if (arrow != nullptr)
            arrow->runAction(flashAction());
        for (auto* c : bmp->getChildren())
            if (auto* sp = dynamic_cast<ax::Sprite*>(c))
                sp->runAction(flashAction());
    }
    printf("%s: status block totals=", tag);
    for (int i = 0; i < 6; ++i)
        printf("%s%lld", i != 0 ? "/" : "", totals.total[i]);
    printf(" add=");
    for (int i = 0; i < 6; ++i)
        printf("%s%lld", i != 0 ? "/" : "", totals.add[i]);
    printf("\n");
    fflush(stdout);
}

void drawLevelExpBar(UiScene* ui, int lv, int maxLv, long long exp, int needExp, const char* tag)
{
    float fill;
    const char* reason;
    if (lv >= maxLv)
    {
        fill   = 1.0f;
        reason = "maxLv";
    }
    else if (needExp <= 0)
    {
        fill   = 1.0f;  // the pattern/row is absent: the client fills the bar, it does not draw an empty one
        reason = "need<=0";
    }
    else if (exp >= needExp)
    {
        fill   = 1.0f;
        reason = "exp>=need";
    }
    else
    {
        fill   = std::max(0.0f, static_cast<float>(exp) / static_cast<float>(needExp));
        reason = "ratio";
    }
    if (!ui->setRowFill("unit_exp_bar", fill))
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("%s: unit_exp_bar UNRESOLVED - the exp bar is not filled", tag),
                   {{"logical", "unit_exp_bar"}, {"kind", "layout_row"}, {"row", "unit_exp_bar"}});
    printf("%s: exp bar lv=%d maxLv=%d exp=%lld need=%d fill=%.3f (%s)\n", tag, lv, maxLv, exp, needExp, fill, reason);
    fflush(stdout);
}
}  // namespace unitstats
