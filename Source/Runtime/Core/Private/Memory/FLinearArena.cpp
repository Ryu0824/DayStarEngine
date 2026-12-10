#include "Memory/FLinearArena.h"
#include <cstdint>

FPlatformMemoryResult FLinearArena::TryInitialize(SIZE_T Capacity) noexcept
{
	if (Region.IsValid()) return { EPlatformMemoryError::InvalidState,0 };
	if (!Capacity)return { EPlatformMemoryError::InvalidArgument,0 };
	const auto Result = FPlatformMemory::TryAllocatePages(Capacity, Region);
	if (!Result.Succeeded())return Result;
	Stats = { Capacity,Region.GetSize(),0,0 };
	return {};
}

void* FLinearArena::TryAllocate(SIZE_T Size, uint32 Alignment) noexcept
{
	SIZE_T Align = Alignment ? Alignment : 16;
	if ((Align & (Align - 1)) != 0)
		FPlatformMemory::EmergencyTerminate({ EPlatformMemoryError::InvalidArgument,0 });
	if (Align < 16) Align = 16;
	if (!Size || !Region.IsValid())return nullptr;
	if (Stats.UsedBytes > Stats.CapacityBytes)
		FPlatformMemory::EmergencyTerminate({ EPlatformMemoryError::InvalidState,0 });
	auto* Current = static_cast<unsigned char*>(Region.GetBase()) + Stats.UsedBytes;
	const auto Address = reinterpret_cast<std::uintptr_t>(Current);
	const SIZE_T Padding = (Align - (Address & (Align - 1))) & (Align - 1);
	const SIZE_T Remaining = Stats.CapacityBytes - Stats.UsedBytes;
	if (Padding > Remaining || Size > Remaining - Padding) return nullptr;
	Stats.UsedBytes += Padding + Size;
	if (Stats.UsedBytes > Stats.PeakUsedByte) Stats.PeakUsedByte = Stats.UsedBytes;
	return Current + Padding;
}

void FLinearArena::Reset() noexcept { Stats.UsedBytes = 0; }
void FLinearArena::Release() noexcept
{
	const auto Result = FPlatformMemory::ReleasePages(Region);
	if (!Result.Succeeded()) FPlatformMemory::EmergencyTerminate(Result);
	Stats = {};
}