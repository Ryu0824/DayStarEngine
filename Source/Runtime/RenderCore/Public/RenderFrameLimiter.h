#pragma once
#include "RenderCommandFence.h"
#include <deque>
#include <thread>

enum class EFrameAdmission : uint8
{
	Ready,
	WouldBlock,
	Failed,
	InvalidCall
};

class RENDERCORE_API FRenderFrameLimiter final
{
public:
	explicit FRenderFrameLimiter(uint32 InMaXFrames = 2);
	FRenderFrameLimiter(uint32 InMaXFrames, std::shared_ptr<FPlatformEvent> Signal);
	~FRenderFrameLimiter();
	FPlatformEvent* GetCompletionEvent() const noexcept
	{
		return Completion.get();
	}
	uint64 OldestCompletionEvent(uint64& FrameNumber) const noexcept;
	FRenderFrameLimiter(const FRenderFrameLimiter&) = delete;
	FRenderFrameLimiter& operator=(const FRenderFrameLimiter&) = delete;
	bool BeginFrame() noexcept;
	EFrameAdmission TryBeginFrame() noexcept;
	EFrameAdmission TryBeginFrame(uint32* OutPending) noexcept;
	bool EndFrame() noexcept;
	bool EndFrame(uint64 FrameNumber) noexcept;
	bool Drain() noexcept;

private:
	bool IsOwner() const noexcept;
	std::shared_ptr<FPlatformEvent> Completion;
	const uint32 MaxFrames;
	const std::thread::id Owner;
	std::deque<std::unique_ptr<FRenderCommandFence>>Frames;
	bool FrameOpen = false;
	bool Failed = false;
};