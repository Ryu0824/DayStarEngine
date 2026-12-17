#pragma once
#include "DynamicRHI.h"
#include "Logging/LogMacros.h"
#include "MISC/AssertionMacros.h"
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <chrono>
#include <thread>
#include <exception>
#include <stdexcept>
#include <memory>
#include <string>
#include <cmath>
#include <limits>

using Microsoft::WRL::ComPtr;

inline void LogFailure(const DCHAR* Operation, HRESULT Result, ID3D11Device* Device = nullptr)
{
	try
	{
		const FLogCategoryBase Category(DTEXT("D3D11RHI"));
		const HRESULT Reason = Device ? Device->GetDeviceRemovedReason() : S_OK;

		DS_LOG(Category, ELogVerbosity::Error, DTEXT("%s failed: HRESULT = 0x%08X, device reason = 0x%08X"),
			Operation, static_cast<unsigned>(Result), static_cast<unsigned>(Reason));
	}
	catch(...){}
}

struct FD3D11State
{
	const std::thread::id Owner = std::this_thread::get_id();
	ComPtr<ID3D11Device> Device;
	ComPtr<ID3D11DeviceContext> Context;
	uint32 LiveResources = 0;
	uint32 LiveOutputs = 0;
	FRHIIndexBufferDesc BoundIndices{};
	uint32 MinIndex = 0;
	uint32 MaxIndex = 0;
	uint64 IndexCreations = 0;
	uint64 DepthCreations = 0;
	uint64 BufferCreations = 0;
	uint64 ShaderCreations = 0;
	uint64 PipelineCreations = 0;
	uint32 BoundStride = 0;
	uint32 BoundBufferSize = 0;
	uint32 BoundOffset = 0;
	ERHIPrimitiveType Primitve = ERHIPrimitiveType::TriangleList;
	bool FrameOpen = false;
	bool HasPipeline = false;
	bool HasVertex = false;

	bool OnOwner() const noexcept
	{
		if (Owner == std::this_thread::get_id())
			return true;

		LogFailure(DTEXT("RHI thread ownership"), E_UNEXPECTED);
		return false;
	}

	void Require() const
	{
		if (!OnOwner() || !Device || !Context)
			throw std::logic_error("Invalid D3D11 device context");
	}

	void RequireNoexcept() const noexcept
	{
		if (!OnOwner())
			std::terminate();
	}

	bool Check(HRESULT Result, const DCHAR* Operation) const noexcept
	{
		if (SUCCEEDED(Result))
			return true;

		LogFailure(Operation, Result, Device.Get());
		return false;
	}

	void ClearBindings() noexcept
	{
		RequireNoexcept();
		if (Context)
			Context->ClearState();

		BoundIndices = {};
		HasPipeline = HasVertex = FrameOpen = false;
		BoundStride = BoundBufferSize = BoundOffset = 0;
	}
};

struct FD3D11TrackedResource
{
	FD3D11State& Owner;
	explicit FD3D11TrackedResource(FD3D11State& In)
		:Owner(In)
	{
		Owner.Require();
		++Owner.LiveResources;
	}
	~FD3D11TrackedResource()
	{
		Owner.RequireNoexcept();
		--Owner.LiveResources;
	}
};

class FD3D11VertexBuffer final : public FRHIVertexBuffer, public FD3D11TrackedResource
{
public:
	ComPtr<ID3D11Buffer> Buffer;
	FD3D11VertexBuffer(FD3D11State& State, uint32 Size)
		:FRHIVertexBuffer(Size, 0), FD3D11TrackedResource(State)
	{
	}
	~FD3D11VertexBuffer() override
	{
		Owner.RequireNoexcept();
	}
};

class FD3D11Shader final : public FRHIShader, public FD3D11TrackedResource
{
public:
	ComPtr<ID3DBlob> Bytecode;
	ComPtr<ID3D11VertexShader> Vertex;
	ComPtr<ID3D11PixelShader> Pixel;

	FD3D11Shader(FD3D11State& State, ERHIShaderStage Stage)
		:FRHIShader(Stage), FD3D11TrackedResource(State)
	{
	}
	~FD3D11Shader() override
	{
		Owner.RequireNoexcept();
	}
};

class FD3D11GraphicsPipeline final : public FRHIGraphicsPipeline, public FD3D11TrackedResource
{
public:
	ComPtr<ID3D11VertexShader> Vertex;
	ComPtr<ID3D11PixelShader> Pixel;
	ComPtr<ID3D11InputLayout> Layout;
	ComPtr<ID3D11RasterizerState> Rasterizer;
	ComPtr<ID3D11DepthStencilState> DepthStencil;
	D3D11_PRIMITIVE_TOPOLOGY Topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;

	FD3D11GraphicsPipeline(FD3D11State& State, const FRHIGraphicsPipelineDesc& Desc)
		:FRHIGraphicsPipeline(Desc), FD3D11TrackedResource(State)
	{
	}
	~FD3D11GraphicsPipeline() override
	{
		Owner.RequireNoexcept();
	}
};

class FD3D11UniformBuffer final : public FRHIUniformBuffer, public FD3D11TrackedResource
{
public:
	ComPtr<ID3D11Buffer> Buffer;
	FD3D11UniformBuffer(FD3D11State& State, uint32 Size)
		:FRHIUniformBuffer(Size), FD3D11TrackedResource(State)
	{
	}
	~FD3D11UniformBuffer() override
	{
		Owner.RequireNoexcept();
	}
};

class FD3D11DynamicRHI final : public FDynamicRHI
{
	FD3D11State State;
public:
	FRHIIndexBuffer* RHICreateIndexBuffer(FRHIIndexBufferDesc Desc, const void* Data, uint32 Bytes) override;
	void RHISetIndexBuffer(FRHIIndexBuffer* Buffer) override;
	void RHIDrawIndexedPrimitive(uint32 Count, uint32 First, int32 Base) override;
	FRHIUniformBuffer* RHICreateUniformBuffer(uint32 Size) override;
	bool RHIUpdateUniformBuffer(FRHIUniformBuffer* Buffer, const void* Data, uint32 Size) override;
	void RHISetUniformBuffer(ERHIShaderStage Stage, uint32 Slot, FRHIUniformBuffer* Buffer) override;
	~FD3D11DynamicRHI() override;
	void Init() override;
	void RHIClearBindings() noexcept override;
	void Shutdown() noexcept override;
	IRHIPresentation* RHICreatePresentation(const FRHIOutputDesc& Desc) override;
	void RHIDestroyPresentation(IRHIPresentation* Output) noexcept override;
	FRHIVertexBuffer* RHICreateVertexBuffer(uint32 Size, uint32 Usage, const void* Data);
	FRHIShader* RHICreateShader(ERHIShaderStage Stage, const DCHAR* File, const char* Entry) override;
	FRHIGraphicsPipeline* RHICreateGraphicsPipeline(const FRHIGraphicsPipelineDesc& Desc) override;
	void RHISetGraphicsPipeline(FRHIGraphicsPipeline* Resource) override;
	void RHISetViewPort(float MinX, float MinY, float MinZ, float MaxX, float MaxY, float MaxZ) override;
	void RHISetVertexBuffer(FRHIVertexBuffer* Resource, uint32 Stream, uint32 Offset) override;
	void RHIDrawPrimitive(ERHIPrimitiveType Primitive, uint32 Base, uint32 Count, uint32 Instances) override;
};