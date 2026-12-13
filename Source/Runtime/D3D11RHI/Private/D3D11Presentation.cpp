#include "DynamicRHI.h"
#include "Logging/LogMacros.h"
#include "MISC/AssertionMacros.h"
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <chrono>
#include <thread>
#include <exception>
#include <stdexcept>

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
		ERHIPrimitiveType 
	};

	class FD3D11Presentation final : public IRHIPresentation
	{
		
		ComPtr<IDXGISwapChain1> SwapChain;
		ComPtr<ID3D11RenderTargetView> Target;

		uint32 Width = 0;
		uint32 Height = 0;

		bool Occluded = false;
		bool OnOwner() const noexcept
		{
			if (Owner == std::this_thread::get_id())
				return true;

			LogFailure(DTEXT("Render thread ownership"), E_UNEXPECTED);
			return false;
		}

		bool Check(HRESULT Result, const DCHAR* Operation) const noexcept
		{
			if (SUCCEEDED(Result))
				return true;
			LogFailure(Operation, Result, Device.Get());
			return false;
		}

		bool CreateTarget()
		{
			ComPtr<ID3D11Texture2D> Buffer;

			return Check(SwapChain->GetBuffer(0, IID_PPV_ARGS(Buffer.GetAddressOf())), DTEXT("GetBuffer")) &&
				Check(Device->CreateRenderTargetView(Buffer.Get(), nullptr, Target.ReleaseAndGetAddressOf()), DTEXT("CreateRTV"));
		}

	public:
		~FD3D11Presentation() override { ShutdownDevice(); }

		bool InitializeDevice() override
		{
			if (!OnOwner() || Device)
				return false;
			UINT Flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#ifndef NDEBUG
			Flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif

			const D3D_FEATURE_LEVEL Levels[] = { D3D_FEATURE_LEVEL::D3D_FEATURE_LEVEL_11_0 };
			auto Create = [&] {return D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, Flags,
				Levels, 1, D3D11_SDK_VERSION, Device.GetAddressOf(), nullptr, Context.GetAddressOf());};

			HRESULT Result = Create();

			if (Result == DXGI_ERROR_SDK_COMPONENT_MISSING && (Flags & D3D11_CREATE_DEVICE_DEBUG))
			{
				const FLogCategoryBase Category(DTEXT("D3D11RHI"));
				DS_LOG(Category, ELogVerbosity::Warning, DTEXT("Debug layer unavailable; retrying without it."));
				Context.Reset(); Device.Reset();
				Flags &= ~D3D11_CREATE_DEVICE_DEBUG;
				Result = Create();
			}

			if (!Check(Result, DTEXT("D3D11CreateDevice")))
				return false;

			check(Device.Get() && Context.Get());
			return Device.Get() && Context.Get();
		}

		bool CreateOutput(const FRHIOutputDesc& Desc) override
		{
			if (!OnOwner() || !Device || SwapChain || !Desc.NatvieWindow || !Desc.Width || !Desc.Height)
				return false;

			ComPtr<IDXGIDevice> DXGIDevice;
			ComPtr<IDXGIAdapter> Adapter;
			ComPtr<IDXGIFactory2> Factory;

			if (!Check(Device.As(&DXGIDevice), DTEXT("Query DXGI device")) ||
				!Check(DXGIDevice->GetAdapter(Adapter.GetAddressOf()), DTEXT("GetAdapter")) ||
				!Check(Adapter->GetParent(IID_PPV_ARGS(Factory.GetAddressOf())), DTEXT("GetFactory")))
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

			if (!Check(Factory->CreateSwapChainForHwnd(Device.Get(), Window, &Spec, nullptr, nullptr, SwapChain.GetAddressOf()), DTEXT("CreateSwapChainForHwnd")))
				return false;

			if (!Check(Factory->MakeWindowAssociation(Window, DXGI_MWA_NO_ALT_ENTER), DTEXT("MakeWindowAssociation")))
				return false;

			Width = Desc.Width;
			Height = Desc.Height;

			return CreateTarget();
		}

		FRHIPresentResult RenderFrame(const FRHIPresentFrame& Frame) override
		{
			FRHIPresentResult Result;
			if (!OnOwner() || !SwapChain || !Context)
				return Result;

			if (!Frame.Width || !Frame.Height)
			{
				Result.Status = ERHIPresentStatus::Suspended;
			}

			if (Frame.Width != Width || Frame.Height != Height)
			{
				Context->OMSetRenderTargets(0, nullptr, nullptr);
				Target.Reset();

				if (!Check(SwapChain->ResizeBuffers(0, Frame.Width, Frame.Height, DXGI_FORMAT_UNKNOWN, 0), DTEXT("ResizeBuffers")))
					return Result;

				Width = Frame.Width; Height = Frame.Height;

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
				if (!Check(Probe, DTEXT("Present visibility probe")))
					return Result;

				Occluded = false;
			}

			if (!Target)
				return Result;

			ID3D11RenderTargetView* View = Target.Get();
			Context->OMSetRenderTargets(1, &View, nullptr);
			Context->ClearRenderTargetView(View, Frame.ClearColor);
			const auto Begin = std::chrono::steady_clock::now();
			const HRESULT Presented = SwapChain->Present(Frame.VSync ? 1 : 0, 0);

			Result.PresentNanoseconds = static_cast<uint64>(std::chrono::duration_cast<std::chrono::nanoseconds>(
				std::chrono::steady_clock::now() - Begin).count());

			if (Presented == DXGI_STATUS_OCCLUDED)
			{
				Occluded = true;
				Result.Status = ERHIPresentStatus::Occluded;
			}
			else if (Check(Presented, DTEXT("Present")))
				Result.Status = ERHIPresentStatus::Presented;

			return Result;
		}

		void DestroyOutput() noexcept override
		{
			if (!OnOwner())
				std::terminate();
			if (Context)
				Context->ClearState();

			Target.Reset(); SwapChain.Reset();
			Width = Height = 0;
			Occluded = false;

			if (Context)
				Context->Flush();
		}

		void ShutdownDevice() noexcept override
		{
			DestroyOutput();
			Context.Reset();
			Device.Reset();
		}
	};

	class FD3D11RHIModule final : public IRHIPresentationModule
	{
		unsigned LivePresentations = 0;
	public:
		IRHIPresentation* CreatePresentation() override
		{
			auto* Result = new FD3D11Presentation();
			++LivePresentations;
			return Result;
		}

		void DestroyPresentation(IRHIPresentation* Presentation) noexcept override
		{
			if (Presentation)
			{
				delete Presentation;
				--LivePresentations;
			}
		}

		void ShutdownModule() noexcept override
		{
			if (LivePresentations)
			{
				LogFailure(DTEXT("Module unload with live presentation"), E_UNEXPECTED);
				std::terminate();
			}
		}
	};
}
IMPLEMENT_MODULE(FD3D11RHIModule, D3D11RHI)