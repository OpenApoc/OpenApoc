#pragma once

#include <cstdint>

// These are offsets into UFO2P.EXE: battle map sizes, one record per map in the order of the
// original's map list (01SENATE = 1 ... 58UFO8 = 58)
#define BATTLE_MAP_SIZE_OFFSET_START 1316448
#define BATTLE_MAP_SIZE_OFFSET_END 1319280

// Map size in chunks (x, y, z) for each of the original's four size choices; the original picks
// sizes 0..2 by the number of units in the battle (doc/first-infestation-spec.md section 7)
struct BattleMapSizeData
{
	int32_t size[4][3];
};
static_assert(sizeof(struct BattleMapSizeData) == 48, "Unexpected BattleMapSizeData size");
