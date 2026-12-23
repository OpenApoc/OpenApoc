#pragma once

#include "framework/stage.h"
#include "library/sp.h"
#include <chrono>

namespace OpenApoc
{

class Form;

// The picture shown while the view switches between the human city and the alien dimension
// (doc/alien-dimension-spec.md)
class CitySwitchScreen : public Stage
{
  private:
	sp<Form> menuform;
	sp<Stage> nextScreen;
	std::chrono::steady_clock::time_point shownSince;

  public:
	CitySwitchScreen(bool toAlienDimension, sp<Stage> nextScreen);
	~CitySwitchScreen() override;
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
