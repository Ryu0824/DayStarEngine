#pragma once
#include "RenderCoreAPI.h"
#include <memory>

struct FRenderFenceState;
class FPlatformEvent;
enum class ERenderFenceStatus : uint8 { NotSubmitted, Pending, Completed, Cancelled };
enum class ERenderFenceWaitResult : uint8 {Completed, Cancelled, NotSubmitted, WrongThread};

class RENDERCORE_API FRenderCommandFence final
{
public:
	FRenderCommandFence() noexcept;
	~FRenderCommandFence();

	FRenderCommandFence(const FRenderCommandFence&) = delete;
	FRenderCommandFence& operator=(const FRenderCommandFence&) = delete;
	bool BeginFence() noexcept;
	bool BeginFence(const std::shared_ptr<FPlatformEvent>& Signal, uint64 FrameNumber) noexcept;
	uint64 CompletionTime(uint64& FrameNumber) const noexcept;
	ERenderFenceStatus GetStatus() const noexcept;
	ERenderFenceWaitResult Wait() const noexcept;

private:
	std::shared_ptr<FRenderFenceState> State;
	bool SubmissionFailed = false;
};