#include "D3D11RHIPrivate.h"

FD3D11DynamicRHI::~FD3D11DynamicRHI()
{
	Shutdown();
}

void FD3D11DynamicRHI::Init()
{
	if (!State.OnOwner() || State.Device)
		throw std::logic_error("Invalid D3D11 initialization");

	UINT Flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#ifndef NDEBUG
	Flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif

	const D3D_FEATURE_LEVEL Levels[] = { D3D_FEATURE_LEVEL::D3D_FEATURE_LEVEL_11_0 };
	auto Create = [&] {return D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, Flags,
		Levels, 1, D3D11_SDK_VERSION, State.Device.GetAddressOf(), nullptr, State.Context.GetAddressOf());};

	HRESULT Result = Create();

	if (Result == DXGI_ERROR_SDK_COMPONENT_MISSING && (Flags & D3D11_CREATE_DEVICE_DEBUG))
	{
		const FLogCategoryBase Category(DTEXT("D3D11RHI"));
		DS_LOG(Category, ELogVerbosity::Warning, DTEXT("Debug layer unavailable; retrying without it."));
		State.Context.Reset(); State.Device.Reset();
		Flags &= ~D3D11_CREATE_DEVICE_DEBUG;
		Result = Create();
	}

	if (!State.Check(Result, DTEXT("D3D11CreateDevice")))
		throw std::runtime_error("D3D11 device creation failed");

	check(State.Device.Get() && State.Context.Get());
	return;
}

void FD3D11DynamicRHI::RHIClearBindings() noexcept
{
	State.ClearBindings();
}

void FD3D11DynamicRHI::Shutdown() noexcept
{
	State.ClearBindings();
	if (State.LiveResources || State.LiveOutputs)
	{
		LogFailure(DTEXT("RHI shutdown with live resources or outputs"), E_UNEXPECTED);
		std::terminate();
	}

	if (State.Device)
	{
		try
		{
			const FLogCategoryBase Category(DTEXT("D3D11RHI"));
			DS_LOG(Category, ELogVerbosity::Log, DTEXT("RHI resource creations: vertexBuffers=%llu shaders=%llu pipelines=%llu"),
				static_cast<unsigned long long>(State.BufferCreations), static_cast<unsigned long long>(State.ShaderCreations),
				static_cast<unsigned long long>(State.PipelineCreations));
		}
		catch (...) {}
	}
	if (State.Context)
		State.Context->Flush();

	State.Context.Reset();
	State.Device.Reset();
}

void FD3D11DynamicRHI::RHISetViewPort(float MinX, float MinY, float MinZ, float MaxX, float MaxY, float MaxZ)
{
	State.Require();
	if (!std::isfinite(MinX) || !std::isfinite(MinY) || !std::isfinite(MinZ) || !std::isfinite(MaxX) ||
		!std::isfinite(MaxX) || !std::isfinite(MaxZ) || MinX < -32768 || MinY < -32768 || MaxX>32767 || MaxY>32767 ||
		MaxX <= MinX || MaxY <= MinY || MinZ < 0 || MaxZ>1 || MaxZ < MinZ)
		throw std::invalid_argument("Invalid viewport");

	const D3D11_VIEWPORT View{ MinX,MinY,MaxX - MinX,MaxY - MinY,MinZ,MaxZ };
	State.Context->RSSetViewports(1, &View);
}

void FD3D11DynamicRHI::RHISetVertexBuffer(FRHIVertexBuffer* Resource, uint32 Stream, uint32 Offset)
{
	State.Require();

	auto* Buffer = dynamic_cast<FD3D11VertexBuffer*>(Resource);
	if (!State.HasPipeline || !Buffer || &Buffer->Owner != &State || Stream != 0 || Offset > Buffer->GetSize())
		throw std::invalid_argument("Invalid M10 vertex binding");

	ID3D11Buffer* Native = Buffer->Buffer.Get();
	const UINT Stride = State.BoundStride;
	State.Context->IASetVertexBuffers(0, 1, &Native, &Stride, &Offset);
	State.BoundBufferSize = Buffer->GetSize();
	State.BoundOffset = Offset;
	State.HasVertex = true;
}

void FD3D11DynamicRHI::RHIDrawPrimitive(ERHIPrimitiveType Primitive, uint32 Base, uint32 Count, uint32 Instances)
{
	State.Require();

	if (!State.FrameOpen || !State.HasPipeline || !State.HasVertex || Primitive != State.Primitve)
		throw std::logic_error("Incomplete draw state");

	if (!Count || !Instances)
		return;

	const uint64 Vertices = Primitive == ERHIPrimitiveType::TriangleList ? uint64(Count) * 3 :
		Primitive == ERHIPrimitiveType::TriangleStrip ? uint64(Count) + 2 : uint64(Count) * 2;

	const uint64 Available = (State.BoundBufferSize - State.BoundOffset) / State.BoundStride;

	if (Vertices > (std::numeric_limits<UINT>::max)() || uint64(Base) + Vertices > Available)
		throw std::out_of_range("Draw exceeds vertex buffer");

	if (Instances == 1)
		State.Context->Draw(static_cast<UINT>(Vertices), Base);
	else
		State.Context->DrawInstanced(static_cast<UINT>(Vertices), Instances, Base, 0);
}

namespace
{
	class FD3D11RHIModule final : public IDynamicRHIModule
	{
		unsigned LiveDevices = 0;
	public:
		FDynamicRHI* CreateRHI() override
		{
			auto* Result = new FD3D11DynamicRHI();
			++LiveDevices;
			return Result;
		}

		void DestroyRHI(FDynamicRHI* RHI) noexcept override
		{
			if (RHI)
			{
				delete RHI;
				--LiveDevices;
			}
		}

		void ShutdownModule() noexcept override
		{
			if (LiveDevices)
			{
				LogFailure(DTEXT("Module unload with live RHI"), E_UNEXPECTED);
				std::terminate();
			}
		}
	};
}
IMPLEMENT_MODULE(FD3D11RHIModule, D3D11RHI)