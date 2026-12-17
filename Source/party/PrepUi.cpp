#include "party/PrepUi.h"
#include "core/Log.h"
#include "core/UiPlacement.h"  // layout:: value types + placeNodeAnchor (the single y-flip boundary)

#include "res/ResourceProvider.h"

#include <algorithm>
#include <cstdio>
#include <vector>

namespace prep
{
// The LIVE tier, not the APK's bundled copy: the two differ (`mission_start_option_btn` y=172 vs 114,
// the slot buttons 150 vs 110, `unit_offset` 301 vs 291), and the client resolves the versioned resource.
const std::string& missionLayoutDir()
{
    static const std::string dir =
        res::dir("cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/layout/mission") + "/";
    return dir;
}

const std::string& reinforcementLayoutDir()
{
    static const std::string dir =
        res::dir("cpk_extract/common_lang/resources/Ver273_resources_common/layout/reinforcement") + "/";
    return dir;
}

namespace
{
const std::string& unitArt()
{
    static const std::string dir = res::dir("cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/unit") + "/";
    return dir;
}
const std::string& questArt()
{
    static const std::string dir = res::dir("cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/quest") + "/";
    return dir;
}
const std::string& questBase()
{
    static const std::string dir =
        res::dir("cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/image/ui/quest") + "/";
    return dir;
}
const std::string& beastArt()
{
    static const std::string dir = res::dir("cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/beast") + "/";
    return dir;
}
const std::string& friendArt()
{
    static const std::string dir = res::dir("cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/friend") + "/";
    return dir;
}
const std::string& dictArt()
{
    static const std::string dir =
        res::dir("cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/dictionary") + "/";
    return dir;
}
const std::string& commonApk()
{
    static const std::string dir = res::dir("cpk_extract/apk/common/image/ui/common") + "/";
    return dir;
}
const std::string& commonEn()
{
    static const std::string dir =
        res::dir("cpk_extract/en/resources/Ver112_resources_pretutorial/image/ui/common") + "/";
    return dir;
}
const std::string& unitPlain()
{
    static const std::string dir =
        res::dir("cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/image/ui/unit") + "/";
    return dir;
}
// The party plate's art is in a different UI pack and has no plist, so `unitPlain()` never carried it.
const std::string& unitPartyBg()
{
    static const std::string dir =
        res::dir("cpk_extract/common_lang/resources/Ver135_resources_common_tutorial/image/ui/unit") + "/";
    return dir;
}

// (directory, plist stem). The texture sits beside the plist under the same stem; `add` checks both.
const std::vector<std::pair<std::string, const char*>>& atlasTable()
{
    static const std::vector<std::pair<std::string, const char*>> table = {
        {unitArt(), "unit_ext2.plist"},     // unit_charastand_small, unit_partyname_edit1
        {unitArt(), "unit_ext3.plist"},     // the party strip's plates, badges, the rarity/favourite marks
        {unitArt(), "unit3.plist"},         // unit_label_ls
        {questArt(), "quest2.plist"},       // the five companion tabs
        {questArt(), "quest_ext3.plist"},   // quest_cost_bg, largebutton_label_departure
        {questBase(), "quest.plist"},       // quest frames the mission list already uses
        {questBase(), "quest_ext2.plist"},  // fellow_item_bg (the friend + item panels)
        {beastArt(), "summon_ext3.plist"},  // summon_frame, summon_nothing
        {friendArt(), "friend.plist"},      // visioncard_nothing
        {dictArt(), "dictionary.plist"},    // dic_no_big (the slot number badge)
        {commonApk(), "common.plist"},
        {commonEn(), "common.plist"},
        {commonEn(), "common_ext2.plist"},       // rank, nameplate_item (the EN overlay leads)
        {unitPlain(), "unit_charastand.plist"},  // the rarity pedestals (`setThumUnitStand`)
    };
    return table;
}
}  // namespace

void loadPrepAssets()
{
    static bool done = false;
    if (done)
        return;
    done         = true;
    auto* frames = ax::SpriteFrameCache::getInstance();
    auto* files  = ax::FileUtils::getInstance();
    files->addSearchPath(unitPartyBg());
    files->addSearchPath(unitPlain());
    int loaded = 0;
    for (const auto& [dir, plist] : atlasTable())
    {
        const std::string p = std::string(dir) + plist;
        if (!files->isFileExist(p))
        {
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("PREP: atlas MISSING %s", p.c_str()), {{"logical", p}, {"kind", "atlas"}});
            continue;
        }
        const std::string texture = p.substr(0, p.size() - 6) + ".png";
        // Axmol's cache is FIRST-wins (`_spriteFrames.insert`), so a JP frame an earlier screen registered
        // would keep its name; the EN overlay is the WW client's art, so drop its twin names first.
        if (dir == commonEn())
            frames->removeSpriteFramesFromFileContent(files->getStringFromFile(p));
        frames->addSpriteFramesWithFile(p, texture);
        ++loaded;
    }
    // `unit_partybg_summon.png` ships as a plain 16x320 strip with no plist, so the layout's nine-slice row would
    // name a frame that does not exist. Register it as one, at its own size, so the row can stay data.
    const std::string strip = unitPartyBg() + "unit_partybg_summon.png";
    if (frames->getSpriteFrameByName("unit_partybg_summon.png") == nullptr)
        if (auto* tex = ax::Director::getInstance()->getTextureCache()->addImage(strip))
        {
            const ax::Size size = tex->getContentSize();
            frames->addSpriteFrame(
                ax::SpriteFrame::createWithTexture(tex, ax::Rect(0.0f, 0.0f, size.width, size.height)),
                "unit_partybg_summon.png");
        }
    printf("PREP: %d atlas(es) loaded, search path %s\n", loaded, unitPlain().c_str());
}

bool buildDeckPager(UiScene* page, int activeMark)
{
    if (page == nullptr)
        return false;
    const auto org = page->rowOrigin("mission_start_pos_mark_off");
    const auto sz  = page->rowExplicitSize("mission_start_pos_mark_off");
    if (!org.has_value() || !sz.has_value())
        return false;
    constexpr int kDecks        = 5;
    const layout::LayoutFrame f = page->frame();
    // `getMarkPosition(i, n)`: x = row.x + (row.w - n*20)/2 + i*18, n = 5 marks; `setScrlList` computes
    // n = maxDeck/2 = 5 for maxDeck >= 6, and the host models 5 decks.
    const float x0 = org->x + (sz->w - static_cast<float>(kDecks) * 20.0f) * 0.5f;
    // Client's y = getY() - 3 (TOP-LEFT, top-down): the mark's TOP edge sits 3 px above the row's top; the
    // 20x20 frame makes that the same pixels as the old bottom-edge pin 3 px above the row's bottom.
    const float markTopY = org->y - 3.0f;
    const int on         = std::clamp(activeMark, 0, kDecks - 1);
    for (int i = 0; i < kDecks; ++i)
        if (auto* off = ax::Sprite::createWithSpriteFrameName("positionmark_off.png"))
        {
            layout::placeNodeAnchor(off, f, {x0 + static_cast<float>(i) * 18.0f, markTopY}, {0.0f, 1.0f});
            page->addChild(off, 1);
        }
        else
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("PREP: positionmark_off.png UNRESOLVED - the deck pager's OFF marks draw blank"),
                       {{"logical", "positionmark_off.png"}, {"kind", "sprite_frame"}});
    if (auto* onMark = ax::Sprite::createWithSpriteFrameName("positionmark_on.png"))
    {
        layout::placeNodeAnchor(onMark, f, {x0 + static_cast<float>(on) * 18.0f, markTopY}, {0.0f, 1.0f});
        page->addChild(onMark, 2);
    }
    else
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("PREP: positionmark_on.png UNRESOLVED - the deck pager's ON mark draws blank"),
                   {{"logical", "positionmark_on.png"}, {"kind", "sprite_frame"}});
    // Arrow glyph centers 439/611 derived statically from createPartyPagingSprites 0x26cab74 fillRect + parade rows
    // (right 600+11, left 450-11); runtime gated on maxDeck > 5 (host models 5), so alignment is observational.
    const float arrowY = org->y + 2.0f;  // old y-up `rowBottom - 2`: 2 px below the row's TOP edge
    for (const float arrowX : {439.0f, 611.0f})
        if (auto* arrow = ax::Sprite::createWithSpriteFrameName("quest_ev_arrow1.png"))
        {
            layout::placeNodeAnchor(arrow, f, {arrowX, arrowY}, {0.5f, 0.5f});
            arrow->setScaleX(arrowX < 500.0f ? -1.0f : 1.0f);
            page->addChild(arrow, 1);
        }
        else
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("PREP: quest_ev_arrow1.png UNRESOLVED - the deck pager's arrows draw blank"),
                       {{"logical", "quest_ev_arrow1.png"}, {"kind", "sprite_frame"}});
    // The CSV's own two mark rows sit on top of the set, so they are hidden once their rect has been read.
    page->setRowVisible("mission_start_pos_mark_off", false);
    page->setRowVisible("mission_start_pos_mark_on", false);
    // Both arrow rows come from `layout_mission_start_party.csv`, so both screens calling this helper carry them.
    const char* arrowRows[] = {"mission_start_arrow_l", "mission_start_arrow_r"};
    // `UnitPartyCommon::setScrlArrow` 0x26ca9f0: each sprite gets `GameUtils::createFlashingAnime(0)`
    // 0x19f6f9c -> 0x19f6fbc = RepeatForever{DelayTime(1.0), FadeOut(0.6), FadeIn(0.3)}, same phase L+R.
    for (const char* arrowRow : arrowRows)
        if (ax::Node* arrow = page->firstNode(arrowRow))
            arrow->runAction(ax::RepeatForever::create(ax::Sequence::create(
                ax::DelayTime::create(1.0f), ax::FadeOut::create(0.6f), ax::FadeIn::create(0.3f), nullptr)));
    return true;
}

}  // namespace prep
