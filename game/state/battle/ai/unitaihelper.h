#pragma once
#include "library/sp.h"
#include "library/vec.h"

namespace OpenApoc
{

class GameState;
class BattleUnit;
class AIMovement;
class AEquipment;
enum class EquipmentSlotType;

class UnitAIHelper
{
  public:
	static void ensureItemInSlot(GameState &state, sp<AEquipment> item, EquipmentSlotType slot);
};
} // namespace OpenApoc