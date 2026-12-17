// PartyBeastUI.cpp -- see PartyBeastUI.h. Every constant below is read from `PartyBeastUI::setLayout`
// (0x1fee17c) and the slot loop that calls it (`UnitPartyScrlObj::addObject` 0x26d0668), not estimated.

#include "PartyBeastUI.h"

#include "core/BitmapNumber.h"  // the client's BitmapLabelEx: the box's Lv digits
#include "core/Log.h"
#include "res/ResourceProvider.h"
#include "unit/BeastData.h"  // beastItem(beastId, rare) -> the status master row's thumImage

#include <string>

using namespace ax;

namespace
{
// The four sprites `setLayout` creates: the two summon frames ship in `summon_ext3.plist` at 192x192 and
// are drawn at the box's 96x96; the star is 22x22 native, drawn 16x16; the Lv caption is 42x26 native.
constexpr const char* kFrameName   = "summon_frame.png";
constexpr const char* kEmptyName   = "summon_nothing.png";  // "Empty" is baked into this art
constexpr const char* kStarName    = "summon_star_mini.png";
constexpr const char* kLvLabelName = "unit_chara_label_lv.png";
// `BitmapLabelUtil::FONT_RESOURCE_PATH` index 9 -- the face the unit card's Lv/No. digits use.
const char* const kNumberFont = unitNumberFontPath();
// `BeastStatusMst::getThumImage()` (field token 79YMZxpD) -- a loose file under the beast language dir.
constexpr const char* kThumbDir = "cpk_extract/common_lang/beast";

// The star row: `startX = 40 - (rare/2)*12 + ((rare & 1) ? 0 : 8)`, star i at `(startX + i*12, 71)`.
constexpr float kStarBaseX    = 40.0f;
constexpr float kStarPitch    = 12.0f;
constexpr float kStarY        = 71.0f;
constexpr float kStarSize     = 16.0f;  // drawn; the atlas frame is 22x22
constexpr float kStarOddNudge = 8.0f;   // the `+8` an odd rare gets, to keep the row centred
// The Lv caption row: `labelX = int(48 - int((labelW + digitsW) / 2))`, `labelY = int(83.0f)`; the digits
// sit at `(labelX + labelW - 4, labelY + 2)`. 48 is the box's half width.
constexpr float kLvHalfW    = 48.0f;
constexpr float kLvY        = 83.0f;
constexpr float kLvDigitsDX = -4.0f;
constexpr float kLvDigitsDY = 2.0f;

float ti(float v)
{
    return static_cast<float>((int)v);
}  // the client's `fcvtzs` truncation, as in UnitDisplay.cpp

// One sprite from the frame cache, or null + a reported miss. Scaling is the caller's: only the box's own
// sprites are rescaled, and the caption draws at its native size.
Sprite* frameSprite(const char* name)
{
    if (auto* s = Sprite::createWithSpriteFrameName(name))
        return s;
    logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
               logx::fmt("PARTYBEAST: frame '%s' UNRESOLVED", name), {{"logical", name}, {"kind", "sprite_frame"}});
    return nullptr;
}
}  // namespace

PartyBeastUI* PartyBeastUI::create(const UnitView& view, const layout::LayoutRect& box, layout::LayoutFrame frame)
{
    auto* b = new (std::nothrow) PartyBeastUI();
    if (b != nullptr && b->initWith(view, box, frame))
    {
        b->autorelease();
        return b;
    }
    delete b;
    return nullptr;
}

bool PartyBeastUI::initWith(const UnitView& view, const layout::LayoutRect& box, layout::LayoutFrame frame)
{
    if (!Node::init())
        return false;

    // This node's origin is the box's LAYOUT top-left; the children below use a card-local TOP-origin
    // frame (`LayoutFrame{0.0f}`), so `(u, v)` -> `(u, -v)` and `placeNodeAnchor` does the flip.
    layout::placeNodeAnchor(this, frame, box.topLeft(), {0.0f, 0.0f});
    const layout::LayoutFrame cardFrame{0.0f};

    const OwnedBeast* owned = view.beast;
    const bool filled       = owned != nullptr && owned->beastId != 0;

    // 1. The frame -- always the box's size, anchored TOP_LEFT at the box origin. The empty state draws
    // ONLY this: `summon_nothing.png` has "Empty" baked in, and no text/label/star sprite is created then.
    auto* frameSpriteNode = frameSprite(filled ? kFrameName : kEmptyName);
    if (frameSpriteNode == nullptr)
        return false;
    const float native = frameSpriteNode->getContentSize().width;
    if (native > 0.0f)
        frameSpriteNode->setScale(box.w / native);
    layout::placeNodeAnchor(frameSpriteNode, cardFrame, {0.0f, 0.0f}, {0.0f, 1.0f});  // ANCHOR_TOP_LEFT
    addChild(frameSpriteNode, 0);

    if (!filled)
        return true;

    // 2. The portrait -- `getThumImage()`'s loose file (192x192 source drawn at the box's 96x96), on the
    // frame's own TOP_LEFT origin. Not staged in the content pack yet: a miss is reported, box still draws.
    const BeastItem* master = beastItem(owned->beastId, owned->rare);
    if (master == nullptr)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("PARTYBEAST: no F_BEAST_STATUS_MST row for beast %d rare %d -- no portrait",
                             owned->beastId, owned->rare),
                   {{"logical", std::to_string(owned->beastId)}, {"kind", "master_row"}});
    }
    else
    {
        const std::string thumb = res::file(kThumbDir, master->thumImage);
        if (thumb.empty())
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("PARTYBEAST: portrait '%s' UNRESOLVED", master->thumImage.c_str()),
                       {{"logical", master->thumImage}, {"kind", "file"}});
        else if (auto* thum = Sprite::create(thumb))
        {
            const float tw = thum->getContentSize().width;
            if (tw > 0.0f)
                thum->setScale(box.w / tw);
            layout::placeNodeAnchor(thum, cardFrame, {0.0f, 0.0f}, {0.0f, 1.0f});
            addChild(thum, 2);
        }
        else
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("PARTYBEAST: portrait '%s' could not be loaded", master->thumImage.c_str()),
                       {{"logical", master->thumImage}, {"kind", "file"}});
    }

    // 3. The Lv caption + bitmap digits, centred as a pair on the box's half width.
    if (auto* cap = frameSprite(kLvLabelName))
    {
        BitmapNumber* digits = BitmapNumber::create(res::path(kNumberFont), std::to_string(owned->level));
        const float labelW   = cap->getContentSize().width;
        const float digitsW  = digits != nullptr ? digits->textWidth() : 0.0f;
        const float labelX   = ti(kLvHalfW - ti((labelW + digitsW) * 0.5f));
        layout::placeNodeAnchor(cap, cardFrame, {labelX, ti(kLvY)}, {0.0f, 1.0f});
        addChild(cap, 3);
        if (digits != nullptr)
        {
            layout::placeNodeAnchor(digits, cardFrame, {labelX + labelW + kLvDigitsDX, ti(kLvY) + kLvDigitsDY},
                                    {0.0f, 1.0f});
            addChild(digits, 4);
        }
        else
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("PARTYBEAST: number font '%s' UNRESOLVED -- the Lv digits are missing", kNumberFont),
                       {{"logical", kNumberFont}, {"kind", "font"}});
    }

    // 4. The rarity stars -- `OwnedBeast.rare` copies, above the frame but below the unit-batch layer.
    const int rare = owned->rare;
    for (int i = 0; i < rare; ++i)
    {
        auto* star = frameSprite(kStarName);
        if (star == nullptr)
            break;
        const float sw = star->getContentSize().width;
        if (sw > 0.0f)
            star->setScale(kStarSize / sw);
        const float startX =
            kStarBaseX - static_cast<float>(rare / 2) * kStarPitch + ((rare & 1) != 0 ? 0.0f : kStarOddNudge);
        layout::placeNodeAnchor(star, cardFrame, {startX + static_cast<float>(i) * kStarPitch, kStarY}, {0.0f, 1.0f});
        addChild(star, 1);
    }
    return true;
}
