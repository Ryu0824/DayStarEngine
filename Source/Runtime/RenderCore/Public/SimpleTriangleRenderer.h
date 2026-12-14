#pragma once
#include "RenderCoreAPI.h"
#include "RHICommandList.h"

class RENDERCORE_API FSimpleTriangleRenderer final
{
public:
	~FSimpleTriangleRenderer();
	bool Initialize(FDynamicRHI& RHI, const DCHAR* ShaderFile);
	void Draw(FRHICommandListImmediate& Commands, uint32 Width, uint32 Height);
	void Shutdown() noexcept;

private:
	FDynamicRHI* Backend = nullptr;
	TRHIResourceRef<FRHIVertexBuffer> Vertices;
	TRHIResourceRef<FRHIShader> VertexShader;
	TRHIResourceRef<FRHIShader> PixelShader;
	TRHIResourceRef<FRHIGraphicsPipeline> Pipeline;
};