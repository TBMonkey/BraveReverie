// HomeScene.h -- the host's HomeScene (client scene id 100) and the shared footer it composes.
//
// See HomeScene.cpp for why this is its own module and why it is named after the client's class.
// The two accessors below are the whole cross-module surface: the router builds the screen
// (`makeHomeUi`) and the title's play-advance chain asks it for the header's label set
// (`headerPlayerTexts`). Everything else -- `thousandsSep` and the ten layout bindings -- stays private
// to the module, because a binding is not a thing another file should be able to reach around us.

#pragma once

#include "UiScene.h"

#include <map>
#include <string>

class UiSlotHost;

/** Build the home hub into the rack (main page slot 3; shared header/footer on UiChrome). */
UiScene* makeHomeUi(UiSlotHost& host);

/** The vortex tile's touch-target name (the row is an empty anchor; the hit box and press sprite are code). */
extern const char* const kHomeVortexTileHit;

/** The header's player line (name / rank / NRG) as key -> text, for `headerPlayerTexts()`. */
std::map<std::string, std::string> headerPlayerTexts();
