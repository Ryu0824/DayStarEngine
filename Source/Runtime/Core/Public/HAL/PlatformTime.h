#pragma once
#include "CoreTypes.h"
#include <chrono>

struct FPlatformTime
{
	static uint64 Nanoseconds() noexcept
	{
		using namespace std::chrono;
		return static_cast<uint64>(duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count());
	}
};