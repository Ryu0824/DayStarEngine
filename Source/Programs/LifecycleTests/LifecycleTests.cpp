#include "EngineLoop.h"
#include "CoreGlobals.h"
#include "RenderingThread.h"
#include "Modules/ModuleManager.h"
#include <atomic>
#include <functional>
#include <future>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

extern int32 GuardedMain(const DCHAR* CmdLine);

#define REQUIRE(E) do { if(!(E)) throw std::runtime_error(#E);} while(false)

namespace
{
	class FFakeServices final : public IEngineLoopServices
	{
	public:
		std::vector<int> Events;
		int FailAt = 0;
		bool ThrowFailure = false;
		bool RenderFailed = false;
		int Ticks = 0;
		FEngineLoop* Loop = nullptr;
		bool ReentryOK = true;
		FFakeServices()
		{
			Events.reserve(64);
		}

		bool Step(int Stage)
		{
			Events.push_back(Stage);
			if (Loop)
			{
				ReentryOK &= Loop->Init() == static_cast<int32>(EEngineLoopError::Busy);
				ReentryOK &= !Loop->Tick() && !Loop->Exit();
			}
			if (Stage == FailAt)
			{
				if (ThrowFailure)
					throw std::runtime_error("Injected failure");
				return false;
			}

			return true;
		}

		bool Prepare(const DCHAR*) override { return Step(1); }
		bool Initialize() override { return Step(2); }
		bool StartRenderer() override { return Step(3); }
		void Tick() override
		{
			if (!Step(4))
				throw std::runtime_error("Injected tick failure");
			if (++Ticks == 3)
				RequestEngineExit();
		}

		bool StopRenderer() noexcept override
		{
			Events.push_back(5);
			return true;
		}

		bool RendererFailed() const noexcept override { return RenderFailed; }
		void ShutdownInitialized() noexcept override { Events.push_back(6); }
		void ReleasePrepared() noexcept override { Events.push_back(7); }
	};

	void TestEngine()
	{
		{
			FFakeServices Services;
			FEngineLoop Loop(Services);
			REQUIRE(!Loop.Tick());
			REQUIRE(Loop.Init() == static_cast<int32>(EEngineLoopError::InvalidState));
			Services.Loop = &Loop;

			REQUIRE(RunEngineLoop(Loop, DTEXT("-headless")) == 0);
			REQUIRE((Services.Events == std::vector<int>{1, 2, 3, 4, 4, 4, 5, 6, 7}));
			REQUIRE(Services.ReentryOK && Loop.GetState() == EEngineLoopState::Stopped);
			REQUIRE(Loop.Exit());
			REQUIRE(Services.Events.size() == 9);
			REQUIRE(Loop.PreInit(DTEXT("")) == static_cast<int32>(EEngineLoopError::InvalidState));
		}

		for (int Stage = 1; Stage <= 4; ++Stage)
		{
			for (bool Throw : { false, true})
			{
				FFakeServices Services;
				Services.FailAt = Stage;
				Services.ThrowFailure = Throw;
				FEngineLoop Loop(Services);
				const auto Expected = Stage == 1 ? EEngineLoopError::PreparationFailed :
					Stage == 2 ? EEngineLoopError::InitializationFailed :
					Stage == 3 ? EEngineLoopError::RendererStartFailed : EEngineLoopError::TickFailed;
				REQUIRE(RunEngineLoop(Loop, DTEXT("")) == static_cast<int32>(Expected));
				REQUIRE(Loop.GetLastError() == Expected && Loop.GetState() == EEngineLoopState::Stopped);
				const std::vector<int> ExpectedEvents = Stage == 1 ? std::vector<int>{1, 7} :
					Stage == 2 ? std::vector<int>{1, 2, 6, 7} :
					Stage == 2 ? std::vector<int>{1, 2, 3, 6, 7} : std::vector<int>{ 1,2,3,4,5,6,7 };

				REQUIRE(Services.Events == ExpectedEvents);
				REQUIRE(Loop.Exit() && Services.Events == ExpectedEvents);
			}
		}
		{
			FFakeServices A, B;
			FEngineLoop First(A), Second(B);
			REQUIRE(First.PreInit(DTEXT("")) == 0);
			REQUIRE(First.PreInit(DTEXT("")) == static_cast<int32>(EEngineLoopError::InvalidState));
			REQUIRE(Second.PreInit(DTEXT("")) == static_cast<int32>(EEngineLoopError::AnotherEngineActive));

			bool WrongThreadOK = false;

			std::thread Worker([&]
				{
					WrongThreadOK = RunEngineLoop(First, DTEXT("")) == static_cast<int32>(EEngineLoopError::WrongThread);
					WrongThreadOK &= !First.Tick() && !First.Exit();
					RequestEngineExit();
				});
			Worker.join();
			REQUIRE(WrongThreadOK && IsEngineExitRequested());
			REQUIRE(First.Exit());
			REQUIRE(RunEngineLoop(Second, DTEXT("")) == 0);
		}
		{
			FFakeServices Services;
			{
				FEngineLoop Loop(Services);
				REQUIRE(Loop.PreInit(DTEXT("")) == 0 && Loop.Init() == 0);
				REQUIRE(Loop.Init() == static_cast<int32>(EEngineLoopError::InvalidState));
				Services.RenderFailed = true;
				REQUIRE(!Loop.Tick());
				REQUIRE(Loop.GetLastError() == EEngineLoopError::RendererFailed);
			}
			REQUIRE((Services.Events == std::vector<int>{1, 2, 3, 5, 6, 7}));
		}
		{
			FFakeServices Services;
			{
				FEngineLoop Loop(Services);
				REQUIRE(Loop.PreInit(DTEXT("")) == 0);
			}
			REQUIRE((Services.Events == std::vector<int>{1, 7}));
		}
		{
			FFakeServices Services;
			FEngineLoop Loop(Services);
			REQUIRE(Loop.PreInit(DTEXT("")) == 0 && Loop.Init() == 0);
			Services.RenderFailed = true;
			REQUIRE(Loop.Exit());
			REQUIRE(Loop.GetLastError() == EEngineLoopError::RendererFailed);
		}
	}
	class FTrackedCommand final : public FRenderCommand
	{
		std::atomic<int>& Destroyed;
		std::function<void()> Body;

	public:
		FTrackedCommand(std::atomic<int>& InDestroyed, std::function<void()> InBody)
			:Destroyed(InDestroyed), Body(std::move(InBody)) {
		}
		~FTrackedCommand() override { ++Destroyed; }

		void DoTask(FRHICommandListImmediate&) override { Body(); }
		const DCHAR* GetDebugName() const override { return DTEXT("Tracked"); }
	};

	void TestRenderer()
	{
		auto& Queue = FRenderCommandQueue::Get();
		std::atomic<int> Destroyed{ 0 }, Executed{ 0 };
		REQUIRE(!Queue.EnqueueCommand(new FTrackedCommand(Destroyed, [&] {++Executed;})));
		REQUIRE(Destroyed == 1 && Executed == 0);
		for (int Run = 0;Run < 3;++Run)
		{
			REQUIRE(StartRenderingThread());
			REQUIRE(!StartRenderingThread());

			bool ThreadIdentity = false, SelfControlRejected = false, ForeignRejected = false;
			std::thread Worker([&] {ForeignRejected = !StartRenderingThread() && !StopRenderingThread();});

			Worker.join();

			const bool Accepted = Queue.EnqueueCommand(new FTrackedCommand(Destroyed, [&] {
				ThreadIdentity = IsInRenderingThread();
				SelfControlRejected = !StartRenderingThread() && !StopRenderingThread();
				++Executed;
				}));

			const bool Stopped = StopRenderingThread();
			REQUIRE(Accepted && Stopped && ThreadIdentity && SelfControlRejected && ForeignRejected);
			REQUIRE(StopRenderingThread() && !IsInRenderingThread());
		}

		REQUIRE(Destroyed == 4 && Executed == 3);
		{
			REQUIRE(StartRenderingThread());
			std::promise<void> Entered, Release;

			auto Gate = Release.get_future().share();

			REQUIRE(Queue.EnqueueCommand(new FTrackedCommand(Destroyed, [&] {
				Entered.set_value(); Gate.wait(); ++Executed;
				})));
			Entered.get_future().wait();
			const bool Accepted = Queue.EnqueueCommand(new FTrackedCommand(Destroyed, [&] {++Executed;}));
			Queue.RequestStop();
			const bool Rejected = !Queue.EnqueueCommand(new FTrackedCommand(Destroyed, [&] {++Executed;}));
			Release.set_value();

			const bool Stopped = StopRenderingThread();
			REQUIRE(Accepted && Rejected && Stopped);
			REQUIRE(Destroyed == 7 && Executed == 5);
		}


		{
			ResetEngineExitRequest();
			REQUIRE(StartRenderingThread());
			std::promise<void> Entered, Release;
			auto Gate = Release.get_future().share();

			REQUIRE(Queue.EnqueueCommand(new FTrackedCommand(Destroyed, [&] {
				Entered.set_value(); Gate.wait(); throw std::runtime_error("Render failure");
				})));

			Entered.get_future().wait();
			const bool Accepted = Queue.EnqueueCommand(new FTrackedCommand(Destroyed, [&] {++Executed;}));
			Release.set_value();
			const bool Stopped = StopRenderingThread();

			REQUIRE(Accepted && Stopped && HasRenderingThreadFailed() && IsEngineExitRequested());
			REQUIRE(Destroyed == 9 && Executed == 5);
			REQUIRE(StartRenderingThread() && !HasRenderingThreadFailed());
			REQUIRE(StopRenderingThread());
		}

		for (int Run = 0;Run < 16;++Run)
		{
			REQUIRE(StartRenderingThread());
			REQUIRE(StopRenderingThread());
		}
	}

	void TestRealEngineAndModules()
	{
		auto& Manager = FModuleManager::Get();
		auto* Module = Manager.LoadModule(DTEXT("M5GoodA.dll"));
		REQUIRE(Module);

		for (int Run = 0;Run < 2;++Run)
		{
			FEngineLoop Loop;
			REQUIRE(Loop.PreInit(DTEXT("-headless")) == 0 && Loop.Init() == 0);
			REQUIRE(Loop.Tick() && Loop.Tick());
			REQUIRE(GuardedMain(DTEXT("")) == static_cast<int32>(EEngineLoopError::AnotherEngineActive));
			REQUIRE(Manager.GetModule(DTEXT("M5GoodA.dll")) == Module);
			RequestEngineExit();
			REQUIRE(!Loop.Tick() && Loop.Exit());
			REQUIRE(Loop.GetLastError() == EEngineLoopError::None);
			REQUIRE(Manager.GetModule(DTEXT("M5GoodA.dll")) == Module);
		}
		REQUIRE(Manager.UnloadModule(DTEXT("M5GoodA.dll")));
	}
};

int main()
{
	try
	{
		FModuleManager::Get();
		TestEngine();
		TestRenderer();
		TestRealEngineAndModules();
		std::cout << "M6 Lifecycle checks complete\n";
	}
	catch (const std::exception& Error)
	{
		StopRenderingThread();
		FModuleManager::Get().UnloadAllModules();
		std::cerr << Error.what() << '\n';
		return 1;
	}
}