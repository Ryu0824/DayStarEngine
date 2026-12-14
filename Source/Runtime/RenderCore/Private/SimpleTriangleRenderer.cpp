#include "SimpleTriangleRenderer.h"
#include "RenderingThread.h"
#include "Logging/LogMacros.h"
#include <cstddef>
#include <stdexcept>
#include <exception>

namespace
{
	struct FTriangleVertex
	{
		float Position[3];
		float Color[4];
	};

	static_assert(sizeof(FTriangleVertex) == 7 * sizeof(float));
}

FSimpleTriangleRenderer::~FSimpleTriangleRenderer()
{
	Shutdown();
}

bool FSimpleTriangleRenderer::Initialize(FDynamicRHI& RHI, const DCHAR* ShaderFile)
{
	if (!IsInRenderingThread() || Backend)
		throw std::logic_error("Invalid triangle initialization context");

	Backend = &RHI;

	try
	{
		VertexShader.Reset(RHI.RHICreateShader(ERHIShaderStage::Vertex, ShaderFile, "VSMain"));
		if (!VertexShader)
			throw std::runtime_error("Triangle vertex shader creation failed");

		PixelShader.Reset(RHI.RHICreateShader(ERHIShaderStage::Pixel, ShaderFile, "PSMain"));
		if(!PixelShader)
			throw std::runtime_error("Triangle shader creation failed");

		const FTriangleVertex Data[] =
		{
			{ { 0.0f,0.65f,0.0f },{ 1,0,0,1 } },
			{ { 0.65f,-0.65f,0.0f },{ 0,1,0,1 } },
			{ { -0.65f,-0.65f,0.0f },{ 0,0,1,1 } },
		};

		Vertices.Reset(RHI.RHICreateVertexBuffer(sizeof(Data), 0, Data));
		if (!Vertices)
			throw std::runtime_error("Triangle vertex buffer creation failed");

		const FRHIVertexElement Elements[] =
		{
			{ ERHIVertexSemantic::Position,ERHIVertexFormat::Float3,offsetof(FTriangleVertex,Position) },
			{ ERHIVertexSemantic::Color,ERHIVertexFormat::Float4,offsetof(FTriangleVertex,Color) }
		};

		FRHIGraphicsPipelineDesc Desc;
		Desc.VertexShader = VertexShader.Get();
		Desc.PixelShader = PixelShader.Get();
		Desc.Elements = Elements;
		Desc.ElementCount = 2;
		Desc.VertexStride = sizeof(FTriangleVertex);
		Pipeline.Reset(RHI.RHICreateGraphicsPipeline(Desc));

		if (!Pipeline)
			throw std::runtime_error("Triangle pipeline creation failed");

		const FLogCategoryBase Category(DTEXT("TriangleRenderer"));
		DS_LOG(Category, ELogVerbosity::Log, DTEXT("Triangle initialized: vertexBuffers=1 shaders=2 pipeline=1"));
		return true;
	}
	catch (...)
	{
		Shutdown();
		throw;
	}
}

void FSimpleTriangleRenderer::Draw(FRHICommandListImmediate& Commands, uint32 Width, uint32 Height)
{
	if (!IsInRenderingThread() || !Pipeline)
		throw std::logic_error("Triangle renderer is not ready");

	if (!Width || !Height)
		return;

	Commands.SetViewport(0, 0, 0, static_cast<float>(Width), static_cast<float>(Height), 1);
	Commands.SetGraphicsPipeline(Pipeline.Get());
	Commands.SetVertexBuffer(Vertices.Get(), 0, 0);
	Commands.DrawPimitive(ERHIPrimitiveType::TriangleList, 0, 1, 1);
}

void FSimpleTriangleRenderer::Shutdown() noexcept
{
	if (!Backend)
		return;

	if (!IsInRenderingThread())
		std::terminate();

	Backend->RHIClearBindings();
	Pipeline.Reset();
	Vertices.Reset();
	PixelShader.Reset();
	VertexShader.Reset();

	Backend = nullptr;
}