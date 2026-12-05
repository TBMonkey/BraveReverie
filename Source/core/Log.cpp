#include "Log.h"

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <mutex>
#include <string>
#include <unordered_map>

namespace logx
{
namespace
{

std::mutex g_mutex;
std::FILE* g_file   = nullptr;
Level g_console_min = Level::Info;
std::string g_last_console;  // the dedupe window: identical consecutive lines collapse to one count
int g_last_count = 0;
std::chrono::steady_clock::time_point g_last_time;
std::unordered_map<std::string, bool> g_seen;
constexpr int kDedupeSeconds = 5;

const char* name(Level lvl)
{
    switch (lvl)
    {
    case Level::Debug:
        return "debug";
    case Level::Info:
        return "info";
    case Level::Warn:
        return "warn";
    case Level::Error:
        return "error";
    }
    return "?";
}

const char* name(Cat cat)
{
    switch (cat)
    {
    case Cat::App:
        return "app";
    case Cat::Content:
        return "content";
    case Cat::Audio:
        return "audio";
    case Cat::Render:
        return "render";
    case Cat::Battle:
        return "battle";
    case Cat::Ui:
        return "ui";
    case Cat::Save:
        return "save";
    case Cat::Probe:
        return "probe";
    }
    return "?";
}

Level parse_level(const char* v, Level fallback)
{
    if (v == nullptr)
        return fallback;
    const std::string s(v);
    if (s == "debug")
        return Level::Debug;
    if (s == "info")
        return Level::Info;
    if (s == "warn" || s == "warning")
        return Level::Warn;
    if (s == "error")
        return Level::Error;
    return fallback;
}

// JSON needs only quote, backslash and the control bytes escaped; a Windows path's backslashes are the case
// that matters, and a \u form keeps the line valid for jq either way.
void write_escaped(std::string& out, std::string_view s)
{
    char buf[8];
    for (const char c : s)
    {
        switch (c)
        {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (static_cast<unsigned char>(c) < 0x20)
            {
                std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned char>(c));
                out += buf;
            }
            else
            {
                out += c;
            }
        }
    }
}

// UTC, with milliseconds: a log that moves with the wall clock's zone is not comparable between machines,
// and comparing runs is the whole point of the file.
std::string timestamp()
{
    const auto now      = std::chrono::system_clock::now();
    const auto ms       = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()) % 1000;
    const std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
#if defined(_WIN32)
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02d.%03d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                  tm.tm_hour, tm.tm_min, tm.tm_sec, static_cast<int>(ms.count()));
    return buf;
}

void console_line(const std::string& line)
{
    const auto now = std::chrono::steady_clock::now();
    if (line == g_last_console && now - g_last_time < std::chrono::seconds(kDedupeSeconds))
    {
        ++g_last_count;
        g_last_time = now;
        return;
    }
    if (g_last_count > 1)
        std::fprintf(stdout, "    (previous line repeated %d times)\n", g_last_count);
    g_last_console = line;
    g_last_count   = 1;
    g_last_time    = now;
    std::fprintf(stdout, "%s\n", line.c_str());
    std::fflush(stdout);
}

}  // namespace

void init(std::string_view path)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_console_min = parse_level(std::getenv("BOBS_LOG_LEVEL"), Level::Info);
    if (path.empty())
        return;
    g_file = std::fopen(std::string(path).c_str(), "a");
    if (g_file == nullptr)
        std::fprintf(stderr, "log: cannot open %s; console only\n", std::string(path).c_str());
}

void shutdown()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_last_count > 1)
        std::fprintf(stdout, "    (previous line repeated %d times)\n", g_last_count);
    g_last_count = 0;
    if (g_file != nullptr)
    {
        std::fclose(g_file);
        g_file = nullptr;
    }
}

void emit(Cat cat, Level lvl, std::string_view event, std::string_view msg, std::initializer_list<Field> fields)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    const std::string ts = timestamp();

    if (g_file != nullptr)
    {
        std::string json =
            "{\"ts\":\"" + ts + "\",\"level\":\"" + name(lvl) + "\",\"cat\":\"" + name(cat) + "\",\"event\":\"";
        write_escaped(json, event);
        json += "\",\"msg\":\"";
        write_escaped(json, msg);
        json += "\"";
        for (const Field& f : fields)
        {
            json += ",\"";
            write_escaped(json, f.key);
            json += "\":\"";
            write_escaped(json, f.value);
            json += "\"";
        }
        json += "}\n";
        std::fputs(json.c_str(), g_file);
        // Flushed per record, not on exit: the run that crashes is the run whose log matters, and a buffered
        // file loses exactly that one (found by piping a probe run through `head`, which SIGPIPEd it).
        std::fflush(g_file);
    }

    if (lvl < g_console_min)
        return;
    std::string line =
        ts.substr(11) + " [" + name(lvl) + "] [" + name(cat) + "] " + std::string(event) + ": " + std::string(msg);
    for (const Field& f : fields)
    {
        line += " ";
        line += f.key;
        line += "=";
        line += f.value;
    }
    console_line(line);
}

bool once(std::string_view key)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    const std::string k(key);
    if (g_seen.find(k) != g_seen.end())
        return false;
    g_seen[k] = true;
    return true;
}

std::string fmt(const char* format, ...)
{
    char stack[512];
    va_list args;
    va_start(args, format);
    const int n = std::vsnprintf(stack, sizeof(stack), format, args);
    va_end(args);
    if (n < 0)
        return {};
    if (static_cast<size_t>(n) < sizeof(stack))
        return std::string(stack, static_cast<size_t>(n));

    std::string big(static_cast<size_t>(n) + 1, '\0');
    va_start(args, format);
    std::vsnprintf(big.data(), big.size(), format, args);
    va_end(args);
    big.resize(static_cast<size_t>(n));
    return big;
}

}  // namespace logx
