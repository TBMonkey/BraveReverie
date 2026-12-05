// ResourceProvider -- logical content mounts over directory packs; the ZIP backend is a later mount.
// Game code asks for logical paths, never absolute ones. A trace records every lookup for the pack gate.

#pragma once

#include <cstdint>
#include <fstream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace res
{
struct PackInfo
{
    std::string id;
    int version = 0;
    std::string format;
    std::vector<std::string> requirements;
    int priority = 0;
    std::vector<std::string> provides;
    std::vector<std::string> overlays;
};

class Provider
{
public:
    static Provider& instance();

    bool init(std::string_view packsRoot = {});
    bool mount(std::string_view id, std::string_view base, int priority);
    bool open(std::string_view logical, std::string& out);
    bool read(std::string_view logical, std::vector<uint8_t>& out);
    bool exists(std::string_view logical);
    std::vector<std::string> list(std::string_view prefix);
    void unmount(std::string_view id);
    std::string resolve(std::string_view logical);
    std::string dir(std::string_view logical);

    /// Resolve `name` inside `logicalDir` in priority order; "" when no mount carries it. Replaces
    /// `dir(prefix) + "/" + name`, whose physical root hides a higher-priority pack's file and is never traced.
    std::string file(std::string_view logicalDir, std::string_view name);

    /// The logical prefix a physical directory belongs to, or "" when it is not inside a mount. The inverse of
    /// `dir()`, for the call sites that still hold a physical directory and are being migrated.
    std::string logicalOf(std::string_view physical) const;
    const std::vector<PackInfo>& packs() const { return _infos; }

private:
    struct Mount
    {
        PackInfo info;
        std::string root;
        std::unordered_set<std::string> files;
    };

    Provider() = default;
    bool scan(const std::string& root);
    bool addMount(PackInfo info, std::string root, std::unordered_set<std::string> files);
    const Mount* find(std::string_view logical) const;
    void trace(std::string_view op, std::string_view logical, bool hit, std::string_view pack);

    std::vector<Mount> _mounts;
    std::vector<PackInfo> _infos;
    std::ofstream _trace;
};
/// The physical path for a logical one. Input that cannot be a logical path (absolute, `..`, colon, doubled
/// separator) comes back unchanged and untraced; with no pack mounted a valid logical path is returned as itself.
std::string path(std::string_view logical);

/// The physical directory a single pack provides for a logical subtree (`cpk_extract/common_lang/unit`), or the
/// logical prefix unchanged when no pack owns it. A prefix must sit at or below one pack's `provides` entry, so a
/// broader prefix (`cpk_extract/apk`) deliberately does not resolve; a single file goes through `path`.
std::string dir(std::string_view logical);

/// `Provider::file`, as a free function.
std::string file(std::string_view logicalDir, std::string_view name);

/// The logical prefix behind a physical directory, or "" when it belongs to no mount.
std::string logicalOf(std::string_view physical);

/// A logical directory resolved on FIRST USE, not at static init: the mounts are installed during launch, after
/// namespace-scope objects are constructed. The value carries a trailing separator.
class Dir
{
public:
    explicit Dir(std::string_view logical);

    operator const std::string&() const;
    const std::string& str() const;
    const char* c_str() const;

private:
    std::string _logical;
    mutable std::string _value;
};

/// The `PROBE_*` override, else `path(logical)`. The fallback is resolved ONLY when no override is set, so an
/// override run cannot credit a pack with files it never served (the trace would otherwise record the default).
std::string envPath(const char* name, std::string_view logical);
}  // namespace res
