#include "ClientText.h"

#include "AppPaths.h"
#include "Log.h"

#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <fstream>
#include <map>
#include <vector>

namespace
{
// The font's own tables: an sfnt has a 12-byte header then a 16-byte record per table (tag, checksum, offset,
// length), all big-endian. `head` carries unitsPerEm, `hhea` the three metrics whose SUM is the line height.
struct FontMetrics
{
    float lineHeightEm = 1.0f;
    bool read          = false;
};

uint16_t be16(const std::vector<unsigned char>& d, std::size_t o)
{
    return static_cast<uint16_t>((d[o] << 8) | d[o + 1]);
}
int16_t be16s(const std::vector<unsigned char>& d, std::size_t o)
{
    return static_cast<int16_t>(be16(d, o));
}
uint32_t be32(const std::vector<unsigned char>& d, std::size_t o)
{
    return (static_cast<uint32_t>(d[o]) << 24) | (static_cast<uint32_t>(d[o + 1]) << 16) |
           (static_cast<uint32_t>(d[o + 2]) << 8) | static_cast<uint32_t>(d[o + 3]);
}

// The advance compensation is DEAD, kept at 0 so the knob still exists: it made our widths imitate the emulator's
// WHILE RENDERING A DIFFERENT FACE (serif advances spread +0.50 px/glyph) until the face itself was corrected.
float advanceCompensation()
{
    const char* env = std::getenv("PROBE_KERNING");
    return (env != nullptr && *env != 0) ? static_cast<float>(std::atof(env)) : 0.0f;
}

// Same resolution the engine uses: `ax::Label::createWithTTF` hands the path to `FileUtils` (resource root), while
// this parser opens it directly -- a relative path missed here silently, since a missed lookup returns the string.
std::string resolveFontPath(const std::string& fontPath)
{
    const std::string full = ax::FileUtils::getInstance()->fullPathForFilename(fontPath);
    return full.empty() ? fontPath : full;
}

// A Content asset resolved without the cwd: FileUtils' Linux root IS the cwd unless the run started inside the
// exe's own dir (FileUtils-linux.cpp:86-96), so a bare name misses from the project root. "" = absent.
std::string contentBesideSource(const char* relative)
{
    auto& fu                  = *ax::FileUtils::getInstance();
    const std::string viaRoot = fu.fullPathForFilename(relative);
    if (!viaRoot.empty())
        return viaRoot;
    const std::string beside = apppaths::contentDir() + relative;
    if (fu.isFileExist(beside))
        return beside;
    return {};
}

const FontMetrics& metricsFor(const std::string& fontPath)
{
    static std::map<std::string, FontMetrics> cache;
    auto it = cache.find(fontPath);
    if (it != cache.end())
        return it->second;

    FontMetrics m;
    std::ifstream in(resolveFontPath(fontPath), std::ios::binary);
    std::vector<unsigned char> d((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (d.size() < 12)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("CLIENTTEXT: font '%s' unreadable -- line height left at %.3f em", fontPath.c_str(),
                             m.lineHeightEm),
                   {{"logical", fontPath}, {"kind", "font"}});
        return cache.emplace(fontPath, m).first->second;
    }

    const int tables = be16(d, 4);
    std::size_t head = 0, hhea = 0;
    for (int i = 0; i < tables; ++i)
    {
        const std::size_t rec = 12 + 16 * static_cast<std::size_t>(i);
        if (rec + 16 > d.size())
            break;
        const char* tag       = reinterpret_cast<const char*>(&d[rec]);
        const std::size_t off = be32(d, rec + 8);
        const std::string t(tag, 4);
        if (t == "head")
            head = off;
        else if (t == "hhea")
            hhea = off;
    }
    if (head != 0 && hhea != 0 && head + 20 <= d.size() && hhea + 10 <= d.size())
    {
        const float upem = static_cast<float>(be16(d, head + 18));
        const int asc    = be16s(d, hhea + 4);
        const int desc   = be16s(d, hhea + 6);
        const int gap    = be16s(d, hhea + 8);
        if (upem > 0.0f)
        {
            // The client's line advance: the full line height, lineGap included. See the header -- cocos's and
            // axmol's Label both use only `ascender - descender`, which is half of this for FOT-SkipStd-E.
            m.lineHeightEm =
                static_cast<float>(asc - desc) / upem;  // the client's own rule: lineGap EXCLUDED (0x2b680d4)
            (void)gap;
            m.read = true;
            printf("CLIENTTEXT: %s upem=%.0f asc=%d desc=%d gap=%d => line height %.3f em (ink box %.3f em)\n",
                   fontPath.substr(fontPath.find_last_of('/') + 1).c_str(), upem, asc, desc, gap, m.lineHeightEm,
                   static_cast<float>(asc - desc) / upem);
            printf(
                "CLIENTTEXT: advance compensation = %+.2f px/glyph (default 0; dead, see the note above) "
                "\n",
                advanceCompensation());
        }
    }
    else
    {
        printf("CLIENTTEXT: font '%s' has no head/hhea table -- line height left at %.3f em\n", fontPath.c_str(),
               m.lineHeightEm);
    }
    return cache.emplace(fontPath, m).first->second;
}

}  // namespace

namespace ClientText
{
const std::string& defaultFontPath()
{
    static const std::string path = []() -> std::string {
        // A deliberate override stays as typed (FileUtils-resolved only), so a bad PROBE_FONT stays visible: the
        // label callers print the fallback rather than quietly swapping the face.
        if (const char* e = std::getenv("PROBE_FONT"))
            if (*e)
                return std::string(e);
        // VENDORED, not read from the emulator: the reference device's own `Roboto-Regular.ttf` (sha256 f10a4d95..),
        // dumped by the recipe in `text_rendering.md` §19. Resolved, because the resource root is cwd-dependent.
        const std::string resolved = contentBesideSource("fonts/Roboto-Regular.ttf");
        return resolved.empty() ? std::string("fonts/Roboto-Regular.ttf") : resolved;
    }();
    return path;
}

int supersample()
{
    static const int ss = []() -> int {
        const char* env = std::getenv("PROBE_SS");
        // DEFAULT 2, by the user's ruling: face/size/metrics stay evidence-derived, the RASTERISATION is ours
        // (DEPARTURES §2). `PROBE_SS=1` restores the plain one-pixel render; 3-4 are smoother still.
        const int v = (env != nullptr && *env != 0) ? std::atoi(env) : 2;
        return v < 1 ? 1 : (v > 4 ? 4 : v);
    }();
    return ss;
}

float rasterSize(float size)
{
    return size * static_cast<float>(supersample());
}

float designScale()
{
    return 1.0f / static_cast<float>(supersample());
}

float lineHeightEm(const std::string& fontPath)
{
    return metricsFor(fontPath).lineHeightEm;
}

float lineHeight(const std::string& fontPath, float size)
{
    return lineHeightEm(fontPath) * size;
}

float fitFontSize(const std::string& text, const std::string& fontPath, float asked, float boxH, float boxW)
{
    const float ss = static_cast<float>(supersample());
    for (float size = asked; size > 1.0f; size -= 1.0f)
    {
        // The probe is rasterised at the supersample (the width scales with it, so it wraps exactly as the
        // real label will); the MEASURE stays in design units, because the box is in design units.
        ax::Label* probe = boxW > 0.0f ? ax::Label::createWithTTF(text, fontPath, size * ss, ax::Vec2(boxW * ss, 0.0f),
                                                                  ax::TextHAlignment::LEFT, ax::TextVAlignment::TOP)
                                       : ax::Label::createWithTTF(text, fontPath, size * ss);
        if (probe == nullptr)
            return size;
        applyTo(probe, fontPath, size * ss, boxW > 0.0f);  // the wrap flag decides the line count we measure
        probe->getContentSize();                           // force the layout the line count is read from
        const float measured = static_cast<float>(probe->getLineCount()) * lineHeight(fontPath, size);
        if (measured <= boxH)
            return size;
    }
    return 1.0f;
}

void applyTo(ax::Label* label, const std::string& fontPath, float size, bool wordWrap)
{
    if (label == nullptr)
        return;
    // The client lays its tag text out with automatic line breaking (sgTagString::setAutoKaigyouFlg(true)),
    // which breaks BETWEEN WORDS; axmol's character-breaking shows up as a word cut in half.
    label->setLineBreakWithoutSpace(!wordWrap);
    label->setLineHeight(lineHeight(fontPath, size));
    // The cell carries a line SPACE on top of the line height: at this size the emulator's lines sit 17 px apart and
    // Roboto 13 gives 15, so the 2 px is its `setLineSpace`. It does not enter the fix-size measure.
    label->setLineSpacing(2.0f);
    label->setAdditionalKerning(advanceCompensation());
}

void runNameLevelFade(ax::Node* node, bool outFirst)
{
    if (node == nullptr)
        return;
    node->runAction(ax::Sequence::create(ax::DelayTime::create(1.5f), ax::CallFunc::create([node, outFirst] {
        auto* cycle = outFirst ? ax::Sequence::create(ax::FadeOut::create(0.7f), ax::DelayTime::create(1.0f),
                                                      ax::FadeIn::create(0.7f), ax::DelayTime::create(1.0f), nullptr)
                               : ax::Sequence::create(ax::FadeIn::create(0.7f), ax::DelayTime::create(1.0f),
                                                      ax::FadeOut::create(0.7f), ax::DelayTime::create(1.0f), nullptr);
        node->runAction(ax::RepeatForever::create(cycle));
    }),
                                         nullptr));
}

}  // namespace ClientText

float ClientText::drawnSize(float asked)
{
    return asked <= 6.0f ? asked : asked - 5.0f;
}

ax::Label* ClientText::createLabel(const std::string& text, float size, const ax::Color32& colour)
{
    auto* l = ax::Label::createWithTTF(text, defaultFontPath(), rasterSize(size));
    if (l == nullptr)
    {
        // The face is named relative to the app's resource root; a probe run's cwd is the repo root, so resolve
        // it explicitly before giving up on the TTF.
        std::string full = ax::FileUtils::getInstance()->fullPathForFilename(defaultFontPath());
        if (full.empty())
            full = ax::FileUtils::getInstance()->getDefaultResourceRootPath() + defaultFontPath();
        if (!full.empty())
            l = ax::Label::createWithTTF(text, full, rasterSize(size));
    }
    if (l == nullptr)
    {
        static bool said = false;
        if (!said)
        {
            const std::string font = defaultFontPath();
            const std::string root = ax::FileUtils::getInstance()->getDefaultResourceRootPath();
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("CLIENTTEXT: TTF '%s' did not load (root='%s', size=%.1f) - system font for every "
                                 "label",
                                 font.c_str(), root.c_str(), rasterSize(size)),
                       {{"logical", font}, {"kind", "font"}, {"root", root}});
            said = true;
        }
        // Same raster size: the design-unit contract must survive the fallback (a bare `size` halved every label).
        l = ax::Label::createWithSystemFont(text, "sans", rasterSize(size));
    }
    l->setTextColor(colour);
    l->setScale(designScale());
    l->setAnchorPoint({0.0f, 0.5f});
    return l;
}
