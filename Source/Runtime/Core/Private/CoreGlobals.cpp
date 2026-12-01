#include "CoreGlobals.h"
#include <atomic>

namespace { std::atomic<bool> ExitRequested{ false }; }

void RequestEngineExit() noexcept
{
	ExitRequested.store(true, std::memory_order_release);
}

bool IsEngineExitRequested() noexcept
{
	return ExitRequested.load(std::memory_order_acquire);
}

void ResetEngineExitRequest() noexcept
{
	ExitRequested.store(false, std::memory_order_release);
}