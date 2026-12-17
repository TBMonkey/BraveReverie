#include "UiEffectLayer.h"

#include <algorithm>
#include <cstdio>
#include <vector>

#include "EffekseerAxmol.h"
#include "core/Log.h"
#include "res/ResourceProvider.h"

#include "axmol/base/Logging.h"

namespace fx
{
namespace
{
std::vector<UiEffectLayer*>& liveLayers()
{
    static std::vector<UiEffectLayer*> layers;
    return layers;
}

// ONE process-wide manager shared by every UI effect layer: the shader compile is attempted once per run.
efk::EffectManager* s_manager = nullptr;
ax::Size s_managerDesignSize  = {0.0f, 0.0f};

efk::EffectManager* uiManager(const ax::Size& designSize)
{
    if (s_manager != nullptr)
        return s_manager;
    // Known NVIDIA GPU-particle shader-compile noise dumps ~800 lines at ERROR; these effects are CPU-rendered,
    // so silence only this creation call and restore the log level right after.
    const ax::LogLevel previous = ax::getLogLevel();
    ax::setLogLevel(ax::LogLevel::Silent);
    s_manager = efk::EffectManager::create(designSize);
    ax::setLogLevel(previous);
    if (s_manager != nullptr)
        s_managerDesignSize = designSize;
    return s_manager;
}

void registerLayer(UiEffectLayer* layer)
{
    liveLayers().push_back(layer);
}

void unregisterLayer(UiEffectLayer* layer)
{
    auto& live = liveLayers();
    live.erase(std::remove(live.begin(), live.end(), layer), live.end());
}
}  // namespace

UiEffectLayer* UiEffectLayer::create(const std::string& efkLogical,
                                     ax::Node* layer,
                                     const ax::Vec2& pos,
                                     float scale,
                                     const ax::Size& designSize)
{
    auto* out = new UiEffectLayer();
    if (!out->init(efkLogical, layer, pos, scale, designSize))
    {
        delete out;
        return nullptr;
    }
    return out;
}

UiEffectLayer::~UiEffectLayer()
{
    unregisterLayer(this);
    if (_emitter != nullptr)
    {
        _emitter->removeFromParent();
        _emitter = nullptr;
    }
}

bool UiEffectLayer::init(const std::string& efkLogical,
                         ax::Node* layer,
                         const ax::Vec2& pos,
                         float scale,
                         const ax::Size& designSize)
{
    if (layer == nullptr || designSize.width <= 0.0f || designSize.height <= 0.0f)
        return false;
    const std::string path = res::path(efkLogical);
    if (path.empty() || !ax::FileUtils::getInstance()->isFileExist(path))
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("UIFX: '%s' is MISSING from the pack", efkLogical.c_str()),
                   {{"logical", efkLogical}, {"kind", "effect_asset"}});
        return false;
    }
    const auto slash      = path.find_last_of('/');
    const std::string dir = slash == std::string::npos ? std::string() : path.substr(0, slash + 1);
    if (!dir.empty())
    {
        // The effect's own directory (and its parent, for `../effect_resource/...`) must be a search path or
        // Effekseer's FileInterface cannot open its relative texture/model references.
        ax::FileUtils::getInstance()->addSearchPath(dir);
        ax::FileUtils::getInstance()->addSearchPath(dir + "../");
    }
    efk::EffectManager* manager = uiManager(designSize);
    if (manager == nullptr)
    {
        std::printf("UIFX: EffectManager::create failed for %s\n", path.c_str());
        return false;
    }
    if (designSize.width != s_managerDesignSize.width || designSize.height != s_managerDesignSize.height)
        std::printf("UIFX: shared EffectManager was built for %.0fx%.0f, layer asked for %.0fx%.0f\n",
                    s_managerDesignSize.width, s_managerDesignSize.height, designSize.width, designSize.height);
    efk::Effect* effect = efk::Effect::create(path, 1.0f);
    if (effect == nullptr)
    {
        std::printf("UIFX: Effect::create failed for %s\n", path.c_str());
        return false;
    }
    _emitter = efk::EffectEmitter::create(manager);
    if (_emitter == nullptr)
        return false;
    _emitter->setEffect(effect);
    _emitter->setPlayOnEnter(true);
    _emitter->setIsLooping(true);
    _emitter->setScale(scale);
    _emitter->setPosition(pos);
    layer->addChild(_emitter);
    registerLayer(this);
    std::printf("UIFX: '%s' attached at (%.1f,%.1f) scale %.4f on layer z %d\n", efkLogical.c_str(), pos.x, pos.y,
                scale, layer->getLocalZOrder());
    return true;
}

void UiEffectLayer::tick(float dtSeconds)
{
    if (s_manager != nullptr)
        s_manager->update(dtSeconds);
}

void UiEffectLayer::beginPass(const ax::SceneRenderState& state, float globalZOrder)
{
    if (s_manager != nullptr)
        s_manager->begin(state, globalZOrder);
}

void UiEffectLayer::endPass(const ax::SceneRenderState& state, float globalZOrder)
{
    if (s_manager != nullptr)
        s_manager->end(state, globalZOrder);
}

void UiEffectLayer::tickLive(float dtSeconds)
{
    if (!liveLayers().empty() && s_manager != nullptr)
        s_manager->update(dtSeconds);
}

void UiEffectLayer::beginLivePass(const ax::SceneRenderState& state, float globalZOrder)
{
    if (!liveLayers().empty() && s_manager != nullptr)
        s_manager->begin(state, globalZOrder);
}

void UiEffectLayer::endLivePass(const ax::SceneRenderState& state, float globalZOrder)
{
    if (!liveLayers().empty() && s_manager != nullptr)
        s_manager->end(state, globalZOrder);
}
}  // namespace fx
