#pragma once
#include "CoreAPI.h"

enum class EEventResetMode : uint8 { AutoReset, ManualReset };
enum class EEventWaitResult : uint8 { Signaled, Timeout, Failed };

class CORE_API FPlatformEvent
{
public:
	virtual ~FPlatformEvent() = default;
	virtual bool Trigger() noexcept = 0;
	virtual bool Reset() noexcept = 0;
	virtual EEventWaitResult Wait(uint32 TimeoutMs) noexcept = 0;
	FPlatformEvent(const FPlatformEvent&) = delete;
	FPlatformEvent& operator=(const FPlatformEvent&) = delete;

protected:
	FPlatformEvent() = default;

private:
	friend struct FWindowsEventAccess;
	virtual void* NativeWaitHandle() const noexcept { return nullptr; }
};