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
		Frames.imbue(std::locale::classic());

		if (!Frames || !Summary)
			return false;

		Frames << "frame,steady,presented,resized,resumed,gameNs,admissionwaitNs,renderNs,presentNs,"
			"drawCalls,indexedDrawCalls,indices,triangles,uploadBytes,bufferCreates,depthCreates,"
			"matrixNs,meshDrawNs,profiling\n";

		std::vector<uint64> GameTimes, RenderTimes, Presents, Waits;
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
					<< DAYSTAR_ENABLE_PROFILING << '\n';

				if (!Steady)
					return;

				GameTimes.push_back(G.WorkNs);
				RenderTimes.push_back(R.WorkNs);
				Presents.push_back(R.PresentNs);
				Waits.push_back(G.AdmissionWaitNs);
#if DAYSTAR_ENABLE_PROFILING
				Matrices.push_back(G.MatrixNs);
				Draw.push_back(R.MeshDrawNs);
#endif
			});
		Summary << "metic,count,min,median,mean,p95,p99,max,gameDropped,renderDropped,unmatched\n";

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

#if DAYSTAR_ENABLE_RPOFILING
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