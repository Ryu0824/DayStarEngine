#include "MISC/AssertionMacros.h"
#include "MISC/OutputDeviceRedirector.h"
#include <cstdio>
#include <cstdarg>

DEFINE_LOG_CATEGORY(LogCore);

void ReportAssertFailed(const DCHAR* Expr, const char* File, int Line)
{
	FDebug::Logf_Internal(DTEXT("Assertion failed: %s [File: %hs] [Line: %d]"), Expr, File, Line);
}

void ReportAssertFailed(const DCHAR* Expr, const char* File, int Line, const DCHAR* Format, ...)
{
	va_list Args;
	va_start(Args, Format);

	DCHAR UserMsg[1024];
#if PLATFORM_WINDOWS
	_vsnwprintf_s(UserMsg, 1024, _TRUNCATE, Format, Args);
#else
	vswprintf(UserMsg, 1024, Format, Args);
#endif

	va_end(Args);

	FDebug::Logf_Internal(DTEXT("Assertion failed: %s [File: %hs] [Line: %d] \n Reason: %s"), Expr, File, Line, UserMsg);
}

void ReportEnsureFailed(const DCHAR* Expr, const char* File, int Line)
{
	FDebug::Logf_Internal(DTEXT("Ensure failed: %s. [File: %s] [Line: %d]"));
}

void FDebug::Logf_Internal(const DCHAR* Format, ...)
{
	va_list Args;
	va_start(Args, Format);
	DCHAR Buffer[2048];
#if PLATFORM_WINDOWS
	_vsnwprintf_s(Buffer, 2048, _TRUNCATE, Format, Args);
#else
	vswprintf(Buffer, 2048, Format, Args);
#endif
	va_end(Args);

	GLog->Serialize(Buffer, ELogVerbosity::Fatal, LogCore);
}