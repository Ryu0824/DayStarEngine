#include "Logging/LogMacros.h"
#include "Misc/AssertionMacros.h"
#include "MISC/OutputDeviceRedirector.h"
#include <cstdio>
#include <cstdarg>
#include <cwchar>

void FMsg::Logf(const char* File, int Line, const FLogCategoryBase& Category, ELogVerbosity::Type Verbosity, const DCHAR* Format, ...)
{
	va_list Args;
	va_start(Args, Format);

	DCHAR Buffer[1024];
#if PLATFORM_WINDOWS
	_vsnwprintf_s(Buffer, 1024, _TRUNCATE, Format, Args);
#else
	vswprintf(Buffer, 1024, Format, Args);
#endif

	va_end(Args);

	if (GLog)
	{
		GLog->Serialize(Buffer, Verbosity, Category);
	}
	else
	{
		std::fputws(Buffer, stderr);
		std::fputws(L"\n", stderr);
	}
}