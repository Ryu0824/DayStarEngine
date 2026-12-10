#include "EngineLoop.h"
#include "Modules/ModuleManager.h"
#include "CoreGlobals.h"
#include "RenderingThread.h"
#include "RenderFrameLimiter.h"
#include "Logging/LogMacros.h"
#include <atomic>
#include <exception>
#include <stdexcept>

namespace
{
	std::atomic<FEngineLoop*> ActiveLoop{ nullptr };
	const FLogCategoryBase EngineLog(DTEXT("EngineLoop"));
	struct FOperationScope
	{
		bool& Active;
		explicit FOperationScope(bool& Value)
			: Active(Value)
		{
			Active = true;
		}
		~FOperationScope()
		{
			Active = false;
		}
	};

	class FHeadlessEngineServices final : public IEngineLoopServices
	{
	public:
		bool Prepare(const DCHAR*) override
		{
			FModuleManager::Get();
			return true;
		}
		bool Initialize() override { return true; }
		bool StartRenderer() override
		{
			Limiter = std::make_unique<FRenderFrameLimiter>(2);
			if (!StartRenderingThread())
			{
				Limiter.reset();
				return false;
			}

			return true;
		}

		void Tick() override
		{
			if (!Limiter || !Limiter->BeginFrame())
				throw std::runtime_error("Frame admission failed");

			struct FEngineTickState
			{
				static const DCHAR* Name()
				{
					return DTEXT("EngineLoopRenderTick");
				}
			};

			const bool Accepted = FEnqueueCommandHelper<FEngineTickState>()(
				[](FRHICommandListImmediate&) {});

			if (!Accepted || !Limiter->EndFrame())
				throw std::runtime_error("Render command submission rejected");
		}

		bool StopRenderer() noexcept override
		{
			if (!StopRenderingThread())
				return false;
			Limiter.reset();
			return true;
		}
		bool RendererFailed() const noexcept override { return HasRenderingThreadFailed(); }
		void ShutdownInitialized() noexcept override {};
		void ReleasePrepared() noexcept override {};

	private:
		std::unique_ptr<FRenderFrameLimiter> Limiter;
	};

	IEngineLoopServices& DefaultServices()
	{
		static FHeadlessEngineServices Services;
		return Services;
	}
}

FEngineLoop::FEngineLoop()
	:FEngineLoop(DefaultServices())
{
}

FEngineLoop::FEngineLoop(IEngineLoopServices& InServices)
	:Services(InServices), Owner(std::this_thread::get_id())
{
}

FEngineLoop::~FEngineLoop()
{
	if (!Exit())
		std::terminate();
}

bool FEngineLoop::IsOwner() const noexcept
{
	return Owner == std::this_thread::get_id();
}

int32 FEngineLoop::PreInit(const DCHAR* CmdLine)
{
	if (!IsOwner())
		return static_cast<int32>(EEngineLoopError::WrongThread);

	if (InOperation) return static_cast<int32>(EEngineLoopError::Busy);

	if (State != EEngineLoopState::Created)
		return static_cast<int32>(EEngineLoopError::InvalidState);

	FOperationScope Scope(InOperation);
	FEngineLoop* Expected = nullptr;

	if (!ActiveLoop.compare_exchange_strong(Expected, this))
		return static_cast<int32>(EEngineLoopError::AnotherEngineActive);

	OwnsSession = true;
	ResetEngineExitRequest();
	PrepareAttempted = true;

	try
	{
		if (!Services.Prepare(CmdLine))
			return Fail(EEngineLoopError::PreparationFailed);
	}
	catch (...)
	{
		return Fail(EEngineLoopError::PreparationFailed);
	}

	State = EEngineLoopState::Prepared;

	return 0;
}

int32 FEngineLoop::Init()
{
	if (!IsOwner())
		return static_cast<int32>(EEngineLoopError::WrongThread);

	if (InOperation)
		return static_cast<int32>(EEngineLoopError::Busy);

	if (State != EEngineLoopState::Prepared)
		return static_cast<int32>(EEngineLoopError::InvalidState);

	FOperationScope Scope(InOperation);
	InitializeAttempted = true;

	try
	{
		if (!Services.Initialize())
			return Fail(EEngineLoopError::InitializationFailed);
	}
	catch (...)
	{
		return Fail(EEngineLoopError::InitializationFailed);
	}

	try
	{
		if (!Services.StartRenderer())
			return Fail(EEngineLoopError::RendererStartFailed);
	}
	catch (...)
	{
		return Fail(EEngineLoopError::RendererStartFailed);
	}

	OwnsRenderer = true;
	State = EEngineLoopState::Running;

	return 0;
}

bool FEngineLoop::Tick()
{
	if (!IsOwner() || InOperation || State != EEngineLoopState::Running)
		return false;

	FOperationScope Scope(InOperation);

	if (Services.RendererFailed())
	{
		Fail(EEngineLoopError::RendererFailed);
		return false;
	}

	if (IsEngineExitRequested())
		return false;

	try
	{
		Services.Tick();
	}
	catch (...)
	{
		Fail(Services.RendererFailed() ? EEngineLoopError::RendererFailed : EEngineLoopError::TickFailed);
		return false;
	}

	return true;
}

int32 FEngineLoop::Fail(EEngineLoopError Error) noexcept
{
	if (LastError == EEngineLoopError::None)
		LastError = Error;

	Cleanup();

	try
	{
		DS_LOG(EngineLog, ELogVerbosity::Error, DTEXT("Engine lifecycle failed: %d"), static_cast<int>(Error));
	}
	catch (...) {}
	return static_cast<int32>(Error);
}

void FEngineLoop::Cleanup() noexcept
{
	State = EEngineLoopState::Stopping;

	if (OwnsRenderer)
	{
		if (!Services.StopRenderer())
			std::terminate();

		OwnsRenderer = false;

		if (Services.RendererFailed() && LastError == EEngineLoopError::None)
			LastError = EEngineLoopError::RendererFailed;
	}

	if (InitializeAttempted)
	{
		InitializeAttempted = false;
		Services.ShutdownInitialized();
	}

	if (PrepareAttempted)
	{
		PrepareAttempted = false;
		Services.ReleasePrepared();
	}

	State = EEngineLoopState::Stopped;

	if (OwnsSession)
	{
		OwnsSession = false;
		ActiveLoop.store(nullptr);
	}
}

bool FEngineLoop::Exit() noexcept
{
	if (!IsOwner() || InOperation)
		return false;

	if (State == EEngineLoopState::Stopped)
		return true;

	FOperationScope Scope(InOperation);
	Cleanup();
	return true;
}

int32 RunEngineLoop(FEngineLoop& Loop, const DCHAR* CmdLine)
{
	if (const int32 Error = Loop.PreInit(CmdLine))
		return Error;

	struct FExitScope
	{
		FEngineLoop& Loop;
		~FExitScope()
		{
			if (!Loop.Exit())
				std::terminate();
		}
	}Scope{ Loop };

	if (const int32 Error = Loop.Init())
		return Error;

	while (!IsEngineExitRequested())
		if (!Loop.Tick())
			break;

	if (!Loop.Exit())
		std::terminate();

	return static_cast<int32>(Loop.GetLastError());
}