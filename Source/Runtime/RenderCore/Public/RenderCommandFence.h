#pragma once
#include "RenderCoreAPI.h"
#include <memory>

struct FRenderFenceState;
enum class ERenderFenceStatus : uint8 { NotSubmitted, Pending, Completed, Cancelled };
enum class ERendeerFenceWaitResult : uint8 {Completed, Cancelled, NotSubmitted, WrongThread};

class RENDERCORE_API FRenderCommandFence final
{
public:
	FRenderCommandFence() noexcept;
	~FRenderCommandFence();

	FRenderCommandFence(const FRenderCommandFence&) = delete;
	FRenderCommandFence& operator=(const FRenderCommandFence&) = delete;
	bool BeginFence() noexcept;
	ERenderFenceStatus GetStatus() const noexcept;
	ERendeerFenceWaitResult Wait() const noexcept;

private:
	std::shared_ptr<FRenderFenceState> State;
	bool SubmissionFailed = false;
};