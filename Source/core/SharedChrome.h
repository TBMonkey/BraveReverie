// SharedChrome -- the bars every screen carries, composed ONCE.
// The client does not put the top bar in a screen's layout: the base GameScene loads `layout/header/layout_header`
// into the `UIHeader` singleton (`GameScene::setHeaderLayout`), and `layout/footer/layout_footer` into `UIFooter`
// (`setFooterLayout`), for EVERY screen. That is why the vortex screen shows the same bar as the hub -- it is the
// same object, on its own layer slots (header/ticker 104, footer 106, status bar 185).
// These helpers append that configuration to any screen's `UiLayoutConfig`, so the definition lives here and not
// in each screen that happens to want the bar.

#pragma once

#include "UiScene.h"
#include "UiSlotHost.h"  // drawCommonGround's rack

// Load the shared chrome atlases (common3 section line, footer ticker frames) through the provider.
void ensureChromeAtlases();

// Add the shared top bar to a screen's layout config: the CSV, its asset dir and its two atlases (the EN overlay
// first, the JP base second -- first-wins, as `HomeScene`'s own copy documented).
void appendHeaderLayout(UiLayoutConfig& cfg);

// A header bar on its own, for a screen that composes chrome and content separately.
UiScene* makeHeaderUi(const char* tag);

// The shared top bar as a content screen shows it: `makeHeaderUi` plus the player values, with the legacy
// `sub_header*` rows hidden (those belong to `makeLegacySubHeader`).
UiScene* makeSharedTopBar(const char* tag);
// Re-apply the shared top bar's player values/visibility to an existing header (UiChrome singleton refresh).
void refreshSharedTopBar(UiScene& header);

// The shared footer BAR, no buttons: `GameUtils::setAreaHeaderFooterBG` 0x19fbaa4 -> `setFooterBG` +
// `setHeaderBG`, and `setFooterSectionLine`, draw the bar on the area/prep screens while `slideOutFooter`
// removes the six-button `UIFooter`. Slot 106, fixed in the rack.
UiScene* makeSharedFooter(const char* tag);

// Centre `footer_section_line` and flip it 180 deg, as `UIFooter::setSectionLine` 0x2097fe4 /
// `createSectionLine` 0x2096100 do -- the CSV row alone lands it unflipped at the row's right edge.
// No backing layer: `makeSharedFooter` adds its own black bar. Null-safe.
void centerFooterSectionLine(UiScene* ui);

// The client's common ground (`common_bg.png`, scaled to the screen box). False = nothing drawn.
bool drawCommonGround(UiSlotHost& host, const ax::Vec2& win);
// The ground SPRITE itself (natural size, centred in `win`): `drawCommonGround` puts it on slot 1 (the
// client's base layer). Null = unresolved (logged content.missing).
ax::Node* makeCommonGround(const ax::Vec2& win);

// The legacy sub-header (rectangle Back + green plate) from `layout_header`'s `sub_header*` rows. `yOffset`
// moves the group: -131 puts it at the top when the shared bar is hidden (GateScene); 0 leaves the authored
// y=151 for a screen that shows the bar (the dungeon list).
UiScene* makeLegacySubHeader(const char* tag,
                             const std::string& title,
                             float yOffset,
                             const char* plateFrame = nullptr);

// Register the EN overlay's legacy Back frame and alias the JP base frame name to it.
bool applyLegacyBackFrameAlias(UiLayoutConfig& cfg);
