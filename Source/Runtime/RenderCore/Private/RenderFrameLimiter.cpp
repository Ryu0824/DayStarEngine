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

bool FRenderFrameLimiter::BeginFrame() noexcept
{
	if (!IsOwner() || FrameOpen || Failed)
		return false;

	while (!Frames.empty())
	{
		const auto Status = Frames.front()->GetStatus();
		if (Status == ERenderFenceStatus::Pending && Frames.size() < MaxFrames)
			break;

		if (Frames.front()->Wait() != ERenderFenceWaitResult::Completed)
		{
			Failed = true;
			return false;
		}

		Frames.pop_front();
	}

	try
	{
		Frames.push_back(std::make_unique<FRenderCommandFence>());
		FrameOpen = true;
		return true;
	}
	catch (...)
	{
		Failed = true;
		return false;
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