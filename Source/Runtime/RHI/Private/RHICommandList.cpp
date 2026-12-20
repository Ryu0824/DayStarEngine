#include "RHICommandList.h"
#include <stdexcept>

void FRHICommandListImmediate::BindBackend(FDynamicRHI& InBackend)
{
	if (Backend && Backend != &InBackend)
		throw std::logic_error("Command list backend already bound");

	Backend = &InBackend;
}

FDynamicRHI& FRHICommandListImmediate::GetBackend() const
{
	if (!Backend)
		throw std::logic_error("Command list has no backend");

	return *Backend;
}

void FRHICommandListImmediate::SetGraphicsPipeline(FRHIGraphicsPipeline* Pipeline)
{
	GetBackend().RHISetGraphicsPipeline(Pipeline);;
}

void FRHICommandListImmediate::SetViewport(float MinX, float MinY, float MinZ, float MaxX, float MaxY, float MaxZ)
{
	GetBackend().RHISetViewPort(MinX, MinY, MinZ, MaxX, MaxY, MaxZ);
}

void FRHICommandListImmediate::SetVertexBuffer(FRHIVertexBuffer* Buffer, uint32 StreamIndex, uint32 Offset)
{
	GetBackend().RHISetVertexBuffer(Buffer, StreamIndex, Offset);
}

void FRHICommandListImmediate::DrawPimitive(ERHIPrimitiveType Primitive, uint32 BaseVertex, uint32 PrimitiveCount, uint32 InstanceCount)
{
	GetBackend().RHIDrawPrimitive(Primitive, BaseVertex, PrimitiveCount, InstanceCount);
}

bool FRHICommandListImmediate::UpdateUniformBuffer(FRHIUniformBuffer* Buffer, const void* Data, uint32 Size)
{
	if (!Buffer || !Data || !FRHIUniformBuffer::ValidSize(Size) || Size != Buffer->GetSize())
		return false;

	return GetBackend().RHIUpdateUniformBuffer(Buffer, Data, Size);
}

void FRHICommandListImmediate::SetUniformBuffer(ERHIShaderStage Stage, uint32 Slot, FRHIUniformBuffer* Buffer)
{
	if (!Buffer || (Stage != ERHIShaderStage::Vertex && Stage != ERHIShaderStage::Pixel))
		throw std::invalid_argument("Invalid uniform binding");

	GetBackend().RHISetUniformBuffer(Stage, Slot, Buffer);
}

void FRHICommandListImmediate::SetIndexBuffer(FRHIIndexBuffer* Buffer)
{
	if (!Buffer)
		throw std::invalid_argument("Missing index buffer");

	GetBackend().RHISetIndexBuffer(Buffer);
}

void FRHICommandListImmediate::DrawIndexedPrimitive(uint32 Count, uint32 First, int32 Base)
{
	GetBackend().RHIDrawIndexedPrimitive(Count, First, Base);
}