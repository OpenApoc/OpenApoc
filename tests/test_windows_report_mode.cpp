// Compiled into every test executable (see tests/CMakeLists.txt).
//
// Debug Windows builds route MSVC debug-CRT reports to a modal "Microsoft
// Visual C++ Runtime Library" dialog when no debugger is attached: STL
// iterator-debug and container checks (_ITERATOR_DEBUG_LEVEL=2), /RTC1
// runtime checks, and CRT asserts all pop one. A console or ctest run then
// blocks forever on a window nobody can see. This static initializer sends
// those reports to stderr (and the debugger, if any) instead, so headless
// runs fail with visible console output, then the process dies and the
// exit code tells the parent
//
// The game itself keeps its dialog (framework/logger_sdldialog.cpp,
// --Logger.dialogLevel). CRT asserts in the core game executable will
// still pop up the default windows dialog. This is only linked into
// the tests themselves.

#if defined(_WIN32)

#include <crtdbg.h>
#include <windows.h>

namespace
{
struct ReportAssertsToConsole
{
	ReportAssertsToConsole()
	{
		_CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
		_CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
		_CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
		_CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
		SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
	}
} reportAssertsToConsole;
} // namespace

#endif
