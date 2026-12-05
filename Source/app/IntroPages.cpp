#include "IntroPages.h"
#include "core/Log.h"

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>

#include "ClientText.h"
#include "Resolution.h"

namespace intro
{
namespace
{
constexpr const char* kMarker = "intro_seen.txt";
// One page, the operator's own artwork: `Content/underconstruction.png` (640x755). It carries the whole message,
// so this file has no copy of its own -- edit the image, not the code.
constexpr const char* kArt = "underconstruction.png";

std::string markerPath()
{
    return ax::FileUtils::getInstance()->getWritablePath() + kMarker;
}
}  // namespace

bool shouldShow()
{
    if (const char* forced = std::getenv("PROBE_INTRO"))
        return std::string(forced) != "0";
    const bool seen        = ax::FileUtils::getInstance()->isFileExist(markerPath());
    const std::string path = markerPath();
    if (seen)
        std::printf("INTRO: already shown on this install ('%s') -- delete it or set PROBE_INTRO=1 to see it again\n",
                    path.c_str());
    else
        std::printf("INTRO: not shown yet ('%s')\n", path.c_str());
    return !seen;
}

void markSeen()
{
    if (std::getenv("PROBE_INTRO") != nullptr)
    {
        std::printf("INTRO: PROBE_INTRO set -- the marker is not written, so this run does not consume the intro\n");
        return;
    }
    const std::string path = markerPath();
    if (ax::FileUtils::getInstance()->writeStringToFile(std::string("seen\n"), path))
        std::printf("INTRO: shown -- marker written to '%s'\n", path.c_str());
    else
        std::printf("INTRO: could not write the marker ('%s'); the page will show again\n", path.c_str());
}

ax::Node* makePages(std::function<void()> onDone)
{
    const float W = probeResW();
    const float H = probeResH();
    auto* root    = ax::Node::create();
    if (root == nullptr)
        return nullptr;
    root->setContentSize({W, H});
    // The home is already built BEHIND this overlay (the operator's framing: the scene loads, the page sits on top,
    // and clicking through reveals it), so there is no dim layer -- an opaque one hid the scene.
    root->setAnchorPoint({0.0f, 0.0f});
    root->setPosition({0.0f, 0.0f});

    auto* art = ax::Sprite::create(kArt);
    if (art == nullptr)
    {
        // Never a silent skip: the message IS the art, so a missing file is the whole screen missing.
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("INTRO: '%s' did not load (expected in Content/) -- the opening page is skipped", kArt),
                   {{"logical", kArt}, {"kind", "file"}});
        return nullptr;
    }
    const ax::Size size = art->getContentSize();
    art->setPosition({W * 0.5f, H * 0.5f});
    if (size.width > W)
        art->setScale(W / size.width);
    root->addChild(art);

    // The client's picture tutorial has no next/skip control (its BtnType is 0) and is touch-driven; ours follows
    // that interaction, with one line of our own so a first-time tester knows the screen responds.
    const float raster = ClientText::rasterSize(18.0f);
    auto* hint         = ax::Label::createWithTTF("Tap to continue", ClientText::defaultFontPath(), raster);
    if (hint == nullptr)
        hint = ax::Label::createWithSystemFont("Tap to continue", "sans-serif", raster);
    if (hint != nullptr)
    {
        ClientText::applyTo(hint, ClientText::defaultFontPath(), raster, /*wordWrap=*/false);
        hint->setScale(ClientText::designScale());
        hint->setAnchorPoint({0.5f, 0.5f});
        hint->setColor(ax::Color32(176, 196, 220, 255));
        hint->setPosition({W * 0.5f, H * 0.5f - size.height * 0.5f + 34.0f});
        root->addChild(hint);
    }

    auto* listener = ax::PointerEventListener::create();
    // The scene-graph hit test is the node's; a full-screen overlay claims the whole box explicitly instead of
    // relying on the plain Node's bounding box (which did not win the click over the screen underneath).
    listener->onPointerHitTest = [](ax::PointerEvent*, ax::Vec3*) { return true; };
    listener->onPointerDown    = [root, onDone](ax::PointerEvent*) -> bool {
        std::printf("INTRO: tap -> dismissing the page\n");
        if (onDone)
            onDone();
        // Dismiss HERE, not in the caller: the overlay owns its own lifetime, and an off-frame remove is what a
        // pointer callback needs (removing the node inline would destroy this listener mid-dispatch).
        root->setVisible(false);
        root->runAction(ax::RemoveSelf::create());
        return true;
    };
    // `GameScene::pushTutoScene` 0x1e89588 adds the page as a CHILD behind a full-screen MASK (`setMask`), and that
    // mask is what stops the tap reaching the screen below; the host's equivalent is the caller's input gate.
    root->getEventDispatcher()->addEventListenerWithSceneGraphPriority(listener, root);
    std::printf("INTRO: one page ('%s' %.0fx%.0f); tap to continue\n", kArt, size.width, size.height);
    return root;
}
}  // namespace intro
