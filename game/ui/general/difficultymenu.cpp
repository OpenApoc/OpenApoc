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
	// Older localized difficulty forms load the shared button separately.
	if (!difficultymenuform->findControl("BUTTON_CAMPAIGN_OPTIONS"))
	{
		auto button = ui().getForm("campaignoptionsbutton");
		LogAssert(button);
		button->setParent(difficultymenuform);
	}
	difficultymenuform->findControlTyped<TextButton>("BUTTON_CAMPAIGN_OPTIONS")
	    ->setText(tr("Campaign Options"));
}

DifficultyMenu::~DifficultyMenu() = default;

void DifficultyMenu::begin() {}

void DifficultyMenu::pause() {}

void DifficultyMenu::resume() { leaving = false; }

void DifficultyMenu::finish() {}

void DifficultyMenu::updateStartingBaseOptions()
{
	optionsform->findControlTyped<TextButton>("LOCATION")
	    ->setText(format(tr("Choose Starting Base Location: {0}"),
	                     Options::chooseStartingBaseLocation.get() ? tr("On") : tr("Off")));
	optionsform->findControlTyped<TextButton>("LAYOUT")->setText(
	    format(tr("Custom Starting Base Layout: {0}"),
	           Options::customStartingBaseLayout.get() ? tr("On") : tr("Off")));
}

void DifficultyMenu::eventOccurred(Event *e)
{
	if (leaving)
	{
		return;
	}
	if (optionsform)
	{
		optionsform->eventOccured(e);
		if (e->type() == EVENT_KEY_DOWN && e->keyboard().KeyCode == SDLK_ESCAPE)
		{
			optionsform = nullptr;
		}
		else if (e->type() == EVENT_FORM_INTERACTION &&
		         e->forms().EventFlag == FormEventType::ButtonClick)
		{
			const auto &name = e->forms().RaisedBy->Name;
			if (name == "OK")
			{
				optionsform = nullptr;
			}
			else
			{
				if (name == "LOCATION")
				{
					Options::chooseStartingBaseLocation.set(
					    !Options::chooseStartingBaseLocation.get());
				}
				else if (name == "LAYOUT")
				{
					Options::customStartingBaseLayout.set(!Options::customStartingBaseLayout.get());
				}
				updateStartingBaseOptions();
			}
		}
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
		if (e->forms().RaisedBy->Name == "BUTTON_CAMPAIGN_OPTIONS")
		{
			optionsform = ui().getForm("startingbaseoptions");
			LogAssert(optionsform);
			optionsform->findControlTyped<TextButton>("OK")->setText(tr("OK"));
			updateStartingBaseOptions();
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
		     makeNewGameLoadingScreen(loadedState, Options::chooseStartingBaseLocation.get(),
		                              Options::customStartingBaseLayout.get())});
		return;
	}
}

void DifficultyMenu::update()
{
	difficultymenuform->update();
	if (optionsform)
	{
		optionsform->update();
	}
}

void DifficultyMenu::render()
{
	if (optionsform)
	{
		optionsform->render();
	}
	else
	{
		difficultymenuform->render();
	}
}

bool DifficultyMenu::isTransition() { return false; }
}; // namespace OpenApoc
