#include "Memory/FLinearArena.h"
#include "Memory/FMemory.h"
#include "Memory/MallocBinned.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <locale>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
	constexpr std::size_t Slots = 256, Cycles = 4, Repeats = 12;
	constexpr std::array<std::size_t, 7> Sizes{ 16,24,64,256,1024,4096,4097 };
	using FClock = std::chrono::steady_clock;
	static_assert(FClock::is_steady && sizeof(void*) == 8);
	struct FBackend
	{
		const char* Name;
		FMalloc* Heap;
		FLinearArena* Arena;
	};

	void Replay(FBackend& Backend, const std::array<std::size_t, Slots>& Requests,
		std::array<void*, Slots>& Pointers, bool Verify)
	{
		try
		{
			for (std::size_t Cycle = 0;Cycle < Cycles;++Cycle)
			{
				for (std::size_t I = 0;I < Slots;++I)
				{
					void* P = Backend.Arena ? Backend.Arena->TryAllocate(Requests[I], 16) :
						Backend.Heap ? Backend.Heap->TryMalloc(Requests[I], 16) : std::malloc(Requests[I]);
					Pointers[I] = P;
					if (!P) throw std::runtime_error("Batch allocation failed");
					if (Verify && reinterpret_cast<std::uintptr_t>(P) % 16)
						throw std::runtime_error("Alignment mismatch");
					auto* Bytes = static_cast<volatile unsigned char*>(P);
					Bytes[0] = 0x5A; Bytes[Requests[I] - 1] = 0xA5;
				}
				for (std::size_t I = 0;I < Slots;++I)
				{
					if (Verify)
					{
						const auto* Bytes = static_cast<volatile unsigned char*>(Pointers[I]);
						if (Bytes[0] != 0x5A || Bytes[Requests[I] - 1] != 0xA5)
							throw std::runtime_error("Boundary marker mismatch");
					}
					if (!Backend.Arena)
					{
						if (Backend.Heap)
							Backend.Heap->Free(Pointers[I]);
						else
							std::free(Pointers[I]);
					}
					Pointers[I] = nullptr;
				}
				if (Backend.Arena)
					Backend.Arena->Reset();
			}
		}
		catch (...)
		{
			for (auto*& P : Pointers)
			{
				if (P && !Backend.Arena)
				{
					if (Backend.Heap)
						Backend.Heap->Free(P);
					else
						std::free(P);
				}
				P = nullptr;
			}
			if (Backend.Arena)
				Backend.Arena->Reset();
			throw;
		}

	}
}

int main(int Argc, char** Argv)
{
	try
	{
#ifndef NDEBUG
		throw std::runtime_error("Release build required");
#endif
		if (Argc != 2)throw std::runtime_error("Usage : LinearArenaBenchMarks output-prefix");
		const std::string Prefix = Argv[1];
		if (Prefix.empty()) throw std::runtime_error("Empty prefix");
		const std::filesystem::path SamplesPath = Prefix + ".samples.csv";
		const std::filesystem::path SummaryPath = Prefix + ".summary.csv";
		if (std::filesystem::exists(SamplesPath) || std::filesystem::exists(SummaryPath))
			throw std::runtime_error("Output already exists");
		if (!SamplesPath.parent_path().empty())
			std::filesystem::create_directories(SamplesPath.parent_path());
		FLinearArena Arena;
		if (!Arena.TryInitialize(2 * 1024 * 1024).Succeeded())
			throw std::runtime_error("Arena initialization failed");
		FMallocBinned Binned;
		FMalloc& System = FMemory::GetAllocator();
		if (std::string(System.GetDescriptiveName()) != "DayStar CRT-backend system allocator")
			throw std::runtime_error("Update labels for changed System backend");
		std::array<FBackend, 4> Backends{ { { "CRT",nullptr,nullptr },{ "System",&System,nullptr },
			{ "BinnedCached",&Binned,nullptr },{ "LinearArena",nullptr,&Arena } } };
		std::ofstream Samples(SamplesPath), Summary(SummaryPath);
		if (!Samples || !Summary)
			throw std::runtime_error("Cannot create CSV");
		Samples.imbue(std::locale::classic());
		Summary.imbue(std::locale::classic());
		Samples << std::setprecision(17);
		Summary << std::setprecision(17);

		const auto RunId = std::chrono::duration_cast<std::chrono::milliseconds>(
			std::chrono::system_clock::now().time_since_epoch()).count();
#if defined(_WIN32)
		constexpr const char* Platform = "Windows";
#else
		constexpr const char* Platform = "Host_mock_not_performance_basline"
#endif
	
		const char* Header = "schema_version,run_id,platform,workload,slots,cycles,repeats,alignment,warmups,arena_capacity_bytes,binned_cache_bytes,binned_cached_slabs_per_class,touch_policy,sizes,backend,";
		Samples << Header << "round,order_position,elapsed_ns,ns_per_allocation_including_reclaim\n";
		Summary << Header << "min_ns_per_allocation_including_reclaim,median_ns_per_allocation_including_reclaim,max_ns_per_allocation_including_reclaim\n";

		for (std::size_t Case = 0;Case <= Sizes.size();++Case)
		{
			Binned.Trim(); Arena.Reset();
			std::array<std::size_t, Slots> Requests{};

			for (std::size_t I = 0;I < Slots;++I)
				Requests[I] = Case == Sizes.size() ? Sizes[I % Sizes.size()] : Sizes[Case];

			const auto SizeLabel = Case == Sizes.size() ? std::string("mixed_cyclic") : std::to_string(Sizes[Case]);
			std::array<void*, Slots> Pointers{};
			std::array<std::vector<double>, 4> Results;
			const auto Enviroment = [&](std::ostream& Out, std::size_t Backend)
				{
					Out << "arena_batch_v1," << RunId << ',' << Platform << ",batch_reclaim,256,4,12,16,1,2097152,2097152,1,volatile_first_last_byte,"
						<< SizeLabel << ',' << Backends[Backend].Name << ',';
				};

			for (std::size_t B = 0;B < 4;B++)
			{
				Results[B].reserve(Repeats);
				Replay(Backends[B], Requests, Pointers, true);
				Replay(Backends[B], Requests, Pointers, false);
			}
			
			for (std::size_t Round = 0;Round < Repeats;++Round)
			{
				for (std::size_t Position = 0;Position < 4;++Position)
				{
					const auto B = (Round + Case + Position) % 4;
					const auto Begin = FClock::now();
					Replay(Backends[B], Requests, Pointers, false);
					const auto End = FClock::now();
					const double Ns = std::chrono::duration<double, std::nano>(End - Begin).count();
					if (Ns <= 0)
						throw std::runtime_error("Clock resolution insufficient");
					Results[B].push_back(Ns);
					if (Binned.GetStats().ActiveAllocations || Arena.GetStats().UsedBytes)
						throw std::runtime_error("Batch not reclaimed");
				}
			}

			for (std::size_t B = 0;B < 4;++B)
			{
				for (std::size_t Round = 0;Round < Repeats;++Round)
				{
					Enviroment(Samples, B);
					const auto Position = (B + 4 - ((Round + Case) % 4)) % 4 + 1;
					Samples << Round + 1 << ',' << Position << ',' << Results[B][Round] << ',' << Results[B][Round] / (Slots * Cycles) << '\n';
				}
				auto& Values = Results[B];
				std::sort(Values.begin(), Values.end());
				Enviroment(Summary, B);
				Summary << Values.front() / (Slots * Cycles) << ',' << (Values[5] + Values[6]) / (2 * Slots * Cycles) << ',' << Values.back() / (Slots * Cycles) << '\n';
			}
		}
		Binned.Trim(); Arena.Release();
		Samples.close(); Summary.close();
		if (Samples.fail() || Summary.fail())
			throw std::runtime_error("CSV Write failed");

		std::cout << "COMPLETE:" << SamplesPath << " and " << SummaryPath << '\n';
	}
	catch (const std::exception& Error)
	{
		std::cerr << Error.what() << "\n Partial CSV is invalid.\n";
		return 1;
	}
}