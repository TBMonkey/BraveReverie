#include "party/PrepState.h"

namespace prep
{
namespace
{
Loadout g_loadout;
}  // namespace

Loadout& loadout()
{
    return g_loadout;
}

void clear()
{
    g_loadout = Loadout{};
}

}  // namespace prep
