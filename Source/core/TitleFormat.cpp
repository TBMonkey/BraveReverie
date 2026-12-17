#include "TitleFormat.h"

#include "Ss5Motion.h"
#include "res/ResourceProvider.h"

using namespace ax;

namespace
{
// The pack the title comes from, exactly where the game keeps it. Nothing here is copied out: the atlas,
// the cells and the motion tables all trace back to this directory's own `title_animation.ssbp`.
const res::Dir kPackDir("cpk_extract/en/resources/Ver112_resources_pretutorial/spritestudio/title_animation");

// PHASE STATE is file-scope, not a MainScene member: those statics live inside its `#if AX_PROBE_LINE == 2` block
// (the guard-leak shape). This module is 3.x-only. `rowRect` = the row's LAYOUT-space rect, or false + message.
bool rowRect(UiScene* ui, const std::string& row, const char* what, layout::LayoutRect& out);

UiScene* s_ui    = nullptr;
ax::Node* s_fade = nullptr;  // the cover, whose `FadeIn(1.0)` IS the gate
std::string s_formatName;    // the format CHOSEN at phase 1; phase 2 must rebuild the same one
bool s_phase2   = false;
float s_elapsed = 0.0f;  // accumulated ONLY to report when the gate opened

/** Build the format's motions. Phase 2 only - the client creates both players inside `setLayout()`. */
int buildMotions(UiScene* ui, const TitleFormat& fmt)
{
    int drawn = 0;

    // The logo motion: z 100, under the prompt's 255 and over the static cover. Its panel lands where `coverFrame`
    // does, so it ADDS only the wordmark (cut out of the panel) and the two streaks the cut-out masks.
    if (fmt.logoMotion && !fmt.logoRow.empty())
    {
        if (layout::LayoutRect r; rowRect(ui, fmt.logoRow, fmt.name.c_str(), r))
        {
            if (auto* motion = Ss5Motion::create(fmt.logoMotion, fmt.packDir))
            {
                // The logo pack takes the row's LEFT/TOP EDGE: anchor (0,0) at the layout top-left, flipped by
                // `placeNodeAnchor`.
                layout::placeNodeAnchor(motion, ui->frame(), r.topLeft(), {0.0f, 0.0f});
                motion->setLocalZOrder(100);
                ui->addChild(motion);
                ++drawn;
                printf("TITLE FORMAT: '%s' logo motion '%s' at row '%s' top-left (%.0f,%.0f), z 100\n",
                       fmt.name.c_str(), fmt.logoMotion->name, fmt.logoRow.c_str(), motion->getPositionX(),
                       motion->getPositionY());
            }
            else
                printf("TITLE FORMAT: '%s' logo motion '%s' could not be built\n", fmt.name.c_str(),
                       fmt.logoMotion->name);
        }
    }

    // The prompt: its node sits at the row's CENTRE (`addPlayer` x,y, 0x1e5c19c, plus `getTouchStartOffset()` = ZERO),
    // and its parts sit at (0,0) -- so the row's centre IS the prompt's centre.
    if (fmt.promptMotion && !fmt.promptRow.empty())
    {
        if (layout::LayoutRect r; rowRect(ui, fmt.promptRow, fmt.name.c_str(), r))
        {
            if (auto* motion = Ss5Motion::create(fmt.promptMotion, fmt.packDir))
            {
                // The prompt sits at the row's CENTRE (`addPlayer` x,y + `getTouchStartOffset()` = ZERO).
                layout::placeNodeAnchor(motion, ui->frame(), r.center(), {0.0f, 0.0f});
                motion->setLocalZOrder(255);  // the client's recovered z for the touch pack
                ui->addChild(motion);
                ++drawn;
                printf("TITLE FORMAT: '%s' prompt motion '%s' at row '%s' centre (%.0f,%.0f), z 255\n",
                       fmt.name.c_str(), fmt.promptMotion->name, fmt.promptRow.c_str(), motion->getPositionX(),
                       motion->getPositionY());
            }
            else
                printf("TITLE FORMAT: '%s' prompt motion '%s' could not be built\n", fmt.name.c_str(),
                       fmt.promptMotion->name);
        }
    }
    return drawn;
}

/** The row's rect in LAYOUT space, or false with a message. A missing row is a hard error: a stale fallback hides it. */
bool rowRect(UiScene* ui, const std::string& row, const char* what, layout::LayoutRect& out)
{
    if (const auto r = ui->resolveRowRect(row, {}))
    {
        out = *r;
        return true;
    }
    printf("TITLE FORMAT: '%s' row '%s' is not in this layout - it cannot be placed\n", what, row.c_str());
    return false;
}
}  // namespace

const std::vector<TitleFormat>& titleFormats()
{
    // `white` -- the title the live client renders: cover = `ffbe_logo_cover` at row `ffbe_logo` + (320, 328);
    // prompt = `title_touchstart/anime` at `touch_start`'s centre; logo = `title_logo/anime` at `ffbe_logo`'s top-left.
    static const std::vector<TitleFormat> kFormats = {
        {"white", kPackDir, "ffbe_logo.png", "ffbe_logo", "touch_start", &titlepack::ktitle_touchstart_anime,
         "ffbe_logo", &titlepack::ktitle_logo_anime},
        // The same art with NO tap prompt -- the ruling's "or none", and one empty row is the whole cost.
        {"noprompt", kPackDir, "ffbe_logo.png", "ffbe_logo", "", nullptr, "ffbe_logo", &titlepack::ktitle_logo_anime},
        // No logo motion: the cover already carries the wordmark painted in, so the title is complete at the end of
        // the 1 s fade -- no 10 s build and no ADD-blend streaks. The other half of the same lever.
        {"static", kPackDir, "ffbe_logo.png", "ffbe_logo", "touch_start", &titlepack::ktitle_touchstart_anime, "",
         nullptr},
    };
    return kFormats;
}

const TitleFormat& titleFormatByName(const std::string& name)
{
    const auto& all = titleFormats();
    for (const auto& f : all)
        if (f.name == name)
            return f;
    return all.front();
}

bool buildAuthoredTitleFormat(UiScene* ui)
{
    std::string want = titleFormats().front().name;
    if (const char* env = getenv("PROBE_TITLE_FORMAT"); env && *env)
        want = env;

    // A COPY: the alternate-art levers below are per run, and a shipped format must not be edited in place.
    TitleFormat fmt = titleFormatByName(want);
    s_formatName    = fmt.name;  // phase 2 rebuilds from THIS, not from the first format (see the gate below)
    if (fmt.name != want)
        printf("TITLE FORMAT: '%s' is not one we ship; using '%s'\n", want.c_str(), fmt.name.c_str());
    // `PROBE_TITLE_COVER=<path or frame name>` swaps just the phase-1 cover, which is the whole art of the white
    // title -- the way to try an authored one without a rebuild.
    if (const char* c = getenv("PROBE_TITLE_COVER"); c && *c)
    {
        fmt.coverFrame = c;
        printf("TITLE FORMAT: cover OVERRIDDEN to '%s' (PROBE_TITLE_COVER)\n", c);
    }

    // The csv's full-screen art rows would cover the format's art; `cfg.backmost` only REORDERS them, so
    // `setRowVisible` is the mechanism (`cfg.hidden` would skip the rows and take their rects).
    ui->setRowVisible("ffbe_bg", false);
    ui->setRowVisible("title_image", false);

    int drawn = 0;

    // ---- the cover -----------------------------------------------------------------------------------
    if (fmt.coverFrame.empty())
        printf("TITLE FORMAT: '%s' has no cover - the clear colour is the background\n", fmt.name.c_str());
    else if (layout::LayoutRect r; rowRect(ui, fmt.coverRow, fmt.name.c_str(), r))
    {
        // A frame NAME comes from a loaded plist atlas; a PATH (contains a '/') is an authored file of our own --
        // which is what an alternate title needs, since the client's cover is a plist frame and ours is not.
        const bool coverIsPath = fmt.coverFrame.find('/') != std::string::npos;
        if (auto* cover =
                coverIsPath ? Sprite::create(fmt.coverFrame) : Sprite::createWithSpriteFrameName(fmt.coverFrame))
        {
            // The client pins the node at the row's TOP-LEFT; the centre takes the sprite's size (640x656 out),
            // anchor (0.5, 0.5) at that corner, flipped by `placeNodeAnchor`.
            const float w = cover->getContentSize().width;
            const float h = cover->getContentSize().height;
            layout::placeNodeAnchor(cover, ui->frame(), {r.x + w * 0.5f, r.y + h * 0.5f}, {0.5f, 0.5f});
            // The client's own phase 1: `setOpacity(0)` then `FadeIn(1.0f)` (0x1e590f8..0x1e5911c), and
            // `m_state = 1` so `updateEvent` starts polling it (0x1e59180). This sprite is the gate.
            cover->setOpacity(0);
            cover->runAction(FadeIn::create(1.0f));
            ui->addChild(cover, 4);  // under the SS5 players' recovered z 100 / 255
            s_fade = cover;
            ++drawn;
            const ax::Vec2 topLeft = layout::toScenePoint(r.topLeft(), ui->frame());
            printf(
                "TITLE FORMAT: '%s' phase 1 - cover frame '%s' %gx%g at row '%s' top-left (%.0f,%.0f) "
                "-> centre (%.0f,%.0f), setOpacity(0) + FadeIn(1.0) [TitleScene::setTitle]\n",
                fmt.name.c_str(), fmt.coverFrame.c_str(), w, h, fmt.coverRow.c_str(), topLeft.x, topLeft.y,
                topLeft.x + w * 0.5f, topLeft.y - h * 0.5f);
        }
        else
            printf("TITLE FORMAT: '%s' cover frame '%s' is not in any loaded atlas\n", fmt.name.c_str(),
                   fmt.coverFrame.c_str());
    }

    // ---- phase 1 ends: `setTitle` builds the cover ONLY ---------------------------------------------
    // Buttons, copyright, version label and both SS5 players come from `setLayout()` at the gate (0x1e5a8c0).
    s_ui      = ui;
    s_phase2  = false;
    s_elapsed = 0.0f;
    return drawn > 0;
}

void tickAuthoredTitle(float dt)
{
    if (!s_ui || s_phase2)
        return;
    s_elapsed += dt;
    // The client polls the COVER's action count (`0x1e5a658 Node::getNumberOfRunningActions`), not a
    // timer, and a missing cover opens the gate immediately - `0x1e5a654 cbz x0, 0x1e5a8b4`.
    if (s_fade && s_fade->getNumberOfRunningActions() != 0)
        return;

    s_phase2 = true;
    // The format CHOSEN at phase 1: resolving the first one here silently ignored `PROBE_TITLE_FORMAT` for the
    // motions, so an alternate format changed the cover and then had the `white` pack drawn over it.
    const TitleFormat& fmt = titleFormatByName(s_formatName);

    // Order matters and is the client's: `setLayout()` builds the ROWS, and the players are created
    // inside it (`SS5PlayerList::addPlayer` at 0x1e5c0d4 / 0x1e5c1c0). So the rows appear first.
    s_ui->revealDeferred();

    const int motions = buildMotions(s_ui, fmt);
    printf(
        "TITLE FORMAT: '%s' phase 2 at t=%.2fs - logo fade complete -> revealDeferred() + %d motion(s) "
        "[TitleScene::updateEvent 0x1e5a8b4; the client's FadeIn(1.0f)]\n",
        fmt.name.c_str(), s_elapsed, motions);
    fflush(stdout);
}