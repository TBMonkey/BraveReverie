// PrepState -- the departure page's chosen loadout: the battle's extrinsic inputs as one record.
// Why its own module: the prep screens WRITE it and the battle scene READS it, so this is the seam
// between the two; a second copy anywhere would let a tile and its sprite disagree.
// Cites: design/battle_prep/README.md §1 (every battle value currently comes from a probe) and §3 (the
// departure page's four panels). The client's own record is the save's party + the mission instance.
// Not modelled: decks, equipment, carried items, the companion's battle slot, the result handoff.

#pragma once

#include <string>
#include <vector>

namespace prep
{
// What the departure page hands onward. Process-lived, because the host has no save file: the client's
// equivalent is save state + the mission instance, neither of which is reconstructed here.
struct Loadout
{
    bool set        = false;  // a departure page produced this record
    int missionId   = 0;      // the mission the page was opened for
    int phase       = 1;      // the mission phase whose battle the departure starts
    int companionId = 0;      // 0 = no reinforcement chosen
    std::string companionName;
    std::vector<int> party;  // unit ids in slot order; the battle's slots 1..N
};

// The one record. A screen edits it in place and marks `set` only when DEPART is pressed.
Loadout& loadout();
void clear();

}  // namespace prep
