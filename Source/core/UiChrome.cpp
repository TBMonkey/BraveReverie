#include "core/UiChrome.h"

#include "ClientText.h"
#include "Resolution.h"
#include "SharedChrome.h"
#include "core/Log.h"
#include "core/UiPlacement.h"  // layout:: placement helpers (the single y-flip boundary)
#include "core/UiScene.h"
#include "core/UiSlotHost.h"
#include "res/ResourceProvider.h"

#include <algorithm>
#include <cmath>

UiChrome::UiChrome(UiSlotHost& host) : _host(host) {}
UiChrome::~UiChrome() = default;

// ---- header / footer ---------------------------------------------------------------------------------

UiScene* UiChrome::ensureHeader()
{
    if (_header == nullptr)
    {
        _header = ax::RefPtr<UiScene>(makeHeaderUi("CHROME_HEADER"));
        if (_header != nullptr)
        {
            _host.slot(kHeaderSlot)->addChild(_header.get());
            applyHeaderOffset();
        }
    }
    if (_header != nullptr)
        refreshSharedTopBar(*_header);
    if (_headerLine != nullptr)
    {
        _headerLine->removeFromParent();
        _headerLine = nullptr;
    }
    return _header.get();
}

UiScene* UiChrome::ensureFooter()
{
    if (_footer == nullptr)
    {
        _footer = ax::RefPtr<UiScene>(makeSharedFooter("CHROME_FOOTER"));
        if (_footer != nullptr)
        {
            _host.slot(kFooterSlot)->addChild(_footer.get());
            applyFooterOffset();
            _host.setActive(kFooterSlot, !_footerHidden);
        }
    }
    if (_footerLine != nullptr)
    {
        _footerLine->removeFromParent();
        _footerLine = nullptr;
    }
    return _footer.get();
}

void UiChrome::setHeader(UiScene* header)
{
    if (header == _header.get())
        return;
    if (_header != nullptr && _header->getParent() != nullptr)
        _header->removeFromParent();
    _header = ax::RefPtr<UiScene>(header);
    if (_header != nullptr)
    {
        _host.slot(kHeaderSlot)->addChild(_header.get());
        applyHeaderOffset();
    }
}

void UiChrome::setFooter(UiScene* footer)
{
    if (footer == _footer.get())
        return;
    if (_footer != nullptr && _footer->getParent() != nullptr)
        _footer->removeFromParent();
    _footer = ax::RefPtr<UiScene>(footer);
    if (_footer != nullptr)
    {
        _host.slot(kFooterSlot)->addChild(_footer.get());
        applyFooterOffset();
        _host.setActive(kFooterSlot, !_footerHidden);
    }
}

void UiChrome::clearHeader()
{
    if (_header != nullptr && _header->getParent() != nullptr)
        _header->removeFromParent();
    _header       = nullptr;
    _headerHidden = false;
    _headerAnim   = false;
    _headerOffset = 0.0f;
    _host.setSlotOffset(kHeaderSlot, ax::Vec2{0.0f, 0.0f});
    if (_headerLine != nullptr)
    {
        _headerLine->removeFromParent();
        _headerLine = nullptr;
    }
}

void UiChrome::clearFooter()
{
    if (_footer != nullptr && _footer->getParent() != nullptr)
        _footer->removeFromParent();
    _footer       = nullptr;
    _footerHidden = false;
    _footerAnim   = false;
    _footerOffset = 0.0f;
    _host.setSlotOffset(kFooterSlot, ax::Vec2{0.0f, 0.0f});
    _host.setActive(kFooterSlot, true);
    if (_footerLine != nullptr)
    {
        _footerLine->removeFromParent();
        _footerLine = nullptr;
    }
}

bool UiChrome::existsHeader() const
{
    const ax::Node* slot = _host.peek(kHeaderSlot);
    return slot != nullptr && slot->getChildrenCount() > 0;
}

bool UiChrome::existsFooter() const
{
    const ax::Node* slot = _host.peek(kFooterSlot);
    return slot != nullptr && slot->getChildrenCount() > 0;
}

float UiChrome::slideDuration(float distance, float speed) const
{
    if (speed >= 0.0f)
        return speed;
    return std::fabs(distance) * kSlideSecPerPx * kSlideHalf;
}

void UiChrome::applyHeaderOffset()
{
    _host.setSlotOffset(kHeaderSlot, ax::Vec2{0.0f, _headerOffset});
}

void UiChrome::applyFooterOffset()
{
    _host.setSlotOffset(kFooterSlot, ax::Vec2{0.0f, _footerOffset});
}

void UiChrome::startHeaderSlide(float from, float to, float duration)
{
    if (!_host.slideEnabled(kHeaderSlot))
        return;
    _headerFrom     = from;
    _headerTo       = to;
    _headerDuration = duration;
    _headerElapsed  = 0.0f;
    _headerOffset   = from;
    applyHeaderOffset();
    if (duration <= 0.0f)
    {
        _headerOffset = to;
        applyHeaderOffset();
        _headerAnim = false;
        return;
    }
    _headerAnim = true;
}

void UiChrome::startFooterSlide(float from, float to, float duration)
{
    if (!_host.slideEnabled(kFooterSlot))
        return;
    _footerFrom     = from;
    _footerTo       = to;
    _footerDuration = duration;
    _footerElapsed  = 0.0f;
    _footerOffset   = from;
    applyFooterOffset();
    if (duration <= 0.0f)
    {
        _footerOffset = to;
        applyFooterOffset();
        _footerAnim = false;
        return;
    }
    _footerAnim = true;
}

void UiChrome::slideInHeader(float speed)
{
    if (!existsHeader() || !_headerHidden)
        return;
    _headerHidden = false;
    _host.setVisible(kHeaderSlot, true);
    startHeaderSlide(kHeaderTravel, 0.0f, slideDuration(kHeaderTravel, speed));
    if (_headerLine != nullptr)
    {
        _headerLine->removeFromParent();
        _headerLine = nullptr;
    }
}

void UiChrome::slideOutHeader(float speed)
{
    if (!existsHeader() || _headerHidden)
        return;
    _headerHidden = true;
    startHeaderSlide(0.0f, kHeaderTravel, slideDuration(kHeaderTravel, speed));
}

void UiChrome::slideInFooter(float speed)
{
    if (!existsFooter())
        return;
    _footerHidden = false;
    _host.setActive(kFooterSlot, true);
    _host.setVisible(kFooterSlot, true);
    if (_footer != nullptr)
        _footer->setInputEnabled(true);
    const float dist = std::fabs(0.0f - _footerOffset);
    startFooterSlide(_footerOffset, 0.0f, slideDuration(dist, speed));
    if (_footerLine != nullptr)
    {
        _footerLine->removeFromParent();
        _footerLine = nullptr;
    }
}

void UiChrome::slideOutFooter(float speed)
{
    if (!existsFooter() || _footerHidden)
        return;
    _footerHidden    = true;
    const float dist = std::fabs(kFooterTravel + _footerOffset);
    startFooterSlide(_footerOffset, -kFooterTravel, slideDuration(dist, speed));
    finishFooterSlideOut();
}

void UiChrome::finishFooterSlideOut()
{
    if (!_footerAnim && _footerHidden && _footerOffset <= -kFooterTravel)
    {
        _host.setActive(kFooterSlot, false);
        if (_footer != nullptr)
            _footer->setInputEnabled(false);
    }
}

void UiChrome::slideInstantOutFooter()
{
    if (!existsFooter())
        return;
    _footerHidden = true;
    _footerAnim   = false;
    _footerOffset = -kFooterTravel;
    applyFooterOffset();
    _host.setActive(kFooterSlot, false);
    if (_footer != nullptr)
        _footer->setInputEnabled(false);
}

// ---- section lines ------------------------------------------------------------------------------------

static ax::Sprite* makeChromeLine()
{
    ensureChromeAtlases();
    return ax::Sprite::createWithSpriteFrameName("header_DecoFrame.png");
}

void UiChrome::setHeaderSectionLine(bool visible)
{
    if (!visible)
    {
        if (_headerLine != nullptr)
        {
            _headerLine->removeFromParent();
            _headerLine = nullptr;
        }
        return;
    }
    if (_headerLine == nullptr)
    {
        _headerLine = ax::RefPtr<ax::Sprite>(makeChromeLine());
        if (_headerLine == nullptr)
        {
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       "CHROME: header section line frame header_DecoFrame.png UNRESOLVED",
                       {{"logical", "header_DecoFrame.png"}, {"kind", "sprite_frame"}});
            return;
        }
        const ax::Size fs = _headerLine->getContentSize();
        _headerLine->setScale(probeResW() / std::max(1.0f, fs.width), 34.0f / std::max(1.0f, fs.height));
        // The line's design box is the full width x 34 at the screen TOP: layout top-left (0,0), bottom-left
        // anchor -- the old scene-space y-up position was the same box against the screen bottom.
        layout::placeNode(_headerLine.get(), layout::LayoutFrame::root(probeResH()), {0.0f, 0.0f}, {probeResW(), 34.0f},
                          {0.0f, 0.0f});
        _host.slot(kHeaderSlot)->addChild(_headerLine.get(), 200);
    }
    _headerLine->setVisible(true);
}

void UiChrome::setFooterSectionLine(bool visible)
{
    if (!visible)
    {
        if (_footerLine != nullptr)
        {
            _footerLine->removeFromParent();
            _footerLine = nullptr;
        }
        return;
    }
    if (_footerLine == nullptr)
    {
        _footerLine = ax::RefPtr<ax::Sprite>(makeChromeLine());
        if (_footerLine == nullptr)
            return;
        const ax::Size fs = _footerLine->getContentSize();
        _footerLine->setScale(probeResW() / std::max(1.0f, fs.width), 34.0f / std::max(1.0f, fs.height));
        // Scene-space chrome: the line's top edge is 70 px above the screen bottom (y-up 36 + 34 drawn);
        // `fromScenePoint` is the single conversion boundary into layout space (top-left, y-down).
        const layout::LayoutFrame f = layout::LayoutFrame::root(probeResH());
        layout::placeNode(_footerLine.get(), f, layout::fromScenePoint({0.0f, 70.0f}, f), {probeResW(), 34.0f},
                          {0.0f, 0.0f});
        _footerLine->setFlippedX(true);
        _footerLine->setFlippedY(true);
        _host.slot(kFooterSlot)->addChild(_footerLine.get(), 255);
    }
    _footerLine->setVisible(true);
}

// ---- ticker ------------------------------------------------------------------------------------------

void UiChrome::ensureTicker()
{
    if (_tickerLayout)
        return;
    ensureChromeAtlases();
    ax::Node* layer = _host.slot(kHeaderSlot);
    _tickerUnder    = ax::RefPtr<ax::Sprite>(ax::Sprite::createWithSpriteFrameName("mypage_under_ticker.png"));
    if (_tickerUnder != nullptr)
    {
        _tickerUnder->setAnchorPoint({0.0f, 0.0f});
        _tickerUnder->setPosition({0.0f, -3.0f});
        layer->addChild(_tickerUnder.get(), 0);
    }
    _tickerFrame = ax::RefPtr<ax::Sprite>(ax::Sprite::createWithSpriteFrameName("mypage_center_frame_bottom.png"));
    if (_tickerFrame != nullptr)
    {
        _tickerFrame->setAnchorPoint({0.0f, 0.0f});
        const float h = _tickerUnder != nullptr ? _tickerUnder->getContentSize().height : 0.0f;
        _tickerFrame->setPosition({0.0f, h - 7.0f});
        layer->addChild(_tickerFrame.get(), 0);
    }
    _tickerNews = ax::RefPtr<ax::Sprite>(ax::Sprite::createWithSpriteFrameName("mypage_under_ticker_news.png"));
    if (_tickerNews != nullptr)
    {
        _tickerNews->setAnchorPoint({0.0f, 0.0f});
        _tickerNews->setPosition({0.0f, 12.0f});
        _tickerNews->setVisible(false);
        layer->addChild(_tickerNews.get(), 1);
    }
    _tickerLabel = ax::RefPtr<ax::Label>(ClientText::createLabel("", 12.0f, ax::Color32(255, 255, 255, 255)));
    if (_tickerLabel != nullptr)
    {
        _tickerLabel->setVisible(false);
        _tickerLabel->setPosition({probeResW(), 12.0f});
        layer->addChild(_tickerLabel.get(), 1);
    }
    _tickerX      = probeResW();
    _tickerLayout = true;
}

void UiChrome::clearTicker()
{
    if (_tickerUnder != nullptr)
        _tickerUnder->removeFromParent();
    if (_tickerFrame != nullptr)
        _tickerFrame->removeFromParent();
    if (_tickerNews != nullptr)
        _tickerNews->removeFromParent();
    if (_tickerLabel != nullptr)
        _tickerLabel->removeFromParent();
    _tickerUnder    = nullptr;
    _tickerFrame    = nullptr;
    _tickerNews     = nullptr;
    _tickerLabel    = nullptr;
    _tickerLayout   = false;
    _tickerVisible  = false;
    _tickerActive   = false;
    _tickerAtTarget = false;
    _tickerPhase    = 0;
    _tickerPhaseT   = 0.0f;
    _tickerQueue.clear();
    _tickerIndex = 0;
    _tickerText.clear();
}

void UiChrome::setTickerVisible(bool visible)
{
    ensureTicker();
    if (_tickerUnder != nullptr)
        _tickerUnder->setVisible(visible);
    if (_tickerFrame != nullptr)
        _tickerFrame->setVisible(visible);
    if (_tickerNews != nullptr)
        _tickerNews->setVisible(visible && _tickerType == 2);
    if (_tickerLabel != nullptr)
        _tickerLabel->setVisible(visible);
    _tickerVisible = visible;
}

void UiChrome::setTickerInvisibleInfo()
{
    if (_tickerNews != nullptr)
        _tickerNews->setVisible(false);
    if (_tickerLabel != nullptr)
    {
        _tickerLabel->setVisible(false);
        _tickerLabel->stopAllActions();
    }
    _tickerActive   = false;
    _tickerPhase    = 0;
    _tickerAtTarget = false;
}

void UiChrome::setTickerType(int type)
{
    _tickerType = type;
    if (_tickerLayout && _tickerNews != nullptr)
        _tickerNews->setVisible(_tickerVisible && type == 2);
}

void UiChrome::setTickerTiming(float displaySeconds, float speedCoefficient)
{
    _tickerDisplaySec = displaySeconds > 0.0f ? displaySeconds : 2.8f;       // TICKER_LOG_DISP_TIME
    _tickerFlowCoeff  = speedCoefficient > 0.0f ? speedCoefficient : 0.01f;  // flow coefficient
}

void UiChrome::startTickerScroll()
{
    if (_tickerLabel == nullptr)
        return;
    _tickerLabel->setString(_tickerText);
    _tickerLabel->setVisible(_tickerVisible);
    if (_tickerNews != nullptr)
        _tickerNews->setVisible(_tickerVisible && _tickerType == 2);
    const float labelW = _tickerLabel->getContentSize().width * _tickerLabel->getScaleX();
    const float newsW  = _tickerNews != nullptr ? _tickerNews->getContentSize().width : 0.0f;
    float enterTo      = 4.0f;           // type 1 enter x, 0x209c200
    float total        = labelW + 4.0f;  // type 1 exit total, 0x209c160
    if (_tickerType == 2)
    {
        enterTo = newsW + 8.0f;           // type 2 enter x, 0x209c088
        total   = newsW + labelW + 8.0f;  // type 2 exit total, 0x209c08c
    }
    _tickerEnterFrom     = probeResW();
    _tickerEnterTo       = enterTo;
    const float rawEnter = std::fabs(enterTo - _tickerEnterFrom) * kSlideSecPerPx * 0.125f;  // 0.125 0x209bfa8
    _tickerEnterDur      = std::max(0.001f, rawEnter);
    _tickerExitTo        = -total;
    _tickerExitDur       = std::max(0.001f, total * _tickerFlowCoeff);
    _tickerX             = _tickerEnterFrom;
    _tickerLabel->setPosition({_tickerX, 12.0f});
    _tickerPhase    = 1;
    _tickerPhaseT   = 0.0f;
    _tickerActive   = true;
    _tickerAtTarget = false;
}

void UiChrome::setTickerEntries(const std::vector<UiTickerEntry>& entries)
{
    ensureTicker();
    _tickerQueue.clear();
    for (const auto& e : entries)
        if (!e.text.empty())
            _tickerQueue.push_back(e);
    _tickerIndex = 0;
    _tickerText.clear();
    _tickerActive   = false;
    _tickerAtTarget = false;
    if (_tickerQueue.empty())
    {
        setTickerInvisibleInfo();
        setTickerVisible(false);
        return;
    }
    _tickerVisible = true;
    _tickerType    = _tickerQueue.front().type == 2 ? 2 : 1;
    _tickerText    = _tickerQueue.front().text;
    setTickerType(_tickerType);
    startTickerScroll();
}

void UiChrome::setTickerMessage(const std::string& text)
{
    if (text.empty())
    {
        setTickerEntries({});
        return;
    }
    setTickerEntries({UiTickerEntry{_tickerType, text}});
}

void UiChrome::setTickerMessages(const std::vector<std::string>& messages)
{
    std::vector<UiTickerEntry> entries;
    entries.reserve(messages.size());
    for (const auto& m : messages)
        entries.push_back(UiTickerEntry{_tickerType, m});
    setTickerEntries(entries);
}

bool UiChrome::tickerActionFinished() const
{
    if (_tickerLabel == nullptr || _tickerUnder == nullptr)
        return false;
    return _tickerAtTarget;
}

bool UiChrome::tickerInfoVisible() const
{
    return _tickerLabel != nullptr && _tickerLabel->isVisible();
}

void UiChrome::advanceTicker(float dt)
{
    if (_tickerLabel == nullptr || !_tickerActive || dt <= 0.0f)
        return;
    float left = dt;
    for (int guard = 0; guard < 8 && _tickerActive && left > 0.0f; ++guard)
    {
        if (_tickerPhase == 1)
        {
            const float need = _tickerEnterDur - _tickerPhaseT;
            const float step = std::min(left, std::max(0.0f, need));
            _tickerPhaseT += step;
            left -= step;
            const float t     = _tickerEnterDur <= 0.0f ? 1.0f : std::min(_tickerPhaseT / _tickerEnterDur, 1.0f);
            const float eased = std::pow(t, 1.0f / 3.5f);  // EaseOut(3.5), 0x209c268
            _tickerX          = _tickerEnterFrom + (_tickerEnterTo - _tickerEnterFrom) * eased;
            _tickerLabel->setPosition({_tickerX, 12.0f});
            if (_tickerPhaseT >= _tickerEnterDur)
            {
                _tickerX = _tickerEnterTo;
                _tickerLabel->setPosition({_tickerX, 12.0f});
                _tickerPhase  = 2;
                _tickerPhaseT = 0.0f;
            }
        }
        else if (_tickerPhase == 2)
        {
            const float need = _tickerDisplaySec - _tickerPhaseT;
            const float step = std::min(left, std::max(0.0f, need));
            _tickerPhaseT += step;
            left -= step;
            if (_tickerPhaseT >= _tickerDisplaySec)
            {
                _tickerPhase  = 3;
                _tickerPhaseT = 0.0f;
            }
        }
        else if (_tickerPhase == 3)
        {
            const float need = _tickerExitDur - _tickerPhaseT;
            const float step = std::min(left, std::max(0.0f, need));
            _tickerPhaseT += step;
            left -= step;
            const float t = _tickerExitDur <= 0.0f ? 1.0f : std::min(_tickerPhaseT / _tickerExitDur, 1.0f);
            _tickerX      = _tickerEnterTo + (_tickerExitTo - _tickerEnterTo) * t;
            _tickerLabel->setPosition({_tickerX, 12.0f});
            if (_tickerPhaseT >= _tickerExitDur)
            {
                _tickerX = _tickerExitTo;
                _tickerLabel->setPosition({_tickerX, 12.0f});
                _tickerPhase    = 4;
                _tickerPhaseT   = 0.0f;
                _tickerActive   = false;
                _tickerAtTarget = true;
                if (_tickerIndex + 1 < _tickerQueue.size())
                {
                    ++_tickerIndex;
                    const UiTickerEntry& next = _tickerQueue[_tickerIndex];
                    _tickerType               = next.type == 2 ? 2 : 1;
                    _tickerText               = next.text;
                    setTickerType(_tickerType);
                    startTickerScroll();
                }
            }
        }
        else
            break;
    }
}

void UiChrome::onSceneChange()
{
    setTickerInvisibleInfo();
}

void UiChrome::onSlotCleared(int id)
{
    if (id == kHeaderSlot)
    {
        _header         = nullptr;
        _headerHidden   = false;
        _headerAnim     = false;
        _headerOffset   = 0.0f;
        _headerLine     = nullptr;
        _tickerUnder    = nullptr;
        _tickerFrame    = nullptr;
        _tickerNews     = nullptr;
        _tickerLabel    = nullptr;
        _tickerLayout   = false;
        _tickerActive   = false;
        _tickerVisible  = false;
        _tickerAtTarget = false;
        _tickerPhase    = 0;
        _tickerPhaseT   = 0.0f;
    }
    else if (id == kFooterSlot)
    {
        _footer       = nullptr;
        _footerHidden = false;
        _footerAnim   = false;
        _footerOffset = 0.0f;
        _footerLine   = nullptr;
    }
}

void UiChrome::update(float dt)
{
    if (_headerAnim)
    {
        _headerElapsed += dt;
        const float t = _headerDuration <= 0.0f ? 1.0f : std::min(_headerElapsed / _headerDuration, 1.0f);
        _headerOffset = _headerFrom + (_headerTo - _headerFrom) * t;
        applyHeaderOffset();
        if (t >= 1.0f)
        {
            _headerAnim   = false;
            _headerOffset = _headerTo;
            applyHeaderOffset();
        }
    }
    if (_footerAnim)
    {
        _footerElapsed += dt;
        const float t = _footerDuration <= 0.0f ? 1.0f : std::min(_footerElapsed / _footerDuration, 1.0f);
        _footerOffset = _footerFrom + (_footerTo - _footerFrom) * t;
        applyFooterOffset();
        if (t >= 1.0f)
        {
            _footerAnim   = false;
            _footerOffset = _footerTo;
            applyFooterOffset();
            finishFooterSlideOut();
        }
    }
    advanceTicker(dt);
}
