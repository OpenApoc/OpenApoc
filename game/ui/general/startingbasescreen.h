// Exposes the campaign loading stage used by the difficulty menu.
#pragma once

#include "library/sp.h"

namespace OpenApoc
{

class GameState;
class Stage;

// Load the selected difficulty and open the planner or start the standard campaign.
sp<Stage> makeNewGameLoadingScreen(sp<GameState> state, bool chooseLocation, bool customLayout);

} // namespace OpenApoc
