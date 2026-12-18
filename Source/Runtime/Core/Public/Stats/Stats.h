#pragma once
#include "CoreAPI.h"
#include "HAL/PlatformTime.h"
#include <memory>

#ifndef DAYSTAR_ENABLE_STATS
#define DAYSTAR_ENABLE_STATS 1
#endif

#ifndef DAYSTAR_ENABLE_PROFILING
#define DAYSTAR_ENABLE_PROFILING 0
#endif

struct FFrameStatsRow
{
	uint64 FrameNumber = 0, WorkNs = 0, AdmissionWaitNs = 0, PresentNs = 0;
	uint64 DrawCalls = 0, IndexedDrawCalls = 0, IndexCount = 0, TriangleCount = 0;
	uint64 UploadBytes = 0, BufferCreates = 0, DepthBufferCreates = 0;
	uint64 MatrixNs = 0, MeshDrawNs = 0;
	uint64 FrameIntervalNs = 0, MaxSingleWaitNs = 0;
	uint32 WouldBlockCount = 0, WaitCallCount = 0, FramesInFlight = 0;
	uint64 PumpMessagesNs = 0, FenceFrame = 0, FenceCompletionNs = 0, WakeLatencyNs = 0;
	uint32 EventWakeCount = 0, MessageWakeCount = 0, TimeoutWakeCount = 0;
	bool EventDriven = false, WakeSample = false;
	bool Resized = false, Presented = false, Resumed = false;
};

CORE_API FFrameStatsRow& CurrentFrameStats() noexcept;

class FScopedProfileEvent final
{
	uint64& Destination;
	uint64 Start = FPlatformTime::Nanoseconds();
public:
	explicit FScopedProfileEvent(uint64& In) noexcept 
		:Destination(In)
	{ }
	~FScopedProfileEvent()
	{
		Destination += FPlatformTime::Nanoseconds() - Start;
	}
	FScopedProfileEvent(const FScopedProfileEvent&) = delete;
};

class alignas(64) FFrameStatsStream
{
	uint32 Capacity = 0;
	uint32 Size = 0;
	uint64 Dropped = 0;
	std::unique_ptr<FFrameStatsRow[]> Rows;
public:
	explicit FFrameStatsStream(uint32 InCapacity = 16384)
		:Capacity(InCapacity), Rows(std::make_unique<FFrameStatsRow[]>(Capacity)){ }

	void Publish(const FFrameStatsRow& Row) noexcept
	{
		if (Size == Capacity)
		{
			++Dropped;
			return;
		}

		Rows[Size++] = Row;
	}

	uint32 Num() const noexcept { return Size; }
	uint64 Lost() const noexcept { return Dropped; }
	const FFrameStatsRow& operator[](uint32_t I) const noexcept { return Rows[I]; }
};

struct FFrameStatsCapture
{
	FFrameStatsStream Game, Render;
	template<class F>
	uint32 VisitPairs(F Visit) const
	{
		uint32_t G = 0, R = 0, Matched = 0;
		while (G < Game.Num() && R < Render.Num())
		{
			if (Game[G].FrameNumber < Render[R].FrameNumber) ++G;
			else if (Game[G].FrameNumber > Render[R].FrameNumber) ++R;
			else 
			{
				Visit(Game[G++], Render[R++]);
				++Matched;
			}
		}
		return Matched;
	}

	CORE_API bool WriteCsv(const char* Directory) const noexcept;
};

#if DAYSTAR_ENABLE_STATS
#define DS_STAT_ADD(Name,Value) ((void)(CurrentFrameStats().Name += (Value)))
#define DS_STAT_INC(Name) DS_STAT_ADD(Name,1)
#define DS_STAT_SET(Name, Value) ((void)(CurrentFrameStats().Name = (Value)))
#else
#define DS_STAT_ADD(Name, Value) ((void)0)
#define DS_STAT_INC(Name) ((void)0)
#define DS_STAT_SET(Name, Value) ((void)0)
#endif

#if DAYSTAR_ENABLE_PROFILING && DAYSTAR_ENABLE_STATS
#define DS_PROFILE_JOIN_IMPL(A,B) A##B
#define DS_PROFILE_JOIN(A,B) DS_PROFILE_JOIN_IMPL(A,B)
#define DS_PROFILE_SCOPE(Name) FScopedProfileEvent DS_PROFILE_JOIN(ProfileEvent_,__LINE__)(CurrentFrameStats().Name##Ns)
#else
#define DS_PROFILE_SCOPE(Name) ((void)0)
#endif