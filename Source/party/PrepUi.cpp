#include "party/PrepUi.h"
#include "core/Log.h"

#include "res/ResourceProvider.h"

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

}  // namespace prep
