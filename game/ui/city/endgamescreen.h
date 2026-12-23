#pragma once

#include "framework/stage.h"
#include "library/sp.h"

namespace OpenApoc
{

class GameState;
class Form;

// The defeat and victory screens shown when the campaign ends (doc/game-end-spec.md)
class EndGameScreen : public Stage
{
  public:
	enum class Outcome
	{
		Victory,
		DefeatNoBases,
		DefeatBadDebts
	};

  private:
	sp<Form> menuform;
	sp<GameState> state;
	Outcome outcome;

	void close();

  public:
	EndGameScreen(sp<GameState> state, Outcome outcome);
	~EndGameScreen() override;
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
