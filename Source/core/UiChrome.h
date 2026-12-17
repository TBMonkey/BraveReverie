// UiChrome -- the client's UIHeader / UIFooter / UITicker singletons on the rack.
// Slots 104 (header + ticker), 106 (footer), 185 (status bar) persist across screen changes; the bars slide
// by their own offsets (header 170, footer 112+142=254) while the work band changes. Header/footer slide
// durations are half of GameUtils::getSlideTime (0.002 s/px, linear); see docs/design/runtime/README.md §7.
#pragma once

#include "axmol/axmol.h"

#include <string>
#include <vector>

class UiScene;
class UiSlotHost;

// One ticker queue entry: type 1 = log line, type 2 = news line (shows the news glyph).
struct UiTickerEntry
{
    int type = 1;
    std::string text;
};

class UiChrome
{
public:
    static constexpr int kHeaderSlot      = 104;
    static constexpr int kFooterSlot      = 106;
    static constexpr int kStatusBarSlot   = 185;
    static constexpr float kHeaderTravel  = 170.0f;
    static constexpr float kFooterTravel  = 254.0f;
    static constexpr float kSlideSecPerPx = 0.002f;
    static constexpr float kSlideHalf     = 0.5f;

    explicit UiChrome(UiSlotHost& host);
    ~UiChrome();

    UiScene* ensureHeader();
    UiScene* ensureFooter();
    void setHeader(UiScene* header);
    void setFooter(UiScene* footer);
    void clearHeader();
    void clearFooter();
    UiScene* header() const { return _header.get(); }
    UiScene* footer() const { return _footer.get(); }
    bool existsHeader() const;
    bool existsFooter() const;

    void slideInHeader(float speed = -1.0f);
    void slideOutHeader(float speed = -1.0f);
    void slideInFooter(float speed = -1.0f);
    void slideOutFooter(float speed = -1.0f);
    void slideInstantOutFooter();
    bool headerHidden() const { return _headerHidden; }
    bool footerHidden() const { return _footerHidden; }
    float headerOffset() const { return _headerOffset; }
    float footerOffset() const { return _footerOffset; }

    void setHeaderSectionLine(bool visible);
    void setFooterSectionLine(bool visible);

    // Ticker singleton (layer 104). Its log text comes from the caller; no server log list is wired here yet.
    void ensureTicker();
    void clearTicker();
    void setTickerVisible(bool visible);
    void setTickerInvisibleInfo();
    void setTickerType(int type);
    int tickerType() const { return _tickerType; }
    // Timing from F_DEFINE_MST keys TICKER_LOG_DISP_TIME / TICKER_LOG_FLOW_SPEED_COEFFICIENT (seconds, s/px).
    void setTickerTiming(float displaySeconds, float speedCoefficient);
    void setTickerEntries(const std::vector<UiTickerEntry>& entries);
    void setTickerMessage(const std::string& text);
    void setTickerMessages(const std::vector<std::string>& messages);
    bool hasTicker() const { return _tickerLayout; }
    // Background/ticker visibility; setTickerInvisibleInfo hides only the info nodes (label/news).
    bool tickerVisible() const { return _tickerVisible; }
    bool tickerActionFinished() const;
    bool tickerInfoVisible() const;
    const std::string& tickerText() const { return _tickerText; }
    void onSceneChange();
    void onSlotCleared(int id);
    void update(float dt);

private:
    void startHeaderSlide(float from, float to, float duration);
    void startFooterSlide(float from, float to, float duration);
    void finishFooterSlideOut();
    float slideDuration(float distance, float speed) const;
    void applyHeaderOffset();
    void applyFooterOffset();
    void advanceTicker(float dt);
    void startTickerScroll();

    UiSlotHost& _host;
    ax::RefPtr<UiScene> _header;
    ax::RefPtr<UiScene> _footer;
    bool _headerHidden    = false;
    bool _footerHidden    = false;
    bool _headerAnim      = false;
    bool _footerAnim      = false;
    float _headerOffset   = 0.0f;
    float _footerOffset   = 0.0f;
    float _headerFrom     = 0.0f;
    float _headerTo       = 0.0f;
    float _footerFrom     = 0.0f;
    float _footerTo       = 0.0f;
    float _headerElapsed  = 0.0f;
    float _footerElapsed  = 0.0f;
    float _headerDuration = 0.0f;
    float _footerDuration = 0.0f;
    ax::RefPtr<ax::Sprite> _headerLine;
    ax::RefPtr<ax::Sprite> _footerLine;

    bool _tickerLayout      = false;
    bool _tickerVisible     = false;
    bool _tickerActive      = false;
    bool _tickerAtTarget    = false;
    int _tickerType         = 1;
    float _tickerX          = 0.0f;
    float _tickerDisplaySec = 2.8f;
    float _tickerFlowCoeff  = 0.01f;
    int _tickerPhase        = 0;  // 1 enter, 2 hold, 3 exit, 4 done
    float _tickerPhaseT     = 0.0f;
    float _tickerEnterFrom  = 0.0f;
    float _tickerEnterTo    = 0.0f;
    float _tickerEnterDur   = 0.0f;
    float _tickerExitTo     = 0.0f;
    float _tickerExitDur    = 0.0f;
    std::string _tickerText;
    std::vector<UiTickerEntry> _tickerQueue;
    std::size_t _tickerIndex = 0;
    ax::RefPtr<ax::Sprite> _tickerUnder;
    ax::RefPtr<ax::Sprite> _tickerFrame;
    ax::RefPtr<ax::Sprite> _tickerNews;
    ax::RefPtr<ax::Label> _tickerLabel;
};
