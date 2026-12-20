#include "WindowedEngineServices.h"
#include "RenderCommandFence.h"
#include "CoreGlobals.h"
#include "../TestSupport/FakeTriangleRHI.h"
#include <functional>
#include <iostream>
#include <algorithm>
#include <thread>

#define REQUIRE(X) do { if (!(X)) throw std::runtime_error(#X); } while (false)
#include "../TestSupport/FakeWindowHarness.h"
void ResourceFailure(uint32 Stage)
{
    FFakeModule Module; Module.State.FailResourceAt = Stage;
    auto App = MakeShared<FFakeApplication>(Module.State).ToSharedPtr();
    FWindowedEngineServices Services(App, 0, &Module); FEngineLoop Loop(Services);
    REQUIRE(Loop.PreInit(DTEXT("")) == 0);
    REQUIRE(Loop.Init() == static_cast<int32>(EEngineLoopError::RendererStartFailed));
    const auto& S = Module.State;
    REQUIRE(S.ResourceAttempts == Stage && S.LiveResources == 0 && S.LiveOutputs == 0);
    REQUIRE(S.Destroyed && S.CorrectThread && S.CorrectOrder && S.Shutdowns == 1);
    REQUIRE(App->Window->CorrectOrder);
}
void ReuseAndRouting()
{
    FFakeModule Module; auto App = MakeShared<FFakeApplication>(Module.State).ToSharedPtr();
    FWindowedEngineServices Services(App, 0, &Module); FEngineLoop Loop(Services);
    REQUIRE(Loop.PreInit(DTEXT("")) == 0 && Loop.Init() == 0);
    auto& S = Module.State;
    for (uint32 I = 0; I < 128; ++I) REQUIRE(Loop.Tick());
    FlushFakeRenderer();
    REQUIRE(S.Draws == 128 && S.ResourceAttempts == 6 && S.LiveResources == 6);
    REQUIRE(S.BufferCreations == 1 && S.ShaderCreations == 2 && S.PipelineCreations == 1);
    const std::vector<std::string> FirstFrame = { "begin","viewport","pipeline","vertices","indices","draw","present" };
    REQUIRE(S.Events.size() >= FirstFrame.size() && std::equal(FirstFrame.begin(), FirstFrame.end(), S.Events.begin()));
    auto Handler = App->GetMessageHandler();
    Handler->OnWindowResized(600, 400, false); Handler->OnWindowResized(1000, 800, false);
    REQUIRE(Loop.Tick()); FlushFakeRenderer();
    REQUIRE(S.ViewWidth == 1000 && S.ViewHeight == 800 && S.Resizes == 1);
    REQUIRE(Loop.Tick()); FlushFakeRenderer();
    REQUIRE(S.Resizes == 1 && S.ResourceAttempts == 6);
    Handler->OnWindowResized(0, 0, true);
    bool Waited = false;
    App->OnWait = [&] { Waited = true; Handler->OnWindowResized(1000, 800, false); };
    REQUIRE(Loop.Tick()); FlushFakeRenderer();
    REQUIRE(Waited && S.Draws == 131 && S.ResourceAttempts == 6);
    REQUIRE(Services.GetRenderStats().DrawCalls == 131);
    REQUIRE(Loop.Exit());
    REQUIRE(Services.GetRenderStats().UniformBufferCreations == 1);
    REQUIRE(S.LiveResources == 0 && S.CorrectOrder && S.CorrectThread && App->Window->CorrectOrder);
    auto Find = [&](const char* Event) { return std::find(S.Events.begin(), S.Events.end(), Event); };
    REQUIRE(Find("unbind") < Find("pipeline.destroy"));
    REQUIRE(Find("pipeline.destroy") < Find("shader.destroy"));
    REQUIRE(Find("shader.destroy") < Find("output.destroy"));
    REQUIRE(Find("output.destroy") < Find("device.shutdown"));
}
void NonDrawableStatus(ERHIPresentStatus Status)
{
    FFakeModule Module; auto App = MakeShared<FFakeApplication>(Module.State).ToSharedPtr();
    FWindowedEngineServices Services(App, 0, &Module); FEngineLoop Loop(Services);
    REQUIRE(Loop.PreInit(DTEXT("")) == 0 && Loop.Init() == 0);
    Module.State.BeginStatus = Status;
    REQUIRE(Loop.Tick()); FlushFakeRenderer();
    REQUIRE(Module.State.Draws == 0 && Module.State.Frames == 0);
    Module.State.BeginStatus = ERHIPresentStatus::Ready;
    REQUIRE(Loop.Tick()); FlushFakeRenderer();
    REQUIRE(Module.State.Draws == 1 && Module.State.Frames == 1);
    REQUIRE(Loop.Exit());
}
void DrawFailure()
{
    FFakeModule Module; Module.State.ThrowDraw = true;
    auto App = MakeShared<FFakeApplication>(Module.State).ToSharedPtr();
    FWindowedEngineServices Services(App, 0, &Module); FEngineLoop Loop(Services);
    REQUIRE(Loop.PreInit(DTEXT("")) == 0 && Loop.Init() == 0);
    Loop.Tick(); REQUIRE(Loop.Exit());
    REQUIRE(Loop.GetLastError() == EEngineLoopError::RendererFailed);
    REQUIRE(Module.State.LiveResources == 0 && Module.State.CorrectOrder && Module.State.CorrectThread);
    REQUIRE(App->Window->CorrectOrder);
}
void MissingBackend()
{
    FRHICommandListImmediate Commands;
    bool Rejected = false;
    try { Commands.DrawPimitive(ERHIPrimitiveType::TriangleList, 0, 1, 1); }
    catch (const std::logic_error&) { Rejected = true; }
    REQUIRE(Rejected);
}
int main()
{
    try
    {
        MissingBackend();
        for (uint32 Stage = 1; Stage <= 6; ++Stage) ResourceFailure(Stage);
        ReuseAndRouting(); NonDrawableStatus(ERHIPresentStatus::Occluded);
        NonDrawableStatus(ERHIPresentStatus::Suspended); DrawFailure();
        std::cout << "Triangle lifecycle tests passed\n"; return 0;
    }
    catch (const std::exception& E) { std::cerr << E.what() << '\n'; return 1; }
}
