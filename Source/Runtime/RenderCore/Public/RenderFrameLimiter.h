#pragma once
#include "RenderCommandFence.h"
#include <deque>
#include <thread>

class RENDERCORE_API FRenderFrameLimiter final
{
public:
	explicit FRenderFrameLimiter(uint32 InMaXFrames = 2);
	~FRenderFrameLimiter();
	FRenderFrameLimiter(const FRenderFrameLimiter&) = delete;
	FRenderFrameLimiter& operator=(const FRenderFrameLimiter&) = delete;
	bool BeginFrame() noexcept;
	bool EndFrame() noexcept;
	bool Drain() noexcept;

private:
	bool IsOwner() const noexcept;
	const uint32 MaxFrames;
	const std::thread::id Owner;
	std::deque<std::unique_ptr<FRenderCommandFence>>Frames;
	bool FrameOpen = false;
	bool Failed = false;
};