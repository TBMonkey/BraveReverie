// TickerFeed -- the hand-authored ticker message feed for the rack's chrome singleton.
//
// The client's ticker reads server tables (`TickerLogInfoList` / `TickerDefineMessageMst`), neither of which
// exists in the dump. Ours is authored at `host/ticker_messages.tsv`: one message per line, `type<TAB>text`,
// type 1 = log line, type 2 = news line (shows the news glyph); `#` comments and the `type<TAB>text` header skip.
#pragma once

#include "core/UiChrome.h"

#include <cstddef>
#include <vector>

// Read host/ticker_messages.tsv through the content provider; an absent file emits content.missing and returns
// no entries (the ticker stays hidden).
std::vector<UiTickerEntry> loadTickerMessages();

// Install the Home ticker feed with the client's F_DEFINE_MST timing; returns the message count (0 clears it).
std::size_t installHomeTicker(UiChrome& chrome, float displaySeconds, float flowSpeedCoefficient);
