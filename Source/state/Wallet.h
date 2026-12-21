#pragma once
// state/Wallet -- the read-side view of a save slot's holdings (contract currency_matrix.md §1-2).
// Layer 0: no Axmol headers, the slot directory passed in. Pure reads; nothing here writes.

#include <string>
#include <vector>

namespace state
{
/** One inventory row as `save.json` carries it: item_type (20 bag, 22 materia, 23 important/ticket),
 *  item id, count. Equipment rows carry type 21 implicitly (the block itself is the type). */
struct WalletItem
{
    int type        = 0;
    int id          = 0;
    long long count = 0;
};

struct Wallet
{
    long long lapisFree   = 0;
    long long lapisPaid   = 0;
    long long gil         = 0;
    long long friendPoint = 0;
    std::vector<WalletItem> items;      // save.inventory.items (item_type, item_id, count)
    std::vector<WalletItem> equipment;  // save.inventory.equipment (item_id, count; type 21)
    std::vector<int> visionCardIds;     // save.vision_cards[].vc_id
    std::vector<int> rosterMasterIds;   // save.roster[].master_id

    /** The contract section 1 table: the client's getItemNum answer for (kind, itemId). 10 counts
     *  roster rows; 20/22/23 sum items by (type, id); 21 sums equipment; 27 counts vision cards;
     *  30 is gil's low 32 bits (client fidelity); 50 free+paid; 51 friend point; else 0. */
    long long held(int kind, int itemId) const;
};

/** Read `<slotDir>/save.json` into `out`. Missing `inventory`, `items`, `equipment`, `vision_cards` or
 *  `roster` blocks default to empty; an unreadable or malformed document returns false with `error`. */
bool readWallet(const std::string& slotDir, Wallet& out, std::string& error);

/** The one slot directory the gacha screens read: `PROBE_GACHA_SAVE` when non-empty, else `PROBE_SLOT_DIR`
 *  when non-empty (what `live_run.sh` sets -- the current slot pt12), else empty. Pure env reads; no Axmol. */
std::string resolveSlotDir();
}  // namespace state
