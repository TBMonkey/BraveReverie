#include "results/BattleResultFlow.h"

#include <cstdio>

#include "results/BattleResultPage.h"

namespace result
{
Flow::Flow() : _form(&defaultForm())
{
    _model.reset();
}

Flow::~Flow() = default;

void Flow::setForm(const std::string& key)
{
    const Form* f = find(key);
    if (f == nullptr)
    {
        std::printf("RESULT: unknown form '%s' -- keeping '%s'\n", key.c_str(), _form->key);
        return;
    }
    _form        = f;
    _cursor      = 0;
    _currentName = "(none)";
}

bool Flow::needsUnitExp() const
{
    // `ResultUnitExpScene::updateEvent` 0x245324c: `+0x6f0 || +0x728 || +0x72c > 0` -- Σ credited EXP, a count of
    // moved limit gauges, a trust delta. All zero = nothing to show, which is what makes the page self-skip.
    return _model.partyExpCredited() > 0 || _model.limitChangedCount() > 0 || _model.totalTrust() > 0;
}

bool Flow::needsChallenge() const
{
    for (const Challenge& c : _model.challenges())
    {
        if (!c.achievedBefore)
            return true;
    }
    return false;
}

Page* Flow::start()
{
    _page = startOwned();
    return _page.get();
}

std::unique_ptr<Page> Flow::startOwned()
{
    _cursor = 0;
    if (_form->pages.empty())
    {
        _currentName = "(none)";
        return nullptr;
    }
    auto page    = std::make_unique<Page>(_model, *_form, _form->pages.front().kind);
    _currentName = page->debugName();
    return page;
}

Page* Flow::advance()
{
    if (!_page)
        return nullptr;
    _page.reset();
    _page = advanceOwned();
    return _page.get();
}

std::unique_ptr<Page> Flow::advanceOwned()
{
    for (++_cursor; _cursor < _form->pages.size(); ++_cursor)
    {
        const PageKind kind = _form->pages[_cursor].kind;
        if (kind == PageKind::UnitExp && !needsUnitExp())
        {
            std::printf("RESULT: unit-EXP skipped -- credited %d, limit changed %d, trust %d (`flow.md` §4)\n",
                        _model.partyExpCredited(), _model.limitChangedCount(), _model.totalTrust());
            continue;
        }
        if (kind == PageKind::Challenge && !needsChallenge())
        {
            std::printf("RESULT: challenge page skipped -- no un-earned objective (`checkChallengeAvailable`)\n");
            continue;
        }
        auto page    = std::make_unique<Page>(_model, *_form, kind);
        _currentName = page->debugName();
        return page;
    }
    _currentName = "(none)";
    std::printf("RESULT: sequence complete (%s) -- the exit\n", _form->key);
    return nullptr;
}

const char* Flow::currentPageName() const
{
    return _currentName.c_str();
}
}  // namespace result