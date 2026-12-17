#include "UiScreenRegistry.h"

#include "ClientSceneTable.h"
#include "UiScreenRouter.h"

void UiScreenRegistry::registerScreen(int sceneId, Factory factory)
{
    registerScreen(sceneId, nullptr, std::move(factory));
}

void UiScreenRegistry::registerScreen(int sceneId, const char* className, Factory factory)
{
    Entry entry;
    entry.factory = std::move(factory);
    if (className != nullptr && className[0] != '\0')
        entry.name = className;
    else if (const char* client = clientSceneClassName(sceneId))
        entry.name = client;
    _entries[sceneId] = std::move(entry);
}

std::unique_ptr<UiScreen> UiScreenRegistry::create(int sceneId) const
{
    const auto it = _entries.find(sceneId);
    if (it == _entries.end() || !it->second.factory)
        return nullptr;
    return it->second.factory();
}

bool UiScreenRegistry::implemented(int sceneId) const
{
    return _entries.find(sceneId) != _entries.end();
}

const char* UiScreenRegistry::nameFor(int sceneId) const
{
    const auto it = _entries.find(sceneId);
    if (it != _entries.end() && !it->second.name.empty())
        return it->second.name.c_str();
    return clientSceneClassName(sceneId);
}
