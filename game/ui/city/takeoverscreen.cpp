#include "game/ui/city/takeoverscreen.h"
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
#include "game/state/shared/organisation.h"
#include "library/strings_format.h"

namespace OpenApoc
{

TakeoverScreen::TakeoverScreen(sp<GameState> state, StateRef<Organisation> organisation)
    : Stage(), menuform(ui().getForm("city/takeover"))
{
	menuform->findControlTyped<Graphic>("BACKGROUND")
	    ->setImage(fw().data->loadImage("xcom3/ufodata/infilt.pcx"));
	menuform->findControlTyped<Label>("FUNDS")->setText(format("{0}", state->getPlayer()->balance));
	menuform->findControlTyped<Label>("TITLE")->setText(tr("ALIEN TAKEOVER"));
	menuform->findControlTyped<Label>("DATE")->setText(state->gameTime.getLongDateString());
	menuform->findControlTyped<Label>("ORGANISATION")->setText(organisation->name);
	menuform->findControlTyped<Label>("TEXT")->setText(
	    tr("Our intelligence sources have informed us that the Aliens have taken control of this "
	       "organization. This means that they will actively assist the Aliens and oppose the work "
	       "of X-COM. We will be forced to stop all trade relations with them and must be "
	       "cautious when conducting operations within their buildings. Right and wrong no longer "
	       "exists for these people, we must do all we can to protect the city from them. This "
	       "must not be the end. We will fight on."));
	menuform->findControlTyped<GraphicButton>("BUTTON_OK")
	    ->addCallback(FormEventType::ButtonClick, [this](Event *) { close(); });
}

TakeoverScreen::~TakeoverScreen() = default;

void TakeoverScreen::begin() {}

void TakeoverScreen::pause() {}

void TakeoverScreen::resume() {}

void TakeoverScreen::finish() {}

void TakeoverScreen::close() { fw().stageQueueCommand({StageCmd::Command::POP}); }

void TakeoverScreen::eventOccurred(Event *e)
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

void TakeoverScreen::update() { menuform->update(); }

void TakeoverScreen::render()
{
	fw().stageGetPrevious(this->shared_from_this())->render();
	menuform->render();
}

bool TakeoverScreen::isTransition() { return false; }

}; // namespace OpenApoc
