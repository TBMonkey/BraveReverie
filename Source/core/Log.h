// Log -- one structured record per event, two sinks: a human console line and a JSONL file.
//
// The engine-free layer (`res`, the readers) is where a MISSING asset is discovered, so this module is
// dependency-free on purpose: no fmt, no spdlog, no Axmol. Everything a record needs is a level, a category,
// a STABLE event id and flat string fields, which is what makes the file queryable with jq.

#pragma once

#include <initializer_list>
#include <string>
#include <string_view>

namespace logx
{

enum class Level
{
    Debug,
    Info,
    Warn,
    Error
};

enum class Cat
{
    App,
    Content,
    Audio,
    Render,
    Battle,
    Ui,
    Save,
    Probe
};

struct Field
{
    std::string_view key;
    std::string_view value;
};

/// Open the sinks. An empty path means "console only"; the app passes `$BOBS_LOG` or a default.
void init(std::string_view path = {});
void shutdown();

/// One record. The console line is deduplicated by `dedupe_seconds`; the file keeps every record.
void emit(Cat cat, Level lvl, std::string_view event, std::string_view msg, std::initializer_list<Field> fields = {});

/// True only the FIRST time `key` is seen this session -- the missing-media case, which repeats per frame.
bool once(std::string_view key);

/// A printf-shaped formatter, so a converted call site keeps its message text verbatim.
[[nodiscard]] std::string fmt(const char* format, ...);

}  // namespace logx
