#include "Stats/Stats.h"
#include "D3D11RHIPrivate.h"

FRHIVertexBuffer* FD3D11DynamicRHI::RHICreateVertexBuffer(uint32 Size, uint32 Usage, const void* Data)
{
	State.Require();
	if (!Size || !Data || Usage != 0)
		throw std::invalid_argument("Expected initialized immutable vertex data");

	auto Buffer = std::make_unique<FD3D11VertexBuffer>(State, Size);
	D3D11_BUFFER_DESC Desc{};
	Desc.ByteWidth = Size;
	Desc.Usage = D3D11_USAGE_IMMUTABLE;
	Desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
	D3D11_SUBRESOURCE_DATA Initial{};
	Initial.pSysMem = Data;

	if (!State.Check(State.Device->CreateBuffer(&Desc, &Initial, Buffer->Buffer.GetAddressOf()), DTEXT("CreateVertexBuffer")))
		return nullptr;

	++State.BufferCreations;
	DS_STAT_INC(BufferCreates);

	return Buffer.release();
}

#include <cstring>
FRHIUniformBuffer* FD3D11DynamicRHI::RHICreateUniformBuffer(uint32 Size)
{
	State.Require();

	if (!FRHIUniformBuffer::ValidSize(Size))
		return nullptr;

	auto Native = std::make_unique<FD3D11UniformBuffer>(State, Size);
	D3D11_BUFFER_DESC Desc{};
	Desc.ByteWidth = Size;
	Desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	Desc.Usage = D3D11_USAGE_DYNAMIC;
	Desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

	if (!State.Check(State.Device->CreateBuffer(&Desc, nullptr, Native->Buffer.GetAddressOf()), DTEXT("CreateUniformBuffer")))
		return nullptr;

	DS_STAT_INC(BufferCreates);

	return Native.release();
}

bool FD3D11DynamicRHI::RHIUpdateUniformBuffer(FRHIUniformBuffer* Buffer, const void* Data, uint32 Size)
{
	State.Require();
	auto* Native = dynamic_cast<FD3D11UniformBuffer*>(Buffer);

	if (!Native || &Native->Owner != &State || !Data || Native->GetSize() != Size)
		return false;

	D3D11_MAPPED_SUBRESOURCE Mapped{};
	if (!State.Check(State.Context->Map(Native->Buffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &Mapped),
		DTEXT("Map uniform buffer")))
		return false;

	std::memcpy(Mapped.pData, Data, Size);
	State.Context->Unmap(Native->Buffer.Get(), 0);

	return true;
}

void FD3D11DynamicRHI::RHISetUniformBuffer(ERHIShaderStage Stage, uint32 Slot, FRHIUniformBuffer* Buffer)
{
	State.Require();
	auto* Native = dynamic_cast<FD3D11UniformBuffer*>(Buffer);
	if (!Native || &Native->Owner != &State || Slot >= D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT)
		throw std::invalid_argument("Invalid D3D11 constant buffer binding");

	ID3D11Buffer* Value = Native->Buffer.Get();
	if (Stage == ERHIShaderStage::Vertex)
		State.Context->VSSetConstantBuffers(Slot, 1, &Value);
	else if (Stage == ERHIShaderStage::Pixel)
		State.Context->PSSetConstantBuffers(Slot, 1, &Value);
	else
		throw std::invalid_argument("Unsupported shader stage");
}

#include <cstring>

namespace
{
	class FD3D11IndexBuffer final : public FRHIIndexBuffer, public FD3D11TrackedResource
	{
	public:
		ComPtr<ID3D11Buffer> Buffer;
		uint32 Lowest = ~0u;
		uint32 Highest = 0;

		FD3D11IndexBuffer(FD3D11State& In, FRHIIndexBufferDesc Desc)
			:FRHIIndexBuffer(Desc), FD3D11TrackedResource(In)
		{
		}

		~FD3D11IndexBuffer() override
		{
			Owner.RequireNoexcept();
		}
	};
}

FRHIIndexBuffer* FD3D11DynamicRHI::RHICreateIndexBuffer(FRHIIndexBufferDesc Desc, const void* Data, uint32 Bytes)
{
	State.Require();

	if (!Data || !Desc.Valid(Bytes))
		throw std::invalid_argument("Invalid Index data");

	auto Result = std::make_unique<FD3D11IndexBuffer>(State, Desc);

	for (uint32 Offset = 0;Offset < Bytes;Offset += Desc.Stride())
	{
		uint32 Index = 0;
		std::memcpy(&Index, static_cast<const uint8*>(Data) + Offset, Desc.Stride());
		if (Index < Result->Lowest)
			Result->Lowest = Index;
		if (Index > Result->Highest)
			Result->Highest = Index;
	}

	D3D11_BUFFER_DESC Spec{};
	Spec.ByteWidth = Bytes;
	Spec.Usage = D3D11_USAGE_IMMUTABLE;
	Spec.BindFlags = D3D11_BIND_INDEX_BUFFER;
	
	D3D11_SUBRESOURCE_DATA Initial{};
	Initial.pSysMem = Data;
	if(!State.Check(State.Device->CreateBuffer(&Spec,&Initial,Result->Buffer.GetAddressOf()),DTEXT("CreateIndexBuffer")))
		return nullptr;
	++State.IndexCreations;
	DS_STAT_INC(BufferCreates);
	return Result.release();
}

void FD3D11DynamicRHI::RHISetIndexBuffer(FRHIIndexBuffer* Buffer)
{
	State.Require();

	auto* Native = dynamic_cast<FD3D11IndexBuffer*>(Buffer);
	if (!Native || &Native->Owner != &State || !State.HasPipeline)
		throw std::invalid_argument("Invalid index binding");

	State.Context->IASetIndexBuffer(Native->Buffer.Get(),
		Native->GetFormat() == ERHIIndexFormat::UInt16 ? DXGI_FORMAT_R16_UINT : DXGI_FORMAT_R32_UINT, 0);
	State.BoundIndices = { Native->GetIndexCount(),Native->GetFormat() };
	State.MinIndex = Native->Lowest;
	State.MaxIndex = Native->Highest;
}

void FD3D11DynamicRHI::RHIDrawIndexedPrimitive(uint32 Count, uint32 First, int32 Base)
{
	State.Require();

	if (!State.FrameOpen || !State.HasPipeline || !State.HasVertex || !State.BoundIndices.IndexCount)
		throw std::logic_error("Incomplete indexed draw state");

	const uint32 Available = (State.BoundBufferSize - State.BoundOffset) / State.BoundStride;

	if (!State.BoundIndices.Contains(First, Count) || int64(Base) + State.MinIndex < 0 ||
		int64(Base) + State.MaxIndex >= Available)
		throw std::out_of_range("Indexed draw exceeds bound geometry");

	State.Context->DrawIndexed(Count, First, Base);
}