#include "game/ui/city/cityswitchscreen.h"
#include "forms/form.h"
#include "forms/graphic.h"
#include "forms/label.h"
#include "forms/ui.h"
#include "framework/data.h"
#include "framework/framework.h"

namespace OpenApoc
{

namespace
{
// The original shows the picture while it loads the other city; there is no input
constexpr std::chrono::milliseconds SHOW_TIME{1500};
} // namespace

CitySwitchScreen::CitySwitchScreen(bool toAlienDimension, sp<Stage> nextScreen)
    : Stage(), menuform(ui().getForm("city/cityswitch")), nextScreen(nextScreen)
{
	menuform->findControlTyped<Graphic>("BACKGROUND")
	    ->setImage(fw().data->loadImage(toAlienDimension ? "xcom3/ufodata/entdim.pcx"
	                                                     : "xcom3/ufodata/retdim.pcx"));
	menuform->findControlTyped<Label>("TEXT")->setText(
	    toAlienDimension ? tr("Switching to Alien Dimension") : tr("Returning to city"));
}

CitySwitchScreen::~CitySwitchScreen() = default;

void CitySwitchScreen::begin() { shownSince = std::chrono::steady_clock::now(); }

void CitySwitchScreen::pause() {}

void CitySwitchScreen::resume() {}

void CitySwitchScreen::finish() {}

void CitySwitchScreen::eventOccurred(Event *e) { menuform->eventOccured(e); }

void CitySwitchScreen::update()
{
	menuform->update();
	if (std::chrono::steady_clock::now() - shownSince >= SHOW_TIME)
	{
		fw().stageQueueCommand({StageCmd::Command::REPLACE, nextScreen});
	}
}

void CitySwitchScreen::render() { menuform->render(); }

bool CitySwitchScreen::isTransition() { return false; }

}; // namespace OpenApoc
