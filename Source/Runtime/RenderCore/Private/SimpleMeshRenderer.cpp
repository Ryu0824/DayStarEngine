#include "Stats/Stats.h"
#include "SimpleMeshRenderer.h"
#include "RenderingThread.h"
#include "Logging/LogMacros.h"
#include <cstddef>
#include <stdexcept>
#include <exception>

#include "SimpleMeshData.h"

FSimpleMeshRenderer::~FSimpleMeshRenderer()
{
	Shutdown();
}

bool FSimpleMeshRenderer::Initialize(FDynamicRHI& RHI, const DCHAR* ShaderFile)
{
	if (!IsInRenderingThread() || Backend)
		throw std::logic_error("Invalid triangle initialization context");

	Backend = &RHI;

	try
	{
		VertexShader.Reset(RHI.RHICreateShader(ERHIShaderStage::Vertex, ShaderFile, "VSMain"));
		if (!VertexShader)
			throw std::runtime_error("Mesh vertex shader creation failed");

		PixelShader.Reset(RHI.RHICreateShader(ERHIShaderStage::Pixel, ShaderFile, "PSMain"));
		if(!PixelShader)
			throw std::runtime_error("Mesh shader creation failed");

		static constexpr auto Data = FSimpleMeshData::Cube();
		Vertices.Reset(RHI.RHICreateVertexBuffer(sizeof(Data.Vertices), 0, Data.Vertices));
		if (!Vertices)
			throw std::runtime_error("Mesh vertex buffer creation failed");

		Indices.Reset(RHI.RHICreateIndexBuffer({ 36,ERHIIndexFormat::UInt16 }, Data.Indices, sizeof(Data.Indices)));
		if (!Indices)
			throw std::runtime_error("Index buffer creation failed");
		

		const FRHIVertexElement Elements[] =
		{
			{ ERHIVertexSemantic::Position,ERHIVertexFormat::Float3,offsetof(FMeshVertex,Position) },
			{ ERHIVertexSemantic::Color,ERHIVertexFormat::Float4,offsetof(FMeshVertex,Color) }
		};

		FRHIGraphicsPipelineDesc Desc;
		Desc.VertexShader = VertexShader.Get();
		Desc.PixelShader = PixelShader.Get();
		Desc.Elements = Elements;
		Desc.ElementCount = 2;
		Desc.DepthStencil = { true,true,ERHICompareFunction::Less };
		Desc.VertexStride = sizeof(FMeshVertex);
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

void FSimpleMeshRenderer::Draw(FRHICommandListImmediate& Commands, const FRenderFrameData& Frame)
{
	if (!IsInRenderingThread() || !Pipeline)
		throw std::logic_error("Triangle renderer is not ready");

	const uint32 Width = Frame.Output.Width;
	const uint32 Height = Frame.Output.Height;

	if (!Width || !Height)
		return;

	DS_PROFILE_SCOPE(MeshDraw);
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
		DS_STAT_ADD(UploadBytes, sizeof(Frame.Transform));
		Uploaded = true;
		LastRevision = Frame.Revision;
	}

	Commands.SetUniformBuffer(ERHIShaderStage::Vertex, 0, Uniform.Get());
	Commands.SetVertexBuffer(Vertices.Get(), 0, 0);
	Commands.SetIndexBuffer(Indices.Get());
	const uint32 Count = Indices.Get()->GetIndexCount();
	Commands.DrawIndexedPrimitive(Count, 0, 0);
	DS_STAT_INC(DrawCalls);
	DS_STAT_INC(IndexedDrawCalls);
	DS_STAT_ADD(IndexCount, Count);
	DS_STAT_ADD(TriangleCount, Count / 3);
}

void FSimpleMeshRenderer::Shutdown() noexcept
{
	if (!Backend)
		return;

	if (!IsInRenderingThread())
		std::terminate();

	Backend->RHIClearBindings();
	Uniform.Reset();
	Uploaded = false;
	Pipeline.Reset();
	Indices.Reset();
	Vertices.Reset();
	PixelShader.Reset();
	VertexShader.Reset();

	Backend = nullptr;
}