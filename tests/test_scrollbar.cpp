// Verifies that a scroll bar drag ends once the mouse button is released (#1439).
#include "forms/scrollbar.h"
#include "framework/configfile.h"
#include "framework/event.h"
#include "framework/framework.h"
#include "framework/image.h"
#include "framework/logger.h"

using namespace OpenApoc;

static const int NO_BUTTON = 0;
static const int LEFT_BUTTON = 1;

static void sendMouse(sp<ScrollBar> scrollBar, FormEventType type, int x, int heldButtons)
{
	FormsEvent event;
	event.forms().RaisedBy = scrollBar;
	event.forms().EventFlag = type;
	event.forms().MouseInfo = {};
	event.forms().MouseInfo.X = x;
	event.forms().MouseInfo.Button = heldButtons;
	scrollBar->eventOccured(&event);
}

static sp<ScrollBar> createScrollBar()
{
	auto scrollBar = mksp<ScrollBar>(mksp<RGBImage>(Vec2<unsigned int>{16, 16}));
	// One value every 10 pixels
	scrollBar->Size = {116, 16};
	scrollBar->setMinimum(0);
	scrollBar->setMaximum(10);
	scrollBar->update();
	return scrollBar;
}

static bool expectValue(const ScrollBar &scrollBar, int expected, const UString &step)
{
	if (scrollBar.getValue() != expected)
	{
		LogError("{0}: expected value {1}, got {2}", step, expected, scrollBar.getValue());
		return false;
	}
	return true;
}

static bool test_drag()
{
	auto scrollBar = createScrollBar();
	sendMouse(scrollBar, FormEventType::MouseDown, 5, LEFT_BUTTON);
	sendMouse(scrollBar, FormEventType::MouseMove, 55, LEFT_BUTTON);
	if (!expectValue(*scrollBar, 5, "Dragging"))
	{
		return false;
	}
	sendMouse(scrollBar, FormEventType::MouseUp, 55, LEFT_BUTTON);
	sendMouse(scrollBar, FormEventType::MouseMove, 85, NO_BUTTON);
	return expectValue(*scrollBar, 5, "Moving after the drag");
}

// If the drag opens a message box then the message box gets the mouse up event instead
static bool test_drag_with_missed_mouse_up()
{
	auto scrollBar = createScrollBar();
	sendMouse(scrollBar, FormEventType::MouseDown, 5, LEFT_BUTTON);
	sendMouse(scrollBar, FormEventType::MouseMove, 55, LEFT_BUTTON);
	sendMouse(scrollBar, FormEventType::MouseMove, 85, NO_BUTTON);
	if (!expectValue(*scrollBar, 5, "Moving after a missed mouse up"))
	{
		return false;
	}
	// Holding the button again elsewhere should not resume the old drag
	sendMouse(scrollBar, FormEventType::MouseMove, 85, LEFT_BUTTON);
	return expectValue(*scrollBar, 5, "Holding the button after a missed mouse up");
}

int main(int argc, char **argv)
{
	if (config().parseOptions(argc, argv))
	{
		return EXIT_FAILURE;
	}
	Framework fw("OpenApoc", false);

	if (!test_drag() || !test_drag_with_missed_mouse_up())
	{
		return EXIT_FAILURE;
	}
	return EXIT_SUCCESS;
}
