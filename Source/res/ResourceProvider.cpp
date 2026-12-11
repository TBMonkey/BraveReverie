// ResourceProvider.cpp -- directory mounts, the manifest and the lookup trace.
// Packing is a separate, data-side job; this side only reads the pack tree.

#include "res/ResourceProvider.h"

#include "AppPaths.h"
#include "core/Log.h"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iterator>
#include <set>
#include <system_error>
#include <utility>

namespace
{
namespace fs = std::filesystem;

bool validId(std::string_view id)
{
    if (id.empty())
    {
        return false;
    }
    for (char c : id)
    {
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-'))
        {
            return false;
        }
    }
    return true;
}

// STRICT mode (PROBE_STRICT_RES): an unresolved logical path aborts instead of falling back. Off by default so
// a partial corpus still runs; on, it turns "did we migrate every read?" from an opinion into a test.
bool strictEnabled()
{
    static const bool enabled = [] {
        const char* v = std::getenv("PROBE_STRICT_RES");
        return v != nullptr && *v != '\0' && std::string(v) != "0";
    }();
    return enabled;
}

bool validLogical(std::string_view logical)
{
    if (logical.empty() || logical.size() > 512)
    {

        return false;
    }
    if (logical.front() == '/' || logical.find('\\') != std::string_view::npos ||
        logical.find(':') != std::string_view::npos)
    {
        return false;
    }
    size_t begin = 0;
    while (begin <= logical.size())
    {
        const size_t end = logical.find('/', begin);
        const std::string_view part =
            logical.substr(begin, end == std::string_view::npos ? std::string_view::npos : end - begin);
        if (part.empty() || part == "." || part == "..")
        {
            return false;
        }
        for (char c : part)
        {
            if (static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) == 0x7f)
            {
                return false;
            }
        }
        if (end == std::string_view::npos)
        {
            break;
        }
        begin = end + 1;
    }
    return true;
}

class Json
{
public:
    explicit Json(std::string_view text) : _text(text) {}

    bool parsePack(res::PackInfo& info)
    {
        ws();
        if (!eat('{'))
        {
            return fail("expected an object");
        }
        ws();
        if (!eat('}'))
        {
            do
            {
                std::string key;
                if (!string(key) || !eat(':'))
                {
                    return false;
                }
                if (key == "id")
                {
                    if (!string(info.id))
                    {
                        return false;
                    }
                }
                else if (key == "version")
                {
                    if (!integer(info.version))
                    {
                        return false;
                    }
                }
                else if (key == "format")
                {
                    if (!string(info.format))
                    {
                        return false;
                    }
                }
                else if (key == "priority")
                {
                    if (!integer(info.priority))
                    {
                        return false;
                    }
                }
                else if (key == "requires")
                {
                    if (!stringArray(info.requirements))
                    {
                        return false;
                    }
                }
                else if (key == "provides")
                {
                    if (!stringArray(info.provides))
                    {
                        return false;
                    }
                }
                else if (key == "overlays")
                {
                    if (!stringArray(info.overlays))
                    {
                        return false;
                    }
                }
                else if (!skipValue())
                {
                    return false;
                }
                ws();
            } while (eat(','));
            if (!eat('}'))
            {
                return false;
            }
        }
        ws();
        if (_pos != _text.size())
        {
            return fail("trailing data");
        }
        if (!validId(info.id))
        {
            return fail("invalid id");
        }
        if (info.format != "directory" && info.format != "zip")
        {
            return fail("invalid format");
        }
        if (info.version < 1 || info.priority < 0)
        {
            return fail("invalid version or priority");
        }
        for (const auto& req : info.requirements)
        {
            if (!validId(req) || req == info.id)
            {
                return fail("invalid requires entry");
            }
        }
        return true;
    }

    const std::string& error() const { return _error; }

private:
    bool fail(const char* what)
    {
        if (_error.empty())
        {
            _error = std::string(what) + " at byte " + std::to_string(_pos);
        }
        return false;
    }

    void ws()
    {
        while (_pos < _text.size() && std::isspace(static_cast<unsigned char>(_text[_pos])))
        {
            ++_pos;
        }
    }

    bool eat(char c)
    {
        ws();
        if (_pos < _text.size() && _text[_pos] == c)
        {
            ++_pos;
            return true;
        }
        return false;
    }

    bool string(std::string& out)
    {
        ws();
        if (!eat('"'))
        {
            return fail("expected a string");
        }
        out.clear();
        while (_pos < _text.size())
        {
            const char c = _text[_pos++];
            if (c == '"')
            {
                return true;
            }
            if (c != '\\')
            {
                if (static_cast<unsigned char>(c) < 0x20)
                {
                    return fail("control character in a string");
                }
                out.push_back(c);
                continue;
            }
            if (_pos >= _text.size())
            {
                return fail("unterminated escape");
            }
            const char e = _text[_pos++];
            switch (e)
            {
            case '"':
            case '\\':
            case '/':
                out.push_back(e);
                break;
            case 'b':
                out.push_back('\b');
                break;
            case 'f':
                out.push_back('\f');
                break;
            case 'n':
                out.push_back('\n');
                break;
            case 'r':
                out.push_back('\r');
                break;
            case 't':
                out.push_back('\t');
                break;
            case 'u':
            {
                unsigned code = 0;
                for (int i = 0; i < 4; ++i)
                {
                    if (_pos >= _text.size())
                    {
                        return fail("short unicode escape");
                    }
                    const char h = _text[_pos++];
                    code <<= 4;
                    if (h >= '0' && h <= '9')
                    {
                        code |= static_cast<unsigned>(h - '0');
                    }
                    else if (h >= 'a' && h <= 'f')
                    {
                        code |= static_cast<unsigned>(h - 'a' + 10);
                    }
                    else if (h >= 'A' && h <= 'F')
                    {
                        code |= static_cast<unsigned>(h - 'A' + 10);
                    }
                    else
                    {
                        return fail("bad unicode escape");
                    }
                }
                if (code <= 0x7f)
                {
                    out.push_back(static_cast<char>(code));
                }
                else if (code <= 0x7ff)
                {
                    out.push_back(static_cast<char>(0xc0 | (code >> 6)));
                    out.push_back(static_cast<char>(0x80 | (code & 0x3f)));
                }
                else
                {
                    out.push_back(static_cast<char>(0xe0 | (code >> 12)));
                    out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3f)));
                    out.push_back(static_cast<char>(0x80 | (code & 0x3f)));
                }
                break;
            }
            default:
                return fail("unknown escape");
            }
        }
        return fail("unterminated string");
    }

    bool integer(int& out)
    {
        ws();
        const char* first = _text.data() + _pos;
        const char* last  = _text.data() + _text.size();
        const auto result = std::from_chars(first, last, out);
        if (result.ec != std::errc())
        {
            return fail("expected an integer");
        }
        _pos += static_cast<size_t>(result.ptr - first);
        return true;
    }

    bool stringArray(std::vector<std::string>& out)
    {
        ws();
        if (!eat('['))
        {
            return fail("expected an array");
        }
        ws();
        if (eat(']'))
        {
            return true;
        }
        do
        {
            std::string value;
            if (!string(value))
            {
                return false;
            }
            out.push_back(std::move(value));
            ws();
        } while (eat(','));
        return eat(']');
    }

    bool skipValue()
    {
        ws();
        if (_pos >= _text.size())
        {
            return fail("expected a value");
        }
        const char c = _text[_pos];
        if (c == '"')
        {
            std::string ignored;
            return string(ignored);
        }
        if (c == '{')
        {
            ++_pos;
            ws();
            if (eat('}'))
            {
                return true;
            }
            do
            {
                std::string key;
                if (!string(key) || !eat(':'))
                {
                    return false;
                }
                if (!skipValue())
                {
                    return false;
                }
                ws();
            } while (eat(','));
            return eat('}');
        }
        if (c == '[')
        {
            ++_pos;
            ws();
            if (eat(']'))
            {
                return true;
            }
            do
            {
                if (!skipValue())
                {
                    return false;
                }
                ws();
            } while (eat(','));
            return eat(']');
        }
        if (c == 't' && _text.substr(_pos, 4) == "true")
        {
            _pos += 4;
            return true;
        }
        if (c == 'f' && _text.substr(_pos, 5) == "false")
        {
            _pos += 5;
            return true;
        }
        if (c == 'n' && _text.substr(_pos, 4) == "null")
        {
            _pos += 4;
            return true;
        }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c)))
        {
            while (_pos < _text.size())
            {
                const char d = _text[_pos];
                if (std::isdigit(static_cast<unsigned char>(d)) || d == '-' || d == '+' || d == '.' || d == 'e' ||
                    d == 'E')
                {
                    ++_pos;
                }
                else
                {
                    break;
                }
            }
            return true;
        }
        return fail("unsupported value");
    }

    std::string_view _text;
    size_t _pos = 0;
    std::string _error;
};

bool parsePackFile(const fs::path& path, res::PackInfo& info, std::string& error)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
    {
        error = "cannot open " + path.string();
        return false;
    }
    const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    Json json(text);
    if (!json.parsePack(info))
    {
        error = path.string() + ": " + json.error();
        return false;
    }
    return true;
}

bool loadManifest(const fs::path& path, std::unordered_set<std::string>& files, std::string& error)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
    {
        error = "cannot open " + path.string();
        return false;
    }
    std::string line;
    int lineno = 0;
    while (std::getline(file, line))
    {
        ++lineno;
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        if (line.empty() || line.front() == '#')
        {
            continue;
        }
        const size_t first  = line.find('\t');
        const size_t second = first == std::string::npos ? std::string::npos : line.find('\t', first + 1);
        if (first == std::string::npos || second == std::string::npos ||
            line.find('\t', second + 1) != std::string::npos)
        {
            error = path.string() + ":" + std::to_string(lineno) + ": expected sha256, bytes, logical";
            return false;
        }
        const std::string logical = line.substr(second + 1);
        if (!validLogical(logical))
        {
            error = path.string() + ":" + std::to_string(lineno) + ": invalid logical path";
            return false;
        }
        if (!files.insert(logical).second)
        {
            error = path.string() + ":" + std::to_string(lineno) + ": duplicate logical path";
            return false;
        }
    }
    if (files.empty())
    {
        error = path.string() + ": empty manifest";
        return false;
    }
    return true;
}

bool loadPack(const fs::path& packDir, res::PackInfo& info, std::unordered_set<std::string>& files, std::string& error)
{
    if (!parsePackFile(packDir / "pack.json", info, error))
    {
        return false;
    }
    return loadManifest(packDir / "MANIFEST.tsv", files, error);
}

fs::path findPacksRoot()
{
    if (const char* env = std::getenv("PROBE_PACKS"); env && *env)
    {
        return fs::absolute(fs::path(env));
    }
    // A package keeps the packs beside the executable; a dev run walks up from the CWD as before.
    for (const char* leaf : {"content/packs", "Content/packs", "packs"})
    {
        const fs::path candidate = fs::path(apppaths::exeDir()) / leaf;
        std::error_code ec;
        if (fs::is_directory(candidate, ec))
        {
            return candidate;
        }
    }
    fs::path base = fs::current_path();
    for (int i = 0; i < 8; ++i)
    {
        const fs::path candidate = base / "content" / "packs";
        std::error_code ec;
        if (fs::is_directory(candidate, ec))
        {
            return candidate;
        }
        if (!base.has_parent_path())
        {
            break;
        }
        base = base.parent_path();
    }
    return {};
}
}  // namespace

namespace res
{
Provider& Provider::instance()
{
    static Provider provider;
    return provider;
}

bool Provider::init(std::string_view packsRoot)
{
    _mounts.clear();
    _infos.clear();
    if (const char* tracePath = std::getenv("PROBE_TRACE"); tracePath && *tracePath)
    {
        _trace.open(tracePath, std::ios::trunc);
        if (_trace)
        {
            logx::emit(logx::Cat::Content, logx::Level::Debug, "content.trace.opened", "lookup trace opened",
                       {{"path", tracePath}});
        }
    }
    const fs::path root = packsRoot.empty() ? findPacksRoot() : fs::absolute(fs::path(std::string(packsRoot)));
    if (root.empty())
    {
        // The case a fresh clone hits: a REPORT with the fix, not a shrug, and a record a machine can find again.
        logx::emit(logx::Cat::Content, logx::Level::Warn, "content.root.missing",
                   "no packs root; the provider is idle and every lookup will miss",
                   {{"fix", "set PROBE_PACKS, or place content/packs beside the binary"}});
        return false;
    }
    logx::emit(logx::Cat::Content, logx::Level::Info, "content.root.found", "packs root resolved",
               {{"root", root.string()}});
    return scan(root.string());
}

bool Provider::scan(const std::string& root)
{
    std::error_code ec;
    fs::directory_iterator it(root, ec);
    if (ec)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.scan.failed", "cannot scan the packs root",
                   {{"root", root}, {"error", ec.message()}});
        return false;
    }
    for (const auto& entry : it)
    {
        if (!entry.is_directory())
        {
            continue;
        }
        const fs::path packDir = entry.path();
        if (!fs::is_regular_file(packDir / "pack.json"))
        {
            continue;
        }
        PackInfo info;
        std::unordered_set<std::string> files;
        std::string error;
        if (!loadPack(packDir, info, files, error))
        {
            logx::emit(logx::Cat::Content, logx::Level::Warn, "content.pack.skipped", error,
                       {{"dir", packDir.string()}});
            continue;
        }
        if (info.format != "directory")
        {
            logx::emit(logx::Cat::Content, logx::Level::Warn, "content.pack.skipped",
                       "the pack's format is not mounted yet", {{"dir", packDir.string()}, {"format", info.format}});
            continue;
        }
        if (std::any_of(_mounts.begin(), _mounts.end(), [&](const Mount& m) { return m.info.id == info.id; }))
        {
            logx::emit(logx::Cat::Content, logx::Level::Warn, "content.pack.skipped", "duplicate pack id",
                       {{"dir", packDir.string()}, {"id", info.id}});
            continue;
        }
        addMount(std::move(info), packDir.string(), std::move(files));
    }

    bool dropped = true;
    while (dropped)
    {
        dropped = false;
        std::unordered_set<std::string> current;
        for (const auto& mount : _mounts)
        {
            current.insert(mount.info.id);
        }
        const auto before = _mounts.size();
        _mounts.erase(std::remove_if(_mounts.begin(), _mounts.end(),
                                     [&](const Mount& mount) {
            for (const auto& req : mount.info.requirements)
            {
                if (current.find(req) == current.end())
                {
                    logx::emit(logx::Cat::Content, logx::Level::Warn, "content.pack.skipped",
                               "a required pack is not mounted", {{"id", mount.info.id}, {"requires", req}});
                    return true;
                }
            }
            return false;
        }),
                      _mounts.end());
        if (_mounts.size() != before)
        {
            dropped = true;
        }
    }
    std::stable_sort(_mounts.begin(), _mounts.end(),
                     [](const Mount& a, const Mount& b) { return a.info.priority > b.info.priority; });
    _infos.clear();
    for (const auto& mount : _mounts)
    {
        _infos.push_back(mount.info);
    }
    logx::emit(logx::Cat::Content, logx::Level::Info, "content.mounted", "packs mounted",
               {{"count", std::to_string(_mounts.size())}});
    return !_mounts.empty();
}

bool Provider::addMount(PackInfo info, std::string root, std::unordered_set<std::string> files)
{
    const std::string id = info.id;
    const int priority   = info.priority;
    const size_t count   = files.size();
    std::string reqText;
    for (const auto& req : info.requirements)
    {
        if (!reqText.empty())
        {
            reqText += ",";
        }
        reqText += req;
    }
    _mounts.push_back({std::move(info), std::move(root), std::move(files)});
    std::stable_sort(_mounts.begin(), _mounts.end(),
                     [](const Mount& a, const Mount& b) { return a.info.priority > b.info.priority; });
    _infos.clear();
    for (const auto& mount : _mounts)
    {
        _infos.push_back(mount.info);
    }
    logx::emit(
        logx::Cat::Content, logx::Level::Info, "content.mount", "pack mounted",
        {{"id", id}, {"priority", std::to_string(priority)}, {"files", std::to_string(count)}, {"requires", reqText}});
    return true;
}

bool Provider::mount(std::string_view id, std::string_view base, int priority)
{
    PackInfo info;
    std::unordered_set<std::string> files;
    std::string error;
    if (!loadPack(fs::path(std::string(base)), info, files, error))
    {
        logx::emit(logx::Cat::Content, logx::Level::Warn, "content.mount.failed", error, {{"id", id}});
        return false;
    }
    if (info.id != id)
    {
        logx::emit(logx::Cat::Content, logx::Level::Warn, "content.mount.failed", "pack id does not match",
                   {{"id", id}, {"found", info.id}});
        return false;
    }
    info.priority = priority;
    return addMount(std::move(info), std::string(base), std::move(files));
}

void Provider::unmount(std::string_view id)
{
    const auto before = _mounts.size();
    _mounts.erase(
        std::remove_if(_mounts.begin(), _mounts.end(), [&](const Mount& mount) { return mount.info.id == id; }),
        _mounts.end());
    if (_mounts.size() != before)
    {
        _infos.clear();
        for (const auto& mount : _mounts)
        {
            _infos.push_back(mount.info);
        }
    }
}

const Provider::Mount* Provider::find(std::string_view logical) const
{
    const std::string key(logical);
    for (const auto& mount : _mounts)
    {
        if (mount.files.find(key) == mount.files.end())
        {
            continue;
        }
        std::error_code ec;
        if (fs::is_regular_file(fs::path(mount.root) / key, ec))
        {
            return &mount;
        }
    }
    return nullptr;
}

std::string Provider::resolve(std::string_view logical)
{
    if (!validLogical(logical))
    {
        trace("resolve", logical, false, {});
        return {};
    }
    const Mount* mount = find(logical);
    if (mount == nullptr)
    {
        trace("resolve", logical, false, {});
        return {};
    }
    const std::string path = (fs::path(mount->root) / std::string(logical)).string();
    trace("resolve", logical, true, mount->info.id);
    return path;
}

std::string Provider::dir(std::string_view logical)
{
    if (logical.empty())
    {
        return {};
    }
    std::string prefix(logical);
    while (prefix.size() > 1 && prefix.back() == '/')
    {
        prefix.pop_back();
    }
    if (!validLogical(prefix))
    {
        trace("dir", logical, false, {});
        return std::string(logical);
    }
    const Mount* owner = nullptr;
    for (const auto& mount : _mounts)
    {
        for (const auto& provided : mount.info.provides)
        {
            const bool inside = prefix == provided ||
                                (prefix.size() > provided.size() && prefix.compare(0, provided.size(), provided) == 0 &&
                                 prefix[provided.size()] == '/');
            if (inside)
            {
                owner = &mount;
                break;
            }
        }
        if (owner != nullptr)
        {
            break;
        }
    }
    if (owner == nullptr)
    {
        if (strictEnabled())
        {
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       "no pack provides this directory (un-migrated or unplanned read)",
                       {{"logical", prefix}, {"kind", "dir"}, {"strict", "1"}});
            std::fflush(stderr);
            std::abort();
        }
        trace("dir", prefix, false, {});
        return std::string(logical);
    }
    std::error_code ec;
    const fs::path physical = fs::path(owner->root) / prefix;
    if (!fs::is_directory(physical, ec))
    {
        if (strictEnabled())
        {
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       "the owning pack does not stage this directory",
                       {{"logical", prefix}, {"kind", "dir"}, {"pack", owner->info.id}, {"strict", "1"}});
            std::fflush(stderr);
            std::abort();
        }
        trace("dir", prefix, false, owner->info.id);
        return std::string(logical);
    }
    trace("dir", prefix, true, owner->info.id);
    return physical.string();
}

bool Provider::read(std::string_view logical, std::vector<uint8_t>& out)
{
    if (!validLogical(logical))
    {
        trace("read", logical, false, {});
        return false;
    }
    const Mount* mount = find(logical);
    if (mount == nullptr)
    {
        trace("read", logical, false, {});
        return false;
    }
    const std::string path = (fs::path(mount->root) / std::string(logical)).string();
    std::ifstream file(path, std::ios::binary);
    if (!file)
    {
        trace("read", logical, false, mount->info.id);
        return false;
    }
    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    file.seekg(0, std::ios::beg);
    if (size < 0)
    {
        trace("read", logical, false, mount->info.id);
        return false;
    }
    out.resize(static_cast<size_t>(size));
    if (!out.empty())
    {
        file.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
        if (!file)
        {
            trace("read", logical, false, mount->info.id);
            return false;
        }
    }
    trace("read", logical, true, mount->info.id);
    return true;
}

bool Provider::open(std::string_view logical, std::string& out)
{
    std::vector<uint8_t> data;
    if (!read(logical, data))
    {
        return false;
    }
    if (data.empty())
    {
        out.clear();
        return true;
    }
    out.assign(reinterpret_cast<const char*>(data.data()), data.size());
    return true;
}

bool Provider::exists(std::string_view logical)
{
    if (!validLogical(logical))
    {
        trace("exists", logical, false, {});
        return false;
    }
    const Mount* mount = find(logical);
    trace("exists", logical, mount != nullptr, mount != nullptr ? mount->info.id : std::string_view{});
    return mount != nullptr;
}

std::vector<std::string> Provider::list(std::string_view prefix)
{
    if (!prefix.empty() && !validLogical(prefix))
    {
        trace("list", prefix, false, {});
        return {};
    }
    std::set<std::string> paths;
    for (const auto& mount : _mounts)
    {
        for (const auto& file : mount.files)
        {
            if (prefix.empty() || file.rfind(prefix, 0) == 0)
            {
                paths.insert(file);
            }
        }
    }
    trace("list", prefix, true, {});
    return std::vector<std::string>(paths.begin(), paths.end());
}

std::string path(std::string_view logical)
{
    if (logical.empty())
    {
        return {};
    }
    // Not a logical path (absolute override, a `..`, a doubled separator): pass it through WITHOUT tracing -- a
    // miss recorded for a path no pack could carry is a false line in the gate's evidence.
    if (!validLogical(logical))
    {
        return std::string(logical);
    }
    std::string resolved = Provider::instance().resolve(logical);
    if (resolved.empty())
    {
        if (strictEnabled())
        {
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       "no pack carries this file (un-migrated or unplanned read)",
                       {{"logical", std::string(logical)}, {"kind", "file"}, {"strict", "1"}});
            std::fflush(stderr);
            std::abort();
        }
        return std::string(logical);
    }
    return resolved;
}

std::string dir(std::string_view logical)
{
    return Provider::instance().dir(logical);
}

std::string Provider::file(std::string_view logicalDir, std::string_view name)
{
    // A caller being migrated still holds a PHYSICAL directory (`dir(prefix) + "/"`); map it back to its prefix.
    // The mapping is why the sweep can go site by site instead of rewriting every config builder first.
    const std::string physical(logicalDir);
    const std::string mapped = logicalOf(physical);
    if (mapped.empty() && !physical.empty() && fs::path(physical).is_absolute())
    {
        // An OVERRIDE dir outside every mount joins physically and traces `file.raw`; `is_absolute` also covers
        // a native Windows `C:\...` path, which the old `physical[0] == '/'` test sent down the logical branch.
        std::string::size_type first = 0;
        while (first < name.size() && name[first] == '/')
            ++first;
        const fs::path candidate = fs::path(physical) / std::string(name.substr(first));
        std::error_code ec;
        if (fs::is_regular_file(candidate, ec))
        {
            trace("file.raw", candidate.string(), true, {});
            return candidate.string();
        }
        trace("file.raw", candidate.string(), false, {});
        return {};
    }
    std::string logical(mapped.empty() ? physical : mapped);
    while (!logical.empty() && logical.back() == '/')
        logical.pop_back();
    if (!logical.empty())
        logical += '/';
    // A caller writing `dir + "/phases.tsv"` passes a leading separator; a caller passing a whole path is a bug the
    // resolver should not absorb, so only leading slashes are dropped and the rest is used verbatim.
    std::string::size_type start = 0;
    while (start < name.size() && name[start] == '/')
        ++start;
    logical.append(name.substr(start));
    if (!validLogical(logical))
    {
        trace("file", logical, false, {});
        return {};
    }
    const Mount* mount = find(logical);
    if (mount == nullptr)
    {
        trace("file", logical, false, {});
        return {};
    }
    trace("file", logical, true, mount->info.id);
    return (fs::path(mount->root) / logical).string();
}

std::string Provider::logicalOf(std::string_view physical) const
{
    const std::string given(physical);
    for (const auto& mount : _mounts)
    {
        const std::string root = mount.root;
        if (given.size() > root.size() && given.compare(0, root.size(), root) == 0)
        {
            // The join separator is fs::path's, not always '/': a native Windows root joins with '\', and testing for
            // '/' alone made every physical->logical remap fail SILENTLY (rows=0, an empty title screen).
            const char sep = given[root.size()];
            if (sep != '/' && sep != '\\')
                continue;
            std::string logical = given.substr(root.size() + 1);
            // Manifest keys are '/'; `fs::path::string()` on Windows is '\'. The native form was rejected by
            // `validLogical`, so every physical-dir caller missed on Windows while the same call passed on Linux.
            std::replace(logical.begin(), logical.end(), '\\', '/');
            while (!logical.empty() && logical.back() == '/')
                logical.pop_back();
            return logical;
        }
    }
    return {};
}

std::string file(std::string_view logicalDir, std::string_view name)
{
    return Provider::instance().file(logicalDir, name);
}

std::string logicalOf(std::string_view physical)
{
    return Provider::instance().logicalOf(physical);
}

Dir::Dir(std::string_view logical) : _logical(logical) {}

const std::string& Dir::str() const
{
    if (_value.empty())
    {
        _value = res::dir(_logical);
        if (_value.empty())
            _value = _logical;
        if (!_value.empty() && _value.back() != '/')
            _value.push_back('/');
    }
    return _value;
}

Dir::operator const std::string&() const
{
    return str();
}

const char* Dir::c_str() const
{
    return str().c_str();
}

std::string envPath(const char* name, std::string_view logical)
{
    if (const char* env = std::getenv(name); env != nullptr && *env != '\0')
    {
        return std::string(env);
    }
    return path(logical);
}

void Provider::trace(std::string_view op, std::string_view logical, bool hit, std::string_view pack)
{
    if (!_trace)
    {
        return;
    }
    _trace << op << '\t' << logical << '\t' << (hit ? "hit" : "miss") << '\t'
           << (pack.empty() ? std::string_view("-") : pack) << '\n';
    _trace.flush();
}
}  // namespace res
