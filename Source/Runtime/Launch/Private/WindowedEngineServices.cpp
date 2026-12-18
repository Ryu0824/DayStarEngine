#include "Stats/Stats.h"
#include "HAL/PlatformProcess.h"
#include <string_view>
#include "WindowedEngineServices.h"
#include "PlatformApplication.h"
#include "Modules/ModuleManager.h"
#include "RenderingThread.h"
#include "RenderFrameLimiter.h"
#include "SimpleMeshRenderer.h"
#include <string>
#include "CoreGlobals.h"
#include "Logging/LogMacros.h"
#include <chrono>
#include <atomic>
#include <thread>
#include <stdexcept>
#include <exception>

namespace
{
	using FClock = std::chrono::steady_clock;
	enum class EFrameWaitPolicy
	{
		Polling,
		EventDriven
	};

	bool ParseFrameWait(const DCHAR* Args, EFrameWaitPolicy& Policy)
	{
		using FView = std::basic_string_view<DCHAR>;
		FView Text(DTEXT("-FrameWait=Event"));
		bool Found = false;
		while (!Text.empty())
		{
			const auto First = Text.find_first_not_of(DTEXT(" \t\r\n"));
			if (First == FView::npos)
				break;
			Text.remove_prefix(First);
			const auto Token = Text.substr(0, Text.find_first_of(DTEXT(" \t\r\n")));
			Text.remove_prefix(Token.size());
			if (!Token.starts_with(DTEXT("-FrameWait=")))
				continue;

			if (Found)
				return false;

			Found = true;

			if (Token == DTEXT("-FrameWait=Event"))
				Policy = EFrameWaitPolicy::EventDriven;
			else if (Token == DTEXT("-FrameWait=Polling"))
				Policy = EFrameWaitPolicy::Polling;
			else
				return false;
		}
		return true;
	}

	uint64 Elapsed(FClock::time_point Start)
	{
		return static_cast<uint64>(std::chrono::duration_cast<std::chrono::nanoseconds>(FClock::now() - Start).count());
	}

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

	struct FWindowInitTag
	{
		static const DCHAR* Name()
		{
			return DTEXT("WindowRHIInit");
		}
	};
}

struct FWindowedServiceState
{
	TSharedPtr<FGenericApplication> Application;
	TSharedPtr<FGenericWindow> Window;
	TSharedPtr<FWindowMessageHandler> Handler;
	std::unique_ptr<FRenderFrameLimiter> Limiter;
	std::shared_ptr<FPlatformEvent> ExitSignal;
	EFrameWaitPolicy Policy = EFrameWaitPolicy::Polling;
	bool UsesEvents() const noexcept
	{
		return Policy == EFrameWaitPolicy::EventDriven;
	}
	FClock::time_point NextFrame{};
	uint32 FrameIntervalsMs = 0;
	bool OwnsRenderer = false, NativeBackend = false, OwnsModule = false;
	IDynamicRHIModule* Module = nullptr;
	FDynamicRHI* RHI = nullptr;
	FSimpleMeshRenderer Mesh;
	FSceneView View;
	FFrameClock Clock;
#if DAYSTAR_ENABLE_STATS
	FFrameStatsCapture Capture;
	FClock::time_point PreviousAdmission{};
#endif
	uint64 MatrixNs = 0;
	FUniformStats FinalUniformStats{};
	std::basic_string<DCHAR> ShaderFile;
	IRHIPresentation* Presentation = nullptr;
	std::atomic<bool> Ready{ false };
	std::atomic<ERHIPresentStatus> Status{ ERHIPresentStatus::Presented };
	uint64 SubmittedFrames = 0, AdmissionWaitNanoseconds = 0;
	std::atomic<uint64> PresentedFrames{ 0 }, ResizeCount{ 0 }, RenderCpuNanoseconds{ 0 }, PresentNanoSeconds{ 0 };
	std::atomic<uint64> DrawCalls{ 0 };

	static void Finalize(void* Context) noexcept
	{
		auto& S = *static_cast<FWindowedServiceState*>(Context);
		S.Mesh.Shutdown();

		if (S.Presentation)
		{
			S.RHI->RHIDestroyPresentation(S.Presentation);
			S.Presentation = nullptr;
		}

		if (S.RHI)
		{
			S.RHI->Shutdown();
			S.Module->DestroyRHI(S.RHI);
			S.RHI = nullptr;
		}
	}
};

FWindowedEngineServices::FWindowedEngineServices(TSharedPtr<FGenericApplication> App, uint32 Interval,
	IDynamicRHIModule* Module, const DCHAR* ShaderFile)
	:State(std::make_unique<FWindowedServiceState>())
{
	if (!ShaderFile || !*ShaderFile)
		throw std::invalid_argument("Shader path is empty");

	State->View.SetCamera({ -250,-250,180 }, {}, { 0,0,1 });
	State->ShaderFile = ShaderFile;
	State->NativeBackend = !App && !Module;
	State->Application = std::move(App);
	State->FrameIntervalsMs = Interval;
	State->Module = Module;
}

FWindowedEngineServices::~FWindowedEngineServices()
{
	if (!StopRenderer())
		std::terminate();

	ShutdownInitialized();

	ReleasePrepared();
}

FWindowRenderStats FWindowedEngineServices::GetRenderStats() const noexcept
{
	return { State->SubmittedFrames,State->PresentedFrames.load(),State->ResizeCount.load(),
	State->AdmissionWaitNanoseconds,State->RenderCpuNanoseconds.load(),State->PresentNanoSeconds.load(),State->DrawCalls.load(),
	State->FinalUniformStats.Creations, State->FinalUniformStats.Updates,State->FinalUniformStats.Bytes,
	State->FinalUniformStats.UpdateNs, State->MatrixNs };
}

bool FWindowedEngineServices::Prepare(const DCHAR* Args)
{
	if (!ParseFrameWait(Args, State->Policy))
	{
		const FLogCategoryBase Log(DTEXT("FrameWait"));
		DS_LOG(Log, ELogVerbosity::Error, DTEXT("Expected one -FrameWait=Event or -FrameWait=Polling"));
		return false;
	}

	auto& Modules = FModuleManager::Get();
	if (!State->Application)
		State->Application = CreatePlatformApplication();

	if (!State->Application)
		return false;

	if (State->NativeBackend)
	{
		const bool AlreadyLoaded = Modules.GetModule(DTEXT("D3D11RHI.dll")) != nullptr;
		EModuleError Error = EModuleError::None;
		IModuleInterface* Loaded = Modules.LoadModule(DTEXT("D3D11RHI.dll"), &Error);

		State->OwnsModule = Loaded && !AlreadyLoaded;
		State->Module = dynamic_cast<IDynamicRHIModule*>(Loaded);

		if (!State->Module)
		{
			const FLogCategoryBase Category(DTEXT("WindowedEngine"));
			DS_LOG(Category, ELogVerbosity::Error, DTEXT("D3D11RHI module unavailable (module error %u)"), static_cast<unsigned>(Error));

			return false;
		}
	}
	return true;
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
	std::shared_ptr<FPlatformEvent> Completion;
	if (State->UsesEvents())
	{
		State->ExitSignal = GetEngineExitEvent();
		Completion = FPlatformProcess::CreateSynchEvent(EEventResetMode::AutoReset);
		if (!Completion || !State->ExitSignal)
			return false;
	}

	State->Limiter = std::make_unique<FRenderFrameLimiter>(2, std::move(Completion));
	State->Ready.store(false);
	State->Status.store(ERHIPresentStatus::Presented);
	if (!StartRenderingThreadWithFinalizer(&FWindowedServiceState::Finalize, State.get()))
	{
		State->Limiter.reset();
		return false;
	}

	State->OwnsRenderer = true;

	try
	{
		if (State->Module)
		{
			auto* S = State.get();
			const FRHIOutputDesc Output{ State->Window->GetOSWindowHandle(),1280,720 };
			if (!FEnqueueCommandHelper<FWindowInitTag>()([S, Output](FRHICommandListImmediate& Commands)
				{
					S->RHI = S->Module->CreateRHI();
					if (!S->RHI)
						throw std::runtime_error("RHI Creation failed");
					S->RHI->Init();
					S->Presentation = S->RHI->RHICreatePresentation(Output);
					if (!S->Presentation)
						throw std::runtime_error("RHI output creation failed");

					Commands.BindBackend(*S->RHI);
					if (!S->Mesh.Initialize(*S->RHI, S->ShaderFile.c_str()))
						throw std::runtime_error("Triangle initialization failed");
					S->Ready.store(true, std::memory_order_release);
				}))
				throw std::runtime_error("RHI init submission failed");

			while (!State->Ready.load(std::memory_order_acquire))
			{
				if (IsRenderingThreadFinished() || IsEngineExitRequested())
					throw std::runtime_error("RHI startup interrupted");

				State->Application->PumpMessages(0.0f);
				if (State->Application->HasFailed())
					throw std::runtime_error("Application pump failed");
				State->Application->WaitForEvents(1);
			}
		}
		State->NextFrame = FClock::now();

		return true;
	}
	catch (...)
	{
		if (!StopRenderer())
			std::terminate();

		throw;
	}
}

void FWindowedEngineServices::Tick()
{
#if DAYSTAR_ENABLE_STATS
	FFrameStatsRow Pending{};
	Pending.EventDriven = State->UsesEvents();
#endif
	for (;;)
	{
#if DAYSTAR_ENABLE_STATS
		const auto PumpStart = FClock::now();
#endif
		State->Application->PumpMessages(0.0f);

#if DAYSTAR_ENABLE_STATS
		Pending.PumpMessagesNs += Elapsed(PumpStart);
#endif
		if (State->Application->HasFailed())
			throw std::runtime_error("Application message wait failed");

		if (RendererFailed())
			throw std::runtime_error("Render thread failed");

		if (IsEngineExitRequested())
			return;

		const auto Now = FClock::now();

		if (State->Handler->Minimized || !State->Handler->Width || !State->Handler->Height || Now < State->NextFrame)
		{
			if (State->Handler->Minimized || !State->Handler->Width || !State->Handler->Height)
				State->Clock.Pause();
			State->Application->WaitForEvents(8);
			continue;
		}

#if DAYSTAR_ENABLE_STATS
		uint32 InFlight = 0;
		const auto Admission = State->Limiter->TryBeginFrame(&InFlight);
		if (InFlight > Pending.FramesInFlight)
			Pending.FramesInFlight = InFlight;
#else
		const auto Admission = State->Limiter->TryBeginFrame();
#endif

		if (Admission == EFrameAdmission::WouldBlock)
		{
			FApplicationWaitResult Wake{};
			const uint64 Begin = FPlatformTime::Nanoseconds();
			if (State->UsesEvents())
			{
				FPlatformEvent* Signals[] = { State->ExitSignal.get(),State->Limiter->GetCompletionEvent() };
				Wake = State->Application->WaitForEventsOrSignals(Signals, 2, 250);
			}
			else
			{
				State->Application->WaitForEvents(1);
			}
			const uint64 End = FPlatformTime::Nanoseconds();
			const uint64 WaitNs = End - Begin;
			if (State->UsesEvents())
			{
				if (Wake.Reason == EApplicationWake::Failed ||
					(Wake.Reason == EApplicationWake::Signal && Wake.Index > 1))
					throw std::runtime_error("Frame event wait failed");

				if (Wake.Reason == EApplicationWake::Timeout)
				{
					const FLogCategoryBase Log(DTEXT("FrameWait"));
					DS_LOG(Log, ELogVerbosity::Warning, DTEXT("250ms frame wait timeout; rechecking fences"));
				}
			}
			State->AdmissionWaitNanoseconds += WaitNs;
#if DAYSTAR_ENABLE_STATS
			const bool RenderWake = Wake.Reason == EApplicationWake::Signal && Wake.Index == 1;
			if (RenderWake)
				++Pending.EventWakeCount;
			if (Wake.Reason == EApplicationWake::Message)
				++Pending.MessageWakeCount;
			if (Wake.Reason == EApplicationWake::Timeout)
				++Pending.TimeoutWakeCount;

			if (!Pending.WakeSample && (RenderWake || !State->UsesEvents()))
			{
				uint64 Frame = 0;
				const uint64 Stamp = State->Limiter->OldestCompletionEvent(Frame);
				if (Frame && Stamp >= Begin && Stamp <= End)
				{
					Pending.FenceFrame = Frame;
					Pending.FenceCompletionNs = Stamp;
					Pending.WakeLatencyNs = End - Stamp;
					Pending.WakeSample = true;
				}
			}
			++Pending.WouldBlockCount;
			++Pending.WaitCallCount;
			Pending.AdmissionWaitNs += WaitNs;
			if (WaitNs > Pending.MaxSingleWaitNs)
				Pending.MaxSingleWaitNs = WaitNs;
#endif
			continue;
		}

		if (Admission != EFrameAdmission::Ready)
			throw std::runtime_error("Frame admission failed");

		const auto Time = State->Clock.Advance(Now);
#if DAYSTAR_ENABLE_STATS
		auto& Game = CurrentFrameStats();
		Game = Pending;
		Game.FrameNumber = Time.FrameNumber;
		Game.Resumed = Time.FrameNumber > 1 && Time.DeltaSeconds == 0;
		if (Time.FrameNumber > 1 && !Game.Resumed)
			Game.FrameIntervalNs = static_cast<uint64>(std::chrono::duration_cast<std::chrono::nanoseconds>(
				Now - State->PreviousAdmission).count());
		State->PreviousAdmission = Now;
#endif

		const auto Start = FClock::now();
		const auto Frame = [&] {
			DS_PROFILE_SCOPE(Matrix);
			return State->View.Build(State->Handler->Width, State->Handler->Height, Time);
			}();
		State->MatrixNs += Elapsed(Start);

		auto* S = State.get();

		if (!FEnqueueCommandHelper<FWindowFrameTag>()([S, Frame, Number = Time.FrameNumber](FRHICommandListImmediate& Commands)
			{
				if (!S->Presentation)
					return;

				(void)Number;
#if DAYSTAR_ENABLE_STATS
				auto& Render = CurrentFrameStats();
				Render = {};
				Render.FrameNumber = Number;
#endif
				const auto Begin = FClock::now();
				auto Result = S->Presentation->BeginFrame(Frame.Output);
				const bool Resized = Result.Resized;
				if (Result.Status == ERHIPresentStatus::Ready)
				{
					S->Mesh.Draw(Commands, Frame);
					S->DrawCalls.fetch_add(1, std::memory_order_relaxed);
					Result = S->Presentation->Present(Frame.Output.VSync);

					if (Result.Status == ERHIPresentStatus::Ready)
						throw std::logic_error("Present returned invalid Ready status");
				}
				Result.Resized = Resized;
				const uint64 TotalNs = Elapsed(Begin);
#if DAYSTAR_ENABLE_STATS
				Render.PresentNs = Result.PresentNanoseconds;
				Render.WorkNs = TotalNs > Render.PresentNs ? TotalNs - Render.PresentNs : 0;
				Render.Resized = Resized;
				Render.Presented = Result.Status == ERHIPresentStatus::Presented;
				S->Capture.Render.Publish(Render);
#endif
				S->RenderCpuNanoseconds.fetch_add(TotalNs, std::memory_order_relaxed);
				S->PresentNanoSeconds.fetch_add(Result.PresentNanoseconds, std::memory_order_relaxed);
				if (Result.Resized)
					S->ResizeCount.fetch_add(1, std::memory_order_relaxed);
				if (Result.Status == ERHIPresentStatus::Presented)
					S->PresentedFrames.fetch_add(1, std::memory_order_relaxed);
				S->Status.store(Result.Status, std::memory_order_release);
				if (Result.Status == ERHIPresentStatus::Fatal)
					throw std::runtime_error("RHI frame failed");
			}) || !State->Limiter->EndFrame(Time.FrameNumber))
			throw std::runtime_error("Window frame submission failed");

		++State->SubmittedFrames;
#if DAYSTAR_ENABLE_STATS
		Game.WorkNs = Elapsed(Start);
		State->Capture.Game.Publish(Game);
#endif
		const uint32 Delay = State->Status.load(std::memory_order_acquire) == ERHIPresentStatus::Occluded ? 100 : State->FrameIntervalsMs;
		State->NextFrame = FClock::now() + std::chrono::milliseconds(Delay);
		return;
	}
}

bool FWindowedEngineServices::StopRenderer() noexcept
{
	if (!State->OwnsRenderer)
		return true;
	FRenderCommandQueue::Get().RequestStop();

	while (!IsRenderingThreadFinished())
	{
		try
		{
			if (State->Application)
				State->Application->PumpMessages(0.0f);
		}
		catch (...) {}
		try
		{
			if (State->Application)
				State->Application->WaitForEvents(1);
		}
		catch (...) {}

		std::this_thread::yield();
	}
	if (!StopRenderingThread())
		return false;

	State->FinalUniformStats = State->Mesh.GetStats();
	State->OwnsRenderer = false;
	State->Limiter.reset();

	try
	{
		const auto Stats = GetRenderStats();

#if DAYSTAR_ENABLE_STATS
		if (State->NativeBackend && State->Capture.Game.Num())
		{
			uint64 MatchedBytes = 0;
			const uint32 Pairs = State->Capture.VisitPairs([&](const auto&, const auto& Row)
				{
					MatchedBytes += Row.UploadBytes;
				});

			const FLogCategoryBase ProfileLog(DTEXT("Stats"));
			const bool Complete = Pairs == Stats.SubmittedFrames && !!State->Capture.Render.Lost()
				&& !State->Capture.Game.Lost() && Pairs == State->Capture.Render.Num();
			DS_LOG(ProfileLog, ELogVerbosity::Log,
				DTEXT("M12.1-B %s: pairs=%u captureUploadBytes=%llu complete=%u"),
				State->UsesEvents() ? DTEXT("Event") : DTEXT("Polling"), Pairs, static_cast<unsigned long long>(MatchedBytes), static_cast<unsigned>(Complete));
			if (Complete && MatchedBytes != Stats.UniformBufferUploadBytes)
			{
				DS_LOG(ProfileLog, ELogVerbosity::Warning, DTEXT("Frame and uniform upload counters disagree"));
			}
		}

		if (State->NativeBackend && State->Capture.Game.Num() && !State->Capture.WriteCsv("Saved/Profiling"))
		{
			const FLogCategoryBase ProfileLog(DTEXT("Stats"));
			DS_LOG(ProfileLog, ELogVerbosity::Warning, DTEXT("Could not write frame statistics"));
		}
#endif
		const FLogCategoryBase Category(DTEXT("WindowedEngine"));
		DS_LOG(Category, ELogVerbosity::Log,
			DTEXT("Render stats: submitted=%llu presented=%llu resize=%llu admissionWaitNs=%llu renderCpuNs=%llu presentCallNs=%llu draws=%llu"),
			static_cast<unsigned long long>(Stats.SubmittedFrames), static_cast<unsigned long long>(Stats.PresentedFrames),
			static_cast<unsigned long long>(Stats.ResizeCount), static_cast<unsigned long long>(Stats.AdmissionWaitNanoseconds),
			static_cast<unsigned long long>(Stats.RenderCpuNanoseconds), static_cast<unsigned long long>(Stats.PresentNanoseconds),
			static_cast<unsigned long long>(Stats.DrawCalls));

		const FLogCategoryBase TransformLog(DTEXT("Transforms"));
		DS_LOG(TransformLog, ELogVerbosity::Log,
			DTEXT("UniformCreates=%llu UniformUpdates=%llu uploadBytes=%llu updateNs=%llu matrixNs=%llu"),
			static_cast<unsigned long long>(Stats.UniformBufferCreations),
			static_cast<unsigned long long>(Stats.UniformBufferUpdates),
			static_cast<unsigned long long>(Stats.UniformBufferUploadBytes),
			static_cast<unsigned long long>(Stats.UniformBufferUpdateNanoseconds),
			static_cast<unsigned long long>(Stats.MatrixCalculationNanoseconds));
	}
	catch (...) {}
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
	State->ExitSignal.reset();
	State->Application.Reset();
	if (State->OwnsModule)
	{
		try
		{
			if (!FModuleManager::Get().UnloadModule(DTEXT("D3D11RHI.dll")))
				std::terminate();
		}
		catch (...)
		{
			std::terminate();
		}
		State->OwnsModule = false;
		State->Module = nullptr;
	}
}