#include "Stats/Stats.h"
#include <thread>
#include <cstdio>
#include <fstream>
#include <string>
#include <iostream>
#include <stdexcept>
#define REQUIRE(X) do { if (!(X)) throw std::runtime_error(#X); } while(false)

int main()
{
    try
    {
#if DAYSTAR_ENABLE_STATS
        DS_STAT_SET(IndexCount, 3);
        DS_STAT_ADD(IndexCount, 33);
        uint64 Worker = 0;
        std::thread Other([&] {
            DS_STAT_INC(IndexCount);
            Worker = CurrentFrameStats().IndexCount;
        });
        Other.join();
        REQUIRE(Worker == 1 && CurrentFrameStats().IndexCount == 36);
#if DAYSTAR_ENABLE_PROFILING
        {
            DS_PROFILE_SCOPE(Matrix);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        REQUIRE(CurrentFrameStats().MatrixNs > 0);
#endif
#endif
        FFrameStatsStream Stream(1);
        Stream.Publish({1});
        Stream.Publish({2});
        REQUIRE(Stream.Num() == 1 && Stream.Lost() == 1 && Stream[0].FrameNumber == 1);
        FFrameStatsCapture Capture;
        Capture.Game.Publish({1});
        Capture.Game.Publish({3});
        Capture.Render.Publish({2});
        Capture.Render.Publish({3});
        const auto Count = Capture.VisitPairs([](auto& G, auto& R) {
            REQUIRE(G.FrameNumber == 3 && R.FrameNumber == 3);
        });
        REQUIRE(Count == 1);

        FFrameStatsRow Row{};
        Row.Presented = true;
        for (uint64 N = 4; N <= 6; ++N)
        {
            Row.FrameNumber = N;
            Row.WorkNs = 10 * N;
            Row.FrameIntervalNs = 120;
            Row.WouldBlockCount = Row.WaitCallCount = 2;
            Row.AdmissionWaitNs = 90;
            Row.MaxSingleWaitNs = 60;
            Row.FramesInFlight = 2;
            Row.UploadBytes = 64;
            Row.EventDriven = true;
            Row.WakeSample = N == 4;
            Row.WakeLatencyNs = N == 4 ? 17 : 0;
            Row.Resized = N == 6;
            Capture.Game.Publish(Row);
            Capture.Render.Publish(Row);
        }
        REQUIRE(Capture.WriteCsv("StatsTestsOutput"));
        std::ifstream Summary("StatsTestsOutput/FrameStats.summary.csv");
        std::string Line;
        REQUIRE(std::getline(Summary, Line) && Line.starts_with("metric,count,"));
        REQUIRE(std::getline(Summary, Line));
        REQUIRE(Line == "gameNs,2,40,45,45,50,50,50,0,0,2");
        bool Latency = false, Peak = false, Upload = false, Mesh = false, Matrix = false;
        while (std::getline(Summary, Line))
        {
            Latency |= Line.starts_with("wakeLatencyNs,1,17,17,17,");
            Peak |= Line == "maxSingleWaitNs,2,60,60,60,60,60,60,0,0,2";
            Upload |= Line.starts_with("uploadBytes,2,64,64,64,");
            Mesh |= Line.starts_with("meshDrawNs,");
            Matrix |= Line.starts_with("matrixNs,");
        }
        REQUIRE(Latency && Peak && Upload && Mesh == bool(DAYSTAR_ENABLE_PROFILING) && Matrix == Mesh);
        Summary.close();
        std::ifstream Frames("StatsTestsOutput/FrameStats.csv");
        REQUIRE(std::getline(Frames, Line) && Line.find("admissionWaitNs") != std::string::npos);
        REQUIRE(std::getline(Frames, Line) && std::getline(Frames, Line));
        REQUIRE(Line.find(",120,2,2,60,2,Event,") != std::string::npos);
        Frames.close();
        std::remove("StatsTestsOutput/FrameStats.csv");
        std::remove("StatsTestsOutput/FrameStats.summary.csv");
        return 0;
    }
    catch (const std::exception& E) { std::cerr << E.what(); return 1; }
}
