// EquipSelfCheck.cpp -- see EquipSelfCheck.h. No Axmol dependency: the record and the store are plain C++,
// so this runs before any scene exists and cannot be masked by a render.

#include "equip/EquipSelfCheck.h"

#include "equip/UnitEquipInfo.h"
#include "equip/UnitEquipInfoList.h"

#include <cstdio>

namespace
{
int g_fail = 0;

void check(const char* what, bool ok)
{
    std::printf("EQUIPCHECK: %-58s %s\n", what, ok ? "[OK]" : "[FAIL]");
    if (!ok)
        ++g_fail;
}

// The captured payload's shape (`93Y6evuT`): slots 1..6, "@"-separated, 0 = empty.
const char* kSixSlots = "1-302000100@2-0@3-404000200@4-406000100@5-409000100@6-0";
}  // namespace

int equipSelfCheck()
{
    // 1. The six-wide parse: ids at slot-1, empties zero, and the vector is ALWAYS 6 (the resize+memset).
    UnitEquipInfo rec;
    rec.setEquipInfo(kSixSlots);
    {
        const auto& eq = rec.getEquipIdList(0);
        check("parser: payload -> six slots, ids at slot-1",
              eq.size() == 6 && eq[0] == 302000100 && eq[1] == 0 && eq[2] == 404000200 && eq[5] == 0);
    }

    // 2. A four-id materia string (the wire shape) still yields six, with 5-6 zero: 6 is storage width.
    rec.setMateriaInfo("1-100@2-200@3-300@4-400");
    {
        const auto& m = rec.getMateriaIdList(0);
        check("parser: four materia ids leave slots 5-6 zero", m.size() == 6 && m[3] == 400 && m[4] == 0 && m[5] == 0);
    }

    // 3. `|` separates sections, and section i lands in section i.
    rec.setEquipInfo("1-11@2-22|3-33");
    check("parser: '|' makes one section per deck",
          rec.equip().size() == 2 && rec.equip()[0][0] == 11 && rec.equip()[1][2] == 33);

    // 4. An out-of-range deck returns the client's static: six zeros, never a crash.
    check("getter: out-of-range deck returns six zeros",
          rec.getEquipIdList(9).size() == 6 && rec.getEquipIdList(9)[0] == 0);

    // 5. An out-of-range slot is dropped (DEPARTURES U-15), and the width stays six.
    rec.setEquipInfo("7-999@1-5");
    check("parser: slot 7 is refused, slot 1 still applies", rec.equip()[0].size() == 6 && rec.equip()[0][0] == 5);

    // 6. changeEquip grows to deck+1 and returns that deck's DISPLACED id -- 0 for a deck just created,
    // which is where this check first failed: the displacement shows on the deck that already held the id.
    {
        const int fresh = rec.changeEquip(0, 4242, 3);
        const int moved = rec.changeEquip(0, 9999, 0);
        check("change: grows to deck+1 and stores there",
              fresh == 0 && rec.equip().size() == 4 && rec.equip()[3][0] == 4242);
        check("change: returns the displaced id on the same deck", moved == 5);
    }

    // 7. Skins: the ":" split takes the LAST piece, and the result APPENDS.
    {
        UnitEquipInfo skin;
        const bool ok = skin.setSkinInfo("1790398583888:7");
        check("skin: last ':' piece is the id, appended",
              ok && skin.skinIds().size() == 1 && skin.getSkinId(100000315, 0, false) == 7);
        check("skin: an NV unit reads entry 0 regardless of index", skin.getSkinId(100000315, 1, true) == 7);
        check("skin: empty input refuses instead of throwing (U-15)", !skin.setSkinInfo(""));
    }

    // 8. The store is keyed (deck, unit): the same unit id in two decks is two DISTINCT nodes.
    {
        UnitEquipInfoList* list = UnitEquipInfoList::shared(1);
        list->setDeckNo(1);
        list->getObject("X");  // creates the node, record still null
        list->setDeckNo(2);
        list->getObject("X");
        const auto& store = list->store();
        check("store: one node per (deck, unit), not one per unit",
              store.count(1) == 1 && store.count(2) == 1 && store.at(1).count("X") == 1 && store.at(2).count("X") == 1);
        check("store: getObject for an unset record returns null", list->getObject(1, "X") == nullptr);
        // deckNoList() reads the 0x40 index, which only setObject maintains -- asserted once that lands.
    }

    // 9. Party type and deck are separate axes; slot 3 is the one setDeckNo forces to 0.
    {
        UnitEquipInfoList* a = UnitEquipInfoList::shared(1);
        UnitEquipInfoList* b = UnitEquipInfoList::shared(2);
        check("party type: shared(1) != shared(2)", a != b);
        check("party type: the default is slot 1", UnitEquipInfoList::shared() == a);
        b->setDeckNo(7);
        check("deck: an ordinary instance keeps its deck", b->deckNo() == 7);
        UnitEquipInfoList* pinned = UnitEquipInfoList::shared(3);
        pinned->setDeckNo(7);
        check("deck: slot 3 is forced to deck 0", pinned->deckNo() == 0);
        UnitEquipInfoList::setTemporaryInstance(b);
        check("party type: currentPartyType() follows the temporary instance",
              UnitEquipInfoList::currentPartyType() == 2);
        UnitEquipInfoList::setTemporaryInstance(nullptr);
    }

    // 10. The vision-card index (0x70/0x88): idempotent add, remove keeps the key, unknown card is created.
    {
        std::map<std::string, std::vector<std::string>> idx;
        UnitEquipInfoList* list = UnitEquipInfoList::shared(1);
        list->addEquipedUserVisionCardId("CARD1", "A", idx);
        list->addEquipedUserVisionCardId("CARD1", "A", idx);
        list->addEquipedUserVisionCardId("CARD1", "B", idx);
        check("index: duplicate add is idempotent, a second wearer appends",
              idx["CARD1"].size() == 2 && idx["CARD1"][0] == "A" && idx["CARD1"][1] == "B");
        list->removeEquipedUserVisionCardId("CARD1", "A", idx);
        check("index: removing one wearer leaves the other", idx["CARD1"].size() == 1 && idx["CARD1"][0] == "B");
        list->removeEquipedUserVisionCardId("CARD1", "B", idx);
        check("index: removing the LAST wearer keeps the key, empty", idx.count("CARD1") == 1 && idx["CARD1"].empty());
        list->removeEquipedUserVisionCardId("CARD9", "Z", idx);
        check("index: unknown card is CREATED empty by the emplace", idx.count("CARD9") == 1 && idx["CARD9"].empty());
        check("index: keyed by CARD id, the value is the unit", idx.count("A") == 0 && idx.count("B") == 0);
    }

    // 11. The int-keyed index: key = ITEM ID, token = `<section>-<slot>`, one element per unit.
    {
        UnitEquipInfoList* list = UnitEquipInfoList::shared(1);
        std::map<int, std::vector<std::string>> idx;
        list->addEquipedUserUnitId(302000100, "A", 0, idx, "", 0);
        check("equip index: first item of a unit", idx[302000100].size() == 1 && idx[302000100][0] == "A:0-0");
        list->addEquipedUserUnitId(302000100, "A", 0, idx, "", 3);
        check("equip index: same section APPENDS a new element (no replace)",
              idx[302000100].size() == 2 && idx[302000100][0] == "A:0-0" && idx[302000100][1] == "A:0-3");
        list->addEquipedUserUnitId(302000100, "A", 2, idx, "", 0);
        check("equip index: a second section APPENDS a token to the first element", idx[302000100][0] == "A:0-0,2-0");
        list->addEquipedUserUnitId(404000200, "A", 0, idx, "", 1);
        check("equip index: a second item id is a second key", idx[404000200][0] == "A:0-1");
        list->addEquipedUserUnitId(302000100, "B", 0, idx, "", 0);
        check("equip index: a second unit is a third element",
              idx[302000100].size() == 3 && idx[302000100][2] == "B:0-0");
        check("equip index: keyed by ITEM ID, never by the item TYPE",
              idx.count(302000100) == 1 && idx.count(0x15) == 0 && idx.count(0x16) == 0);
    }

    // 12. The int-keyed REMOVE: the token goes, an emptied ELEMENT leaves the vector, the last takes the key.
    // The changingEquipFlg half of branch B is unreachable until setObject can create a record.
    {
        UnitEquipInfoList* list = UnitEquipInfoList::shared(1);
        std::map<int, std::vector<std::string>> idx;
        std::string request;
        list->addEquipedUserUnitId(302000100, "A", 0, idx, "", 0);
        list->addEquipedUserUnitId(302000100, "A", 1, idx, "", 1);  // a second SECTION, so two tokens
        list->removeEquipedUserUnitId(302000100, "A", 0, idx, "", request, 0);
        check("remove: the token leaves, the rest of the element stands",
              idx[302000100].size() == 1 && idx[302000100][0] == "A:1-1");
        check("remove: the request string carries the removed SECTION", request == "0");
        list->removeEquipedUserUnitId(302000100, "A", 1, idx, "", request, 1);
        check("remove: emptying the element erases the item-id key", idx.count(302000100) == 0);

        // A section/slot pair is the token's identity: the wrong slot is a MISS and leaves `request` alone.
        std::map<int, std::vector<std::string>> miss;
        list->addEquipedUserUnitId(302000100, "A", 0, miss, "", 0);
        request = "UNTOUCHED";
        list->removeEquipedUserUnitId(302000100, "A", 0, miss, "", request, 3);
        check("remove: a slot mismatch is a no-op",
              miss[302000100].size() == 1 && miss[302000100][0] == "A:0-0" && request == "UNTOUCHED");

        // Branch B: a NON-EMPTY `x` sends the whole token list -- including the token being removed.
        std::map<int, std::vector<std::string>> b;
        list->addEquipedUserUnitId(302000100, "A", 0, b, "", 0);
        list->addEquipedUserUnitId(302000100, "A", 1, b, "", 1);
        request.clear();
        list->removeEquipedUserUnitId(302000100, "A", 0, b, "ctx", request, 0);
        check("remove: a non-empty x sends the TOKEN LIST, removed token included", request == "0-0,1-1");
        check("remove: ...and the token is removed all the same",
              b[302000100].size() == 1 && b[302000100][0] == "A:1-1");

        // Another unit's element is not touched, and an unknown item id is a no-op.
        std::map<int, std::vector<std::string>> two;
        list->addEquipedUserUnitId(302000100, "A", 0, two, "", 0);
        list->addEquipedUserUnitId(302000100, "B", 0, two, "", 0);
        list->removeEquipedUserUnitId(302000100, "A", 1, two, "", request, 1);
        check("remove: only the named unit's element is touched",
              two[302000100].size() == 2 && two[302000100][0] == "A:0-0" && two[302000100][1] == "B:0-0");
        request.clear();
        list->removeEquipedUserUnitId(404000200, "A", 0, two, "", request, 0);
        check("remove: an absent item id is a no-op", two.count(302000100) == 1 && request.empty());
    }

    // 13. setObject -> the indexes and the store, then removeEquipInfo -> everything gone. The record's
    // lifetime moves into the list (the client's retain), so the fixture allocates and never deletes it.
    {
        UnitEquipInfoList* list = UnitEquipInfoList::shared(1);
        list->setDeckNo(0);
        auto* rec = new UnitEquipInfo();
        rec->setEquipInfo("1-302000100@2-0@3-404000200");
        rec->setMateriaInfo("1-504227625");
        rec->setVisionCardInfo("CARD1");
        rec->setSkinId(7, 0);
        list->setObject(rec, "A");
        check("setObject: the record lands in the store at (deck, unit)", list->getObject(0, "A") == rec);
        check("setObject: equip ids are indexed by ITEM ID with `<section>-<slot>`",
              list->equipItemIndex()[302000100][0] == "A:0-0" && list->equipItemIndex()[404000200][0] == "A:0-2");
        check("setObject: an empty slot is skipped", list->equipItemIndex().count(0) == 0);
        check("setObject: materia goes to its own index", list->materiaIndex()[504227625][0] == "A:0-0");
        auto& vc            = list->visionCardIndex();    // the current deck's map
        const auto& skinAll = list->secondStringIndex();  // secondStringIndex() is the WHOLE index
        check("setObject: the vision card is keyed by CARD id", vc.count("CARD1") == 1 && vc["CARD1"][0] == "A");
        check("setObject: the skin id reaches the second string index",
              skinAll.at(0).count("7") == 1 && skinAll.at(0).at("7").at(0) == "A");

        list->removeEquipInfo("A");
        check("removeEquipInfo: the store node is gone", list->getObject(0, "A") == nullptr);
        check("removeEquipInfo: every index entry for the unit is gone",
              list->equipItemIndex().count(302000100) == 0 && list->materiaIndex().count(504227625) == 0 &&
                  vc["CARD1"].empty() && skinAll.at(0).at("7").empty());
        check("removeEquipInfo: the deck bucket still exists (removeObject creates it)", list->store().count(0) == 1);

        // A miss is a no-op (the client erases end() there -- DEPARTURES U-15).
        list->removeObject("NOBODY");
        check("removeObject: a miss is refused, not UB", list->getObject(0, "NOBODY") == nullptr);
        check("setObject: a null record is refused (U-15)",
              (list->setObject(nullptr, "A"), list->getObject(0, "A") == nullptr));

        // Replacing a record drops the old one: the indexes follow the NEW record, not the old.
        auto* first = new UnitEquipInfo();
        first->setEquipInfo("1-302000100");
        list->setObject(first, "B");
        auto* second = new UnitEquipInfo();
        second->setEquipInfo("1-404000200");
        list->setObject(second, "B");
        check("setObject: a replacement swaps the unit's id in the index",
              list->equipItemIndex().count(302000100) == 0 && list->equipItemIndex()[404000200].size() == 1 &&
                  list->getObject(0, "B") == second);
    }

    // 14. The wearer count is DECK-SCOPED: getEquipedUserUnitIdMap loads the current deck (+0xa0), so two
    // decks of ONE party type do not share the count, and a second party type has its own list entirely.
    {
        UnitEquipInfoList* list = UnitEquipInfoList::shared(1);
        list->setDeckNo(0);
        list->addEquipedUserUnitId(302000100, "A", 0, list->mapForItemType(0x15), "", 0);
        list->addEquipedUserUnitId(302000100, "B", 0, list->mapForItemType(0x15), "", 1);
        check("count: two wearers in this deck", list->equipedUserUnitNum(0x15, 302000100) == 2);
        check("count: an unknown item id is zero", list->equipedUserUnitNum(0x15, 999) == 0);
        list->setDeckNo(1);
        check("count: the SAME party type's other deck counts zero (deck-scoped, ldr [this,#0xa0])",
              list->equipedUserUnitNum(0x15, 302000100) == 0);
        list->setDeckNo(0);
        list->addEquipedUserUnitId(504227625, "A", 0, list->mapForItemType(0x16), "", 0);
        check("count: item type 0x16 reads the materia index", list->equipedUserUnitNum(0x16, 504227625) == 1);
        check("count: 0x16 is the materia index, so the equip count does not see it",
              list->equipedUserUnitNum(0x15, 504227625) == 0);
        UnitEquipInfoList* other = UnitEquipInfoList::shared(2);
        check("count: a second party type has its own (empty) list", other->equipedUserUnitNum(0x15, 302000100) == 0);
    }

    // 15. The party-type-wide wearer list: one deck of one party type, minus the excluded ids, temporary restored.
    {
        UnitEquipInfoList* list = UnitEquipInfoList::shared(1);
        list->removeAllObjects();
        list->setDeckNo(0);
        list->addEquipedUserUnitId(302000100, "A", 0, list->mapForItemType(0x15), "", 0);
        list->addEquipedUserUnitId(302000100, "B", 0, list->mapForItemType(0x15), "", 1);
        const auto both = list->wearersOf(0x15, 302000100, 1, 0, {});
        check("wearersOf: two wearers of one item, in index order",
              both.size() == 2 && both[0] == "A" && both[1] == "B");
        const auto one = list->wearersOf(0x15, 302000100, 1, 0, {"A"});
        check("wearersOf: an id in exclude is dropped", one.size() == 1 && one[0] == "B");
        check("wearersOf: another deck of the same party type is NOT a wearer",
              list->wearersOf(0x15, 302000100, 1, 1, {}).empty());
        // The client leaves the party type's list on the deck it was asked about (the tail writes the saved deck
        // into a NEWLY created instance, not back onto the existing one), so the caller must set it again.
        check("wearersOf: the party type's list is left on the requested deck", list->deckNo() == 1);
        list->setDeckNo(0);
        list->addEquipedUserUnitId(302000100, "C", 0, list->mapForItemType(0x15), "", 2);
        check("wearersOf: a third wearer joins the same element list",
              list->wearersOf(0x15, 302000100, 1, 0, {}).size() == 3);
        UnitEquipInfoList* savedTemp = UnitEquipInfoList::shared(2);
        UnitEquipInfoList::setTemporaryInstance(savedTemp);
        list->wearersOf(0x15, 302000100, 1, 0, {});
        check("wearersOf: the temporary instance is RESTORED", UnitEquipInfoList::temporary() == savedTemp);
        UnitEquipInfoList::setTemporaryInstance(nullptr);
    }

    // 16. loadDeck: the projection's rows in, records and indexes out -- through the client's own parser.
    {
        UnitEquipInfoList* list = UnitEquipInfoList::shared(1);
        list->removeAllObjects();
        std::vector<UnitEquipInfoList::DeckRow> rows(3);
        rows[0].instanceId = "1000";
        rows[0].slots[0]   = 302000100;  // slot 1
        rows[0].slots[4]   = 405000200;  // slot 5
        rows[1].instanceId = "1001";
        rows[1].slots[0]   = 302000100;
        rows[2].instanceId = "1002";  // wears nothing: no record, because the index is the fact
        list->loadDeck(0, rows);
        check("loadDeck: one record per row that wears something, at (deck, instance)",
              list->getObject(0, "1000") != nullptr && list->getObject(0, "1001") != nullptr &&
                  list->getObject(0, "1002") == nullptr);
        check("loadDeck: the row's 1-based slots land at the record's 0-based positions",
              list->getObject(0, "1000")->equip()[0][0] == 302000100 &&
                  list->getObject(0, "1000")->equip()[0][4] == 405000200);
        check("loadDeck: the reverse index is built by setObject",
              list->equipedUserUnitNum(0x15, 302000100) == 2 &&
                  list->wearersOf(0x15, 405000200, 1, 0, {}) == std::vector<UnitEquipInfoList::UnitId>{"1000"});
        list->loadDeck(1, {});
        check("loadDeck: another deck of the same party type counts zero",
              list->equipedUserUnitNum(0x15, 302000100) == 0);
        list->removeAllObjects();
        list->setDeckNo(0);
    }

    // 17. getWithCreate: the record is materialised in the CURRENT deck, once, and it starts empty.
    {
        UnitEquipInfoList* list = UnitEquipInfoList::shared(1);
        list->removeAllObjects();
        list->setDeckNo(0);
        UnitEquipInfo* const made = list->getWithCreate("1000");
        check("getWithCreate: an unknown unit gets an EMPTY record in the current deck",
              made != nullptr && made->equip().size() == 1 && made->equip()[0].empty() &&
                  list->getObject(0, "1000") == made);
        check("getWithCreate: a second call returns the SAME record", list->getWithCreate("1000") == made);
        check("getWithCreate: an empty record indexes nothing", list->equipedUserUnitNum(0x15, 302000100) == 0);
        UnitEquipInfo* const other = (list->setDeckNo(1), list->getWithCreate("1000"));
        check("getWithCreate: the deck is the list's current one, so deck 1 gets its own record",
              other != made && list->getObject(0, "1000") == made);
        list->removeAllObjects();
        list->setDeckNo(0);
    }

    // 17. changeEquipItem: the transaction whole -- displaced return, index agreement, clear, auto-create,
    // invalid type, branch-B cleanup, steal-token replace (the screen wrapper's clear is not this fn's).
    {
        UnitEquipInfoList* list = UnitEquipInfoList::shared(1);
        list->removeAllObjects();
        list->setDeckNo(0);
        UnitEquipInfo* rec = list->getWithCreate("U1");
        rec->changeEquip(0, 111, 0);
        rec->changeEquip(1, 222, 0);
        list->addEquipedUserUnitId(111, "U1", 0, list->mapForItemType(0x15), "", 0);
        list->addEquipedUserUnitId(222, "U1", 0, list->mapForItemType(0x15), "", 1);
        const int displaced = list->changeEquipItem("U1", 0, 0x15, 333, 0, "");
        check("changeEquipItem: returns the displaced id", displaced == 111);
        check("changeEquipItem: record and index agree after replace", rec->getEquipIdList(0)[0] == 333 &&
                                                                           list->equipedUserUnitNum(0x15, 111) == 0 &&
                                                                           list->equipedUserUnitNum(0x15, 333) == 1);
        const int cleared = list->changeEquipItem("U1", 0, 0x15, 0, 0, "");
        check("changeEquipItem: clear (newId 0) displaces and adds nothing",
              cleared == 333 && rec->getEquipIdList(0)[0] == 0 && list->equipedUserUnitNum(0x15, 333) == 0);
        check("changeEquipItem: missing record is auto-created",
              list->changeEquipItem("U2", 2, 0x15, 444, 0, "") == 0 && list->getObject(0, "U2") != nullptr &&
                  list->getObject(0, "U2")->getEquipIdList(0)[2] == 444);
        const int badType = list->changeEquipItem("U1", 1, 0x99, 555, 0, "");
        check("changeEquipItem: invalid type leaves the record, returns 0, adds to the materia map",
              badType == 0 && rec->getEquipIdList(0)[1] == 222 && list->equipedUserUnitNum(0x16, 555) == 1 &&
                  list->equipedUserUnitNum(0x15, 555) == 0);
        // Branch-B cleanup (cross-section): U1 wears 777 at section0-slot1 and section1-slot2; changing
        // section0-slot1 with x non-empty and the flag clear hands back the whole token list.
        rec->changeEquip(1, 777, 0);
        rec->changeEquip(2, 777, 1);
        list->mapForItemType(0x15)[777] = {"U1:0-1,1-2"};  // white-box: the add upsert keeps one token per section
        rec->setChangingEquipFlg(false);
        const int stolen = list->changeEquipItem("U1", 1, 0x15, 888, 0, "wearer");
        // At 0x1da4888 the client skips the token whose section matches the call and zeroes the OTHER
        // section's copy; its index token then goes stale (the cleanup touches the record only).
        check("changeEquipItem: branch-B cleanup zeroes the other section's copy",
              stolen == 777 && rec->getEquipIdList(1)[2] == 0 && rec->getEquipIdList(0)[1] == 888 &&
                  list->equipedUserUnitNum(0x15, 777) == 1);
        // Steal-token replace: re-adding the same item at another slot replaces the index token; the
        // record's old slot is cleared by the screen wrapper (removeUnitEquipFirst), not by this fn.
        list->changeEquipItem("U1", 4, 0x15, 888, 0, "");
        // The bare transaction appends a SECOND element for the same item (the wrapper's
        // removeUnitEquipFirst is what clears the old slot in the client flow -- not this fn).
        check("changeEquipItem: re-adding the same item appends a second element",
              list->equipedUserUnitNum(0x15, 888) == 2 && rec->getEquipIdList(0)[4] == 888 &&
                  rec->getEquipIdList(0)[1] == 888 && list->mapForItemType(0x15)[888].size() == 2 &&
                  list->mapForItemType(0x15)[888][0] == "U1:0-1" && list->mapForItemType(0x15)[888][1] == "U1:0-4");
        check("changeEquipItem: out-of-range slot returns -1 (host guard U-15); the index add still runs",
              list->changeEquipItem("U1", 6, 0x15, 9, 0, "") == -1 && list->equipedUserUnitNum(0x15, 9) == 1);
        list->removeAllObjects();
        list->setDeckNo(0);
    }

    std::printf("EQUIPCHECK: %d failure(s)\n", g_fail);
    return g_fail;
}
