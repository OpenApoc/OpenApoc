#include "game/ui/city/endgamescreen.h"
#include "forms/form.h"
#include "forms/graphic.h"
#include "forms/graphicbutton.h"
#include "forms/label.h"
#include "forms/ui.h"
#include "framework/data.h"
#include "framework/event.h"
#include "framework/framework.h"
#include "framework/keycodes.h"
#include "game/state/gamestate.h"
#include "game/ui/general/mainmenu.h"
#include "game/ui/general/videoscreen.h"
#include "library/strings_format.h"

namespace OpenApoc
{

EndGameScreen::EndGameScreen(sp<GameState> state, Outcome outcome)
    : Stage(), menuform(ui().getForm("city/endgame")), state(state), outcome(outcome)
{
	menuform->findControlTyped<GraphicButton>("BUTTON_OK")
	    ->addCallback(FormEventType::ButtonClick, [this](Event *) { close(); });
}

EndGameScreen::~EndGameScreen() = default;

void EndGameScreen::begin()
{
	const bool victory = outcome == Outcome::Victory;
	menuform->findControlTyped<Graphic>("BACKGROUND")
	    ->setImage(
	        fw().data->loadImage(victory ? "xcom3/ufodata/win.pcx" : "xcom3/ufodata/lose.pcx"));
	menuform->findControlTyped<Label>("TITLE")->setText(victory ? tr("THE ALIENS ARE DEFEATED")
	                                                            : tr("X-COM IS DEFEATED"));
	menuform->findControlTyped<Label>("DATE")->setText(state->gameTime.getLongDateString());
	// The final score leaves out the alien buildings destroyed category, as the original's does
	const int finalScore = state->totalScore.getTotal() - state->totalScore.alienBuildingsDestroyed;
	menuform->findControlTyped<Label>("SCORE")->setText(format(tr("Final Score> {0}"), finalScore));

	UString text;
	switch (outcome)
	{
		case Outcome::Victory:
			text = tr("The Aliens have been defeated. With all Dimension Gates closed and their "
			          "homeworld destroyed the Aliens cannot get through to our Dimension. We are "
			          "victorious.");
			break;
		case Outcome::DefeatNoBases:
			text = tr("All X-COM bases have been destroyed. All research data is lost and all "
			          "personnel have left. With no other hope for humanity the Aliens will "
			          "inevitably conquer Earth.");
			break;
		case Outcome::DefeatBadDebts:
			text = tr("Due to bad debts the X-COM organization has been closed down. All "
			          "operations have ceased, bases dismantled and personnel discharged. With no "
			          "other hope for humanity the Aliens will inevitably conquer Earth.");
			break;
	}
	menuform->findControlTyped<Label>("TEXT")->setText(text);
}

void EndGameScreen::pause() {}

void EndGameScreen::resume() {}

void EndGameScreen::finish() {}

// The end video follows, then the main menu
void EndGameScreen::close()
{
	const UString video =
	    (outcome == Outcome::Victory) ? "SMK:xcom3/smk/wingame2.smk" : "SMK:xcom3/smk/lose1.smk";
	fw().stageQueueCommand(
	    {StageCmd::Command::REPLACEALL, mksp<VideoScreen>(video, mksp<MainMenu>())});
}

void EndGameScreen::eventOccurred(Event *e)
{
	menuform->eventOccured(e);

	if (e->type() == EVENT_KEY_DOWN)
	{
		switch (e->keyboard().KeyCode)
		{
			case SDLK_ESCAPE:
			case SDLK_RETURN:
			case SDLK_KP_ENTER:
				close();
				return;
		}
	}
}

void EndGameScreen::update() { menuform->update(); }

void EndGameScreen::render() { menuform->render(); }

bool EndGameScreen::isTransition() { return false; }

}; // namespace OpenApoc
