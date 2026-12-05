// BattleBg.cpp -- see the header for the recovered grammar and provenance.

#include "BattleBg.h"
#include "core/Log.h"

#include "HostData.h"  // resolveBattleBgFile (the F_BATTLE_BG_MST pack resolver)
#include "ss5/SS5Player.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace
{
std::vector<std::string> splitOn(const std::string& s, char sep)
{
    std::vector<std::string> out;
    std::string cur;
    for (char c : s)
    {
        if (c == sep)
        {
            out.push_back(cur);
            cur.clear();
        }
        else
            cur.push_back(c);
    }
    out.push_back(cur);
    return out;
}
}  // namespace

namespace BattleBg
{
std::size_t startLayers(const std::string& tag,
                        ax::Node* parent,
                        float canvasW,
                        float anchorTopY,
                        float texH,
                        const std::string& spec,
                        int baseZ)
{
    if (parent == nullptr || spec.empty())
        return 0;
    const auto hash = spec.find('#');
    if (hash == std::string::npos)
    {
        printf("%s: SS5 bg spec '%s' has no '#'; not started\n", tag.c_str(), spec.c_str());
        return 0;
    }
    const std::string path = resolveBattleBgFile(spec.substr(0, hash));
    if (path.empty())
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("%s: SS5 bg file '%s' UNRESOLVED; not started", tag.c_str(), spec.substr(0, hash).c_str()),
                   {{"logical", spec.substr(0, hash)}, {"kind", "ss5_bg"}});
        return 0;
    }
    // The .ssbp's embedded imageBaseDir is the CONVERTER's path, not the pack's; name the ssbp's own directory
    // explicitly, or a Windows build looks for the Linux conversion path and the texture comes back null.
    std::string ssbpDir = path;
    if (const auto cut = ssbpDir.find_last_of("/\\"); cut != std::string::npos)
        ssbpDir.resize(cut + 1);
    else
        ssbpDir.clear();

    // The client's placement: `setBg` passes (canvasW/2, row.y + texH/2) in top-left layout space, and
    // `setBattleBgEffect` adds the spec's Y_OFFSET; the host uses y-up SCENE space and cancels the parent's position.
    auto* resman        = ss::ResourceManager::getInstance();
    std::size_t started = 0;
    for (const auto& layerSpec : splitOn(spec.substr(hash + 1), '&'))
    {
        const auto tokens = splitOn(layerSpec, ',');
        if (tokens.size() < 2 || tokens[0].empty() || tokens[1].empty())
        {
            printf("%s: SS5 bg layer '%s' is malformed; skipped\n", tag.c_str(), layerSpec.c_str());
            continue;
        }
        const int layerOffset = tokens.size() > 2 && !tokens[2].empty() ? std::atoi(tokens[2].c_str()) : 0;
        const int yOffset     = tokens.size() > 3 && !tokens[3].empty() ? std::atoi(tokens[3].c_str()) : 0;

        resman->addDataWithKey(tokens[0], path, ssbpDir);
        ss::Player* p = ss::Player::create(resman);
        if (p == nullptr)
        {
            printf("%s: SS5 bg Player::create failed for '%s'\n", tag.c_str(), tokens[0].c_str());
            continue;
        }
        const float x = canvasW * 0.5f - parent->getPositionX();
        const float y = anchorTopY - texH * 0.5f - static_cast<float>(yOffset) - parent->getPositionY();
        p->setData(tokens[0]);
        p->play(tokens[1], 0, 0);
        p->setPosition(ax::Vec2(x, y));
        p->setLocalZOrder(baseZ + layerOffset);
        parent->addChild(p);
        ++started;
        // Both spaces, because a position without its space is not a number: these are PARENT-LOCAL, and
        // comparing them to world coordinates cost a session a wrong "calibration".
        printf(
            "%s: SS5 bg layer '%s' pack=%s z=%d local=(%.0f,%.0f) world=(%.0f,%.0f) maxFrame=%d texH=%.0f "
            "yOffset=%d\n",
            tag.c_str(), tokens[0].c_str(), tokens[1].c_str(), baseZ + layerOffset, x, y, x + parent->getPositionX(),
            y + parent->getPositionY(), p->getMaxFrame(), texH, yOffset);
    }
    printf("%s: SS5 bg: %zu layer(s) started from '%s' -> %s\n", tag.c_str(), started, spec.c_str(), path.c_str());
    return started;
}
}  // namespace BattleBg
