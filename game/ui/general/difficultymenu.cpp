#include "game/ui/general/difficultymenu.h"
#include "forms/form.h"
#include "forms/textbutton.h"
#include "forms/ui.h"
#include "framework/event.h"
#include "framework/framework.h"
#include "framework/keycodes.h"
#include "framework/options.h"
#include "game/state/gamestate.h"
#include "game/ui/general/startingbasescreen.h"
#include "library/strings_format.h"

namespace OpenApoc
{

DifficultyMenu::DifficultyMenu() : Stage(), difficultymenuform(ui().getForm("difficultymenu"))
{
	LogAssert(difficultymenuform);
	// Add the option to the loaded form so existing localized forms still work.
	customBaseButton = difficultymenuform->createChild<TextButton>("", ui().getFont("smalfont"));
	customBaseButton->Name = "BUTTON_CUSTOM_STARTING_BASE";
	customBaseButton->Size = {300, 30};
	customBaseButton->Location = {(difficultymenuform->Size.x - customBaseButton->Size.x) / 2, 146};
	updateCustomBaseButton();
}

DifficultyMenu::~DifficultyMenu() = default;

void DifficultyMenu::begin() {}

void DifficultyMenu::pause() {}

void DifficultyMenu::resume()
{
	leaving = false;
	updateCustomBaseButton();
}

void DifficultyMenu::finish() {}

// Use a single translatable label with an independently translated setting value.
void DifficultyMenu::updateCustomBaseButton()
{
	customBaseButton->setText(format(tr("Custom Starting Base: {0}"),
	                                 Options::customStartingBase.get() ? tr("On") : tr("Off")));
}

void DifficultyMenu::eventOccurred(Event *e)
{
	if (leaving)
	{
		return;
	}
	difficultymenuform->eventOccured(e);

	if (e->type() == EVENT_KEY_DOWN)
	{
		if (e->keyboard().KeyCode == SDLK_ESCAPE)
		{
			leaving = true;
			fw().stageQueueCommand({StageCmd::Command::POP});
			return;
		}
	}

	if (e->type() == EVENT_FORM_INTERACTION && e->forms().EventFlag == FormEventType::ButtonClick)
	{
		if (e->forms().RaisedBy == customBaseButton)
		{
			Options::customStartingBase.set(!Options::customStartingBase.get());
			updateCustomBaseButton();
			return;
		}
		int difficulty;
		if (e->forms().RaisedBy->Name.compare("BUTTON_DIFFICULTY1") == 0)
		{
			difficulty = 0;
		}
		else if (e->forms().RaisedBy->Name.compare("BUTTON_DIFFICULTY2") == 0)
		{
			difficulty = 1;
		}
		else if (e->forms().RaisedBy->Name.compare("BUTTON_DIFFICULTY3") == 0)
		{
			difficulty = 2;
		}
		else if (e->forms().RaisedBy->Name.compare("BUTTON_DIFFICULTY4") == 0)
		{
			difficulty = 3;
		}
		else if (e->forms().RaisedBy->Name.compare("BUTTON_DIFFICULTY5") == 0)
		{
			difficulty = 4;
		}
		else
		{
			LogWarning("Unknown button pressed: {0}", e->forms().RaisedBy->Name);
			return;
		}

		auto loadedState = mksp<GameState>();
		loadedState->difficulty = difficulty;

		leaving = true;
		fw().stageQueueCommand(
		    {StageCmd::Command::PUSH,
		     makeNewGameLoadingScreen(loadedState, Options::customStartingBase.get())});
		return;
	}
}

void DifficultyMenu::update() { difficultymenuform->update(); }

void DifficultyMenu::render() { difficultymenuform->render(); }

bool DifficultyMenu::isTransition() { return false; }
}; // namespace OpenApoc
