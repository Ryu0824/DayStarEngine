#include "../TestSupport/FakeWindowHarness.h"
#include "HAL/PlatformProcess.h"
#include "CoreGlobals.h"
#include "RenderFrameLimiter.h"
#include <iostream>
#include <future>
#include <stdexcept>

#define REQUIRE(X) do { if (!(X)) throw std::runtime_error(#X); } while(false)

struct FTag { static const DCHAR* Name() { return DTEXT("FrameWaitTest"); } };
struct FThreadScope
{
	FThreadScope() { ResetEngineExitRequest(); REQUIRE(StartRenderingThread()); }
	~FThreadScope() { if (!StopRenderingThread()) std::terminate(); }
};

void EventContract()
{
	auto Auto = FPlatformProcess::CreateSynchEvent(EEventResetMode::AutoReset);
	REQUIRE(Auto && Auto->Wait(0) == EEventWaitResult::Timeout);
	REQUIRE(Auto->Trigger() && Auto->Trigger());
	REQUIRE(Auto->Wait(0) == EEventWaitResult::Signaled);
	REQUIRE(Auto->Wait(0) == EEventWaitResult::Timeout);
	auto Manual = FPlatformProcess::CreateSynchEvent(EEventResetMode::ManualReset);
	REQUIRE(Manual);
	auto Wait = [Manual] { return Manual->Wait(3000); };
	auto A = std::async(std::launch::async, Wait);
	auto B = std::async(std::launch::async, Wait);
	REQUIRE(Manual->Trigger());
	REQUIRE(A.get() == EEventWaitResult::Signaled && B.get() == EEventWaitResult::Signaled);
	REQUIRE(Manual->Wait(0) == EEventWaitResult::Signaled);
	REQUIRE(Manual->Reset() && Manual->Wait(0) == EEventWaitResult::Timeout);
	RequestEngineExit();
	auto Exit = GetEngineExitEvent();
	REQUIRE(Exit && Exit->Wait(0) == EEventWaitResult::Signaled);
	ResetEngineExitRequest();
	REQUIRE(Exit->Wait(0) == EEventWaitResult::Timeout);
}

void FenceSignal(bool Fail)
{
	FThreadScope Scope;
	auto Event = FPlatformProcess::CreateSynchEvent(EEventResetMode::AutoReset);
	REQUIRE(Event);
	FRenderCommandFence Fence;
	std::promise<void> Release;
	auto Gate = Release.get_future().share();
	REQUIRE(FEnqueueCommandHelper<FTag>()([Gate, Fail](FRHICommandListImmediate&) {
		Gate.wait();
		if (Fail) throw std::runtime_error("Injected error");
	}));
	REQUIRE(Fence.BeginFence(Event, 77));
	std::weak_ptr<FPlatformEvent> Weak = Event;
	Event.reset();
	REQUIRE(!Weak.expired());
	Release.set_value();
	REQUIRE(Weak.lock()->Wait(3000) == EEventWaitResult::Signaled);
	REQUIRE(Fence.GetStatus() == (Fail ? ERenderFenceStatus::Cancelled : ERenderFenceStatus::Completed));
}

void Coalescing()
{
	FThreadScope Scope;
	auto Event = FPlatformProcess::CreateSynchEvent(EEventResetMode::AutoReset);
	REQUIRE(Event);
	FRenderFrameLimiter Limiter(2, Event);
	for (uint64 I = 1; I <= 2; ++I)
		REQUIRE(Limiter.BeginFrame() && Limiter.EndFrame(I));
	FlushFakeRenderer();
	REQUIRE(Event->Wait(0) == EEventWaitResult::Signaled);
	REQUIRE(Event->Wait(0) == EEventWaitResult::Timeout);
	uint32 Pending = 9;
	REQUIRE(Limiter.TryBeginFrame(&Pending) == EFrameAdmission::Ready && Pending == 0);
	REQUIRE(Limiter.EndFrame(3) && Limiter.Drain());
}

void WindowWait(bool Exit)
{
	FFakeModule Module;
	auto App = MakeShared<FFakeApplication>(Module.State).ToSharedPtr();
	FWindowedEngineServices Services(App, 0, &Module);
	FEngineLoop Loop(Services);
	REQUIRE(Loop.PreInit(DTEXT("-FrameWait=Event")) == 0 && Loop.Init() == 0);
	std::promise<void> Release;
	auto Gate = Release.get_future().share();
	REQUIRE(FEnqueueCommandHelper<FTag>()([Gate](FRHICommandListImmediate&) { Gate.wait(); }));
	REQUIRE(Loop.Tick() && Loop.Tick());
	int Calls = 0, FirstPump = 0;
	App->OnSignals = [&](FPlatformEvent* const* Signals, uint32 Count, uint32 Timeout) {
		REQUIRE(Count == 2 && Timeout == 250);
		if (++Calls == 1)
		{
			FirstPump = App->Pumps;
			return FApplicationWaitResult{ EApplicationWake::Message };
		}
		REQUIRE(Calls == 2 && App->Pumps > FirstPump);
		if (Exit) RequestEngineExit();
		Release.set_value();
		const uint32 Index = Exit ? 0u : 1u;
		REQUIRE(Signals[Index]->Wait(3000) == EEventWaitResult::Signaled);
		return FApplicationWaitResult{ EApplicationWake::Signal, Index };
	};
	Loop.Tick();
	REQUIRE(Calls == 2);
	REQUIRE(Services.GetRenderStats().SubmittedFrames == (Exit ? 2u : 3u));
	REQUIRE(Loop.Exit() && Module.State.CorrectThread && Module.State.CorrectOrder);
}

int main()
{
	try
	{
		EventContract();
		Coalescing();
		FenceSignal(false);
		FenceSignal(true);
		WindowWait(false);
		WindowWait(true);
		return 0;
	}
	catch (const std::exception& E) { std::cerr << E.what(); return 1; }
}
