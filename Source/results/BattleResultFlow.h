// BattleResultFlow -- the result sequence's controller: one model, one form, the page list, the two gates.
//
// The client's chain is fixed (`flow.md` §4) with two exceptions, and both live here rather than in a page:
// the unit-EXP page self-skips when nothing was gained, and the challenge page is skipped unless an un-earned
// objective exists. Everything else a form varies -- layouts, rows, page list -- never these two rules.
#pragma once

#include "results/BattleResultForm.h"
#include "results/BattleResultModel.h"

#include <string>

namespace result
{
class Page;

class Flow
{
public:
    Flow();

    /** A form by key; unknown keys are REPORTED and leave the default in place. */
    void setForm(const std::string& key);
    const Form& form() const { return *_form; }

    Model& model() { return _model; }
    const Model& model() const { return _model; }

    /** The client's skip rule for the unit-EXP page: any of EXP, limit EXP or trust above zero (`flow.md` §4). */
    bool needsUnitExp() const;

    /** The client's gate for the challenge page: a row exists that was not already achieved
     * (`checkChallengeAvailable`). */
    bool needsChallenge() const;

    /** Build the first page of the form's list. Null when the form declares none. */
    Page* start();

    /** The next page in the form's list, honouring the two gates. Null ends the sequence (the exit). */
    Page* advance();

    const char* currentPageName() const;

private:
    const Form* _form = nullptr;
    Model _model;
    Page* _page         = nullptr;
    std::size_t _cursor = 0;
};
}  // namespace result