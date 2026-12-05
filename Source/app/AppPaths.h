// AppPaths -- where the running executable, and therefore the app's own Content, actually is.
//
// One locator for both platforms: the Linux build tree and the Windows package both put Content/ next to the
// binary (the build tree's is a symlink to the source). Nothing here uses __FILE__, so a relative or
// backslash __FILE__ from MSVC cannot move the resource root.

#pragma once

#include <cstdlib>
#include <string>
#include <string_view>

namespace apppaths
{
/// The executable's full path; empty when the platform query fails.
std::string exePath();

/// The data root: `$FFBE_ROOT` (the directory holding the corpora) when set, else EMPTY. Read once per
/// process, so a static initialiser can use it. An unset root is a RELATIVE miss, never an absolute guess.
inline const std::string& dataRoot()
{
    static const std::string root = [] {
        const char* v = std::getenv("FFBE_ROOT");
        return (v != nullptr && *v != '\0') ? std::string(v) : std::string();
    }();
    return root;
}

/// `<dataRoot>/rel`, or `rel` unchanged when no root is set.
inline std::string dataPath(std::string_view rel)
{
    const std::string& root = dataRoot();
    if (root.empty())
        return std::string(rel);
    std::string out = root;
    if (out.back() != '/')
        out += '/';
    out.append(rel);
    return out;
}

/// The directory holding the executable, with a trailing separator; "./" when the query fails.
const std::string& exeDir();

/// The app's own Content directory: exeDir() + "Content/".
const std::string& contentDir();

/// Set an environment variable only when the caller has not. The packaged default for an engine-free reader,
/// which cannot resolve a logical path itself (ClientData's growth table).
void setEnvIfUnset(const char* name, const std::string& value);

/// Set an environment variable, overwriting any existing value (the probe knobs need this).
void setEnv(const char* name, const std::string& value);
}  // namespace apppaths
