#include "DevFxPanel.h"

#include "AppPaths.h"

#include <cstdio>
#include <cstdlib>
#include <string>

#include "BattleEffects.h"
#include "ClientData.h"  // envStr
#include "ClientText.h"  // the button labels

using namespace ax;

namespace
{
/** The buttons' box, in the canvas's own units (the layout's 960-tall space). */
constexpr float kButtonW    = 150.0f;
constexpr float kButtonH    = 44.0f;
constexpr float kButtonGap  = 14.0f;
constexpr float kButtonFont = 19.0f;
constexpr float kMargin     = 12.0f;

// A dev affordance ships no art of its own: a flat plate keeps the label legible over the battle field.
const Color32 kPlate(28, 28, 34, 205);
const Color32 kBmbFg(255, 214, 140, 255);  // the client's own runtime
const Color32 kEfkFg(150, 214, 255, 255);  // the conversion
}  // namespace

std::string devFxSubjectPath(const std::string& stem, bool bmb)
{
    if (stem.empty())
        return {};
    std::string root = bmb ? envStr("PROBE_BMB_ROOT", apppaths::dataPath("FFBE_Corpus/pre_convert/battle_effect/"))
                           : envStr("PROBE_FX_ROOT", apppaths::dataPath("FFBE_Corpus/converted/battle_effect/"));
    if (!root.empty() && root.back() != '/')
        root += '/';
    const std::string path = root + stem + (bmb ? ".bmb" : ".efkefc");
    return FileUtils::getInstance()->isFileExist(path) ? path : std::string();
}

DevFxPanel* DevFxPanel::create(BattleEffects* fx,
                               ax::Node* canvas,
                               float designW,
                               float designH,
                               const std::string& subject)
{
    if (fx == nullptr || canvas == nullptr)
    {
        printf("DEVFX: no effect layer or canvas -- the panel is not built\n");
        return nullptr;
    }
    auto* p = new (std::nothrow) DevFxPanel();
    if (p && p->initPanel(fx, canvas, designW, designH, subject))
    {
        p->autorelease();
        return p;
    }
    delete p;
    return nullptr;
}

bool DevFxPanel::initPanel(BattleEffects* fx,
                           ax::Node* canvas,
                           float designW,
                           float designH,
                           const std::string& subject)
{
    if (!Node::init())
        return false;
    _fx      = fx;
    _canvas  = canvas;
    _subject = subject;
    _spawn   = Vec2(designW * 0.5f, designH * 0.5f);  // the field centre, canvas-local
    if (const char* o = std::getenv("PROBE_DEVFX_POS"))
    {
        float ox = 0.0f, oy = 0.0f;
        if (std::sscanf(o, "%f,%f", &ox, &oy) == 2)
        {
            _spawn = Vec2(ox, oy);
            printf("DEVFX: spawn point overridden by PROBE_DEVFX_POS to (%.1f,%.1f)\n", ox, oy);
        }
        else
            printf("DEVFX: PROBE_DEVFX_POS '%s' is not x,y -- keeping the centre (%.1f,%.1f)\n", o, _spawn.x, _spawn.y);
    }

    // Both arms must be ready, whichever button is pressed first.
    fx->prepareDev();
    reportSubject();

    // Bottom-right of the canvas, above the footer row. The plates are CHILDREN, so their rects are
    // panel-local and the node carries the canvas placement: one space, no offset to keep in sync.
    const float panelX = designW - kMargin - (kButtonW * 2.0f + kButtonGap);
    struct Spec
    {
        const char* name;
        const char* text;
        Color32 fg;
    };
    const Spec specs[] = {
        {"dev_fxbmb", "BMB", kBmbFg},
        {"dev_fxefk", "EFK", kEfkFg},
    };
    for (int i = 0; i < 2; ++i)
    {
        const float px = i == 0 ? 0.0f : kButtonW + kButtonGap;
        auto* plate    = LayerColor::create(kPlate, kButtonW, kButtonH);
        plate->setAnchorPoint(Vec2(0.0f, 0.0f));
        plate->setPosition(Vec2(px, 0.0f));
        plate->setName(specs[i].name);
        addChild(plate, 0);
        if (auto* label = ClientText::createLabel(specs[i].text, kButtonFont, specs[i].fg))
        {
            label->setAnchorPoint(Vec2(0.5f, 0.5f));
            label->setPosition(Vec2(kButtonW * 0.5f, kButtonH * 0.5f));
            plate->addChild(label, 1);
        }
        printf("DEVFX: button %-10s '%s' panel-local (%.0f,0) %.0fx%.0f -> canvas (%.0f,%.0f)\n", specs[i].name,
               specs[i].text, px, kButtonW, kButtonH, panelX + px, kMargin);
    }

    // The panel's content box covers both buttons, so the engine's own camera pick (`Node::onPointerHitTest`,
    // `scene/Node.cpp` 2288) accepts the ray before the per-button narrowing below.
    setContentSize(Vec2(kButtonW * 2.0f + kButtonGap, kButtonH));
    setAnchorPoint(Vec2(0.0f, 0.0f));
    setPosition(Vec2(panelX, kMargin));

    // ONE listener for the panel, attached to the panel node so it sorts with the battle's own pointer rule: a
    // press inside either button is decided here and never reaches the tile flick under it.
    auto* listener          = PointerEventListener::create();
    listener->onPointerDown = [this](ax::PointerEvent* e) {
        const int arm = hitTest(convertToNodeSpace(e->getWorldPoint()));
        if (arm == 0)
            return false;  // not on a button: the battle's tile rule keeps the press
        _pressed = arm;
        printf("DEVFX: %s pressed\n", arm == 1 ? "BMB" : "EFK");
        fflush(stdout);
        e->stopPropagation();
        return true;  // claim it, so this listener gets the up (an unclaimed down never does)
    };
    listener->onPointerUp = [this](ax::PointerEvent* e) {
        const int arm = _pressed;
        _pressed      = 0;
        if (arm == 0)
            return;
        if (hitTest(convertToNodeSpace(e->getWorldPoint())) == 0)
            printf("DEVFX: %s slid off -> cancelled (no fire)\n", arm == 1 ? "BMB" : "EFK");
        else
            play(arm == 1);
        fflush(stdout);
        e->stopPropagation();
    };
    listener->onPointerCancel = [this](ax::PointerEvent*) { _pressed = 0; };
    getEventDispatcher()->addEventListenerWithSceneGraphPriority(listener, this);

    // TAB swaps the arm, so the two are compared on the same instant rather than in sequence. Bound here and
    // not in the scene: the panel is the thing that knows which arm is live.
    auto* keys         = EventListenerKeyboard::create();
    keys->onKeyPressed = [this](EventKeyboard* e) {
        if (e->getKeyCode() != EventKeyboard::KeyCode::KEY_TAB)
            return;
        swapArm();
    };
    getEventDispatcher()->addEventListenerWithSceneGraphPriority(keys, this);

    printf("DEVFX: panel armed -- BMB = the client's own runtime, EFK = the converted .efkefc (D-11, dev only)\n");
    printf("DEVFX: TAB swaps the arm, re-firing the same subject from its frame 0 (the A/B comparison)\n");
    fflush(stdout);
    return true;
}

int DevFxPanel::hitTest(const Vec2& panelLocal) const
{
    if (panelLocal.y < 0.0f || panelLocal.y > kButtonH)
        return 0;
    for (int i = 0; i < 2; ++i)
    {
        const float x0 = i == 0 ? 0.0f : kButtonW + kButtonGap;
        if (panelLocal.x >= x0 && panelLocal.x <= x0 + kButtonW)
            return i + 1;
    }
    return 0;
}

void DevFxPanel::tickFire()
{
    if (_fireFrame == 0 || _frames++ < _fireFrame / 1000)
        return;
    const int arm = _fireFrame % 1000;
    _fireFrame    = 0;
    printf("DEVFX: headless fire at frame %d -> %s\n", _frames, arm == 1 ? "BMB" : "EFK");
    fflush(stdout);
    play(arm == 1);
}

void DevFxPanel::reportSubject() const
{
    const std::string bmbPath = devFxSubjectPath(_subject, /*bmb=*/true);
    const std::string efkPath = devFxSubjectPath(_subject, /*bmb=*/false);
    printf(
        "DEVFX: subject '%s' -- bmb=%s efk=%s\n"
        "       both buttons spawn it at (%.1f,%.1f) on the SAME clock, so a look compares the RUNTIMES, not "
        "the placement\n",
        _subject.c_str(), bmbPath.empty() ? "MISSING" : bmbPath.c_str(), efkPath.empty() ? "MISSING" : efkPath.c_str(),
        _spawn.x, _spawn.y);
    fflush(stdout);
}

void DevFxPanel::play(bool bmb)
{
    if (_fx == nullptr)
        return;
    const std::string bmbPath = devFxSubjectPath(_subject, /*bmb=*/true);
    const std::string efkPath = devFxSubjectPath(_subject, /*bmb=*/false);
    if ((bmb ? bmbPath : efkPath).empty())
    {
        printf("DEVFX: %s button -- '%s' has no %s on disk; nothing fired\n", bmb ? "BMB" : "EFK", _subject.c_str(),
               bmb ? ".bmb" : ".efkefc");
        fflush(stdout);
        return;
    }
    _liveArm = bmb ? 1 : 2;
    _fx->playDevSubject(bmb ? BattleEffects::DevArm::Bmb : BattleEffects::DevArm::Efk, efkPath, bmbPath, _spawn, 100);
}

void DevFxPanel::swapArm()
{
    // Re-fire the same subject on the OTHER arm, from its frame 0. Both arms are loaded by `prepareDev()`,
    // so the swap is immediate; the point is comparing the SAME instant, not two effects in sequence.
    if (_liveArm == 0)
    {
        printf("DEVFX: nothing fired yet -- press BMB or EFK first, then TAB swaps that instant\n");
        fflush(stdout);
        return;
    }
    play(_liveArm == 1 ? /*bmb=*/false : /*bmb=*/true);
    printf("DEVFX: swapped -> %s\n", _liveArm == 1 ? "BMB (client runtime)" : "EFK (Effekseer)");
    fflush(stdout);
}