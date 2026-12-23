#pragma once

#include "framework/stage.h"
#include "game/state/stateobject.h"
#include "library/sp.h"

namespace OpenApoc
{

class GameState;
class Form;
class Organisation;

// The screen shown when the Aliens take over an organisation
// (doc/takeover-screen-spec.md 2)
class TakeoverScreen : public Stage
{
  private:
	sp<Form> menuform;

	void close();

  public:
	TakeoverScreen(sp<GameState> state, StateRef<Organisation> organisation);
	~TakeoverScreen() override;
	// Stage control
	void begin() override;
	void pause() override;
	void resume() override;
	void finish() override;
	void eventOccurred(Event *e) override;
	void update() override;
	void render() override;
	bool isTransition() override;
};

}; // namespace OpenApoc
