#pragma once
#include "EngineLoop.h"
#include "GenericPlatform/GenericApplication.h"
#include <memory>

struct FWindowedServiceState;

class FWindowedEngineServices final : public IEngineLoopServices
{
public:
	explicit FWindowedEngineServices(TSharedPtr<FGenericApplication> InApplication = {}, uint32 FrameIntervalsMs = 16);
	~FWindowedEngineServices() override;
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