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