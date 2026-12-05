// VisionCardUI -- see the header for the client derivation of every constant below.

#include "VisionCardUI.h"
#include "core/Log.h"

#include "EdgeAnimePlayer.h"

namespace
{
// `setOrnamentVisionCard` 0x1e52d7c-0x1e52dc0 (illust) and 0x1e52e34-0x1e52e78 (1136 anime); sizes are SIZE_TYPE
// entries 0 and 8 at 0x2fe4bc4 (width) / 0x2fe4ba0 (height), both TOP-LEFT offsets from the object row.
constexpr float kIllustDx = 33.0f, kIllustDy = 52.0f, kIllustW = 192.0f, kIllustH = 256.0f;
constexpr float kAnimeDx = -46.0f, kAnimeDy = -68.0f, kAnimeW = 346.0f, kAnimeH = 461.0f;
}  // namespace

VisionCardUI* VisionCardUI::create(const VisionCardState& vc, const ax::Rect& objectRect, const std::string& dir)
{
    auto* c = new (std::nothrow) VisionCardUI();
    if (c && c->initWith(vc, objectRect, dir))
    {
        c->autorelease();
        return c;
    }
    delete c;
    return nullptr;
}

bool VisionCardUI::initWith(const VisionCardState& vc, const ax::Rect& objectRect, const std::string& dir)
{
    if (!Node::init())
        return false;
    setAnchorPoint(ax::Vec2(0, 0));
    if (vc.dispType == 1)
        return buildIllust(vc, objectRect, dir);
    _anime = true;
    return buildAnime(vc, objectRect, dir);
}

bool VisionCardUI::buildAnime(const VisionCardState& vc, const ax::Rect& objectRect, const std::string& dir)
{
    // The card's rect for SIZE_TYPE 9 (see the header): top-left = object top-left + (-46,-68), 346x461.
    _rect.origin.x = objectRect.origin.x + kAnimeDx;
    _rect.origin.y = objectRect.origin.y + objectRect.size.height - kAnimeDy - kAnimeH;
    _rect.size     = ax::Size(kAnimeW, kAnimeH);

    auto* anime = EdgeAnimePlayer::createVisionCard((int)vc.vcId, dir);
    if (!anime)
    {
        printf("VISIONCARD: anime vc=%lld: EdgeAnimePlayer::createVisionCard failed under %s\n", vc.vcId, dir.c_str());
        return false;
    }
    // `getVisionCardAnime` 0x1a1e7bc: scale (w/192, h/256), position (x, y+h) -- the card's bottom-left, because the
    // CGG parts carry negative y; our player negates the part y (`_ySign = -1`) and lays out from the node origin.
    anime->setAnchorPoint(ax::Vec2(0, 0));
    anime->setScale(kAnimeW / 192.0f, kAnimeH / 256.0f);
    anime->setPosition(_rect.origin);
    addChild(anime);
    printf("VISIONCARD: anime card vc=%lld dir=%s rect (%.0f,%.0f %.0fx%.0f) scale=(%.3f,%.3f) cgs=0\n", vc.vcId,
           dir.c_str(), _rect.origin.x, _rect.origin.y, _rect.size.width, _rect.size.height, anime->getScaleX(),
           anime->getScaleY());
    return true;
}

bool VisionCardUI::buildIllust(const VisionCardState& vc, const ax::Rect& objectRect, const std::string& dir)
{
    // `getTextureFileNameIconS` 0x1a1dbe8: `vc_vignette_icon_s_` + the `efb6J8AZ` id, plus `_<explain+0xc0>` when
    // the explain row has a non-zero variant -- not modelled (no fixture VC has one; absent composes the same name).
    const std::string file = "vc_vignette_icon_s_" + std::to_string(vc.fileId) + ".png";
    ax::Sprite* spr        = ax::Sprite::create(dir + file);
    if (!spr)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("VISIONCARD: illust card %s NOT FOUND under %s", file.c_str(), dir.c_str()),
                   {{"logical", file}, {"kind", "illustration"}, {"dir", dir}});
        return false;
    }
    // SIZE_TYPE 1: the client scales the texture to exactly 192x256 (GameSprite's size setter, 0x1f20a70 /
    // 0x1f20af8 -- `setScaleX(targetW / contentW)` and the same for Y) instead of trusting the art's size.
    const ax::Size natural = spr->getContentSize();
    spr->setScale(kIllustW / natural.width, kIllustH / natural.height);

    // The object row's TOP-left is (origin.x, origin.y + h) in Axmol space; the card's top-left is
    // (dx, dy) below it in the client's y-down layout space, so its bottom edge is the expression below.
    _rect.origin.x = objectRect.origin.x + kIllustDx;
    _rect.origin.y = objectRect.origin.y + objectRect.size.height - kIllustDy - kIllustH;
    _rect.size     = ax::Size(kIllustW, kIllustH);

    spr->setAnchorPoint(ax::Vec2(0, 0));
    spr->setPosition(_rect.origin);
    addChild(spr);
    printf("VISIONCARD: illust card %s natural=%.0fx%.0f -> rect (%.0f,%.0f %.0fx%.0f) [client z=4]\n", file.c_str(),
           natural.width, natural.height, _rect.origin.x, _rect.origin.y, _rect.size.width, _rect.size.height);
    return true;
}
