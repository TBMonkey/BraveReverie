// BattleResultReply -- the mission-end body -> `result::Model`, in the client's own token names.
//
// The wire is a JSON envelope with 19 top-level keys; the result tokens all sit in the FIRST object of `09HRWXDf`
// (design/battle_results/mission_end.md). This reader is deliberately narrow: one flat object, no schema, no
// layout. A token the client's `MissionResultResponse::readParam` 0x1978fb0 handles but this does not is REPORTED,
// so the gap is visible rather than silent.
#pragma once

#include <string>

#include "results/BattleResultModel.h"

namespace result
{
/** What the parse recognised, so a caller can tell "empty reply" from "unread token". */
struct ReplyStats
{
    int tokens         = 0;      // non-empty token values seen in `09HRWXDf`
    int unitRows       = 0;      // `Qic38SuC` rows parsed
    int itemLines      = 0;      // `xF9Sr1a6` DROP lines parsed
    int rewardLines    = 0;      // `Ym8F0ndw` REWARD lines parsed -- a separate accumulator, never the loot list
    int challengeRows  = 0;      // `qdhWF7z9` achieved ids matched to the mission's `challenge_index` rows
    bool hasFirstClear = false;  // `p1K5NecV` non-empty
    bool hasRankUp     = false;  // `GfQmi4h5` non-empty
    bool hasEnvelope   = false;  // the body looked like the reply envelope at all
};

/** The LOCALISED mission name: `MST_MISSION_NAME_<id>` in `text_decoded/F_TEXT_MISSION`. The MST row's own name
 *  column is the base/JP one, so it is not a fallback a caller should reach for. Empty when the key is absent. */
std::string missionNameFromText(int missionId);

/** The item's localised name: `MST_ITEM_NAME_<id>` in `text_decoded/F_TEXT_ITEM_NAME`. Empty when absent. */
std::string itemNameFromText(int itemId);

/** The mission's objectives, one row per `challenge_index.tsv` line, `achievedNow` = the id is in the reply's
 *  `qdhWF7z9` list (`isChallengeJustCompleted`). `model` must already carry the mission id. */
void addChallenges(int missionId, const std::string& achievedIds, Model& model);

/** Parses a whole mission-end reply body into `model` (which is NOT reset: the caller owns that). */
ReplyStats parseReply(const std::string& body, Model& model);
}  // namespace result