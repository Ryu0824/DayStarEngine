#include "MISC/OutputDeviceConsole.h"
#include "Logging/LogMacros.h"
#include <cstdio>

void FOutputDeviceConsole::Serialize(const DCHAR* Message, ELogVerbosity::Type Verbosity, const FLogCategoryBase& Category)
{
	const DCHAR* VerbosityStr = DTEXT("LOG");
	if (Verbosity & ELogVerbosity::Fatal) VerbosityStr = DTEXT("FATAL");
	else if (Verbosity & ELogVerbosity::Error) VerbosityStr = DTEXT("ERROR");
	else if (Verbosity & ELogVerbosity::Warning) VerbosityStr = DTEXT("WARNING");

#if PLATFORM_WINDOWS
	wprintf(DTEXT("[%s] %s : %s \n"), Category.CategoryName, VerbosityStr, Message);
#else
	printf(DTEXT("[%s] %s : %s \n"), Category.CategoryName, VerbosityStr, Message);
#endif
}