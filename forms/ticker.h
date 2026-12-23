#pragma once

#include "forms/control.h"
#include "forms/forms_enums.h"
#include "library/sp.h"
#include "library/strings.h"
#include <queue>

namespace OpenApoc
{

class BitmapFont;

class Ticker : public Control
{

  private:
	static const int ANIM_TICKS = 60;
	static const int DISPLAY_TICKS = 600;

	bool animating;
	int animTimer, displayTimer;

	UString text;
	uint64_t tag = 0;
	std::queue<UString> messages;
	std::queue<uint64_t> tags;
	sp<BitmapFont> font;

  protected:
	void onRender() override;

  public:
	HorizontalAlignment TextHAlign;
	VerticalAlignment TextVAlign;

	Ticker(sp<BitmapFont> font = nullptr);
	~Ticker() override;

	void eventOccured(Event *e) override;
	void update() override;
	void unloadResources() override;

	// The tag identifies the message to the owner; 0 is none
	void addMessage(const UString &Text, uint64_t Tag = 0);
	// The tag of the message being shown, 0 when none
	uint64_t getTag() const { return text.empty() ? 0 : tag; }
	bool hasMessages() const { return !text.empty() || !messages.empty(); }

	sp<BitmapFont> getFont() const;
	void setFont(sp<BitmapFont> NewFont);

	sp<Control> copyTo(sp<Control> CopyParent) override;
	void configureSelfFromXml(pugi::xml_node *node) override;
};

}; // namespace OpenApoc
