#include "RenderingThread.h"
#include "RenderCommandFence.h"
#include "RenderFrameLimiter.h"
#include "CoreGlobals.h"
#include <atomic>
#include <future>
#include <iostream>
#include <stdexcept>
#include <thread>

#define REQUIRE(X) do{ if(!(X)) throw std::runtime_error(#X);} while(false)

struct FTestTag
{
	static const DCHAR* Name()
	{
		return DTEXT("RenderSyncTest");
	}
};

template<class T> bool Submit(T&& Work)
{
	return FEnqueueCommandHelper<FTestTag>()(std::forward<T>(Work));
}

struct FRenderScope
{
	FRenderScope()
	{
		ResetEngineExitRequest();
		REQUIRE(StartRenderingThread());
	}

	~FRenderScope()
	{
		if (!StopRenderingThread())
			std::terminate();
	}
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

void FenceOrderAndLifeTime()
{
	FRenderCommandFence Fence;
	REQUIRE(Fence.GetStatus() == ERenderFenceStatus::NotSubmitted);
	REQUIRE(Fence.Wait() == ERenderFenceWaitResult::NotSubmitted);
	REQUIRE(!Fence.BeginFence());
	REQUIRE(Fence.Wait() == ERenderFenceWaitResult::Cancelled);
	std::atomic<int> Order{ 0 };
	FRenderScope Renderer;
	FGate Before, After;
	const auto B = Before.Future, A = After.Future;
	REQUIRE(Submit([&, B](FRHICommandListImmediate&) {B.wait();Order.store(1);}));
	REQUIRE(Fence.BeginFence());
	REQUIRE(Fence.GetStatus() == ERenderFenceStatus::Pending);
	REQUIRE(!Fence.BeginFence());
	REQUIRE(Submit([&, A](FRHICommandListImmediate&){ A.wait(); Order.store(2); }));
	Before.Release();
	REQUIRE(Fence.Wait() == ERenderFenceWaitResult::Completed);
	REQUIRE(Order.load() == 1);
	After.Release();
	REQUIRE(Fence.BeginFence());
	REQUIRE(Fence.Wait() == ERenderFenceWaitResult::Completed);
	REQUIRE(Order.load() == 2);
	FGate Lifetime;
	const auto L = Lifetime.Future;
	REQUIRE(Submit([L](FRHICommandListImmediate&) {L.wait();}));
	{
		FRenderCommandFence Temporary;
		REQUIRE(Temporary.BeginFence());
	}
	Lifetime.Release();
}

void CancellationAndRenderWait()
{
	std::atomic<bool> Rejected{ false };
	FRenderCommandFence WrongThread;
	FRenderCommandFence Cancelled;
	FRenderScope Renderer;
	FGate Gate;
	const auto Future = Gate.Future;
	REQUIRE(Submit([&](FRHICommandListImmediate&)
		{
			Rejected.store(WrongThread.Wait() == ERenderFenceWaitResult::WrongThread);
		}));
	REQUIRE(Submit([Future](FRHICommandListImmediate&)
	{
		Future.wait();
		throw std::runtime_error("Injected render failure");
	}));
	REQUIRE(Cancelled.BeginFence());
	Gate.Release();
	REQUIRE(Cancelled.Wait() == ERenderFenceWaitResult::Cancelled);
	REQUIRE(Rejected.load());
	REQUIRE(HasRenderingThreadFailed());
	REQUIRE(IsEngineExitRequested());
}

void FrameLimits(uint32 Limit)
{
	std::atomic<int> Finished{ 0 };
	FRenderFrameLimiter Limiter(Limit);
	FRenderScope Renderer;
	REQUIRE(!Limiter.EndFrame());
	bool ForeignRejected = false;
	std::thread Foreign([&] {ForeignRejected = !Limiter.BeginFrame();});
	Foreign.join();
	REQUIRE(ForeignRejected);
	for (int I = 0;I < 100;++I)
	{
		REQUIRE(Limiter.BeginFrame());
		REQUIRE(I - Finished.load() < static_cast<int>(Limit));
		REQUIRE(!Limiter.BeginFrame());
		REQUIRE(!Limiter.Drain());
		REQUIRE(Submit([&](FRHICommandListImmediate&)
			{
				Finished.fetch_add(1);
			}));
		REQUIRE(Limiter.EndFrame());
	}
	REQUIRE(Limiter.Drain());
	REQUIRE(Finished.load() == 100);
	REQUIRE(Limiter.Drain());
}

void CancelledFrameAdmission()
{
	FRenderFrameLimiter Limiter(1);
	FRenderScope Renderer;
	FGate Gate;
	auto Future = Gate.Future;
	REQUIRE(Limiter.BeginFrame());
	REQUIRE(Submit([Future](FRHICommandListImmediate&)
		{
			Future.wait();
			throw 7;
		}));
	REQUIRE(Limiter.EndFrame());
	uint32 Pending = 0;
	REQUIRE(Limiter.TryBeginFrame(&Pending) == EFrameAdmission::WouldBlock && Pending == 1);
	Gate.Release();
	REQUIRE(!Limiter.BeginFrame());
	REQUIRE(!Limiter.Drain());
}

int main()
{
	try
	{
		bool InvalidLimit = false;
		try
		{
			FRenderFrameLimiter Invalid(0);
		}
		catch (const std::invalid_argument&)
		{
			InvalidLimit = true;
		}
		REQUIRE(InvalidLimit);

		FenceOrderAndLifeTime();
		CancellationAndRenderWait();
		FrameLimits(1);
		FrameLimits(2);
		CancelledFrameAdmission();
		FrameLimits(2);
		std::cout << "Render sync tests passed\n";

		return 0;
	}
	catch (const std::exception& Error)
	{
		std::cerr << Error.what() << '\n';
		return 1;
	}
}