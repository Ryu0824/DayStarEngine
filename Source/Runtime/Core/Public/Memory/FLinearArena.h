#pragma once
#include "HAL/PlatformMemory.h"

struct FLinearArenaStats
{
	SIZE_T CapacityBytes = 0;
	SIZE_T ReservedBytes = 0;
	SIZE_T UsedBytes = 0;
	SIZE_T PeakUsedByte = 0;
};

class CORE_API FLinearArena final
{
public:
	FLinearArena() noexcept = default;
	~FLinearArena() noexcept = default;
	FLinearArena(const FLinearArena&) = delete;
	FLinearArena& operator=(const FLinearArena&) = delete;
	FLinearArena(FLinearArena&&) = delete;
	FLinearArena& operator=(FLinearArena&&) = delete;

	[[nodiscard]] FPlatformMemoryResult TryInitialize(SIZE_T Capacity) noexcept;
	[[nodiscard]] void* TryAllocate(SIZE_T Size, uint32 Alignment = 0)noexcept;
	void Reset() noexcept;
	void Release() noexcept;
	[[nodiscard]] bool IsInitialized() const noexcept { return Region.IsValid(); }
	[[nodiscard]] FLinearArenaStats GetStats() const noexcept { return Stats; }

private:
	FPageRegion Region;
	FLinearArenaStats Stats{};
};