#include "TickerFeed.h"

#include "core/Log.h"
#include "res/ResourceProvider.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

namespace
{
constexpr const char* kTickerPath = "host/ticker_messages.tsv";

int parseType(const std::string& raw)
{
    if (raw.empty())
        return 0;
    char* end    = nullptr;
    const long v = std::strtol(raw.c_str(), &end, 10);
    if (end == raw.c_str() || *end != '\0')
        return 0;
    return v == 1 || v == 2 ? static_cast<int>(v) : 0;
}
}  // namespace

std::vector<UiTickerEntry> loadTickerMessages()
{
    std::vector<UiTickerEntry> out;
    std::ifstream in(res::path(kTickerPath));
    if (!in)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   "TICKER: host/ticker_messages.tsv missing; the ticker stays hidden",
                   {{"logical", kTickerPath}, {"kind", "ticker"}});
        return out;
    }
    std::string line;
    int row = 0;
    while (std::getline(in, line))
    {
        ++row;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty() || line[0] == '#')
            continue;
        const auto tab = line.find('\t');
        if (tab == std::string::npos)
        {
            printf("TICKER: row %d has no tab; skipped\n", row);
            continue;
        }
        const std::string typeRaw = line.substr(0, tab);
        const std::string text    = line.substr(tab + 1);
        if (typeRaw == "type" && text == "text")
            continue;
        const int type = parseType(typeRaw);
        if (type == 0 || text.empty())
        {
            printf("TICKER: row %d malformed (type='%s', text=%zu bytes); skipped\n", row, typeRaw.c_str(),
                   text.size());
            continue;
        }
        out.push_back(UiTickerEntry{type, text});
    }
    printf("TICKER: parsed %zu hand-authored message(s) from %s\n", out.size(), kTickerPath);
    return out;
}

std::size_t installHomeTicker(UiChrome& chrome, float displaySeconds, float flowSpeedCoefficient)
{
    chrome.setTickerTiming(displaySeconds, flowSpeedCoefficient);
    std::vector<UiTickerEntry> messages = loadTickerMessages();
    if (messages.empty())
    {
        chrome.clearTicker();
        return 0;
    }
    const std::size_t count = messages.size();
    chrome.setTickerEntries(messages);
    return count;
}
