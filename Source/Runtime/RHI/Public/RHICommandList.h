#pragma once
#include "DynamicRHI.h"

class RHI_API FRHICommandListImmediate
{
public:
	void BindBackend(FDynamicRHI& InBackend);
	void SetGraphicsPipeline(FRHIGraphicsPipeline* Pipeline);
	void SetViewport(float MinX, float MinY, float MinZ, float MaxX, float MaxY, float MaxZ);
	void SetVertexBuffer(FRHIVertexBuffer* Buffer, uint32 StreamIndex, uint32 Offset);
	bool UpdateUniformBuffer(FRHIUniformBuffer* Buffer, const void* Data, uint32 Size);
	void SetUniformBuffer(ERHIShaderStage Stage, uint32 Slot, FRHIUniformBuffer* Buffer);
	void DrawPimitive(ERHIPrimitiveType Primitive, uint32 BaseVertex, uint32 PrimitiveCount, uint32 InstanceCount);
	void SetIndexBuffer(FRHIIndexBuffer* Buffer);
	void DrawIndexedPrimitive(uint32 Count, uint32 First, int32 Base);
	void Flush(){}

private:
	FDynamicRHI& GetBackend() const;
	FDynamicRHI* Backend = nullptr;
};