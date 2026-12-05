#include "Ss5Motion.h"
#include "core/Log.h"
#include "QuestResultAnimationData.h"

#include "BattleMokujinData.h"  // the battle packs instantiate the same player (see the end)

#include <cmath>  // std::fmod, for the loop wrap

using namespace ax;

namespace
{

// Each pack's types: the baker emits one namespace per pack, with the same shapes under different
// names. The player is one implementation; this traits pair is the only per-pack knowledge it needs.
template <class M>
struct PackTraits;
template <>
struct PackTraits<titlepack::Motion>
{
    using Part     = titlepack::Part;
    using CellRef  = titlepack::CellRef;
    using Instance = titlepack::Instance;
    static const CellRef* cells() { return titlepack::kCells; }
    static int cellCount() { return titlepack::kCellCount; }
    static const titlepack::Motion* const* motions() { return titlepack::kMotions; }
    static int motionCount() { return titlepack::kMotionCount; }
};
template <>
struct PackTraits<qresult::Motion>
{
    using Part     = qresult::Part;
    using CellRef  = qresult::CellRef;
    using Instance = qresult::Instance;
    static const CellRef* cells() { return qresult::kCells; }
    static int cellCount() { return qresult::kCellCount; }
    static const qresult::Motion* const* motions() { return qresult::kMotions; }
    static int motionCount() { return qresult::kMotionCount; }
};
template <>
struct PackTraits<battlemokujin::Motion>
{
    using Part     = battlemokujin::Part;
    using CellRef  = battlemokujin::CellRef;
    using Instance = battlemokujin::Instance;
    static const CellRef* cells() { return battlemokujin::kCells; }
    static int cellCount() { return battlemokujin::kCellCount; }
    static const battlemokujin::Motion* const* motions() { return battlemokujin::kMotions; }
    static int motionCount() { return battlemokujin::kMotionCount; }
};
/** The channel value for `frame`: the track's sample if it has one, else the part's constant. */
float sample(const float* track, float constant, int frame)
{
    return track ? track[frame] : constant;
}
}  // namespace

template <class MotionT>
Ss5MotionT<MotionT>* Ss5MotionT<MotionT>::create(const MotionT* motion, const std::string& packDir, int loop)
{
    return createDriven(motion, packDir, loop, true);
}

template <class MotionT>
Ss5MotionT<MotionT>* Ss5MotionT<MotionT>::createDriven(const MotionT* motion,
                                                       const std::string& packDir,
                                                       int loop,
                                                       bool drive)
{
    auto* p = new (std::nothrow) Ss5MotionT<MotionT>();
    if (!p || !p->build(motion, packDir, drive, loop))
    {
        if (p)
            p->release();
        return nullptr;
    }
    p->autorelease();
    return p;
}

template <class MotionT>
bool Ss5MotionT<MotionT>::build(const MotionT* motion, const std::string& packDir, bool drive, int loop)
{
    _drive = drive;
    _loop  = loop;
    _trace = std::getenv("PROBE_SS5_TRACE") != nullptr;
    if (!motion || motion->partCount <= 0)
    {
        printf("SS5MOTION: no motion to build\n");
        return false;
    }
    _motion = motion;

    const std::string atlasPath = packDir + "/" + motion->image;
    _atlas                      = Director::getInstance()->getTextureCache()->addImage(atlasPath);
    if (!_atlas)
    {
        logx::emit(
            logx::Cat::Content, logx::Level::Error, "content.missing",
            logx::fmt("SS5MOTION: atlas '%s' UNRESOLVED - '%s' cannot be built", atlasPath.c_str(), motion->name),
            {{"logical", atlasPath}, {"kind", "atlas"}});
        return false;
    }

    // Pass 1: a node per part. The null parts (cell < 0) still need a node, because their CHILDREN are
    // positioned against them - skipping them would flatten the tree and move everything under them.
    _nodes.reserve(motion->partCount);
    _sprites.reserve(motion->partCount);
    for (int i = 0; i < motion->partCount; ++i)
    {
        const typename PackTraits<MotionT>::Part& part = motion->parts[i];
        Node* origin = Node::create();  // the part's ORIGIN: children hang here, at the position, not the anchor
        Node* node   = nullptr;
        if (part.cell >= 0)
        {
            if (part.cell >= PackTraits<MotionT>::cellCount())
            {
                printf("SS5MOTION: '%s' part '%s' names cell %d of %d\n", motion->name, part.name, part.cell,
                       PackTraits<MotionT>::cellCount());
                return false;
            }
            const typename PackTraits<MotionT>::CellRef& c = PackTraits<MotionT>::cells()[part.cell];
            auto* sp = Sprite::createWithTexture(_atlas, Rect(c.x, c.y, c.w, c.h));
            if (!sp)
            {
                printf("SS5MOTION: '%s' part '%s' cell '%s' (%g,%g,%g,%g) failed to make a sprite\n", motion->name,
                       part.name, c.name, c.x, c.y, c.w, c.h);
                return false;
            }
            sp->setAnchorPoint(Vec2(0.5f, 0.5f));  // SS5 draws a cell centred on its part origin
            if (part.additive)
                sp->setBlendFunc(BlendFunc::ADDITIVE);
            sp->setOpacity((uint8_t)part.alpha);
            origin->addChild(sp);  // at (0,0): the origin IS the cell's centre
            node = sp;
        }
        origin->setScaleX(part.sx);
        origin->setScaleY(part.sy);
        // The pack measures y DOWNWARD from the parent; Axmol's node space is y-up.
        origin->setPosition(Vec2(part.x, -part.y));
        _nodes.push_back(origin);
        _sprites.push_back(node);
        // An instance part PLAYS another motion of the same pack, at its own origin
        // (`SS5Player::setPartsParentage` creates it, `setFrame` advances it: SS5Player.cpp:1416/2246).
        Ss5MotionT* sub = nullptr;
        if (part.instance != nullptr)
        {
            const int mi = part.instance->motion;
            if (mi < 0 || mi >= PackTraits<MotionT>::motionCount())
                printf("SS5MOTION: '%s' part '%s' names motion %d of %d\n", motion->name, part.name, mi,
                       PackTraits<MotionT>::motionCount());
            else
                // drive = FALSE: the parent sets this child's frame. Scheduling it as well made each sparkle
                // keep its own 30-frame clock and restart every second, on top of the parent's.
                sub = Ss5MotionT::createDriven(PackTraits<MotionT>::motions()[mi], packDir, 0, false);
            if (sub != nullptr)
            {
                origin->addChild(sub);
            }
            else
                printf("SS5MOTION: '%s' part '%s' could not build its instance motion\n", motion->name, part.name);
        }
        _subs.push_back(sub);
    }

    // Pass 2: parent them. Draw order is the parts array order (the pack's frame-stream order), so the
    // nodes are added in that order and later indices paint on top - which is the pack's own rule.
    for (int i = 0; i < motion->partCount; ++i)
    {
        const int parent = motion->parts[i].parent;
        if (parent < 0)
            addChild(_nodes[i]);
        else if (parent < motion->partCount)
            _nodes[parent]->addChild(_nodes[i]);
        else
        {
            printf("SS5MOTION: '%s' part '%s' names parent %d of %d\n", motion->name, motion->parts[i].name, parent,
                   motion->partCount);
            return false;
        }
    }

    // A null part must not pass its own opacity down: the pack's alpha is absolute per part.
    setCascadeOpacityEnabled(false);

    // The scheduler drives it, so the motion pulses even when nothing else on the screen asks. A DRIVEN
    // child is the exception: its parent sets its frame, so it must not also advance on its own.
    if (_drive)
        scheduleUpdate();

    printf("SS5MOTION: '%s' built - %d parts, %d frames @ %dfps, atlas '%s' %gx%g\n", motion->name, motion->partCount,
           motion->frames, motion->fps, motion->image, _atlas->getContentSize().width, _atlas->getContentSize().height);
    // Print the two parts whose placement is the whole point of the layout work, so a run shows where
    // the prompt lands without anyone having to trust it.
    for (int i = 0; i < motion->partCount; ++i)
    {
        const typename PackTraits<MotionT>::Part& part = motion->parts[i];
        if (part.cell < 0)
            continue;
        const typename PackTraits<MotionT>::CellRef& c = PackTraits<MotionT>::cells()[part.cell];
        printf("SS5MOTION:   part[%d] %-12s cell %-12s %gx%g at (%.0f,%.0f) scale %.2fx%.2f %s\n", i, part.name, c.name,
               c.w, c.h, part.x, part.y, part.sx, part.sy, part.additive ? "ADD" : "MIX");
    }
    fflush(stdout);
    return true;
}

template <class MotionT>
void Ss5MotionT<MotionT>::restart()
{
    _elapsed = 0.0f;
    _frame   = -1;
    _wrapped = false;
    _done    = false;
}

template <class MotionT>
void Ss5MotionT<MotionT>::update(float dt)
{
    if (!_motion || _done)
        return;
    _elapsed += dt;
    const float span = (float)_motion->frames / (float)_motion->fps;
    // `loop == 0` is FOREVER (SS5Player.cpp:844), the title's pulse. A finite loop HOLDS its last frame:
    // wrapping restarted the motion for the tick before removal, so the sparkles replayed their first frames.
    if (_loop != 0 && _elapsed >= span * (float)_loop)
    {
        const int last = _motion->frames - 1;
        if (_frame != last)
        {
            _frame = last;
            apply(last);
        }
        _wrapped = true;
        _done    = true;
        return;
    }
    float t = std::fmod(_elapsed, span);
    if (t < 0.0f)
        t += span;
    const int frame = (int)(t * (float)_motion->fps);
    if (frame == _frame)
        return;
    if (_frame >= 0 && frame < _frame)  // the playhead wrapped: one full span has played
        _wrapped = true;
    _frame = frame;
    apply(frame);

    // A line a second (30fps). The point is not decoration: without it a run cannot distinguish
    // "playing" from "frozen on frame 0", and the two look identical in a screenshot.
    if (frame % _motion->fps == 0)
    {
        printf("SS5MOTION: '%s' frame %3d/%d", _motion->name, frame, _motion->frames);
        for (int i = 0; i < _motion->partCount; ++i)
        {
            const typename PackTraits<MotionT>::Part& p = _motion->parts[i];
            if (p.cell < 0)
                continue;
            if (!(_sprites[i] != nullptr ? _sprites[i] : _nodes[i])->isVisible())
            {
                printf(" %s=hidden", p.name);
                continue;
            }
            printf(" %s(a=%.0f", p.name, sample(p.trackAlpha, p.alpha, frame));
            if (p.trackSx || p.trackSy)
                printf(",s=%.2fx%.2f", sample(p.trackSx, p.sx, frame), sample(p.trackSy, p.sy, frame));
            if (p.trackX)
                printf(",x=%.0f", sample(p.trackX, p.x, frame));
            printf(")");
        }
        printf("\n");
        fflush(stdout);
    }
}

template <class MotionT>
void Ss5MotionT<MotionT>::setFrameNumber(int frame)
{
    if (_motion == nullptr)
        return;
    const int f = std::max(0, std::min(frame, _motion->frames - 1));
    if (f == _frame)
        return;
    _frame = f;
    apply(f);
}

// The instance rule (`ss::Player::setFrame`, SS5Player.cpp:2316-2380): span = end-start+1, playhead =
// parentFrame*speed - keyframe, a finite loop count CLAMPS at the span's end, REVERSE reads it backwards.
template <class MotionT>
void Ss5MotionT<MotionT>::driveInstance(int i, int frame)
{
    const typename PackTraits<MotionT>::Part& part   = _motion->parts[i];
    const typename PackTraits<MotionT>::Instance& in = *part.instance;
    Ss5MotionT* sub                                  = _subs[i];
    if (sub == nullptr)
        return;
    const int span = in.end - in.start + 1;
    int reftime    = (int)(frame * in.speed) - in.keyframe;
    if (reftime < 0 || span <= 0)
    {
        sub->setVisible(false);  // not alive yet: the pack's own `continue`
        return;
    }
    sub->setVisible(true);
    if ((in.loopFlags & 1) == 0 && reftime / span >= in.loop)  // not INFINITY, loops exhausted
        reftime = span - 1;
    const int temp = reftime % span;
    sub->setFrameNumber(in.start + ((in.loopFlags & 2) != 0 ? span - 1 - temp : temp));
    // `PROBE_SS5_TRACE=1`: the instance's own playhead, every 5 parent frames. A repeat is a `sub` that
    // falls while `parent` still climbs; without this line the two are indistinguishable in a log.
    if (_trace && frame % 5 == 0)
        std::printf("SS5INST: part %d parent %d -> sub %d (reftime %d of %d)\n", i, frame, sub->currentFrame(), reftime,
                    span);
}

template <class MotionT>
void Ss5MotionT<MotionT>::apply(int frame)
{
    for (int i = 0; i < _motion->partCount; ++i)
    {
        const typename PackTraits<MotionT>::Part& part = _motion->parts[i];
        Node* origin                                   = _nodes[i];
        origin->setPosition(Vec2(sample(part.trackX, part.x, frame), -sample(part.trackY, part.y, frame)));
        origin->setScaleX(sample(part.trackSx, part.sx, frame));
        origin->setScaleY(sample(part.trackSy, part.sy, frame));
        origin->setRotation(sample(part.trackRot, part.rot, frame));
        if (part.instance != nullptr)
            driveInstance(i, frame);
        if (_sprites[i] == nullptr)
            continue;
        _sprites[i]->setOpacity((uint8_t)sample(part.trackAlpha, part.alpha, frame));
        if (part.trackVisible)
            _sprites[i]->setVisible(part.trackVisible[frame] > 0.5f);
    }
}

template class Ss5MotionT<titlepack::Motion>;
template class Ss5MotionT<battlemokujin::Motion>;
template class Ss5MotionT<qresult::Motion>;
