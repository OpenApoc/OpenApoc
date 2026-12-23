#include "framework/data.h"
#include "framework/framework.h"
#include "game/state/gamestate.h"
#include "game/state/rules/city/baselayout.h"
#include "library/strings_format.h"
#include "tools/extractors/common/building.h"
#include "tools/extractors/common/ufo2p.h"
#include "tools/extractors/extractors.h"

namespace OpenApoc
{

void InitialGameStateExtractor::extractResearch(GameState &state) const
{
	auto &data = this->ufo2p;

	// The alien building topics are keyed by the building's position in ALBUILD.BLD (the order
	// they are opened in, see extractBuildings), and record 88 + function belongs to the building
	// of that function
	std::map<unsigned, unsigned> alienBuildingPosition;
	{
		auto inFile = fw().data->fs.open("xcom3/ufodata/albuild.bld");
		if (!inFile)
		{
			LogError("Failed to open albuild.bld");
		}
		auto bldCount = inFile.size() / sizeof(struct BldFileEntry);
		for (unsigned i = 0; i < bldCount; i++)
		{
			struct BldFileEntry entry;
			inFile.read((char *)&entry, sizeof(entry));
			alienBuildingPosition[RESEARCH_ALIEN_BUILDING_START + entry.function_idx] = i;
		}
	}

	for (unsigned i = 0; i < data.research_data->count(); i++)
	{
		auto rdata = data.research_data->get(i);

		auto r = mksp<ResearchTopic>();

		r->name = data.research_names->get(i);
		auto id = ResearchTopic::getPrefix() + canon_string(r->name);
		auto position = alienBuildingPosition.find(i);
		if (position != alienBuildingPosition.end())
		{
			r->name = data.research_names->get(RESEARCH_ALIEN_BUILDING_START);
			id = format("{0}ALIEN_BUILDING_{1}", ResearchTopic::getPrefix(), position->second);
		}
		r->description = data.research_descriptions->get(i);
		r->ufopaedia_entry = "";
		r->man_hours = rdata.skillHours;
		r->man_hours_progress = 0;
		switch (rdata.researchGroup)
		{
			case 0:
				r->type = ResearchTopic::Type::BioChem;
				break;
			case 1:
				r->type = ResearchTopic::Type::Physics;
				break;
			default:
				LogError("Unexpected researchGroup {0:02x} for research item {1}",
				         (unsigned)rdata.researchGroup, id);
		}
		switch (rdata.labSize)
		{
			case 0:
				r->required_lab_size = ResearchTopic::LabSize::Small;
				break;
			case 1:
				r->required_lab_size = ResearchTopic::LabSize::Large;
				break;
			default:
				LogError("Unexpected labSize {0:02x} for research item {1}",
				         (unsigned)rdata.labSize, id);
		}
		// Topics the table marks "never" are only opened by events, which the patch sets up
		// with hidden unlock topics. The mixed rules (2 and 3) are used by no topic.
		ResearchDependency dependency;
		switch (rdata.topicRule)
		{
			case 0:
			case 4:
				dependency.type = ResearchDependency::Type::All;
				break;
			case 1:
				dependency.type = ResearchDependency::Type::Any;
				break;
			default:
				LogError("Unexpected topicRule {0} for research item {1}",
				         (unsigned)rdata.topicRule, id);
				dependency.type = ResearchDependency::Type::All;
		}

		for (int pre = 0; rdata.topicRule != 4 && pre < 3; pre++)
		{

			if (rdata.prereqTech[pre] != 0xffff)
			{
				auto prereqId = ResearchTopic::getPrefix() +
				                canon_string(data.research_names->get(rdata.prereqTech[pre]));
				dependency.topics.emplace(StateRef<ResearchTopic>{&state, prereqId});
			}
		}

		r->dependencies.research.push_back(dependency);

		/*ItemDependency itemdep;
		itemdep.agentItemsRequired[{&state, "AEQUIPMENTTYPE_PSICLONE"}] = 1;
		r->dependencies.items.push_back(itemdep);*/

		r->score = rdata.score;

		if (state.research.topics.find(id) != state.research.topics.end())
		{
			LogError("Multiple research topics with ID \"{0}\"", id);
		}
		state.research.topics[id] = r;
// FIXME: The ufopaedia entries here don't seem to directly map to the IDs we're currently using?
// May also be a many:1 ratio (e.g. the "alien gas" research topic unlocks multiple ufopaedia
// entries) making this more complex
#if 0

		auto ufopaediaEntryID = "PAEDIAENTRY_" + canon_string(r->name);
		auto ufopaediaCatID =
		    "PAEDIACATEGORY_" + canon_string(data.ufopaedia_group->get(rdata.ufopaediaGroup));
		auto paediaCat = state.ufopaedia[ufopaediaCatID];
		if (!paediaCat)
		{
			state.ufopaedia[ufopaediaCatID] = mksp<UfopaediaCategory>();
			paediaCat = state.ufopaedia[ufopaediaCatID];
		}
		auto paediaEntry = paediaCat->entries[ufopaediaEntryID];
		if (!paediaEntry)
		{
			paediaCat->entries[ufopaediaEntryID] = mksp<UfopaediaEntry>();
			paediaEntry = paediaCat->entries[ufopaediaEntryID];
		}
		if (paediaEntry->required_research)
		{
			LogError("Multiple required research for UFOPaedia topic \"{0}\" - \"{1}\" and \"{2}\"",
			         ufopaediaEntryID, r->name,
			         paediaEntry->required_research->name);
		}
		paediaEntry->required_research = {&state, id};
#endif
	}
}

} // namespace OpenApoc
