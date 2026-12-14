#pragma once
#include "EngineLoop.h"
#include "GenericPlatform/GenericApplication.h"
#include <memory>
#include "DynamicRHI.h"

struct FWindowRenderStats
{
	uint64 SubmittedFrames = 0, PresentedFrames = 0, ResizeCount = 0;
	uint64 AdmissionWaitNanoseconds = 0, RenderCpuNanoseconds = 0, PresentNanoseconds = 0;
	uint64 DrawCalls = 0;

	uint64 UniformBufferCreations = 0;
	uint64 UniformBufferUpdates = 0;
	uint64 UniformBufferUploadBytes = 0;
	uint64 UniformBufferUpdateNanoseconds = 0;
	uint64 MatrixCalculationNanoseconds = 0;
};

struct FWindowedServiceState;

class FWindowedEngineServices final : public IEngineLoopServices
{
public:
	explicit FWindowedEngineServices(TSharedPtr<FGenericApplication> InApplication = {}, uint32 FrameIntervalsMs = 0,
		IDynamicRHIModule* InRHIModule = nullptr,
		const DCHAR* ShaderFile = DTEXT("Shaders/SimpleTriangle.hlsl"));
	~FWindowedEngineServices() override;

	FWindowRenderStats GetRenderStats() const noexcept;

	bool Prepare(const DCHAR*) override;
	bool Initialize() override;
	bool StartRenderer() override;
	void Tick() override;
	bool StopRenderer() noexcept override;
	bool RendererFailed() const noexcept override;
	void ShutdownInitialized() noexcept override;
	void ReleasePrepared() noexcept override;

private:
	std::unique_ptr<FWindowedServiceState> State;
};