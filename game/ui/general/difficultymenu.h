#pragma once

#include "framework/stage.h"
#include "library/sp.h"

namespace OpenApoc
{

class Form;
class TextButton;

class DifficultyMenu : public Stage
{
  private:
	sp<Form> difficultymenuform;
	sp<TextButton> customBaseButton;
	bool leaving = false;

	void updateCustomBaseButton();

  public:
	DifficultyMenu();
	~DifficultyMenu() override;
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
