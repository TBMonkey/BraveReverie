/****************************************************************************
 Copyright (c) 2017-2018 Xiamen Yaji Software Co., Ltd.
 Copyright (c) 2019-present Axmol Engine contributors (see AUTHORS.md).

 https://axmol.dev/

 Permission is hereby granted, free of charge, to any person obtaining a copy
 of this software and associated documentation files (the "Software"), to deal
 in the Software without restriction, including without limitation the rights
 to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 copies of the Software, and to permit persons to whom the Software is
 furnished to do so, subject to the following conditions:

 The above copyright notice and this permission notice shall be included in
 all copies or substantial portions of the Software.

 THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 THE SOFTWARE.
 ****************************************************************************/

#include "AppDelegate.h"

#include "MainScene.h"
#include "AppPaths.h"
#include "res/ResourceProvider.h"
#include "core/Log.h"         // the structured stream (BOBS_LOG=...)
#include "state/Authority.h"  // PROBE_MODE=authority: the one writer, headless

#include "axmol/2d/FontFreeType.h"  // FontFreeType::getFTLibrary() for the CFF hinting-engine hook below
#include "axmol/platform/FileUtils.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include "ft2build.h"  // the FreeType public headers (axmol/3rdparty adds them to the path)
#include FT_FREETYPE_H
#include FT_DRIVER_H  // FT_HINTING_ADOBE / FT_HINTING_FREETYPE
#include FT_MODULE_H  // FT_Property_Set

// The client ships FreeType 2.5.5 (FT_New_Library 0x2b954ec) against axmol's 2.14.3; `FT_Property_Set` with
// FT_HINTING_ADOBE + no-stem-darkening approximates its CFF glyphs. Knobs: `PROBE_CFF_HINTING`, `PROBE_CFF_NOSTEM`.
static void applyFreeTypeCffHinting()
{
    // Every knob is independent, so the guard tests them all -- the first version returned early unless a CFF
    // one was set, which silently disabled the TrueType interpreter A/B below (measured: zero knob lines).
    const char* which     = std::getenv("PROBE_CFF_HINTING");
    const char* nostem    = std::getenv("PROBE_CFF_NOSTEM");
    const char* tt        = std::getenv("PROBE_TT_INTERPRETER");
    const bool wantWhich  = (which != nullptr && *which != 0);
    const bool wantNostem = (nostem != nullptr && *nostem != 0 && std::string(nostem) != "0");
    const bool wantTt     = (tt != nullptr && *tt != 0);
    if (!wantWhich && !wantNostem && !wantTt)
        return;

    FT_Library lib = ax::FontFreeType::getFTLibrary();
    if (lib == nullptr)
    {
        printf("PROBE_FT: no FreeType library\n");
        return;
    }
    if (wantWhich)
    {
        const bool adobe = std::string(which) != "freetype";
        FT_Int engine    = adobe ? FT_HINTING_ADOBE : FT_HINTING_FREETYPE;
        FT_Error e       = FT_Property_Set(lib, "cff", "hinting-engine", &engine);
        printf("PROBE_CFF: cff hinting-engine=%s -> err=%d\n", adobe ? "ADOBE" : "FREETYPE", e);
    }
    if (wantNostem)
    {
        FT_Bool on = 1;
        FT_Error e = FT_Property_Set(lib, "cff", "no-stem-darkening", &on);
        printf("PROBE_CFF: cff no-stem-darkening=1 -> err=%d\n", e);
    }

    // The TrueType interpreter is the AA lever: both engines load `FT_LOAD_RENDER|NO_AUTOHINT` (client 0x2b68998,
    // FontFreeType.cpp:496), but 2.5.5 picks the v35 hinter and 2.14.3 the v40 -- `PROBE_TT_INTERPRETER=35|40`.
    if (wantTt)
    {
        FT_UInt want    = static_cast<FT_UInt>(std::atoi(tt));
        FT_Error setErr = FT_Property_Set(lib, "truetype", "interpreter-version", &want);
        FT_UInt got     = 0;
        FT_Error gotErr = FT_Property_Get(lib, "truetype", "interpreter-version", &got);
        printf("PROBE_TT: truetype interpreter-version set %u -> err=%d; read back %u (err=%d)\n", want, setErr, got,
               gotErr);
    }
}

#define USE_VR_RENDERER  0
#define USE_AUDIO_ENGINE 1

#if USE_AUDIO_ENGINE
#    include "axmol/audio/AudioEngine.h"
#endif

#if USE_VR_RENDERER && defined(AX_ENABLE_VR)
#    if defined(AX_ENABLE_OPENXR)
#        include "axmol/vr/VRSceneCompositor.h"
#    endif
#    include "axmol/vr/VRPreviewSceneCompositor.h"
#endif

using namespace ax;

static ax::Size designResolutionSize = ax::Size(720, 1280);

AppDelegate::AppDelegate() {}

AppDelegate::~AppDelegate()
{
    logx::shutdown();
}

// The engine's resource root is the CWD on Linux and the exe's Content on Windows; add the app's own Content/
// from the executable, not __FILE__ (a package has no source tree).
static void addAppContentSearchPath()
{
    const std::string& content = apppaths::contentDir();
    auto* fu                   = FileUtils::getInstance();
    if (!fu->isDirectoryExist(content))
        return;
    fu->addSearchPath(content);
    printf("RES: content root added to the search paths: %s\n", content.c_str());
}

// if you want a different context, modify the value of contextAttrs
// it will affect all platforms
void AppDelegate::applicationWillLaunch()
{
    addAppContentSearchPath();  // before any label, atlas or cue resolves a bare name
    // OURS: force GL -- the fork's base compiles Vulkan alongside GL and prefers it, and the swapchain faults
    // under Xvfb. The pin is GL-only, so this is a no-op there (headless-rendering requirement, not a gap).
    GraphicsCore::setPreferredBackend(rhi::GraphicsBackend::OpenGL);

    // Template knobs, commented out: the driver preference (default Auto) and timestamped log colouring.
    // GraphicsCore::setPreferredBackend(GraphicsBackend::Auto);
    setLogFmtFlag(ax::LogFmtFlag::Full);

    // Register Vulkan interop for OpenXR support, if available. This allows the engine to share Vulkan resources with
    // external APIs. if AX_ENABLE_OPENXR or AX_ENABLE_VK is not defined, this call is no-op.
    registerVulkanInterop("BraveReverie"sv);

    // set vulkan min android api level, 31 for Android 12
    // refer: https://developer.android.com/tools/releases/platforms
    GraphicsCore::setVulkanMinAndroidApiLevel(31);

    // set app context attributes: red,green,blue,alpha,depth,stencil,multisamplesCount
    // powerPreference only affect when RHI backend is D3D
    ContextAttrs contextAttrs = {.powerPreference = PowerPreference::HighPerformance};

    // Template knobs, commented out: V-Sync (on since axmol 2.2) and high-DPI scaling (non-Windows only).
    // contextAttrs.vsync = false;
#if AX_TARGET_PLATFORM != AX_PLATFORM_WIN32
    contextAttrs.renderScaleMode = RenderScaleMode::Physical;
#endif
    setContextAttrs(contextAttrs);

    // Sets preferred orientation
    const auto orientations = Device::getSupportedOrientations();
    if (bitmask::any(orientations, Device::OrientationMask::Landscape) &&
        bitmask::any(orientations, Device::OrientationMask::ReverseLandscape))
        Device::setPreferredOrientation(Device::Orientation::SensorLandscape);
    else if (bitmask::any(orientations, Device::OrientationMask::Portrait) &&
             bitmask::any(orientations, Device::OrientationMask::ReversePortrait))
        Device::setPreferredOrientation(Device::Orientation::SensorPortrait);
}

bool AppDelegate::applicationDidFinishLaunching()
{
    // `BOBS_LOG=<file>` is the structured stream (JSON per line, jq-queryable); `PROBE_LOG` below is the human
    // transcript. A run wants both: a person watches one, and the other answers "what was missing".
    if (const char* jsonl = std::getenv("BOBS_LOG"); jsonl && *jsonl)
    {
        const std::string path(jsonl);
        const auto cut = path.find_last_of("/\\");
        if (cut != std::string::npos)
            std::filesystem::create_directories(path.substr(0, cut));
        logx::init(path);
        logx::emit(logx::Cat::App, logx::Level::Info, "app.log.opened", "structured log opened", {{"path", path}});
    }

    // `PROBE_LOG=<file>`: our own printf to a file, so a packaged run's log survives a closed console. This is a
    // host instrument, not engine behaviour -- it lives here rather than patching the engine's EmbedConsole.
    if (const char* logPath = std::getenv("PROBE_LOG"); logPath && *logPath)
    {
        std::freopen(logPath, "w", stdout);
        std::freopen(logPath, "a", stderr);
        std::printf("PROBE_LOG: stdout/stderr -> %s\n", logPath);
        std::fflush(stdout);
    }
    // PROBE_MODE=authority: the Local Authority's headless probe (state/Authority). It never creates a window --
    // it applies the report named by PROBE_AUTHORITY_SPEC to PROBE_AUTHORITY_SAVE and exits with the verdict.
    if (const char* mode = std::getenv("PROBE_MODE"); mode && std::string(mode) == "authority")
        std::exit(state::runAuthorityProbe());
    // PROBE_MODE=equipauth: the equip command, headless (state/Authority). Same discipline.
    if (const char* mode = std::getenv("PROBE_MODE"); mode && std::string(mode) == "equipauth")
        std::exit(state::runEquipAuthorityProbe());

    // initialize director
    auto director   = Director::getInstance();
    auto renderView = director->getRenderView();
    if (!renderView)
    {
#if (AX_TARGET_PLATFORM == AX_PLATFORM_WIN32) || (AX_TARGET_PLATFORM == AX_PLATFORM_MAC) || \
    (AX_TARGET_PLATFORM == AX_PLATFORM_LINUX)
        renderView = RenderView::createWithRect(
            "BraveReverie", ax::Rect(0, 0, designResolutionSize.width, designResolutionSize.height));
#else
        renderView = RenderView::create("BraveReverie");
#endif
        director->setRenderView(renderView);
    }
#if USE_VR_RENDERER && defined(AX_ENABLE_VR)
#    if defined(AX_ENABLE_OPENXR)
    // openxr is enabled, use the VRSceneCompositor for true VR rendering with headset support.
    renderView->setSceneCompositor(std::make_unique<VRSceneCompositor>());
#    else
    // For debug purposes, we can use a VR preview scene compositor to simulate VR rendering on desktop platforms.
    renderView->setSceneCompositor(std::make_unique<VRPreviewSceneCompositor>());
#    endif
#endif

    // turn on display FPS
    director->setStatsDisplay(true);

    // set FPS. the default value is 1.0/60 if you don't call this
    director->setAnimationInterval(1.0f / 60);

    // Set the design resolution
    renderView->setDesignResolutionSize(designResolutionSize.width, designResolutionSize.height,
                                        ResolutionPolicy::SHOW_ALL);

    // create a scene. it's an autorelease object
    applyFreeTypeCffHinting();  // before ANY label exists: glyph rasterisation happens at creation time

    res::Provider::instance().init();

    // Engine-free readers (ClientData) cannot call the provider; hand them the packaged physical path once.
    {
        const std::string data = res::dir("ffbe");
        if (data != "ffbe")
            apppaths::setEnvIfUnset("PROBE_UNIT_GROWTH", res::file(data, "unit_growth.tsv"));
    }

    // PROVENANCE, before anything else runs: every wrong conclusion in this project came from a run measuring
    // something other than what the reader believed (wrong tree, pin instead of patched, swallowed flag).
    {
        const std::string bin = apppaths::exePath();
        const char* build     = std::getenv("PROBE_BUILD_TREE");
        std::printf("PROBE_ORIGIN: binary=%s\n", bin.empty() ? "?" : bin.c_str());
        if (build && *build)
            std::printf("PROBE_ORIGIN: engine=%s\n", build);
        std::printf("PROBE_ORIGIN: packs=%zu\n", res::Provider::instance().packs().size());
        std::fflush(stdout);
    }
    if (const char* readPath = std::getenv("PROBE_RES_READ"); readPath && *readPath)
    {
        std::vector<uint8_t> bytes;
        if (res::Provider::instance().read(readPath, bytes))
        {
            std::printf("RES_READ: %s (%zu bytes)\n", readPath, bytes.size());
        }
        else
        {
            std::printf("RES_READ: %s MISS\n", readPath);
        }
    }

    auto scene = utils::createInstance<MainScene>();

    // run
    director->runWithScene(scene);

    return true;
}

// This function will be called when the app is inactive. Note, when receiving a phone call it is invoked.
void AppDelegate::applicationDidEnterBackground()
{
    Director::getInstance()->deactivate();

#if USE_AUDIO_ENGINE
    AudioEngine::pauseAll();
#endif
}

// this function will be called when the app is active again
void AppDelegate::applicationWillEnterForeground()
{
    Director::getInstance()->activate();

#if USE_AUDIO_ENGINE
    AudioEngine::resumeAll();
#endif
}

void AppDelegate::applicationWillQuit() {}
