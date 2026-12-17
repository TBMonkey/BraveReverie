// BattleInputs.cpp -- resolving the handover record: the save's parties through the projection, the served
// mission/phase through the content chain, and the probes, each named. The client's equivalent is the pointers
// `MissionBattleManager::initializeChild` 0x1aefd94 hands `PlayerParty::entry` 0x1ae5bf4.

#include "BattleInputs.h"
#include "res/ResourceProvider.h"  // `res::path`: a logical path resolved through the packs

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <sstream>

#include "EquipData.h"                // equipOwnedCount + the item's flat stats / the three damage terms
#include "equip/UnitEquipInfoList.h"  // the gear store: the client's own wearer count (qualified: another domain)
#include "UnitAbilities.h"            // unitLearnedAbilities (the shipped half of the ability builder)
#include "UnitView.h"                 // unitView, unitTotalStat
#include "party/PrepState.h"

using namespace ax;  // as MainScene.cpp -- the extract names ax:: types unqualified

namespace
{
constexpr int kBattleSlots = 6;  // five own + one reinforcement (`setUnitPosition(u, 5, 2)`)
constexpr int kStats       = 6;  // the six stats: HP, MP, ATK, DEF, MAG, SPR

std::string rowText(const char* f, ...)
{
    char buf[768];
    va_list ap;
    va_start(ap, f);
    vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    return buf;
}

// The bag: `id<TAB>count` per line, `#` comments. A fixture because the save document's `inventory.items` has no
// projection yet; the carry list the battle actually uses is `UserCarryItemInfo` -> `BattlePartyItemList` (G6).
std::vector<BattleItemInput> readBag(std::string& path)
{
    path                   = envStr("PROBE_ITEM_BAG", hostDir() + "/item_bag.txt");
    const std::string text = FileUtils::getInstance()->getStringFromFile(path);
    std::vector<BattleItemInput> rows;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line))
    {
        if (line.empty() || line[0] == '#')
            continue;
        const std::size_t tab = line.find('\t');
        if (tab == std::string::npos)
            continue;
        rows.push_back({std::atoi(line.c_str()), std::atoi(line.c_str() + tab + 1)});
    }
    return rows;
}

// The mission row the battle manager is started for: `MissionMst`'s id/name and the two permits it owns.
struct MissionRowRead
{
    bool found = false;
    std::string name;
    int itemPermit = -1;  // -1 = the token was absent from the row
    std::string forbiddenCmd;
    bool forbiddenKnown = false;
    int missionType     = 0;  // `MissionMst+0x3c` (getMissionType 0x1ca2844, key Y4VoF8yu); 1 -> WaveBattleScene
};

// `getItemPermit` 0x1ca29d4 reads byte +0xba, which `MissionMstList::parseObject` 0x1c8dc54 fills from
// `fV4Jn13q`'s fourth int; `getForbiddenCmd` 0x1ca2a64 returns the string at +0xe0, token `0VCy3xHN`.
MissionRowRead readMissionRow(int missionId)
{
    MissionRowRead out;
    const std::string path = res::envPath("PROBE_MISSION_TABLE", "mst_decoded/F_MISSION_MST.ndjson");
    std::istringstream in(FileUtils::getInstance()->getStringFromFile(path));
    std::string line;
    while (std::getline(in, line))
    {
        bool have          = false;
        const long long id = jsonNum(line, "qo3PECw6", &have);
        if (!have || id != missionId)
            continue;
        out.found              = true;
        out.name               = jsonStr(line, "G4L0YIB2");
        out.missionType        = static_cast<int>(jsonNum(line, "Y4VoF8yu", nullptr));
        const std::string list = jsonStr(line, "fV4Jn13q");
        int index              = 0;
        std::size_t p          = 0;
        while (p <= list.size() && index <= 3)
        {
            const std::size_t c = list.find(':', p);
            if (index == 3)
            {
                out.itemPermit = std::atoi(list.substr(p, c == std::string::npos ? std::string::npos : c - p).c_str());
                break;
            }
            if (c == std::string::npos)
                break;
            p = c + 1;
            ++index;
        }
        bool haveCmd       = false;
        out.forbiddenCmd   = jsonStr(line, "0VCy3xHN", &haveCmd);
        out.forbiddenKnown = haveCmd;
        break;
    }
    return out;
}

// `condInfo`'s third field -- `setCondInfoStr` 0x1d0f584 fills +0x40/+0x48 from `wTMK0x5p` as
// `unwaresPer:backAttackPer:escapeFlg:losePermitFlg`; only `escapeFlg` has a reader (`isEscapeEnable` 0x2051eac).
int condField(const std::string& cond, int index)
{
    std::size_t p = 0;
    for (int i = 0; i < index; ++i)
    {
        p = cond.find(':', p);
        if (p == std::string::npos)
            return -1;
        ++p;
    }
    return std::atoi(cond.c_str() + p);
}

// The eight-flag element CSV (`Jn6BbR2P`, position i = element i+1), as indices, deduped.
void addElements(const std::string& csv, std::vector<int>& out)
{
    int idx       = 1;
    std::size_t p = 0;
    while (p <= csv.size() && idx <= 8)
    {
        const std::size_t c   = csv.find(',', p);
        const std::string tok = csv.substr(p, c == std::string::npos ? std::string::npos : c - p);
        if (std::atoi(tok.c_str()) != 0 && std::find(out.begin(), out.end(), idx) == out.end())
            out.push_back(idx);
        ++idx;
        if (c == std::string::npos)
            break;
        p = c + 1;
    }
}
}  // namespace

void BattleInputs::print(const char* tag) const
{
    for (const BattleInputRow& r : rows)
        printf("%s: %s <- %s\n", tag, r.field.c_str(), r.source.c_str());
}

BattleInputs resolveBattleInputs(int actedSlot)
{
    BattleInputs in;
    const prep::Loadout& load = prep::loadout();
    // The two projection roots, named where the record points: the defaults are `world.json`'s output, and a probe
    // may point both at another document's (the tutorial's).
    const std::string playerDir = envStr("PROBE_PLAYER_STATE", hostDir() + "/player_state");
    const std::string deckPath  = envStr("PROBE_PARTY_DECK", hostDir() + "/party_deck.tsv");

    // ---- serve: mission + phase, then the content the pair resolves to ----
    int mission = (load.set && load.missionId > 0) ? load.missionId : 1110101;
    // The served replies number a mission's phases from 1, and a single-phase mission has exactly ONE row -- so a
    // hardcoded 3 asked for a phase that never exists. Default to the lowest row the fixture holds.
    int phase        = (load.set && load.missionId > 0) ? load.phase : firstPhaseOf(1110101);
    in.missionSource = load.set && load.missionId > 0
                           ? "prep::Loadout (the departure page's mission)"
                           : "the probe default (no departure page ran; the mission-selection manager is not built)";
    const std::string missionEnv = envStr("PROBE_MISSION", "");
    const std::string phaseEnv   = envStr("PROBE_PHASE", "");
    if (!missionEnv.empty())
    {
        mission          = std::atoi(missionEnv.c_str());
        in.missionSource = "PROBE_MISSION=" + missionEnv;
    }
    if (!phaseEnv.empty())
    {
        phase            = std::atoi(phaseEnv.c_str());
        in.missionSource = "PROBE_PHASE=" + phaseEnv + (missionEnv.empty() ? " (mission from the loadout)" : "");
    }
    // A mission chosen at run time (PROBE_MISSION) may hold its phases at different numbers than the default
    // mission, so an unset PROBE_PHASE takes the lowest row of the mission actually selected.
    if (phaseEnv.empty() && !(load.set && load.missionId > 0))
    {
        const int first = firstPhaseOf(mission);
        if (first > 0)
            phase = first;
    }
    in.missionId   = mission;
    in.phase       = phase;
    in.contentSeed = static_cast<unsigned>(std::atoi(envStr("PROBE_BATTLE_SEED", "1").c_str()));
    in.battle      = resolveBattle(mission, phase, in.contentSeed);
    in.ok          = in.battle.ok;
    in.rows.push_back({rowText("serve mission=%d phase=%d contentSeed=%u", mission, phase, in.contentSeed),
                       in.missionSource + "; PROBE_BATTLE_SEED (the combat RNG is re-seeded per move, not here)"});
    // `PROBE_SURPRISE` overrides the phase row's own flag (0 = OFF) -- the oracle omits the token entirely, so the
    // column reads 0 everywhere and this is the only reachable source for the case.
    const std::string surpriseEnv = envStr("PROBE_SURPRISE", "");
    if (!surpriseEnv.empty())
    {
        in.battle.phase.unawares = surpriseEnv != "0";
        in.rows.push_back(
            {rowText("probe surprise=%s overrides the phase row", in.battle.phase.unawares ? "yes" : "no"),
             "PROBE_SURPRISE (the JP oracle omits `4K8t5dVh`; a wave battle would read the column)"});
    }
    const BattlePhaseRow& pr = in.battle.phase;
    in.rows.push_back(
        {rowText("serve phase row group='%s' bg=%d bgm=%d script='%s' turnLimit=%d unawares=%s rerun=%s continue=%s",
                 in.battle.groupId.c_str(), pr.bg, pr.bgm, pr.scriptId.c_str(), pr.turnLimit,
                 pr.unawares ? "yes" : "no", pr.rerunPermit ? "yes" : "no", pr.continuePermit ? "yes" : "no"),
         "tools/host/battle_content/phases.tsv (F_MISSION_PHASE_MST; k6Y8ysMA/4K8t5dVh/Us0znif6/T03qgLWA)"});

    // The mission row's permits. `F_MISSION_MST` ships (17,690 rows); its two permit fields are base-class
    // members, so no subclass reader is involved.
    const MissionRowRead mr = readMissionRow(mission);
    in.missionType          = mr.missionType;
    in.missionRowFound      = mr.found;
    in.missionName          = mr.name;
    in.permitsRead          = mr.found;
    in.itemPermit           = mr.itemPermit;
    in.forbiddenCmd         = mr.forbiddenCmd;
    const int escapeFlg     = condField(pr.condInfo, 2);
    in.missionRowSource =
        "mst_decoded/F_MISSION_MST.ndjson (item `fV4Jn13q[3]` -> +0xba; forbidden `0VCy3xHN` -> +0xe0); "
        "continue <- the phase row's `getContinuePermit` 0x1d0f7a8 (+0x90); escapeFlg <- `condInfo[2]` "
        "(`getEscapeFlg` 0x1d0f69c, the vector at +0x40 index 2)";
    if (!mr.found)
        in.rows.push_back({rowText("serve mission row %d ABSENT -- the permits are unread", mission),
                           "mst_decoded/F_MISSION_MST.ndjson (the table ships; this row does not resolve)"});
    else
        in.rows.push_back({rowText("serve mission row %d '%s' itemPermit=%s forbidden='%s' continue=%s escape=%s",
                                   mission, mr.name.c_str(), mr.itemPermit < 0 ? "?" : (mr.itemPermit ? "yes" : "no"),
                                   mr.forbiddenKnown ? mr.forbiddenCmd.c_str() : "?", pr.continuePermit ? "yes" : "no",
                                   escapeFlg < 0 ? "?" : (escapeFlg ? "yes" : "no")),
                           in.missionRowSource +
                               " -- `isEscapeEnable` 0x2051eac ANDs `getEscapeFlg` with NOT `isLastBattle`, "
                               "which is not modelled"});

    // ---- save: the party, in slot order ----
    // Precedence is `resolveParty`'s: PROBE_PARTY -> the departure loadout -> the save's deck -> the fixture.
    std::string partySource;
    const std::vector<PartySlot> slots = resolveParty(kBattleSlots, actedSlot, &partySource, mission);
    in.partySource                     = partySource;
    in.deckNo                          = activeDeckNo();
    in.rows.push_back({rowText("save party %zu slot(s)", slots.size()), partySource});
    // The slot's NAME, from the launcher (`save/current.json` -> PROBE_SLOT). Absent on a direct binary run, in
    // which case the two paths on the following rows already say which projection was read.
    const std::string slotName = envStr("PROBE_SLOT", "");
    if (!slotName.empty())
        in.rows.push_back({rowText("save slot '%s'", slotName.c_str()),
                           "PROBE_SLOT -- the launcher's `save/current.json`; `tools/dev_save.py` selects it"});
    in.rows.push_back({rowText("save deck currentDeckNo=%d", in.deckNo),
                       in.deckNo < 0 ? "no UserPartyDeckList.tsv under " + playerDir + " -- the held deck stands in"
                                     : playerDir + "/UserPartyDeckList.tsv (`getCurrentDeckNo` 0x1d7c7a4)"});
    in.rows.push_back({"save deck leader skill: ABSENT", "the save document carries no per-deck leader-skill id (G1)"});

    // The coherence rule 0x1ab4268 (`owned - equipped - partyMerged`; the client strips the excess). The
    // wearer operand is the client's own STORE count now; `wearers` is this battle's slots, a second opinion.
    UnitEquipInfoList* const store = equipStore();
    const auto storeDeck           = in.deckNo < 0 ? 0 : static_cast<UnitEquipInfoList::Deck>(in.deckNo);
    std::map<int, int> wearers;
    int incoherent = 0, differed = 0;
    for (std::size_t i = 0; i < slots.size(); ++i)
    {
        const PartySlot& slot = slots[i];
        const UnitView v      = unitView(slot.id, slot.instanceId);
        BattleUnitInput u;
        u.slot         = static_cast<int>(i) + 1;
        u.instanceId   = slot.instanceId != 0 ? slot.instanceId : v.instanceId;
        u.masterId     = slot.id;
        u.name         = slot.name;
        u.dir          = slot.dir;
        u.level        = v.inst.lv;
        u.exp          = v.inst.exp;
        u.lbId         = v.master.limitBurstId;
        u.lbLevel      = v.inst.lbLv;
        u.lbName       = v.master.limitBurstName;
        u.limitExLv    = v.inst.limitExLv;
        u.nvExLv       = v.inst.nvExLv;
        u.memberType   = slot.memberType;
        u.dispOrder    = slot.dispOrder;
        u.leader       = slot.isLeader();
        u.tribeCsv     = v.master.tribe;
        u.nvType       = v.master.nvType;
        u.dropCheckCnt = v.master.dropCheckCnt;
        u.acted        = slot.acted;
        u.companion    = load.set && load.companionId > 0 && i + 1 == slots.size();
        u.equip.assign(6, 0);
        for (const UnitEquipSlot& e : v.equip)
        {
            if (e.slot >= 1 && e.slot <= 6)
                u.equip[static_cast<std::size_t>(e.slot - 1)] = e.itemId;
            if (e.item == nullptr || !e.owned)
                continue;
            if (u.weaponRangeLo == 0 && !e.item->hitRange.empty())
            {
                int lo = 0, hi = 0;
                if (std::sscanf(e.item->hitRange.c_str(), "%d,%d", &lo, &hi) == 2)
                {
                    u.weaponRangeLo = lo;
                    u.weaponRangeHi = hi;
                }
            }
            if (!e.item->elementInflict.empty())
                addElements(e.item->elementInflict, u.equipElements);
            if (e.slot <= 2 &&
                std::find(u.handCategories.begin(), u.handCategories.end(), e.item->category) == u.handCategories.end())
                u.handCategories.push_back(e.item->category);
            ++wearers[e.itemId];
        }
        for (int s = 0; s < kStats; ++s)
        {
            u.base[s]      = unitStatAt(v.master, s, v.inst.lv);
            u.total[s]     = unitTotalStat(v, s);
            u.equipFlat[s] = u.total[s] - u.base[s];
        }
        for (int e = 0; e < 8; ++e)
        {
            u.ownElemResist[e]       = v.master.elementResist[e];
            u.equipVcElemResist[e]   = equipElementResistSum(v, e + 1) + visionCardElementResistSum(v, e + 1);
            u.beastElemResist[e]     = beastElementResistSum(v, e + 1);
            u.equipVcStatusResist[e] = equipStatusResistSum(v, e + 1) + visionCardStatusResistSum(v, e + 1);
            u.beastStatusResist[e]   = beastStatusResistSum(v, e + 1);
        }
        for (int id = 1; id <= 8; ++id)
            u.ownStatusResist[id - 1] = v.master.statusResist[id - 1];  // slot 8 (id 9) stays 0: past the array
        u.beastStatusResist[8] = beastStatusResistSum(v, 9);            // idx 9 is board-only (no master slot)
        u.deathResistTerm      = equipDeathResistSum(v) + visionCardDeathResistSum(v);
        u.nowHp                = u.total[0];
        u.nowMp                = u.total[1];
        u.carrierKnown         = false;
        for (const LearnedAbility& a : unitLearnedAbilities(v))
            u.learned.push_back(a.id);

        in.rows.push_back(
            {rowText("save slot %d inst=%lld unit=%d '%s' lv=%d lb=%d/%d limitEx=%d nvEx=%d dispOrder=%d memberType=%d "
                     "leader=%s%s",
                     u.slot, u.instanceId, u.masterId, u.name.c_str(), u.level, u.lbId, u.lbLevel, u.limitExLv,
                     u.nvExLv, u.dispOrder, u.memberType, u.leader ? "yes" : "no", u.companion ? " [companion]" : ""),
             playerDir + "/UserUnitInfo.tsv (instance-keyed) + " + deckPath + " (slot facts)"});
        in.rows.push_back(
            {rowText("save slot %d equipment 1..6 = %d,%d,%d,%d,%d,%d · ATK base %lld + equip %lld = %lld", u.slot,
                     u.equip[0], u.equip[1], u.equip[2], u.equip[3], u.equip[4], u.equip[5], u.base[2], u.equipFlat[2],
                     u.total[2]),
             playerDir + "/UserUnitEquipInfo.tsv + UserEquipItemInfo.tsv (owned counts) + equip_index.tsv (the "
                         "master flats)"});
        in.rows.push_back(
            {rowText("save slot %d components: friend/card absent, beast join not copied here -- the total is short by "
                     "them (G3)",
                     u.slot),
             "no projected table for the friend level or the unit's vision card (the esper join lives in UnitView)"});
        in.rows.push_back({rowText("save slot %d carrier nowHp/nowMp absent -- the unit enters at full (G7)", u.slot),
                           "the save document's roster rows carry no persistent carrier"});
        in.rows.push_back({rowText("save slot %d materia/vision card absent, beast not copied here · learned %zu id(s)",
                                   u.slot, u.learned.size()),
                           "G3 (no projected table) · unitLearnedAbilities (the shipped acquire rows x rarity/level)"});
        in.units.push_back(std::move(u));
    }
    store->setDeckNo(storeDeck);  // `equipItemIndex` is the CURRENT deck's map; never the whole index
    std::set<int> wornIds;
    for (const auto& [itemId, _] : wearers)
        wornIds.insert(itemId);
    for (const auto& [itemId, _] : store->equipItemIndex())
        wornIds.insert(itemId);  // the store also knows deck members this battle does not field

    for (int itemId : wornIds)
    {
        const int fromStore =
            static_cast<int>(store->wearersOf(0x15, itemId, kProjectedPartyType, storeDeck, {}).size());
        const int fromParty = wearers.count(itemId) ? wearers[itemId] : 0;
        const int held      = equipOwnedCount(itemId);
        // Only a count below the wearers is a real excess: an id worn with the type-21 list empty is roster-borne
        // and owned by the union rule (the starter kit). The serve path derives the count as max(#wearers, row)
        if (held > 0 && held < fromStore)
        {
            ++incoherent;
            in.rows.push_back(
                {rowText("save gear coherence item %d worn by %d unit(s) vs %d held", itemId, fromStore, held),
                 "the client would strip the excess (EQUIP_REMOVE_CONFIRM); the save is inconsistent"});
        }
        if (fromParty != fromStore)
        {
            ++differed;
            in.rows.push_back(
                {rowText("save gear item %d: the store counts %d wearer(s) in deck %lld, this party %d", itemId,
                         fromStore, storeDeck, fromParty),
                 "the store is the save's gear block for this deck, which names instances this battle does not "
                 "field; a probe or the departure loadout replaces the party -- REPORTED, not resolved"});
        }
    }
    const auto bucket         = store->store().find(storeDeck);
    const std::size_t records = bucket == store->store().end() ? 0 : bucket->second.size();
    in.rows.push_back(
        {rowText("save gear %zu id(s) worn, %zu store record(s) in deck %lld, %d store/party mismatch(es), %s",
                 wornIds.size(), records, storeDeck, differed,
                 incoherent == 0 ? "every owned count covers its wearers" : "INCONSISTENT -- see above"),
         "`checkEquipCountAddUnitForParty` 0x1ab4268 at wanted=0 (a static save adds nothing) with the wearers "
         "from getEquipedUserUnitNumWithPartyType 0x1da7780 -> 0x1da7170; the store is filed per (roster id, deck) "
         "row by UnitEquipResponse::readParam 0x1971034, with no member check"});

    // ---- save: the companion (the sixth slot, flagged in the client) ----
    in.companionId   = load.companionId;
    in.companionKind = load.companionId > 0 ? -1 : 0;  // the loadout carries no friend/reinforcement flag
    if (load.companionId > 0)
        in.companionName = lookupUnit(load.companionId).hasEn ? lookupUnit(load.companionId).nameEn
                                                              : lookupUnit(load.companionId).nameJp;
    in.rows.push_back(
        {rowText("save companion %d '%s' kind=%s", in.companionId, in.companionName.c_str(),
                 in.companionId == 0 ? "none" : "unread (the loadout has no friend/reinforcement flag)"),
         "prep::Loadout (the departure page); the client's `setFriendFlg`/`setReinforcementFlg` is not carried"});

    // ---- save: the bag (the carry list is not the bag) ----
    std::string bagPath;
    in.bag       = readBag(bagPath);
    in.bagSource = bagPath + " (a fixture; the save document's items have no projection)";
    in.carrySource =
        "UserCarryItemInfo -> BattlePartyItemList is not modelled (G6) -- the battle is shown the BAG, not a carry "
        "list";
    in.rows.push_back({rowText("save items bag %zu row(s)", in.bag.size()), in.bagSource});
    in.rows.push_back({"save items carry list ABSENT -- the bag stands in (G6)", in.carrySource});
    in.rows.push_back({"save items menu filter ABSENT (G6)", "`BattleItemMenuScene::setFilterById/Type` is unported"});

    // ---- save: the battle settings (the saved-options layer is unbuilt) ----
    in.autoRepeatEnable = std::atoi(envStr("PROBE_AUTO_REPEAT_ENABLE", "0").c_str()) != 0;
    in.repeatOff        = std::atoi(envStr("PROBE_BATTLE_REPEAT_OFF", "0").c_str()) != 0;
    in.settingsSource =
        "PROBE_AUTO_REPEAT_ENABLE / PROBE_BATTLE_REPEAT_OFF (the saved `UserConfigInfo` layer is unbuilt)";
    in.rows.push_back({rowText("save settings autoRepeat=%s repeatOff=%s", in.autoRepeatEnable ? "yes" : "no",
                               in.repeatOff ? "yes" : "no"),
                       in.settingsSource});

    // ---- derived: named, never copied ----
    in.rows.push_back({"derived S (the damage input contract) NOT copied",
                       "tools/state_schema.py owns it; `BattleUnitState`'s base/equip/total is its L0 slice"});
    in.rows.push_back({"derived turn runtime NOT copied", "BattleState + BattleTurn own it (state_inventory.md §3)"});
    return in;
}
