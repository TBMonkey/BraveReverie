#include "AppPaths.h"

#include <cstdlib>

#if defined(_WIN32)
#    include <windows.h>
#else
#    include <unistd.h>
#endif

namespace
{
std::string queryExePath()
{
#if defined(_WIN32)
    wchar_t buf[32768] = {};
    const DWORD n      = ::GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(sizeof(buf) / sizeof(buf[0])));
    if (n == 0 || n >= sizeof(buf) / sizeof(buf[0]))
        return {};
    const int bytes = ::WideCharToMultiByte(CP_UTF8, 0, buf, static_cast<int>(n), nullptr, 0, nullptr, nullptr);
    if (bytes <= 0)
        return {};
    std::string out(static_cast<std::size_t>(bytes), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, buf, static_cast<int>(n), out.data(), bytes, nullptr, nullptr);
    return out;
#else
    char buf[4096]  = {};
    const ssize_t n = ::readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    return n > 0 ? std::string(buf, static_cast<std::size_t>(n)) : std::string();
#endif
}
}  // namespace

namespace apppaths
{
std::string exePath()
{
    return queryExePath();
}

const std::string& exeDir()
{
    static const std::string dir = [] {
        const std::string self = queryExePath();
        const auto cut         = self.find_last_of("/\\");
        if (cut == std::string::npos)
            return std::string("./");
        return self.substr(0, cut + 1);
    }();
    return dir;
}

const std::string& contentDir()
{
    static const std::string dir = exeDir() + "Content/";
    return dir;
}

void setEnvIfUnset(const char* name, const std::string& value)
{
    if (std::getenv(name) != nullptr)
        return;
    setEnv(name, value);
}

void setEnv(const char* name, const std::string& value)
{
#if defined(_WIN32)
    _putenv_s(name, value.c_str());
#else
    setenv(name, value.c_str(), 1);
#endif
}
}  // namespace apppaths
