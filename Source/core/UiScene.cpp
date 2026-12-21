// UiScene -- the layout-screen loader (see UiScene.h). Config-driven: the EarlyBird popup and the
// battle screen both go through this one code path.
//
// Data, all [FFBEWW] and read-only. The loader makes only two C++-side decisions: the coordinate
// conversion (top-left authored space -> Axmol's bottom-left origin) and which frame an `image_name`
// names. Everything else is the CSV/XML.
// OURS, not the client's -- the state gears and the per-row flags; the list lives once in `UiScene.h`.

#include "UiScene.h"

#include "BattleDamageDisplay.h"  // fontPath(enum) -- the client's FONT_RESOURCE_PATH mapping
#include "BitmapNumber.h"         // the bitmap-font label (the client's BitmapLabelEx)
#include "ClientText.h"           // the client's text metrics + supersampling, one home
#include "UiCommons.h"            // shared label primitives (labelAt/fittedLabel/wrappedLabelAt/anchorFor)
#include "Resolution.h"           // probeResW/probeResH, to print the design size beside the raw pointer point
#include "core/Log.h"
#include "res/ResourceProvider.h"

// A gauge's track and fill are NINE-SLICE in the client (`GameScale9Sprite::createWithSpriteFrameName`,
// `UIHeader::setLayout` 0x2099104); both Axmol lines keep `ax::ui::Scale9Sprite` and moved only the header.
#if __has_include("ui/UIScale9Sprite.h")
#    include "ui/UIScale9Sprite.h"  // Axmol 2.x
#elif __has_include("axmol/ui/Scale9Sprite.h")
#    include "axmol/ui/Scale9Sprite.h"  // Axmol 3.x
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace ax;

namespace
{

// The clock a press is measured with: wall time, ms -- the client's `InterfaceLayer` works in ms too
// (`DEFAULT_SWIPE_TIME`, `setSwipeTime` 0x1f17030). A probe may pass `handlePointerUp` a duration instead.
double nowMs()
{
    using namespace std::chrono;
    return (double)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

// The shipped EarlyBirdBundleScene screen -- this loader's first subject, kept as the default so
// `UiScene::create()` still reproduces that run exactly.
UiLayoutConfig earlyBirdConfig()
{
    UiLayoutConfig c;
    c.tag     = "PROBE_UI";
    c.xmlPath = res::path("cpk_extract/apk/apk_assets/scene/EarlyBirdBundleScene.xml");
    c.csvs    = {
        res::path("cpk_extract/common_lang/resources/Ver273_resources_common/layout/newbundle/"
                  "layout_earlybird_640x960.csv")};
    c.fallbackCsv =
        res::path("cpk_extract/common_lang/bundleshop/Ver49_bundleshop1_common/layout_earlybird_640x960.csv");
    // The default face: the platform sans the client's drawn labels use (ClientText::defaultFontPath()
    // -- the same source as the header's own UIHeader::LABEL_FONT_NAME). A screen may still override it.
    c.fontPath  = ClientText::defaultFontPath();
    c.assetDirs = {
        res::dir("cpk_extract/en/bundleshop/Ver68_bundleshop1") + "/",
        res::dir("cpk_extract/en/resources/Ver202_resources/image/ui/newbundle") + "/",
        res::dir("cpk_extract/apk/common/image/ui/common") + "/",
        res::dir("cpk_extract/common_lang/resources/Ver273_resources_common/image/ui/newbundle") + "/",
    };
    // bundle1.plist's metadata names a different texture (`bundle.png`), so the texture is passed
    // explicitly; bundle_ext2 and common are not in the XML but hold frames the CSV names (global cache).
    c.atlases = {
        {"bundle1.plist", "bundle1.png"}, {"bundle_ext2.plist", "bundle_ext2.png"}, {"common.plist", "common.png"}};
    return c;
}

// One layout CSV row: x,y is the TOP-LEFT in a 640x960 space;
// w,h the target box scaled per axis; fontSize is non-zero only on label rows.
struct Row
{
    float x = 0, y = 0, w = 0, h = 0, fontSize = 0;
    std::string name;
    std::string image;
};

struct XmlEl
{
    std::string type;  // Sprite | Label | Button
    std::string layoutName;
    std::string text;
    std::string texture;
    std::string idleFrame;  // <Idle frameName="..."/>
    int tag     = -1;
    bool flipY  = false;
    bool hasRgb = false;
    uint8_t r = 0, g = 0, b = 0;  // XML `rgb="r,g,b"` -- applied via Color32 (3x) / Color3B (2x)
};

// PROBE_TREE: node->row (CSV/XML/fallback) + authored frame; "built what we meant" is scriptable (222/226/275,
// order != paint); NOT a fidelity oracle.
struct NodeProv
{
    std::string row;     // the layout row name this node came from
    std::string source;  // "csv" | "xml" | "fallback" | "code"
    std::string frame;   // the authored frame/label text, when there is one
};

struct Stats
{
    int xmlEls = 0, xmlSprites = 0, xmlLabels = 0, xmlButtons = 0;
    int csvRows = 0, fromFallback = 0;
    int instantiated = 0, sprites = 0, labels = 0, empties = 0;
    int unresolvedFrames = 0, placeholderLabels = 0, flipY = 0;
    // Rows built EMPTY because the client writes their art in code (see `cfg.codeWrittenArt`).
    int codeArt   = 0;
    int ttfLabels = 0, systemLabels = 0;
    // PROBE_TREE: which layout row built which node, and how. See `dumpProvenance`.
    std::map<const ax::Node*, NodeProv> prov;
};

// Records one built node's provenance. Wraps the buildRow() call so the hook sits at ONE place
// rather than at each of its many `return` statements (it has seven).
ax::Node* noted(Stats& st, ax::Node* n, const Row& r, const char* source)
{
    if (n)
        st.prov.emplace(n, NodeProv{r.name, source, r.image});
    return n;
}

// The configured local z of a row (see `cfg.zRows`), 0 when it has none. The label's shadow copy uses it too,
// one step below its own text so the pair keeps their relative order at any z.
int rowZ(const UiLayoutConfig& cfg, const std::string& name)
{
    const auto it = cfg.zRows.find(name);
    return it == cfg.zRows.end() ? 0 : it->second;
}

void dumpNode(const ax::Node* n, const Stats& st, int depth, int order)
{
    const auto it    = st.prov.find(n);
    const bool known = it != st.prov.end();
    std::string who  = known ? it->second.row : std::string("-");
    if (who.size() > 30)
        who = who.substr(0, 29) + "~";

    const auto pos  = n->getPosition();
    const auto size = n->getContentSize();
    // `frame=` below is the AUTHORED frame; a Frame gear can REPLACE it, so read the LIVE sprite frame and
    // print it only when it DIFFERS (the Main-bar tiles: `testbanner_01.png` vs `homeBanner_01_blank.png`).
    std::string applied;
    if (const auto* s = dynamic_cast<const Sprite*>(n))
        if (s->getSpriteFrame())
            applied = s->getSpriteFrame()->getName();
    const bool differs = known && !applied.empty() && applied != it->second.frame;
    printf("%*s[%02d] %-30s src=%-8s pos=(%.0f,%.0f) size=%.0fx%.0f z=%d vis=%d frame=%s%s%s\n", depth * 2, "", order,
           who.c_str(), known ? it->second.source.c_str() : "code", pos.x, pos.y, size.width, size.height,
           n->getLocalZOrder(), n->isVisible() ? 1 : 0, known ? it->second.frame.c_str() : "",
           differs ? " -> applied=" : "", differs ? applied.c_str() : "");

    int i = 0;
    for (ax::Node* c : n->getChildren())
        dumpNode(c, st, depth + 1, ++i);
}

void dumpProvenance(const char* tag, const ax::Node* root, const Stats& st)
{
    printf("%s: ---- PROBE_TREE ---- %zu node(s) carry provenance of %d built\n", tag, st.prov.size(), st.instantiated);
    dumpNode(root, st, 0, 0);
    printf("%s: ---- END PROBE_TREE ----\n", tag);
}

std::string readFile(const std::string& path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f)
        return {};
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::string attr(const std::string& tag, const std::string& key)
{
    const std::string pat = key + "=\"";
    auto p                = tag.find(pat);
    if (p == std::string::npos)
        return {};
    p += pat.size();
    auto e = tag.find('"', p);
    if (e == std::string::npos)
        return {};
    return tag.substr(p, e - p);
}

// Scans the <Layout> body for self-closing <Sprite/> <Label/> and <Button>...</Button> elements.
std::vector<XmlEl> parseXml(const std::string& xml)
{
    std::vector<XmlEl> els;
    auto lp = xml.find("<Layout");
    if (lp == std::string::npos)
        return els;
    auto lb = xml.find('>', lp);
    auto le = xml.find("</Layout>", lb == std::string::npos ? lp : lb);
    if (lb == std::string::npos || le == std::string::npos)
        return els;
    const std::string body = xml.substr(lb + 1, le - lb - 1);

    size_t i = 0;
    while ((i = body.find('<', i)) != std::string::npos)
    {
        auto gt = body.find('>', i);
        if (gt == std::string::npos)
            break;
        const std::string tag = body.substr(i, gt - i + 1);

        XmlEl e;
        if (tag.rfind("<Sprite", 0) == 0)
            e.type = "Sprite";
        else if (tag.rfind("<Label", 0) == 0)
            e.type = "Label";
        else if (tag.rfind("<Button", 0) == 0)
            e.type = "Button";

        if (!e.type.empty())
        {
            e.layoutName        = attr(tag, "layoutName");
            e.text              = attr(tag, "text");
            e.texture           = attr(tag, "texture");
            e.flipY             = attr(tag, "flipY") == "true";
            const std::string t = attr(tag, "tag");
            if (!t.empty())
                e.tag = std::atoi(t.c_str());
            const std::string rgb = attr(tag, "rgb");
            if (!rgb.empty())
            {
                int r = 0, g = 0, b = 0;
                if (std::sscanf(rgb.c_str(), "%d,%d,%d", &r, &g, &b) == 3)
                {
                    e.hasRgb = true;
                    e.r      = (uint8_t)r;
                    e.g      = (uint8_t)g;
                    e.b      = (uint8_t)b;
                }
            }
            if (e.type == "Button")
            {
                auto cb    = body.find("</Button>", gt);
                auto inner = body.substr(gt, cb == std::string::npos ? std::string::npos : cb - gt);
                auto ip    = inner.find("<Idle");
                if (ip != std::string::npos)
                    e.idleFrame = attr(inner.substr(ip), "frameName");
            }
            els.push_back(e);
        }
        i = gt + 1;
    }
    return els;
}

std::vector<Row> parseCsv(const std::string& text)
{
    std::vector<Row> rows;
    size_t p = 0;
    while (p < text.size())
    {
        auto e           = text.find('\n', p);
        std::string line = text.substr(p, e == std::string::npos ? std::string::npos : e - p);
        p                = (e == std::string::npos) ? text.size() : e + 1;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.size() < 3)
            continue;

        std::vector<std::string> f;
        size_t q = 0;
        for (int k = 0; k < 7; ++k)
        {
            auto c = line.find(',', q);
            if (c == std::string::npos)
                break;
            f.push_back(line.substr(q, c - q));
            q = c + 1;
        }
        f.push_back(line.substr(q));  // field 8 (flag), almost always empty
        while (f.size() < 8)
            f.push_back("");

        Row r;
        r.x        = (float)std::atof(f[0].c_str());
        r.y        = (float)std::atof(f[1].c_str());
        r.w        = (float)std::atof(f[2].c_str());
        r.h        = (float)std::atof(f[3].c_str());
        r.fontSize = (float)std::atof(f[4].c_str());
        r.name     = f[5];
        r.image    = f[6];
        if (!r.name.empty())
            rows.push_back(r);
    }
    return rows;
}

// The deliberate per-row y delta, in LAYOUT space (negative = up); zero unless `cfg.rowYOffset` names it --
// the sub-header's derived translation (`UiScene.h`, `MainScene.cpp` `makeTitleInfoUi`).
float yOff(const UiLayoutConfig& cfg, const std::string& rowName)
{
    auto it = cfg.rowYOffset.find(rowName);
    return it == cfg.rowYOffset.end() ? 0.0f : it->second;
}

Node* buildRow(Node* host,
               const Row& r,
               const XmlEl* e,
               bool fromFallback,
               Stats& st,
               const std::map<std::string, Row>& refRows,
               const std::map<std::string, layout::LayoutRect>& rects,
               const UiLayoutConfig& cfg)
{
    const char* src = fromFallback ? "fallback" : (e ? "xml" : "csv");
    const char* tag = cfg.tag.c_str();

    // The button path's enums are DEAD: `Label::initWithTTF` (0x2a63be8) never reads them; ctor (0,0) + `tightContent`
    // centred, `computeAlignmentOffset` 0x2a6bcb0. A NUMBER row is a bitmap label, right-anchored (0x3982200).
    if (const auto nf = cfg.numberRows.find(r.name); nf != cfg.numberRows.end())
    {
        const std::string fnt = BattleDamageDisplay::fontPath(nf->second);
        if (!fnt.empty())
            if (auto* bmp = BitmapNumber::create(fnt, "0"))
            {
                const layout::LayoutFrame f = layout::LayoutFrame::root(cfg.designH);
                layout::placeNodeAnchor(bmp, f, {r.x + r.w, r.y + r.h}, Vec2(1, 0));
                bmp->setLocalZOrder(50);  // text over the gauge art: csv order puts the bar after this row
                host->addChild(bmp);
                ++st.labels;
                ++st.instantiated;
                const ax::Vec2 sp = layout::toScenePoint({r.x + r.w, r.y + r.h}, f);
                printf("%s: row %s bitmap number font %d at (%.0f,%.0f) [%s]\n", tag, r.name.c_str(), nf->second, sp.x,
                       sp.y, src);
                return bmp;
            }
        const std::string fontId = std::to_string(nf->second);
        if (logx::once("bitmap_font:" + fontId))
            logx::emit(
                logx::Cat::Content, logx::Level::Error, "content.missing",
                logx::fmt("%s: row %s wants bitmap font %d, which is not carried", tag, r.name.c_str(), nf->second),
                {{"logical", fontId}, {"kind", "bitmap_font"}, {"row", r.name}});
    }
    const bool forcedLabel = std::find(cfg.forceLabel.begin(), cfg.forceLabel.end(), r.name) != cfg.forceLabel.end();
    const bool isLabel     = (e && e->type == "Label") || (!e && r.image.empty() && r.fontSize > 0) || forcedLabel;
    if (isLabel)
    {
        const bool xmlText  = e && !e->text.empty();
        const auto supplied = cfg.texts.find(r.name);
        const bool haveText = supplied != cfg.texts.end();
        // The shipped layout carries only the row's own name, so a screen showing real data injects it
        // through cfg.texts; without that, and without XML text, the row name is the placeholder.
        const std::string text = haveText ? supplied->second : (xmlText ? e->text : r.name);
        if (!haveText && !xmlText)
            ++st.placeholderLabels;

        auto specIt      = cfg.labelSpecs.find(r.name);
        const auto* spec = (specIt != cfg.labelSpecs.end()) ? &specIt->second : nullptr;
        const bool listPathRow =
            std::find(cfg.listPathRows.begin(), cfg.listPathRows.end(), r.name) != cfg.listPathRows.end();
        const bool boxed    = spec != nullptr && spec->boxFit != UiLayoutConfig::LabelBoxFit::None;
        const bool listSize = listPathRow || boxed;  // List/FixWidth/FixSize families all run adjustFontSize
        const float askedFs =
            (spec && spec->hasFontSize) ? static_cast<float>(spec->pointSize) : (r.fontSize > 0 ? r.fontSize : 20.0f);
        int cr = 255, cg = 255, cb = 255;
        if (e && e->hasRgb)
        {
            cr = e->r;
            cg = e->g;
            cb = e->b;
        }
        if (spec && spec->hasColor)
        {
            cr = spec->r;
            cg = spec->g;
            cb = spec->b;
        }
        int drawnPx = static_cast<int>(std::lround(listSize ? ClientText::drawnSize(askedFs) : askedFs));
        if (drawnPx < 1)
            drawnPx = 1;
        const ax::Color32 colour(cr, cg, cb, 255);
        bool wrapped = false;
        Label* l     = nullptr;
        if (boxed && spec->boxFit == UiLayoutConfig::LabelBoxFit::Width && r.w > 0.0f)
            l = uicommon::fittedLabel(text, static_cast<int>(std::lround(askedFs)), r.w, colour, &drawnPx);
        else if (boxed && spec->boxFit == UiLayoutConfig::LabelBoxFit::Height)
        {
            if (r.w > 0.0f)
            {
                drawnPx = static_cast<int>(
                    std::lround(ClientText::fitFontSize(text, cfg.fontPath, static_cast<float>(drawnPx), r.h, r.w)));
                l       = uicommon::wrappedLabelAt(text, drawnPx, r.w, colour);
                wrapped = true;
            }
            else
                l = uicommon::labelAt(text, drawnPx, colour);
        }
        else
            l = uicommon::labelAt(text, drawnPx, colour);
        if (l != nullptr)
            ++st.ttfLabels;
        else
        {
            const float raster = ClientText::rasterSize(static_cast<float>(drawnPx));
            l = wrapped
                    ? Label::createWithSystemFont(text, "sans-serif", raster, Vec2(ClientText::rasterSize(r.w), 0.0f),
                                                  TextHAlignment::LEFT, TextVAlignment::TOP)
                    : Label::createWithSystemFont(text, "sans-serif", raster);
            if (l != nullptr)
            {
                ClientText::applyTo(l, cfg.fontPath, raster, wrapped);
                l->setScale(ClientText::designScale());
#if AX_PROBE_LINE == 3
                l->setColor(Color32(cr, cg, cb));
#else
                l->setColor(Color3B(cr, cg, cb));
#endif
            }
            if (logx::once(cfg.fontPath))
                logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                           logx::fmt("%s: label '%s' - TTF '%s' did not load; system font at the same raster size "
                                     "(geometry unchanged)",
                                     tag, r.name.c_str(), cfg.fontPath.c_str()),
                           {{"logical", cfg.fontPath}, {"kind", "font"}, {"row", r.name}});
            ++st.systemLabels;
        }
        if (!l)
        {
            printf("%s: label creation failed for '%s'\n", tag, r.name.c_str());
            return nullptr;
        }
        const float textW = l->getContentSize().width * ClientText::designScale();
        const float textH = l->getContentSize().height * ClientText::designScale();
        const Row* refRow = &r;
        if (spec != nullptr && !spec->refRow.empty())
        {
            auto rIt = refRows.find(spec->refRow);
            if (rIt != refRows.end())
                refRow = &rIt->second;
            else if (logx::once(spec->refRow))
                logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                           logx::fmt("%s: label '%s' names reference row '%s', which has no CSV row", tag,
                                     r.name.c_str(), spec->refRow.c_str()),
                           {{"logical", spec->refRow}, {"kind", "csv_row"}, {"row", r.name}});
        }
        const layout::LayoutFrame f = layout::LayoutFrame::root(cfg.designH);
        // The label's anchor point in LAYOUT space + the Axmol anchor it carries; each branch fills both and
        // `placeNodeAnchor` does the single y-flip. Default = the row's bottom-left, the label's own anchor.
        layout::LayoutPoint anchorPt{r.x, r.y + r.h + yOff(cfg, r.name)};
        ax::Vec2 axAnchor = l->getAnchorPoint();
        if (spec != nullptr && spec->tightContent)
        {
            // Mini-button tight-content path: content box is the text; shrink-only to the button's rect.
            const float boxW = spec->boxFromRefRow ? refRow->w : r.w;
            const float boxH = spec->boxFromRefRow ? refRow->h : r.h;
            const float lx   = refRow->x + refRow->w * spec->ax;
            const float lty  = refRow->y + refRow->h * spec->ay + yOff(cfg, r.name);
            float fit        = 1.0f;
            if (textW > boxW)
                fit = std::min(fit, boxW / textW);
            if (textH > boxH)
                fit = std::min(fit, boxH / textH);
            l->setScale(fit * ClientText::designScale());
            anchorPt          = {lx, lty};
            axAnchor          = Vec2(0.5f, 0.5f);
            const ax::Vec2 sp = layout::toScenePoint(anchorPt, f);
            printf(
                "%s: button-label '%-16s' ref='%s' refPoint=(%.0f,%.0f) box=%.0fx%.0f text=%.0fx%.0f "
                "scaleToFit=%.3f (tight content, client anchor) at (%.0f,%.0f)\n",
                tag, r.name.c_str(), refRow->name.c_str(), lx, lty, boxW, boxH, textW, textH, fit, sp.x, sp.y);
        }
        else if (boxed)
        {
            const int align       = spec->align;
            const ax::Vec2 anchor = uicommon::TextRow::anchorFor(align);
            const Row* boxRow     = spec->boxFromRefRow ? refRow : &r;
            const float boxTop    = boxRow->y + yOff(cfg, r.name);
            anchorPt              = {boxRow->x + anchor.x * boxRow->w, boxTop + (1.0f - anchor.y) * boxRow->h};
            axAnchor              = anchor;
            const ax::Vec2 sp     = layout::toScenePoint(anchorPt, f);
            printf("%s: boxed row '%s' fit=%s font %d (asked %.0f -> adjustFontSize/fit) align %d at (%.0f,%.0f)\n",
                   tag, r.name.c_str(), spec->boxFit == UiLayoutConfig::LabelBoxFit::Width ? "width" : "height",
                   drawnPx, askedFs, align, sp.x, sp.y);
        }
        else if (listPathRow)
        {
            const int align       = spec != nullptr ? spec->align : 4;
            const ax::Vec2 anchor = uicommon::TextRow::anchorFor(align);
            const float refX      = spec != nullptr ? refRow->x + refRow->w * spec->ax : r.x;
            const float refY      = spec != nullptr ? refRow->y + refRow->h * spec->ay + yOff(cfg, r.name)
                                                    : r.y + r.h * 0.5f + yOff(cfg, r.name);
            anchorPt              = {refX, refY};
            axAnchor              = anchor;
            const ax::Vec2 sp     = layout::toScenePoint(anchorPt, f);
            printf(
                "%s: list-path row '%s' font %d (asked %.0f -> adjustFontSize) align %d anchor=(%.1f,%.1f) at "
                "(%.0f,%.0f)\n",
                tag, r.name.c_str(), drawnPx, askedFs, align, anchor.x, anchor.y, sp.x, sp.y);
        }
        else if (spec != nullptr)
        {
            axAnchor = uicommon::TextRow::anchorFor(spec->align);
            anchorPt = {refRow->x + refRow->w * spec->ax, refRow->y + refRow->h * spec->ay + yOff(cfg, r.name)};
        }
        layout::placeNodeAnchor(l, f, anchorPt, axAnchor);
        const bool wantShadow = spec != nullptr && spec->hasShadow && !spec->tightContent;
        const bool rowShadow  = !(spec != nullptr && spec->hasShadow) &&
                                std::find(cfg.shadowRows.begin(), cfg.shadowRows.end(), r.name) != cfg.shadowRows.end();
        if (wantShadow || rowShadow)
        {
            const int sr  = wantShadow ? spec->sr : 0;
            const int sg  = wantShadow ? spec->sg : 0;
            const int sb  = wantShadow ? spec->sb : 0;
            const int shx = wantShadow ? spec->shx : 1;
            const int shy = wantShadow ? spec->shy : 1;
            Label* sh     = nullptr;
            if (boxed && spec->boxFit == UiLayoutConfig::LabelBoxFit::Height && r.w > 0.0f)
                sh = uicommon::wrappedLabelAt(text, drawnPx, r.w, ax::Color32(sr, sg, sb, 255));
            else
                sh = uicommon::labelAt(text, drawnPx, ax::Color32(sr, sg, sb, 255));
            if (sh != nullptr)
            {
                sh->setScale(l->getScale());
                // The client's (+1,+1) shadow is layout (+shx,+shy) from the text's anchor point.
                layout::placeNodeAnchor(
                    sh, f, {anchorPt.x + static_cast<float>(shx), anchorPt.y + static_cast<float>(shy)}, axAnchor);
                sh->setName(r.name + "#shadow");
                host->addChild(sh, rowZ(cfg, r.name) - 1);
                ++st.labels;
            }
        }
        // Client button-label glow (`LayoutUtils::createTopLayoutBtnM` 0x1a4aa08): a 9-slice
        // `commonR_btnSquare_textGlow.png` (caps 41,0,1,30) behind the text, +44 wide, 56 tall.
        if (std::find(cfg.textGlowRows.begin(), cfg.textGlowRows.end(), r.name) != cfg.textGlowRows.end())
        {
            std::string backName = r.name;
            if (backName.size() >= 5 && backName.compare(backName.size() - 5, 5, "_text") == 0)
                backName.replace(backName.size() - 5, 5, "_back");
            if (const auto bIt = rects.find(backName); bIt != rects.end())
            {
                const float labelW = l->getContentSize().width * l->getScaleX();
                const float glowW  = labelW + 44.0f;
                const float glowX  = r.x + (r.w - glowW) * 0.5f - 2.0f;
                const float glowY  = bIt->second.y + bIt->second.h * 0.5f + 10.0f;
                if (auto* glow = ui::Scale9Sprite::createWithSpriteFrameName("commonR_btnSquare_textGlow.png",
                                                                             Rect(41.0f, 0.0f, 1.0f, 30.0f)))
                {
                    glow->setContentSize(Vec2(glowW, 56.0f));
                    glow->setName(r.name + "#glow");
                    layout::placeNodeAnchor(glow, f, {glowX, glowY}, Vec2(0.0f, 1.0f));
                    host->addChild(glow);
                }
            }
        }
        host->addChild(l);
        ++st.labels;
        ++st.instantiated;
        // `at` is the NODE's position; `rowbox` the CSV row's authored rect -- for a `tightContent` label NOT the box
        // the client measured (the button-label line above), so calling it "at" was a contradiction.
        printf("%s: label  '%-18s' text='%s'%s rowbox=%.0fx%.0f at (%.0f,%.0f) [%s]\n", tag, r.name.c_str(),
               text.c_str(), haveText ? " (supplied)" : (xmlText ? "" : " (placeholder)"), r.w, r.h, l->getPositionX(),
               l->getPositionY(), src);
        return l;
    }

    std::string frame = r.image;
    if (e && e->type == "Button" && !e->idleFrame.empty())
        frame = e->idleFrame;
    if (frame.empty() && e)
        frame = e->texture;

    // A row built as ONE nine-slice sprite (frame in code, CSV column empty): stretch into its own box with the 1 px
    // cap `barTrack` uses, before the empty-frame branch (`barFill` may set the width fraction).
    if (const auto s9 = cfg.scale9Rows.find(r.name); s9 != cfg.scale9Rows.end())
    {
        const auto bfIt  = cfg.barFill.find(r.name);
        const float frac = (bfIt == cfg.barFill.end()) ? 1.0f : std::max(0.0f, std::min(1.0f, bfIt->second));
        Rect caps(1.0f, 1.0f, 1.0f, 1.0f);
        if (const auto ci = cfg.scale9Insets.find(r.name); ci != cfg.scale9Insets.end())
            caps = Rect(ci->second[0], ci->second[1], ci->second[2], ci->second[3]);
        Size box(r.w * frac, r.h);
        if (const auto rs = cfg.rowSize.find(r.name); rs != cfg.rowSize.end())
            box = Size(rs->second[0] * frac, rs->second[1]);
        if (auto* node = ui::Scale9Sprite::createWithSpriteFrameName(s9->second, caps))
        {
            node->setContentSize(box);
            layout::placeNodeAnchor(node, layout::LayoutFrame::root(cfg.designH), {r.x, r.y + r.h}, Vec2(0, 0));
            host->addChild(node);
            ++st.sprites;
            ++st.instantiated;
            printf("%s: nine-slice row '%s' frame=%s box=%.0fx%.0f fill=%.2f caps=%.0f,%.0f,%.0f,%.0f\n", tag,
                   r.name.c_str(), s9->second.c_str(), box.width, box.height, frac, caps.origin.x, caps.origin.y,
                   caps.size.width, caps.size.height);
            return node;
        }
        if (logx::once(s9->second))
            logx::emit(
                logx::Cat::Content, logx::Level::Error, "content.missing",
                logx::fmt("%s: nine-slice row '%s' frame=%s UNRESOLVED", tag, r.name.c_str(), s9->second.c_str()),
                {{"logical", s9->second}, {"kind", "sprite_frame"}, {"row", r.name}});
        return nullptr;
    }

    if (frame.empty())
    {
        // EMPTY frame column: the CLIENT may write the art (`layout_home_bottom_parts.csv` 10/11/44 ->
        // `home_mainmenu_bg3.png`/`home_gauge_hp.png`), so a `cfg.codeWrittenArt` row is an empty SPRITE, never a Node.
        const bool codeWritten =
            std::find(cfg.codeWrittenArt.begin(), cfg.codeWrittenArt.end(), r.name) != cfg.codeWrittenArt.end();
        ax::Node* n = codeWritten ? static_cast<ax::Node*>(Sprite::create()) : static_cast<ax::Node*>(Node::create());
        n->setContentSize(Size(r.w, r.h));
        layout::placeNodeAnchor(n, layout::LayoutFrame::root(cfg.designH), {r.x, r.y + r.h}, Vec2(0, 0));
        host->addChild(n);
        if (codeWritten)
        {
            // Built empty and SIZED to the row: `setRowFrame` only re-places a node that has no size of its
            // own, so a zero-size sprite would sit at the row's corner instead of filling it.
            n->setContentSize(Size(r.w, r.h));
            ++st.codeArt;
            printf(
                "%s: code-written art: node %s built EMPTY and sized %.0fx%.0f for the state layer "
                "(csv frame column empty)\n",
                tag, r.name.c_str(), r.w, r.h);
        }
        else
        {
            ++st.empties;
            const ax::Vec2 sp = layout::toScenePoint({r.x, r.y + r.h}, layout::LayoutFrame::root(cfg.designH));
            printf("%s: anchor '%-18s' box=%.0fx%.0f at (%.0f,%.0f) [%s]\n", tag, r.name.c_str(), r.w, r.h, sp.x, sp.y,
                   src);
        }
        ++st.instantiated;
        return n;
    }

    // A GAUGE row is TWO nine-slice sprites, track + fill (`createWithSpriteFrameName(name, insets)`
    // 0x2099104/0x209917c); the 10x4 nine-patch cap is the 1 px rounding, fill = box x rate, anchor (0,0).
    if (const auto tf = cfg.barTrack.find(r.name); tf != cfg.barTrack.end())
    {
        const auto bfIt  = cfg.barFill.find(r.name);
        const float frac = (bfIt == cfg.barFill.end()) ? 1.0f : std::max(0.0f, std::min(1.0f, bfIt->second));
        const auto make9 = [](const std::string& f) -> Sprite* {
            return ui::Scale9Sprite::createWithSpriteFrameName(f, Rect(1.0f, 1.0f, 1.0f, 1.0f));
        };
        const layout::LayoutFrame fr = layout::LayoutFrame::root(cfg.designH);
        if (auto* track = make9(tf->second))
        {
            track->setContentSize(Size(r.w, r.h));
            layout::placeNodeAnchor(track, fr, {r.x, r.y + r.h}, Vec2(0, 0));
            host->addChild(track);  // no z: inserted BEFORE the fill, so equal z already puts it under -- a z of -1
                                    // would put it under the header PLATE too, which is added earlier in the csv
                                    // (`header_top_bg`), and that is exactly why the trough was invisible.
            ++st.sprites;
            printf("%s: gauge track '%s' frame=%s box=%.0fx%.0f (9-sliced)\n", tag, r.name.c_str(), tf->second.c_str(),
                   r.w, r.h);
        }
        else if (logx::once(tf->second))
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("%s: gauge track '%s' frame=%s UNRESOLVED", tag, r.name.c_str(), tf->second.c_str()),
                       {{"logical", tf->second}, {"kind", "sprite_frame"}, {"row", r.name}});
        if (auto* fill = make9(frame))
        {
            fill->setContentSize(Size(r.w * frac, r.h));
            layout::placeNodeAnchor(fill, fr, {r.x, r.y + r.h}, Vec2(0, 0));
            host->addChild(fill);
            ++st.sprites;
            ++st.instantiated;
            printf("%s: gauge '%s' fill=%.3f -> %.1f of %.1f px (9-sliced, cap 1px)\n", tag, r.name.c_str(), frac,
                   r.w * frac, r.w);
            return fill;
        }
        if (logx::once(frame))
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("%s: gauge '%s' frame=%s UNRESOLVED", tag, r.name.c_str(), frame.c_str()),
                       {{"logical", frame}, {"kind", "sprite_frame"}, {"row", r.name}});
        return nullptr;
    }

    // A bare filename resolves through the PROVIDER across the configured dirs: the engine's search path is built
    // from `dir()`, which returns ONE mount's root, so a higher-priority pack's file is invisible through it.
    auto tryFrame = [&cfg](const std::string& f) -> Sprite* {
        auto sf = SpriteFrameCache::getInstance()->getSpriteFrameByName(f);
        if (sf)
            return Sprite::createWithSpriteFrame(sf);
        if (!f.empty() && f[0] == '/')
            return Sprite::create(f);  // already resolved by its caller: a bare name is what needs a lookup
        for (const auto& d : cfg.assetDirs)
        {
            const std::string prefix = res::logicalOf(d);
            if (prefix.empty())
                continue;
            if (std::string resolved = res::file(prefix, f); !resolved.empty())
                return Sprite::create(resolved);
        }
        return Sprite::create(f);
    };
    Sprite* s = nullptr;
    if (auto aliasIt = cfg.frameAliases.find(frame); aliasIt != cfg.frameAliases.end())
        s = tryFrame(aliasIt->second);  // a missing frame's same-family substitute comes first
    if (!s)
        s = tryFrame(frame);
    if (!s)
    {
        ++st.unresolvedFrames;
        if (logx::once(frame))
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("%s: unresolved frame: %s (node %s, %s)", tag, frame.c_str(), r.name.c_str(), src),
                       {{"logical", frame}, {"kind", "sprite_frame"}, {"row", r.name}, {"source", src}});
        // ...unless the client writes this row's art in CODE: the placeholder resolving to nothing is expected, not a
        // loss -- the row must EXIST for the state layer, built empty at its own rect (`cfg.codeWrittenArt`).
        if (std::find(cfg.codeWrittenArt.begin(), cfg.codeWrittenArt.end(), r.name) != cfg.codeWrittenArt.end())
        {
            s = Sprite::create();
            ++st.codeArt;
            logx::emit(
                logx::Cat::Content, logx::Level::Error, "content.missing",
                logx::fmt("%s: code-written art: node %s built EMPTY for the state layer (csv frame '%s' unresolved)",
                          tag, r.name.c_str(), frame.c_str()),
                {{"logical", frame}, {"kind", "sprite_frame"}, {"row", r.name}});
        }
        else
            return nullptr;
    }

    // A row the client builds at ANOTHER row's point, at the frame's own size (w = h = -1; the back button's label,
    // `spriteSpecs`): `refRow` resolves in the label specs' map, whatever csv carried it.
    const Row* posRow = &r;
    bool haveSpec     = false;
    bool specNatural  = false;
    bool specCentred  = false;
    std::string specRef;
    if (auto specIt = cfg.spriteSpecs.find(r.name); specIt != cfg.spriteSpecs.end())
    {
        haveSpec    = true;
        specNatural = specIt->second.naturalSize;
        specCentred = specIt->second.centreOnRefRow;
        specRef     = specIt->second.refRow;
        if (!specRef.empty())
        {
            auto rIt = refRows.find(specRef);
            if (rIt != refRows.end())
                posRow = &rIt->second;
            else
                printf(
                    "%s: spriteSpec '%s' names refRow '%s', which no loaded csv carries - using its own "
                    "rect\n",
                    tag, r.name.c_str(), specRef.c_str());
        }
    }
    // The client's centre-cropped backdrop row (`BattleBgUtil::setBattleBgSprite` 0x1b30a70):
    // texture at natural size, the row's point as its TOP-LEFT, cropped to the game canvas width.
    const bool centreCrop =
        std::find(cfg.centreCropRows.begin(), cfg.centreCropRows.end(), r.name) != cfg.centreCropRows.end();
    if (centreCrop && s->getTexture() != nullptr)
    {
        const Size tex      = s->getTexture()->getContentSize();
        const float canvasW = probeResW();
        const float cropW   = std::min(tex.width, canvasW);
        const float cropX   = (tex.width - cropW) * 0.5f;
        s->setTextureRect(Rect(cropX, 0.0f, cropW, tex.height));
        printf("%s: centre-crop '%s' tex=%.0fx%.0f canvasW=%.0f -> rect x=%.0f w=%.0f h=%.0f (natural)\n", tag,
               r.name.c_str(), tex.width, tex.height, canvasW, cropX, cropW, tex.height);
    }
    const float fw   = s->getContentSize().width;
    const float fh   = s->getContentSize().height;
    const float yoff = yOff(cfg, r.name);  // 0 unless this row is deliberately translated
    if (!(haveSpec && specNatural) && !centreCrop)
    {
        if (r.w > 0 && fw > 0)
            s->setScaleX(r.w / fw);
        if (r.h > 0 && fh > 0)
            s->setScaleY(r.h / fh);
    }
    // The row's `y` is the sprite's TOP edge (`Vec2::ANCHOR_TOP_LEFT`), so the box uses the sprite's OWN drawn
    // height: the row box when stretched, else natural (the back label, 52 px in a 32 px row).
    const float drawnW = fw * s->getScaleX();
    const float drawnH = fh * s->getScaleY();
    float designTop    = posRow->y + yoff;
    float designLeft   = posRow->x;
    if (specCentred)
    {
        // Centre this frame on the reference row's box (`SpriteSpec::centreOnRefRow`): the label's placement
        // is relative to the BUTTON, and the client centres it there rather than pinning a corner.
        designLeft = posRow->x + (posRow->w - drawnW) * 0.5f;
        designTop  = posRow->y + yoff + (posRow->h - drawnH) * 0.5f;
    }
    layout::placeNode(s, layout::LayoutFrame::root(cfg.designH), {designLeft, designTop}, {drawnW, drawnH}, Vec2(0, 0));
    if (e && e->flipY)
    {
        s->setFlippedY(true);
        ++st.flipY;
    }
    host->addChild(s);
    ++st.sprites;
    ++st.instantiated;
    printf(
        "%s: sprite '%-18s' frame=%-32s box=%.0fx%.0f frame=%.0fx%.0f scale=(%.3f,%.3f) "
        "at (%.0f,%.0f) [%s]%s%s\n",
        tag, r.name.c_str(), frame.c_str(), r.w, r.h, fw, fh, s->getScaleX(), s->getScaleY(), s->getPositionX(),
        s->getPositionY(), src, (e && e->flipY) ? " flipY" : "",
        (haveSpec && posRow != &r) ? (" at-ref:" + posRow->name + (specCentred ? " centred" : " natural-size")).c_str()
                                   : "");
    return s;
}

}  // namespace

bool UiScene::init()
{
    if (!Node::init())
        return false;
    // A listener fires ONLY if the engine's hit test passes: `EventDispatcher.cpp:1274`, `Node::onPointerHitTest`
    // (`Node.cpp:2313`) tests getContentSize(), so a 0x0 Node never matched; the design rect makes it hittable.
    setContentSize(ax::Director::getInstance()->getCanvasSize());
    setCascadeOpacityEnabled(true);  // slot fades step this composite's opacity (UiSlotHost mapping)

    if (_cfg.csvs.empty())
        _cfg = earlyBirdConfig();  // the default subject (EarlyBirdBundleScene)

    const char* tag = _cfg.tag.c_str();
    Stats st;
    auto fu = FileUtils::getInstance();
    for (auto d : _cfg.assetDirs)
        fu->addSearchPath(d);

    auto sfc = SpriteFrameCache::getInstance();
    for (auto& a : _cfg.atlases)
        sfc->addSpriteFramesWithFile(a.first, a.second);

    const auto els = parseXml(readFile(_cfg.xmlPath));

    std::string primaryText;
    const auto fallback = parseCsv(readFile(_cfg.fallbackCsv));

    // Parse each csv in order, applying its SECTION OFFSET as it goes (see cfg.sections). Rows keep csv
    // order, because that order is the paint order.
    std::vector<Row> primary;
    std::map<std::string, std::size_t> primaryIdx;  // tag -> primary slot, for last-wins duplicate replace
    std::map<std::string, Row> pRows, fRows;
    std::map<std::string, ax::Vec2> authored;  // resolved authored top-left, per row name
    for (std::size_t i = 0; i < _cfg.csvs.size(); ++i)
    {
        ax::Vec2 off(0, 0);
        for (const auto& s : _cfg.sections)
        {
            if (s.csv != _cfg.csvs[i])
                continue;
            const auto a = authored.find(s.anchorRow);
            if (a == authored.end())
            {
                if (logx::once(s.anchorRow))
                    logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                               logx::fmt("%s: section anchor '%s' for %s is MISSING (its csv must come first)",
                                         _cfg.tag.c_str(), s.anchorRow.c_str(), s.csv.c_str()),
                               {{"logical", s.anchorRow}, {"kind", "csv_row"}, {"csv", s.csv}});
            }
            else
            {
                off = a->second;
                printf("%s: section %s anchored at (%.0f,%.0f) by '%s'\n", _cfg.tag.c_str(),
                       s.csv.substr(s.csv.find_last_of('/') + 1).c_str(), off.x, off.y, s.anchorRow.c_str());
            }
        }
        // PROBE_HOME_PART (`cfg.onlyCsv`): instantiate ONE part of a multi-csv screen. Every csv is still PARSED
        // (section anchors, RefRow lookups) but only the selected csv's rows enter `primary`.
        const bool inPart = _cfg.onlyCsv.empty() || _cfg.csvs[i].find(_cfg.onlyCsv) != std::string::npos;
        for (Row r : parseCsv(readFile(_cfg.csvs[i])))
        {
            r.x += off.x;
            r.y += off.y;
            authored[r.name] = ax::Vec2(r.x, r.y);
            // The screen's global Y offset (`cfg.layoutYOffset`) lands on the row COPY only: `authored`
            // keeps the raw anchored position, which is what a LATER csv's section anchor reads.
            r.y += _cfg.layoutYOffset;
            pRows[r.name] = r;
            // Last-loaded wins: `LayoutCacheList::addObject` 0x1a39904 keys by customID via
            // `__Dictionary::setObject` 0x1377fc0, so a later CSV's row replaces an earlier one.
            if (inPart)
            {
                const auto it = primaryIdx.find(r.name);
                if (it != primaryIdx.end())
                    primary[it->second] = r;
                else
                {
                    primaryIdx[r.name] = primary.size();
                    primary.push_back(r);
                }
            }
        }
    }
    for (auto& r : fallback)
        fRows[r.name] = r;

    // PROBE_HOME_ROW (`cfg.onlyRow`): only the named rows enter `primary`; EXACT match first (`home_icon_1` also
    // prefixes `home_icon_101/102/103`), substring only with no exact row, hits + misses reported.
    if (!_cfg.onlyRow.empty())
    {
        std::vector<bool> exact(_cfg.onlyRow.size(), false);
        for (std::size_t i = 0; i < _cfg.onlyRow.size(); ++i)
            for (const Row& r : primary)
                if (r.name == _cfg.onlyRow[i])
                {
                    exact[i] = true;
                    break;
                }
        std::vector<std::size_t> hits(_cfg.onlyRow.size(), 0);
        std::vector<Row> kept;
        for (const Row& r : primary)
            for (std::size_t i = 0; i < _cfg.onlyRow.size(); ++i)
            {
                const bool match =
                    exact[i] ? r.name == _cfg.onlyRow[i] : r.name.find(_cfg.onlyRow[i]) != std::string::npos;
                if (!match)
                    continue;
                kept.push_back(r);
                ++hits[i];
                break;
            }
        for (std::size_t i = 0; i < _cfg.onlyRow.size(); ++i)
            printf("%s: ROW isolation: '%s' (%s) -> %zu row(s)%s\n", tag, _cfg.onlyRow[i].c_str(),
                   exact[i] ? "exact" : "substring", hits[i], hits[i] ? "" : "  <-- NOTHING MATCHES");
        printf("%s: ROW isolation - %zu of %zu row(s) instantiated\n", tag, kept.size(), primary.size());
        primary.swap(kept);
    }

    std::map<std::string, bool> hidden;
    for (auto& h : _cfg.hidden)
        hidden[h] = true;
    // Size-variant supersede (`cfg.variantSuffix`): a block carrying `X<suffix>` AND its plain twin `X` means the
    // client builds only the suffixed one, so hide the twin -- drawn once, not twice.
    if (!_cfg.variantSuffix.empty())
        for (const auto& r : primary)
            if (r.name.size() > _cfg.variantSuffix.size() &&
                r.name.compare(r.name.size() - _cfg.variantSuffix.size(), _cfg.variantSuffix.size(),
                               _cfg.variantSuffix) == 0)
                hidden[r.name.substr(0, r.name.size() - _cfg.variantSuffix.size())] = true;
    // A `*`-suffixed entry hides a PREFIX: shipped screens carry whole families of rows for states a
    // scaffold is not showing (`unit_sublimation_*`), and listing each one is how mistakes creep in.
    auto isHidden = [&hidden](const std::string& n) {
        if (hidden.count(n))
            return true;
        for (const auto& h : hidden)
        {
            const std::string& p = h.first;
            // trailing '*' = prefix family (`unit_magic_lv_*`)
            if (p.size() > 1 && p.back() == '*' && n.compare(0, p.size() - 1, p, 0, p.size() - 1) == 0)
                return true;
            // leading '*' = suffix family (`*_resolution_1024`) -- the size-variant rows share that tail
            if (p.size() > 1 && p.front() == '*' && n.size() >= p.size() - 1 &&
                n.compare(n.size() - (p.size() - 1), p.size() - 1, p, 1) == 0)
                return true;
        }
        return false;
    };
    // Record which rows the CONFIG removes at load, so `setRowVisible` can stay silent about them (their M2
    // gears exist on every page).
    for (const auto& kv : pRows)
        if (isHidden(kv.first))
            _loadHidden.insert(kv.first);
    for (const auto& kv : fRows)
        if (isHidden(kv.first))
            _loadHidden.insert(kv.first);

    // Draw the configured background rows first, so every other row lands on top (see cfg.backmost).
    if (!_cfg.backmost.empty())
        std::stable_partition(primary.begin(), primary.end(), [this](const Row& r) {
            return std::find(_cfg.backmost.begin(), _cfg.backmost.end(), r.name) != _cfg.backmost.end();
        });

    st.xmlEls  = (int)els.size();
    st.csvRows = (int)primary.size();

    printf("%s: xml=%s elements=%d\n", tag, _cfg.xmlPath.c_str(), st.xmlEls);
    for (auto& p : _cfg.csvs)
        printf("%s: csv %s\n", tag, p.c_str());
    // PROBE_HOME_PART: say which part is being shown, so a viewer knows what they are looking at (and a
    // reader of the log can tell an isolated run from a full one).
    if (!_cfg.onlyCsv.empty())
        printf("%s: PART isolation - only rows from a csv matching '%s' are instantiated\n", tag, _cfg.onlyCsv.c_str());
    printf("%s: rows=%d fallbackRows=%d atlases=%d assetDirs=%d\n", tag, st.csvRows, (int)fallback.size(),
           (int)_cfg.atlases.size(), (int)_cfg.assetDirs.size());

    auto registerNode = [this, tag](const Row& r, Node* node, const UiLayoutConfig& cfg) {
        const float dy = yOff(cfg, r.name);
        if (dy != 0.0f)
            printf("%s: derived y: row '%s' %.0f -> %.0f (cfg.rowYOffset %.0f; see DECISION_LOG.md)\n", tag,
                   r.name.c_str(), r.y, r.y + dy, dy);
        // Record the rect whatever happens to the node: the battle formation rows (`unit_dot1..6`) do
        // not resolve as sprites (their frame is absent) yet still define where the party stands.
        const layout::LayoutRect rr{r.x, r.y + dy, r.w, r.h};
        _rects[r.name] = rr;
        // A TOUCH BOX carries no art: `header_touch_rank_area`/`_stamina_area` (`setTouchPoint` 0x2099320/0x209985c,
        // `checkTouchHeader` 0x1e86d60 BY TAG); the rule is no art + a name containing `touch`.
        const bool isPressEffect = r.name.size() >= 13 && r.name.compare(r.name.size() - 13, 13, "_touch_effect") == 0;
        const bool isTouchBox    = r.image.empty() && !isPressEffect && r.name.find("touch") != std::string::npos;
        if (isTouchBox)
            _touchBoxes.insert(r.name);
        // A departed row's touch box follows its pixels, so a shifted control still hits where it looks.
        if (node || isTouchBox)
            _hit.emplace_back(r.name, rr);
        if (!node)
            return;
        _byName[r.name].push_back(node);
        // A row the config gives its own local z (see `cfg.zRows`): applied at this one hook because every
        // csv/xml build path and every node shape (label, sprite, nine-slice, container) runs through it.
        if (const auto zit = cfg.zRows.find(r.name); zit != cfg.zRows.end())
            node->setLocalZOrder(zit->second);
        // `<base>_off.png`/`<base>_on.png` IS a press binding (237 rows, 77 names incl. `header_menu_button`): the held
        // graphic becomes its `_on` twin via `ButtonState`, so the row is interactive (`press()` swaps it).
        if (r.image.size() > 8 && r.image.compare(r.image.size() - 8, 8, "_off.png") == 0)
        {
            const std::string on = r.image.substr(0, r.image.size() - 8) + "_on.png";
            if (SpriteFrameCache::getInstance()->getSpriteFrameByName(on))
                if (auto* sp = dynamic_cast<Sprite*>(node))
                {
                    _buttons[r.name] = ButtonState{sp, r.image, on};
                    printf("%s: press binding by art name: %s held -> %s\n", tag, r.name.c_str(), on.c_str());
                }
        }
        // `<X>_touch_effect` is `<X>`'s pressed graphic, built HIDDEN, shown only while held:
        // `setVisibleEmblemTouchSprite` 0x209baac, sole caller `HomeScene::touchEnded` 0x1e50454 passes false.
        static const std::string kTouchEffect = "_touch_effect";
        if (r.name.size() > kTouchEffect.size() &&
            r.name.compare(r.name.size() - kTouchEffect.size(), kTouchEffect.size(), kTouchEffect) == 0)
        {
            _pressSprites[r.name.substr(0, r.name.size() - kTouchEffect.size())] = node;
            node->setVisible(false);
        }
        // A row the client builds LATE (its `setLayout()`, gated on the logo fade) is built here but
        // kept hidden and inert until `revealDeferred()` - see UiScene.h.
        if (std::find(cfg.deferred.begin(), cfg.deferred.end(), r.name) != cfg.deferred.end())
        {
            node->setVisible(false);
            _deferredNodes.push_back(node);
            // The row's shadow copy (`hasShadow`) is a sibling that never passes through here.
            if (Node* parent = node->getParent())
                if (Node* sh = parent->getChildByName(r.name + "#shadow"))
                {
                    sh->setVisible(false);
                    _deferredNodes.push_back(sh);
                }
            _deferredPending.insert(r.name);
        }
        if (r.name == "checkbox_off")
            _checkbox = dynamic_cast<Sprite*>(node);
        else if (r.name == "buy")
            _buyLabel = dynamic_cast<Label*>(node);
    };

    // 1) XML-driven: the scene graph the shipped file declares.
    std::map<std::string, bool> used;
    for (const auto& e : els)
    {
        if (e.type == "Sprite")
            ++st.xmlSprites;
        else if (e.type == "Label")
            ++st.xmlLabels;
        else if (e.type == "Button")
            ++st.xmlButtons;

        const Row* r      = nullptr;
        bool fromFallback = false;
        auto it           = pRows.find(e.layoutName);
        if (it != pRows.end())
            r = &it->second;
        else
        {
            auto it2 = fRows.find(e.layoutName);
            if (it2 != fRows.end())
            {
                r            = &it2->second;
                fromFallback = true;
            }
        }
        if (!r)
        {
            if (logx::once(e.layoutName))
                logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                           logx::fmt("%s: layoutName '%s' (%s) has no CSV row in primary or fallback", tag,
                                     e.layoutName.c_str(), e.type.c_str()),
                           {{"logical", e.layoutName}, {"kind", "csv_row"}, {"type", e.type}});
            continue;
        }
        used[r->name] = true;
        if (fromFallback)
            ++st.fromFallback;
        if (isHidden(r->name))
            continue;
        registerNode(*r,
                     noted(st, buildRow(this, *r, &e, fromFallback, st, pRows, _rects, _cfg), *r,
                           fromFallback ? "fallback" : "xml"),
                     _cfg);
    }

    // 2) CSV-driven remainder: elements of the newer design the XML does not name.
    for (const auto& r : primary)
    {
        if (r.name == "mockup")
        {
            printf("%s: skipped design-reference row 'mockup' (%s)\n", tag, r.image.c_str());
            continue;
        }
        if (used.count(r.name))
            continue;
        if (isHidden(r.name))
            continue;
        registerNode(r, noted(st, buildRow(this, r, nullptr, false, st, pRows, _rects, _cfg), r, "csv"), _cfg);
    }

    // 3) Repeated tile groups: clone the template detail rows onto each on-screen tile. The shipped
    //    CSV defines the battle unit panel once; instantiating it per member is client behaviour.
    for (const auto& grp : _cfg.panels)
    {
        auto anchorIt = pRows.find(grp.anchor);
        if (anchorIt == pRows.end())
        {
            if (logx::once(grp.anchor))
                logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                           logx::fmt("%s: panel group anchor '%s' has no CSV row", tag, grp.anchor.c_str()),
                           {{"logical", grp.anchor}, {"kind", "csv_row"}});
            continue;
        }
        const Row& a = anchorIt->second;
        for (const auto& m : grp.members)
        {
            auto mit = pRows.find(m.panelRow);
            if (mit == pRows.end())
            {
                if (logx::once(m.panelRow))
                    logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                               logx::fmt("%s: panel member '%s' has no CSV row", tag, m.panelRow.c_str()),
                               {{"logical", m.panelRow}, {"kind", "csv_row"}});
                continue;
            }
            const float dx = mit->second.x - a.x;
            const float dy = mit->second.y - a.y;
            std::vector<Node*> nodes;
            auto bit = _byName.find(m.panelRow);
            if (bit != _byName.end())
                nodes = bit->second;  // the tile background row itself

            // An EMPTY member is `setUnitPanelNothing`'s state and nothing is cloned onto it: the tile row is
            // already built above, the dim overlay below fills it, and `panelRows()` still moves it.
            if (!m.empty)
                for (const auto& tr : grp.templateRows)
                {
                    auto it = pRows.find(tr);
                    if (it == pRows.end())
                        continue;
                    Row r = it->second;
                    r.x += dx;
                    r.y += dy;
                    // The name row carries a plate image in the CSV, not text -- build a Label instead.
                    if (tr == grp.nameRow && !m.name.empty())
                    {
                        const float fs       = r.fontSize > 0 ? r.fontSize : 20.0f;
                        const float fsRaster = ClientText::rasterSize(fs);
                        if (auto* lbl = Label::createWithTTF(m.name, _cfg.fontPath, fsRaster))
                        {
                            ClientText::applyTo(lbl, _cfg.fontPath, fsRaster, /*wordWrap=*/false);
                            lbl->setScale(ClientText::designScale());
                            layout::placeNodeAnchor(lbl, layout::LayoutFrame::root(_cfg.designH), {r.x, r.y + r.h},
                                                    Vec2(0, 0));
                            addChild(lbl);
                            nodes.push_back(lbl);
                            _byName[tr].push_back(lbl);         // addressable with its template row
                            _panelTexts[m.panelRow][tr] = lbl;  // and addressable by PANEL
                            ++st.labels;
                            ++st.instantiated;
                        }
                        continue;
                    }
                    if (tr == grp.iconRow && !m.icon.empty())
                        r.image = m.icon;
                    // A number label: the row's frame is not in the atlas, so the numbers are runtime text,
                    // right-aligned in the row's box (`x + w`) -- they tile the gauge (`PanelMember::texts`).
                    auto tx = m.texts.find(tr);
                    if (tx != m.texts.end())
                    {
                        // The client uses ONE bitmap font (type 6 = `font/unit_num18`) and sizes the rows:
                        // numerator/slash 18 px, the rest 14 px; the slash sits a space left of the max.
                        const float bmpScale = (tr == "unit_hp_now" || tr == "unit_hp_slash") ? 1.0f : (14.0f / 18.0f);
                        const float bmpX     = (tr == "unit_hp_slash") ? (r.x + r.w - 4.0f) : (r.x + r.w);
                        if (auto* bmp = BitmapNumber::create(BattleDamageDisplay::fontPath(6), tx->second))
                        {
                            bmp->setScale(bmpScale);
                            layout::placeNodeAnchor(bmp, layout::LayoutFrame::root(_cfg.designH), {bmpX, r.y + r.h},
                                                    Vec2(1, 0));
                            addChild(bmp);
                            nodes.push_back(bmp);
                            _byName[tr].push_back(bmp);         // addressable with its template row
                            _panelTexts[m.panelRow][tr] = bmp;  // and addressable by PANEL
                            ++st.labels;
                            ++st.instantiated;
                            printf("%s: panel %s bitmap text %s='%s' (font 6 scale %.3f)\n", tag, m.panelRow.c_str(),
                                   tr.c_str(), tx->second.c_str(), bmpScale);
                        }
                        else if (auto* lbl = Label::createWithTTF(tx->second, _cfg.fontPath, 18.0f))
                        {
                            ClientText::applyTo(lbl, _cfg.fontPath, 18.0f, /*wordWrap=*/false);
                            lbl->setScale(ClientText::designScale());
                            layout::placeNodeAnchor(lbl, layout::LayoutFrame::root(_cfg.designH),
                                                    {r.x + r.w, r.y + r.h}, Vec2(1, 0));
                            addChild(lbl);
                            nodes.push_back(lbl);
                            _byName[tr].push_back(lbl);
                            _panelTexts[m.panelRow][tr] = lbl;
                            ++st.labels;
                            ++st.instantiated;
                        }
                        continue;
                    }
                    if (Node* n = noted(st, buildRow(this, r, nullptr, false, st, pRows, _rects, _cfg), r, "csv"))
                    {
                        nodes.push_back(n);
                        // REGISTER the clone under its template name so a group is addressable; the party panel is ONE
                        // GameLayer (`0xf`) sliding as a unit -- an unregistered clone is left behind.
                        _byName[r.name.empty() ? tr : r.name].push_back(n);
                    }
                }
            // The runtime fill bars (`MissionBattleManager::createUnitHpBar` / `createUnitMpBar`):
            // created over the gauge row they name, growing right from the recovered +3/+2 offsets.
            for (const auto& bar : m.bars)
            {
                auto git = pRows.find(bar.gaugeRow);
                if (git == pRows.end())
                    continue;
                Row g = git->second;
                g.x += dx;
                g.y += dy;
                auto* spr = Sprite::createWithSpriteFrameName(bar.frame);
                if (!spr)
                {
                    if (logx::once(bar.frame))
                        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                                   logx::fmt("%s: panel %s bar frame '%s' did not resolve", tag, m.panelRow.c_str(),
                                             bar.frame.c_str()),
                                   {{"logical", bar.frame}, {"kind", "sprite_frame"}, {"row", m.panelRow}});
                    continue;
                }
                const float f = bar.fraction < 0.0f ? 0.0f : (bar.fraction > 1.0f ? 1.0f : bar.fraction);
                layout::placeNodeAnchor(spr, layout::LayoutFrame::root(_cfg.designH),
                                        {g.x + bar.offsetX, g.y + g.h - bar.offsetY}, Vec2(0, 0));
                spr->setScaleX(f);
                addChild(spr);
                nodes.push_back(spr);
                _byName[bar.gaugeRow].push_back(spr);        // addressable with its gauge row (see the note above)
                _panelBars[m.panelRow][bar.gaugeRow] = spr;  // and addressable by PANEL
                ++st.sprites;
                ++st.instantiated;
                printf("%s: panel %s bar %s <- %s (frac %.2f)\n", tag, m.panelRow.c_str(), bar.gaugeRow.c_str(),
                       bar.frame.c_str(), f);
            }
            // TWO cache entries in the client: the EMPTY slot is `battle_unit_off.png` (kind 0x34 in `setUnitPanel`
            // 0x1af4dac, no opacity call -- the art's own 191); the ACTED slot is a SECOND copy at `setOpacity(180)`.
            if (auto* mask = Sprite::createWithSpriteFrameName("battle_unit_off.png"))
            {
                const Row& tile = mit->second;
                const ax::Vec2 msp =
                    layout::toScenePoint({tile.x, tile.y + tile.h}, layout::LayoutFrame::root(_cfg.designH));
                layout::placeNodeAnchor(mask, layout::LayoutFrame::root(_cfg.designH), {tile.x, tile.y + tile.h},
                                        Vec2(0, 0));
                mask->setOpacity(m.empty ? 255 : 180);  // empty: the art's own 191; acted: 191x180/255 = 53%
                mask->setVisible(m.acted || m.empty);
                addChild(mask);
                _panelMasks[m.panelRow] = mask;
                // Registered under its tile row: the client's overlay rides GameLayer 0xf, so it must travel too.
                _byName[m.panelRow].push_back(mask);
                ++st.sprites;
                printf(
                    "%s: panel %s dim overlay <- battle_unit_off.png at (%.0f,%.0f) opacity %d (%s) -> "
                    "%s%s\n",
                    tag, m.panelRow.c_str(), msp.x, msp.y, m.empty ? 255 : 180,
                    m.empty ? "the art's own 191" : "191x180/255 = 53%", (m.empty || m.acted) ? "ON" : "off",
                    m.empty ? " (empty slot)" : "");
            }
            else if (logx::once("battle_unit_off.png"))
                logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                           logx::fmt("%s: panel %s dim overlay -- battle_unit_off.png did not resolve (no dim "
                                     "possible)",
                                     tag, m.panelRow.c_str()),
                           {{"logical", "battle_unit_off.png"}, {"kind", "sprite_frame"}, {"row", m.panelRow}});
            printf("%s: panel %s <- %s%s%s\n", tag, m.panelRow.c_str(),
                   m.empty ? "(empty)" : (m.name.empty() ? "(template)" : m.name.c_str()), m.acted ? " [acted]" : "",
                   m.empty ? " [no unit in this slot]" : "");
        }
    }

    // 4) Pressable controls: `_btn1` normal, `_btn2` while held, a trigger on release.
    for (const auto& b : _cfg.buttons)
    {
        auto it = _byName.find(b.rowName);
        if (it == _byName.end())
        {
            printf("%s: button row '%s' not built\n", tag, b.rowName.c_str());
            continue;
        }
        Sprite* spr = nullptr;
        for (auto* n : it->second)
            if (auto* sp = dynamic_cast<Sprite*>(n))
            {
                spr = sp;
                break;
            }
        if (!spr)
        {
            printf("%s: button row '%s' has no sprite\n", tag, b.rowName.c_str());
            continue;
        }
        _buttons[b.rowName] = {spr, b.normalFrame, b.pressedFrame};
        printf("%s: button %-12s normal=%-28s pressed=%s\n", tag, b.rowName.c_str(), b.normalFrame.c_str(),
               b.pressedFrame.c_str());
    }

    // ---- state-owned rows: built (the panel clones exist), then hidden, with the state named ONCE ----
    for (const auto& sr : _cfg.stateRows)
    {
        setRowVisible(sr.first, false);
        printf("%s: state row '%s' built and hidden - shown only by %s\n", tag, sr.first.c_str(), sr.second.c_str());
    }

    printf("%s: xml sprites=%d labels=%d buttons=%d\n", tag, st.xmlSprites, st.xmlLabels, st.xmlButtons);
    printf(
        "%s: instantiated=%d (sprites=%d labels=%d anchor-nodes=%d) fromFallback=%d "
        "unresolvedFrames=%d placeholderLabels=%d flipY=%d\n",
        tag, st.instantiated, st.sprites, st.labels, st.empties, st.fromFallback, st.unresolvedFrames,
        st.placeholderLabels, st.flipY);
    // The CAPABILITY fact: this screen built, and with how much. The row count is self-calibrating from the CSV;
    // `unresolved` is the part a capability bounds, and it may only fall.
    logx::emit(logx::Cat::Ui, logx::Level::Info, "scene.built", "a layout built",
               {{"tag", tag},
                {"rows", std::to_string(st.csvRows)},
                {"instantiated", std::to_string(st.instantiated)},
                {"sprites", std::to_string(st.sprites)},
                {"unresolved", std::to_string(st.unresolvedFrames)},
                {"codeArt", std::to_string(st.codeArt)}});
    printf("%s: labels via TTF=%d system=%d (font=%s)\n", tag, st.ttfLabels, st.systemLabels, _cfg.fontPath.c_str());
    if (st.codeArt)
        printf("%s: %d row(s) built for code-written art\n", tag, st.codeArt);

    // ---- the state manifest: `pages[0]` first, after the build, before the dump ----
    // `-> applied=` when live != authored (even a misspelled `mypage icon_dailyreward1.png`), `Sprite` rows only.
    for (const auto& c : _cfg.state.controllers)
        if (!c.pages.empty())
            setControllerPage(c.name, c.pages.front());

    // ---- the build-time pop-in ----
    // `setIconAnimation` 0x21e74ec: 0.8/0 -> 0.2 s `0x3e4ccccd` (0x21e7518; Arms' 0x3f4ccccd); `cfg.rowPopIn` -> delay.
    for (const auto& p : _cfg.rowPopIn)
    {
        const auto it = _byName.find(p.first);
        if (it == _byName.end())
        {
            printf("%s: rowPopIn('%s') - row not built\n", tag, p.first.c_str());
            continue;
        }
        int animated = 0;
        for (auto* n : it->second)
            if (auto* s = dynamic_cast<Sprite*>(n))
            {
                // The client places Main-bar sprites ANCHOR_MIDDLE at the row's CENTRE (`setIcon`, GOT 0x39730d8,
                // `getPoint(ANCHOR_MIDDLE)`), so move our anchor to the centre.
                const Vec2 c = s->getPosition() + Vec2((0.5f - s->getAnchorPoint().x) * s->getContentSize().width,
                                                       (0.5f - s->getAnchorPoint().y) * s->getContentSize().height);
                s->setAnchorPoint(Vec2(0.5f, 0.5f));
                s->setPosition(c);
                s->setScale(0.8f);
                s->setOpacity(0);
                s->runAction(Sequence::create(DelayTime::create(p.second),
                                              Spawn::create(ScaleTo::create(0.2f, 1.0f), FadeIn::create(0.2f), nullptr),
                                              nullptr));
                ++animated;
            }
        printf("%s: pop-in %-46s delay=%.1f s scale 0.8 -> 1.0 + FadeIn 0.2 s on %d sprite(s)\n", tag, p.first.c_str(),
               p.second, animated);
    }

    // ---- fade-only variant ----
    // `setOrbAnimation` 0x21e7f68/`setEventIconAnimation` 0x21e87e4: hide, `delay+0.15` 0x3e19999a, fade .1 0x3dcccccd.
    for (const auto& p : _cfg.rowFadeIn)
    {
        const auto it = _byName.find(p.first);
        if (it == _byName.end())
        {
            printf("%s: rowFadeIn('%s') - row not built\n", tag, p.first.c_str());
            continue;
        }
        int animated = 0;
        for (auto* n : it->second)
        {
            // `Node::setOpacity` is virtual (Node.h:1718), and the client fades the orb's LABEL parts as
            // well as its sprites (`BitmapLabelEx::setOpacity` 0x21e7fec), so every part fades the same way.
            n->setOpacity(0);
            n->runAction(Sequence::create(DelayTime::create(p.second + 0.15f), FadeIn::create(0.1f), nullptr));
            ++animated;
        }
        printf("%s: fade-in %-46s delay=%.2f s (+0.15) FadeIn 0.1 s on %d part(s)\n", tag, p.first.c_str(), p.second,
               animated);
    }

    // PROBE_TREE: opt-in, so the normal run's log is unchanged. Dumped HERE, after every row is
    // built and registered, so it reflects the finished composition rather than a half-built tree.
    if (getenv("PROBE_TREE"))
        dumpProvenance(tag, this, st);

    // ---- interactivity ---- Mouse clicks are touch 0 on desktop (one listener covers both); hit boxes are the CSV
    // boxes, front-to-back, top-most wins.
    if (_cfg.interactive || _cfg.tapTargets)
    {
#if AX_PROBE_LINE != 2
        // `ax::PointerEventListener` at alpha30; 2.x's `setSwallowTouches` is GONE (`grep -i swallow` in `axmol/base` =
        // 0), so over-capture rests on `onPointerDown`'s bool; #3344 claiming, tap-only.
        auto* listener          = PointerEventListener::create();
        listener->onPointerDown = [this, tag](PointerEvent* e) -> bool {
            if (!_inputEnabled)
                return false;  // a stacked/covered screen's local listener must not claim or fire
            // `getWorldPoint()`, not `getPoint()` (SCREEN, y-down): `convertToNodeSpace` for a nested canvas
            // (`battleCanvas` (0,36)), then `fromScenePoint` to the layout point `handleTouchAt` takes.
            const Vec2 world = e->getWorldPoint();
            const Vec2 p     = convertToNodeSpace(world);
            const bool took  = !handleTouchAt(layout::fromScenePoint(p, frame())).empty();
            // Report BOTH spaces and what it hit: `PROBE_TOUCH` feeds the LAYOUT walk directly, so a REAL click's
            // space mismatch shows only here; `getPoint()` is SCREEN (PointerEvent.h:86).
            printf("%s_POINTER: down world=(%.0f,%.0f) local=(%.0f,%.0f) design=%gx%g -> %s\n", tag, world.x, world.y,
                   p.x, p.y, probeResW(), probeResH(), took ? "HIT" : "nothing");
            fflush(stdout);
            return took || _ruleClaimed;  // the walk itself lives in handleTouchAt; the rule may claim too
        };
        // The MOVE phase: a slide off a held control must restore it without firing; a swipe is this stream of points,
        // classified in `handlePointerMove`/`handlePointerUp` so `PROBE_SWIPE` shares it.
        listener->onPointerMove = [this](PointerEvent* e) {
            if (!_inputEnabled)
                return;
            const Vec2 p = convertToNodeSpace(e->getWorldPoint());
            handlePointerMove(layout::fromScenePoint(p, frame()));
        };
        listener->onPointerUp = [this, tag](PointerEvent* e) {
            if (!_inputEnabled)
                return;
            const Vec2 world       = e->getWorldPoint();
            const Vec2 p           = convertToNodeSpace(world);  // local space - see the note in onPointerDown
            const std::string held = !_pressedAction.empty()   ? _pressedAction
                                     : !_pressedButton.empty() ? _pressedButton
                                                               : std::string("(none)");
            printf("%s_POINTER: up   world=(%.0f,%.0f) local=(%.0f,%.0f) held='%s' travel=%.1f\n", tag, world.x,
                   world.y, p.x, p.y, held.c_str(), _downMaxTravel);
            fflush(stdout);
            handlePointerUp(layout::fromScenePoint(p, frame()));  // one end path for the listener and the probe alike
        };
        listener->onPointerCancel = [this](PointerEvent*) {
            if (!_inputEnabled)
                return;
            // Slid off the control / the pointer left the window: restore the graphic but do NOT fire.
            cancelTouch();
        };
        _eventDispatcher->addEventListenerWithSceneGraphPriority(listener, this);
        _pointerListener = listener;
        printf("%s: interactive ON -- ax::PointerEventListener bound (down/up/cancel); tap path\n", tag);
#else
        // 2.x, RETAINED not dead-deleted: the 2.x checkout is gone, so this branch is unverified on both lines now;
        // removing the scaffolding is a separate cleanup (the touch port).
        auto* listener = EventListenerTouchOneByOne::create();
        listener->setSwallowTouches(true);
        listener->onTouchBegan = [this](Touch* t, Event*) -> bool {
            const Vec2 p = t->getLocation();
            return !handleTouchAt(layout::fromScenePoint(p, frame())).empty();  // the walk lives in handleTouchAt
        };
        listener->onTouchEnded = [this](Touch*, Event*) {
            if (_pressedButton.empty())
                return;
            const std::string b = _pressedButton;
            press(b, false);  // restore + trigger
        };
        listener->onTouchCancelled = [this](Touch*, Event*) {
            // Slid off the control: restore the graphic but do NOT fire the trigger.
            if (_pressedButton.empty())
                return;
            auto it = _buttons.find(_pressedButton);
            if (it != _buttons.end() && it->second.sprite && !it->second.normal.empty())
                if (auto sf = SpriteFrameCache::getInstance()->getSpriteFrameByName(it->second.normal))
                    it->second.sprite->setSpriteFrame(sf);
            _pressedButton.clear();
        };
        _eventDispatcher->addEventListenerWithSceneGraphPriority(listener, this);
        _pointerListener = listener;
#endif
    }

    fflush(stdout);
    return true;
}

UiScene::~UiScene()
{
    if (_inputSurface != nullptr && _inputSurfaceRegistered)
    {
        _inputSurface->unregisterVisualTarget(this);
        _inputSurfaceRegistered = false;
    }
}

void UiScene::onEnter()
{
    ax::Node::onEnter();
    if (_inputSurface == nullptr && getParent() != nullptr)
        if (auto* slot = dynamic_cast<UiSlotNode*>(getParent()); slot != nullptr && slot->host != nullptr)
            if (UiInputSurface* surface = slot->host->inputSurface())
                useInputSurface(surface, 0);
    if (_inputSurface != nullptr && !_inputSurfaceRegistered && getParent() != nullptr)
    {
        _inputSurface->registerVisualTarget(this, this, _inputSurfacePriority);
        _inputSurfaceRegistered = true;
    }
}

void UiScene::onExit()
{
    if (_inputSurface != nullptr && _inputSurfaceRegistered)
    {
        _inputSurface->unregisterVisualTarget(this);
        _inputSurfaceRegistered = false;
    }
    ax::Node::onExit();
}

void UiScene::useInputSurface(UiInputSurface* surface, int priority)
{
    if (_inputSurface == surface)
    {
        if (_inputSurfacePriority != priority)
        {
            if (_inputSurfaceRegistered && _inputSurface != nullptr)
            {
                _inputSurface->unregisterVisualTarget(this);
                _inputSurfaceRegistered = false;
            }
            _inputSurfacePriority = priority;
            if (_inputSurface != nullptr && getParent() != nullptr)
            {
                _inputSurface->registerVisualTarget(this, this, _inputSurfacePriority);
                _inputSurfaceRegistered = true;
            }
        }
        return;
    }
    if (_inputSurface != nullptr && _inputSurfaceRegistered)
    {
        _inputSurface->unregisterVisualTarget(this);
        _inputSurfaceRegistered = false;
    }
    _inputSurface         = surface;
    _inputSurfacePriority = priority;
    if (_pointerListener != nullptr)
    {
        _eventDispatcher->removeEventListener(_pointerListener);
        _pointerListener = nullptr;
    }
    if (_inputSurface != nullptr && getParent() != nullptr)
    {
        _inputSurface->registerVisualTarget(this, this, _inputSurfacePriority);
        _inputSurfaceRegistered = true;
        printf("%s: input moved to the shared surface (local listener removed, screen target registered)\n",
               _cfg.tag.c_str());
    }
}

bool UiScene::touchDown(const ax::Vec2& local)
{
    if (!_inputEnabled)
        return false;
    const std::string took = handleTouchAt(layout::fromScenePoint(local, frame()));
    return !took.empty() || _ruleClaimed;
}

void UiScene::touchMove(const ax::Vec2& local)
{
    if (!_inputEnabled)
        return;
    handlePointerMove(layout::fromScenePoint(local, frame()));
}

void UiScene::touchUp(const ax::Vec2& local)
{
    if (!_inputEnabled)
        return;
    handlePointerUp(layout::fromScenePoint(local, frame()));
}

void UiScene::touchCancel()
{
    if (!_inputEnabled)
        return;
    cancelTouch();
}

std::optional<layout::LayoutPoint> UiScene::rowOrigin(const std::string& rowName) const
{
    const auto it = _rects.find(rowName);
    return it == _rects.end() ? std::nullopt : std::optional<layout::LayoutPoint>{it->second.topLeft()};
}

std::optional<layout::LayoutSize> UiScene::rowExplicitSize(const std::string& rowName) const
{
    const auto it = _rects.find(rowName);
    if (it == _rects.end() || it->second.w < 0.0f || it->second.h < 0.0f)
        return std::nullopt;
    return layout::LayoutSize{it->second.w, it->second.h};
}

std::optional<layout::LayoutRect> UiScene::resolveRowRect(const std::string& rowName, layout::LayoutSize drawn) const
{
    const auto it = _rects.find(rowName);
    if (it == _rects.end())
        return std::nullopt;
    const layout::LayoutRect& r = it->second;
    // A negative axis is the client's natural-size sentinel: `drawn` fills it per axis (UiPlacement::resolveSize).
    const layout::LayoutSize s = layout::resolveSize({r.w, r.h}, drawn);
    return layout::LayoutRect{r.x, r.y, s.w, s.h};
}

void UiScene::addTouchTarget(const std::string& name, layout::LayoutRect rect)
{
    _hit.emplace_back(name, rect);
    _touchBoxes.insert(name);
}

ax::Node* UiScene::addAtlasButton(const std::string& name,
                                  layout::LayoutRect rect,
                                  const std::string& normalFrame,
                                  const std::string& pressedFrame,
                                  const std::string& caption,
                                  float fontPx,
                                  const ax::Rect& caps)
{
    if (name.empty() || rect.w <= 0.0f || rect.h <= 0.0f)
        return nullptr;
    auto* btn = ax::Node::create();
    btn->setContentSize({rect.w, rect.h});
    layout::placeNode(btn, frame(), rect.topLeft(), {rect.w, rect.h}, {0.0f, 0.0f});  // anchor bottom-left in rect
    const bool noCaps     = caps.size.width == 0.0f && caps.size.height == 0.0f;
    const ax::Rect insets = noCaps ? ax::Rect(1.0f, 1.0f, 1.0f, 1.0f) : caps;
    if (auto* bg = ui::Scale9Sprite::createWithSpriteFrameName(normalFrame, insets))
    {
        bg->setAnchorPoint({0.0f, 0.0f});
        bg->setContentSize({rect.w, rect.h});
        btn->addChild(bg);
    }
    else
    {
        if (logx::once(normalFrame))
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("%s: atlas button '%s' -- frame '%s' NOT in any registered atlas", _cfg.tag.c_str(),
                                 name.c_str(), normalFrame.c_str()),
                       {{"logical", normalFrame}, {"kind", "atlas_frame"}, {"row", name}});
        btn->release();
        return nullptr;
    }
    // The HELD frame is given, never derived: `createCommonBtn` carries both names as separate literals and 10 of the
    // binary's 22 `-off` frames have no `-on` twin, so a `-off`->`-on` rewrite would silently draw nothing.
    if (auto* hl = ui::Scale9Sprite::createWithSpriteFrameName(pressedFrame, insets))
    {
        hl->setAnchorPoint({0.0f, 0.0f});
        hl->setContentSize({rect.w, rect.h});
        btn->addChild(hl, 1);
        setPressSprite(name, hl);  // hidden here; shown only while held
    }
    else if (logx::once(pressedFrame))
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("%s: atlas button '%s' -- HELD frame '%s' is missing; the press will draw no art",
                             _cfg.tag.c_str(), name.c_str(), pressedFrame.c_str()),
                   {{"logical", pressedFrame}, {"kind", "atlas_frame"}, {"row", name}});
    if (ax::Label* l = ClientText::createLabel(caption, ClientText::drawnSize(fontPx), ax::Color32(255, 255, 255, 255)))
    {
        l->setAnchorPoint({0.5f, 0.5f});
        l->setPosition({rect.w * 0.5f, rect.h * 0.5f});
        btn->addChild(l, 2);
    }
    addChild(btn);
    addTouchTarget(name, rect);
    std::printf("%s: atlas button '%s' %.0fx%.0f face=%s held=%s caption='%s'\n", _cfg.tag.c_str(), name.c_str(),
                rect.w, rect.h, normalFrame.c_str(), pressedFrame.c_str(), caption.c_str());
    return btn;
}

void UiScene::setPressSprite(const std::string& rowName, ax::Node* node)
{
    if (node == nullptr)
        return;
    _pressSprites[rowName] = node;
    node->setVisible(false);
    printf("%s: press sprite bound to '%s' (code-built, shown while held)\n", _cfg.tag.c_str(), rowName.c_str());
}

ax::Node* UiScene::firstNode(const std::string& rowName) const
{
    auto it = _byName.find(rowName);
    if (it == _byName.end() || it->second.empty())
        return nullptr;
    return it->second.front();
}

bool UiScene::activate(const std::string& nodeName)
{
    // A control with a press state: firing it headlessly is a full press+release.
    if (_buttons.count(nodeName))
    {
        press(nodeName, false);
        return true;
    }
    if (nodeName == "checkbox_off" && _checkbox)
    {
        _checkboxOn       = !_checkboxOn;
        const char* frame = _checkboxOn ? "checkbox_on.png" : "checkbox_off.png";
        if (auto sf = SpriteFrameCache::getInstance()->getSpriteFrameByName(frame))
            _checkbox->setSpriteFrame(sf);
        printf("PROBE_UI_ACT: %s -> checkbox %s\n", nodeName.c_str(), _checkboxOn ? "ON" : "OFF");
        fflush(stdout);
        return true;
    }
    if (nodeName == "button_eb1" && _buyLabel)
    {
        _bought = !_bought;
        _buyLabel->setString(_bought ? "BOUGHT!" : "buy");
        printf("PROBE_UI_ACT: %s -> buy label '%s'\n", nodeName.c_str(), _bought ? "BOUGHT!" : "buy");
        fflush(stdout);
        return true;
    }
    if (nodeName == "btn_close")
    {
        // A visible "dismiss" nudge, not a real close: hiding the popup would leave nothing to click
        // in a headless/manual session. A real close is scene-flow work.
        runAction(Sequence::create(ScaleTo::create(0.08f, 0.96f), ScaleTo::create(0.14f, 1.0f), nullptr));
        printf("PROBE_UI_ACT: %s -> dismiss nudge\n", nodeName.c_str());
        fflush(stdout);
        return true;
    }
    // A TOUCH BOX has no art and no press state, so nothing to swap: the client dispatches it by TAG, and the screen
    // owner's `onActivate` is that handler; every other painted row stays inert.
    if (_touchBoxes.count(nodeName) && _cfg.onActivate)
    {
        playButtonSe(nodeName);
        printf("%s_TOUCH: (tag/row) %s -> onActivate (a touch box carries no art)\n", _cfg.tag.c_str(),
               nodeName.c_str());
        fflush(stdout);
        _cfg.onActivate(nodeName);
        return true;
    }
    return false;
}

ax::Label* UiScene::addTextRow(const std::string& rowName,
                               const std::string& text,
                               layout::LayoutPoint topLeft,
                               float fontSize)
{
    const float raster = ClientText::rasterSize(fontSize);
    Label* l           = Label::createWithTTF(text, _cfg.fontPath, raster);
    if (l == nullptr)
        return nullptr;
    ClientText::applyTo(l, _cfg.fontPath, raster, /*wordWrap=*/false);
    l->setScale(ClientText::designScale());
    // Same rule as a laid-out row, with the label's own line height standing in for the row's box.
    layout::placeNodeAnchor(l, frame(), {topLeft.x, topLeft.y + fontSize}, Vec2(0, 0));
    addChild(l);
    _byName[rowName].push_back(l);  // so a later `setRowText` reaches it, like any laid-out row
    return l;
}

bool UiScene::setRowText(const std::string& rowName, const std::string& text)
{
    const auto it = _byName.find(rowName);
    if (it == _byName.end())
        return false;
    bool any = false;
    for (auto* n : it->second)
        // A NUMBER row is a `BitmapNumber` (the client's `BitmapLabelEx`), not a Label: without this branch the
        // plate and every card's `next` were set at build time and then frozen, because the setter skipped them.
        if (auto* bmp = dynamic_cast<BitmapNumber*>(n))
        {
            bmp->setString(text);
            any = true;
        }
        else if (auto* l = dynamic_cast<Label*>(n))
        {
            l->setString(text);
            // The shadow copy is a SIBLING `<row>#shadow`, never in `_byName`, so a text change must reach it too --
            // otherwise the black copy keeps the build-time placeholder (`header_player_name_label` under the name).
            if (n->getParent())
                if (Node* sh = n->getParent()->getChildByName(rowName + "#shadow"))
                    if (auto* sl = dynamic_cast<Label*>(sh))
                        sl->setString(text);
            any = true;
        }
    return any;  // false = no label for that row (a sprite row, or a name the layout does not carry)
}

bool UiScene::setRowFill(const std::string& rowName, float fraction)
{
    const auto r = _rects.find(rowName);
    if (r == _rects.end())
    {
        printf("%s: setRowFill('%s') - row not built\n", _cfg.tag.c_str(), rowName.c_str());
        return false;
    }
    const float frac = std::max(0.0f, std::min(1.0f, fraction));
    bool any         = false;
    for (auto* n : _byName[rowName])
        if (auto* s9 = dynamic_cast<ui::Scale9Sprite*>(n))
        {
            // A nine-slice gauge is re-SIZED, not re-scaled: scaling would squash the preserved end caps.
            s9->setContentSize(Size(r->second.w * frac, r->second.h));
            any = true;
        }
        else if (auto* s = dynamic_cast<Sprite*>(n))
        {
            const float fw = s->getContentSize().width;  // the same base the build-time scale used
            if (fw > 0)
            {
                s->setScaleX((r->second.w * frac) / fw);
                any = true;
            }
        }
    printf("%s: setRowFill %-22s -> %.3f%s\n", _cfg.tag.c_str(), rowName.c_str(), frac,
           any ? "" : " (row has no sprite)");
    return any;
}

// ---- the fourth gear primitive, next to the three that already existed ----
// ---------------------------------------------------------------------------
void UiScene::setButtonFrame(const std::string& rowName, const std::string& frame)
{
    const auto it = _buttons.find(rowName);
    if (it != _buttons.end())
        it->second.normal = frame;
    setRowFrame(rowName, frame);
}

bool UiScene::setRowFrame(const std::string& rowName, const std::string& frame)
{
    const auto it = _byName.find(rowName);
    if (it == _byName.end())
    {
        printf("%s: setRowFrame('%s', '%s') - row not built\n", _cfg.tag.c_str(), rowName.c_str(), frame.c_str());
        return false;
    }
    // EMPTY frame is meaningful: the icon sprite stays NULL (`setIcon` 0x21e7044, no `homeBanner_0N_blank.png`), so the
    // hide is RECORDED (`_rowHidden`, `<row>#shadow`) and a named page reverts it.
    if (frame.empty())
    {
        _frameHidden.insert(rowName);
        applyRowVisibility(rowName);
        printf("%s: setRowFrame %-40s -> (none)\n", _cfg.tag.c_str(), rowName.c_str());
        return true;
    }
    if (!SpriteFrameCache::getInstance()->getSpriteFrameByName(frame))
    {
        // Banners are FILES, not atlas frames (`homeBanner_02.png`, no `homeBanner_02_blank.png`), registered by name
        // and `cfg.assetDirs` is the search path.
        if (auto* probe = Sprite::create(frame))
            SpriteFrameCache::getInstance()->addSpriteFrame(probe->getSpriteFrame(), frame);
    }
    if (!SpriteFrameCache::getInstance()->getSpriteFrameByName(frame))
    {
        if (logx::once(frame))
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("%s: setRowFrame('%s', '%s') - no such sprite frame", _cfg.tag.c_str(),
                                 rowName.c_str(), frame.c_str()),
                       {{"logical", frame}, {"kind", "sprite_frame"}, {"row", rowName}});
        return false;
    }
    bool any = false;
    std::string note;  // appended to the one report line (re-centred / no sprite)
    const layout::LayoutFrame f = layout::LayoutFrame::root(_cfg.designH);  // `frame` is the frame NAME here
    for (auto* n : it->second)
        if (auto* s = dynamic_cast<Sprite*>(n))
        {
            // A CODE-WRITTEN row's node starts textureless (no size, at top-left); once the frame arrives it fills the
            // authored box with the build path's geometry (`cfg.codeWrittenArt`).
            const bool wasBlank = s->getContentSize().width <= 0.0f && s->getContentSize().height <= 0.0f;
            s->setSpriteFrame(frame);
            if (wasBlank)
            {
                const auto r = _rects.find(rowName);
                if (r != _rects.end())
                {
                    const layout::LayoutRect& lr = r->second;
                    const float drawnH           = s->getContentSize().height;  // natural, before the resize
                    s->setContentSize(Size(lr.w, lr.h));
                    layout::placeNodeAnchor(s, f, {lr.x, lr.y + drawnH}, s->getAnchorPoint());
                }
            }
            else
            {
                // A size-changing swap stays centred: 336x132 active over a 320x116 tile at (x-8, y-8) (`setUnitPanel`
                // 0x1af4fdc..0x1af503c); `off` 321x116 at (x,y) -> (-0.5, 0).
                const auto r       = _rects.find(rowName);
                const auto specIt  = _cfg.spriteSpecs.find(rowName);
                const bool natural = specIt != _cfg.spriteSpecs.end() && specIt->second.naturalSize;
                if (r != _rects.end() && !natural)
                {
                    const layout::LayoutRect& lr = r->second;
                    const Size drawn(s->getContentSize().width * s->getScaleX(),
                                     s->getContentSize().height * s->getScaleY());
                    if (drawn.width != lr.w || drawn.height != lr.h)
                    {
                        const layout::LayoutPoint lp{lr.x + (lr.w - drawn.width) * 0.5f,
                                                     lr.y + lr.h - (lr.h - drawn.height) * 0.5f};
                        const ax::Vec2 scene = layout::toScenePoint(lp, f);
                        layout::placeNodeAnchor(s, f, lp, s->getAnchorPoint());
                        note = " (re-centred on the row box to " + std::to_string((int)std::lround(scene.x)) + "," +
                               std::to_string((int)std::lround(scene.y)) + ")";
                    }
                }
            }
            any = true;
        }
    // A named frame REVERTS the empty-frame hide: `erase` reports whether this function hid the row, and
    // `applyRowVisibility` (not `setRowVisible(true)`) recomputes from the stored INTENT.
    if (_frameHidden.erase(rowName))
        applyRowVisibility(rowName);
    printf("%s: setRowFrame %-40s -> %s%s\n", _cfg.tag.c_str(), rowName.c_str(), frame.c_str(),
           any ? note.c_str() : " (row has no sprite)");
    return any;
}

// GREY, not hidden: the client masks an unavailable tile (`setMask` 0x1f21004 = `setColor(100,100,100)`, `clearMask`
// 0x1f21070 white, switched by `setIcon` 0x21e71a0); `Sprite::setColor` reverts (`Color32` 3.x, `Color3B` 2.x).
bool UiScene::setPanelBar(const std::string& panelRow, const std::string& gaugeRow, float fraction)
{
    const auto pit = _panelBars.find(panelRow);
    if (pit == _panelBars.end())
    {
        printf("%s: setPanelBar('%s','%s') -- panel not built\n", _cfg.tag.c_str(), panelRow.c_str(), gaugeRow.c_str());
        return false;
    }
    const auto bit = pit->second.find(gaugeRow);
    if (bit == pit->second.end() || bit->second == nullptr)
    {
        printf("%s: setPanelBar('%s','%s') -- the panel has no runtime bar on that row\n", _cfg.tag.c_str(),
               panelRow.c_str(), gaugeRow.c_str());
        return false;
    }
    // The builder's own clamp, and the same field: the bar sprite is anchored at its left edge and scaled on X.
    const float f = fraction < 0.0f ? 0.0f : (fraction > 1.0f ? 1.0f : fraction);
    bit->second->setScaleX(f);
    // Print what was touched, so a run's log is evidence about the BUILT node rather than about this call.
    printf("%s: setPanelBar %s.%s -> scaleX %.3f\n", _cfg.tag.c_str(), panelRow.c_str(), gaugeRow.c_str(), f);
    return true;
}

bool UiScene::setPanelActed(const std::string& panelRow, bool acted)
{
    const auto pit = _panelMasks.find(panelRow);
    if (pit == _panelMasks.end() || pit->second == nullptr)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("%s: setPanelActed('%s') -- panel not built (or its dim overlay did not resolve)",
                             _cfg.tag.c_str(), panelRow.c_str()),
                   {{"logical", panelRow}, {"kind", "csv_row"}});
        return false;
    }
    if (pit->second->isVisible() == acted)
        return true;  // no change: the client's `updateUnitPanel` only touches the five members on a change
    pit->second->setVisible(acted);
    printf("%s: setPanelActed %s -> %s (battle_unit_off overlay)\n", _cfg.tag.c_str(), panelRow.c_str(),
           acted ? "ON" : "off");
    return true;
}

bool UiScene::setPanelText(const std::string& panelRow, const std::string& rowName, const std::string& text)
{
    const auto pit = _panelTexts.find(panelRow);
    if (pit == _panelTexts.end())
    {
        printf("%s: setPanelText('%s','%s') -- panel not built\n", _cfg.tag.c_str(), panelRow.c_str(), rowName.c_str());
        return false;
    }
    const auto tit = pit->second.find(rowName);
    if (tit == pit->second.end() || tit->second == nullptr)
    {
        printf("%s: setPanelText('%s','%s') -- the panel has no label on that row\n", _cfg.tag.c_str(),
               panelRow.c_str(), rowName.c_str());
        return false;
    }
    if (auto* bmp = dynamic_cast<BitmapNumber*>(tit->second))
    {
        bmp->setString(text);  // the client's own `BitmapLabelEx::setString`, on a bitmap label
        printf("%s: setPanelText %s.%s = '%s' (bitmap)\n", _cfg.tag.c_str(), panelRow.c_str(), rowName.c_str(),
               text.c_str());
        return true;
    }
    auto* lbl = dynamic_cast<ax::Label*>(tit->second);
    if (lbl == nullptr)
    {
        printf("%s: setPanelText %s.%s -- not a label\n", _cfg.tag.c_str(), panelRow.c_str(), rowName.c_str());
        return false;
    }
    lbl->setString(text);  // the client's own `BitmapLabelEx::setString`, on a built label
    printf("%s: setPanelText %s.%s = '%s'\n", _cfg.tag.c_str(), panelRow.c_str(), rowName.c_str(),
           std::string(lbl->getString()).c_str());
    return true;
}

void UiScene::setRowTint(const std::string& rowName, int r, int g, int b)
{
    const auto it = _byName.find(rowName);
    if (it == _byName.end())
    {
        printf("%s: setRowTint('%s') - row not built\n", _cfg.tag.c_str(), rowName.c_str());
        return;
    }
    int painted = 0;
    for (auto* n : it->second)
        if (auto* bmp = dynamic_cast<BitmapNumber*>(n))
        {
            bmp->setTint(static_cast<unsigned char>(r), static_cast<unsigned char>(g), static_cast<unsigned char>(b));
            ++painted;
        }
        else if (auto* s = dynamic_cast<Sprite*>(n))
        {
#if AX_PROBE_LINE == 3
            s->setColor(Color32(static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b)));
#else
            s->setColor(Color3B(static_cast<GLubyte>(r), static_cast<GLubyte>(g), static_cast<GLubyte>(b)));
#endif
            ++painted;
        }
    printf("%s: setRowTint %-44s -> %d,%d,%d (%d sprite(s))\n", _cfg.tag.c_str(), rowName.c_str(), r, g, b, painted);
}

bool UiScene::bumpRow(const std::string& rowName)
{
    const auto it = _byName.find(rowName);
    if (it == _byName.end())
        return false;
    bool any = false;
    for (auto* n : it->second)
        if (auto* bmp = dynamic_cast<BitmapNumber*>(n))
        {
            bmp->bump();  // `setFinishLabelAction` 0x19f9e04 through the label's own digits
            any = true;
        }
        else if (auto* l = dynamic_cast<Label*>(n))  // a TTF row bumps as ONE piece: no per-digit layout to spread
        {
            l->runAction(
                ax::Sequence::create(ax::ScaleBy::create(0.2f, 1.5f), ax::ScaleBy::create(0.2f, 0.66f), nullptr));
            any = true;
        }
    return any;
}

void UiScene::setControllerPage(const std::string& controller, const std::string& page)
{
    // An unknown controller or page is REPORTED and ignored, never guessed: a typo that silently fell
    // through to the default page would look exactly like a gate that ran and decided "off".
    const StateAxis* axis = nullptr;
    for (const auto& c : _cfg.state.controllers)
        if (c.name == controller)
        {
            axis = &c;
            break;
        }
    if (!axis)
    {
        printf("%s: setControllerPage('%s', '%s') - no such controller\n", _cfg.tag.c_str(), controller.c_str(),
               page.c_str());
        return;
    }
    if (std::find(axis->pages.begin(), axis->pages.end(), page) == axis->pages.end())
    {
        printf("%s: setControllerPage('%s', '%s') - no such page (have:", _cfg.tag.c_str(), controller.c_str(),
               page.c_str());
        for (const auto& p : axis->pages)
            printf(" %s", p.c_str());
        printf(")\n");
        return;
    }
    const bool changed          = _controllerPage[controller] != page;
    _controllerPage[controller] = page;
    // Apply this controller's gears on the first application too: that is what puts a gear's BASE value
    // on the row, so skipping it would leave a bound row exactly as the CSV built it.
    int applied = 0;
    for (const auto& g : _cfg.state.gears)
        if (g.controller == controller)
        {
            applyGear(g);
            ++applied;
        }
    printf("%s: controller %-22s page=%-14s gears=%d%s\n", _cfg.tag.c_str(), controller.c_str(), page.c_str(), applied,
           changed ? "" : " (unchanged page, re-applied)");
}

std::string UiScene::controllerPage(const std::string& controller) const
{
    const auto it = _controllerPage.find(controller);
    return it == _controllerPage.end() ? std::string() : it->second;
}

// Every node a row built must agree, so "visible" is the FIRST one -- and a row that was never built
// reads as visible, because that is the absent-evidence answer and a check must not pass on a missing row.
bool UiScene::rowVisible(const std::string& rowName) const
{
    const auto it = _byName.find(rowName);
    if (it == _byName.end())
        return true;
    for (auto* n : it->second)
        if (n)
            return n->isVisible();
    return true;
}

bool UiScene::rowTakesTouch(const std::string& rowName) const
{
    return _rowHidden.count(rowName) == 0;
}

void UiScene::applyGear(const Gear& gear)
{
    const auto page = controllerPage(gear.controller);
    // The Gear shape: the page's override if it has one, else the base. That single line is why an
    // unbound row needs no entry and why a bound one needs only its differing pages.
    const GearValue* v = &gear.base;
    const auto p       = gear.pages.find(page);
    if (p != gear.pages.end() && p->second.has_value())
        v = &*p->second;
    switch (gear.property)
    {
    case GearProperty::Visible:
        setRowVisible(gear.row, v->visible);
        break;
    case GearProperty::Frame:
        setRowFrame(gear.row, v->text);
        break;
    case GearProperty::Text:
        setRowText(gear.row, v->text);
        break;
    case GearProperty::Fill:
        setRowFill(gear.row, v->fill);
        break;
    case GearProperty::Tint:
        setRowTint(gear.row, v->r, v->g, v->b);
        break;
    }
}

std::vector<std::string> UiScene::panelRows() const
{
    std::vector<std::string> rows;
    const auto add = [&rows](const std::string& n) {
        if (!n.empty() && std::find(rows.begin(), rows.end(), n) == rows.end())
            rows.push_back(n);
    };
    for (const auto& g : _cfg.panels)
    {
        for (const auto& m : g.members)
            add(m.panelRow);
        for (const auto& t : g.templateRows)
            add(t);
        add(g.iconRow);
        add(g.nameRow);
    }
    return rows;
}

void UiScene::moveRows(const std::vector<std::string>& names, float dx, float seconds)
{
    int moved = 0;
    for (const auto& n : names)
    {
        auto it = _byName.find(n);
        if (it == _byName.end())
            continue;
        for (auto* node : it->second)
        {
            if (node == nullptr)
                continue;
            node->stopAllActions();  // a re-entry mid-move must not stack two deltas
            node->runAction(ax::MoveBy::create(seconds, ax::Vec2(dx, 0.0f)));
            ++moved;
        }
    }
    printf("%s: moveRows %zu name(s) -> %d node(s) by %+.0f px in %.2f s\n", _cfg.tag.c_str(), names.size(), moved, dx,
           seconds);
    fflush(stdout);
}

void UiScene::setRowVisible(const std::string& rowName, bool visible)
{
    const auto it = _byName.find(rowName);
    if (it == _byName.end())
    {
        // A row the CONFIG removed at load is expected to be absent: every page of the M2 axis still has a
        // gear for it, and "row not built" for a row that is deliberately never built is not a finding.
        if (_loadHidden.count(rowName))
            return;
        // Report rather than skip: the usual causes are a row in `cfg.hidden` (never built) or an isolated run
        // (`cfg.onlyCsv`/`cfg.onlyRow`), which would otherwise look like a state machine that ran.
        printf("%s: setRowVisible('%s', %d) - row not built%s\n", _cfg.tag.c_str(), rowName.c_str(), (int)visible,
               !_cfg.onlyRow.empty()   ? " (row-isolated run)"
               : !_cfg.onlyCsv.empty() ? " (part-isolated run)"
                                       : "");
        return;
    }
    // Recording the ASK and recomputing the APPLIED value is this setter's whole job (a Frame gear used to undo a
    // Visible one); the row's nodes belong to `applyRowVisibility`, and an ask for an unbuilt row is dropped.
    _rowVisIntent[rowName] = visible;
    // Showing a row early must also clear its deferred flag, or `handleTouchAt` keeps skipping it as "not built" --
    // keyed on the ASK, not the applied result (`_deferredPending`, not `_rowHidden`).
    if (visible)
        _deferredPending.erase(rowName);
    applyRowVisibility(rowName);
}

// The single writer of a row's visible state. Two inputs, neither of which may touch a node itself:
// the Visibility gear's ask, and whether a Frame gear has handed the row any art at all.
void UiScene::applyRowVisibility(const std::string& rowName)
{
    const auto it = _byName.find(rowName);
    if (it == _byName.end())
        return;
    // Absent intent = visible, which is how a row the loader built from the CSV behaves until something says
    // otherwise. `_frameHidden` is the AND partner: a row with no art assigned draws nothing either way.
    const auto intent  = _rowVisIntent.find(rowName);
    const bool visible = (intent == _rowVisIntent.end() || intent->second) && !_frameHidden.count(rowName);
    for (auto* n : it->second)
        if (n)
            n->setVisible(visible);
    // A label's SHADOW copy (`hasShadow`) and button GLOW (`textGlowRows`) are SIBLINGS `<row>#shadow` /
    // `<row>#glow`, never through `registerNode`, so toggle both with the row.
    for (auto* n : it->second)
        if (n && n->getParent())
        {
            if (Node* sh = n->getParent()->getChildByName(rowName + "#shadow"))
                sh->setVisible(visible);
            if (Node* gl = n->getParent()->getChildByName(rowName + "#glow"))
                gl->setVisible(visible);
        }
    // A hidden control must stop taking touches, or a gate leaves it clickable -- a FLAG, not an edit to `_hit`: an
    // `onActivate` handler hides rows inside the walk's iteration, and erasing invalidates it.
    if (visible)
        _rowHidden.erase(rowName);
    else
        _rowHidden.insert(rowName);
}

// The GRAPHIC half of a press (button frame / press sprite), split out because the trigger fires on RELEASE and the
// CANCEL path must restore a held control without firing -- both need the graphics without the fire.
bool UiScene::setPressGraphic(const std::string& rowName, bool down)
{
    // Generic press sprite first: `<X>_touch_effect` shows while `<X>` is held (bound in `registerNode`).
    auto ps          = _pressSprites.find(rowName);
    bool isPressable = ps != _pressSprites.end();
    if (isPressable && ps->second)
        ps->second->setVisible(down);

    auto it       = _buttons.find(rowName);
    bool isButton = it != _buttons.end() && it->second.sprite;
    if (isButton)
    {
        isPressable          = true;
        const std::string& f = down ? it->second.pressed : it->second.normal;
        if (!f.empty())
            if (auto sf = SpriteFrameCache::getInstance()->getSpriteFrameByName(f))
                it->second.sprite->setSpriteFrame(sf);
    }
    if (!isPressable)
        return false;  // neither a configured button nor a press sprite: nothing to do
    printf("%s: %s %s\n", _cfg.tag.c_str(), rowName.c_str(),
           down ? (isButton ? "pressed (hold graphic)" : "pressed (press sprite shown)")
                : (isButton ? "released (graphic restored)" : "released (press sprite hidden)"));
    fflush(stdout);
    return true;
}

void UiScene::playButtonSe(const std::string& rowName) const
{
    const auto it          = _rowSe.find(rowName);
    const std::string& cue = it != _rowSe.end() ? it->second : _buttonSe;
    if (cue.empty())
        return;
    const std::string chain =
        "row '" + rowName + "' -> GameScene::playOkSe(bool) 0x1e7c5c8 -> System cue 0 (ok) / 1 (back)";
    playRecoveredSe("button", cue.c_str(), chain.c_str());
}

void UiScene::press(const std::string& rowName, bool down)
{
    if (!setPressGraphic(rowName, down))
        return;
    if (down)
    {
        // No SE here: `GameScene::buttonTouchBegan` 0x1e878e8 makes no sound call, and `buttonTouchEnded`
        // 0x1e87c80 plays it only after the UP is still inside the button.
        _pressedButton = rowName;
        return;
    }
    // Release = the trigger. The screen owner decides what the row does; this is where the host stands
    // in for the client's `TitleScene::touchEnded` tag dispatch.
    _pressedButton.clear();
    if (_cfg.onActivate)
        _cfg.onActivate(rowName);
}

// The UP phase is where a function fires: down selected (graphics/hold), up releases and dispatches; the listener and
// `PROBE_TOUCH` both funnel through here, so exactly ONE trigger site (`cancelTouch` for a swipe).
void UiScene::releaseTouch()
{
    if (!_pressedAction.empty())
    {
        const std::string row = _pressedAction;
        _pressedAction.clear();
        printf("%s_CLICK: %s -> trigger on release\n", _cfg.tag.c_str(), row.c_str());
        fflush(stdout);
        activate(row);  // touch box / checkbox / buy / close -- the screen owner's handler runs from here
        return;
    }
    if (!_pressedButton.empty())
    {
        const std::string b = _pressedButton;
        press(b, false);  // restores the graphic AND fires (see `press`)
    }
}

// A release that must NOT fire (the pointer left the window / a future swipe crossed its threshold): restore
// the graphics and drop the held state.
void UiScene::cancelTouch()
{
    if (!_pressedAction.empty())
    {
        printf("%s: %s cancelled (no trigger)\n", _cfg.tag.c_str(), _pressedAction.c_str());
        fflush(stdout);
        _pressedAction.clear();
    }
    if (!_pressedButton.empty())
    {
        setPressGraphic(_pressedButton, false);
        _pressedButton.clear();
    }
}

// The MOVE phase: a held control the pointer LEFT is cancelled (graphic restored, nothing fired -- the
// slide-off, half a swipe: `InterfaceLayer` 0x1f16828, `onTouchesMoved` 0x1f17688), and travel accrues for UP.
void UiScene::handlePointerMove(layout::LayoutPoint p)
{
    if (!_downActive)
        return;  // a move with no press of ours (another screen's touch, or this press already cancelled)
    const ax::Vec2 scene = layout::toScenePoint(p, frame());
    if (_cfg.onPointer)
        (void)_cfg.onPointer(PointerPhase::Move, scene.x, scene.y);
    const float dx     = p.x - _downPoint.x;
    const float dy     = p.y - _downPoint.y;
    const float travel = std::sqrt(dx * dx + dy * dy);
    const bool grew    = travel > _downMaxTravel + 8.0f;
    _downMaxTravel     = std::max(_downMaxTravel, travel);
    if (grew)
    {
        printf("%s_POINTER: move local=(%.0f,%.0f) travel=%.1f\n", _cfg.tag.c_str(), scene.x, scene.y, _downMaxTravel);
        fflush(stdout);
    }
    if (!_pressedButton.empty() || !_pressedAction.empty())
    {
        // The held row's box (`_heldRect`) came from the walk that took it -- csv rect, section-translated rect or a
        // code-registered `addTouchTarget`; leaving it is the slide-off, so no trigger.
        const std::string held = !_pressedButton.empty() ? _pressedButton : _pressedAction;
        // `InterfaceLayer`'s own `TAP_DISTANCE` is 10.0 design px (`.rodata` 0x2f6cb70, `onTouchesMoved` 0x1f17688:
        // `fmov s9, #10.0`), so past that a touch is a drag and a wide row must not fire on a swipe.
        constexpr float kTapDistance = 10.0f;  // `InterfaceLayer::TAP_DISTANCE`
        if (_downMaxTravel > kTapDistance)
        {
            printf("%s: %s dragged %.0f px (> the client's %.0f px tap distance) -> cancelled (no trigger)\n",
                   _cfg.tag.c_str(), held.c_str(), _downMaxTravel, kTapDistance);
            fflush(stdout);
            cancelTouch();
            return;
        }
        if (!_heldRect.contains(p))
        {
            printf("%s: %s slid off -> cancelled (no trigger)\n", _cfg.tag.c_str(), held.c_str());
            fflush(stdout);
            cancelTouch();
        }
    }
}

// The end of a press -- ONE home for the decision the listener and `PROBE_SWIPE` both need: fire the held control (a
// tap) or leave it cancelled; `_downMaxTravel` and the elapsed ms are carried for those thresholds.
void UiScene::handlePointerUp(layout::LayoutPoint p, float elapsedMs)
{
    if (!_downActive)
        return;  // an up with no down of ours: the press was cancelled, or the down was not a hit
    const ax::Vec2 scene = layout::toScenePoint(p, frame());
    if (_cfg.onPointer)
        (void)_cfg.onPointer(PointerPhase::Up, scene.x, scene.y);
    _downActive        = false;
    const float dx     = p.x - _downPoint.x;
    const float dy     = p.y - _downPoint.y;
    _downMaxTravel     = std::max(_downMaxTravel, std::sqrt(dx * dx + dy * dy));
    const float heldMs = elapsedMs >= 0.0f ? elapsedMs : (float)(nowMs() - _downTimeMs);
    (void)heldMs;  // the gesture classifier's input; consumed once the client's thresholds are in
    // The client re-tests the box at UP (`buttonTouchEnded` 0x1e87c80) and splits tap from drag at >10.0 design px of
    // travel from the DOWN point (`InterfaceLayer::onTouchesMoved`, `fmov s9, #10.0`). Outside, or dragged: no trigger.
    const bool inside = _heldRect.w > 0.0f && _heldRect.h > 0.0f && _heldRect.contains(p);
    if (!inside || _downMaxTravel > 10.0f)
    {
        printf("%s_POINTER: up OUTSIDE/DRAGGED (inside=%d travel=%.1f) -> cancel, no trigger\n", _cfg.tag.c_str(),
               inside ? 1 : 0, _downMaxTravel);
        cancelTouch();
        return;
    }
    playButtonSe(_pressedButton);
    releaseTouch();  // the ONE trigger site (a no-op when the move already cancelled the press)
}

// The "there is something to fire here" predicate -- the mirror of `activate()`'s cases, split out so
// the DOWN walk can hold a row without firing it.
bool UiScene::activatable(const std::string& nodeName) const
{
    return _buttons.count(nodeName) != 0 || _pressSprites.count(nodeName) != 0 || nodeName == "checkbox_off" ||
           nodeName == "button_eb1" || nodeName == "btn_close" || _touchBoxes.count(nodeName) != 0;
}

// The touch walk (LAYOUT space, shared by the listener and `PROBE_TOUCH`) runs in reverse; a rect is NOT a control --
// `Label_info` (355,912,100,32) sits inside `btn_info` (345,896,120,64) -- so only a CONSUMER swallows.
std::string UiScene::handleTouchAt(layout::LayoutPoint p)
{
    if (!_inputEnabled)
        return std::string();  // a screen above this one owns the input
    // The DOWN bookkeeping the gesture layer reads, recorded for EVERY press, hit or not: a swipe starting on the empty
    // field or a panel is still a swipe (`InterfaceLayer` is scene-wide, not per-control).
    _downActive    = true;
    _downPoint     = p;
    _downMaxTravel = 0.0f;
    _downTimeMs    = nowMs();
    _heldRect      = layout::LayoutRect{};
    // The raw stream, before the walk: a screen rule (the battle's unit flick) must see the down even when a control
    // consumes it -- an unclaimed down never gets its up, and a unit sprite is not a row.
    const ax::Vec2 scene = layout::toScenePoint(p, frame());  // world-rule bridge: back to y-up here
    _ruleClaimed         = _cfg.onPointer ? _cfg.onPointer(PointerPhase::Down, scene.x, scene.y) : false;
    for (auto it = _hit.rbegin(); it != _hit.rend(); ++it)
    {
        if (!it->second.contains(p))
            continue;
        // A deferred row does not exist yet in the client's graph, so it must not take a touch either.
        if (_deferredPending.count(it->first))
            continue;
        // Nor must a row a screen has hidden (a gate that hides a row also removes its touch box).
        if (_rowHidden.count(it->first))
            continue;
        // Take a COPY of the name: the held state survives this call, and later screen code is free to change
        // the configuration the walk is reading.
        const std::string rowName = it->first;
        if (_buttons.count(rowName) || _pressSprites.count(rowName))
        {
            press(rowName, true);  // SELECTION animation only -- the trigger fires on release (`releaseTouch`)
            _heldRect = it->second;
            return rowName;
        }
        if (activatable(rowName))
        {
            // A control with no press graphic (a touch box) or a built-in special is dispatched from `touchEnded`: hold
            // it here and `releaseTouch` fires it -- nothing is `_CLICK` yet.
            _pressedAction = rowName;
            _heldRect      = it->second;
            printf("%s: %-44s held (no press graphic) -> trigger on release\n", _cfg.tag.c_str(), rowName.c_str());
            fflush(stdout);
            return rowName;
        }
        // inert row: the rect is not a control, so the walk keeps looking underneath.
    }
    if (_ruleClaimed && !_cfg.pointerRuleLabel.empty())
        return _cfg.pointerRuleLabel;
    return std::string();
}

void UiScene::revealDeferred()
{
    if (_deferredPending.empty())
        return;
    const std::size_t rows  = _deferredPending.size();
    const std::size_t nodes = _deferredNodes.size();
    // Writing `_deferredNodes` directly made this a SECOND node-visibility writer beside `applyRowVisibility` -- a
    // gear-hidden row re-shown but out of the walk (drawn, inert); one writer now, `_deferredNodes` the count.
    const std::vector<std::string> pending(_deferredPending.begin(), _deferredPending.end());
    _deferredPending.clear();
    for (const auto& row : pending)
        applyRowVisibility(row);
    printf("%s: revealDeferred - %zu row(s) / %zu node(s) (the client's setLayout gate)\n", _cfg.tag.c_str(), rows,
           nodes);
    _deferredNodes.clear();
}

UiScene* UiScene::create()
{
    auto* p = new (std::nothrow) UiScene();
    if (p && p->init())
    {
        p->autorelease();
        return p;
    }
    delete p;
    return nullptr;
}

UiLayoutConfig UiScene::defaultConfig()
{
    return earlyBirdConfig();
}

UiScene* UiScene::create(const UiLayoutConfig& config)
{
    auto* p = new (std::nothrow) UiScene();
    if (p)
    {
        p->_cfg = config;
        if (p->init())
        {
            p->autorelease();
            return p;
        }
    }
    delete p;
    return nullptr;
}
