#pragma once
#include "DynamicRHI.h"
#include <cstring>
#include "RenderingThread.h"
#include <atomic>
#include <future>
#include <stdexcept>
#include <string>
#include <vector>
#include <utility>

// Headless contract double. No graphics API and no files are required.
struct FTestState
{
    FRHIIndexBufferDesc BoundIndices{};
    bool FailUpload = false, BoundUniform = false;
    uint32 Uploads = 0;
    float Matrix[16]{};
    bool FailDevice = false, FailOutput = false, FatalFrame = false, ThrowFrame = false, ThrowDraw = false;
    bool CorrectThread = true, CorrectOrder = true, Destroyed = false, OutputDestroyed = false, FrameOpen = false;
    bool PipelineBound = false, VertexBound = false, ShutdownDone = false;
    uint32 Width = 1280, Height = 720, Frames = 0, Resizes = 0, Shutdowns = 0, Draws = 0;
    uint32 ViewWidth = 0, ViewHeight = 0, LiveResources = 0, LiveOutputs = 0, ResourceAttempts = 0;
    uint32 ShaderCreations = 0, BufferCreations = 0, PipelineCreations = 0, FailResourceAt = 0;
    ERHIPresentStatus BeginStatus = ERHIPresentStatus::Ready;
    std::atomic<bool> Finalizing{ false };
    std::shared_future<void> FinalizerGate;
    std::vector<std::string> Events;
    void CheckThread() { CorrectThread = CorrectThread && IsInRenderingThread(); }
    bool CanCreate() { CheckThread(); return ++ResourceAttempts != FailResourceAt; }
};
template<class T> class TFakeResource final : public T
{
    FTestState& State;
    const char* Kind;
public:
    template<class... Args> TFakeResource(FTestState& S, const char* K, Args&&... In)
        :T(std::forward<Args>(In)...), State(S), Kind(K) {
        State.CheckThread(); ++State.LiveResources;
    }
    ~TFakeResource() override { State.CheckThread(); --State.LiveResources; State.Events.emplace_back(Kind); }
};
class FFakePresentation final : public IRHIPresentation
{
    FTestState& State;
public:
    explicit FFakePresentation(FTestState& S) :State(S) { State.CheckThread(); ++State.LiveOutputs; }
    ~FFakePresentation() override { DestroyOutput(); --State.LiveOutputs; }
    FRHIPresentResult BeginFrame(const FRHIPresentFrame& Frame) override
    {
        State.CheckThread();
        if (State.ThrowFrame) throw std::runtime_error("Injected begin-frame failure");
        if (State.FrameOpen) throw std::logic_error("Frame already open");
        if (!Frame.Width || !Frame.Height) return { ERHIPresentStatus::Suspended,0,false };
        if (State.BeginStatus != ERHIPresentStatus::Ready) return { State.BeginStatus,0,false };
        const bool Changed = State.Width != Frame.Width || State.Height != Frame.Height;
        State.Resizes += Changed ? 1 : 0; State.Width = Frame.Width; State.Height = Frame.Height;
        State.FrameOpen = true; State.Events.emplace_back("begin");
        return { ERHIPresentStatus::Ready,0,Changed };
    }
    FRHIPresentResult Present(bool) override
    {
        State.CheckThread();
        if (!State.FrameOpen) throw std::logic_error("Present without BeginFrame");
        State.FrameOpen = false; ++State.Frames; State.Events.emplace_back("present");
        return { State.FatalFrame ? ERHIPresentStatus::Fatal : ERHIPresentStatus::Presented,7,false };
    }
    void DestroyOutput() noexcept override
    {
        State.CheckThread();
        if (!State.OutputDestroyed) State.Events.emplace_back("output.destroy");
        State.OutputDestroyed = true; State.FrameOpen = false;
    }
};
class FFakeDynamicRHI final : public FDynamicRHI
{
    FTestState& State;
public:
    explicit FFakeDynamicRHI(FTestState& S) :State(S) { State.CheckThread(); }
    void Init() override
    {
        State.CheckThread(); if (State.FailDevice) throw std::runtime_error("Injected device failure");
    }
    void Shutdown() noexcept override
    {
        State.CheckThread();
        if (State.ShutdownDone) return;
        State.ShutdownDone = true; ++State.Shutdowns;
        State.CorrectOrder = State.CorrectOrder && State.LiveResources == 0 && State.LiveOutputs == 0;
        State.Finalizing.store(true);
        if (State.FinalizerGate.valid()) State.FinalizerGate.wait();
        State.Events.emplace_back("device.shutdown");
    }
    IRHIPresentation* RHICreatePresentation(const FRHIOutputDesc&) override
    {
        State.CheckThread(); return State.FailOutput ? nullptr : new FFakePresentation(State);
    }
    void RHIDestroyPresentation(IRHIPresentation* Output) noexcept override { State.CheckThread(); delete Output; }
    FRHIVertexBuffer* RHICreateVertexBuffer(uint32 Size, uint32 Usage, const void* Data) override
    {
        if (!State.CanCreate()) return nullptr;
        if (!Size || Usage || !Data) throw std::invalid_argument("Bad vertex data");
        ++State.BufferCreations;
        return new TFakeResource<FRHIVertexBuffer>(State, "buffer.destroy", Size, Usage);
    }
    FRHIShader* RHICreateShader(ERHIShaderStage Stage, const DCHAR* File, const char* Entry) override
    {
        if (!State.CanCreate()) return nullptr;
        if (!File || !Entry) throw std::invalid_argument("Bad shader input");
        ++State.ShaderCreations;
        return new TFakeResource<FRHIShader>(State, "shader.destroy", Stage);
    }
    FRHIGraphicsPipeline* RHICreateGraphicsPipeline(const FRHIGraphicsPipelineDesc& Desc) override
    {
        if (!State.CanCreate()) return nullptr;
        if (!Desc.VertexShader || !Desc.PixelShader || Desc.ElementCount != 2 || Desc.VertexStride != 28 ||
            Desc.Elements[0].Offset != 0 || Desc.Elements[1].Offset != 12)
            throw std::invalid_argument("Bad triangle vertex layout");
        if (!Desc.DepthStencil.DepthEnable || !Desc.DepthStencil.DepthWriteEnable ||
            Desc.DepthStencil.DepthCompare != ERHICompareFunction::Less)
            throw std::logic_error("Invalid cube depth policy");
        ++State.PipelineCreations;
        return new TFakeResource<FRHIGraphicsPipeline>(State, "pipeline.destroy", Desc);
    }
    FRHIUniformBuffer* RHICreateUniformBuffer(uint32 Size) override
    {
        if (!State.CanCreate() || !FRHIUniformBuffer::ValidSize(Size)) return nullptr;
        return new TFakeResource<FRHIUniformBuffer>(State, "uniform.destroy", Size);
    }
    bool RHIUpdateUniformBuffer(FRHIUniformBuffer* B, const void* Data, uint32 Size) override
    {
        State.CheckThread();
        if (State.FailUpload || !B || Size != sizeof(State.Matrix) || Size != B->GetSize()) return false;
        std::memcpy(State.Matrix, Data, Size);
        ++State.Uploads;
        return true;
    }
    void RHISetUniformBuffer(ERHIShaderStage Stage, uint32 Slot, FRHIUniformBuffer* B) override
    {
        State.CheckThread();
        State.BoundUniform = Stage == ERHIShaderStage::Vertex && Slot == 0 && B && State.Uploads;
    }
    void RHISetGraphicsPipeline(FRHIGraphicsPipeline* Pipeline) override
    {
        State.CheckThread(); if (!Pipeline) throw std::invalid_argument("Missing pipeline");
        State.BoundIndices = {};
        State.BoundUniform = false; State.PipelineBound = true; State.VertexBound = false; State.Events.emplace_back("pipeline");
    }
    void RHISetViewPort(float X, float Y, float Z, float MaxX, float MaxY, float MaxZ) override
    {
        State.CheckThread();
        if (X != 0 || Y != 0 || Z != 0 || MaxZ != 1) throw std::invalid_argument("Bad triangle viewport");
        State.ViewWidth = static_cast<uint32>(MaxX); State.ViewHeight = static_cast<uint32>(MaxY);
        State.Events.emplace_back("viewport");
    }
    void RHISetVertexBuffer(FRHIVertexBuffer* Buffer, uint32 Stream, uint32 Offset) override
    {
        State.CheckThread();
        if (!State.PipelineBound || !Buffer || Buffer->GetSize() != 24 * 28 || Stream || Offset)
            throw std::invalid_argument("Bad triangle binding");
        State.VertexBound = true; State.Events.emplace_back("vertices");
    }
    FRHIIndexBuffer* RHICreateIndexBuffer(FRHIIndexBufferDesc Desc, const void* Data, uint32 Bytes) override
    {
        if (!State.CanCreate()) return nullptr;
        if (!Data || !Desc.Valid(Bytes)) throw std::invalid_argument("Bad indices");
        return new TFakeResource<FRHIIndexBuffer>(State, "index.destroy", Desc);
    }
    void RHISetIndexBuffer(FRHIIndexBuffer* Buffer) override
    {
        State.CheckThread();
        if (!Buffer || !State.PipelineBound) throw std::logic_error("Bad index binding");
        State.BoundIndices = {Buffer->GetIndexCount(), Buffer->GetFormat()};
        State.Events.emplace_back("indices");
    }
    void RHIDrawIndexedPrimitive(uint32 Count, uint32 First, int32 Base) override
    {
        State.CheckThread();
        if (State.ThrowDraw) throw std::runtime_error("Injected draw failure");
        if (!State.BoundIndices.Contains(First, Count)) throw std::out_of_range("Invalid index range");
        if (!State.FrameOpen || !State.PipelineBound || !State.VertexBound || !State.BoundUniform ||
            Count != 36 || First || Base) throw std::logic_error("Invalid cube draw");
        ++State.Draws;
        State.Events.emplace_back("draw");
    }
    void RHIDrawPrimitive(ERHIPrimitiveType Primitive, uint32 Base, uint32 Count, uint32 Instances) override
    {
        State.CheckThread();
        if (State.ThrowDraw) throw std::runtime_error("Injected draw failure");
        if (!State.BoundUniform || !State.FrameOpen || !State.PipelineBound || !State.VertexBound ||
            Primitive != ERHIPrimitiveType::TriangleList || Base || Count != 1 || Instances != 1)
            throw std::logic_error("Invalid triangle draw");
        ++State.Draws; State.Events.emplace_back("draw");
    }
    void RHIClearBindings() noexcept override
    {
        State.CheckThread(); State.PipelineBound = State.VertexBound = false; State.BoundIndices = {};
        State.Events.emplace_back("unbind");
    }
};
class FFakeModule final : public IDynamicRHIModule
{
public:
    FTestState State;
    FDynamicRHI* CreateRHI() override { return new FFakeDynamicRHI(State); }
    void DestroyRHI(FDynamicRHI* RHI) noexcept override
    {
        State.CheckThread(); delete RHI; State.Destroyed = true; State.Events.emplace_back("device.destroy");
    }
};
