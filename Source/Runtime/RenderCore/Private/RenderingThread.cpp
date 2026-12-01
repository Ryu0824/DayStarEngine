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

	try
	{
		State.Worker = std::thread(
			[&Queue]
			{
				InRenderThread = true;
				Queue.ExecuteCommands();
				InRenderThread = false;
			});
	}
	catch (...)
	{
		Queue.CancelPending();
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
			return false;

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