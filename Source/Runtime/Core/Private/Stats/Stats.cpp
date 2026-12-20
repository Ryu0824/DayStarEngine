#include "Stats/Stats.h"

FFrameStatsRow& CurrentFrameStats() noexcept
{
	static thread_local FFrameStatsRow Row;
	return Row;
}