#include "RenderingThread.h"
#include "RenderFrameLimiter.h"
#include "CoreGlobals.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <locale>
#include <stdexcept>
#include <string>
#include <vector>

using FClock = std::chrono::steady_clock;
using FTime = FClock::time_point;
struct FSample
{
	FTime Start, Submit, RenderStart, End;
	double AdmissionUs = 0;
	uint64 GameHash = 0, RenderHash = 0;
};

struct FWorkload
{
	const char* Name;
	uint32 GameIterations;
	uint32 RenderIterations;
};

struct FResult
{
	std::vector<FSample> Samples;
	double TotalMs;
};

struct FBenchTag
{
	static const DCHAR* Name()
	{
		return DTEXT("RenderSyncBenchmark");
	}
};

uint64 Work(uint64 Value, uint32 Iterations)
{
	for (uint64 I = 0;I < Iterations;++I)
	{
		Value ^= Value >> 12;
		Value ^= Value << 25;
		Value ^= Value >> 27;
		Value *= UINT64_C(2685821657736338717);
	}
	return Value;
}

double Us(FTime A, FTime B)
{
	return std::chrono::duration<double, std::micro>(B - A).count();
}

struct FRenderScope
{
	explicit FRenderScope(bool InActive) 
		: Active(InActive)
	{
		if (Active)
		{
			ResetEngineExitRequest();
			if (!StartRenderingThread())
				throw std::runtime_error("Start failed");
		}
	}
	~FRenderScope()
	{
		if (Active && !StopRenderingThread())
			std::terminate();
	}

	bool Active;
};

FResult Run(const FWorkload& Workload, int Mode, uint32 Count)
{
	FResult Result{ std::vector<FSample>(Count),0 };
	FRenderFrameLimiter Limiter(Mode == 0 ? 1 : static_cast<uint32>(Mode));
	FRenderScope Renderer(Mode != 0);
	const auto Start = FClock::now();

	for (uint32 I = 0;I < Count;++I)
	{
		auto& S = Result.Samples[I];
		const auto BeforeAdmission = FClock::now();
		if (Mode && !Limiter.BeginFrame())
			throw std::runtime_error("Frame admission failed");
		S.Start = FClock::now();
		S.AdmissionUs = Mode ? Us(BeforeAdmission, S.Start) : 0;
		S.GameHash = Work(static_cast<uint64>(I) + 1, Workload.GameIterations);
		S.Submit = FClock::now();

		auto Render = [&S, Iterations = Workload.RenderIterations](FRHICommandListImmediate&)
			{
				S.RenderStart = FClock::now();
				S.RenderHash = Work(S.GameHash, Iterations);
				S.End = FClock::now();
			};

		if (!Mode)
		{
			FRHICommandListImmediate List;
			Render(List);
		}
		else if (!FEnqueueCommandHelper<FBenchTag>()(std::move(Render)) || !Limiter.EndFrame())
			throw std::runtime_error("Submission failed");
	}

	if (Mode && !Limiter.Drain())
		throw std::runtime_error("Drain failed");
	Result.TotalMs = Us(Start, FClock::now()) / 1000.0;
	return Result;
}

double Quantile(std::vector<double> Values, double Q)
{
	std::sort(Values.begin(), Values.end());
	return Values[static_cast<size_t>(std::ceil(Q * Values.size())) - 1];
}

uint32 Number(const char* Text, uint32 Maximum)
{
	const std::string S(Text);
	size_t Used = 0;

	const auto Value = std::stoull(S, &Used);
	if (Used != S.size() || Value == 0 || Value > Maximum)
		throw std::runtime_error("Invalid numeric argument");

	return static_cast<uint32>(Value);
}

int main(int Argc, char** Argv)
{
	try
	{
#ifndef NDEBUG
		throw std::runtime_error("Release build required");
#endif
		if (Argc < 2 || Argc>4)
			throw std::runtime_error("Usage : RendersyncBenchmarks output-prefix [frames=300] [repeats=3]");

		const uint32 Count = Argc > 2 ? Number(Argv[2], 1000000) : 300;
		const uint32 Repeats = Argc > 3 ? Number(Argv[3], 100) : 3;

		std::ofstream Samples(std::string(Argv[1]) + ".samples.csv");
		std::ofstream Summary(std::string(Argv[1]) + ".summary.csv");
	
		if (!Samples || !Summary)
			throw std::runtime_error("Cannot open output files; create the parent directory first");

		Samples.imbue(std::locale::classic());
		Summary.imbue(std::locale::classic());

		Samples << std::setprecision(12);
		Summary << std::setprecision(12);

		Samples << "workload,mode,run,frame,admission_us,game_us,queue_us,render_us,latency_us,game_hash,render_hash\n";
		Summary << "workload,mode,run,frames,total_ms,fps,admission_total_us,latency_median_us,latency_p95_us,latency_max_us,checksum\n";

		const FWorkload Workloads[] = { { "balanced",50000,50000 },{ "game_heavy",100000,10000 },
			{ "render_heavy",10000,100000 },{ "tiny",64,64 } };

		const char* Names[] = { "single","split_1","split_2" };

		for (const auto& W : Workloads)
		{
			for (int Mode = 0;Mode < 3;++Mode)
				(void)Run(W, Mode, 32);

			std::vector<uint64> Expected(Count);

			for (uint32 I = 0;I < Count;++I)
				Expected[I] = Work(Work(static_cast<uint64>(I) + 1, W.GameIterations), W.RenderIterations);

			for (uint32 RunIndex = 0;RunIndex < Repeats;++RunIndex)
			{
				for (int Offset = 0;Offset < 3;++Offset)
				{
					const int Mode = static_cast<int>((RunIndex + Offset) % 3);
					const auto Result = Run(W, Mode, Count);
					double Admission = 0;
					uint64 Checksum = 0;
					std::vector<double> Latencies;
					Latencies.reserve(Count);

					for (uint32 I = 0;I < Count;++I)
					{
						const auto& S = Result.Samples[I];
						if (S.RenderHash != Expected[I])
							throw std::runtime_error("Workload checksum mismatch");

						Checksum ^= S.RenderHash;
						Admission += S.AdmissionUs;

						const auto Latency = Us(S.Start, S.End);
						Latencies.push_back(Latency);

						Samples << W.Name << ',' << Names[Mode] << ',' << RunIndex + 1 << ',' << I << ','
							<< S.AdmissionUs << ',' << Us(S.Start, S.Submit) << ',' << Us(S.Submit, S.RenderStart)
							<< ',' << Us(S.RenderStart, S.End) << ',' << Latency << ',' << S.GameHash << ',' << S.RenderHash << '\n';
					}

					Summary << W.Name << ',' << Names[Mode] << ',' << RunIndex + 1 << ',' << Count << ','
						<< Result.TotalMs << ',' << Count*1000.0/Result.TotalMs << ',' << Admission
						<< ',' << Quantile(Latencies,0.5) << ',' << Quantile(Latencies,0.95) << ',' << *std::max_element(Latencies.begin(),Latencies.end()) << ',' << Checksum << '\n';
				}
			}
		}

		Samples.flush();
		Summary.flush();

		if (!Samples || !Summary)
			throw std::runtime_error("CSV write failed");

		std::cout << "Benchmark complete; all workload checksums matched.\n";

		return 0;
	}
	catch (const std::exception& Error)
	{
		std::cerr << Error.what() << '\n';
		return 1;
	}
}