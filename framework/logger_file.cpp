#include "framework/logger_file.h"
#include "framework/logger.h"
#include "framework/options.h"
#include "library/backtrace.h"

#include <fstream>

namespace OpenApoc
{

namespace
{

// Intentionally leaked, like the logger state itself: static destructors may still log at
// exit, after a plain static stream or callback could already have been destroyed.
// Every line ends with std::endl, so nothing is left unflushed.
struct FileLoggerState
{
	LogFunction previousFunction; // To allow chaining log functions
	LogLevel fileLogLevel = LogLevel::Nothing;
	LogLevel backtraceLogLevel = LogLevel::Nothing;
	std::ofstream logFile;
};

FileLoggerState &getFileLoggerState()
{
	static auto *state = new FileLoggerState();
	return *state;
}

void FileLogFunction(LogLevel level, UString prefix, const UString &text)
{
	auto &[previousFunction, fileLogLevel, backtraceLogLevel, logFile] = getFileLoggerState();
	previousFunction(level, prefix, text);
	auto flush = false;
	if (level <= fileLogLevel)
	{
		UString levelPrefix;
		switch (level)
		{
			case LogLevel::Error:
				levelPrefix = "E";
				flush = true;
				break;
			case LogLevel::Warning:
				levelPrefix = "W";
				flush = true;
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
		const auto message = OpenApoc::format("{0} {1}: {2}", levelPrefix, prefix, text);
		logFile << message << std::endl;
	}

	if (level <= backtraceLogLevel)
	{
		const auto backtrace = new_backtrace();
		logFile << *backtrace << std::endl;
		flush = true;
	}
	if (flush)
		logFile.flush();
}

} // namespace

void enableFileLogger(const char *outputFile)
{
	LogAssert(outputFile);
	auto &[previousFunction, fileLogLevel, backtraceLogLevel, logFile] = getFileLoggerState();
	logFile.open(outputFile);
	if (!logFile.good())
	{
		LogError("File logger failed to open file \"{0}\"", outputFile);
	}
	fileLogLevel = (LogLevel)Options::fileLogLevelOption.get();
	backtraceLogLevel = (LogLevel)Options::backtraceLogLevelOption.get();
	previousFunction = getLogCallback();
	setLogCallback(FileLogFunction);
}

} // namespace OpenApoc
