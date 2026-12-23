#include "game/state/city/economyinfo.h"
#include "game/state/gamestate.h"
#include "library/xorshift.h"
#include <algorithm>

namespace OpenApoc
{

void EconomyInfo::restock(GameState &state)
{
	// The original (doc/recruits-market-spec.md 2): items on the market get a new random stock
	// within their limits; items without a minimum (such as what X-COM sells) dwindle
	const int week = static_cast<int>(state.gameTime.getWeek());
	if (weekAvailable > 0 && weekAvailable <= week)
	{
		const int before = currentStock;
		currentStock =
		    clamp(randBoundsInclusive(state.rng, 0, (minStock + maxStock) / 2 + currentStock),
		          minStock, maxStock);
		lastStock += currentStock - before;
	}
	if (currentStock > 0 && minStock == 0)
	{
		currentStock -= currentStock / 8;
		const int roll = randBoundsInclusive(state.rng, 0, 100);
		if (roll > 40)
		{
			currentStock -= currentStock / 5;
		}
		if (roll > 70)
		{
			currentStock -= currentStock / 3;
		}
	}
}

void EconomyInfo::update(GameState &state)
{
	restock(state);
	// The original's prices (doc/recruits-market-spec.md 2): items that never come on the market
	// by themselves get cheaper the more is in stock; the others move by up to 3% towards their
	// middle stock; always within half and twice the base price
	if (weekAvailable == 0)
	{
		int drop = 0;
		if (currentStock >= 2 * maxStock)
		{
			drop = randBoundsInclusive(state.rng, 0, 5) + 10;
		}
		else if (currentStock >= maxStock)
		{
			drop = randBoundsInclusive(state.rng, 0, 5) + 5;
		}
		else if (currentStock >= maxStock / 2)
		{
			drop = randBoundsInclusive(state.rng, 0, 2) + 3;
		}
		currentPrice -= currentPrice * drop / 100;
	}
	else if (minStock >= 1)
	{
		const int middle = (minStock + maxStock) / 2;
		if (currentStock < middle)
		{
			currentPrice += currentPrice * std::min(3, middle - currentStock) / 100;
		}
		else if (currentStock > middle)
		{
			currentPrice -= currentPrice * std::min(3, currentStock - middle) / 100;
		}
	}
	currentPrice = clamp(currentPrice, basePrice / 2, basePrice * 2);
}

void EconomyInfo::reset(GameState &state)
{
	currentPrice = basePrice;
	currentStock = 0;
	lastStock = 0;
	restock(state);
}
} // namespace OpenApoc
