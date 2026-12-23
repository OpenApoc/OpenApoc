// The applicant pool and the market as in the original (doc/recruits-market-spec.md)
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/city/economyinfo.h"
#include "game/state/gamestate.h"
#include "game/state/shared/agent.h"
#include <iostream>

using namespace OpenApoc;

namespace
{

UString commonName;
UString gamestateName;
bool failed = false;

void check(bool condition, const UString &what)
{
	if (!condition)
	{
		LogError("FAILED: {0}", what);
		failed = true;
	}
}

sp<GameState> prepare()
{
	auto state = mksp<GameState>();
	if (!state->loadGame(commonName) || !state->loadGame(gamestateName))
	{
		LogError("Failed to load the game state");
		exit(EXIT_FAILURE);
	}
	state->startGame();
	state->initState();
	state->fillPlayerStartingProperty();
	state->fillOrgStartingProperty();
	return state;
}

// The applicant pool stays within its caps (spec 1)
void checkApplicants()
{
	auto state = prepare();
	for (int day = 0; day < 30; day++)
	{
		state->updateApplicants();
	}
	int agents = 0;
	int biochemists = 0;
	for (auto &[id, a] : state->agents)
	{
		if (a->isDead())
		{
			continue;
		}
		if (a->type.id == "AGENTTYPE_X-COM_AGENT_HUMAN" ||
		    a->type.id == "AGENTTYPE_X-COM_AGENT_HYBRID" ||
		    a->type.id == "AGENTTYPE_X-COM_AGENT_ANDROID")
		{
			agents++;
		}
		else if (a->type.id == "AGENTTYPE_X-COM_BIOCHEMIST")
		{
			biochemists++;
		}
	}
	check(agents <= 100, format("agents and applicants stay within 100, have {0}", agents));
	check(biochemists <= 50,
	      format("biochemists and applicants stay within 50, have {0}", biochemists));
	int applicants = 0;
	for (auto &[id, a] : state->agents)
	{
		if (!a->isDead() && a->owner != state->getPlayer() && GameState::isApplicantType(a->type))
		{
			applicants++;
		}
	}
	check(applicants > 0, "there are applicants");
}

// The market's weekly price changes (spec 2)
void checkMarket()
{
	auto state = prepare();
	EconomyInfo item;
	item.basePrice = 1000;
	item.currentPrice = 1000;
	item.minStock = 10;
	item.maxStock = 30;
	item.weekAvailable = 99;
	item.currentStock = 19;
	item.update(*state);
	check(item.currentPrice == 1010,
	      format("one below the middle: +1%, got {0}", item.currentPrice));
	item.currentStock = 5;
	item.update(*state);
	check(item.currentPrice == 1040,
	      format("well below the middle: +3%, got {0}", item.currentPrice));

	EconomyInfo sold;
	sold.basePrice = 1000;
	sold.currentPrice = 1000;
	sold.maxStock = 10;
	sold.currentStock = 100;
	sold.update(*state);
	check(sold.currentPrice <= 900 && sold.currentPrice >= 850,
	      format("a glut drops the price by 10 to 15%, got {0}", sold.currentPrice));
	check(sold.currentStock < 100, "stock without a minimum dwindles");
	for (int i = 0; i < 20; i++)
	{
		sold.currentStock = 100;
		sold.update(*state);
	}
	check(sold.currentPrice == 500, "the price stays at half the base or more");
}

} // namespace

int main(int argc, char **argv)
{
	config().addPositionalArgument("common", "Common gamestate to load");
	config().addPositionalArgument("gamestate", "Gamestate to load");
	if (config().parseOptions(argc, argv))
	{
		return EXIT_FAILURE;
	}
	commonName = config().getString("common");
	gamestateName = config().getString("gamestate");
	if (commonName.empty() || gamestateName.empty())
	{
		std::cerr << "Must provide common gamestate and gamestate\n";
		config().showHelp();
		return EXIT_FAILURE;
	}

	Framework fw("OpenApoc", false);

	checkApplicants();
	checkMarket();

	if (failed)
	{
		return EXIT_FAILURE;
	}
	LogInfo("test_recruits_market passed");
	return EXIT_SUCCESS;
}
