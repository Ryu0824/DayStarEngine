#pragma once
#include "CoreTypes.h"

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
	Ready,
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
	virtual FRHIPresentResult BeginFrame(const FRHIPresentFrame&) = 0;
	virtual FRHIPresentResult Present(bool vSync) = 0;
	virtual void DestroyOutput() noexcept = 0;
};