// BattleTurnResult -- the turn-result overlay, in the client's two forms. ORDINARY (the default):
// `BattleScene::showTurnResult(total, chain)` 0x1e421e0, tail-called by `exitTurn(2)` per turn and by `exitBattle` at
// the end: `battle_anitxt_damage.png` (176x52) + the total in `battle_ani_damage`, and when `chain >= 1`
// `battle_anitxt_chain.png` + the count in `battle_chain`. Field `field_area` = `Rect(0,0,640,526)`, `y = H*0.28`,
// `x = W - contentW/2`; the total scales to 640 when wider, the chain never; anchor `(1.0, 0.5)` (0x2f3d9b8), start
// `x = W + contentW`, `MoveBy(0.2, -(contentW+10)) -> DelayTime(1.2) -> ScaleBy(0.2, 0.6)`, z 5, no SE. DMGRANK
// (event-only) is `DmgRankBattleScene::initTurnResult` 0x2037940 (SS5 motion, 70 frames @ 30 fps) and
// `enableDispTotalDamage() == 0` (0x2038abc) suppresses the ordinary banner. Record: `battle_ui.md` §1/§1a.
#pragma once

#include "BattleMokujinData.h"
#include "MainScene.h"

#include <string>

class BitmapNumber;
template <class MotionT>
class Ss5MotionT;

class BattleTurnResult : public ax::Node
{
public:
    enum class Mode
    {
        Ordinary,  // `BattleScene::showTurnResult` -- the normal/wave banner and the battle-end reuse
        DmgRank,   // `DmgRankBattleScene::initTurnResult` -- the event-only SS5 motion
    };

    /** `packDir` is only used by `Mode::DmgRank`; `uiAtlasPlist` holds the two `battle_anitxt_*` frames. */
    static BattleTurnResult* create(const std::string& packDir,
                                    const std::string& uiAtlasPlist,
                                    Mode mode = Mode::Ordinary);
    bool initWith(const std::string& packDir, const std::string& uiAtlasPlist, Mode mode);

    /** The client's field rect (`BattleManager::getFieldRect` = `(0,0,640,526)`), in the host's canvas-local
     *  y-up space: `fieldTopY` is the field's TOP edge (the canvas top, where the layout's `field_area` row
     *  starts). The ordinary banner's `H*0.28` is measured down from that top. */
    void setFieldRect(float fieldW, float fieldH, float fieldTopY);

    /** Show the banner for one turn: the damage the party dealt, and the chain count (0 = no chain). */
    void show(long long totalDamage, int chain);

    /** The client's `BattleScene::removeTurnResult` 0x1e3c664 (wave/alliance end): stop the action and hide. */
    void dismiss();
    bool playing() const { return _playing; }

    void update(float dt) override;

private:
    void showOrdinary(long long totalDamage, int chain);
    void showDmgRank(long long totalDamage, int chain);

    Ss5MotionT<battlemokujin::Motion>* _motion = nullptr;
    BitmapNumber* _damageLabel                 = nullptr;
    BitmapNumber* _chainLabel                  = nullptr;
    ax::Sprite* _damageWord                    = nullptr;
    ax::Sprite* _chainWord                     = nullptr;
    std::string _fontDamage;
    std::string _fontChain;
    Mode _mode       = Mode::Ordinary;
    float _fieldW    = 0.0f;
    float _fieldH    = 0.0f;
    float _fieldTopY = 0.0f;
    float _elapsed   = 0.0f;
    bool _playing    = false;
};
