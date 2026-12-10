#pragma once
#include "RHIAPI.h"
#include "CoreTypes.h"
#include "Modules/ModuleInterface.h"

struct FRHIOutputDesc
{
	void* NatvieWindow = nullptr;
	uint32 Width = 1280, Height = 720;
};

struct FRHIPresentFrame
{
	uint32 Width = 1280, Height = 720;
	float ClearColor[4] = { 0.025f,0.08f,0.18f,1.0f };
	bool VSync = true;
};

enum class ERHIPresentStatus :uint8
{
	Presented,
	Suspended,
	Occluded,
	Fatal
};

struct FRHIPresentResult
{
	ERHIPresentStatus Status = ERHIPresentStatus::Fatal;
	uint64 PresentNanoseconds = 0;
	bool Resized = false;
};

class IRHIPresentation
{
public:
	virtual ~IRHIPresentation() = default;
	virtual bool InitializeDevice() = 0;
	virtual bool CreateOutput(const FRHIOutputDesc&) = 0;
	virtual FRHIPresentResult RenderFrame(const FRHIPresentFrame&) = 0;
	virtual void DestroyOutput() noexcept = 0;
	virtual void ShutdownDevice() noexcept = 0;
};

class IRHIPresentationModule :public IModuleInterface
{
public:
	virtual IRHIPresentation* CreatePresentation() = 0;
	virtual void DestroyPresentation(IRHIPresentation*) noexcept = 0;
};