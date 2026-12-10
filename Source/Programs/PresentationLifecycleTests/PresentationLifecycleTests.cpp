#include "WindowedEngineServices.h"
#include "RenderingThread.h"
#include "RenderCommandFence.h"
#include "CoreGlobals.h"
#include <atomic>
#include <future>
#include <thread>
#include <functional>
#include <iostream>
#include <stdexcept>

#define REQUIRE(X) do { if (!(X)) throw std::runtime_error(#X); } while (false)
struct FTestState
{
    bool FailDevice = false, FailOutput = false, FatalFrame = false, ThrowFrame = false;
    bool CorrectThread = true, Destroyed = false, OutputDestroyed = false;
    uint32 Width = 1280, Height = 720, Frames = 0, Resizes = 0;
    uint32 Shutdowns = 0;
    std::atomic<bool> Finalizing{ false };
    std::shared_future<void> FinalizerGate;
};
class FFakePresentation final : public IRHIPresentation
{
    FTestState& State;
    void CheckThread() { State.CorrectThread = State.CorrectThread && IsInRenderingThread(); }
public:
    explicit FFakePresentation(FTestState& S) :State(S) { CheckThread(); }
    bool InitializeDevice() override { CheckThread(); return !State.FailDevice; }
    bool CreateOutput(const FRHIOutputDesc&) override { CheckThread(); return !State.FailOutput; }
    FRHIPresentResult RenderFrame(const FRHIPresentFrame& Frame) override
    {
        CheckThread();
        if (State.ThrowFrame) throw std::runtime_error("Injected render exception");
        ++State.Frames;
        const bool Changed = State.Width != Frame.Width || State.Height != Frame.Height;
        State.Resizes += Changed ? 1 : 0; State.Width = Frame.Width; State.Height = Frame.Height;
        return { State.FatalFrame ? ERHIPresentStatus::Fatal : ERHIPresentStatus::Presented,7,Changed };
    }
    void DestroyOutput() noexcept override { CheckThread(); State.OutputDestroyed = true; }
    void ShutdownDevice() noexcept override
    {
        CheckThread(); ++State.Shutdowns;
        State.Finalizing.store(true);
        if (State.FinalizerGate.valid()) State.FinalizerGate.wait();
        DestroyOutput();
    }
};
class FFakeModule final : public IRHIPresentationModule
{
public:
    FTestState State;
    IRHIPresentation* CreatePresentation() override { return new FFakePresentation(State); }
    void DestroyPresentation(IRHIPresentation* P) noexcept override
    {
        State.CorrectThread = State.CorrectThread && IsInRenderingThread(); delete P; State.Destroyed = true;
    }
};
struct FFakeWindow final : FGenericWindow
{
    FTestState& State;
    bool Destroyed = false, CorrectOrder = false;
    explicit FFakeWindow(FTestState& S) :State(S) {}
    void Show() override {}
    void Hide() override {}
    void* GetOSWindowHandle() const override { return nullptr; }
    void Destroy() override { Destroyed = true; CorrectOrder = State.Destroyed && !IsInRenderingThread(); }
};
struct FFakeApplication final : FGenericApplication
{
    TSharedPtr<FFakeWindow> Window;
    std::function<void()> OnWait;
    int Pumps = 0;
    explicit FFakeApplication(FTestState& S) :Window(MakeShared<FFakeWindow>(S)) {}
    TSharedPtr<FGenericWindow> MakeWindow(const FGenericWindowDefinition&) override { return Window; }
    void PumpMessages(float) override { ++Pumps; }
    void WaitForEvents(uint32) override { if (OnWait) OnWait(); std::this_thread::yield(); }
};
void FlushFakeRenderer()
{
    FRenderCommandFence Fence;
    REQUIRE(Fence.BeginFence()); REQUIRE(Fence.Wait() == ERenderFenceWaitResult::Completed);
}
void InitializationFailure(bool Output)
{
    FFakeModule Module; Module.State.FailOutput = Output; Module.State.FailDevice = !Output;
    auto App = MakeShared<FFakeApplication>(Module.State).ToSharedPtr();
    FWindowedEngineServices Service(App, 0, &Module); FEngineLoop Loop(Service);
    REQUIRE(Loop.PreInit(DTEXT("")) == 0);
    REQUIRE(Loop.Init() == static_cast<int32>(EEngineLoopError::RendererStartFailed));
    REQUIRE(Module.State.Destroyed && Module.State.CorrectThread && Module.State.Shutdowns == 1);
    REQUIRE(App->Window->Destroyed && App->Window->CorrectOrder);
}
void FramesAndResize()
{
    FFakeModule Module; auto App = MakeShared<FFakeApplication>(Module.State).ToSharedPtr();
    FWindowedEngineServices Service(App, 0, &Module); FEngineLoop Loop(Service);
    REQUIRE(Loop.PreInit(DTEXT("")) == 0 && Loop.Init() == 0);
    REQUIRE(Loop.Tick()); FlushFakeRenderer();
    auto Handler = App->GetMessageHandler();
    Handler->OnWindowResized(800, 600, false); Handler->OnWindowResized(900, 700, false);
    REQUIRE(Loop.Tick()); FlushFakeRenderer();
    REQUIRE(Loop.Tick()); FlushFakeRenderer(); // Identical dimensions are not another resize.
    REQUIRE(Module.State.Width == 900 && Module.State.Resizes == 1);
    const auto Before = Module.State.Frames;
    Handler->OnWindowResized(0, 0, true);
    bool Waited = false;
    App->OnWait = [&] { Waited = true; Handler->OnWindowResized(900, 700, false); };
    REQUIRE(Loop.Tick()); FlushFakeRenderer();
    REQUIRE(Waited && Module.State.Frames == Before + 1);
    const auto Stats = Service.GetRenderStats();
    REQUIRE(Stats.SubmittedFrames == 4 && Stats.PresentedFrames == 4 && Stats.ResizeCount == 1);
    REQUIRE(Stats.PresentNanoseconds == 28);
    REQUIRE(Loop.Exit());
    REQUIRE(Module.State.CorrectThread && App->Window->CorrectOrder && Module.State.Shutdowns == 1);
}
void FrameFailure(bool Throw)
{
    FFakeModule Module; Module.State.ThrowFrame = Throw; Module.State.FatalFrame = !Throw;
    auto App = MakeShared<FFakeApplication>(Module.State).ToSharedPtr();
    FWindowedEngineServices Service(App, 0, &Module); FEngineLoop Loop(Service);
    REQUIRE(Loop.PreInit(DTEXT("")) == 0 && Loop.Init() == 0);
    Loop.Tick(); // The worker may fail before EndFrame; either path must clean up.
    REQUIRE(Loop.Exit());
    REQUIRE(Loop.GetLastError() == EEngineLoopError::RendererFailed);
    REQUIRE(Module.State.Destroyed && Module.State.CorrectThread && Module.State.Shutdowns == 1);
    REQUIRE(App->Window->CorrectOrder);
}
void PumpDuringFinalization()
{
    FFakeModule Module;
    std::promise<void> Gate; Module.State.FinalizerGate = Gate.get_future().share();
    auto App = MakeShared<FFakeApplication>(Module.State).ToSharedPtr();
    FWindowedEngineServices Service(App, 0, &Module); FEngineLoop Loop(Service);
    struct FRelease {
        std::promise<void>& Gate; bool Released = false;
        void Release() { if (!Released) { Gate.set_value(); Released = true; } }
        ~FRelease() { Release(); }
    } Release{ Gate };
    REQUIRE(Loop.PreInit(DTEXT("")) == 0 && Loop.Init() == 0);
    const auto Before = App->Pumps;
    App->OnWait = [&] { if (Module.State.Finalizing.load()) Release.Release(); };
    REQUIRE(Loop.Exit()); // A join before pumping would deadlock (CTest timeout).
    REQUIRE(Release.Released && App->Pumps > Before && App->Window->CorrectOrder);
}
int main()
{
    try
    {
        InitializationFailure(false); InitializationFailure(true); FramesAndResize();
        FrameFailure(false); FrameFailure(true); PumpDuringFinalization();
        std::cout << "Presentation lifecycle tests passed\n"; return 0;
    }
    catch (const std::exception& E) { std::cerr << E.what() << '\n'; return 1; }
}
