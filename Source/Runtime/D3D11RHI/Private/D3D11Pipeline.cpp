#include "D3D11RHIPrivate.h"

FRHIGraphicsPipeline* FD3D11DynamicRHI::RHICreateGraphicsPipeline(const FRHIGraphicsPipelineDesc& Desc)
{
	State.Require();

	auto* VS = dynamic_cast<FD3D11Shader*>(Desc.VertexShader);
	auto* PS = dynamic_cast<FD3D11Shader*>(Desc.PixelShader);

	if (!VS || !PS || &VS->Owner != &State || &PS->Owner != &State ||
		!VS->Vertex || !VS->Bytecode || !PS->Pixel || !Desc.Elements ||
		!Desc.ElementCount || Desc.ElementCount > 2 || !Desc.VertexStride || Desc.VertexStride > 2048)
		throw std::invalid_argument("Invalid M10 graphics pipeline");

	auto Pipeline = std::make_unique<FD3D11GraphicsPipeline>(State, Desc);

	switch (Desc.PrimitiveType)
	{
	case ERHIPrimitiveType::TriangleList:
		Pipeline->Topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
		break;
	case ERHIPrimitiveType::TriangleStrip:
		Pipeline->Topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP;
		break;
	case ERHIPrimitiveType::LineList:
		Pipeline->Topology = D3D11_PRIMITIVE_TOPOLOGY_LINELIST;
		break;
	default:
		throw std::invalid_argument("Unsupported primitive topology");
	}

	D3D11_INPUT_ELEMENT_DESC Elements[2]{};
	unsigned Seen = 0;

	for (uint32 I = 0;I < Desc.ElementCount;++I)
	{
		const auto& In = Desc.Elements[I];
		auto& Out = Elements[I];
		unsigned Bit = 0;
		uint32 Size = 0;
		switch (In.Semantic)
		{
		case ERHIVertexSemantic::Position:
			Out.SemanticName = "POSITION";
			Bit = 1;
			break;
		case ERHIVertexSemantic::Color:
			Out.SemanticName = "COLOR";
			Bit = 2;
			break;
		default:
			throw std::invalid_argument("Unsupported vertex semantic");
		}

		if (Seen & Bit)
			throw std::invalid_argument("Duplicate vertex semantic");

		Seen |= Bit;

		switch (In.Format)
		{
		case ERHIVertexFormat::Float2:
			Out.Format = DXGI_FORMAT_R32G32_FLOAT;
			Size = 8;
			break;
		case ERHIVertexFormat::Float3:
			Out.Format = DXGI_FORMAT_R32G32B32_FLOAT;
			Size = 12;
			break;
		case ERHIVertexFormat::Float4:
			Out.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
			Size = 16;
			break;
		default:
			throw std::invalid_argument("Unsupported vertex format");
		}

		if (Size > Desc.VertexStride || In.Offset > Desc.VertexStride - Size)
			throw std::invalid_argument("Vertex element exceeds stride");
		Out.AlignedByteOffset = In.Offset;
		Out.InputSlotClass = D3D11_INPUT_PER_VERTEX_DATA;
	}

	if (!State.Check(State.Device->CreateInputLayout(Elements, Desc.ElementCount, VS->Bytecode->GetBufferPointer(),
		VS->Bytecode->GetBufferSize(), Pipeline->Layout.GetAddressOf()), DTEXT("CreateInputLayout")))
		return nullptr;

	D3D11_RASTERIZER_DESC Raster{};
	Raster.FillMode = D3D11_FILL_SOLID;
	Raster.CullMode = D3D11_CULL_NONE;
	Raster.DepthClipEnable = TRUE;

	if (!State.Check(State.Device->CreateRasterizerState(&Raster, Pipeline->Rasterizer.GetAddressOf()), DTEXT("CreateRasterizer")))
		return nullptr;

	D3D11_DEPTH_STENCIL_DESC Depth{};
	const auto& Policy = Desc.DepthStencil;
	constexpr D3D11_COMPARISON_FUNC Compare[] = {
		D3D11_COMPARISON_NEVER, D3D11_COMPARISON_LESS, D3D11_COMPARISON_EQUAL, D3D11_COMPARISON_LESS_EQUAL,
		D3D11_COMPARISON_GREATER, D3D11_COMPARISON_NOT_EQUAL, D3D11_COMPARISON_GREATER_EQUAL,D3D11_COMPARISON_ALWAYS
	};
	const unsigned Index = static_cast<unsigned>(Policy.DepthCompare);
	
	if (Index >= 8 || (!Policy.DepthEnable && Policy.DepthWriteEnable))
		throw std::invalid_argument("Invalid depth state");

	Depth.DepthEnable = Policy.DepthEnable;
	Depth.DepthWriteMask = Policy.DepthWriteEnable ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
	Depth.DepthFunc = Compare[Index];
	Depth.FrontFace.StencilFailOp = Depth.FrontFace.StencilDepthFailOp = Depth.FrontFace.StencilPassOp = D3D11_STENCIL_OP_KEEP;
	Depth.FrontFace.StencilFunc = D3D11_COMPARISON_ALWAYS;
	Depth.BackFace = Depth.FrontFace;

	if (!State.Check(State.Device->CreateDepthStencilState(&Depth, Pipeline->DepthStencil.GetAddressOf()), DTEXT("CreateDepthStencil")))
		return nullptr;

	Pipeline->Vertex = VS->Vertex;
	Pipeline->Pixel = PS->Pixel;

	++State.PipelineCreations;

	return Pipeline.release();
}

void FD3D11DynamicRHI::RHISetGraphicsPipeline(FRHIGraphicsPipeline* Resource)
{
	State.Require();
	auto* Pipeline = dynamic_cast<FD3D11GraphicsPipeline*>(Resource);

	if (!Pipeline || &Pipeline->Owner != &State)
		throw std::invalid_argument("Pipeline belongs to another backend");

	auto* C = State.Context.Get();
	C->IASetInputLayout(Pipeline->Layout.Get());
	C->IASetPrimitiveTopology(Pipeline->Topology);
	C->VSSetShader(Pipeline->Vertex.Get(), nullptr, 0);
	C->PSSetShader(Pipeline->Pixel.Get(), nullptr, 0);
	C->GSSetShader(nullptr, nullptr, 0);
	C->HSSetShader(nullptr, nullptr, 0);
	C->DSSetShader(nullptr, nullptr, 0);
	C->RSSetState(Pipeline->Rasterizer.Get());
	C->OMSetDepthStencilState(Pipeline->DepthStencil.Get(), 0);
	C->OMSetBlendState(nullptr, nullptr, 0xffffffff);

	State.BoundStride = Pipeline->GetVertexStride();
	State.Primitve = Pipeline->GetPrimitiveType();
	State.HasPipeline = true;
	State.HasVertex = false;
}
