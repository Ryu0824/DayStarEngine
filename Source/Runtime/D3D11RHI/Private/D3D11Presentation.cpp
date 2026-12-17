#include "Stats/Stats.h"
#include "D3D11RHIPrivate.h"

class FD3D11Presentation final : public IRHIPresentation
{
	FD3D11State& State;
	ComPtr<IDXGISwapChain1> SwapChain;
	ComPtr<ID3D11RenderTargetView> Target;
	ComPtr<ID3D11DepthStencilView> Depth;

	uint32 Width = 0;
	uint32 Height = 0;

	bool Occluded = false;
	bool CreateTarget()
	{
		ComPtr<ID3D11Texture2D> Buffer;
		if (!(State.Check(SwapChain->GetBuffer(0, IID_PPV_ARGS(Buffer.GetAddressOf())), DTEXT("GetBuffer")) &&
			State.Check(State.Device->CreateRenderTargetView(Buffer.Get(), nullptr, Target.ReleaseAndGetAddressOf()), DTEXT("CreateRTV"))))
			return false;

		D3D11_TEXTURE2D_DESC Color{};
		Buffer->GetDesc(&Color);
		D3D11_TEXTURE2D_DESC Spec{};
		Spec.Width = Color.Width;
		Spec.Height = Color.Height;
		Spec.SampleDesc = Color.SampleDesc;
		Spec.ArraySize = Spec.MipLevels = 1;
		Spec.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
		Spec.BindFlags = D3D11_BIND_DEPTH_STENCIL;
		ComPtr<ID3D11Texture2D> Texture;
		if (!State.Check(State.Device->CreateTexture2D(&Spec, nullptr, Texture.GetAddressOf()), DTEXT("CreateDepth")) ||
			!State.Check(State.Device->CreateDepthStencilView(Texture.Get(), nullptr, Depth.ReleaseAndGetAddressOf()), DTEXT("CreateDSV")))
			return false;

		++State.DepthCreations;
		DS_STAT_INC(DepthBufferCreates);
		return true;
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
			Depth.Reset();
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
		State.Context->ClearDepthStencilView(Depth.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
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
		Depth.Reset();
		Target.Reset();
		SwapChain.Reset();
		Width = Height = 0;
		Occluded = false;

		if (State.Context)
			State.Context->Flush();
	}
};

IRHIPresentation* FD3D11DynamicRHI::RHICreatePresentation(const FRHIOutputDesc& Desc)
{
	State.Require();
	if (State.LiveOutputs)
		throw std::logic_error("M10 supports one active output per device");

	auto Output = std::make_unique<FD3D11Presentation>(State);
	if (!Output->CreateOutput(Desc))
		return nullptr;
	return Output.release();
}

void FD3D11DynamicRHI::RHIDestroyPresentation(IRHIPresentation* Output) noexcept
{
	State.RequireNoexcept();
	if (!Output)
		return;

	auto* Native = dynamic_cast<FD3D11Presentation*>(Output);
	if (!Native || !Native->BelongsTo(State))
		std::terminate();
	delete Native;
}