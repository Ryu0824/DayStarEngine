#include "WindowedEngineServices.h"
#include "RenderFrameLimiter.h"
#include "RenderingThread.h"
#include "CoreGlobals.h"
#include <atomic>
#include <future>
#include <iostream>
#include <stdexcept>
#include <thread>

#define REQUIRE(X) do { if(!(X)) throw std::runtime_error(#X);}while(false)

struct FTag
{
	static const DCHAR* Name()
	{
		return DTEXT("WindowLifecycleTest");
	}
};

template<class F> 
bool Submit(F&& Function)
{
	return FEnqueueCommandHelper<FTag>()(std::forward<F>(Function));
};

struct FGate 
{
	std::promise<void> Promise;
	std::shared_future<void> Future = Promise.get_future().share();
	bool Released = false;
	void Release()
	{
		if (!Released)
		{
			Released = true;
			Promise.set_value();
		}
	}

	~FGate()
	{
		Release();
	}
};

struct FFakeWindow final : FGenericWindow
{
	bool Destroyed = false, ThrowShow = false, DestroyedAfterRender = false;
	std::atomic<bool>* RenderDone = nullptr;

	void Show() override
	{
		if (ThrowShow)
			throw std::runtime_error("Show failed");
	}

	void Hide() override {}
	void* GetOSWindowHandle() const override { return nullptr; }
	void Destroy() override
	{
		Destroyed = true;
		DestroyedAfterRender = !RenderDone || RenderDone->load();
	}
};

struct FFakeApplication final : FGenericApplication
{
	TSharedPtr<FFakeWindow> Window = MakeShared<FFakeWindow>();
	bool FailCreate = false, CloseOnPump = false, ThrowPump = false;
	int Pumps = 0, Waits = 0;
	std::function<void()> OnWait;

	TSharedPtr<FGenericWindow> MakeWindow(const FGenericWindowDefinition&) override
	{
		return FailCreate ? TSharedPtr<FGenericWindow>{} : Window;
	}

	void PumpMessages(float)override
	{
		++Pumps;
		if (ThrowPump)
			throw std::runtime_error("Pump failed");
		if (CloseOnPump && MessageHandler)
			MessageHandler->OnWindowClose();
	}

	void WaitForEvents(uint32) override
	{
		++Waits;
		if (OnWait)
			OnWait();
	}
};

void Rollback(bool ShowFailure)
{
	auto App = MakeShared<FFakeApplication>().ToSharedPtr();
	App->FailCreate = !ShowFailure;
	App->Window->ThrowShow = ShowFailure;
	FWindowedEngineServices Services(App, 0);
	FEngineLoop Loop(Services);

	REQUIRE(Loop.PreInit(DTEXT("")) == 0);
	REQUIRE(Loop.Init() == static_cast<int32>(EEngineLoopError::InitializationFailed));
	REQUIRE(!App->GetMessageHandler());
	REQUIRE(!ShowFailure || App->Window->Destroyed);
	REQUIRE(Loop.Exit());
}

void NonblockingAdmission()
{
	REQUIRE(StartRenderingThread());
	struct FStop
	{
		~FStop()
		{
			if (!StopRenderingThread())
				std::terminate();
		}
	}Stop;

	FGate Gate;
	auto Future = Gate.Future;

	FRenderFrameLimiter Limiter(1);

	REQUIRE(Limiter.TryBeginFrame() == EFrameAdmission::Ready);
	REQUIRE(Limiter.TryBeginFrame() == EFrameAdmission::InvalidCall);
	REQUIRE(Submit([Future](FRHICommandListImmediate&) {
		Future.wait();
		}));

	REQUIRE(Limiter.EndFrame());
	REQUIRE(Limiter.TryBeginFrame() == EFrameAdmission::WouldBlock);
	Gate.Release();
	REQUIRE(Limiter.Drain());
	REQUIRE(Limiter.TryBeginFrame() == EFrameAdmission::Ready);
	REQUIRE(Limiter.EndFrame());
	REQUIRE(Limiter.Drain());
}

void CloseDuringBacklog()
{
	std::atomic<bool> Done{ false };

	auto App = MakeShared<FFakeApplication>().ToSharedPtr();
	App->Window->RenderDone = &Done;
	FWindowedEngineServices Services(App, 0);
	FEngineLoop Loop(Services);

	FGate Gate;
	auto Future = Gate.Future;
	
	REQUIRE(Loop.PreInit(DTEXT("")) == 0 && Loop.Init() == 0);
	REQUIRE(Submit([Future, &Done](FRHICommandListImmediate&)
		{
			Future.wait();Done.store(true);
		}));

	REQUIRE(Loop.Tick());
	REQUIRE(Loop.Tick());

	const int Before = App->Pumps;

	App->OnWait = [&] {App->CloseOnPump = true; Gate.Release();};

	REQUIRE(Loop.Tick());
	REQUIRE(App->Waits > 0 && App->Pumps > Before && IsEngineExitRequested());
	REQUIRE(Loop.Exit());
	REQUIRE(App->Window->Destroyed && App->Window->DestroyedAfterRender);
	REQUIRE(!App->GetMessageHandler());
}

void PumpFailure()
{
	auto App = MakeShared<FFakeApplication>().ToSharedPtr();
	FWindowedEngineServices Services(App, 0);
	FEngineLoop Loop(Services);

	REQUIRE(Loop.PreInit(DTEXT("")) == 0 && Loop.Init() == 0);
	App->ThrowPump = true;
	REQUIRE(!Loop.Tick());
	REQUIRE(Loop.GetLastError() == EEngineLoopError::TickFailed);
	REQUIRE(App->Window->Destroyed);
}

void NormalClose()
{
	auto App = MakeShared<FFakeApplication>().ToSharedPtr();
	App->CloseOnPump = true;
	FWindowedEngineServices Services(App, 0);
	FEngineLoop Loop(Services);
	REQUIRE(RunEngineLoop(Loop, DTEXT("")) == 0);
	REQUIRE(App->Window->Destroyed && !App->GetMessageHandler());
}

int main()
{
	try
	{
		NonblockingAdmission();
		Rollback(false);
		Rollback(true);
		CloseDuringBacklog();
		PumpFailure();
		NormalClose();
		NormalClose();

		std::cout << "Window lifecycle tests passed\n";
		return 0;
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << '\n';
		return 1;
	}
}