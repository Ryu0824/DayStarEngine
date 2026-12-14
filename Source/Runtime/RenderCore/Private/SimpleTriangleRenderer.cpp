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

		Uniform.Reset(RHI.RHICreateUniformBuffer(sizeof(FTransformUniforms)));
		if (!Uniform)
			throw std::runtime_error("Transform uniform creation failed");
		++Stats.Creations;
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

void FSimpleTriangleRenderer::Draw(FRHICommandListImmediate& Commands, const FRenderFrameData& Frame)
{
	if (!IsInRenderingThread() || !Pipeline)
		throw std::logic_error("Triangle renderer is not ready");

	const uint32 Width = Frame.Output.Width;
	const uint32 Height = Frame.Output.Height;

	if (!Width || !Height)
		return;

	Commands.SetViewport(0, 0, 0, static_cast<float>(Width), static_cast<float>(Height), 1);
	Commands.SetGraphicsPipeline(Pipeline.Get());

	if (!Uploaded || LastRevision != Frame.Revision)
	{
		const auto Start = std::chrono::steady_clock::now();
		if (!Commands.UpdateUniformBuffer(Uniform.Get(), &Frame.Transform, sizeof(Frame.Transform)))
			throw std::runtime_error("Transform uniform update failed");

		Stats.UpdateNs += std::chrono::duration_cast<std::chrono::nanoseconds>(
			std::chrono::steady_clock::now() - Start).count();
		++Stats.Updates;
		Stats.Bytes += sizeof(Frame.Transform);
		Uploaded = true;
		LastRevision = Frame.Revision;
	}

	Commands.SetUniformBuffer(ERHIShaderStage::Vertex, 0, Uniform.Get());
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
	Uniform.Reset();
	Uploaded = false;
	Pipeline.Reset();
	Vertices.Reset();
	PixelShader.Reset();
	VertexShader.Reset();

	Backend = nullptr;
}