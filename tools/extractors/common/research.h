#pragma once

#include <cstdint>

struct ResearchData
{
	uint8_t labSize;     // 0 = small, 1 = large
	uint8_t itemRule;    // how the item slots combine, same values as topicRule
	uint8_t topicRule;   // how the topic slots combine:
	                     // 0 = all, 1 = any, 2 = (1 and 2) or 3, 3 = (1 or 2) and 3, 4 = never
	uint8_t itemType[3]; // 0 = craft equipment, 1 = agent equipment, 3 = alien life form,
	                     // 0xff = none
	uint16_t item[3];
	uint16_t prereqTech[3]; // IDX into research list, 0xffff for none
	uint16_t score;
	uint32_t skillHours;
	uint8_t researchGroup; // 0 = BioChem, 1 = Quantum Phys
	uint8_t ufopaediaGroup;
	uint16_t ufopaediaEntry;
};

static_assert(sizeof(struct ResearchData) == 28, "Invalid research_data size");

// Records 88-97 are the alien building topics, one per building function (88 + function)
#define RESEARCH_ALIEN_BUILDING_START 88

#define RESEARCH_DATA_OFFSET_START 0x13EE80
#define RESEARCH_DATA_OFFSET_END 0x13F954
#define RESEARCH_NAME_STRTAB_OFFSET_START 0x14E3BA
#define RESEARCH_NAME_STRTAB_OFFSET_END 0x14EA20
#define RESEARCH_DESCRIPTION_STRTAB_OFFSET_START 0x14EA22
#define RESEARCH_DESCRIPTION_STRTAB_OFFSET_END 0x1501F1
