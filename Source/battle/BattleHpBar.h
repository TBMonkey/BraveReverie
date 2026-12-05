#pragma once

#include "BitmapNumber.h"  // the host's `BitmapLabelEx` -- Axmol's FontFNT cannot load these .fnt files
#include "MainScene.h"     // the Axmol umbrella + the AX_PROBE_LINE selection (the project convention)

// BattleHpBar -- the enemy's HP bar: four atlas sprites, not a layout row (`createEnemyHpBar` `0x1b02284`).
// Own module (code-built; `battle_enemy_hp_gauge.png` is only the frame); rules per `battle_ui.md` §The enemy's HP bar;
// not modelled: the raid variant. Ours: the widget, the label's `Vec2::ANCHOR_MIDDLE` (0x39821f0) placement.
class BattleHpBar : public ax::Node
{
public:
    /**
     * Build the bar for the gauge row's resolved y-up rect. Returns nullptr when the battle atlas lacks
     * one of the four frames -- the caller reports, and no bar is drawn.
     */
    static BattleHpBar* create(const ax::Rect& gaugeRow);

    /**
     * The fill's fraction, `UnitHpBar::setPercent`'s argument. `animate` runs the white damage bar from
     * the PREVIOUS fraction down to this one (a drain only; a heal snaps).
     */
    void setPercent(float percent, bool animate = false);

    // The colour ramps follow the bar's CURRENT width (`UnitHpBar::update` reads it per frame), so the
    // fill's live scaleX drives them -- during a drain the green fades out as it shrinks.
    void update(float delta) override;

private:
    bool initWithRow(const ax::Rect& gaugeRow);

    ax::Sprite* _back           = nullptr;  // `battle_enemy_hp_bar3.png` -- the base layer
    ax::Sprite* _mid            = nullptr;  // `battle_enemy_hp_bar2.png`
    ax::Sprite* _fill           = nullptr;  // `battle_enemy_hp_bar1.png` -- the colored fill, the one that scales
    ax::Sprite* _damage         = nullptr;  // `battle_enemy_hp_damage.png` -- the trailing white bar
    BitmapNumber* _percentLabel = nullptr;  // the manager's `+0x700` label -- `common_num20`, centre-anchored
    ax::Vec2 _percentCentre;                // `row.x + w/2, row.y + 16` (y-down) in the host's space
    float _percent = 1.0f;                  // `UnitHpBar+0x398`
};
