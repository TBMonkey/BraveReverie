// EdgeAnimePlayer -- see EdgeAnimePlayer.h. Format spec: docs/analysis/FFBE_EDGEANIME_FORMAT.md.
//
// The two CSVs are flat comma-separated integers parsed straight into the structs below; the playback
// rule is frame-locked (one tick per update, `delay` ticks per frame), and the geometry is a direct
// transcription of the doc's §6 (which is itself a transcription of `EdgeAnimeCggPart::getSprite`).

#include "EdgeAnimePlayer.h"
#include "res/ResourceProvider.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace ax;

namespace
{
// The sample unit used by the probe; override with PROBE_UNIT_DIR (a directory, trailing slash optional).

std::string readFile(const std::string& path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f)
        return {};
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// Split a CSV record on ',' and drop empty fields. Every shipped line ends with a trailing comma, and
// the engine itself skips empties, so the resulting token list is the record.
std::vector<std::string> splitCommas(const std::string& line)
{
    std::vector<std::string> out;
    std::string cur;
    for (char c : line)
    {
        if (c == ',')
        {
            out.push_back(cur);
            cur.clear();
        }
        else if (c != '\r' && c != '\n')
            cur.push_back(c);
    }
    out.push_back(cur);
    std::vector<std::string> r;
    for (auto& s : out)
        if (!s.empty())
            r.push_back(s);
    return r;
}

std::string envOr(const char* name, const std::string& fallback)
{
    if (const char* v = std::getenv(name))
        return v;
    return fallback;
}

bool endsWithSlash(const std::string& s)
{
    return !s.empty() && s.back() == '/';
}
}  // namespace

// ---- the parse-once caches (docs/analysis/FFBE_EDGEANIME_FORMAT.md): read+split once per process, a
// function-local cache built on first use and copied by callers; the tree is READ-ONLY, and the counters are probe E1.
const std::vector<EdgeAnimePlayer::Group>& EdgeAnimePlayer::cachedGroups(const std::string& path, bool& hit)
{
    struct Cache
    {
        std::map<std::string, std::vector<Group>> byPath;
        int parses = 0;
        int hits   = 0;
    };
    static Cache cache;

    auto it = cache.byPath.find(path);
    hit     = (it != cache.byPath.end());
    if (hit)
        ++cache.hits;
    else
    {
        // Every line is one group, even an empty pose (`0,0,0,`): the client adds the group BEFORE reading
        // `partCount` (`EdgeAnimeCgg::read` 0x1ee98d4), so dropping a line shifts every later `cggIndex`.
        std::vector<Group> groups;
        std::istringstream in(readFile(path));
        std::string line;
        std::size_t lineCount = 0;
        while (std::getline(in, line))
        {
            ++lineCount;
            Group g;
            auto t = splitCommas(line);
            if (t.size() >= 2)
            {
                const int partCount = std::atoi(t[1].c_str());
                if (partCount >= 1 && t.size() >= (size_t)(2 + partCount * 11))
                {
                    g.parts.reserve(partCount);
                    for (int i = 0; i < partCount; ++i)
                    {
                        const int b = 2 + i * 11;
                        Part p;
                        p.posX    = (float)std::atof(t[b + 0].c_str());
                        p.posY    = (float)std::atof(t[b + 1].c_str());
                        p.flip    = std::atoi(t[b + 2].c_str());
                        p.blend   = std::atoi(t[b + 3].c_str());
                        p.opacity = std::atoi(t[b + 4].c_str());
                        p.rotate  = std::atoi(t[b + 5].c_str());
                        p.imgX    = (float)std::atof(t[b + 6].c_str());
                        p.imgY    = (float)std::atof(t[b + 7].c_str());
                        p.imgW    = (float)std::atof(t[b + 8].c_str());
                        p.imgH    = (float)std::atof(t[b + 9].c_str());
                        p.pageIdx = std::atoi(t[b + 10].c_str());
                        g.parts.push_back(p);
                    }
                }
            }
            groups.push_back(std::move(g));  // keep the line's slot even when empty
        }
        // The invariant a future edit can break: one group per line (`cggIndex` indexes the line array).
        if (groups.size() != lineCount)
            printf("PROBE: CGG %s -- groups=%zu lines=%zu: a line was DROPPED (cggIndex shift)\n", path.c_str(),
                   groups.size(), lineCount);
        it = cache.byPath.emplace(path, std::move(groups)).first;
        ++cache.parses;
    }
    if (std::getenv("PROBE_ANIME_STATS"))
        printf("PROBE_ANIME: %s %s (parses=%d hits=%d)\n", hit ? "hit  " : "parse", path.c_str(), cache.parses,
               cache.hits);
    return it->second;
}

const std::vector<EdgeAnimePlayer::Frame>& EdgeAnimePlayer::cachedFrames(const std::string& path, bool& hit)
{
    struct Cache
    {
        std::map<std::string, std::vector<Frame>> byPath;
        int parses = 0;
        int hits   = 0;
    };
    static Cache cache;

    auto it = cache.byPath.find(path);
    hit     = (it != cache.byPath.end());
    if (hit)
        ++cache.hits;
    else
    {
        // The frame parser, verbatim from `addAction` (the E1 change is the cache, not the grammar).
        std::vector<Frame> frames;
        std::istringstream in(readFile(path));
        std::string line;
        while (std::getline(in, line))
        {
            auto t = splitCommas(line);
            if (t.size() < 4)
                continue;
            Frame f;
            f.cggIndex = std::atoi(t[0].c_str());
            f.posX     = (float)std::atof(t[1].c_str());
            f.posY     = (float)std::atof(t[2].c_str());
            f.delay    = std::atoi(t[3].c_str());
            frames.push_back(f);
        }
        it = cache.byPath.emplace(path, std::move(frames)).first;
        ++cache.parses;
    }
    if (std::getenv("PROBE_ANIME_STATS"))
        printf("PROBE_ANIME: %s %s (parses=%d hits=%d)\n", hit ? "hit  " : "parse", path.c_str(), cache.parses,
               cache.hits);
    return it->second;
}

EdgeAnimePlayer* EdgeAnimePlayer::create(int unitId, const std::string& action, const std::string& dir)
{
    auto* p = new (std::nothrow) EdgeAnimePlayer();
    if (p && p->initWith(unitId, action, dir))
    {
        p->autorelease();
        return p;
    }
    delete p;
    return nullptr;
}

bool EdgeAnimePlayer::initWith(int unitId, const std::string& action, const std::string& dir)
{
    if (!Node::init())
        return false;

    _unitId             = unitId;
    const char* unitEnv = std::getenv("PROBE_UNIT_DIR");
    _dir = dir.empty() ? (unitEnv && *unitEnv ? std::string(unitEnv)
                                              : res::dir("cpk_extract/common_lang/unit/Ver39_unit2_common"))
                       : dir;
    if (!endsWithSlash(_dir))
        _dir += '/';

    const std::string id = std::to_string(unitId);
    // Prefix differs by family: `unit_*` for player units, `monster_*` for monsters. Auto-detect
    // (override with PROBE_UNIT_PREFIX) so a caller only passes an id + action.
    _prefix = envOr("PROBE_UNIT_PREFIX", "");
    if (_prefix.empty())
    {
        std::ifstream probe(res::file(_dir, "unit_cgg_" + id + ".csv"));
        _prefix = probe ? "unit" : "monster";
    }
    const std::string cgg = res::file(_dir, _prefix + "_cgg_" + id + ".csv");
    const std::string png = res::file(_dir, _prefix + "_anime_" + id + ".png");

    if (const char* y = std::getenv("PROBE_UNIT_FLIPY"))
        _ySign = (float)std::atof(y);
    if (const char* s = std::getenv("PROBE_UNIT_SPEED"))
        _speed = (float)std::atof(s);

    // ---- atlas ----
    _atlas = Director::getInstance()->getTextureCache()->addImage(png);

    // ---- CGG: the poses (one line = one group = one part list), parsed once per process ----
    bool cggHit = false;
    _groups     = cachedGroups(cgg, cggHit);

    // ---- CGS: the frames (cggIndex, posX, posY, delay) -- one CGS per action, as `EdgeAnime::addCgs`
    // 0x1ee7644 does; `initWith` registers cgs 1 (`idle`, afterMode 0 = loop), the shape every caller had.
    addAction(action, 1, 0, 0);

    printf("EDGEANIME: dir=%s prefix=%s id=%s action=%s\n", _dir.c_str(), _prefix.c_str(), id.c_str(), action.c_str());
    printf("EDGEANIME: atlas=%s (%s)\n", png.c_str(), _atlas ? "OK" : "NULL");
    printf("EDGEANIME: groups=%d frames=%d ySign=%.1f speed=%.2f\n", (int)_groups.size(), (int)_frames.size(), _ySign,
           _speed);
    fflush(stdout);

    scheduleUpdate();
    return true;
}

void EdgeAnimePlayer::buildFrame()
{
    removeAllChildren();
    if (!_atlas || _frames.empty())
        return;

    const Frame& f = _frames[_idx];
    if (f.cggIndex < 0 || f.cggIndex >= (int)_groups.size())
        return;  // the engine no-ops on a null frame (doc §9.3); we skip the frame

    if (std::getenv("PROBE_ANIME_TRACE"))
        printf("ANIMETRACE: unit=%d cgs=%d idx=%d cgg=%d\n", _unitId, _activeCgs, _idx, f.cggIndex);
    const auto& parts = _groups[f.cggIndex].parts;
    // Draw order is the REVERSE of the part order (doc §8.2): the last-added child draws on top, so
    // add the parts back-to-front.
    for (auto it = parts.rbegin(); it != parts.rend(); ++it)
    {
        const Part& p = *it;
        auto* spr     = Sprite::createWithTexture(_atlas, Rect(p.imgX, p.imgY, p.imgW, p.imgH));
        if (!spr)
            continue;

        // ---- geometry: docs/analysis/FFBE_EDGEANIME_FORMAT.md §6: position mirror = the anime-level args
        // 0x1eea5cc/0x1eea61c, not the part field; the part `flip` = the content flip 0x1eea5b4/0x1eea5c0 only.
        const bool fx  = (p.flip & 1) != 0;  // content flips (part field XOR anime flag; anime flag is 0)
        const bool fy  = (p.flip & 2) != 0;
        const bool mx  = false;  // anime-level flipX: mirrors the part's POSITION only
        const bool my  = false;  // anime-level flipY
        const int rot  = p.rotate;
        const bool r90 = (rot == 90 || rot == -90 || rot == 270 || rot == -270);
        float ax       = p.posX;
        float ay       = p.posY;
        if (mx)
        {
            ax = -p.posX - p.imgW;
            if (r90)
                ax -= (p.imgH - p.imgW);
        }
        if (my)
        {
            ay = -p.posY - p.imgH;
            if (rot == 180 || rot == -180)
                ay -= (p.imgW - p.imgH);
        }
        if (!r90)
        {
            ax += p.imgW / 2;
            ay += p.imgH / 2;
        }
        else
        {
            ax += p.imgH / 2;
            ay += p.imgW / 2;
        }

        spr->setAnchorPoint(Vec2(0.5f, 0.5f));
        spr->setRotation((float)(-rot));  // engine: setRotation(baseRotate - part.rotate)
        // The part's own `flip` is a CONTENT flip too: `getSprite` 0x1eea4d8 calls `Sprite::setFlippedX/Y`.
        // Skipping it draws flipped parts un-mirrored but positioned mirrored -- a split figure.
        spr->setFlippedX(fx);
        spr->setFlippedY(fy);
        spr->setPosition(Vec2(ax + f.posX, _ySign * (ay + f.posY)));
        // The part's own opacity x the death-fade overlay (the client's `EdgeAnime::setColor` /
        // `setOpacity` on the fade's anime copy).
        const int op = std::min(255, std::max(0, p.opacity * 255 / 100));
        spr->setColor(_overlayTint);
        spr->setOpacity((uint8_t)std::lround((float)op * _overlayAlpha));
        if (p.blend == 1)
            spr->setBlendFunc(BlendFunc::ADDITIVE);
        addChild(spr);
    }
}

void EdgeAnimePlayer::fadeTo(float seconds, float alpha)
{
    _fadeFrom    = _overlayAlpha;
    _fadeTarget  = std::min(1.0f, std::max(0.0f, alpha));
    _fadeElapsed = 0.0f;
    _fadeDur     = seconds > 0.0f ? seconds : 0.0f;
    if (_fadeDur <= 0.0f)
    {
        _overlayAlpha = _fadeTarget;
        _built        = -1;  // rebuild: the sprites just changed
    }
}

void EdgeAnimePlayer::tintTo(float seconds, const ax::Color32& c)
{
    _tintFrom    = _overlayTint;
    _tintToColor = c;
    _tintElapsed = 0.0f;
    _tintDur     = seconds > 0.0f ? seconds : 0.0f;
    if (_tintDur <= 0.0f)
    {
        _overlayTint = c;
        _built       = -1;
    }
}

void EdgeAnimePlayer::update(float delta)
{
    // The death-fade overlay (time-based; the frame clock below stays frame-locked).
    if (_fadeDur > 0.0f)
    {
        _fadeElapsed += delta;
        const float t = std::min(1.0f, _fadeElapsed / _fadeDur);
        _overlayAlpha = _fadeFrom + (_fadeTarget - _fadeFrom) * t;
        if (t >= 1.0f)
        {
            _overlayAlpha = _fadeTarget;
            _fadeDur      = 0.0f;
        }
        _built = -1;
    }
    if (_tintDur > 0.0f)
    {
        _tintElapsed += delta;
        const float t = std::min(1.0f, _tintElapsed / _tintDur);
        _overlayTint  = ax::Color32((uint8_t)std::lround(_tintFrom.r + (_tintToColor.r - _tintFrom.r) * t),
                                    (uint8_t)std::lround(_tintFrom.g + (_tintToColor.g - _tintFrom.g) * t),
                                    (uint8_t)std::lround(_tintFrom.b + (_tintToColor.b - _tintFrom.b) * t));
        if (t >= 1.0f)
        {
            _overlayTint = _tintToColor;
            _tintDur     = 0.0f;
        }
        _built = -1;
    }
    if (_frames.empty() || _stopped)
        return;
    if (_paused)
    {
        // The frame clock holds, but the overlay (tint/fade) still has to reach the sprites.
        if (_built != _idx)
        {
            buildFrame();
            _built = _idx;
        }
        return;
    }
    if (_built != _idx)
    {
        buildFrame();
        _built = _idx;
    }
    // Frame-locked: the engine advances the counter by 1.0 per update and holds a frame `delay` ticks.
    const int delay = _frames[_idx].delay;
    _counter += 1.0f;
    if (_counter < _speed * (float)delay)
        return;
    _counter = 0;
    if (_idx + 1 < (int)_frames.size())
        ++_idx;
    else
        advanceCgs();  // end of this CGS: the client's after-mode switch (EdgeAnime::action 0x1ee86d8)
}

EdgeAnimePlayer* EdgeAnimePlayer::createVisionCard(int vcId, const std::string& dir)
{
    auto* p = new (std::nothrow) EdgeAnimePlayer();
    if (p && p->initWithVisionCard(vcId, dir))
    {
        p->autorelease();
        return p;
    }
    delete p;
    return nullptr;
}

bool EdgeAnimePlayer::initWithVisionCard(int vcId, const std::string& dir)
{
    if (!Node::init())
        return false;

    _unitId = vcId;
    _prefix = "vc";  // only for the log line; the VC paths below are named explicitly
    _dir    = dir;
    if (!endsWithSlash(_dir))
        _dir += '/';

    const std::string id  = std::to_string(vcId);
    const std::string png = res::file(_dir, "vc_vignette_anime_" + id + ".png");
    const std::string cgg = res::file(_dir, "vc_cgg_" + id + ".csv");
    const std::string cgs = res::file(_dir, "vc_cgs_" + id + ".csv");

    if (const char* y = std::getenv("PROBE_UNIT_FLIPY"))
        _ySign = (float)std::atof(y);
    if (const char* s = std::getenv("PROBE_UNIT_SPEED"))
        _speed = (float)std::atof(s);

    _atlas = Director::getInstance()->getTextureCache()->addImage(png);

    bool cggHit = false;
    _groups     = cachedGroups(cgg, cggHit);

    // The client's single addCgs for this path is id 0 (`getVisionCardAnime` 0x1a1eba8), then setActiveCgs(0,0).
    const bool ok = registerCgs(0, "vc", 0, 0, cgs);

    printf("EDGEANIME: vc id=%s atlas=%s (%s) cggGroups=%d cgsFrames=%d ySign=%.1f\n", id.c_str(), png.c_str(),
           _atlas ? "OK" : "NULL", (int)_groups.size(), (int)_frames.size(), _ySign);
    printf("EDGEANIME: vc cgs=%s (%s)\n", cgs.c_str(), ok ? "registered id 0" : "NO FRAMES");
    fflush(stdout);

    scheduleUpdate();
    return ok;
}

bool EdgeAnimePlayer::registerCgs(int cgsId,
                                  const std::string& action,
                                  int afterMode,
                                  int nextCgsId,
                                  const std::string& file)
{
    for (const Cgs& c : _cgss)
        if (c.id == cgsId)
            return false;  // the client's dictionary overwrites an id; here a duplicate is a caller bug

    Cgs cgs;
    cgs.action    = action;
    cgs.id        = cgsId;
    cgs.afterMode = afterMode;
    cgs.nextCgsId = nextCgsId;

    bool cgsHit = false;
    cgs.frames  = cachedFrames(file, cgsHit);
    if (cgs.frames.empty())
        return false;

    const bool first = _cgss.empty();
    _cgss.push_back(std::move(cgs));
    if (first)
    {
        // cgs 0 is registered first and `_activeCgs` starts at 0, so `activateAction`'s guard would skip it and leave
        // `_frames` empty; the client has none until `setActiveCgs` (`getVisionCardAnime`) -- clear the sentinel.
        _activeCgs = -1;
        activateAction(cgsId);
    }
    return true;
}

bool EdgeAnimePlayer::addAction(const std::string& action, int cgsId, int afterMode, int nextCgsId)
{
    const std::string file = _dir + _prefix + "_" + action + "_cgs_" + std::to_string(_unitId) + ".csv";
    return registerCgs(cgsId, action, afterMode, nextCgsId, file);
}

bool EdgeAnimePlayer::hasAction(int cgsId) const
{
    for (const Cgs& c : _cgss)
        if (c.id == cgsId)
            return true;
    return false;
}

bool EdgeAnimePlayer::activateAction(int cgsId)
{
    if (cgsId == _activeCgs)
        return true;  // the client's setActiveCgs no-ops on the current one
    return restartAction(cgsId);
}

bool EdgeAnimePlayer::restartAction(int cgsId)
{
    for (const Cgs& c : _cgss)
    {
        if (c.id != cgsId)
            continue;
        _lastValidCgs = _activeCgs;
        _activeCgs    = c.id;
        _activeAction = c.action;
        _frames       = c.frames;  // the active copy `buildFrame`/`update` read
        _idx          = 0;
        _counter      = 0;
        _built        = -1;
        _stopped      = false;
        _finished     = false;
        _plays        = 0;
        return true;
    }
    return false;
}

void EdgeAnimePlayer::setAnimeCounter(int ticks)
{
    // The client writes the same field its advance comparison reads (`+0x30c`), so N ticks bring the next
    // frame change N ticks closer (`EdgeAnime::setAnimeCounter` 0x1ee91ec).
    _counter = (float)ticks;
}

const EdgeAnimePlayer::Cgs* EdgeAnimePlayer::activeCgs() const
{
    for (const Cgs& c : _cgss)
        if (c.id == _activeCgs)
            return &c;
    return nullptr;
}

// The client's `EdgeAnime::getSize(1)` walk (addresses in the header). Only the PART geometry enters the box --
// `getImgW/getImgH/getPosX/getPosY`, what the client reads; the frame's pos is an offset, not the sheet's extent.
ax::Rect EdgeAnimePlayer::drawnBounds() const
{
    // `animeSize()` discards minY/maxY, but the body hangs ABOVE the node (`_ySign` -1), spanning
    // [P - s*maxY, P - s*minY] -- without minY/maxY that offset is unrecoverable.
    const Cgs* cgs = activeCgs();
    if (cgs == nullptr)
        return ax::Rect();
    float minX = 0.0f, minY = 0.0f, maxX = 0.0f, maxY = 0.0f;
    bool any = false;
    for (const Frame& f : cgs->frames)
    {
        if (f.cggIndex < 0 || static_cast<std::size_t>(f.cggIndex) >= _groups.size())
            continue;
        for (const Part& p : _groups[f.cggIndex].parts)
        {
            const float x0 = p.posX, y0 = p.posY;
            const float x1 = p.posX + p.imgW, y1 = p.posY + p.imgH;
            if (!any)
            {
                minX = x0;
                minY = y0;
                maxX = x1;
                maxY = y1;
                any  = true;
            }
            else
            {
                minX = std::min(minX, x0);
                minY = std::min(minY, y0);
                maxX = std::max(maxX, x1);
                maxY = std::max(maxY, y1);
            }
        }
    }
    if (!any)
        return ax::Rect();
    const float s = getScaleX();
    return ax::Rect(minX * s, -maxY * s, (maxX - minX) * s, (maxY - minY) * s);
}

ax::Vec2 EdgeAnimePlayer::animeSize() const
{
    const Cgs* cgs = activeCgs();
    if (cgs == nullptr)
        return ax::Vec2(0.0f, 0.0f);
    float minX = 0.0f, minY = 0.0f, maxX = 0.0f, maxY = 0.0f;
    bool any = false;
    for (const Frame& f : cgs->frames)
    {
        if (f.cggIndex < 0 || static_cast<std::size_t>(f.cggIndex) >= _groups.size())
            continue;
        for (const Part& p : _groups[f.cggIndex].parts)
        {
            const float x0 = p.posX, y0 = p.posY;
            const float x1 = p.posX + p.imgW, y1 = p.posY + p.imgH;
            if (!any)
            {
                minX = x0;
                minY = y0;
                maxX = x1;
                maxY = y1;
                any  = true;
            }
            else
            {
                minX = std::min(minX, x0);
                minY = std::min(minY, y0);
                maxX = std::max(maxX, x1);
                maxY = std::max(maxY, y1);
            }
        }
    }
    return any ? ax::Vec2(maxX - minX, maxY - minY) : ax::Vec2(0.0f, 0.0f);
}

void EdgeAnimePlayer::advanceCgs()
{
    const Cgs* c = activeCgs();
    if (!c)
    {
        _idx = 0;
        return;
    }
    const int last = (int)_frames.size() - 1;
    switch (c->afterMode)
    {
    case 0:  // restart
        _idx = 0;
        break;
    case 1:  // hold the last frame (the client steps its index back to count-1 and marks finished)
        _idx      = last;
        _finished = true;
        break;
    case 2:  // chain to nextCgsId, falling back to the last valid one
        if (c->nextCgsId != 0 && activateAction(c->nextCgsId))
            break;
        if (_lastValidCgs != 0 && _lastValidCgs != _activeCgs && activateAction(_lastValidCgs))
            break;
        _idx = last;  // no chain target: hold rather than blank
        break;
    case 3:  // stop
        _stopped  = true;
        _idx      = last;
        _finished = true;
        break;
    case 4:  // play `playCount` times, then chain (or stop)
        if (c->playCount > 0 && ++_plays < c->playCount)
        {
            _idx = 0;
            break;
        }
        _plays = 0;
        if (c->nextCgsId != 0 && activateAction(c->nextCgsId))
            break;
        _stopped  = true;
        _finished = true;
        _idx      = last;
        break;
    default:
        _idx = 0;
        break;
    }
}
