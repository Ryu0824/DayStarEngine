#include "CoreGlobals.h"
#include "HAL/PlatformProcess.h"
#include <atomic>
#include <mutex>

namespace 
{ 
	std::atomic<bool> ExitRequested{ false };
	std::mutex ExitMutex;
	std::weak_ptr<FPlatformEvent> ExitSignal;
}

std::shared_ptr<FPlatformEvent> GetEngineExitEvent() noexcept
{
	std::lock_guard<std::mutex> Lock(ExitMutex);
	auto Signal = ExitSignal.lock();
	if (!Signal)
	{
		Signal = FPlatformProcess::CreateSynchEvent(EEventResetMode::ManualReset);
		if (Signal && ExitRequested.load(std::memory_order_acquire) && !Signal->Trigger())
			return {};

		ExitSignal = Signal;
	}

	return Signal;
}

void RequestEngineExit() noexcept
{
	std::lock_guard<std::mutex> Lock(ExitMutex);
	ExitRequested.store(true, std::memory_order_release);
	if (auto Signal = ExitSignal.lock())
		Signal->Trigger();
}

bool IsEngineExitRequested() noexcept
{
	return ExitRequested.load(std::memory_order_acquire);
}

void ResetEngineExitRequest() noexcept
{
	std::lock_guard<std::mutex> Lock(ExitMutex);
	if (auto Signal = ExitSignal.lock())
	{
		if (!Signal->Reset())
			return;
	}
	ExitRequested.store(false, std::memory_order_release);
}