#include "Stats/Stats.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <vector>
#include <locale>

bool FFrameStatsCapture::WriteCsv(const char* Directory) const noexcept
{
	try
	{
		if (!Directory || !*Directory)
			return false;

		const std::filesystem::path Root(Directory);
		std::filesystem::create_directories(Root);

		std::ofstream Frames(Root / "FrameStats.csv");
		std::ofstream Summary(Root / "FrameStats.summary.csv");

		Frames.imbue(std::locale::classic());
		Summary.imbue(std::locale::classic());

		if (!Frames || !Summary)
			return false;

		Frames << "frame,steady,presented,resized,resumed,gameNs,admissionWaitNs,renderNs,presentNs,"
			"drawCalls,indexedDrawCalls,indices,triangles,uploadBytes,bufferCreates,depthCreates,"
			"matrixNs,meshDrawNs,profiling,frameIntervalNs,wouldBlockCount,waitCallCount,maxSingleWaitNs,framesInFlight,"
			"waitPolicy,eventWakeCount,messageWakeCount,timeoutWakeCount,pumpMessagesNs,fenceFrame,fenceCompletionsNs,wakeSample,wakeLatencyNs\n";

		std::vector<uint64> GameTimes, RenderTimes, Presents, Waits;
		std::vector<uint64> Intervals, Blocks, Calls, Peaks, Depths, Uploads;
		std::vector<uint64> Events, Messages, Timeouts, Pumps, Latencies;
#if DAYSTAR_ENABLE_PROFILING
		std::vector<uint64> Matrices, Draws;
#endif

		const uint32 Pairs = VisitPairs([&](const FFrameStatsRow& G, const FFrameStatsRow& R)
			{
				const bool Steady = G.FrameNumber > 1 && R.Presented && !R.Resized && !G.Resumed;
				Frames << G.FrameNumber << ',' << Steady << ',' << R.Presented << ',' << R.Resized << ','
					<< G.Resumed << ',' << G.WorkNs << ',' << G.AdmissionWaitNs << ',' << R.WorkNs << ','
					<< R.PresentNs << ',' << R.DrawCalls << ',' << R.IndexedDrawCalls << ',' << R.IndexCount << ','
					<< R.TriangleCount << ',' << R.UploadBytes << ',' << R.BufferCreates << ','
					<< R.DepthBufferCreates << ',' << G.MatrixNs << ',' << R.MeshDrawNs << ','
					<< DAYSTAR_ENABLE_PROFILING << ',' << G.FrameIntervalNs << ',' << G.WouldBlockCount
					<< ',' << G.WaitCallCount << ',' << G.MaxSingleWaitNs << ',' << G.FramesInFlight
					<< ',' << (G.EventDriven ? "Event" : "Polling") << ',' << G.EventWakeCount
					<< ',' << G.MessageWakeCount << ',' << G.TimeoutWakeCount << ',' << G.PumpMessagesNs
					<< ',' << G.FenceFrame << ',' << G.FenceCompletionNs << ',' << G.WakeSample
					<< ',' << G.WakeLatencyNs << '\n';
	
				if (!Steady)
					return;

				GameTimes.push_back(G.WorkNs);
				RenderTimes.push_back(R.WorkNs);
				Presents.push_back(R.PresentNs);
				Waits.push_back(G.AdmissionWaitNs);
				Intervals.push_back(G.FrameIntervalNs);
				Blocks.push_back(G.WouldBlockCount);
				Calls.push_back(G.WaitCallCount);
				Peaks.push_back(G.MaxSingleWaitNs);
				Depths.push_back(G.FramesInFlight);
				Uploads.push_back(R.UploadBytes);
				Events.push_back(G.EventWakeCount);
				Messages.push_back(G.MessageWakeCount);
				Timeouts.push_back(G.TimeoutWakeCount);
				Pumps.push_back(G.PumpMessagesNs);
				if (G.WakeSample)
					Latencies.push_back(G.WakeLatencyNs);
#if DAYSTAR_ENABLE_PROFILING
				Matrices.push_back(G.MatrixNs);
				Draws.push_back(R.MeshDrawNs);
#endif
			});
		Summary << "metric,count,min,median,mean,p95,p99,max,gameDropped,renderDropped,unmatched\n";

		auto Emit = [&](const char* Name, std::vector<uint64>& V)
			{
				std::sort(V.begin(), V.end());
				const auto N = V.size();

				Summary << Name << ',' << N;

				if (N)
				{
					double Sum = 0;
					for (auto Value : V)
						Sum += static_cast<double>(Value);
					const double Median = 0.5 * double(V[(N - 1) / 2]) + 0.5 * double(V[N / 2]);
					Summary << ',' << V.front() << ',' << Median << ',' << Sum / double(N)
						<< ',' << V[(95 * N - 1) / 100] << ',' << V[(99 * N - 1) / 100] << ',' << V.back();
				}
				else
					Summary << ", , , , , , ";

				Summary << ',' << Game.Lost() << ',' << Render.Lost() << ','
					<< Game.Num() + Render.Num() - 2 * Pairs << '\n';
			};

		Emit("gameNs", GameTimes);
		Emit("renderNs", RenderTimes);
		Emit("presentNs", Presents);
		Emit("admissionWaitNs", Waits);
		Emit("frameIntervalNs", Intervals);
		Emit("wouldBlockCount", Blocks);
		Emit("waitCallCount", Calls);
		Emit("maxSingleWaitNs", Peaks);
		Emit("framesInFlight", Depths);
		Emit("uploadBytes", Uploads);
		Emit("eventWakeCount", Events);
		Emit("messageWakeCount", Messages);
		Emit("timeoutWakeCount", Timeouts);
		Emit("pumpMessagesNs", Pumps);
		Emit("wakeLatencyNs", Latencies);

#if DAYSTAR_ENABLE_PROFILING
		Emit("matrixNs", Matrices);
		Emit("meshDrawNs", Draws);
#endif
		Frames.close();
		Summary.close();

		return Frames.good() && Summary.good();
	}
	catch (...)
	{
		return false;
	}
}