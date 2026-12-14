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

namespace
{
	using Microsoft::WRL::ComPtr;

	void LogFailure(const DCHAR* Operation, HRESULT Result, ID3D11Device* Device = nullptr)
	{
		try
		{
			const FLogCategoryBase Category(DTEXT("D3D11RHI"));
			const HRESULT Reason = Device ? Device->GetDeviceRemovedReason() : S_OK;

			DS_LOG(Category, ELogVerbosity::Error, DTEXT("%s failed: HRESULT = 0x%08X, device reason = 0x%08X"),
				Operation, static_cast<unsigned>(Result), static_cast<unsigned>(Reason));
		}
		catch (...) {}
	}

	struct FD3D11State
	{
		const std::thread::id Owner = std::this_thread::get_id();
		ComPtr<ID3D11Device> Device;
		ComPtr<ID3D11DeviceContext> Context;
		uint32 LiveResources = 0;
		uint32 LiveOutputs = 0;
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

	class FD3D11Presentation final : public IRHIPresentation
	{
		FD3D11State& State;
		ComPtr<IDXGISwapChain1> SwapChain;
		ComPtr<ID3D11RenderTargetView> Target;

		uint32 Width = 0;
		uint32 Height = 0;

		bool Occluded = false;
		bool CreateTarget()
		{
			ComPtr<ID3D11Texture2D> Buffer;
			return State.Check(SwapChain->GetBuffer(0, IID_PPV_ARGS(Buffer.GetAddressOf())), DTEXT("GetBuffer")) &&
				State.Check(State.Device->CreateRenderTargetView(Buffer.Get(), nullptr, Target.ReleaseAndGetAddressOf()), DTEXT("CreateRTV"));
		}

	public:
		explicit FD3D11Presentation(FD3D11State& In)
			:State(In)
		{
			State.Require();
			++State.LiveOutputs;
		}

		~FD3D11Presentation() override
		{
			DestroyOutput();
			--State.LiveOutputs;
		}

		bool BelongsTo(const FD3D11State& In) const noexcept
		{
			return &State == &In;
		}

		bool CreateOutput(const FRHIOutputDesc& Desc)
		{
			if (!State.OnOwner() || !State.Device || SwapChain || !Desc.NatvieWindow || !Desc.Width || !Desc.Height)
				return false;

			ComPtr<IDXGIDevice> DXGIDevice;
			ComPtr<IDXGIAdapter> Adapter;
			ComPtr<IDXGIFactory2> Factory;

			if (!State.Check(State.Device.As(&DXGIDevice), DTEXT("Query DXGI device")) ||
				!State.Check(DXGIDevice->GetAdapter(Adapter.GetAddressOf()), DTEXT("GetAdapter")) ||
				!State.Check(Adapter->GetParent(IID_PPV_ARGS(Factory.GetAddressOf())), DTEXT("GetFactory")))
				return false;

			DXGI_SWAP_CHAIN_DESC1 Spec{};
			Spec.Width = Desc.Width;
			Spec.Height = Desc.Height;
			Spec.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
			Spec.SampleDesc.Count = 1;
			Spec.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
			Spec.BufferCount = 2;
			Spec.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
			Spec.Scaling = DXGI_SCALING_STRETCH;
			Spec.AlphaMode = DXGI_ALPHA_MODE_IGNORE;

			HWND Window = static_cast<HWND>(Desc.NatvieWindow);

			if (!State.Check(Factory->CreateSwapChainForHwnd(State.Device.Get(), Window, &Spec, nullptr, nullptr, SwapChain.GetAddressOf()), DTEXT("CreateSwapChainForHwnd")))
				return false;

			if (!State.Check(Factory->MakeWindowAssociation(Window, DXGI_MWA_NO_ALT_ENTER), DTEXT("MakeWindowAssociation")))
				return false;

			Width = Desc.Width;
			Height = Desc.Height;

			return CreateTarget();
		}

		FRHIPresentResult BeginFrame(const FRHIPresentFrame& Frame) override
		{
			FRHIPresentResult Result;

			if (!State.OnOwner() || !SwapChain || !State.Context || State.FrameOpen)
				return Result;

			if (!Frame.Width || !Frame.Height)
			{
				Result.Status = ERHIPresentStatus::Suspended;
				return Result;
			}

			if (Frame.Width != Width || Frame.Height != Height)
			{
				State.Context->OMSetRenderTargets(0, nullptr, nullptr);
				Target.Reset();

				if (!State.Check(SwapChain->ResizeBuffers(0, Frame.Width, Frame.Height, DXGI_FORMAT_UNKNOWN, 0), DTEXT("ResizeBuffers")))
					return Result;

				Width = Frame.Width;
				Height = Frame.Height;

				if (!CreateTarget())
					return Result;

				Result.Resized = true;
			}

			if (Occluded)
			{
				const HRESULT Probe = SwapChain->Present(0, DXGI_PRESENT_TEST);
				if (Probe == DXGI_STATUS_OCCLUDED)
				{
					Result.Status = ERHIPresentStatus::Occluded;
				}
				if (!State.Check(Probe, DTEXT("Present visibility probe")))
					return Result;

				Occluded = false;
			}

			if (!Target)
				return Result;

			ID3D11RenderTargetView* View = Target.Get();
			State.Context->OMSetRenderTargets(1, &View, nullptr);
			State.Context->ClearRenderTargetView(View, Frame.ClearColor);
			State.FrameOpen = true;

			Result.Status = ERHIPresentStatus::Ready;
			return Result;

		}

		FRHIPresentResult Present(bool VSync) override
		{
			FRHIPresentResult Result;
			if (!State.OnOwner() || !SwapChain || !State.FrameOpen)
				return Result;
			State.FrameOpen = false;
			const auto Begin = std::chrono::steady_clock::now();
			const HRESULT Presented = SwapChain->Present(VSync ? 1 : 0, 0);
			Result.PresentNanoseconds = static_cast<uint64>(std::chrono::duration_cast<std::chrono::nanoseconds>(
				std::chrono::steady_clock::now() - Begin).count());

			if (Presented == DXGI_STATUS_OCCLUDED)
			{
				Occluded = true;
				Result.Status = ERHIPresentStatus::Occluded;
			}
			else if (State.Check(Presented, DTEXT("Present")))
				Result.Status = ERHIPresentStatus::Presented;

			return Result;
		}

		void DestroyOutput() noexcept override
		{
			if (!State.OnOwner())
				std::terminate();
			State.ClearBindings();
			Target.Reset();
			SwapChain.Reset();
			Width = Height = 0;
			Occluded = false;

			if (State.Context)
				State.Context->Flush();
		}
	};

	class FD3D11DynamicRHI final : public FDynamicRHI
	{
		FD3D11State State;
	public:
		~FD3D11DynamicRHI() override
		{
			Shutdown();
		}

		void Init() override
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

		void RHIClearBindings() noexcept override
		{
			State.ClearBindings();
		}

		void Shutdown() noexcept override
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

		IRHIPresentation* RHICreatePresentation(const FRHIOutputDesc& Desc) override
		{
			State.Require();
			if (State.LiveOutputs)
				throw std::logic_error("M10 supports one active output per device");

			auto Output = std::make_unique<FD3D11Presentation>(State);
			if (!Output->CreateOutput(Desc))
				return nullptr;
			return Output.release();
		}

		void RHIDestroyPresentation(IRHIPresentation* Output) noexcept override
		{
			State.RequireNoexcept();
			if (!Output)
				return;

			auto* Native = dynamic_cast<FD3D11Presentation*>(Output);
			if (!Native || !Native->BelongsTo(State))
				std::terminate();
			delete Native;
		}

		FRHIVertexBuffer* RHICreateVertexBuffer(uint32 Size, uint32 Usage, const void* Data)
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

		FRHIShader* RHICreateShader(ERHIShaderStage Stage, const DCHAR* File, const char* Entry) override
		{
			State.Require();

			if (!File || !*File || !Entry || !*Entry || (Stage != ERHIShaderStage::Vertex && Stage != ERHIShaderStage::Pixel))
				throw std::invalid_argument("Invalid shader description");

			auto Shader = std::make_unique<FD3D11Shader>(State, Stage);

			UINT Flags = D3DCOMPILE_ENABLE_STRICTNESS;
#ifndef NDEBUG
			Flags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#else
			Flags |= D3DCOMPILE_OPTIMIZATION_LEVEL3;
#endif
			ComPtr<ID3DBlob> Errors;
			const HRESULT Compiled = D3DCompileFromFile(File, nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, Entry,
				Stage == ERHIShaderStage::Vertex ? "vs_5_0" : "ps_5_0", Flags, 0,
				Shader->Bytecode.GetAddressOf(), Errors.GetAddressOf());

			if (Errors || FAILED(Compiled))
			{
				const FLogCategoryBase Category(DTEXT("D3D11Shader"));
				const ELogVerbosity::Type Level = FAILED(Compiled) ? ELogVerbosity::Error : ELogVerbosity::Warning;
				DS_LOG(Category, Level,
					DTEXT("Shader file: %s; entry: %hs"), File, Entry);

				if (Errors)
				{
					const std::string Text(static_cast<const char*>(Errors->GetBufferPointer()), Errors->GetBufferSize());
					DS_LOG(Category, Level, DTEXT("%hs"), Text.c_str());
				}
			}

			if (!State.Check(Compiled, DTEXT("D3DCompileFromFile")))
				return nullptr;

			const void* Bytes = Shader->Bytecode->GetBufferPointer();
			const SIZE_T Size = Shader->Bytecode->GetBufferSize();
			const HRESULT Created = Stage == ERHIShaderStage::Vertex
				? State.Device->CreateVertexShader(Bytes, Size, nullptr, Shader->Vertex.GetAddressOf())
				: State.Device->CreatePixelShader(Bytes, Size, nullptr, Shader->Pixel.GetAddressOf());

			if (!State.Check(Created, DTEXT("CreateShader")))
				return nullptr;
			if (Stage == ERHIShaderStage::Pixel)
				Shader->Bytecode.Reset();

			++State.ShaderCreations;
			return Shader.release();
		}

		FRHIGraphicsPipeline* RHICreateGraphicsPipeline(const FRHIGraphicsPipelineDesc& Desc) override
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
			default :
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

			if(!State.Check(State.Device->CreateInputLayout(Elements,Desc.ElementCount,VS->Bytecode->GetBufferPointer(),
				VS->Bytecode->GetBufferSize(),Pipeline->Layout.GetAddressOf()),DTEXT("CreateInputLayout")))
				return nullptr;

			D3D11_RASTERIZER_DESC Raster{};
			Raster.FillMode = D3D11_FILL_SOLID;
			Raster.CullMode = D3D11_CULL_NONE;
			Raster.DepthClipEnable = TRUE;

			if (!State.Check(State.Device->CreateRasterizerState(&Raster, Pipeline->Rasterizer.GetAddressOf()), DTEXT("CreateRasterizer")))
				return nullptr;

			D3D11_DEPTH_STENCIL_DESC Depth{};
			Depth.DepthEnable = FALSE;
			Depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
			Depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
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

		void RHISetGraphicsPipeline(FRHIGraphicsPipeline* Resource) override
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
			C->OMSetDepthStencilState(Pipeline->DepthStencil.Get(),0);
			C->OMSetBlendState(nullptr, nullptr, 0xffffffff);

			State.BoundStride = Pipeline->GetVertexStride();
			State.Primitve = Pipeline->GetPrimitiveType();
			State.HasPipeline = true;
			State.HasVertex = false;
		}

		void RHISetViewPort(float MinX, float MinY, float MinZ, float MaxX, float MaxY, float MaxZ) override
		{
			State.Require();
			if (!std::isfinite(MinX) || !std::isfinite(MinY) || !std::isfinite(MinZ) || !std::isfinite(MaxX) ||
				!std::isfinite(MaxX) || !std::isfinite(MaxZ) || MinX < -32768 || MinY < -32768 || MaxX>32767 || MaxY>32767 ||
				MaxX <= MinX || MaxY <= MinY || MinZ < 0 || MaxZ>1 || MaxZ < MinZ)
				throw std::invalid_argument("Invalid viewport");

			const D3D11_VIEWPORT View{ MinX,MinY,MaxX - MinX,MaxY - MinY,MinZ,MaxZ };
			State.Context->RSSetViewports(1, &View);
		}

		void RHISetVertexBuffer(FRHIVertexBuffer* Resource, uint32 Stream, uint32 Offset) override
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

		void RHIDrawPrimitive(ERHIPrimitiveType Primitive, uint32 Base, uint32 Count, uint32 Instances) override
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
	};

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