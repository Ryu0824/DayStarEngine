#include "WindowedEngineServices.h"
#include "PlatformApplication.h"
#include "Modules/ModuleManager.h"
#include "RenderingThread.h"
#include "RenderFrameLimiter.h"
#include "CoreGlobals.h"
#include <chrono>
#include <stdexcept>
#include <exception>

namespace
{
	class FWindowMessageHandler final : public FGenericApplicationMessageHandler
	{
	public:
		void OnWindowClose() override
		{
			RequestEngineExit();
		}

		void OnWindowResized(uint32 InWidth, uint32 InHeight, bool InMinimized) override
		{
			Width = InWidth;
			Height = InHeight;
			Minimized = InMinimized;
		}

		uint32 Width = 1280;
		uint32 Height = 720;

		bool Minimized = false;
	};

	struct FWindowFrameTag
	{
		static const DCHAR* Name()
		{
			return DTEXT("WindowFrame");
		}
	};
}

struct FWindowedServiceState
{
	TSharedPtr<FGenericApplication> Application;
	TSharedPtr<FGenericWindow> Window;
	TSharedPtr<FWindowMessageHandler> Handler;
	std::unique_ptr<FRenderFrameLimiter> Limiter;
	std::chrono::steady_clock::time_point NextFrame{};
	uint32 FrameIntervalsMs = 16;
	bool OwnsRenderer = false;
};

FWindowedEngineServices::FWindowedEngineServices(TSharedPtr<FGenericApplication> App, uint32 Interval)
	:State(std::make_unique<FWindowedServiceState>())
{
	State->Application = std::move(App);
	State->FrameIntervalsMs = Interval;
}

FWindowedEngineServices::~FWindowedEngineServices()
{
	if (!StopRenderer())
		std::terminate();

	ShutdownInitialized();

	ReleasePrepared();
}

bool FWindowedEngineServices::Prepare(const DCHAR*)
{
	FModuleManager::Get();
	if (!State->Application)
		State->Application = CreatePlatformApplication();

	return State->Application.IsValid();
}

bool FWindowedEngineServices::Initialize()
{
	State->Handler = MakeShared<FWindowMessageHandler>();
	State->Application->SetMessageHandler(State->Handler);
	State->Window = State->Application->MakeWindow(FGenericWindowDefinition{});

	if (!State->Window)
		return false;

	State->Window->Show();

	return true;
}

bool FWindowedEngineServices::StartRenderer()
{
	State->Limiter = std::make_unique<FRenderFrameLimiter>(2);
	if (!StartRenderingThread())
	{
		State->Limiter.reset();
		return false;
	}

	State->OwnsRenderer = true;
	State->NextFrame = std::chrono::steady_clock::now();

	return true;
}

void FWindowedEngineServices::Tick()
{
	for (;;)
	{
		State->Application->PumpMessages(0.0f);

		if (State->Application->HasFailed())
			throw std::runtime_error("Application message wait failed");

		if (IsEngineExitRequested())
			return;

		if (RendererFailed())
			throw std::runtime_error("Render thread failed");

		const auto Now = std::chrono::steady_clock::now();

		if (State->Handler->Minimized || Now < State->NextFrame)
		{
			State->Application->WaitForEvents(8);
			continue;
		}

		const auto Admission = State->Limiter->TryBeginFrame();

		if (Admission == EFrameAdmission::WouldBlock)
		{
			State->Application->WaitForEvents(8);
			continue;
		}

		if (Admission != EFrameAdmission::Ready)
			throw std::runtime_error("Frame admission failed");

		if (!FEnqueueCommandHelper<FWindowFrameTag>()([](FRHICommandListImmediate&) {}) ||
			!State->Limiter->EndFrame())
			throw std::runtime_error("Window frame submission failed");

		State->NextFrame = std::chrono::steady_clock::now() + std::chrono::milliseconds(State->FrameIntervalsMs);

		return;
	}
}

bool FWindowedEngineServices::StopRenderer() noexcept
{
	if (!State->OwnsRenderer)
		return true;

	FRenderCommandFence Final;
	const bool Submitted = Final.BeginFence();

	FRenderCommandQueue::Get().RequestStop();

	if (Submitted && State->Application)
	{
		try
		{
			while (Final.GetStatus() == ERenderFenceStatus::Pending)
			{
				State->Application->PumpMessages(0.0f);
				if (State->Application->HasFailed())
					break;
				State->Application->WaitForEvents(8);
			}
		}
		catch(...){}
	}

	if (!StopRenderingThread())
		return false;

	State->OwnsRenderer = false;
	State->Limiter.reset();
	return true;
}

bool FWindowedEngineServices::RendererFailed() const noexcept
{
	return HasRenderingThreadFailed();
}

void FWindowedEngineServices::ShutdownInitialized() noexcept
{
	if (State->OwnsRenderer)
		std::terminate();

	try
	{
		if (State->Application)
			State->Application->SetMessageHandler({});

		if (State->Window)
			State->Window->Destroy();

		State->Window.Reset();
		State->Handler.Reset();
	}
	catch (...)
	{
		std::terminate();
	}
}

void FWindowedEngineServices::ReleasePrepared() noexcept
{
	State->Application.Reset();
}