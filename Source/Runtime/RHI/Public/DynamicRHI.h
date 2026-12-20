#pragma once
#include "RHIResources.h"
#include "RHIPresentation.h"
#include "Modules/ModuleInterface.h"

class RHI_API FDynamicRHI
{
public:
	virtual ~FDynamicRHI() = default;
	virtual void Init() = 0;
	virtual void Shutdown() = 0;
	virtual IRHIPresentation* RHICreatePresentation(const FRHIOutputDesc&) = 0;
	virtual void RHIDestroyPresentation(IRHIPresentation*) noexcept = 0;

	virtual FRHIIndexBuffer* RHICreateIndexBuffer(FRHIIndexBufferDesc Desc, const void* Data, uint32 Bytes) = 0;
	virtual void RHISetIndexBuffer(FRHIIndexBuffer* Buffer) = 0;
	virtual void RHIDrawIndexedPrimitive(uint32 Count, uint32 First, int32 Base) = 0;
	virtual FRHIVertexBuffer* RHICreateVertexBuffer(uint32 Size, uint32 Usage, const void* CreateData) = 0;
	virtual FRHIShader* RHICreateShader(ERHIShaderStage Stage, const DCHAR* File, const char* Entry) = 0;
	virtual FRHIGraphicsPipeline* RHICreateGraphicsPipeline(const FRHIGraphicsPipelineDesc&) = 0;

	virtual FRHIUniformBuffer* RHICreateUniformBuffer(uint32 Size) = 0;
	virtual bool RHIUpdateUniformBuffer(FRHIUniformBuffer* Buffer, const void* Data, uint32 Size) = 0;
	virtual void RHISetUniformBuffer(ERHIShaderStage Stage, uint32 Slot, FRHIUniformBuffer* Buffer) = 0;
	virtual void RHISetGraphicsPipeline(FRHIGraphicsPipeline*) = 0;
	virtual void RHISetViewPort(float MinX, float MinY, float MinZ, float MaxX, float MaxY, float MaxZ) = 0;
	virtual void RHISetVertexBuffer(FRHIVertexBuffer* VertexBuffer, uint32 StreamIndex, uint32 Offset) = 0;
	virtual void RHIDrawPrimitive(ERHIPrimitiveType PrimitiveType, uint32 BaseVertexIndex, uint32 NumPrimtivies, uint32 NumInstance) = 0;
	virtual void RHIClearBindings() noexcept = 0;
};

class IDynamicRHIModule : public IModuleInterface
{
public:
	virtual FDynamicRHI* CreateRHI() = 0;
	virtual void DestroyRHI(FDynamicRHI*) noexcept = 0;
};

extern RHI_API FDynamicRHI* GDynamicRHI;