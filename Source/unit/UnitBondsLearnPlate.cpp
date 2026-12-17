// UnitBondsLearnPlate -- the learned-ability chip (`BondsLearnAbilityObj` 0x2388fa0) as a unit widget.
#include "unit/UnitBondsLearnPlate.h"

#include <cstdio>
#include <string>

#include "ClientText.h"
#include "core/Log.h"
#include "HostData.h"  // uiTextOr, resolveItemFile
#include "UiScene.h"
#include "res/ResourceProvider.h"

UiScene* UnitBondsLearnPlate::create(const LearnedAbility& learned,
                                     layout::LayoutPoint topLeft,
                                     layout::LayoutFrame parentFrame)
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
    // The client builds these two via `createStringLabelList` -- `asked − 5` (20 draws 15). Without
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
    // The chip node is a plain UiScene (anchor (0,0)): its TOP-LEFT at `topLeft` in the consumer's space means
    // its bottom-left sits one design height below -- the y-up conversion lives in UiPlacement.
    chip->setPosition(layout::toScenePoint({topLeft.x, topLeft.y + kDesignH}, parentFrame));

    if (const auto bg = chip->resolveRowRect("unit_bonds_master_bg", {0.0f, 0.0f}))
    {
        if (auto* plate = ax::Sprite::createWithSpriteFrameName("result_bondsmaster_itembg.png"))
        {
            layout::placeNode(plate, chip->frame(), bg->topLeft(), {bg->w, bg->h}, {0.0f, 0.0f});
            const ax::Size n = plate->getContentSize();
            if (n.width > 0 && n.height > 0)
                plate->setScale(bg->w / n.width, bg->h / n.height);
            chip->addChild(plate, -1);
            std::printf("UNITPLATE: plate 'result_bondsmaster_itembg.png' %.0fx%.0f at (%.0f,%.0f)\n", n.width,
                        n.height, bg->x, bg->y);
        }
        else
        {
            auto* fallback = ax::LayerColor::create(ax::Color32(12, 18, 34, 230), bg->w, bg->h);
            layout::placeNode(fallback, chip->frame(), bg->topLeft(), {bg->w, bg->h}, {0.0f, 0.0f});
            chip->addChild(fallback, -1);
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("UNITPLATE: plate STAND-IN (frame missing) at (%.0f,%.0f) %.0fx%.0f", bg->x, bg->y,
                                 bg->w, bg->h),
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
    if (const auto iconRect = chip->resolveRowRect("unit_bonds_master_item_icon", {0.0f, 0.0f}))
    {
        // `setLayout` draws TWO sprites: the item frame (`getItemFrameImageName(0x16,0)` = `item_frame_4.png`),
        // then the skill's `F_ICON_MST` texture on top. The frame is not a fallback.
        if (auto* frame = ax::Sprite::createWithSpriteFrameName("item_frame_4.png"))
        {
            layout::placeNode(frame, chip->frame(), iconRect->topLeft(), {iconRect->w, iconRect->h}, {0.0f, 0.0f});
            const ax::Size n = frame->getContentSize();
            if (n.width > 0 && n.height > 0)
                frame->setScale(iconRect->w / n.width, iconRect->h / n.height);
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
            layout::placeNode(icon, chip->frame(), iconRect->topLeft(), {iconRect->w, iconRect->h}, {0.0f, 0.0f});
            const ax::Size n = icon->getContentSize();
            if (n.width > 0 && n.height > 0)
                icon->setScale(iconRect->w / n.width, iconRect->h / n.height);
            chip->addChild(icon, 3);
        }
        else
            logx::emit(logx::Cat::Content, logx::Level::Error, "content.missing",
                       logx::fmt("UNITPLATE: icon '%s' unresolved", learned.iconFile.c_str()),
                       {{"logical", learned.iconFile}, {"kind", "icon"}});
    }
    return chip;
}
