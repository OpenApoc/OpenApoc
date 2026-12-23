#pragma once

namespace OpenApoc
{
class GameState;

class EconomyInfo
{
  public:
	EconomyInfo() = default;
	int weekAvailable = 0;
	int basePrice = 0;
	int minStock = 0;
	int maxStock = 0;
	int currentPrice = 0;
	int currentStock = 0;
	int lastStock = 0;

	// The original's weekly restock and price change (doc/recruits-market-spec.md 2)
	void update(GameState &state);
	void restock(GameState &state);
	// New game: base price, no stock, one restock
	void reset(GameState &state);
};
} // namespace OpenApoc