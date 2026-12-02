#include "game/state/battle/ai/tacticalaivanilla.h"

#include "game/state/battle/ai/aitype.h"
#include "game/state/battle/ai/unitaihelper.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battleunit.h"
#include "game/state/gamestate.h"
#include <glm/glm.hpp>

namespace OpenApoc
{

TacticalAIVanilla::TacticalAIVanilla() { type = Type::Vanilla; }

void TacticalAIVanilla::beginTurnRoutine(GameState &state, StateRef<Organisation> o)
{
	for (auto &u : state.current_battle->units)
	{
		if (u.second->owner != o || !u.second->isConscious())
		{
			continue;
		}
		u.second->cancelMissions(state);
		u.second->aiList.beginTurnRoutine(state, *u.second);
	}
}

std::list<std::pair<std::list<StateRef<BattleUnit>>, AIDecision>>
TacticalAIVanilla::think(GameState &state, StateRef<Organisation> o)
{
	std::list<std::pair<std::list<StateRef<BattleUnit>>, AIDecision>> result = {};

	// If turn based allow turn end when we're finished
	if (state.current_battle->mode == Battle::Mode::TurnBased &&
	    state.current_battle->ticksWithoutAction >= TICKS_END_TURN)
	{
		state.current_battle->turnEndAllowed = true;
	}

	// Squads are moved by the original's AI (BattleAIOriginal); this only lets turns end
	return result;
}

} // namespace OpenApoc
