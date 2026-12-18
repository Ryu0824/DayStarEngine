#pragma once
#include "CoreTypes.h"
#include "CoreAPI.h"
#include "HAL/PlatformEvent.h"
#include <memory>

struct CORE_API FPlatformProcess
{
	static std::shared_ptr<FPlatformEvent> CreateSynchEvent(EEventResetMode Mode) noexcept;

	static void* GetDllHandle(const DCHAR* Filename);

	static void FreeDllHandle(void* DllHandle);

	static void* GetDllExport(void* DllHandle, const char* ProcName);
};