// UnitDisplay.cpp -- see UnitDisplay.h. The client's home-dot chain is `HomeScene::setUnitDot` (`0x1e54c44`);
// the constants below are read from that function's disassembly, not estimated.

#include "UnitDisplay.h"

#include "BitmapNumber.h"  // the client's BitmapLabelEx: the card's Lv and No. digits
#include "core/Log.h"
#include "EdgeAnimePlayer.h"
#include "HostData.h"  // unitArtDir: resolve the table's absolute assetDir through the units pack
#include "res/ResourceProvider.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

using namespace ax;

namespace
{
// `HomeScene::setUnitDot` `0x1e54e18`-`0x1e54e24`: `mov w8,#0x999a; movk w8,#0x3fd9,lsl #16; fmov s2,w8`
// = 1.7f, passed as `getUnitWaitAnime`'s scale argument.
constexpr float kHomeDotScale = 1.7f;
// The int table at `0x2f5b758`, indexed by the loop's slot counter (`ldr w27,[x8,x22,lsl #2]`) and passed
// both as the anime's z-order and as `GameLayer::addChild`'s z (`mov w2,w27` at `0x1e54ef4`).
constexpr int kHomeDotZ[5] = {1, 3, 11, 2, 10};

// ---- the unit-list card's constants (unit_display.md §6.3) ----
// `UnitUI::setLayout` (`0x1ac6d98`) makes its sprites itself (no layout rows); values read from the writers.
constexpr float kCardFavoriteX  = 102.0f;  // 0x42CC0000, the `* s` terms are the client's card scale
constexpr float kCardFavoriteY  = 127.0f;  // 0x42FE0000
constexpr float kCardPartyYOff  = 6.0f;    // `Sy + H - 6` in the card's top-down space
constexpr float kCardLvYOff     = 2.0f;    // `Sy + H - 2`, the Lv baseline's line
constexpr float kCardNoPlateDX  = 50.0f;   // `t(Sx + t(W/2) - 50)`
constexpr float kCardNoPlateDY  = 30.0f;   // `t(Sy + H - 30)`
constexpr float kCardNoDigitsDX = 40.0f;   // 0x42200000, relative to the plate
constexpr float kCardNoDigitsDY = 5.0f;    // 0x40A00000
// `BitmapLabelEx` type 9 = `font/unit_num18_outline` -- index 9 of `BitmapLabelUtil::FONT_RESOURCE_PATH`, `0x365d9c0`;
// loader-appended `.png`. The corpus ships the `.fnt`/`.png` pair under apk and Ver101 dirs; `BitmapNumber` reads it.
constexpr const char* kCardNumberFont = "cpk_extract/apk/common/font/unit_num18_outline.fnt";

int ti(float v)
{
    return (int)v;
}  // the client's `fcvtzs` truncation (geometry table `t(...)`)

// `PROBE_CARD_SKIP=no,lv,...` omits elements for the probe's isolation runs (comma-separated; each element
// is also named in the `CARDDISPLAY: element` lines, so an isolated frame can be read against a reference).
bool cardSkip(const char* key)
{
    static const std::string skip = std::getenv("PROBE_CARD_SKIP") ? std::getenv("PROBE_CARD_SKIP") : "";
    return skip.find(key) != std::string::npos;
}

// `setThumUnitRarity`'s slot count is the unit's MAX rarity (the client asks `getMaxUnitRarityAtUnitId`); the artifact
// carries each series rarity as its own id under one `series`, so the join scans that column, fallback = own rarity.
int maxRarityForSeries(const UnitIdentity& m)
{
    if (m.series.empty())
        return m.rarity;
    int n = m.rarity;
    for (const auto& id : unitIndex().order)
    {
        const auto it = unitIndex().byId.find(id);
        if (it != unitIndex().byId.end() && it->second.series == m.series && it->second.rarity > n)
            n = it->second.rarity;
    }
    return n;
}

// `setThumPartyIcon` (`0x1ac8d64`): `isCurrentDeckUnit` -> `party`, `isDeckUnit` -> `partysub`, else no icon; the
// fixture party IS the current deck; `PROBE_CARD_PARTY` forces 0 = none, 1 = party, 2 = partysub.
int cardPartyIcon(int unitId)
{
    if (const char* p = std::getenv("PROBE_CARD_PARTY"))
        return std::atoi(p);
    for (const auto& slot : resolveParty(6, 0))
        if (slot.id == unitId)
            return 1;
    return 0;
}
}  // namespace

UnitDisplay* UnitDisplay::createHomeDot(int unitId, const std::string& spriteDir, const ax::Rect& row, int slot)
{
    auto* d = new (std::nothrow) UnitDisplay();
    if (d && d->initWithHomeDot(unitId, spriteDir, row, slot))
    {
        d->autorelease();
        return d;
    }
    delete d;
    return nullptr;
}

UnitDisplay* UnitDisplay::createStand(int unitId,
                                      const std::string& spriteDir,
                                      const std::string& action,
                                      const ax::Rect& row,
                                      float scale,
                                      int rarity)
{
    auto* d = new (std::nothrow) UnitDisplay();
    if (d && d->initWithStand(unitId, spriteDir, action, row, scale, rarity))
    {
        d->autorelease();
        return d;
    }
    delete d;
    return nullptr;
}

UnitDisplay* UnitDisplay::createCard(const UnitView& view,
                                     int listIndex,
                                     const ax::Vec2& topLeft,
                                     float scale,
                                     bool active)
{
    auto* d = new (std::nothrow) UnitDisplay();
    if (d && d->initWithCard(view, listIndex, topLeft, scale, active))
    {
        d->autorelease();
        return d;
    }
    delete d;
    return nullptr;
}

bool UnitDisplay::initWithCard(const UnitView& view, int listIndex, const ax::Vec2& topLeft, float scale, bool active)
{
    if (!Node::init())
        return false;
    _unitId = view.id;
    if (!view.found || !view.master.hasArt)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("CARDDISPLAY: id=%d has no master row or no art -- nothing to draw", view.id),
                   {{"logical", std::to_string(view.id)}, {"kind", "master_row"}});
        return false;
    }
    const auto& m = view.master;

    // The client's card space grows DOWNWARD from the stand's top-left; this node's origin is that corner,
    // so a card-local `(u, v)` becomes `(u, -v)` in this node's Axum space.
    const auto at = [](float u, float v) { return Vec2(u, -v); };

    // 1. The stand -- `setThumUnitStand` (`0x1ac8aa0`), w2=2 = `_small`, anchor TOP_LEFT at the origin.
    const std::string frame = smallStandFrameName(m.rarity, false);
    auto* stand             = Sprite::createWithSpriteFrameName(frame);
    if (!stand)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("CARDDISPLAY: stand frame '%s' UNRESOLVED (rarity=%d)", frame.c_str(), m.rarity),
                   {{"logical", frame}, {"kind", "sprite_frame"}, {"rarity", std::to_string(m.rarity)}});
        return false;
    }
    stand->setAnchorPoint(Vec2(0.0f, 1.0f));  // ANCHOR_TOP_LEFT (the client's Vec2 argument)
    stand->setPosition(at(0.0f, 0.0f));
    addChild(stand, 0);
    const float W = stand->getContentSize().width;
    const float H = stand->getContentSize().height;

    // 2. Portrait (`UnitUI::updateUnitThum()` `0x1aced58`, via `UnitUIList::updateSkin` `0x1a43120`):
    // `unit_ills_<id>.png`, `getStandScale()` x card, feet from `F_UNIT_MST`'s packed column `0x1acee40`-`0x1acef84`.
    const std::string artDir = unitArtDir(m.assetDir);
    if (!artDir.empty())
    {
        const std::string ills = artDir + "/unit_ills_" + std::to_string(view.id) + ".png";
        if (auto* thum = Sprite::create(ills))
        {
            const UnitStandRow sr = unitStandRow(view.id);
            thum->setAnchorPoint(Vec2(0.5f, 0.0f));  // ANCHOR_MIDDLE_BOTTOM
            thum->setScale(sr.scale * scale);
            thum->setPosition(
                at(ti(W * 0.5f + scale * (float)sr.offsetX), ti(H - 42.0f * scale + scale * (float)sr.offsetY)));
            addChild(thum, 1);
        }
        else
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("CARDDISPLAY: portrait '%s' UNRESOLVED", ills.c_str()),
                       {{"logical", ills}, {"kind", "file"}});
    }

    // 3. The active overlay -- w2=3 = `_small_active`, created hidden (`setVisible(0)` `0x1ac8c30`).
    {
        const std::string af = smallStandFrameName(m.rarity, true);
        if (auto* s = Sprite::createWithSpriteFrameName(af))
        {
            s->setAnchorPoint(Vec2(0.0f, 1.0f));
            s->setPosition(at(0.0f, 0.0f));
            s->setVisible(active);
            addChild(s, 2);
        }
        else if (active)
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("CARDDISPLAY: active frame '%s' UNRESOLVED", af.c_str()),
                       {{"logical", af}, {"kind", "sprite_frame"}});
    }

    // 3. Party icon (`setThumPartyIcon` `0x1ac8d64`), ANCHOR_MIDDLE_TOP at `t(Sx + W/2)`, `t(Sy + H - 6)`.
    const int party = cardPartyIcon(view.id);
    if (party != 0 && !cardSkip("party"))
    {
        const char* pf = party == 2 ? "unit_chara_label_partysub.png" : "unit_chara_label_party.png";
        if (auto* s = Sprite::createWithSpriteFrameName(pf))
        {
            s->setAnchorPoint(Vec2(0.5f, 1.0f));
            s->setPosition(at(ti(W * 0.5f), ti(H - kCardPartyYOff)));
            addChild(s, 3);
        }
    }

    // 4. Favorite star (`setThumFavorite` `0x1aca228`) -- one frame, a visibility toggle.
    if (view.inst.favorite != 0 && !cardSkip("favorite"))
    {
        if (auto* s = Sprite::createWithSpriteFrameName("favorite_star_mini.png"))
        {
            s->setAnchorPoint(Vec2(0.0f, 1.0f));
            s->setPosition(at(ti(kCardFavoriteX * scale), ti(kCardFavoriteY * scale)));
            addChild(s, 4);
        }
    }

    // 5. Lv (`setThumLv` `0x1aca6d0`): caption + the bitmap number. `T` = caption + value width, then the
    // recovered `+2 / +4`; both rows are anchored BOTTOM-LEFT (set after create).
    if (auto* cap = Sprite::createWithSpriteFrameName("unit_chara_label_lv.png"); cap && !cardSkip("lv"))
    {
        BitmapNumber* val = BitmapNumber::create(res::path(kCardNumberFont), std::to_string(view.inst.lv));
        const float capW  = cap->getContentSize().width;
        const float valW  = val ? val->textWidth() : 0.0f;
        const float u     = ti(W * 0.5f - (capW + valW) * 0.5f) + 2.0f;
        cap->setAnchorPoint(Vec2(0.0f, 0.0f));
        cap->setPosition(at(u, ti(H - kCardLvYOff) + 4.0f));
        addChild(cap, 5);
        if (val)
        {
            val->setAnchorPoint(Vec2(0.0f, 0.0f));
            val->setPosition(at(u + capW - 8.0f, ti(H - kCardLvYOff)));
            addChild(val, 6);
        }
        else
            logx::emit(
                logx::Cat::Content, logx::Level::Error, "content.missing",
                logx::fmt("CARDDISPLAY: number font '%s' UNRESOLVED -- the Lv digits are missing", kCardNumberFont),
                {{"logical", kCardNumberFont}, {"kind", "font"}});
    }

    // 6. Rarity stars (`setThumUnitRarity` `0x1acb168`): no anchor (the client sets none); a VARIANT, not
    // default furniture -- own switch case (7/11 of `0x1ac6d98`), not Lv (0/8/10/19/25/27); opt-in `PROBE_CARD_STARS`.
    const int n      = maxRarityForSeries(m);
    const int filled = std::min(m.rarity, n);
    const bool stars = std::atoi(std::getenv("PROBE_CARD_STARS") ? std::getenv("PROBE_CARD_STARS") : "0") != 0;
    if (stars && !cardSkip("stars"))
        for (int i = 0; i < n; ++i)
        {
            auto* s =
                Sprite::createWithSpriteFrameName(i < filled ? "unit_raritystar.png" : "unit_blankraritystar.png");
            if (!s)
                break;
            const float w = s->getContentSize().width;
            const float h = s->getContentSize().height;
            const float u = ti(ti(W * 0.5f) - ((n % 2) ? w * 0.5f : 0.0f) - (float)(n / 2) * w) + (float)i * w;
            s->setPosition(at(u, ti(H) - 2.0f - h));
            addChild(s, 7);
        }

    // 7. No. plate + digits (`setThumNo` `0x1acac94`) -- a VARIANT, not a stack element: `setLayout` draws ONE of
    // {status, Lv, No.} (`UnitListCommon+0x688`, `0x2691c90`-`0x2691cac`); Lv default, opt-in (`PROBE_CARD_NO`).
    if (auto* plate = Sprite::createWithSpriteFrameName("dic_no_big.png");
        plate && std::atoi(std::getenv("PROBE_CARD_NO") ? std::getenv("PROBE_CARD_NO") : "0") != 0)
    {
        const std::string digits = std::to_string(listIndex);
        const int d              = digits.size() == 1 ? 20 : (digits.size() == 2 ? 10 : (digits.size() == 3 ? 0 : -10));
        const float u            = ti(ti(W * 0.5f) - kCardNoPlateDX) + (float)d;
        plate->setAnchorPoint(Vec2(0.0f, 1.0f));
        plate->setPosition(at(u, ti(H - kCardNoPlateDY)));
        addChild(plate, 8);
        if (BitmapNumber* num = BitmapNumber::create(res::path(kCardNumberFont), digits))
        {
            num->setAnchorPoint(Vec2(0.0f, 1.0f));
            num->setPosition(at(u + kCardNoDigitsDX, ti(H - kCardNoPlateDY) + kCardNoDigitsDY));
            addChild(num, 9);
        }
        else
            logx::emit(
                logx::Cat::Content, logx::Level::Error, "content.missing",
                logx::fmt("CARDDISPLAY: number font '%s' UNRESOLVED -- the No. digits are missing", kCardNumberFont),
                {{"logical", kCardNumberFont}, {"kind", "font"}});
    }

    setPosition(topLeft);
    printf(
        "CARDDISPLAY: id=%d frame='%s' %gx%g at (%.0f,%.0f) scale=%.2f active=%d index=%d party=%d "
        "favorite=%d lv=%d stars=%d/%d\n",
        view.id, frame.c_str(), W, H, topLeft.x, topLeft.y, scale, active ? 1 : 0, listIndex, party, view.inst.favorite,
        view.inst.lv, filled, n);
    fflush(stdout);
    return true;
}

bool UnitDisplay::initWithStand(int unitId,
                                const std::string& spriteDir,
                                const std::string& action,
                                const ax::Rect& row,
                                float scale,
                                int rarity)
{
    if (!Node::init())
        return false;

    _unitId = unitId;

    // The stand frame (`UnitDetailCommonScene::setUnitAnime` `0x25c4980`): `getUnitStandImageName` 3rd arg 1 = large,
    // `ANCHOR_MIDDLE_BOTTOM` (relocation `0x3970330`) at the row's bottom-centre = this node's origin; added FIRST.
    _standFrame = standFrameName(rarity);
    if (!_standFrame.empty())
    {
        if (auto* frame = Sprite::createWithSpriteFrameName(_standFrame))
        {
            frame->setAnchorPoint(Vec2(0.5f, 0.0f));  // Vec2::ANCHOR_MIDDLE_BOTTOM
            frame->setPosition(Vec2(0.0f, 0.0f));
            addChild(frame);
        }
        else
        {
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("UNITDISPLAY: stand frame '%s' UNRESOLVED (rarity=%d)", _standFrame.c_str(), rarity),
                       {{"logical", _standFrame}, {"kind", "sprite_frame"}, {"rarity", std::to_string(rarity)}});
            _standFrame.clear();
        }
    }

    // `UnitDetailCommonScene::setUnitAnime` (`0x25c4980`): the wait anime at the row's bottom-centre, scaled
    // by the caller. In Axmol space the row's `origin.y` is already the bottom edge.
    _player = EdgeAnimePlayer::create(unitId, action, spriteDir);
    if (!_player)
        return false;
    addChild(_player);

    setPosition(Vec2(row.origin.x + row.size.width * 0.5f, row.origin.y));
    setScale(scale);
    return true;
}

std::string UnitDisplay::standFrameName(int rarity)
{
    // `UnitRarityUtil::getUnitStandImageName(UnitInfoBase*, UnitMst*, int)` (`0x1a84c68`), large arm: rodata
    // `0x365e828` = [common, rare1..rare6, common_small] keyed on `UnitMst+0x84`; rarity >= 7 is NOT modelled.
    if (rarity >= 1 && rarity <= 7)
        return "unit_charastand_rare" + std::to_string(rarity) + "_large.png";
    return "unit_charastand_common_large.png";
}

std::string UnitDisplay::smallStandFrameName(int rarity, bool active)
{
    const std::string suffix = active ? "_small_active.png" : "_small.png";
    if (rarity >= 1 && rarity <= 7)
        return "unit_charastand_rare" + std::to_string(rarity) + suffix;
    return "unit_charastand_common" + suffix;
}

void UnitDisplay::toggleStandby()
{
    if (!_player)
        return;
    // `HomeScene::touchEnded` `0x1e50fc8`: `getActiveCgsID() == 1` (idle) -> standby (11), else idle (1).
    // The action ids are the client's own CGS keys (`setUnitCgs` passes the action as the cgs id).
    _player->activateAction(_player->activeCgsId() == 1 ? 11 : 1);
}

bool UnitDisplay::armed() const
{
    return _player && _player->activeCgsId() == 11;
}

// The party/list slot is a `UnitUI` card: pedestal (`setThumUnitStand` 0x1ac8aa0) + the static `unit_ills_<id>`
// portrait (`updateUnitThum` 0x1aced58, `F_UNIT_MST` scale/offset); the card scale is seeded 1.0 at +0x230.
UnitDisplay* UnitDisplay::createStandThumb(const UnitView& view,
                                           const ax::Rect& row,
                                           float scale,
                                           bool showLv,
                                           bool isLeader)
{
    auto* d = new (std::nothrow) UnitDisplay();
    if (d && d->initWithStandThumb(view, row, scale, showLv, isLeader))
    {
        d->autorelease();
        return d;
    }
    delete d;
    return nullptr;
}

bool UnitDisplay::initWithStandThumb(const UnitView& view, const ax::Rect& row, float scale, bool showLv, bool isLeader)
{
    if (!Node::init())
        return false;
    _unitId = view.id;
    if (!view.found || !view.master.hasArt)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("STANDTHUMB: id=%d has no master row or no art -- nothing to draw", view.id),
                   {{"logical", std::to_string(view.id)}, {"kind", "master_row"}});
        return false;
    }
    const auto& m = view.master;
    // The node's origin is the row's TOP-LEFT and card-local y grows DOWN, as in `initWithCard`.
    setPosition(Vec2(row.origin.x, row.origin.y + row.size.height));
    const auto at = [](float u, float v) { return Vec2(u, -v); };
    _standFrame   = smallStandFrameName(m.rarity, false);
    auto* stand   = Sprite::createWithSpriteFrameName(_standFrame);
    if (stand == nullptr)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("STANDTHUMB: stand frame '%s' UNRESOLVED (rarity=%d)", _standFrame.c_str(), m.rarity),
                   {{"logical", _standFrame}, {"kind", "sprite_frame"}, {"rarity", std::to_string(m.rarity)}});
        return false;
    }
    stand->setAnchorPoint(Vec2(0.0f, 1.0f));  // ANCHOR_TOP_LEFT (the client's Vec2 argument)
    stand->setPosition(at(0.0f, 0.0f));
    addChild(stand, 0);
    const float W            = stand->getContentSize().width;
    const float H            = stand->getContentSize().height;
    const std::string artDir = unitArtDir(m.assetDir);
    if (!artDir.empty())
    {
        const std::string ills = artDir + "/unit_ills_" + std::to_string(view.id) + ".png";
        if (auto* thum = Sprite::create(ills))
        {
            const UnitStandRow sr = unitStandRow(view.id);
            thum->setAnchorPoint(Vec2(0.5f, 0.0f));  // ANCHOR_MIDDLE_BOTTOM
            thum->setScale(sr.scale * scale);
            thum->setPosition(
                at(ti(W * 0.5f + scale * (float)sr.offsetX), ti(H - 42.0f * scale + scale * (float)sr.offsetY)));
            addChild(thum, 1);
        }
        else
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("STANDTHUMB: portrait '%s' UNRESOLVED", ills.c_str()),
                       {{"logical", ills}, {"kind", "file"}});
    }
    // The Lv (`setThumLv` 0x1aca6d0, via `UnitUI::setLayout`): caption + bitmap digits, both bottom-left, at the
    // card's bottom edge -- the label OVERLAYS the pedestal, it is not a row beneath it.
    if (auto* cap = Sprite::createWithSpriteFrameName("unit_chara_label_lv.png"); cap && showLv)
    {
        // One node so a caller can blink the trio; `BitmapNumber` composes glyph SPRITES, so a fade walks them.
        auto* lv          = Node::create();
        BitmapNumber* val = BitmapNumber::create(res::path(kCardNumberFont), std::to_string(view.inst.lv));
        const float capW  = cap->getContentSize().width;
        const float valW  = val ? val->textWidth() : 0.0f;
        const float u     = ti(W * 0.5f - (capW + valW) * 0.5f) + 2.0f;
        cap->setAnchorPoint(Vec2(0.0f, 0.0f));
        cap->setPosition(at(u, ti(H - kCardLvYOff) + 4.0f));
        lv->addChild(cap, 2);
        if (val)
        {
            val->setAnchorPoint(Vec2(0.0f, 0.0f));
            val->setPosition(at(u + capW - 8.0f, ti(H - kCardLvYOff)));
            lv->addChild(val, 3);
        }
        else
            logx::emit(
                logx::Cat::Content, logx::Level::Error, "content.missing",
                logx::fmt("STANDTHUMB: number font '%s' UNRESOLVED -- the Lv digits are missing", kCardNumberFont),
                {{"logical", kCardNumberFont}, {"kind", "font"}});
        addChild(lv, 2);
        _lv = lv;
    }
    // The party leader's wordmark (`PartyUnitUI::setThumLeaderIcon` 0x1feeea0): ANCHOR_MIDDLE_TOP at
    // `(int(W*0.5 + Sx), int(H + Sy - 6))`, so it hangs BELOW the pedestal's bottom edge.
    if (isLeader)
    {
        if (auto* ldr = Sprite::createWithSpriteFrameName("unit_chara_label_leader.png"))
        {
            ldr->setAnchorPoint(Vec2(0.5f, 1.0f));
            ldr->setPosition(at(ti(W * 0.5f), ti(H - 6.0f)));
            addChild(ldr, 4);
        }
        else
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       "STANDTHUMB: 'unit_chara_label_leader.png' UNRESOLVED -- no LEADER wordmark",
                       {{"logical", "unit_chara_label_leader.png"}, {"kind", "sprite_frame"}});
    }
    return true;
}

bool UnitDisplay::initWithHomeDot(int unitId, const std::string& spriteDir, const ax::Rect& row, int slot)
{
    if (!Node::init())
        return false;

    _unitId = unitId;
    _slot   = slot;

    // The wait loop: `GameUtils::getUnitWaitAnime` builds the CGS itself; action id 1 is `idle`
    // (`unit_idle_cgs_<id>.csv`, FFBE_EDGEANIME_FORMAT.md §7) -- the file name this host's player wants.
    _player = EdgeAnimePlayer::create(unitId, "idle", spriteDir);
    if (!_player)
        return false;
    addChild(_player);

    // Two CGS per home dot (`HomeScene::setUnitDot` `0x1e54e54`/`0x1e54e6c`): standby (11) then idle (1), idle chosen
    // (`setActiveCgs(1,0)` `0x1e54e7c`), phase `getRandomEii(0, 10)` (`0x1e54e88`); standby is the touch path's pose.
    _player->addAction("standby", 11, 0, 0);
    // A fixed per-slot draw stands in for the client's random one: captures must stay reproducible (the
    // same frames byte-for-byte), and any single draw is one sample of the same 0..10 distribution.
    _phase = (slot * 3 + 1) % 11;
    _player->setAnimeCounter(_phase);

    // The client's anchor: the anime sits at the row box's bottom-centre. In Axmol space the row's
    // `origin.y` is already the bottom edge, so the client's `y + h` is this `origin.y`.
    setPosition(Vec2(row.origin.x + row.size.width * 0.5f, row.origin.y));
    setScale(kHomeDotScale);
    setLocalZOrder(kHomeDotZ[(slot >= 0 && slot < 5) ? slot : 0]);
    return true;
}
