#include "results/BattleResultProbe.h"

#include <cstdio>
#include <string>

#include "UiSlotHost.h"

#include "results/BattleResultFlow.h"
#include "results/BattleResultForm.h"
#include "results/BattleResultPage.h"
#include "HostData.h"
#include "UnitView.h"
#include "results/BattleResultReply.h"
#include "results/BattleResultSave.h"  // persistResult: the one write
#include "res/ResourceProvider.h"

namespace result
{
namespace
{
/** The shared Next action: process-lifetime, like the probe's own host/flow, so every page it wires keeps it. */
std::function<void()> s_advancePage;
void wireAdvance(Page* page)
{
    if (page != nullptr)
        page->setNextAction(s_advancePage);
}

/** The one resolution rule lives on `Page`; a probe that re-implements it would drift from the page it audits. */
std::size_t filesFor(const char* stem, const char* tier)
{
    std::vector<std::string> out;
    Page::resolveStem(out, stem, tier);
    return out.size();
}
}  // namespace

int runFormProbe()
{
    int missing                  = 0;
    const std::vector<Form>& all = forms();
    std::printf("PROBE: mode = result\n");
    std::printf("RESULT-FORM: %zu form(s); default=%s\n", all.size(), defaultForm().key);
    for (const Form& f : all)
    {
        std::printf("RESULT-FORM: form=%s frame=%s@%s repeatBadge=%d payoutScroll=%d useItemPopup=%d\n", f.key,
                    f.frameStem, f.frameTier, f.repeatBadge ? 1 : 0, f.payoutScroll ? 1 : 0, f.useItemPopup ? 1 : 0);
        const std::size_t frameFiles = filesFor(f.frameStem, f.frameTier);
        if (frameFiles == 0)
            ++missing;
        std::printf("RESULT-FORM:   frame       %-44s %s\n", f.frameStem, frameFiles == 0 ? "NOT PACKED" : "packed");
        for (const PageSpec& p : f.pages)
        {
            const bool read     = p.layoutStem[0] != '\0';
            const std::size_t n = filesFor(p.layoutStem, p.tier);
            if (read && n == 0)
                ++missing;
            // A page family ships a frame AND a body under one stem (unit EXP: 9 + 50 rows); the count is the
            // client's own multi-file load, so "1" for unit EXP would be a defect, not a detail.
            std::printf("RESULT-FORM:   %-10s  %-44s %s\n", pageName(p.kind), read ? p.layoutStem : "(stem unread)",
                        read ? (n == 0 ? "NOT PACKED" : (n == 1 ? "packed (1 file)" : "packed (frame+body)")) : "-");
        }
    }
    std::printf("RESULT-FORM: missing=%d\n", missing);
    std::fflush(stdout);
    return missing;
}

int runPageProbe(ax::Node* owner, const char* formKey)
{
    // Process-lifetime, deliberately LEAKED: a static dtor runs after the director's, so ~UiSlotHost / ~Page would
    // removeFromParent() through freed nodes. The probe exits right after, and the process reclaims them.
    static UiSlotHost& host = *new UiSlotHost(owner);
    static Flow& flow       = *new Flow();
    if (formKey != nullptr && formKey[0] != '\0')
        flow.setForm(formKey);
    Model& m = flow.model();
    m.reset();
    // `PROBE_REPLY=<body>` parses a REAL mission-end body instead of the fixture. The parse is the acceptance test:
    // every number below is the reply's, not ours (`design/battle_results/mission_end.md`).
    if (const char* path = std::getenv("PROBE_REPLY"))
    {
        const std::string body = ax::FileUtils::getInstance()->getStringFromFile(path);
        const ReplyStats st    = parseReply(body, m);
        std::printf("RESULT-REPLY: body=%s envelope=%d tokens=%d unitRows=%d itemLines=%d firstClear=%d rankUp=%d\n",
                    path, st.hasEnvelope ? 1 : 0, st.tokens, st.unitRows, st.itemLines, st.hasFirstClear ? 1 : 0,
                    st.hasRankUp ? 1 : 0);
        std::printf(
            "RESULT-REPLY: gil=%lld userExp=%lld unitExpLines=%d credited=%d limitChanged=%d trust=%d "
            "items=%zu\n",
            m.gil(), m.userExp(), m.payoutUnitExp(), m.partyExpCredited(), m.limitChangedCount(), m.totalTrust(),
            m.items().size());
        for (const Payout* it : m.items())
            std::printf("RESULT-REPLY:   item %d x%d '%s' sub=%d\n", it->id, it->count, it->name.c_str(), it->sub);
        for (const UnitGain& g : m.unitGains())
            std::printf("RESULT-REPLY:   unit %-14d lv %d->%d credited=%d lb %d->%d\n", g.unitId, g.levelBefore,
                        g.levelAfter, g.exp, g.limitBefore, g.limitAfter);
    }
    if (std::getenv("PROBE_REPLY") == nullptr)
    {
        // The fixture path only: with a real body the parse above IS the model (`mission_end.md` §4).
        m.setGil(1234);
        m.setUserExp(56);
        m.addPayout(Kind::Item, 201000800, 2, 0, "Intangir Scale");
        m.addPayout(Kind::Unit, 401011000, 1, 0, "Intangir", false);
    }
    // The party fallback: the SAVE's deck order (`resolveParty` -- the same call the battle makes). Reading
    // `UserUnitInfo` in file order put the roster's first rows on the cards instead of the deck's.
    {
        std::string source;
        const std::vector<PartySlot> slots = resolveParty(5, -1, &source);
        std::vector<long long> party;
        for (const PartySlot& slot : slots)
            if (slot.instanceId != 0)
                party.push_back(slot.instanceId);
        if (party.empty())
            for (const auto& [instance, row] : playerState().listRows.at("UserUnitInfo"))
            {
                party.push_back(instance);
                if (party.size() == 6)
                    break;
            }
        m.setPartyInstances(std::move(party));
        std::printf("RESULT-PAGE: party %zu instance(s) <- %s\n", m.partyInstances().size(), source.c_str());
    }
    // FIXTURE: the unit-EXP page draws one card per deck slot, and its gate is the EXP the battle credited -- with no
    // reply there are no rows, so seed two from the save just picked. The log says so; nothing here is served data.
    if (std::getenv("PROBE_REPLY") == nullptr)
    {
        for (std::size_t i = 0; i < m.partyInstances().size() && i < 2; ++i)
        {
            const long long inst = m.partyInstances()[i];
            long long master     = 0;
            if (const auto* row = playerState().unitRowByInstance(inst))
                if (const auto it = row->find("unitId"); it != row->end())
                    master = std::atoll(it->second.c_str());
            const UnitView v = unitView(static_cast<int>(master), inst);
            if (!v.found)
                continue;
            // One level by default (the need for `lv + 1` crosses it once); a flat 1000 restarts the effect at
            // every crossing. `PROBE_RESULT_EXP=<n>` overrides for a multi-level run.
            const int oneLevel = needUnitExpByUnitId(v.id, v.inst.lv + 1);
            UnitGain g;
            g.instanceId  = inst;
            g.unitId      = v.id;
            g.exp         = std::getenv("PROBE_RESULT_EXP") != nullptr ? std::atoi(std::getenv("PROBE_RESULT_EXP"))
                                                                       : (oneLevel > 0 ? oneLevel : 1);
            g.levelBefore = v.inst.lv;
            // Both units level, and the AFTER values come from the recovered level curve at `lv + 1` (`unitStatAt`,
            // the source `unitTotalStat` reads) -- not invented numbers. `hasStats` fires the card's arrow gate.
            g.levelAfter = v.inst.lv + (oneLevel > 0 && v.inst.lv < v.master.maxLv ? 1 : 0);
            if (g.levelAfter > g.levelBefore)
            {
                UnitView after = v;
                after.inst.lv  = g.levelAfter;
                for (int k = 0; k < 6; ++k)
                    g.stats[k] = unitTotalStat(after, k);
                g.hasStats = true;
            }
            g.limitAfter = v.inst.lbLv;
            m.addUnitGain(g);
        }
        std::printf("RESULT-PAGE: FIXTURE unit gains=%zu (no PROBE_REPLY: card rows are seeded, not served)\n",
                    m.unitGains().size());
    }
    m.setMission(8991101, 0, false, true);
    // THE WRITE: one report through the Local Authority (state/). Gated inside on a real reply and a slot dir, so
    // the fixture path prints why it wrote nothing instead of writing a screen test into a save.
    persistResult(m);
    // The objectives: a real reply fills them from `qdhWF7z9`; without one, seed the mission's own rows so the
    // report-out page can be built, and light whatever `PROBE_CHALLENGE_ACHIEVED` lists.
    if (m.challenges().empty())
    {
        const char* got = std::getenv("PROBE_CHALLENGE_ACHIEVED");
        addChallenges(m.missionId(), got != nullptr ? got : "", m);
        std::printf("RESULT-PAGE: objectives %zu row(s), achieved list '%s'\n", m.challenges().size(),
                    got != nullptr ? got : "");
    }
    if (const char* n = std::getenv("PROBE_MISSION_NAME"))
        m.setMissionName(n);
    else if (m.missionName().empty())
        m.setMissionName(missionNameFromText(8991101));  // same lookup the hand-over uses
    Page* page = flow.start();
    if (page == nullptr)
    {
        std::printf("RESULT-PAGE: form %s declares no page\n", flow.form().key);
        return 0;
    }
    // `PROBE_START_PAGE=<page>` skips the sequence to one page (the gates still decide whether it exists), so a page
    // past the unit-EXP gate can be built headless without a reply that credits EXP.
    if (const char* want = std::getenv("PROBE_START_PAGE"))
    {
        for (int guard = 0; guard < 8 && std::string(flow.currentPageName()) != want; ++guard)
        {
            Page* next = flow.advance();
            if (next == nullptr)
            {
                std::printf("RESULT-PAGE: no page '%s' in form %s (the sequence ended)\n", want, flow.form().key);
                return 0;
            }
            page = next;
        }
        std::printf("RESULT-PAGE: start page '%s' (%zu objectives)\n", flow.currentPageName(),
                    flow.model().challenges().size());
    }
    // Next on EVERY page: the client's `changeNextScene` advances the form's list. Each page is wired as it is built;
    // page two was left with a null action and the sequence stalled there (found in a live run).
    s_advancePage = [&flow, &host, owner] {
        // The same fade the live path uses (`result::swapWithFade`), so the probe shows what the game shows.
        swapWithFade(owner, [&flow, &host, owner] {
            Page* next = flow.advance();
            if (next == nullptr)
            {
                // The form has no page after this one: `exitResult`. Route it through the live exit, so a human
                // run of this probe returns to the caller (or the noisy nexus fallback when none was recorded).
                std::printf("RESULT-PAGE: no page after this one -- running the exit (exitResult)\n");
                if (auto* scene = dynamic_cast<MainScene*>(owner))
                    scene->endResultSequence();
                return;
            }
            wireAdvance(next);
            next->build(host);
            // The unit-EXP page's tap is its skip (`touchEnded` 0x245377c); this fires it on the built page so
            // the page machine's 1->2->3->4 path is provable headlessly.
            if (std::getenv("PROBE_SKIP_UNITEXP") != nullptr)
            {
                next->pressNext();         // the state-1 tap: skip
                next->scheduleNext(0.5f);  // the state-2 tap: leave
            }
            std::printf("RESULT-PAGE: advanced to '%s' (%d rows)\n", flow.currentPageName(), next->rowsBuilt());
        });
    };
    wireAdvance(page);
    page->build(host);
    if (const char* t = std::getenv("PROBE_TAP"))
    {
        const std::string s(t);
        const auto comma       = s.find(',');
        const float x          = std::strtof(s.substr(0, comma).c_str(), nullptr);
        const float y          = std::strtof(s.substr(comma + 1).c_str(), nullptr);
        const std::string took = page->tapAt(x, y);
        std::printf("RESULT-PAGE: PROBE_TAP (%.0f,%.0f) -> %s\n", x, y, took.empty() ? "(nothing)" : took.c_str());
    }
    if (std::getenv("PROBE_TAP_NEXT") != nullptr)
    {
        std::printf("RESULT-PAGE: PROBE_TAP_NEXT -- pressing Next\n");
        page->pressNext();
    }
    // The second tap, at a delay: the live page's skip-then-leave pair (`touchEnded`'s two states).
    if (const char* at = std::getenv("PROBE_NEXT_AT"))
        page->scheduleNext(std::strtof(at, nullptr));
    // The art half of the page: a row whose image is an ATLAS FRAME draws nothing until the atlas is registered, so
    // the frames the layout names are asked for by name -- a mechanical check, not a judgement of the render.
    auto* cache = ax::SpriteFrameCache::getInstance();
    for (const char* frame : {"abilitybg.png", "quest_num_repeatcount.png", "quest_effect_ranking_num_1.png",
                              "commonR_btnM_bg-blue-off.png"})
        std::printf("RESULT-PAGE: frame %-36s %s\n", frame,
                    cache->getSpriteFrameByName(frame) ? "in cache" : "MISSING");
    std::printf("RESULT-PAGE: form=%s page=%s rows %d/%d\n", flow.form().key, flow.currentPageName(), page->rowsBuilt(),
                page->rowsAsked());
    std::fflush(stdout);
    return page->rowsBuilt();
}
}  // namespace result
