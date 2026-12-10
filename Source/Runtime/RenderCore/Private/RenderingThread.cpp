#include "RenderingThread.h"
#include <thread>
#include <mutex>
#include <exception>

namespace
{
	thread_local bool InRenderThread = false;
	struct FRenderThreadControl
	{
		std::mutex Mutex;
		std::thread Worker;
		std::thread::id Owner;
		bool Joining = false;
		std::atomic<bool> Finished{ true };
	};

	FRenderThreadControl& Control()
	{
		FRenderCommandQueue::Get();
		static FRenderThreadControl Instance;
		return Instance;
	}
}

bool StartRenderingThread() noexcept
{
	return StartRenderingThreadWithFinalizer(nullptr, nullptr);
}

bool IsRenderingThreadFinished() noexcept
{
	return Control().Finished.load(std::memory_order_acquire);
}

bool StartRenderingThreadWithFinalizer(FRenderThreadFinalizer Finalizer, void* Context) noexcept
{
	if (InRenderThread)
		return false;

	auto& State = Control();

	std::lock_guard<std::mutex> Lock(State.Mutex);
	const auto Caller = std::this_thread::get_id();

	if (State.Joining || State.Worker.joinable() ||
		(State.Owner != std::thread::id{} && State.Owner != Caller))
		return false;

	auto& Queue = FRenderCommandQueue::Get();

	if (!Queue.PrepareStart())
		return false;

	State.Finished.store(false, std::memory_order_release);

	try
	{
		State.Worker = std::thread(
			[&Queue, &State, Finalizer, Context]
			{
				InRenderThread = true;
				Queue.ExecuteCommands();
				if (Finalizer)
					Finalizer(Context);
				InRenderThread = false;
				State.Finished.store(true, std::memory_order_release);
			});
	}
	catch (...)
	{
		Queue.CancelPending();
		State.Finished.store(true, std::memory_order_release);
		return false;
	}

	State.Owner = Caller;
	Queue.Open();

	return true;
}

bool StopRenderingThread() noexcept
{
	if (InRenderThread)
		return false;

	auto& State = Control();

	std::thread Worker;
	{
		std::lock_guard<std::mutex> Lock(State.Mutex);
		if (State.Joining || (State.Owner != std::thread::id{} &&
			State.Owner != std::this_thread::get_id()))
			return false;

		if (!State.Worker.joinable())
			return true;

		State.Joining = true;
		FRenderCommandQueue::Get().RequestStop();
		Worker = std::move(State.Worker);
	}

	try
	{
		Worker.join();
	}
	catch (...)
	{
		std::terminate();
	}

	{
		std::lock_guard<std::mutex> Lock(State.Mutex);
		State.Joining = false;
	}

	return true;
}

bool IsInRenderingThread()
{
	return InRenderThread;
}

bool HasRenderingThreadFailed() noexcept
{
	return FRenderCommandQueue::Get().HasFailed();
}