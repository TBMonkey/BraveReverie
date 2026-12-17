// UiScreenRegistry -- implemented host screens keyed by the client's scene id.
// The client's `GameSceneFactory::createGameScene(int)` is a 255-way switch; the host keeps a data-driven
// id -> factory table, and the generated ClientSceneTable names the ids the host has not implemented yet.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <unordered_map>

class UiScreen;

class UiScreenRegistry
{
public:
    using Factory = std::function<std::unique_ptr<UiScreen>()>;

    void registerScreen(int sceneId, Factory factory);
    void registerScreen(int sceneId, const char* className, Factory factory);
    /** A new screen for `sceneId`, or null when no host screen is registered. Caller owns it. */
    std::unique_ptr<UiScreen> create(int sceneId) const;

    bool implemented(int sceneId) const;
    /** The registered screen name, else the client class name, else null. */
    const char* nameFor(int sceneId) const;
    int registeredCount() const { return static_cast<int>(_entries.size()); }

private:
    struct Entry
    {
        Factory factory;
        std::string name;
    };

    std::unordered_map<int, Entry> _entries;
};
