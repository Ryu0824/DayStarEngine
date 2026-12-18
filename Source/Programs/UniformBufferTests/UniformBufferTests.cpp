#include "../TestSupport/FakeWindowHarness.h"
#include "SimpleMeshRenderer.h"
#include <iostream>
#include "Stats/Stats.h"
#define REQUIRE(X) do { if (!(X)) throw std::runtime_error(#X); } while(false)
struct FTag { static const DCHAR* Name() { return DTEXT("UniformContract"); } };
void SnapshotAndReuse()
{
    FTestState State;
    FTriangleView View;
    auto Packet = View.Build(800, 600, {});
    std::promise<void> Release;
    auto Gate = Release.get_future().share();
    REQUIRE(StartRenderingThread());
    const bool Accepted = FEnqueueCommandHelper<FTag>()([Packet, Gate, &State](FRHICommandListImmediate& Cmd)
        {
            Gate.wait();
            FFakeDynamicRHI RHI(State);
            RHI.Init(); Cmd.BindBackend(RHI);
            FFakePresentation Output(State);
            FSimpleMeshRenderer Renderer;
            Renderer.Initialize(RHI, DTEXT("fake"));
            {
                TRHIResourceRef<FRHIUniformBuffer> Temp(RHI.RHICreateUniformBuffer(64));
                TRHIResourceRef<FRHIUniformBuffer> Buffer(std::move(Temp));
                REQUIRE(!Temp && Buffer.Get()->GetRefCount() == 1);
                REQUIRE(!Cmd.UpdateUniformBuffer(Buffer.Get(), &Packet.Transform, 16));
                REQUIRE(!Cmd.UpdateUniformBuffer(Buffer.Get(), nullptr, 64));
            }
            for (int I = 0;I < 2;++I)
            {
                REQUIRE(Output.BeginFrame(Packet.Output).Status == ERHIPresentStatus::Ready);
                CurrentFrameStats() = {};
                Renderer.Draw(Cmd, Packet);
#if DAYSTAR_ENABLE_STATS
                REQUIRE(CurrentFrameStats().UploadBytes == (I == 0 ? 64u : 0u));
                REQUIRE(CurrentFrameStats().IndexedDrawCalls == 1);
#endif
                Output.Present(true);
            }
            Renderer.Shutdown();
        });
    Packet.Transform.WorldViewProjection.M[3][3] = 999;
    Release.set_value();
    REQUIRE(StopRenderingThread());
    REQUIRE(Accepted && !HasRenderingThreadFailed());
    REQUIRE(State.Matrix[15] == 200 && State.Uploads == 1 && State.Draws == 2);
    REQUIRE(State.LiveResources == 0 && State.CorrectThread);
}
void UpdateFailure()
{
    FFakeModule Module; Module.State.FailUpload = true;
    auto App = MakeShared<FFakeApplication>(Module.State).ToSharedPtr();
    FWindowedEngineServices Services(App, 0, &Module); FEngineLoop Loop(Services);
    REQUIRE(Loop.PreInit(DTEXT("")) == 0 && Loop.Init() == 0);
    Loop.Tick(); REQUIRE(Loop.Exit());
    REQUIRE(Loop.GetLastError() == EEngineLoopError::RendererFailed);
    REQUIRE(!Module.State.Draws && !Module.State.Frames && !Module.State.LiveResources);
    REQUIRE(Module.State.CorrectOrder && App->Window->CorrectOrder);
}
int main()
{
    try
    {
        REQUIRE(!FRHIUniformBuffer::ValidSize(0) && !FRHIUniformBuffer::ValidSize(17));
        REQUIRE(FRHIUniformBuffer::ValidSize(65536) && !FRHIUniformBuffer::ValidSize(65552));
        SnapshotAndReuse(); UpdateFailure(); return 0;
    }
    catch (const std::exception& E) { std::cerr << E.what(); return 1; }
}
