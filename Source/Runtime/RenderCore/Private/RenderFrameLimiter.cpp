#include "RenderFrameLimiter.h"
#include "RenderingThread.h"
#include <stdexcept>

FRenderFrameLimiter::FRenderFrameLimiter(uint32 InMaxFrames)
	:MaxFrames(InMaxFrames), Owner(std::this_thread::get_id())
{
	if (!MaxFrames)
		throw std::invalid_argument("MaxFrames must be positive");
}

FRenderFrameLimiter::~FRenderFrameLimiter() = default;

bool FRenderFrameLimiter::IsOwner() const noexcept
{
	return !IsInRenderingThread() && Owner == std::this_thread::get_id();
}

EFrameAdmission FRenderFrameLimiter::TryBeginFrame() noexcept
{
	return TryBeginFrame(nullptr);
}

EFrameAdmission FRenderFrameLimiter::TryBeginFrame(uint32* OutPending) noexcept
{
	if (!IsOwner() || FrameOpen)
		return EFrameAdmission::InvalidCall;

	if (Failed)
		return EFrameAdmission::Failed;

	while (!Frames.empty())
	{
		const auto Status = Frames.front()->GetStatus();
		if (Status == ERenderFenceStatus::Pending)
			break;

		if (Status != ERenderFenceStatus::Completed)
		{
			Failed = true;
			return EFrameAdmission::Failed;
		}

		Frames.pop_front();
	}

	if (OutPending)
		*OutPending = static_cast<uint32>(Frames.size());

	if (Frames.size() >= MaxFrames)
		return EFrameAdmission::WouldBlock;

	try
	{
		Frames.push_back(std::make_unique<FRenderCommandFence>());
		FrameOpen = true;
		return EFrameAdmission::Ready;
	}
	catch (...)
	{
		Failed = true;
		return EFrameAdmission::Failed;
	}
}

bool FRenderFrameLimiter::BeginFrame() noexcept
{
	for (;;)
	{
		const auto Result = TryBeginFrame();
		if (Result == EFrameAdmission::Ready)
			return true;

		if (Result != EFrameAdmission::WouldBlock)
			return false;

		if (Frames.front()->Wait() != ERenderFenceWaitResult::Completed)
		{
			Failed = true;
			return false;
		}
	}
}

bool FRenderFrameLimiter::EndFrame() noexcept
{
	if (!IsOwner() || !FrameOpen || Failed)
		return false;

	FrameOpen = false;

	if (!Frames.back()->BeginFence())
	{
		Failed = true;
		return false;
	}

	return true;
}

bool FRenderFrameLimiter::Drain() noexcept
{
	if (!IsOwner() || FrameOpen)
		return false;

	bool Success = !Failed;

	while (!Frames.empty())
	{
		if (Frames.front()->Wait() != ERenderFenceWaitResult::Completed)
			Success = false;
		Frames.pop_front();
	}

	Failed = !Success;
	return Success;
}