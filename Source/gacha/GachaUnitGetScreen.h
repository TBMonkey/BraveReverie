// GachaUnitGetScreen -- the unit-get reveal (client UnitGetScene), Pilot C Stage 5 wave 4.
// Contract docs/gacha_pull.md: PUBLIC API locked (§2g.1); reveal + phase machine §2c (UnitGetScene
// lock); idiomatic host UI (UiScene + staged SS5 + EdgeAnimePlayer), NOT a literal setLayoutInit /
// setLayout transcription. Share sheet / NV arm / blank-star arm are named gaps; wave 5 wires exits.
// §2i: share button art + explain/name texts (fixture-driven, placeholderLabels=0).
// Observables: built / backdrop / unit anime / share / explain / tap lines (printf, exact per §2g.1).

#pragma once

#include "core/UiScreenRouter.h"

#include <array>
#include <functional>
#include <string>

class UiScene;
class EdgeAnimePlayer;
namespace ss
{
class Player;
}  // namespace ss

struct GachaUnitGetParams
{
    int unitId = 0;
    int rarity = 1;      // granted rarity 1..3
    bool isNew = false;  // report.newIds contains unitId
};

class GachaUnitGetScreen : public UiScreen
{
public:
    explicit GachaUnitGetScreen(GachaUnitGetParams params);
    std::function<void()> onExit;        // exit flag -> returns to effect/detail (wave 5 wires)
    std::function<void(int)> onNewUnit;  // NEW -> UnitDetailViewerScene arm (named gap, wave 5)
    const char* debugName() const override { return "gacha-unitget"; }
    int sceneId() const override { return 0; }
    void build(UiSlotHost& host) override;
    void teardown(UiSlotHost& host) override;
    void setInputEnabled(bool on) override;
    UiScene* ui() const { return _ui; }
    // Additive host hook (beyond the locked API): the route drives the phase machine per frame -- the
    // client's updateEvent counts frames -- from MainScene's tick (the GachaEffectScreen::tick shape).
    void tick();

private:
    GachaUnitGetParams _params;
    UiScene* _ui                           = nullptr;
    std::array<EdgeAnimePlayer*, 3> _edges = {nullptr, nullptr, nullptr};  // the three reveal nodes
    ss::Player* _backdrop                  = nullptr;
    ss::Player* _star                      = nullptr;
    ss::Player* _unitAnime                 = nullptr;
    int _phase                             = 1;  // the client's +0x60c
    int _counter                           = 0;  // the client's +0x608
    bool _edgePaused[3]                    = {false, false, false};

    void buildBackdrop();
    void buildEdges(const struct UnitIdentity* identity);
    void setLayoutContent();
    void onActivateRow(const std::string& row);
};