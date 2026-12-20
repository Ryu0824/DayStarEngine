#pragma once
#include "RenderCoreAPI.h"
#include "RHICommandList.h"
#include "RenderFrameData.h"

struct FUniformStats
{
	uint64 Creations = 0;
	uint64 Updates = 0;
	uint64 Bytes = 0;
	uint64 UpdateNs = 0;
};

class RENDERCORE_API FSimpleMeshRenderer final
{
public:
	~FSimpleMeshRenderer();
	bool Initialize(FDynamicRHI& RHI, const DCHAR* ShaderFile);
	void Draw(FRHICommandListImmediate& Commands, const FRenderFrameData& Frame);
	FUniformStats GetStats() const noexcept
	{
		return Stats;
	}
	void Shutdown() noexcept;

private:
	FUniformStats Stats;
	uint64 LastRevision = 0;
	bool Uploaded = false;
	TRHIResourceRef<FRHIUniformBuffer> Uniform;
	FDynamicRHI* Backend = nullptr;
	TRHIResourceRef<FRHIVertexBuffer> Vertices;
	TRHIResourceRef<FRHIIndexBuffer> Indices;
	TRHIResourceRef<FRHIShader> VertexShader;
	TRHIResourceRef<FRHIShader> PixelShader;
	TRHIResourceRef<FRHIGraphicsPipeline> Pipeline;
};