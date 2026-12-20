#pragma once
#include "CoreTypes.h"
#include <chrono>

struct FFrameTime
{
	double DeltaSeconds = 0;
	double TotalSeconds = 0;
	uint64 FrameNumber = 0;
};

class FFrameClock
{
	using FClock = std::chrono::steady_clock;
	FClock::time_point Last{};
	bool Running = false;
	FFrameTime Time;

public:
	void Pause() noexcept
	{
		Running = false;
	}

	FFrameTime Advance(FClock::time_point Now) noexcept
	{
		const double Delta = Running ? std::chrono::duration<double>(Now - Last).count() : 0;
		Time.DeltaSeconds = Delta < 0 ? 0 : Delta>0.1 ? 0.1 : Delta;
		Time.TotalSeconds += Time.DeltaSeconds;
		++Time.FrameNumber;
		Last = Now;
		Running = true;
		return Time;
	}
};