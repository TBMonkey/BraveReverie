#include "BattleLbCrystal.h"
#include "core/Log.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <vector>

#include "MainScene.h"  // playRecoveredSe
#include "res/ResourceProvider.h"

namespace
{
// The extracted crystal is an EDGE ANIME, not a sprite: `battle_limit_crystal.png` is 128x32 -- four 32x32 cells --
// with `_cgg.csv`/`_cgs.csv` as its part and frame scripts. Drawing the PNG whole produced the "four in a line".
const res::Dir kPackDirs[] = {
    res::Dir("cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/edge_resource/battle_limit_crystal"),
    res::Dir("cpk_extract/common_lang/resources/Ver273_resources_common/image/battle"),
};
constexpr float kCell = 32.0f;

std::string findInPack(const char* name)
{
    for (const res::Dir& dir : kPackDirs)
    {
        const std::string p = dir.str() + name;
        if (ax::FileUtils::getInstance()->isFileExist(p))
            return p;
    }
    return std::string();
}

/**
 * The cgs frame script, parsed: one entry per frame -- `partIndex, ?, ?, ticks` (12 entries, durations 5/5/5/5, 50,
 * 3/3/3, 4/5/5, 80 at 1/60 s). `partIndex` selects one of four 32x32 cells (`_cgg.csv` places them at 0/32/64/96).
 */
struct FrameScript
{
    std::vector<int> part;
    std::vector<int> ticks;
    bool ok = false;
};

const FrameScript& frameScript()
{
    static FrameScript s = [] {
        FrameScript out;
        const std::string path = findInPack("battle_limit_crystal_cgs.csv");
        if (path.empty())
            return out;
        std::ifstream f(path);
        std::string line;
        while (std::getline(f, line))
        {
            std::istringstream in(line);
            std::string a, b, c, d;
            if (!std::getline(in, a, ','))
                continue;
            std::getline(in, b, ',');
            std::getline(in, c, ',');
            std::getline(in, d, ',');
            if (a.empty() || d.empty())
                continue;
            out.part.push_back(std::atoi(a.c_str()));
            out.ticks.push_back(std::max(1, std::atoi(d.c_str())));
        }
        out.ok = !out.part.empty();
        return out;
    }();
    return s;
}
}  // namespace

const std::string& BattleLbCrystal::spritePath()
{
    static std::string path = [] {
        for (const res::Dir& dir : kPackDirs)
        {
            const std::string p = std::string(dir) + "/battle_limit_crystal.png";
            if (ax::FileUtils::getInstance()->isFileExist(p))
                return p;
        }
        return std::string();
    }();
    return path;
}

void BattleLbCrystal::spawn(ax::Node* parent,
                            const ax::Vec2& from,
                            const std::function<ax::Vec2()>& destination,
                            const std::function<void()>& onLand)
{
    const std::string& path = spritePath();
    ax::Texture2D* texture  = path.empty() ? nullptr : ax::Director::getInstance()->getTextureCache()->addImage(path);
    if (texture == nullptr)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("LBCRYSTAL: texture '%s' did not resolve -- the landing still applies (no visual)",
                             path.empty() ? "(none)" : path.c_str()),
                   {{"logical", path.empty() ? "(none)" : path}, {"kind", "texture"}});
        if (onLand)
            onLand();
        return;
    }
    // ONE cell, not the 128x32 sheet (the operator's "four in a line"). The first cell is the crystal's first frame.
    ax::Sprite* crystal = ax::Sprite::createWithTexture(texture, ax::Rect(0.0f, 0.0f, kCell, kCell));
    if (crystal == nullptr)
    {
        if (onLand)
            onLand();
        return;
    }
    {
        // One line, once: the sheet's real size against the cell we take, so a regression back to the whole sheet
        // is visible in the log rather than only on screen.
        static bool said = false;
        if (!said)
        {
            said               = true;
            const ax::Size tex = texture->getContentSize();
            printf("LBCRYSTAL: '%s' is %.0fx%.0f -- drawing ONE %.0fx%.0f cell; %zu cgs frame(s)\n", path.c_str(),
                   tex.width, tex.height, kCell, kCell, frameScript().part.size());
        }
    }
    // `getRandom(-4,4)` per axis at the spawn (0x1b33430-0x1b33490), then z-order 1200 (0x1b33428).
    crystal->setPosition(from.x + ax::RandomHelper::random_int(-4, 4), from.y + ax::RandomHelper::random_int(-4, 4));
    if (parent != nullptr)
        parent->addChild(crystal, 1200);
    else
        printf("LBCRYSTAL: no parent layer -- the crystal has nowhere to fly\n");

    // THE ANIMATION -- the cgs's 12 frames, each `ticks` at 1/60 s. The client plays it as an EdgeAnime at scale 1.0
    // (`createItemAnime(..., 1.0)` 0x1b333e8); a frame is one 32x32 cell selected by the entry's part index.
    const FrameScript& script = frameScript();
    if (script.ok)
    {
        ax::Vector<ax::AnimationFrame*> frames;
        for (std::size_t i = 0; i < script.part.size(); ++i)
        {
            const int cell = std::min(3, std::max(0, script.part[i]));
            // `delayUnits` is in units of `delayPerUnit` (1.0 s here), so a frame's own tick count / 60 becomes
            // seconds.
            auto* frame = ax::AnimationFrame::create(
                ax::SpriteFrame::createWithTexture(texture, ax::Rect(cell * kCell, 0.0f, kCell, kCell)),
                static_cast<float>(script.ticks[i]) / 60.0f, ax::ValueMap{});
            frames.pushBack(frame);
        }
        crystal->runAction(ax::Animate::create(ax::Animation::create(frames, 1.0f, 1)));
    }
    else
        printf("LBCRYSTAL: no cgs next to '%s' -- the crystal is a still frame\n", path.c_str());

    playRecoveredSe("LB crystal", "se_battle_suction_crystal",
                    "BattleItemLimitBurstCrystal::initItemMove 0x1b33610 (SE 0x58 = 88)");

    // `getDropAction` 0x1b31564: a 50/50 LEFT-or-RIGHT fountain -- `judgePercent(50)` 0x1b315f0, magnitude
    // `getRandom(2+dy/30, 6+dy/30)` 0x1b315e0; the `JumpBy` height is the CONSTANT 100 (0x42c80000).
    constexpr float dy = 0.0f;
    const int sign     = ax::RandomHelper::random_int(0, 1) == 1 ? 1 : -1;
    const int mag      = ax::RandomHelper::random_int(2, 6);
    const float d1     = 0.3f + static_cast<float>(std::abs(mag)) * 0.00125f + 100.0f / 14.0f * 0.01f;
    printf("LBCRYSTAL: hop %+d x over height 100, %.2fs, dy=0\n", sign * mag, d1);
    const auto bounce = [sign](float secs, float dx, float dyLow, float height, float degrees) {
        return ax::Spawn::create(
            ax::JumpBy::create(
                secs, ax::Vec2(sign * dx, -dyLow - static_cast<float>(ax::RandomHelper::random_int(0, 2))), height, 1),
            ax::RotateBy::create(secs, degrees), nullptr);
    };
    auto* s1 = ax::Spawn::create(
        ax::EaseIn::create(ax::JumpBy::create(d1, ax::Vec2(sign * static_cast<float>(mag), -dy), 100.0f, 1), 1.5f),
        ax::RotateBy::create(d1, 270.0f), nullptr);
    auto* s2 = bounce(0.2f, 16.0f, 8.0f, 20.0f, 50.0f);
    auto* s3 = bounce(0.1f, 8.0f, 2.0f, 10.0f, 30.0f);
    auto* s4 = bounce(0.05f, 4.0f, 2.0f, 5.0f, 10.0f);

    // `BattleItem::update` 0x1b320cc: the move starts at **121 update ticks from creation**, so the pop and the
    // counter overlap. The host runs the pop, then the remainder of the 121 ticks, then launches.
    const float kIdle = 121.0f / 60.0f;
    const float kPop  = d1 + 0.35f;
    const float rest  = std::max(0.0f, kIdle - kPop);
    auto* wait        = ax::Sequence::create(
        s1, s2, s3, s4, ax::DelayTime::create(rest), ax::DelayTime::create(0.1f),
        // THE LAUNCH: `getDestPoint` 0x1b33714 resolves the destination's CURRENT effect-rect centre at this moment,
        // then `getMoveAction` 0x1b31908 flies there under `EaseIn(1.2)` with `min(distance, 0.4 s)`.
        ax::CallFunc::create([crystal, destination, onLand]() {
        const ax::Vec2 to    = destination ? destination() : crystal->getPosition();
        const float distance = crystal->getPosition().distance(to);
        const float duration = std::min(0.4f, distance / 1000.0f);
        crystal->runAction(
            ax::Sequence::create(ax::EaseIn::create(ax::MoveTo::create(std::max(duration, 0.05f), to), 1.2f),
                                 ax::CallFunc::create([crystal, onLand]() {
            playRecoveredSe("LB crystal", "se_battle_get_crystal_1",
                            "BattleItemLimitBurstCrystal::exitItemMove 0x1b33678 (SE 0x31 = 49)");
            if (onLand)
                onLand();
            crystal->removeFromParent();
        }),
                                 nullptr));
    }),
        nullptr);
    crystal->runAction(wait);
}
