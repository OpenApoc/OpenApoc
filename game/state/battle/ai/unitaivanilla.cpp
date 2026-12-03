#include "game/state/battle/ai/unitaivanilla.h"
#include "game/state/battle/ai/aidecision.h"
#include "game/state/battle/ai/aitype.h"
#include "game/state/battle/battleunit.h"
#include "game/state/gamestate.h"
#include "game/state/gametime.h"
#include "game/state/rules/battle/battleunitanimationpack.h"
#include "game/state/rules/battle/damage.h"
#include "game/state/shared/aequipment.h"
#include "game/state/tilemap/tileobject_battleunit.h"
#include <cfloat>

namespace OpenApoc
{

namespace
{
static const std::tuple<AIDecision, bool> NULLTUPLE2 = std::make_tuple(AIDecision(), false);
static const std::tuple<AIDecision, float, unsigned> NULLTUPLE3 =
    std::make_tuple(AIDecision(), -FLT_MAX, 0);
static const Vec3<int> NONE = {-1, -1, -1};
} // namespace

UnitAIVanilla::UnitAIVanilla() { type = Type::Vanilla; }

std::tuple<AIDecision, float, unsigned> UnitAIVanilla::getBrainsuckerDecision(GameState &state,
                                                                              BattleUnit &u)
{
#ifdef VANILLA_AI_DEBUG_OUTPUT
	LogWarning("VANILLA AI {0}: getBrainsuckerDecision()", u.id);
#endif
	auto action = mksp<AIAction>();
	action->type = AIAction::Type::AttackBrainsucker;

	unsigned reThinkDelay = TICKS_PER_SECOND / 2;
	float distance = FLT_MAX;

	StateRef<DamageType> brainsucker = {&state, "DAMAGETYPE_BRAINSUCKER"};
	auto &visibleEnemies = state.current_battle->visibleEnemies[u.owner];
	for (auto &target : visibleEnemies)
	{
		if (brainsucker->dealDamage(100, target->agent->type->damage_modifier) == 0)
		{
			continue;
		}
		if (target->current_body_state == BodyState::Flying)
		{
			continue;
		}
		auto newDistance = BattleUnitTileHelper::getDistanceStatic(u.position, target->position);
		if (newDistance >= distance)
		{
			continue;
		}
		distance = newDistance;
		action->targetUnit = {&state, target->id};
	}

	if (!action->targetUnit)
	{
		return NULLTUPLE3;
	}

	auto movement = mksp<AIMovement>();
	movement->type = AIMovement::Type::GetInRange;
	movement->movementMode = MovementMode::Running;
	movement->targetLocation = action->targetUnit->position;
	movement->subordinate = true;

	Vec3<int> ourPos = u.position;
	Vec3<int> tarPos = action->targetUnit->position;
	if (std::abs(ourPos.x - tarPos.x) > 1 || std::abs(ourPos.y - tarPos.y) > 1 ||
	    std::abs(ourPos.z - tarPos.z) > 1)
	{
		action = nullptr;
	}

	return std::make_tuple(AIDecision(action, movement), 0.0f, reThinkDelay);
}

std::tuple<AIDecision, float, unsigned> UnitAIVanilla::getSuicideDecision(GameState &state,
                                                                          BattleUnit &u)
{
#ifdef VANILLA_AI_DEBUG_OUTPUT
	LogWarning("VANILLA AI {0}: getSuicideDecision()", u.id);
#endif
	std::tuple<AIDecision, float, unsigned> decision = NULLTUPLE3;

	auto action = mksp<AIAction>();
	action->type = AIAction::Type::AttackSuicide;

	unsigned reThinkDelay = TICKS_PER_SECOND;
	float distance = FLT_MAX;

	auto &visibleEnemies = state.current_battle->visibleEnemies[u.owner];
	for (auto &target : visibleEnemies)
	{
		if (target->current_body_state == BodyState::Flying)
		{
			continue;
		}
		auto newDistance = BattleUnitTileHelper::getDistanceStatic(u.position, target->position);
		if (newDistance >= distance)
		{
			continue;
		}
		distance = newDistance;
		action->targetUnit = {&state, target->id};
	}

	if (!action->targetUnit)
	{
		return decision;
	}

	auto movement = mksp<AIMovement>();
	movement->type = AIMovement::Type::GetInRange;
	movement->movementMode = MovementMode::Running;
	movement->targetLocation = action->targetUnit->position;
	movement->subordinate = true;

	if (BattleUnitTileHelper::getDistanceStatic(u.position, action->targetUnit->position) > 8.0f)
	{
		action = nullptr;
	}

	return std::make_tuple(AIDecision(action, movement), 0.0f, reThinkDelay);
}

std::tuple<AIDecision, float, unsigned> UnitAIVanilla::getAttackDecision(GameState &state,
                                                                         BattleUnit &u)
{
#ifdef VANILLA_AI_DEBUG_OUTPUT
	LogWarning("VANILLA AI {0} getAttackDecision()", u.id);
#endif
	std::tuple<AIDecision, float, unsigned> decision = NULLTUPLE3;

	// Weapons, grenades, gadgets, psionics and whom to attack are the original's item and psionic
	// layers (BattleAIOriginal); what remains are the brainsucker's and popper's own attacks
	bool brainsucker = false;
	bool suicider = false;
	for (auto &e : u.agent->equipment)
	{
		if (!e->canBeUsed(state))
		{
			continue;
		}
		brainsucker = brainsucker || e->type->type == AEquipmentType::Type::Brainsucker;
		suicider = suicider || e->type->type == AEquipmentType::Type::Popper;
	}
	if (brainsucker)
	{
		auto newDecision = getBrainsuckerDecision(state, u);
		if (std::get<1>(newDecision) > std::get<1>(decision))
		{
			decision = newDecision;
		}
	}
	if (suicider)
	{
		auto newDecision = getSuicideDecision(state, u);
		if (std::get<1>(newDecision) > std::get<1>(decision))
		{
			decision = newDecision;
		}
	}

	return decision;
}

AIDecision UnitAIVanilla::thinkInternal(GameState &state, BattleUnit &u)
{
#ifdef VANILLA_AI_DEBUG_OUTPUT
	LogWarning("VANILLA AI {0}: thinkInternal()", u.id);
#endif
	switch (u.getAIType())
	{
		case AIType::None:
		case AIType::Civilian:
			return {};
		case AIType::PanicFreeze:
		case AIType::PanicRun:
		case AIType::Berserk:
			LogError("Calling UnitAIVanilla on panic/berserk unit!?");
			return {};
		case AIType::Loner:
		case AIType::Group:
			// Go on below
			break;
	}

	// Clear actions that are done
	if (lastDecision.action && lastDecision.action->isFinished(u))
	{
		lastDecision.action = nullptr;
		// Clear subordinate movement
		if (lastDecision.movement && lastDecision.movement->subordinate)
		{
			lastDecision.movement = nullptr;
		}
	}
	// Clear movements that are done
	if (lastDecision.movement && lastDecision.movement->isFinished(u))
	{
		// Clear action if action is not in progress but subordinate movement finished
		if (lastDecision.movement->subordinate)
		{
			if (lastDecision.action && !lastDecision.action->inProgress(u))
			{
				lastDecision.action = nullptr;
			}
		}
		lastDecision.movement = nullptr;
	}
	// Clear actions that are outdated
	if (lastDecision.action && lastDecision.action->targetUnit &&
	    !lastDecision.action->targetUnit->isConscious())
	{
		lastDecision.action = nullptr;
	}

	//
	// See whether re-think is required
	//

	// Conditions that prevent re-thinking:

	// 1: Decision is never re-thought if currently throwing
	if (!u.missions.empty() && u.missions.front()->type == BattleUnitMission::Type::ThrowItem)
	{
#ifdef VANILLA_AI_DEBUG_OUTPUT
		LogWarning("VANILLA AI {0}: RETHINK PRENVENTED", u.id);
#endif
		return {};
	}

	// 2: Anything else?
	//

	// Conditions that require re-thinking:

	bool reThink =
	    // 1: Timer ran out
	    (ticksUntilReThink > 0 && ticksLastThink + ticksUntilReThink <= state.gameTime.getTicks())
	    // 2: We just spotted a new enemy and we have no timer
	    || (flagEnemySpotted && ticksUntilReThink == 0)
	    // 3: We were attacked and we are not on a mission to get in range
	    || (flagLastAttackerPosition != NONE &&
	        (!lastDecision.movement || lastDecision.movement->type != AIMovement::Type::GetInRange))
	    // 4: We have enemies in sight, we are not attacking and we are not carrying out a decision
	    || (!u.visibleEnemies.empty() && !u.isAttacking() && lastDecision.isEmpty())
	    // 5: We have no enemies in sight, but had one before, and we're not getting in range or
	    // retreating
	    ||
	    (u.visibleEnemies.empty() && flagLastSeenPosition != NONE &&
	     (!lastDecision.movement || (lastDecision.movement->type != AIMovement::Type::GetInRange &&
	                                 lastDecision.movement->type != AIMovement::Type::Retreat)));

	// Note: if no enemies are in sight, and we're idle, we will do nothing.
	// This state is handled by tactical AI

	if (!reThink)
	{
#ifdef VANILLA_AI_DEBUG_OUTPUT
		LogWarning("VANILLA AI {0}: RETHINK DENIED", u.id);
#endif
		return lastDecision;
	}

	// Movement and settings come from the original's AI (BattleAIOriginal); only attacks are
	// decided here until the original's attack layer is implemented (battle-ai-spec 8)
	auto result = state.current_battle->visibleEnemies[u.owner].empty()
	                  ? NULLTUPLE3
	                  : getAttackDecision(state, u);
	auto decision = std::get<0>(result);
	lastDecision = decision;
	clearFlags(state, u);

	if (decision.isEmpty())
	{
#ifdef VANILLA_AI_DEBUG_OUTPUT
		LogWarning("VANILLA AI {0}: RETHINK EMPTY", u.id);
#endif
		return {};
	}
#ifdef VANILLA_AI_DEBUG_OUTPUT
	LogWarning("VANILLA AI {0}: RETHINK SUCCESS", u.id);
#endif

	ticksLastThink = state.gameTime.getTicks();
	ticksUntilReThink = std::get<2>(result);

	return decision;
}

std::tuple<AIDecision, bool> UnitAIVanilla::think(GameState &state, BattleUnit &u, bool interrupt)
{
	active = u.isAIControlled(state) && !interrupt &&
	         (!state.current_battle->hotseat || u.owner == state.getCivilian());

	if (!active)
	{
		return NULLTUPLE2;
	}

#ifdef VANILLA_AI_DEBUG_OUTPUT
	LogWarning("VANILLA AI {0}: think()", u.id);
#endif

	raiseFlags(state, u);
	auto decision = thinkInternal(state, u);
	routine(state, u);

	if (!decision.isEmpty())
	{
		lastDecision = decision;
		if (decision.action && decision.action->preventOutOfTurnReThink)
		{
			u.aiList.ticksLastOutOfOrderThink = state.gameTime.getTicks();
		}
	}

	return std::make_tuple(decision, false);
}

void UnitAIVanilla::routine(GameState &state, BattleUnit &u)
{
	// Reload all guns
	for (auto &e : u.agent->equipment)
	{
		if (e->needsReload())
		{
			e->loadAmmo(state);
		}
	}

	// Weapon choice, gadgets and fire mode are the original's item and unit layers
	// (BattleAIOriginal)
	if (state.current_battle->mode == Battle::Mode::TurnBased)
	{
		// Ensure at least half of move is available for moving
		u.setReserveKneelMode(KneelingMode::Kneeling);
		u.setReserveShotMode(state, ReserveShotMode::Aimed);
		int kneelCost = u.reserve_kneel_mode == KneelingMode::None
		                    ? 0
		                    : u.getBodyStateChangeCost(BodyState::Standing, BodyState::Kneeling);
		if (u.reserveShotCost + kneelCost > u.initialTU / 2)
		{
			u.setReserveShotMode(state, ReserveShotMode::Snap);
		}
		if (u.reserveShotCost + kneelCost > u.initialTU / 2)
		{
			u.setReserveKneelMode(KneelingMode::None);
		}
	}

	// Update aiState
	{
		attackerPosition = NONE;
		enemySpottedPrevious = enemySpotted;
		enemySpotted = false;
		lastSeenEnemyPosition = NONE;
	}
}

void UnitAIVanilla::raiseFlags(GameState &state [[maybe_unused]], BattleUnit &u)
{
#ifdef VANILLA_AI_DEBUG_OUTPUT
	LogWarning("VANILLA AI {0}: raiseFlags()", u.id);
#endif
	if (!u.visibleEnemies.empty() && !enemySpottedPrevious)
	{
#ifdef VANILLA_AI_DEBUG_OUTPUT
		LogWarning("VANILLA AI {0}: RAISED ENEMY SPOTTED", u.id);
#endif
		flagEnemySpotted = enemySpotted;
	}
	if (lastSeenEnemyPosition != NONE)
	{
#ifdef VANILLA_AI_DEBUG_OUTPUT
		LogWarning("VANILLA AI {0}: RAISED LAST SEEN", u.id);
#endif
		flagLastSeenPosition = lastSeenEnemyPosition;
	}
	if (attackerPosition != NONE)
	{
#ifdef VANILLA_AI_DEBUG_OUTPUT
		LogWarning("VANILLA AI {0}: RAISED LAST ATTACKER", u.id);
#endif
		flagLastAttackerPosition = attackerPosition;
	}
}

void UnitAIVanilla::clearFlags(GameState &state [[maybe_unused]], BattleUnit &u [[maybe_unused]])
{
#ifdef VANILLA_AI_DEBUG_OUTPUT
	LogWarning("VANILLA AI {0}: clearFlags()", u.id);
#endif
	flagEnemySpotted = false;
	flagLastSeenPosition = NONE;
	// Enemy went MIA since we last re-thinked properly
	flagLastAttackerPosition = NONE;
}

void UnitAIVanilla::reset(GameState &state, BattleUnit &u)
{
	lastDecision = {};
	ticksLastThink = state.gameTime.getTicks();
	ticksUntilReThink = 0;
	attackerPosition = NONE;
	enemySpottedPrevious = false;
	enemySpotted = false;
	lastSeenEnemyPosition = NONE;
	clearFlags(state, u);
}

// void UnitAIVanilla::reportExecuted(AIAction &action)
//{
//	if (lastDecision.action
//		&& lastDecision.action->type == action.type
//		&& lastDecision.action->targetUnit == action.targetUnit
//		&& lastDecision.action->targetLocation == action.targetLocation
//		&& lastDecision.action->item == action.item)
//	{
//		lastDecision.action->executed = true;
//	}
//}

void UnitAIVanilla::reportExecuted(AIMovement &movement)
{
	if (lastDecision.movement && lastDecision.movement->type == movement.type &&
	    lastDecision.movement->targetLocation == movement.targetLocation &&
	    lastDecision.movement->movementMode == movement.movementMode &&
	    lastDecision.movement->kneelingMode == movement.kneelingMode)
	{
		lastDecision.movement->executed = true;
	}
}

void UnitAIVanilla::notifyUnderFire(Vec3<int> position) { attackerPosition = position; }

void UnitAIVanilla::notifyHit(Vec3<int> position) { attackerPosition = position; }

void UnitAIVanilla::notifyEnemySpotted(Vec3<int> position)
{
	enemySpotted = true;
	lastSeenEnemyPosition = position;
}
} // namespace OpenApoc
