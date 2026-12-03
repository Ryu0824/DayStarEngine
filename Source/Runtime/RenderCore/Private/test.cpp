#pragma once
#include "RenderCoreAPI.h"
#include <queue>
#include <mutex>
#include <condition_variable>
#include <memory>

class FRenderCommand;
RENDERCORE_API bool StartRenderingThread() noexcept;
RENDERCORE_API bool StopRenderingThread() noexcept;
class RENDERCORE_API FRenderCommandQueue final
{
public:
    static FRenderCommandQueue& Get();
    // Always consumes Command, including rejection and allocation failure.
    bool EnqueueCommand(FRenderCommand* Command) noexcept;
    void RequestStop() noexcept;
    bool HasFailed() const noexcept;
    FRenderCommandQueue(const FRenderCommandQueue&) = delete;
    FRenderCommandQueue& operator=(const FRenderCommandQueue&) = delete;

private:
    friend bool StartRenderingThread() noexcept;
    friend bool StopRenderingThread() noexcept;
    FRenderCommandQueue() = default;
    ~FRenderCommandQueue();
    bool PrepareStart() noexcept;
    void Open() noexcept;
    void ExecuteCommands() noexcept;
    void CancelPending() noexcept;
    enum class EState { Stopped, Starting, Accepting, Draining };
    std::queue<std::unique_ptr<FRenderCommand>> Commands;
    mutable std::mutex Mutex;
    std::condition_variable Condition;
    EState State = EState::Stopped;
    bool Failed = false;
};


#pragma once
#include "RenderCommandQueue.h"
#include "RHICommandList.h"
#include <utility>
#include <type_traits>

class FRenderCommand
{
public:
	virtual ~FRenderCommand() = default;

	virtual void DoTask(FRHICommandListImmediate& RHICmdList) = 0;
	virtual const DCHAR* GetDebugName() const = 0;
};

template<typename TStatId, typename TLambda>
class TLambdaRenderCommand : public FRenderCommand
{
	TLambda Lambda;
public:
	template<typename TCallable>
	explicit TLambdaRenderCommand(TLambda&& InLambda) : Lambda(std::forward<TCallable>(InLambda)) {}
	void DoTask(FRHICommandListImmediate& List) override
	{
		Lambda(List);
	}
	const DCHAR* GetDebugName() const override { return TStatId::Name(); }
};

template<typename TStatId>
struct FEnqueueCommandHelper
{
	template<typename TLambda>
	bool operator()(TLambda&& Lambda) const noexcept
	{
		try
		{
			return FRenderCommandQueue::Get().EnqueueCommand(new TLambdaRenderCommand<TStatId, std::decay_t<TLambda>>(std::forward<TLambda>(Lambda)));
		}
		catch (...) { return false; }
	}
};

extern RENDERCORE_API bool StartRenderingThread() noexcept;
extern RENDERCORE_API bool StopRenderingThread() noexcept;
extern RENDERCORE_API bool IsInRenderingThread();
extern RENDERCORE_API bool HasRenderingThreadFailed() noexcept;

#define ENQUEUE_RENDER_COMMAND(CommandName) \
	struct CommandName##_StatId \
	{\
		static const DCHAR* Name() { return DTEXT(#CommandName);}\
	};\
	FEnqueueCommandHelper<CommandName##_StatId>()