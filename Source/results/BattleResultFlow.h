// BattleResultFlow -- the result sequence's controller: one model, one form, the page list, the two gates.
//
// The client's chain is fixed, with two exceptions, and both live here rather than in a page:
// the unit-EXP page self-skips when nothing was gained, and the challenge page is skipped unless an un-earned
// objective exists. Everything else a form varies -- layouts, rows, page list -- never these two rules.
#pragma once

#include "results/BattleResultForm.h"
#include "results/BattleResultModel.h"

#include <memory>
#include <string>

namespace result
{
class Page;

class Flow
{
public:
    Flow();
    ~Flow();

    /** A form by key; unknown keys are REPORTED and leave the default in place. */
    void setForm(const std::string& key);
    const Form& form() const { return *_form; }

    Model& model() { return _model; }
    const Model& model() const { return _model; }

    /** The client's skip rule for the unit-EXP page: any of EXP, limit EXP or trust above zero. */
    bool needsUnitExp() const;

    /** The client's gate for the challenge page: a row exists that was not already achieved
     * (`checkChallengeAvailable`). */
    bool needsChallenge() const;

    /** Build the first page of the form's list. Null when the form declares none. */
    Page* start();

    /** The next page in the form's list, honouring the two gates. Null ends the sequence (the exit). */
    Page* advance();

    /** Owned variants for the live router path: previous pages stay alive until the router tears them down. */
    std::unique_ptr<Page> startOwned();
    std::unique_ptr<Page> advanceOwned();

    const char* currentPageName() const;

private:
    const Form* _form = nullptr;
    Model _model;
    std::unique_ptr<Page> _page;  // probe-owned current page; null on the router-owned live path
    std::string _currentName = "(none)";
    std::size_t _cursor      = 0;
};
}  // namespace result