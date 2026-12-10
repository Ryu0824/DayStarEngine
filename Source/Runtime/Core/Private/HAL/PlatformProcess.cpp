#include "HAL/PlatformProcess.h"
#include "Logging/LogMacros.h"
#include "MISC/AssertionMacros.h"

#if PLATFORM_WINDOWS
#include <windows.h>
#else
#include <dlfcn.h>
#endif

// Dll에 대한 정보를 현재 프로세스에 가상 주소 테이블에 맵핑
void* FPlatformProcess::GetDllHandle(const DCHAR* Filename)
{
#if PLATFORM_WINDOWS
	void* Handle = LoadLibraryW(Filename);
#else
	void* Handle = dlopen(Filename, RTLD_LAZY | RTLD_LOCAL);
#endif

	if (!Handle)
	{
		DS_LOG(LogCore, ELogVerbosity::Error, DTEXT("Failed to load DLL : %s"), Filename);
	}

	return Handle;
}

// 로드한 DLL 정보를 해제
void FPlatformProcess::FreeDllHandle(void* DllHandle)
{
	if (DllHandle)
	{
#if PLATFORM_WINDOWS
		FreeLibrary((HMODULE)DllHandle);
#else
		dlclose(DllHandle);
#endif
	}
}

// 로드한 DLL에 대한 정보 내 익스포트 테이블 내 함수 주소(가상 주소)를 받음
void* FPlatformProcess::GetDllExport(void* DllHandle, const char* ProcName)
{
	if (!DllHandle || !ProcName) return nullptr;

#if PLATFORM_WINDOWS
	return (void*)GetProcAddress((HMODULE)DllHandle, ProcName);
#else
	return dlsym(DllHandle, ProcName);
#endif
}