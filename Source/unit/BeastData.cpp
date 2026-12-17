// BeastData.cpp -- the esper master + board-piece + owned loaders and the board-bonus fold (see
// BeastData.h). Loaded ONCE, lazily; every shape mismatch is a reported failure, never a guess.

#include "BeastData.h"
#include "res/ResourceProvider.h"  // `res::path`: a logical path resolved through the packs
#include "unit/UnitView.h"         // same-domain umbrella chain (playerState + loadRowTable), as UnitAbilities.h

#include <cstdio>
#include <cstdlib>
#include <map>
#include <sstream>
#include <utility>

namespace
{
constexpr const char* kMasterCols[]    = {"beastId",      "rare",    "maxLv",     "skillId", "elementResist",
                                          "statusResist", "boardId", "dispOrder", "nameJp",  "thumImage"};
constexpr std::size_t kMasterColsCount = sizeof(kMasterCols) / sizeof(kMasterCols[0]);
constexpr const char* kPieceCols[]     = {"beastId", "pieceId", "bit", "type", "value", "cpCost", "rare"};
constexpr std::size_t kPieceColsCount  = sizeof(kPieceCols) / sizeof(kPieceCols[0]);

void splitTabs(const std::string& line, std::vector<std::string>& out)
{
    out.clear();
    std::size_t start = 0;
    for (;;)
    {
        const std::size_t tab = line.find('\t', start);
        if (tab == std::string::npos)
        {
            out.push_back(line.substr(start));
            return;
        }
        out.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
}

int toInt(const std::string& s)
{
    return std::atoi(s.c_str());
}

// The `#cols` check shared by both masters: the named columns must match in order (appended columns
// are tolerated and ignored); a mismatch is reported loudly. Returns false after reporting.
bool checkHeader(const std::vector<std::string>& f,
                 const char* const* cols,
                 std::size_t count,
                 const std::string& path,
                 const char* tag)
{
    bool ok = f.size() >= count + 1;
    for (std::size_t i = 1; ok && i <= count; ++i)
        ok = f[i] == cols[i - 1];
    if (!ok)
        printf(
            "%s: %s: the #cols header does not match this build's columns -- regenerate with "
            "tools/beast_index.py\n",
            tag, path.c_str());
    return ok;
}

struct BeastTables
{
    bool loaded = false;
    std::map<std::pair<int, int>, BeastItem> items;  // (beastId, rare) -> status row
    std::map<int, std::vector<BeastPiece>> pieces;   // beastId -> board pieces
    std::map<int, OwnedBeast> owned;                 // beastId -> the player's copy
};

const BeastTables& tables()
{
    static const BeastTables t = [] {
        BeastTables out;

        // ---- the status master: beast_index.tsv --------------------------------------------------
        const std::string masterPath = res::envPath("PROBE_BEAST_INDEX", "ffbe/beast_index.tsv");
        const std::string text       = ax::FileUtils::getInstance()->getStringFromFile(masterPath);
        if (text.empty())
            printf("BEASTDATA: cannot read %s -- no esper master; the master terms are OFF\n", masterPath.c_str());
        else
        {
            std::istringstream in(text);
            std::string line;
            std::vector<std::string> f;
            bool headerChecked = false;
            bool masterBad     = false;
            while (std::getline(in, line))
            {
                if (!line.empty() && line.back() == '\r')
                    line.pop_back();
                if (line.empty())
                    continue;
                if (line[0] == '#')
                {
                    if (line.rfind("#cols\t", 0) == 0)
                    {
                        splitTabs(line, f);
                        if (!checkHeader(f, kMasterCols, kMasterColsCount, masterPath, "BEASTDATA"))
                        {
                            masterBad = true;
                            break;
                        }
                        headerChecked = true;
                    }
                    continue;
                }
                if (!headerChecked)
                {
                    printf("BEASTDATA: %s has no #cols header -- regenerate with tools/beast_index.py\n",
                           masterPath.c_str());
                    masterBad = true;
                    break;
                }
                splitTabs(line, f);
                if (f.size() < kMasterColsCount)
                {
                    printf(
                        "BEASTDATA: %s: a row has %zu fields, expected at least %zu -- regenerate with "
                        "tools/beast_index.py\n",
                        masterPath.c_str(), f.size(), kMasterColsCount);
                    masterBad = true;
                    break;
                }
                BeastItem beast;
                beast.beastId       = toInt(f[0]);
                beast.rare          = toInt(f[1]);
                beast.maxLv         = toInt(f[2]);
                beast.skillId       = toInt(f[3]);
                beast.elementResist = f[4];
                beast.statusResist  = f[5];
                beast.boardId       = toInt(f[6]);
                beast.dispOrder     = toInt(f[7]);
                beast.nameJp        = f[8];
                beast.thumImage     = f[9];  // `getThumImage()` +0xe0, token `79YMZxpD` -- the party box's portrait
                parseBeastResistArrays(beast);
                out.items[{beast.beastId, beast.rare}] = beast;
            }
            if (!headerChecked && !masterBad)
            {
                printf("BEASTDATA: %s has no #cols header -- regenerate with tools/beast_index.py\n",
                       masterPath.c_str());
            }
            if (!masterBad)
                printf("BEASTDATA: beast_index %4zu row(s) <- %s\n", out.items.size(), masterPath.c_str());
        }

        // ---- the board pieces: beast_piece_index.tsv ---------------------------------------------
        const std::string piecePath = res::envPath("PROBE_BEAST_PIECE_INDEX", "ffbe/beast_piece_index.tsv");
        const std::string pieceText = ax::FileUtils::getInstance()->getStringFromFile(piecePath);
        if (pieceText.empty())
            printf("BEASTDATA: cannot read %s -- no board pieces; the board bonuses are OFF\n", piecePath.c_str());
        else
        {
            std::istringstream in(pieceText);
            std::string line;
            std::vector<std::string> f;
            bool headerChecked = false;
            bool pieceBad      = false;
            while (std::getline(in, line))
            {
                if (!line.empty() && line.back() == '\r')
                    line.pop_back();
                if (line.empty())
                    continue;
                if (line[0] == '#')
                {
                    if (line.rfind("#cols\t", 0) == 0)
                    {
                        splitTabs(line, f);
                        if (!checkHeader(f, kPieceCols, kPieceColsCount, piecePath, "BEASTDATA"))
                        {
                            pieceBad = true;
                            break;
                        }
                        headerChecked = true;
                    }
                    continue;
                }
                if (!headerChecked)
                {
                    printf("BEASTDATA: %s has no #cols header -- regenerate with tools/beast_index.py --pieces\n",
                           piecePath.c_str());
                    pieceBad = true;
                    break;
                }
                splitTabs(line, f);
                if (f.size() < kPieceColsCount)
                {
                    printf(
                        "BEASTDATA: %s: a row has %zu fields, expected at least %zu -- regenerate with "
                        "tools/beast_index.py --pieces\n",
                        piecePath.c_str(), f.size(), kPieceColsCount);
                    pieceBad = true;
                    break;
                }
                BeastPiece piece;
                piece.beastId = toInt(f[0]);
                piece.pieceId = toInt(f[1]);
                piece.bit     = toInt(f[2]);
                piece.type    = toInt(f[3]);
                piece.value   = toInt(f[4]);
                piece.cpCost  = toInt(f[5]);
                piece.rare    = toInt(f[6]);
                out.pieces[piece.beastId].push_back(piece);
            }
            if (!headerChecked && !pieceBad)
            {
                printf("BEASTDATA: %s has no #cols header -- regenerate with tools/beast_index.py --pieces\n",
                       piecePath.c_str());
            }
            if (!pieceBad)
                printf("BEASTDATA: beast_piece_index %4zu beast(s) <- %s\n", out.pieces.size(), piecePath.c_str());
        }

        // ---- the owned espers: UserBeastInfo.tsv (esperId -> rare/level/board) --------------------
        const std::string ownedPath = res::file(playerState().dir, "UserBeastInfo.tsv");
        std::map<long long, std::map<std::string, std::string>> rows;
        const long long nOwned = loadRowTable(ownedPath, rows);
        if (nOwned == 0)
            printf("BEASTDATA: %s has no rows -- no owned esper resolves; beast terms contribute 0\n",
                   ownedPath.c_str());
        for (const auto& [id, row] : rows)
        {
            OwnedBeast owned;
            owned.beastId            = static_cast<int>(id);
            const auto rare          = row.find("rare");
            owned.rare               = rare == row.end() ? 0 : toInt(rare->second);
            const auto level         = row.find("level");
            owned.level              = level == row.end() ? 0 : toInt(level->second);
            const auto board         = row.find("board");
            owned.board              = board == row.end() ? std::string() : board->second;
            out.owned[owned.beastId] = owned;
        }
        printf("BEASTDATA: owned    %4lld esper row(s) <- %s\n", nOwned, ownedPath.c_str());

        out.loaded = true;
        return out;
    }();
    return t;
}

void fill8(const std::string& csv, int* out)
{
    for (int i = 0; i < 8; ++i)
        out[i] = 0;
    std::size_t at = 0;
    for (int i = 0; i < 8; ++i)
    {
        const std::size_t comma = csv.find(',', at);
        out[i]                  = std::atoi(csv.substr(at, comma - at).c_str());
        if (comma == std::string::npos)
            break;
        at = comma + 1;
    }
}

bool learned(const std::string& board, int bit)
{
    // The client's test (0x1a8a638): the board is a HEX string, 4 pieces per char MSB-first -- the
    // digit at bit>>2 (one char through strtol base 16), learned iff its (3-(bit&3)) bit is set.
    if (bit < 0 || static_cast<std::size_t>(bit >> 2) >= board.size())
        return false;
    const char c    = board[static_cast<std::size_t>(bit >> 2)];
    const int digit = (c >= '0' && c <= '9')   ? c - '0'
                      : (c >= 'a' && c <= 'f') ? c - 'a' + 10
                      : (c >= 'A' && c <= 'F') ? c - 'A' + 10
                                               : 0;
    return (digit >> (3 - (bit & 3))) & 1;
}
}  // namespace

void parseBeastResistArrays(BeastItem& beast)
{
    fill8(beast.elementResist, beast.elemResistArr.data());
    fill8(beast.statusResist, beast.statusResistArr.data());
}

const BeastItem* beastItem(int beastId, int rare)
{
    const auto& items = tables().items;
    const auto it     = items.find({beastId, rare});
    return it == items.end() ? nullptr : &it->second;
}

const std::vector<BeastPiece>& beastPieces(int beastId)
{
    static const std::vector<BeastPiece> kEmpty;
    const auto& all = tables().pieces;
    const auto it   = all.find(beastId);
    return it == all.end() ? kEmpty : it->second;
}

const OwnedBeast* ownedBeast(int beastId)
{
    const auto& owned = tables().owned;
    const auto it     = owned.find(beastId);
    return it == owned.end() ? nullptr : &it->second;
}

int beastBoardElementBonus(const std::vector<BeastPiece>& pieces, const std::string& board, int elem)
{
    if (elem < 1 || elem > 8)
        return 0;
    int total = 0;
    for (const BeastPiece& p : pieces)
        if (p.type == 99 + elem && learned(board, p.bit))  // types 100..107 (`updateExtStatus`)
            total += p.value;
    return total;
}

int beastBoardStatusBonus(const std::vector<BeastPiece>& pieces, const std::string& board, int statusIdx)
{
    if (statusIdx < 1 || statusIdx > 9)
        return 0;
    int total = 0;
    for (const BeastPiece& p : pieces)
        if (p.type == 199 + statusIdx && learned(board, p.bit))  // types 200..208 (`updateExtStatus`)
            total += p.value;
    return total;
}
