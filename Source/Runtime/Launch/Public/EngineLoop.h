#pragma once
#include "CoreTypes.h"
#include <thread>

enum class EEngineLoopState : uint8
{
	Created,
	Prepared,
	Running,
	Stopping,
	Stopped
};

enum class EEngineLoopError : int32
{
	None=0,
	InvalidState,
	WrongThread,
	Busy,
	AnotherEngineActive,
	PreparationFailed,
	InitializationFailed,
	RendererStartFailed,
	TickFailed,
	RendererFailed,
};

class IEngineLoopServices
{
public:
	virtual ~IEngineLoopServices() = default;
	virtual bool Prepare(const DCHAR* CmdLine) = 0;
	virtual bool Initialize() = 0;
	virtual bool StartRenderer() = 0;
	virtual void Tick() = 0;
	virtual bool StopRenderer() noexcept = 0;
	virtual bool RendererFailed() const noexcept = 0;
	virtual void ShutdownInitialized() noexcept = 0;
	virtual void ReleasePrepared() noexcept = 0;
};

class FEngineLoop final
{
public:
	FEngineLoop() = default;
	explicit FEngineLoop(IEngineLoopServices& InServices);
	~FEngineLoop() = default;
	FEngineLoop(const FEngineLoop&) = delete;
	FEngineLoop& operator=(const FEngineLoop&) = delete;

	int32 PreInit(const DCHAR* CmdLine);
	int32 Init();
	bool Tick();
	bool Exit() noexcept;

	EEngineLoopState GetState() const noexcept { return State; }
	EEngineLoopError GetLastError() const noexcept { return LastError; }

private:
	bool IsOwner() const noexcept;
	void Cleanup() noexcept;
	int32 Fail(EEngineLoopError Error) noexcept;
	IEngineLoopServices& Services;
	const std::thread::id Owner;
	EEngineLoopState State = EEngineLoopState::Created;
	EEngineLoopError LastError = EEngineLoopError::None;

	bool InOperation = false;
	bool OwnsSession = false;
	bool PrepareAttempted = false;
	bool InitializeAttempted = false;
	bool OwnsRenderer = false;
};

int32 RunEngineLoop(FEngineLoop& Loop, const DCHAR* CmdLine);