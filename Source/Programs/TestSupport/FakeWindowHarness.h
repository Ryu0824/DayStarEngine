#pragma once
#include "WindowedEngineServices.h"
#include "RenderCommandFence.h"
#include "FakeTriangleRHI.h"
#include <functional>
#include <thread>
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
    std::function<FApplicationWaitResult(FPlatformEvent* const*, uint32, uint32)> OnSignals;
    FApplicationWaitResult WaitForEventsOrSignals(FPlatformEvent* const* Signals, uint32 Count, uint32 Timeout) override
    {
        return OnSignals ? OnSignals(Signals, Count, Timeout) : FApplicationWaitResult{};
    }
    int Pumps = 0;
    explicit FFakeApplication(FTestState& S) :Window(MakeShared<FFakeWindow>(S)) {}
    TSharedPtr<FGenericWindow> MakeWindow(const FGenericWindowDefinition&) override { return Window; }
    void PumpMessages(float) override { ++Pumps; }
    void WaitForEvents(uint32) override { if (OnWait) OnWait(); std::this_thread::yield(); }
};
inline void FlushFakeRenderer()
{
    FRenderCommandFence Fence;
    if (!Fence.BeginFence() || Fence.Wait() != ERenderFenceWaitResult::Completed) throw std::runtime_error("Fence failure");
}

