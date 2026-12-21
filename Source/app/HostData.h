// HostData.h -- the host's data model: the client's own state, read from files; nothing here draws anything.
// Its own module because MainScene.cpp held a probe harness, a data model and the screen builders at once.
// `PlayerState::load`/`save` are INLINE and call `envStr`, `loadKvFile`, `jsonNum`, `teamLvRow` and
// `kPlayerClasses`, so those are exported, not `static`: a complete type in a header cannot depend on a symbol
// that exists in one .cpp; `applyPlayerState` alone stays file-internal. `validate()` is out of line instead: it
// resolves table paths, and the harnesses compile this header with no provider. Ours by rule: fixtures are READ and
// an absence REPORTED, authored values CHECKED against the recovered MST tables, a class's state keyed by the
// client's OWN getter names. Not here: the field map, the wire keys, the local state.

#pragma once

#include "MainScene.h"          // the 3.x/2.x umbrella: AX_PROBE_LINE, ax::FileUtils, and the line-agnostic types
#include "ClientData.h"         // the engine-free reader layer (the per-skill record + the arm readers)
#include "unit/UnitInfoList.h"  // UnitMasterRow, the converter's product
#include <cstddef>              // std::size_t
#include <cstdlib>              // std::atoll (the unit row's instance column)
#include <functional>
#include <optional>
#include <set>
#include <map>
#include <string>
#include <vector>
#include "res/ResourceProvider.h"

// ---- declarations first, and that order is load-bearing ----
// Circular: forward-declare the types, then the accessors that RETURN them, then the full types, whose INLINE
// methods CALL those accessors; `MainScene.h` is the house umbrella (AX_PROBE_LINE), as `UiScene.h`.
struct UnitIdentity;
struct Session;
struct TeamLvRow;
struct PlayerState;
struct UnitIndex;
struct PartySlot;
class UnitEquipInfoList;

// ---- accessors ----
// The std::string fallback allows a computed path; `hostDir()` (`tools/host`, from __FILE__) is shared so `BattleState`
// reads the fixture through one locator, not two. Out of step with its definition, a declaration is a LINK error.
const std::string& hostDir();

/// The physical directory for a unit's art. `unit_index.tsv` carries the build machine's absolute path; the
/// portable `cpk_extract/...` suffix is resolved through the units pack, and only when a unit is actually drawn.
std::string unitArtDir(const std::string& assetDir);

/// `GameUtils::getNeedUnitExp(unitId, lv)` 0x19deab4 -> `UnitExpPatternMstList::getObjectWithPatternID` 0x1d006b0: the
/// unit's `exp_pattern_mst` row for that level, column `93fnYUJG` (`obj+0x2c`). Returns -1 when the pair is absent.
int needUnitExpByUnitId(int unitId, int lv);
// `GameUtils::getNeedLimitBurstExp` 0x19edd08: the LB exp a limit level needs; -1 when the pair is absent.
int needLimitBurstExpByUnitId(int unitId, int lbLv);
bool loadKvFile(const std::string& path, std::map<std::string, std::string>& out);
// A LIST class (`UserUnitInfoList`): one row per identity value -- the first column is the key,
// the header row (`#`-prefixed) names the rest. Returns the rows read; `out` is cleared first. The
// second storage shape in `player_state/`; `UserUnitInfo.tsv` is the first.
long long loadRowTable(const std::string& path, std::map<long long, std::map<std::string, std::string>>& out);
// Ranges over an `extern` INCOMPLETE array is not allowed, and only `PlayerState::load()` uses this,
// so it is a header-local constant rather than an exported symbol.
inline constexpr const char* kPlayerClasses[] = {"UserTeamInfo", "UserDiamondInfo", "EventBadgeInfo", "GameSetting",
                                                 "UserPartyDeckList"};
// The LIST classes (row tables), loaded by the same `load()`. `UserUnitInfo` was the first;
// `UserVisionCardInfo` is the second -- the same convention, one table per client class.
inline constexpr const char* kPlayerListClasses[] = {"UserUnitInfo", "UserVisionCardInfo", "UserSwitchInfo"};
long long jsonNum(const std::string& line, const std::string& token, bool* found = nullptr);
// The string twin of `jsonNum`: one `"token":"value"` out of an ndjson table row (`\/` unescaped).
std::string jsonStr(const std::string& line, const std::string& token, bool* found = nullptr);
TeamLvRow teamLvRow(long long level);

const Session& session();
void printSession(const char* tag);
PlayerState& playerState();
float staminaRate();
float expRate();
void printPlayerState(const char* tag);
const std::map<std::string, std::string>& uiTextTable();
std::string uiText(const std::string& key);
std::string uiTextOr(const char* key, const char* fallback);
std::string mstDefine(const std::string& key);

// One value out of a `text_decoded/F_TEXT_*.ndjson` row: `{"key": "MST_...", "v": ["EN", ...]}`.
// These are the TextManager's MST-name tables (`TextManager::getMstText`), a DIFFERENT family from
// `game_text.tsv`'s `uiText` keys -- the vision-card name and BGM title live here.
std::string fTextValue(const std::string& path, const std::string& key);

// ---- the home ornament vision card (`VisionCardUtils`) ----
// `UserTeamInfo.decorateHomeVcId` keys an owned `UserVisionCardInfo` row in `VisionCardMstList`, else none;
// `8s9wNSpd` DispType · `efb6J8AZ` art id (`readParam` 0x19443bc: 0x194466c/0x19446e4) · names `getName` 0x19ce4f8.
struct VisionCardState
{
    bool equipped    = false;  // true = the client's `setOrnamentVisionCard` branch
    long long vcId   = 0;      // the master id (the explain row is looked up by it)
    int dispType     = 0;      // `8s9wNSpd`; 1 = illust (the static icon-S card), else the EdgeAnime card
    long long fileId = 0;      // `efb6J8AZ` -- the id in `vc_vignette_icon_s_<id>.png` (falls back to vcId)
    int level        = 0;      // the owned row's `level`; the client derefs the grow table at level-1
    std::string nameEn;        // `MST_VISION_CARD_NAME_<vcId>`
    std::string bgmName;       // `MST_VISION_CARD_BGM_NAME_<vcId>`
    std::string why;           // one line for the run log: why equipped, or which gate returned none
};
VisionCardState resolveHomeVisionCard();

// ---- the battle-background row (the client's home backdrop selector) ----
// `HomeScene::setBg` 0x1e54fd4 reads the LAST BATTLE's `BattleBgMst` row (`UserActualInfo+0x24`) and falls back
// to row **100022**, the client's own default; the row carries the static image (`BgImage`) and the SS5 spec.
struct BattleBgRow
{
    bool found           = false;
    long long rowId      = 0;  // `DYTx1Is3`
    long long resourceId = 0;  // `9ZCEWn0z`
    std::string image;         // `IS4s7uYk` -- the static jpg's bare filename
    std::string effectInfo;    // `Dc5w1Yda` -- `file.ssbp#cellmap,pack/anime,layer[,startFrame]`
};
// `rowId == 0` uses `PROBE_BATTLE_BG_ROW` (default 100022, the client's fallback).
BattleBgRow battleBgRow(long long rowId = 0);
// `BgImage` is a bare filename the client's FileManager resolves (a generic loader). The corpus copy is
// unique; search `common_lang/battlebg` and return the hit so the choice is reported, not assumed.
std::string resolveBattleBgFile(const std::string& fileName);

// ---- a SOUND resource row (`F_RESOURCE_MST`): the phase row's BGM id -> the ACB the client resolves ----
// The client keeps a BGM name on `BattleState+0x88`; `BattleScene::initBattle` 0x1e410c4 hands it to
// `SoundRequestList::playLocalBgm(name, 10, 30, 0, 0)`, so the phase row's id resolves through this table.
struct BgmResourceRow
{
    bool found   = false;
    long long id = 0;      // `9ZCEWn0z`
    std::string dir;       // `81fTkEDP` -- "sound/bgm" for the battle cues
    std::string fileName;  // `pJ56sAEo` -- the `.acb` name
};
BgmResourceRow bgmResourceRow(long long resourceId);

// ---- the switch tables: `F_SWITCH_MST` and the save's bit-packed per-TYPE string ----
// `SwitchMstList::parseObject` 0x1d2bd90: key `8vAYn3IX`, switchType `5opcUT9t` (a u16), index `QLfe23bu`.
struct SwitchRow
{
    bool found   = false;
    long long id = 0;  // the map key the two csvs list
    int type     = 0;  // `SwitchMst::getSwitchType` 0x1d2f23c -- `ldrh`
    int index    = 0;  // `SwitchMst::getIndex` 0x1d2f244
};
SwitchRow switchRow(long long id);
// The projected `progress.switches[type]` -- a hex string, four switches per char (`isSwitchOn`, see BattleWave).
std::string userSwitchString(int type);

// ---- a story event: the scene phase's target resolves here, and its switch list is what a gate then reads ----
struct StoryEventRow
{
    bool found          = false;
    long long id        = 0;     // `4SWuwc0M` (`getStoryEventId` 0x1d0ef54)
    long long missionId = 0;     // `6uIYE15X` (`getTargetId` 0x1d0ef74)
    std::string nameJp;          // `G4L0YIB2`
    std::string mapScript;       // `25oxcKwN`
    std::string switchControll;  // `8aVAUgN5` (`getSwitchControll`), `id:on/off` csv
};
StoryEventRow storyEventRow(long long storyEventId);
// The transcode beside the corpus (`Ver<N>_<stem>.ogg`); searched once and cached, "" reports.
std::string resolveBgmOgg(const std::string& acbFileName);

// An item/ability icon is a loose file in a version-scoped pack: every `common_lang/item/Ver<N>_item*_common*`
// pack is searched newest-first, first hit wins. The icons are DISJOINT BY SERIES
// (low numbers in `Ver12_item1_common_tutorial`, 100+ in `Ver167_item1_common`): one pack loses art; "" reports.
std::string resolveItemFile(const std::string& fileName);

// An ITEM id's icon file, the two masters joined: `F_ICON_MST.ndjson` (id -> file name) then `resolveItemFile`. ""
// when the id has no icon row or the art is absent from every staged pack -- callers name the miss.
std::string itemIconPath(int itemId);

// A monster's art is a loose triple in a version-scoped pack (anime png + cgg + cgs csv): every
// `common_lang/monster/Ver<N>_monster*` pack, newest vintage first, the first with
// `monster_anime_<artId>.png` wins -- each id lives in ONE pack; `PROBE_MONSTER_ROOT` overrides, "" reports.
std::string resolveMonsterArtDir(int artId);

// ---- the client's effect row: the id -> asset + scale join the battle wiring needs ----
// `GameUtils::playEffect` (0x19f2b48) branches on `type` (1 = EdgeAnime triple, else Bishamon `.bmb`), divides
// `scale` by 100, reads `params` as a filename plus up to three angles; `PROBE_FX_ID`.
struct EffectRow
{
    bool found   = false;
    long long id = 0;    // `h5t4yBm2`
    std::string name;    // `o2ye8th6`
    int type = 0;        // `I1B7wNWc` -- the renderer branch; 5 = Bishamon, 1 = the EdgeAnime triple
    std::string params;  // `2HjxCGo6` -- the asset filename, then up to three rotation angles
    int scalePct = 100;  // `avX1k34K` -- percent, exactly the value the client divides by 100
    std::string why;     // one line for the run log: what was read, or which token was absent
};
// Scans the table once, like `unitMoveRow`. A miss leaves `found` false and says so in `why`.
EffectRow effectRow(long long effectId);
// `effectRow`'s `params` first field, `.bmb` -> `.efkefc`, under the converted root (`PROBE_FX_ROOT`, default
// `$FFBE_ROOT/FFBE_Corpus/converted/battle_effect/`). "" when the row, the type gate or the converted
// file is missing -- the caller reports which, never substituting; `row` receives the read, including a miss.
std::string resolveEffectAsset(long long effectId, EffectRow* row);

// ---- the reader layer moved to `ClientData.h`/`ClientData.cpp` (`parseObject` 0x1cd12d4) ----
// The per-skill record, its parsers and every arm reader live there, engine-free, so the oracle harnesses link the same
// code; this header keeps the player-state half. `skillEffectRow` stays; a miss leaves `found` false in `why`.
struct HostAiTerm
{
    int targetId = 0;
    std::string targetParam, termId, param;
};
struct HostAiRow
{
    std::string id;                      // `8a6gAwN9`
    int priority = 0;                    // `w7VR6ypY` -- carried, never used to reorder
    std::vector<HostAiTerm> partyTerms;  // `B2FW5Qjq`, before `#`
    std::vector<HostAiTerm> actTerms;    // ...and after it
    int actTarget = 0;                   // `piK07TV4`
    std::string searchTermId;            // `VuUTL8v6`'s first field
    int searchTermParam = 0;             // ...its second
    std::string actionRaw;               // `z5hB3P01` verbatim
    std::string actionName;              // its first `@` field: wait · turn_end · attack · guard · skill
    // The first `@` group read as consecutive (SLOT, VALUE) pairs -- the AI script's flag writes. The client writes
    // them at commit (`setAiTargetList` 0x1bdef18): slots 26..35 INCREMENT when non-zero (else zero), the rest store.
    std::vector<std::pair<int, int>> actionPairs;
    int skillIndex = -1;    // the first int after `skill@` (-1 = unset); the param slots' semantics are NOT resolved
    float percent  = 0.0f;  // `ixDq7yJ8`
};
/** The rows for one aiId, IN FILE ORDER -- the order the client's `getObjectList` walk uses. Cached per id. */
const std::vector<HostAiRow>& aiRows(const std::string& aiId);

/** The aiIds our own content can put on the field (the fixture's parts rows): a gap here is one we can hit. */
std::set<std::string> reachableAiIds();

/** The whole of `F_AI_MST`, one callback per row, no cache -- the census reads the same parser as the walk. */
std::size_t forEachAiRow(const std::function<void(const std::string& aiId, const HostAiRow&)>& fn);

SkillEffectRow skillEffectRow(const std::string& table,
                              const std::string& idToken,
                              const std::string& nameToken,
                              long long id);
SkillEffectRow limitBurstEffectRow(long long lbId, int lbLevel);
SkillEffectRow magicEffectRow(long long magicId);
SkillEffectRow abilityEffectRow(long long abilityId);

// The BASIC ATTACK's record is the ATTACKER'S OWN `F_UNIT_MST` row: `BattleUnit::procAttack` 0x1bc3cdc takes
// virtual slot 0xf18 (`BattleCharacter::getEffectFrame` 0x1c2c38c -> `UnitMst+0x158`, the `5A8SmwyC` column;
// `playBattleEffect` 0x1bc3f80) -- NOT `F_ABILITY_MST` 120981, a learned こうげき. Rain: `13:1000320:1&34:1000320:1`.
SkillEffectRow unitEffectRow(long long unitId);

// ---- one group row = effect + sound + shake, frame-timed ----
// `frame:effectID:field2:field3:xAnchor:yAnchor:xOffset:yOffset`, comma-separated segments; `playEffectWithGroupID`
// (0x19f3944) ADDS the caller's frame to each segment's frame (0x19f471c: `add w2, w25, w8`).
struct EffectGroupSegment
{
    int frame          = 0;  // f0 -- 60 fps frames, relative to the caller's frame argument
    long long effectId = 0;  // f1 -- an `F_EFFECT_MST` id
    int field2         = 0;  // f2 -- parsed; the placeholder `99999999` in 99.9% of rows
    int field3         = 0;  // f3 -- parsed then discarded by the consumer
    int anchorX        = 2;  // f4 -- 1/4 origin · 2/5 midpoint · 3/6 far edge
    int anchorY        = 2;  // f5 -- same arms
    int offsetX        = 0;  // f6 -- pixels, added after the anchor
    int offsetY        = 0;  // f7
};
// `1fVZ3rKd` sound list: `playSEWithGroupID` (0x19f4e7c) splits `,` then `:` as `frame:cue:kind`, adds the
// caller's frame (`add w2, w27, w20` @0x19f5000) and calls one of four `play{Battle,Local}{Common,System}Se`
// players -- `kind == 1` = Common. The cue is a CRI cue joined to a name/bank by `se_hunt.py`.
struct SoundCue
{
    int frame = 0;  // f0 -- 60 fps frames, ADDED to the caller's frame argument
    int cue   = 0;  // f1 -- the CRI cue id
    int kind  = 0;  // f2 -- 1 = Common bank, else System
};
struct EffectGroupRow
{
    bool found   = false;
    long long id = 0;
    std::string name;
    std::string raw;               // the whole `5A8SmwyC` string, verbatim
    std::string soundFrame;        // `1fVZ3rKd` -- the record verbatim (the parsed form is `sounds`)
    std::vector<SoundCue> sounds;  // parsed; empty when the column is absent or empty
    std::string shakeFrame;        // `rPHs9p8F` -- the record verbatim, for the log (the parsed form is `shake`)
    // `rPHs9p8F` shake: 5 ints + 2 floats. `playEffectWithGroupID` 0x19f3bd0 calls `BattleShakeEffect::create`
    // 0x19f3d30 at f1 == 1, `createEasing` 0x19f3dac at f1 == 2, then `shakeLayer(2,5,...)` 0x19f9768: per shake,
    // `getRandom(range/2, range)` per axis with a random sign, Cnt times, on GameLayer layers 2..5.
    struct Shake
    {
        bool present = false;
        int frame    = 0;     // f0 -- the same 60 fps clock as the effect segments (base added by the caller)
        int mode     = 0;     // f1 -- 1 = create (shakeLayer), 2 = createEasing (shakeLayer2)
        int rangeX   = 0;     // f2 -> ShakeW
        int rangeY   = 0;     // f3 -> ShakeH
        int count    = 0;     // f4 -> ShakeCnt
        float time   = 0.0f;  // f5 / 60 -- seconds; one leg of the shake
        float time2  = 0.0f;  // f6 / 60 -- createEasing's second float only
    } shake;
    std::vector<EffectGroupSegment> segments;
    std::string why;
};
EffectGroupRow effectGroupRow(long long groupId);
// The anchor rule of `playEffectWithGroupID`: 1/4 = origin · 2/5 = origin + size*0.5 · 3/6 = origin + size;
// values > 3 carry a ±8 px jitter at the call site, which the caller applies (one home for the rule -- the
// isolation probe and the battle effect layer both call this).
float effectAnchorValue(int anchor, float origin, float size);
bool effectAnchorJitters(int anchor);

const UnitIndex& unitIndex();
UnitIdentity lookupUnit(int unitId);

// `UnitIdentity` -> `UnitMasterRow` (units_and_loadouts.md section 8a step 1: built in HostData).
// nullopt refuses: no identity row (the client's null master), or a maxLv truncating to byte 0.
std::optional<UnitMasterRow> toUnitMasterRow(int unitId, const UnitIdentity& identity);
std::optional<UnitMasterRow> lookupUnitMasterRow(int unitId);  // lookupUnit + the converter, one call

// ---- the client's data model, verbatim -------------------------------------------------

struct Session
{
    bool ok = false;
    std::string path;
    std::map<std::string, std::string> kv;

    std::string str(const std::string& k, const std::string& dflt = std::string()) const
    {
        const auto it = kv.find(k);
        return it == kv.end() ? dflt : it->second;
    }
    int num(const std::string& k, int dflt = 0) const
    {
        const auto it = kv.find(k);
        return it == kv.end() ? dflt : std::atoi(it->second.c_str());
    }
};

struct TeamLvRow
{
    long long ap      = -1;  // the rank's NRG cap
    long long needExp = -1;  // cumulative need-exp for that rank
};

struct PlayerState
{
    std::string dir;
    bool ok   = false;
    int files = 0;
    // class -> field -> value
    std::map<std::string, std::map<std::string, std::string>> byClass;
    // The LIST classes: `class -> identity -> field -> value`. The scalar map above is field->value for ONE
    // instance; this is instance->field->value, hence a separate structure and not another class in `byClass`.
    // A loader taking one class by name would grow a second copy of itself for the next list.
    std::map<std::string, std::map<long long, std::map<std::string, std::string>>> listRows;
    long long listCount(const std::string& cls) const
    {
        const auto c = listRows.find(cls);
        return c == listRows.end() ? 0 : (long long)c->second.size();
    }
    long long listRowCount() const
    {
        long long n = 0;
        for (const auto& c : listRows)
            n += (long long)c.second.size();
        return n;
    }
    // nullptr when the save does not hold that identity -- the CALLER decides the default; this invents none.
    const std::map<std::string, std::string>* listRow(const std::string& cls, long long id) const
    {
        const auto c = listRows.find(cls);
        if (c == listRows.end())
            return nullptr;
        const auto it = c->second.find(id);
        return it == c->second.end() ? nullptr : &it->second;
    }
    // The unit table's callers keep their own spelling (UnitView.cpp, the printout). The KEY is the instance id
    // (`og2GHy49`; `UserUnitInfoList::getObjectWithUserUnitID` 0x1d87034), so a master id is a scan, and a second
    // copy of a unit is a second row rather than a collision.
    long long unitRowCount() const { return listCount("UserUnitInfo"); }
    long long instanceOfUnit(long long unitId) const
    {
        const auto c = listRows.find("UserUnitInfo");
        if (c == listRows.end())
            return 0;
        for (const auto& [instance, row] : c->second)
        {
            const auto it = row.find("unitId");
            if (it != row.end() && std::atoll(it->second.c_str()) == unitId)
                return instance;
        }
        return 0;
    }
    const std::map<std::string, std::string>* unitRow(long long unitId) const
    {
        const long long instance = instanceOfUnit(unitId);
        return instance == 0 ? nullptr : listRow("UserUnitInfo", instance);
    }
    // The client's own lookup, for the paths that hold an instance id (the deck, the handover).
    const std::map<std::string, std::string>* unitRowByInstance(long long instanceId) const
    {
        return listRow("UserUnitInfo", instanceId);
    }
    // The client-side mirror of the favorite reply (`UserFavoriteInfoList::applyFavorite` 0x190f154):
    // updates this session's row value so a rebuilt screen reads it without a re-projection.
    void setUnitFavorite(long long instanceId, bool favorite)
    {
        auto c = listRows.find("UserUnitInfo");
        if (c == listRows.end())
            return;
        auto it = c->second.find(instanceId);
        if (it != c->second.end())
            it->second["favorite"] = favorite ? "1" : "0";
    }

    std::string str(const std::string& cls, const std::string& k, const std::string& dflt = std::string()) const
    {
        const auto c = byClass.find(cls);
        if (c == byClass.end())
            return dflt;
        const auto it = c->second.find(k);
        return it == c->second.end() ? dflt : it->second;
    }
    long long num(const std::string& cls, const std::string& k, long long dflt = 0) const
    {
        const auto c = byClass.find(cls);
        if (c == byClass.end())
            return dflt;
        const auto it = c->second.find(k);
        return it == c->second.end() ? dflt : (long long)std::atoll(it->second.c_str());
    }
    // Unqualified lookup, kept because probe knobs and earlier verifications use bare field names
    // (`PROBE_PLAYER_SET="actionPoint=1234567"`). It reports an ambiguity instead of silently taking the first
    // match -- that is the collision a flat file would have hidden.
    std::string classOf(const std::string& field) const
    {
        std::string found;
        for (const auto& c : byClass)
            if (c.second.count(field))
            {
                if (!found.empty())
                    printf(
                        "PROBE: player_state - field '%s' is in more than one class (%s and %s); qualify it "
                        "as <Class>.%s\n",
                        field.c_str(), found.c_str(), c.first.c_str(), field.c_str());
                found = c.first;
            }
        return found;
    }
    long long numAny(const std::string& field, long long dflt = 0) const
    {
        const auto cls = classOf(field);
        return cls.empty() ? dflt : num(cls, field, dflt);
    }
    // `UserDiamondInfo::getTotalDiamond()` (0x1da9f78) is `ldp w8,w9,[x0,#0x24]; add w0,w9,w8` -- the two
    // stored balances summed. So the total the header shows is DERIVED in the client too, and this is that
    // derivation, not a convenience of ours.
    long long totalDiamond() const { return num("UserDiamondInfo", "diaPaid") + num("UserDiamondInfo", "diaFree"); }
    long long fieldCount() const
    {
        long long n = 0;
        for (const auto& c : byClass)
            n += (long long)c.second.size();
        return n;
    }
    // Read every class table in the directory. Called at startup and again by `reload()`, so an edited value
    // reaches the screens without a rebuild.
    bool load()
    {
        byClass.clear();
        files = 0;
        for (const char* cls : kPlayerClasses)
        {
            std::map<std::string, std::string> kv;
            if (loadKvFile(res::file(dir, std::string(cls) + ".tsv"), kv))
            {
                byClass[cls] = kv;
                ++files;
            }
        }
        listRows.clear();
        for (const char* cls : kPlayerListClasses)
            loadRowTable(res::file(dir, std::string(cls) + ".tsv"), listRows[cls]);
        ok = files > 0;
        return ok;
    }
    // Rewrite each class file IN PLACE, so comments, grouping and order survive a save: the tables are the
    // model's documentation as well as its data (root rule 6). The LIST class (`unitRows`) is NOT
    // written back -- authored fixture data, and a row-table writer would own a header it does not: revisit then.
    bool save() const
    {
        int total = 0;
        for (const auto& c : byClass)
        {
            const std::string path = res::file(dir, c.first + ".tsv");
            std::istringstream in(ax::FileUtils::getInstance()->getStringFromFile(path));
            std::string line, text;
            while (std::getline(in, line))
            {
                std::string body = line, key;
                const auto hash  = body.find('#');
                if (hash != std::string::npos)
                    body = body.substr(0, hash);
                const auto eq = body.find('=');
                if (eq != std::string::npos)
                {
                    key = body.substr(0, eq);
                    trimInPlace(key);
                    const auto it = c.second.find(key);
                    if (it != c.second.end())
                    {
                        line = key + " = " + it->second;
                        ++total;
                    }
                }
                text += line;
                text += '\n';
            }
            const bool okWrite = ax::FileUtils::getInstance()->writeStringToFile(text, path);
            printf("PROBE: player_state %s -> %s\n", okWrite ? "saved" : "WRITE FAILED", path.c_str());
        }
        return total > 0;
    }
    // The authored values are OURS but not free: check them against the recovered tables and REPORT a mismatch
    // rather than trusting or silently fixing it. Sources: F_TEAM_LV_MST `B6kyCQ9M` (per-rank NRG cap) and
    // `B6H34Mea` (cumulative need-exp), and F_DEFINE_MST's `ENERGY_POSSESSION_LIMIT` / `MAX_TEAM_LV`.
    int validate() const;  // out of line: its body resolves table paths, and the harnesses link this header
    // Re-read the directory. This is the "live" half: the tables are the source of truth, so an edited value
    // reaches the screens on the next refresh rather than at the next build.
    bool reload()
    {
        const bool was = load();
        printf("PROBE: player_state reload - %d class file(s), %lld field(s)\n", files, fieldCount());
        validate();
        return was;
    }
};

// `F_UNIT_MST`'s packed stand column (`b42ICFMc`): `offsetX:offsetY:scale` -> `getStandOffsetX/Y()` (+0x12a/+0x12c),
// `getStandScale()` (+0x130, float, hundredths), placed by `UnitUI::updateUnitThum()` 0x1aced58; the arithmetic
// is at 0x1acef30-0x1acef84.
struct UnitStandRow
{
    bool found  = false;
    int offsetX = 0;
    int offsetY = 0;
    float scale = 1.0f;
};
UnitStandRow unitStandRow(int unitId);

// One reinforcement row as the synthetic server serves it (`schema ffbe-companion-rows/1`, produced by
// the emulator harness's companion export). These are the authored SERVER choices; the six stats,
// the esper's CSV and the vision card's level are derived server-side from master data, not stored here.
struct CompanionRow
{
    int friendId = 0;
    std::string handle;
    int teamLv   = 0;
    int emblemId = 0;
    int unitId   = 0;
    int level    = 1;
    int lbLevel  = 0;
    int lbExp    = 0;
    int hp = 0, mp = 0, atk = 0, def = 0, mag = 0, spr = 0;
    bool hasEsper = false;
    int esperId = 0, esperRarity = 0, esperLevel = 0;
    std::string visionCard;  // the VC master id; "" = none
    std::vector<std::string> equipment;
    std::vector<int> abilities;
};
// The served list, in order. `PROBE_COMPANIONS` overrides the path; an absent file returns empty and says so.
const std::vector<CompanionRow>& companionRows();

// `F_UNIT_MST`'s MOVE columns: `LBye01Wi` the Vec2 pair (+0x190/+0x198), NOT `w04FtZqB` (a std::string at +0x1a1 --
// read as the offset it put a phantom nudge on every dash); scalars `rB70Ls63` +0x121, `rtw4F6hn` +0x122,
// `1AXeT8Hg` +0x123. `BattleUnit::getAttackMoveType` 0x1bedd30 picks the primitive.
struct UnitMoveRow
{
    bool found         = false;
    int columns        = 0;           // bitmask of the tokens actually present: 1 speed · 2 type · 4 escape · 8 offset
    int moveSpeed      = 5;           // `rB70Ls63` (+0x121) -- recorded; NOT read on the move path
    int attackMoveType = 1;           // `rtw4F6hn` (+0x122) -- 1/4/5 = MoveTo, 2 = JumpTo, 3 = pause, 0/4 = no move
    int escapeMoveType = 1;           // `1AXeT8Hg` (+0x123)
    ax::Vec2 moveOffset{0.0f, 0.0f};  // `LBye01Wi` first pair, `x:y` (+0x190)
    ax::Vec2 moveOffsetLb{0.0f, 0.0f};  // `LBye01Wi` second pair (+0x198; the client swaps at argument 6)
};
UnitMoveRow unitMoveRow(int unitId);

struct UnitIndex
{
    bool ok              = false;
    int skippedNonIdRows = 0;  // parsed but not a unit record
    // The client's own unit-detail badge switch, read from the artifact header (`F_DEFINE_MST`). -1 = the
    // header was absent, in which case the modern (icons) presentation is assumed.
    int roleTypeFlg = -1;
    std::vector<std::string> order;  // artifact order (ascending id)
    std::map<std::string, UnitIdentity> byId;
};

struct PartySlot
{
    int id = 0;
    // The save's identity for THIS copy (`og2GHy49`), resolved from the roster; 0 = no instance (a unit the
    // roster does not hold). Two copies of one master id differ here and nowhere else.
    long long instanceId = 0;
    // `UserPartyInfo`'s membership fields, from the DECK row (`party_deck.tsv`): memberType 0 IS THE LEADER
    // (`isLeader()` 0x1d7ef74 is `memberType == 0`), 1 = ordinary member; -1 = this unit is not in a deck.
    int memberType = -1;
    int dispOrder  = -1;  // `getDispOrder()` +0x44 -- display position, NOT this vector's index
    int beastId    = 0;   // the linked esper from the deck row (`PartyDeckUtil::setPartyDeckLinkedInfo`
                          // join; written, not yet consumed -- the battle seam is pending (G3); 0 = none)
    std::string dir;      // sprite directory from the artifact; empty = no art -> will not draw
    std::string name;     // nameEn where the region has one, else nameJp
    bool acted = false;
    /** The client's own rule, not a stored flag: `UserPartyInfo::isLeader()` 0x1d7ef74 = `memberType == 0`. */
    bool isLeader() const { return memberType == 0; }
};

// One deck member, the client's `UserPartyDeckInfoResponse` row (`<memberType>:<dispOrder>:<instanceId>`).
struct PartyDeckMember
{
    int deckId           = 0;
    int memberType       = 0;
    int dispOrder        = 0;
    long long instanceId = 0;
    int unitId           = 0;  // the master row the instance points at (not on the wire; a readability column)
    int beastId          = 0;  // the beast deck's esper id at this dispOrder (0 = none equipped)
};
/** The deck fixture (`tools/host/party_deck.tsv`); empty when unreadable -- callers report, never invent. */
const std::vector<PartyDeckMember>& partyDeck();
/** The deck's leader unit (`memberType == 0`), 0 when the deck is unreadable or names none. */
int partyLeaderUnit();
/** `UserPartyDeckList::getCurrentDeckNo` 0x1d7c7a4 -- the projected scalar; -1 when the class carries none. */
int activeDeckNo();

/** The party type the projection emits (`project_state.py`'s literal). The numeric party-type space is unread
 *  (design/units_and_loadouts.md §6, question 2), so this is the projection's constant, not a derived one. */
inline constexpr int kProjectedPartyType = 1;

/** The gear STORE, rebuilt from the projection at the projected party type and the active deck: one record per
 *  unit that wears something, indexes maintained by `setObject`. Rebuilt per call (invalidation = the save was
 *  re-projected), so NO `UnitEquipInfo*` may be kept across calls -- the old records are freed. Never null. */
UnitEquipInfoList* equipStore();
/** The party, by precedence: `PROBE_PARTY` -> the departure loadout -> the save's deck -> the fixture; `source`
 *  receives the one-line provenance the battle record prints. */
std::vector<PartySlot> resolveParty(std::size_t want, int actedSlot, std::string* source = nullptr, int missionId = -1);
