#include "Memory/MallocBinned.h"
#include "HAL/PlatformMemory.h"
#include "TestCheck.h"
#include <cstring>
#include <vector>
#ifdef DAYSTAR_TEST_BINNED_PLATFORM
extern int GBinnedTestFailAfter;
extern std::size_t GBinnedTestPageSize;
std::size_t GBinnedTestOutstanding();
#endif

static void Released(const FMallocBinned& A)
{
	const auto S = A.GetStats();
	REQUIRE(S.ActiveAllocations == 0 && S.RequestedBytes == 0 && S.BlockCapacityBytes == 0);
	REQUIRE(S.DataRegionBytes == 0 && S.MetadataRegionBytes == 0);
	REQUIRE(S.CachedSlabCount == 0 && S.CachedDataBytes == 0 && S.CachedMetadataBytes == 0);
	REQUIRE(S.SlabCount == 0 && S.LargeRegionCount == 0);
}

int main(int Argc, char** Argv)
{
#ifdef DAYSTAR_TEST_BINNED_PLATFORM
	if (Argc > 1 && std::strcmp(Argv[1], "page16k") == 0)GBinnedTestPageSize = 16384;
	REQUIRE(FPlatformMemory::GetMemoryConstants().PageSize == GBinnedTestPageSize);
#endif
	FMallocBinned A;
	if (Argc > 1 && std::strcmp(Argv[1], "cached_doublefree") == 0)
	{
		void* P = A.Malloc(24); A.Free(P); A.Free(P); return 1;
	}
	void* P = A.Malloc(24);
	const auto Calls = A.GetStats().PageAllocationCalls;
	A.Free(P);
	auto S = A.GetStats();
	REQUIRE(S.ActiveAllocations == 0 && S.RequestedBytes == 0 && S.BlockCapacityBytes == 0);
	REQUIRE(S.CachedSlabCount == 1 && S.SlabCount == 1);
	REQUIRE(S.CachedDataBytes == S.DataRegionBytes && S.CachedMetadataBytes == S.MetadataRegionBytes);
	const auto SlabBytes = S.DataRegionBytes + S.MetadataRegionBytes;

	for (int I = 0;I < 100;++I)
	{
		void* Q = A.Malloc(24); REQUIRE(Q == P);
		REQUIRE(A.GetStats().CachedSlabCount == 0);
		A.Free(Q);
	}
	REQUIRE(A.GetStats().PageAllocationCalls == Calls && A.GetStats().CacheHits == 100);
	A.Trim(); A.Trim(); Released(A);

	const SIZE_T Count = ((64 * 1024 + FPlatformMemory::GetMemoryConstants().PageSize - 1) /
		FPlatformMemory::GetMemoryConstants().PageSize * FPlatformMemory::GetMemoryConstants().PageSize) / 4096;

	std::vector<void*> Blocks;
	for (SIZE_T I = 0;I < Count + 1;++I)
		Blocks.push_back(A.Malloc(4096));

	A.Free(Blocks[0]); A.Free(Blocks.back());
	const auto Hits = A.GetStats().CacheHits;
	void* Reused = A.Malloc(4096);
	REQUIRE(Reused == Blocks[0] && A.GetStats().CacheHits == Hits);
	std::memset(Reused, 0x6A, 4096);
	A.Trim();
	REQUIRE(static_cast<unsigned char*>(Reused)[4095] == 0x6A);
	A.Free(Reused);
	for (SIZE_T I = 1;I < Count;++I)A.Free(Blocks[I]);
	A.Trim(); Released(A);

	Blocks.clear();
	for (SIZE_T I = 0;I < Count * 2;++I) Blocks.push_back(A.Malloc(4096));
	for (auto* Block : Blocks) A.Free(Block);
	REQUIRE(A.GetStats().CachedSlabCount == 1 && A.GetStats().SlabCount == 1);
	A.Trim(); Released(A);
	{
		FMallocBinned SmallBudget(FBinnedCacheConfig{ 1,SlabBytes - 1 });
		P = SmallBudget.Malloc(24); SmallBudget.Free(P); Released(SmallBudget);
		FMallocBinned ExactBudget(FBinnedCacheConfig{ 1,SlabBytes });
		P = ExactBudget.Malloc(24); ExactBudget.Free(P);
		REQUIRE(ExactBudget.GetStats().CachedSlabCount == 1);
		void* Q = ExactBudget.Malloc(64);ExactBudget.Free(Q);
		REQUIRE(ExactBudget.GetStats().CachedSlabCount == 1);
		REQUIRE(ExactBudget.GetStats().CachedDataBytes + ExactBudget.GetStats().CachedMetadataBytes <= SlabBytes);
	}
	{
		FMallocBinned Multi(FBinnedCacheConfig{ 2,2 * 1024 * 1024 });
		Blocks.clear();
		for (SIZE_T I = 0;I < Count * 3;++I)Blocks.push_back(Multi.Malloc(4096));
		for (auto* Block : Blocks) Multi.Free(Block);
		REQUIRE(Multi.GetStats().CachedSlabCount == 2);
		P = Multi.Malloc(4096);
		Multi.Trim(); REQUIRE(Multi.GetStats().ActiveAllocations == 1);
		Multi.Free(P); Multi.Trim(); Released(Multi);
	}
	for (const auto Config : { FBinnedCacheConfig{ 0,2 * 1024 * 1024 },FBinnedCacheConfig{ 1,0 } })
	{
		FMallocBinned Disabled(Config);
		P = Disabled.Malloc(24); Disabled.Free(P); Released(Disabled);
	}
	P = A.Malloc(4097); A.Free(P); Released(A);
	P = A.Malloc(24, 64); A.Free(P); Released(A);

#ifdef DAYSTAR_TEST_BINNED_PLATFORM
	for (int Fail : {0, 1})
	{
		P = A.Malloc(24); std::memset(P, 0x5D, 24);
		auto Before = A.GetStats();
		GBinnedTestFailAfter = Fail;
		REQUIRE(A.TryRealloc(P, 100000) == nullptr);
		REQUIRE(static_cast<unsigned char*>(P)[23] == 0x5D);
		REQUIRE(A.GetStats().RequestedBytes == Before.RequestedBytes);
		REQUIRE(A.GetStats().DataRegionBytes == Before.DataRegionBytes);
		REQUIRE(A.GetStats().MetadataRegionBytes == Before.MetadataRegionBytes);
		A.Free(P); A.Trim(); Released(A);
	}
	P = A.Malloc(24); A.Free(P);
	GBinnedTestFailAfter = 0;
	P = A.TryMalloc(24); REQUIRE(P);
	REQUIRE(GBinnedTestFailAfter == 0);
	GBinnedTestFailAfter = -1;
	A.Free(P); A.Trim(); Released(A);
	REQUIRE(GBinnedTestOutstanding() == 0);
#endif
	std::puts("Binned cache contract tests passed");
}