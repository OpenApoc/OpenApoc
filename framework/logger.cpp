#include "framework/logger.h"
#include "framework/configfile.h"
#include "library/backtrace.h"
#include <iostream>
#include <mutex>

namespace OpenApoc
{

void defaultLogFunction(LogLevel level, UString prefix, const UString &text)
{
	UString levelPrefix;
	// Only print Warning/Errors by default
	if (level >= LogLevel::Info)
		return;
	switch (level)
	{
		case LogLevel::Error:
			levelPrefix = "E";
			break;
		case LogLevel::Warning:
			levelPrefix = "W";
			break;
		case LogLevel::Info:
			levelPrefix = "I";
			break;
		case LogLevel::Debug:
			levelPrefix = "D";
			break;
		default:
			levelPrefix = "U";
			break;
	}
	std::cerr << levelPrefix << " " << prefix << " " << text << std::endl;
}

// Intentionally leaked: objects with static storage (e.g. cached images whose destructors
// warn that the renderer is gone) may log while static destructors run at exit. A plain
// static mutex can already be destroyed by then, and locking it throws "mutex lock failed".
struct LoggerState
{
	std::mutex mutex;
	LogFunction function = defaultLogFunction;
};

static LoggerState &getLoggerState()
{
	static auto *state = new LoggerState();
	return *state;
}

void Log(LogLevel level, UString prefix, const UString &text)
{
	auto &state = getLoggerState();
	std::lock_guard<std::mutex> lock(state.mutex);
	state.function(level, prefix, text);
}

void _logAssert(UString prefix, UString string, int line, UString file)
{
	Log(LogLevel::Error, prefix, format("{0}:{1} Assertion failed {2}", file, line, string));
	debug_trap();
	exit(1);
}

void setLogCallback(LogFunction function)
{
	auto &state = getLoggerState();
	std::lock_guard<std::mutex> lock(state.mutex);
	state.function = function;
}

LogFunction getLogCallback()
{

	auto &state = getLoggerState();
	std::lock_guard<std::mutex> lock(state.mutex);
	return state.function;
}

}; // namespace OpenApoc
