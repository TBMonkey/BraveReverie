#include "FxAbViewer.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "AppPaths.h"
#include "BmbEffect.h"   // the client's own runtime
#include "ClientData.h"  // envStr, PROBE_EFFECT (the capture dir)
#include "ClientText.h"  // the labels
#include "core/Log.h"

#if defined(__has_include)
#    if __has_include("axmol/axmol.h")
#        include "axmol/axmol.h"
#    else
#        include "cocos2d.h"
#    endif
#else
#    include "cocos2d.h"
#endif

using namespace ax;

std::string fxBmbRoot()
{
    return envStr("PROBE_BMB_ROOT", apppaths::dataPath("FFBE_Corpus/pre_convert/battle_effect/"));
}

std::string fxEfkRoot()
{
    return envStr("PROBE_FX_ROOT", apppaths::dataPath("FFBE_Corpus/converted/battle_effect/"));
}

FxAbViewer* FxAbViewer::create(float designW, float designH, const std::string& subjectStem)
{
    auto* p = new (std::nothrow) FxAbViewer();
    if (p == nullptr)
        return nullptr;
    if (!p->initViewer(designW, designH, subjectStem))
    {
        delete p;
        return nullptr;
    }
    p->autorelease();
    return p;
}

bool FxAbViewer::initViewer(float designW, float designH, const std::string& subjectStem)
{
    if (!Node::init())
        return false;
    _designW = designW;
    _designH = designH;
    _stem    = subjectStem;
    _scale   = 1136.0f / std::min(designW, designH);  // the client's field scale (BT-028)
    // Overridable because a control asset authored for a perspective viewer (the Effekseer Sample set is ~3 world
    // units tall) is a couple of pixels at the field scale. Scale is what makes such a control observable.

    if (const char* s = std::getenv("PROBE_EFFECT_SCALE"))
    {
        const float pct = std::atof(s);
        if (pct > 0.0f)
        {
            _scale = pct / 100.0f;
            printf("FXAB: scale overridden by PROBE_EFFECT_SCALE to %.4f (%s%%)\n", _scale, s);
        }
        else
            printf("FXAB: PROBE_EFFECT_SCALE '%s' is not a positive percent -- keeping the field scale %.4f\n", s,
                   _scale);
    }

    auto withSlash = [](std::string r) {
        if (!r.empty() && r.back() != '/')
            r += '/';
        return r;
    };
    _bmbPath           = withSlash(fxBmbRoot()) + _stem + ".bmb";
    _efkPath           = withSlash(fxEfkRoot()) + _stem + ".efkefc";
    const auto fu      = FileUtils::getInstance();
    const bool haveBmb = fu->isFileExist(_bmbPath);
    const bool haveEfk = fu->isFileExist(_efkPath);
    printf("FXAB: subject '%s'\n", _stem.c_str());
    if (haveBmb)
        printf("FXAB:   bmb=%s\n", _bmbPath.c_str());
    else
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("FXAB:   bmb=%s  MISSING", _bmbPath.c_str()), {{"logical", _bmbPath}, {"kind", "file"}});
    if (haveEfk)
        printf("FXAB:   efk=%s\n", _efkPath.c_str());
    else
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("FXAB:   efk=%sMISSING", _efkPath.c_str()), {{"logical", _efkPath}, {"kind", "file"}});
    fflush(stdout);
    if (!haveBmb && !haveEfk)
    {
        printf("FXAB: neither arm is on disk -- nothing to compare\n");
        return false;
    }

    // The flat backdrop: the isolation screen's own constant, so what changes is the effect and only it.
    if (const char* bg = std::getenv("PROBE_FX_BG"))
    {
        int r = 0, g = 0, b = 0;
        if (std::sscanf(bg, "%d,%d,%d", &r, &g, &b) == 3)
        {
            auto* plate = LayerColor::create(Color32((uint8_t)r, (uint8_t)g, (uint8_t)b, 255), designW, designH);
            plate->setAnchorPoint(Vec2(0.0f, 0.0f));
            addChild(plate, -1);
        }
    }

    // The viewer LOOPS both arms: a comparison surface, not a one-shot playback. `PROBE_FX_LOOP=0` restores
    // the client's own semantics for a recipe that wants them.
    if (std::getenv("PROBE_FX_LOOP") == nullptr)
        apppaths::setEnv("PROBE_FX_LOOP", "1");

    if (haveBmb)
    {
        _bmb    = BmbEffectEmitter::create(_bmbPath, static_cast<int>(designW), static_cast<int>(designH));
        _hasBmb = _bmb != nullptr && _bmb->ok();
        printf("FXAB: bishamon runtime %s\n", _hasBmb ? "ready" : "FAILED");
        if (_hasBmb)
            addChild(_bmb, 0);
        else
            _bmb = nullptr;
    }
    if (haveEfk)
    {
        // The effect's own directory must be a search path or its relative refs (`effect_resource/...`,
        // `../textures/...`) cannot resolve. Without this the effect loads but its textures are simply absent.
        const auto slash = _efkPath.rfind('/');
        if (slash != std::string::npos)
        {
            const std::string dir = _efkPath.substr(0, slash + 1);
            auto* fu              = ax::FileUtils::getInstance();
            fu->addSearchPath(dir);
            fu->addSearchPath(dir + "../");
            printf("FXAB: asset search path += '%s'\n", dir.c_str());
        }
        _effect = efk::Effect::create(_efkPath, 1.0f);
        printf("FXAB: effekseer effect %s\n", _effect != nullptr ? "loaded" : "FAILED");
        if (_effect != nullptr)
        {
            _mgr = efk::EffectManager::create(ax::Size(designW, designH));
            if (_mgr != nullptr)
            {
                _mgr->setIsDistortionEnabled(true);
                _emit = efk::EffectEmitter::create(_mgr);
                if (_emit != nullptr)
                {
                    _emit->setEffect(_effect);
                    _emit->setIsLooping(true);
                    _emit->setScale(_scale);
                    _emit->setPosition(Vec2(designW * 0.5f, designH * 0.5f));
                    addChild(_emit, 0);
                    _hasEfk = true;
                }
            }
            if (!_hasEfk)
                printf("FXAB: effekseer manager/emitter FAILED -- the EFK arm is absent\n");
        }
    }

    // The banner: which arm is live, and the frame it is on. The frame number is the whole point -- it is how a
    // swap is checked as "the same instant" rather than "about the same moment".
    _banner = ClientText::createLabel("", 18.0f, Color32(235, 235, 235, 255));
    if (_banner != nullptr)
    {
        _banner->setAnchorPoint(Vec2(0.5f, 0.5f));
        _banner->setPosition(Vec2(designW * 0.5f, designH - 26.0f));
        addChild(_banner, 10);
    }
    auto* hint = ClientText::createLabel("TAB swap · R restart · SPACE freeze · ,/. step frame", 14.0f,
                                         Color32(195, 195, 195, 255));
    if (hint != nullptr)
    {
        hint->setAnchorPoint(Vec2(0.5f, 0.5f));
        hint->setPosition(Vec2(designW * 0.5f, 14.0f));
        addChild(hint, 10);
    }

    // Default: BMB when both exist (it is the ground truth). `PROBE_FX_AB_ARM=efk|bmb` overrides it: a headless
    // A/B must name the arm, or a pin-vs-fork run compares the client against itself and reads 0 px, every time.
    _arm = (!_hasEfk || _hasBmb) ? Arm::Efk : Arm::Bmb;  // TEMP AX3PROBE
    if (const char* a = std::getenv("PROBE_FX_AB_ARM"))
    {
        const std::string want(a);
        if ((want == "efk" || want == "2") && _hasEfk)
            _arm = Arm::Efk;
        else if ((want == "bmb" || want == "1") && _hasBmb)
            _arm = Arm::Bmb;
        else
            printf("FXAB: PROBE_FX_AB_ARM='%s' is not an arm this viewer has -- keeping %s\n", a,
                   _arm == Arm::Bmb ? "BMB" : "EFK");
    }
    _headless = std::getenv("PROBE_FX_AB_CAPTURE") != nullptr;
    show(_arm);

    auto* keys         = EventListenerKeyboard::create();
    keys->onKeyPressed = [this](EventKeyboard* e) {
        switch (e->getKeyCode())
        {
        case EventKeyboard::KeyCode::KEY_TAB:
            show(_arm == Arm::Bmb ? Arm::Efk : Arm::Bmb);
            break;
        case EventKeyboard::KeyCode::KEY_R:
            restart();
            break;
        case EventKeyboard::KeyCode::KEY_SPACE:
            _paused = !_paused;
            printf("FXAB: %s at frame %d\n", _paused ? "FROZEN" : "running", _frames);
            fflush(stdout);
            break;
        case EventKeyboard::KeyCode::KEY_COMMA:
        case EventKeyboard::KeyCode::KEY_PERIOD:
            stepFrame();
            break;
        default:
            return;
        }
        fflush(stdout);
    };
    _eventDispatcher->addEventListenerWithSceneGraphPriority(keys, this);

    printf(
        "FXAB: viewer up -- TAB swaps the arm (restarting both on frame 0), R restarts, SPACE freezes,\n"
        "FXAB:   , / . step one frame.  Scale %.3f (BT-028).\n",
        _scale);
    fflush(stdout);
    _ok = true;
    return true;
}

void FxAbViewer::onEnter()
{
    Node::onEnter();
    if (_keys != nullptr)
        _eventDispatcher->addEventListenerWithSceneGraphPriority(_keys, this);
}

void FxAbViewer::show(Arm arm)
{
    _arm    = arm;
    _frames = 0;
    if (_bmb != nullptr)
        _bmb->setVisible(arm == Arm::Bmb);
    if (_emit != nullptr)
        _emit->setVisible(arm == Arm::Efk);
    // Restart so a swap lands on frame 0: the comparison is then the same instant, not two different ones.
    if (arm == Arm::Bmb && _bmb != nullptr)
    {
        _bmb->setEffectPosition(_designW * 0.5f, _designH * 0.5f);
        _bmb->resetAnimations();  // a finished one-shot is inert until it is rewound
    }
    if (arm == Arm::Efk && _emit != nullptr)
    {
        _emit->stop();
        _emit->play(0);
    }
    printf("FXAB: %s on screen (frame 0)\n", armName());
    stampBanner();
    fflush(stdout);
}

void FxAbViewer::restart()
{
    _paused = false;
    if (_arm == Arm::Bmb && _bmb != nullptr)
    {
        _bmb->setEffectPosition(_designW * 0.5f, _designH * 0.5f);
        _bmb->resetAnimations();
    }
    if (_arm == Arm::Efk && _emit != nullptr)
    {
        _emit->stop();
        _emit->play(0);
    }
    _frames = 0;
    printf("FXAB: restarted %s at frame 0\n", armName());
    stampBanner();
    fflush(stdout);
}

void FxAbViewer::stepFrame()
{
    _paused = true;
    // One 1/60 step, exactly what tick() does, so a step is not a different clock.
    const float dt = 1.0f / 60.0f;
    ++_frames;
    if (_arm == Arm::Efk && _mgr != nullptr)
        _mgr->update(dt);
    if (_arm == Arm::Bmb && _bmb != nullptr)
        _bmb->step(dt);
    printf("FXAB: step -> %s frame %d\n", armName(), _frames);
    stampBanner();
    fflush(stdout);
}

void FxAbViewer::stampBanner()
{
    if (_banner != nullptr)
        _banner->setString(std::string(armName()) + "   frame " + std::to_string(_frames));
}

void FxAbViewer::tick(float dtSeconds)
{
    if (!_ok || _paused)
        return;
    ++_frames;
    if (_arm == Arm::Efk && _mgr != nullptr)
        _mgr->update(dtSeconds);
    if (_arm == Arm::Bmb && _bmb != nullptr)
        _bmb->step(dtSeconds);
    stampBanner();
    if (_headless)
        captureFrame();
}

void FxAbViewer::captureFrame()
{
    const char* dirEnv     = std::getenv("PROBE_FX_AB_DIR");
    const std::string dir  = dirEnv ? std::string(dirEnv) : std::string("/tmp/fxab");
    const std::string path = dir + "/f" + std::to_string(_frames) + "_" + armName() + ".png";
    utils::captureScreen([path](RefPtr<Image> image) {
        if (!image)
        {
            printf("FXAB_CAPTURE: %s ok=no\n", path.c_str());
            fflush(stdout);
            return;
        }
        const bool ok = image->saveToFile(path);
        printf("FXAB_CAPTURE: %s ok=%s\n", path.c_str(), ok ? "yes" : "no");
        fflush(stdout);
    });
}

void FxAbViewer::beginPass(AxRenderArg state, float globalZOrder)
{
    // Only the ON-SCREEN arm runs its pass: Effekseer's begin/end issue GL calls into the context the Bishamon guest
    // draws in, and the middleware caches bindings across frames -- running the hidden arm's pass perturbs them.
    if (_arm == Arm::Efk && _mgr != nullptr)
        _mgr->begin(state, globalZOrder);
}

void FxAbViewer::endPass(AxRenderArg state, float globalZOrder)
{
    if (_arm == Arm::Efk && _mgr != nullptr)
        _mgr->end(state, globalZOrder);
}