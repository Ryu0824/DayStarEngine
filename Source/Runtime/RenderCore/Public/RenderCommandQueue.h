#pragma once
#include "RenderCoreAPI.h"
#include <queue>
#include <mutex>
#include <condition_variable>
#include <memory>

// 전방 선언
class FRenderCommand;
using FRenderThreadFinalizer = void(*)(void*) noexcept;

RENDERCORE_API bool StartRenderingThread() noexcept;
RENDERCORE_API bool StartRenderingThreadWithFinalizer(FRenderThreadFinalizer Finalizer, void* Context) noexcept;
RENDERCORE_API bool IsRenderingThreadFinished() noexcept;
RENDERCORE_API bool StopRenderingThread() noexcept;

class RENDERCORE_API FRenderCommandQueue final
{
public:
	static FRenderCommandQueue& Get();

	bool EnqueueCommand(FRenderCommand* Command) noexcept;
	void RequestStop() noexcept;
	bool HasFailed() const noexcept;
	FRenderCommandQueue(const FRenderCommandQueue&) = delete;
	FRenderCommandQueue& operator=(const FRenderCommandQueue&) = delete;

private:
	friend bool StartRenderingThreadWithFinalizer(FRenderThreadFinalizer, void*) noexcept;
	friend bool StopRenderingThread() noexcept;
	
	FRenderCommandQueue() = default;
	~FRenderCommandQueue();

	bool PrepareStart() noexcept;
	void Open() noexcept;
	void ExecuteCommands() noexcept;
	void CancelPending() noexcept;

	enum class EState
	{
		Stopped,
		Starting,
		Accepting,
		Draining
	};

	std::queue<std::unique_ptr<FRenderCommand>> Commands;
	mutable std::mutex Mutex;
	std::condition_variable Condition;
	EState State = EState::Stopped;
	bool Failed = false;
};