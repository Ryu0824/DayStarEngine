#include "RenderCommandFence.h"
#include "RenderingThread.h"
#include "HAL/PlatformEvent.h"
#include "Stats/Stats.h"
#include "CoreGlobals.h"
#include <mutex>
#include <condition_variable>

struct FRenderFenceState
{
	std::shared_ptr<FPlatformEvent> Signal;
	uint64 Number = 0;
	uint64 CompletedNs = 0;
	mutable std::mutex Mutex;
	std::condition_variable Condition;
	ERenderFenceStatus Status = ERenderFenceStatus::Pending;

	void Finish(ERenderFenceStatus Result) noexcept
	{
		{
			std::lock_guard<std::mutex> Lock(Mutex);
			if (Status != ERenderFenceStatus::Pending)
				return;

			Status = Result;
#if DAYSTAR_ENABLE_STATS
			if (Number && Result == ERenderFenceStatus::Completed)
				CompletedNs = FPlatformTime::Nanoseconds();
#endif
		}
		Condition.notify_all();
		if (Signal && !Signal->Trigger())
			IsEngineExitRequested();
	}
};

namespace
{
	class FFenceCommand final : public FRenderCommand
	{
	public:
		explicit FFenceCommand(std::shared_ptr<FRenderFenceState> InState)
			:State(std::move(InState)){ }

		~FFenceCommand() override 
		{ 
			State->Finish(ERenderFenceStatus::Cancelled); 
		}

		void DoTask(FRHICommandListImmediate&) override
		{
			State->Finish(ERenderFenceStatus::Completed);
		}

		const DCHAR* GetDebugName() const override
		{
			return DTEXT("RenderFence");
		}

	private:
		std::shared_ptr<FRenderFenceState> State;
	};
}

FRenderCommandFence::FRenderCommandFence() noexcept = default;
FRenderCommandFence::~FRenderCommandFence() = default;

bool FRenderCommandFence::BeginFence() noexcept
{
	return BeginFence({}, 0);
}

uint64 FRenderCommandFence::CompletionTime(uint64& FrameNumber) const noexcept
{
	if (!State)
		return 0;
	
	std::lock_guard<std::mutex> Lock(State->Mutex);
	FrameNumber = State->Number;
	return State->CompletedNs;
}

bool FRenderCommandFence::BeginFence(const std::shared_ptr<FPlatformEvent>& Signal, uint64 FrameNumber) noexcept
{
	if (GetStatus() == ERenderFenceStatus::Pending)
		return false;

	State.reset();
	SubmissionFailed = false;

	try
	{
		State = std::make_shared<FRenderFenceState>();
		State->Number = FrameNumber;
		State->Signal = Signal;
		return FRenderCommandQueue::Get().EnqueueCommand(new FFenceCommand(State));
	}
	catch (...)
	{
		SubmissionFailed = true;
		if (State)
			State->Finish(ERenderFenceStatus::Cancelled);
		return false;
	}
}

ERenderFenceStatus FRenderCommandFence::GetStatus() const noexcept
{
	if (!State)
		return SubmissionFailed ? ERenderFenceStatus::Cancelled : ERenderFenceStatus::NotSubmitted;

	std::lock_guard<std::mutex> Lock(State->Mutex);

	return State->Status;
}

ERenderFenceWaitResult FRenderCommandFence::Wait() const noexcept
{
	if (IsInRenderingThread())
		return ERenderFenceWaitResult::WrongThread;

	const auto Shared = State;

	if (!Shared)
		return SubmissionFailed ? ERenderFenceWaitResult::Cancelled : ERenderFenceWaitResult::NotSubmitted;

	std::unique_lock<std::mutex> Lock(Shared->Mutex);

	Shared->Condition.wait(Lock, [&]
		{
			return Shared->Status != ERenderFenceStatus::Pending;
		});

	return Shared->Status == ERenderFenceStatus::Completed ?
		ERenderFenceWaitResult::Completed : ERenderFenceWaitResult::Cancelled;
}