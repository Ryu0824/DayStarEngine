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