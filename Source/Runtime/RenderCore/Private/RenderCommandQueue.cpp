#include "RenderCommandQueue.h"
#include "RenderingThread.h"
#include "CoreGlobals.h"
#include <exception>
#include "Logging/LogMacros.h"

FRenderCommandQueue::~FRenderCommandQueue() = default;

FRenderCommandQueue& FRenderCommandQueue::Get()
{
	static FRenderCommandQueue Instance;
	return Instance;
}

bool FRenderCommandQueue::PrepareStart() noexcept
{
	std::lock_guard<std::mutex> Lock(Mutex);
	if (State != EState::Stopped || !Commands.empty())
		return false;

	Failed = false;
	State = EState::Starting;
	return true;
}

void FRenderCommandQueue::Open() noexcept
{
	{
		std::lock_guard<std::mutex> Lock(Mutex);
		if (State == EState::Starting) State = EState::Accepting;
	}

	Condition.notify_all();
}

bool FRenderCommandQueue::EnqueueCommand(FRenderCommand* Command) noexcept
{
	std::unique_ptr<FRenderCommand> Owned(Command);
	if (!Owned)
		return false;

	try
	{
		std::lock_guard<std::mutex> Lock(Mutex);
		if (State != EState::Accepting) 
			return false;

		Commands.push(std::move(Owned));
	}
	catch (...)
	{
		return false;
	}

	Condition.notify_one();
	return true;
}

void FRenderCommandQueue::RequestStop() noexcept
{
	{
		std::lock_guard<std::mutex> Lock(Mutex);
		if (State != EState::Stopped)
			State = EState::Draining;
	}

	Condition.notify_all();
}

bool FRenderCommandQueue::HasFailed() const noexcept
{
	std::lock_guard<std::mutex> Lock(Mutex);
	return Failed;
}

void FRenderCommandQueue::CancelPending() noexcept
{
	for (;;)
	{
		std::unique_ptr<FRenderCommand> Dropped;
		{
			std::lock_guard<std::mutex> Lock(Mutex);
			State = EState::Draining;
			if (Commands.empty())
			{
				State = EState::Stopped;
				break;
			}
			Dropped = std::move(Commands.front());
			Commands.pop();
		}
	}
	Condition.notify_all();
}

void FRenderCommandQueue::ExecuteCommands() noexcept
{
	FRHICommandListImmediate List;

	for (;;)
	{
		std::unique_ptr<FRenderCommand> Task;
		{
			std::unique_lock<std::mutex> Lock(Mutex);
			Condition.wait(Lock, [this]
				{
					return !Commands.empty() || State == EState::Draining || State == EState::Stopped;
				});
			if (Commands.empty())
			{
				State = EState::Stopped;
				return;
			}
			Task = std::move(Commands.front());
			Commands.pop();
		}
		
		try
		{
			Task->DoTask(List);
		}
		catch (...)
		{
			{
				std::lock_guard<std::mutex> Lock(Mutex);
				Failed = true;
				State = EState::Draining;
			}
			RequestEngineExit();

			try
			{
				const FLogCategoryBase Category(DTEXT("RenderingThread"));
				try { throw; }
				catch (const std::exception& Error)
				{
					DS_LOG(Category, ELogVerbosity::Error, DTEXT("Render command failed: %s (%hs)")
						, Task->GetDebugName(),Error.what());
				}
				catch (...)
				{
					DS_LOG(Category, ELogVerbosity::Error, DTEXT("Render command failed: %s (unknown exception)")
						, Task->GetDebugName());
				}
			}
			catch(...){}

			Task.reset();
			CancelPending();
			return;
		}
	}
}