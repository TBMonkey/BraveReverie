// UnitBondsLearnPlate -- the learned-ability chip (`BondsLearnAbilityObj` 0x2388fa0) as a unit widget.
#include "unit/UnitBondsLearnPlate.h"

#include <cstdio>
#include <string>

#include "ClientText.h"
#include "core/Log.h"
#include "HostData.h"  // uiTextOr, resolveItemFile
#include "UiScene.h"
#include "res/ResourceProvider.h"

UiScene* UnitBondsLearnPlate::create(const LearnedAbility& learned, const ax::Vec2& origin)
{
    const std::string layout = res::path(
        "cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/layout/unit/"
        "layout_unit_bonds_master.csv");
    UiLayoutConfig cfg;
    cfg.tag         = "UNIT_BONDS_LEARN";
    cfg.fontPath    = ClientText::defaultFontPath();
    cfg.designH     = kDesignH;
    cfg.csvs        = {layout};
    cfg.interactive = false;
    // §20: the client builds these two via `createStringLabelList` -- `asked − 5` (20 draws 15). Without
    // the list-path flag the host draws the CSV size verbatim and the glyph boxes sit a few px low.
    cfg.listPathRows = {"unit_bonds_master_reward_label", "unit_bonds_master_item_name"};
    cfg.assetDirs    = {
        res::dir("cpk_extract/en/resources/Ver162_resources_tutorial/image/ui/quest") + "/",
        res::dir("cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/image/ui/unit") + "/",
        // `item_frame.plist` lives in the ITEM dir; without it the other three constructors cannot resolve it.
        res::dir("cpk_extract/common_lang/resources/Ver172_resources_common_tutorial/image/ui/item") + "/"};
    // FIRST-WINS frame cache: a result-page consumer has already registered these names; the same frames win.
    cfg.atlases = {{"quest.plist", "quest.png"},
                   {"unit_full.plist", "unit_full.png"},
                   {"quest_full.plist", "quest_full.png"},
                   {"item_frame.plist", "item_frame.png"}};
    auto* chip  = UiScene::create(cfg);
    if (chip == nullptr)
    {
        logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                   logx::fmt("UNITPLATE: layout unresolved ('%s')", layout.c_str()),
                   {{"logical", layout}, {"kind", "file"}});
        return nullptr;
    }
    chip->setPosition(origin);

    if (ax::Rect bg; chip->layoutRect("unit_bonds_master_bg", bg))
    {
        if (auto* plate = ax::Sprite::createWithSpriteFrameName("result_bondsmaster_itembg.png"))
        {
            plate->setAnchorPoint({0.0f, 0.0f});
            plate->setPosition({bg.origin.x, bg.origin.y});
            const ax::Size n = plate->getContentSize();
            if (n.width > 0 && n.height > 0)
                plate->setScale(bg.size.width / n.width, bg.size.height / n.height);
            chip->addChild(plate, -1);
            std::printf("UNITPLATE: plate 'result_bondsmaster_itembg.png' %.0fx%.0f at (%.0f,%.0f)\n", n.width,
                        n.height, bg.origin.x, bg.origin.y);
        }
        else
        {
            auto* fallback = ax::LayerColor::create(ax::Color32(12, 18, 34, 230), bg.size.width, bg.size.height);
            fallback->setAnchorPoint({0.0f, 0.0f});
            fallback->setPosition({bg.origin.x, bg.origin.y});
            chip->addChild(fallback, -1);
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("UNITPLATE: plate STAND-IN (frame missing) at (%.0f,%.0f) %.0fx%.0f", bg.origin.x,
                                 bg.origin.y, bg.size.width, bg.size.height),
                       {{"logical", "result_bondsmaster_itembg.png"}, {"kind", "sprite_frame"}});
        }
    }
    chip->setRowText("unit_bonds_master_reward_label", learned.magic
                                                           ? uiTextOr("UNIT_BONDS_LEARN_MAGIC", "Magic learned")
                                                           : uiTextOr("UNIT_BONDS_LEARN_ABILITY", "Ability learned"));
    chip->setRowText("unit_bonds_master_item_name", learned.name);
    // The static `Color3B`s at 0x3aa706f / 0x3aa706c (initializer 0x16afd20): caption (255,165,0), name white.
    if (auto* label = dynamic_cast<ax::Label*>(chip->firstNode("unit_bonds_master_reward_label")))
        label->setColor(ax::Color32(255, 165, 0, 255));
    if (auto* name = dynamic_cast<ax::Label*>(chip->firstNode("unit_bonds_master_item_name")))
        name->setColor(ax::Color32(255, 255, 255, 255));
    if (ax::Rect iconRect; chip->layoutRect("unit_bonds_master_item_icon", iconRect))
    {
        // `setLayout` draws TWO sprites: the item frame (`getItemFrameImageName(0x16,0)` = `item_frame_4.png`),
        // then the skill's `F_ICON_MST` texture on top. The frame is not a fallback.
        if (auto* frame = ax::Sprite::createWithSpriteFrameName("item_frame_4.png"))
        {
            frame->setAnchorPoint({0.0f, 0.0f});
            frame->setPosition({iconRect.origin.x, iconRect.origin.y});
            const ax::Size n = frame->getContentSize();
            if (n.width > 0 && n.height > 0)
                frame->setScale(iconRect.size.width / n.width, iconRect.size.height / n.height);
            chip->addChild(frame, 2);
        }
        else
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       "UNITPLATE: icon frame 'item_frame_4.png' unresolved",
                       {{"logical", "item_frame_4.png"}, {"kind", "sprite_frame"}});
        ax::Sprite* icon = nullptr;
        if (!learned.iconFile.empty())
            icon = ax::Sprite::create(resolveItemFile(learned.iconFile));
        if (icon != nullptr)
        {
            icon->setAnchorPoint({0.0f, 0.0f});
            icon->setPosition({iconRect.origin.x, iconRect.origin.y});
            const ax::Size n = icon->getContentSize();
            if (n.width > 0 && n.height > 0)
                icon->setScale(iconRect.size.width / n.width, iconRect.size.height / n.height);
            chip->addChild(icon, 3);
        }
        else
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("UNITPLATE: icon '%s' unresolved", learned.iconFile.c_str()),
                       {{"logical", learned.iconFile}, {"kind", "icon"}});
    }
    return chip;
}
