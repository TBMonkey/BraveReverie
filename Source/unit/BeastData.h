// BeastData -- the esper MASTER (`F_BEAST_STATUS_MST` joined `F_BEAST_MST`), the board pieces and the
// player's owned espers. A unit's linked esper contributes to its resist totals (`BattleCharacter`
// slot 194/195 -> `UserBeastInfo::getTotalElementResist` 0x1d73314): the status row keyed (beastId,
// RARE) plus the board-piece bonuses the owned beast unlocked. Data: `beast_index.tsv` +
// `beast_piece_index.tsv` (`tools/beast_index.py`) and `player_state/UserBeastInfo.tsv`.
#pragma once

#include <array>
#include <string>
#include <vector>

struct BeastItem
{
    int beastId = 0;            // `Iwfx42Wo`
    int rare    = 0;            // `9fW0TePj` (1..3) -- the status-row key half, NOT level
    int maxLv   = 0;            // `aU3o2D4t`
    int skillId = 0;            // `76LymtEu`
    std::string elementResist;  // `hn42BL3Q`, the 8-value CSV
    std::string statusResist;   // `D9Nb7jgd`, the 8-value CSV
    int boardId   = 0;          // `7h6SJfAH` (F_BEAST_MST join)
    int dispOrder = 0;          // `Z0EN6jSh`
    std::string nameJp;
    std::string thumImage;  // `BeastStatusMst::getThumImage()` +0xe0, wire token `79YMZxpD`
    // Parsed int stores: CSV position k is getter index k+1 (setter bases +0x54/+0x74, getters
    // +0x50/+4*idx and +0x70+4*idx -- the beast arrays are ints, not shorts).
    std::array<int, 8> elemResistArr{};
    std::array<int, 8> statusResistArr{};
};

/** One esper-board piece (`F_BEAST_BOARD_PIECE_MST`): bit indexes the HEX board string (see the .cpp). */
struct BeastPiece
{
    int beastId = 0;
    int pieceId = 0;
    int bit     = 0;  // indexes the HEX board string (4 pieces/char, MSB-first; helper 0x1a8a638)
    int type    = 0;  // 100-107 element resist, 200-208 status resist, 10-15 stats (updateExtStatus)
    int value   = 0;
    int cpCost  = 0;
    int rare    = 0;
};

/** The player's owned copy of an esper (`UserBeastInfo`): what the deck link resolves to. */
struct OwnedBeast
{
    int beastId = 0;
    int rare    = 0;    // `9fW0TePj` on the wire -- selects the status row with beastId
    int level   = 0;    // `7wV3QZ80`
    std::string board;  // the esper-board HEX string (4 pieces/char MSB-first; "0" = none learned)
};

/** Parse the CSVs into the int arrays (the client's setters, minus the wire). */
void parseBeastResistArrays(BeastItem& beast);

/** The status master row for (beastId, rare), or null when the table has none. */
const BeastItem* beastItem(int beastId, int rare);

/** The board pieces of one beast (empty when the table has none / failed to load). */
const std::vector<BeastPiece>& beastPieces(int beastId);

/** The player's owned esper by id, or null when not owned (the link then resolves to nothing). */
const OwnedBeast* ownedBeast(int beastId);

/** `updateExtStatus`'s element term for one getter element (1..8): learned pieces of type 99+elem. */
int beastBoardElementBonus(const std::vector<BeastPiece>& pieces, const std::string& board, int elem);

/** `updateExtStatus`'s status term for one getter index (1..9): learned pieces of type 199+idx. */
int beastBoardStatusBonus(const std::vector<BeastPiece>& pieces, const std::string& board, int statusIdx);
