// BitmapNumber.cpp -- see BitmapNumber.h. The `.fnt` grammar parsed here is the shipped one, e.g.
//   page id=0 file="unit_num18_outline.png"
//   chars count=14
//   char id=48 x=0   y=0 width=18 height=19 xoffset=0 yoffset=0 xadvance=18 page=0 chnl=0
// (The EdgeAnime parser is the sibling: read the file, split, no library.)

#include "BitmapNumber.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

using namespace ax;

const char* unitNumberFontPath()
{
    return "cpk_extract/apk/common/font/unit_num18_outline.fnt";
}

namespace
{
struct Glyph
{
    float x = 0, y = 0, w = 0, h = 0;  // the atlas rect
    float xOffset = 0, yOffset = 0;    // the pen offsets
    float xAdvance = 0;
};

struct NumberFont
{
    bool ok = false;
    std::string texturePath;
    std::map<int, Glyph> glyphs;
    float height = 0.0f;
};

// Parse-once per font path: the card asks for the same font twice (Lv and No.) and every later screen will
// ask again. Same rule as `EdgeAnimePlayer`'s E1 caches -- the file is a read-only input.
NumberFont& fontFor(const std::string& fntPath)
{
    static std::map<std::string, NumberFont> cache;
    auto it = cache.find(fntPath);
    if (it != cache.end())
        return it->second;

    NumberFont f;
    const std::string data = FileUtils::getInstance()->getStringFromFile(fntPath);
    if (!data.empty())
    {
        const auto dirEnd     = fntPath.find_last_of('/');
        const std::string dir = dirEnd == std::string::npos ? std::string() : fntPath.substr(0, dirEnd + 1);
        std::size_t pos       = 0;
        while (pos < data.size())
        {
            std::size_t eol = data.find('\n', pos);
            if (eol == std::string::npos)
                eol = data.size();
            std::string line = data.substr(pos, eol - pos);
            pos              = eol + 1;
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (line.rfind("page ", 0) == 0)
            {
                const auto q1 = line.find('"');
                const auto q2 = q1 == std::string::npos ? std::string::npos : line.find('"', q1 + 1);
                if (q1 != std::string::npos && q2 != std::string::npos)
                    f.texturePath = dir + line.substr(q1 + 1, q2 - q1 - 1);
            }
            else if (line.rfind("char ", 0) == 0)
            {
                const auto num = [&line](const char* key, float dflt) {
                    const auto p = line.find(key);
                    if (p == std::string::npos)
                        return dflt;
                    return (float)std::atof(line.c_str() + p + std::string(key).size());
                };
                const int id = (int)num("id=", -1);
                if (id < 0)
                    continue;
                Glyph g;
                g.x          = num("x=", 0);
                g.y          = num("y=", 0);
                g.w          = num("width=", 0);
                g.h          = num("height=", 0);
                g.xOffset    = num("xoffset=", 0);
                g.yOffset    = num("yoffset=", 0);
                g.xAdvance   = num("xadvance=", 0);
                f.glyphs[id] = g;
                f.height     = std::max(f.height, g.h);
            }
        }
        f.ok = !f.texturePath.empty() && !f.glyphs.empty();
    }
    if (!f.ok)
        printf("BITMAPNUMBER: '%s' could not be parsed (page=%s glyphs=%d)\n", fntPath.c_str(), f.texturePath.c_str(),
               (int)f.glyphs.size());
    return cache.emplace(fntPath, std::move(f)).first->second;
}
}  // namespace

BitmapNumber* BitmapNumber::create(const std::string& fntPath, const std::string& digits)
{
    auto* n = new (std::nothrow) BitmapNumber();
    if (n && n->initWith(fntPath, digits))
    {
        n->autorelease();
        return n;
    }
    delete n;
    return nullptr;
}

bool BitmapNumber::initWith(const std::string& fntPath, const std::string& digits)
{
    if (!Node::init())
        return false;

    NumberFont& f = fontFor(fntPath);
    if (!f.ok)
        return false;
    Texture2D* tex = Director::getInstance()->getTextureCache()->addImage(f.texturePath);
    if (tex == nullptr)
    {
        printf("BITMAPNUMBER: texture '%s' could not be loaded\n", f.texturePath.c_str());
        return false;
    }

    _fntPath = fntPath;
    _tex     = tex;
    setString(digits);
    return true;
}

void BitmapNumber::setString(const std::string& text)
{
    NumberFont& f = fontFor(_fntPath);
    if (!f.ok || _tex == nullptr)
        return;

    removeAllChildren();
    float pen         = 0.0f;
    float lastAdvance = 0.0f;
    float lastWidth   = 0.0f;
    for (char c : text)
    {
        const auto it = f.glyphs.find((int)(unsigned char)c);
        if (it == f.glyphs.end())
        {
            printf("BITMAPNUMBER: glyph '%c' is not in '%s'\n", c, _fntPath.c_str());
            continue;
        }
        const Glyph& g = it->second;
        auto* s        = Sprite::createWithTexture(_tex, Rect(g.x, g.y, g.w, g.h));
        if (s == nullptr)
            continue;
        s->setAnchorPoint(Vec2(0.0f, 0.0f));
        s->setPosition(Vec2(pen + g.xOffset, g.yOffset));
        addChild(s);
        lastAdvance = g.xAdvance;
        lastWidth   = g.w;
        pen += g.xAdvance;
    }
    _width = pen > 0.0f ? pen - lastAdvance + lastWidth : 0.0f;
    setContentSize(Size(_width, f.height));
    setTint(_tint[0], _tint[1], _tint[2]);  // a re-layout must keep the colour it was given
}

void BitmapNumber::setTint(unsigned char r, unsigned char g, unsigned char b)
{
    _tint[0] = r;
    _tint[1] = g;
    _tint[2] = b;
    for (auto* n : getChildren())
        if (auto* sp = dynamic_cast<ax::Sprite*>(n))
            sp->setColor(ax::Color32(r, g, b));
}

void BitmapNumber::bump()
{
    // `setFinishLabelAction` 0x19f9e04: per digit Spawn(ScaleBy 0.2 x1.5, ScaleBy 0.2 x0.66, MoveBy +d/-d), the
    // digits spreading from the middle. Net 0.99 and never reset, which is the client's behaviour, not ours.
    const float w = _width;
    const int n   = static_cast<int>(getChildren().size());
    if (n <= 0 || w <= 0.0f)
        return;
    int i = 0;
    for (auto* child : getChildren())
    {
        const float d = static_cast<float>(i) * 0.5f * w / static_cast<float>(n) -
                        static_cast<float>(n - 1) * 0.25f * w / static_cast<float>(n);
        child->runAction(ax::Spawn::create(
            ax::Sequence::create(ax::ScaleBy::create(0.2f, 1.5f), ax::ScaleBy::create(0.2f, 0.66f), nullptr),
            ax::Sequence::create(ax::MoveBy::create(0.2f, ax::Vec2(d, 0.0f)),
                                 ax::MoveBy::create(0.2f, ax::Vec2(-d, 0.0f)), nullptr),
            nullptr));
        ++i;
    }
}
