#include "Memory/FLinearArena.h"
#include "TestCheck.h"
#include <cstdint>
#include <cstring>
#include <limits>
#include <initializer_list>
#ifdef DAYSTAR_TEST_BINNED_PLATFORM
extern int GBinnedTestFailAfter;
extern std::size_t GBinnedTestPageSize;
std::size_t GBinnedTestOutstanding();
#endif

int main(int Argc, char** Argv)
{
#ifdef DAYSTAR_TEST_BINNED_PLATFORM
	if (Argc > 1 && std::strcmp(Argv[1], "page16k") == 0) GBinnedTestPageSize = 16384;
	REQUIRE(FPlatformMemory::GetMemoryConstants().PageSize == GBinnedTestPageSize);
#endif
	FLinearArena A;
	if (Argc > 1 && std::strcmp(Argv[1], "badalign") == 0)
	{
		(void)A.TryAllocate(1, 3);
		return 1;
	}
	REQUIRE(!A.IsInitialized() && !A.TryAllocate(16));
	A.Reset(); A.Release();
	REQUIRE(A.TryInitialize(0).Error == EPlatformMemoryError::InvalidArgument);
	REQUIRE(!A.TryInitialize((std::numeric_limits<SIZE_T>::max)()).Succeeded());
	REQUIRE(!A.IsInitialized());
#ifdef DAYSTART_TEST_BINNED_PLATFORM
	GBinnedTestFailAfter = 0;
	REQUIRE(A.TryInitialize(17).Error == EPlatformMemoryError::OutOfMemory);
	REQUIRE(!A.IsInitialized() && GetBinnedTestOutstanding() == 0);
#endif
	REQUIRE(A.TryInitialize(17).Succeeded());
	REQUIRE(A.GetStats().CapacityBytes == 17);
	REQUIRE(A.GetStats().ReservedBytes >= 17);
	REQUIRE(A.TryInitialize(100).Error == EPlatformMemoryError::InvalidState);
	REQUIRE(!A.TryAllocate(0));
	void* First = A.TryAllocate(1); REQUIRE(First);
	void* Second = A.TryAllocate(1); REQUIRE(Second);
	REQUIRE(static_cast<unsigned char*>(Second) - static_cast<unsigned char*>(First) == 16);
	REQUIRE(A.GetStats().UsedBytes == 17);
	REQUIRE(!A.TryAllocate(1));
	REQUIRE(!A.TryAllocate((std::numeric_limits<SIZE_T>::max)()));
	REQUIRE(A.GetStats().UsedBytes == 17);
	A.Reset(); REQUIRE(A.GetStats().UsedBytes == 0 && A.GetStats().PeakUsedByte == 17);
	REQUIRE(A.TryAllocate(17) == First);
	REQUIRE(!A.TryAllocate(1));
	A.Release(); A.Release();
	REQUIRE(!A.IsInitialized() && A.GetStats().ReservedBytes == 0 && A.GetStats().PeakUsedByte == 0);
	REQUIRE(A.TryInitialize(256 * 1024).Succeeded());
	for (const uint32 Align : {0u, 1u, 8u, 16u, 32u, 64u, 4096u, 65536u})
	{
		void* P = A.TryAllocate(19, Align); REQUIRE(P);
		REQUIRE(reinterpret_cast<std::uintptr_t>(P) % (Align < 16 ? 16 : Align) == 0);
		std::memset(P, 0x59, 19);
	}
	A.Release();
	{ 
		FLinearArena Scoped;
		REQUIRE(Scoped.TryInitialize(64).Succeeded()); 
		REQUIRE(Scoped.TryAllocate(8));
	}
#ifdef DAYSTAR_TEST_BINNED_PLATFORM
	REQUIRE(GBinnedTestOutstanding() == 0);
#endif
	std::puts("Linear arena contract tests passed");
}