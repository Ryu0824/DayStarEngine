#include "PlatformApplication.h"
#include "HAL/PlatformEvent.h"
#include "Logging/LogMacros.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <array>
#include <cmath>
#include <exception>
#include <stdexcept>
#include <thread>

struct FWindowsEventAccess
{
	static HANDLE Get(const FPlatformEvent& Event) noexcept
	{
		return Event.NativeWaitHandle();
	}
};

namespace
{
	constexpr wchar_t ClassName[] = L"DayStarEngineM8Window";

	struct FInputEvent
	{
		UINT Message;
		int32 A;
		int32 B;
		bool Repeat;
	};

	struct FWindowEvents
	{
		std::array<FInputEvent, 256>Input{};
		size_t Count = 0;
		bool Close = false, Resize = false, Minimized = false, Failed = false, Overflow = false;
		uint32 Width = 0, Height = 0;

		void Push(FInputEvent Event) noexcept
		{
			if (Count < Input.size())
				Input[Count++] = Event;
			else
				Overflow = true;
		}
	};

	void LogFailure(const DCHAR* Operation) noexcept
	{
		const DWORD Error = GetLastError();

		try
		{
			const FLogCategoryBase Category(DTEXT("ApplicationCore"));
			DS_LOG(Category, ELogVerbosity::Error, DTEXT("%s failed (Win32=%lu)"), Operation, Error);
		}
		catch (...) {}
	}

	class FWindowsWindow final : public FGenericWindow
	{
	public:
		explicit FWindowsWindow(std::shared_ptr<FWindowEvents> InEvents)
			: Events(std::move(InEvents)), Owner(std::this_thread::get_id())
		{
		}

		~FWindowsWindow() override
		{
			Destroy();
		}

		bool Create(const FGenericWindowDefinition& Def)
		{
			RequireOwner();
			if (!std::isfinite(Def.width) || !std::isfinite(Def.Height) ||
				Def.width < 1 || Def.Height < 1 || Def.width>16384 || Def.Height>16384 || !Def.Title)
				return false;

			const DWORD Style = Def.bHasOSWindowBorder ? WS_OVERLAPPEDWINDOW : WS_POPUP;

			RECT Rect{ 0,0,static_cast<LONG>(Def.width),static_cast<LONG>(Def.Height) };

			if (!AdjustWindowRectEx(&Rect, Style, FALSE, 0))
			{
				LogFailure(DTEXT("AdjustWindowRectEx"));
				return false;
			}
			HWND Created = CreateWindowExW(0, ClassName, Def.Title, Style,
				CW_USEDEFAULT, CW_USEDEFAULT, Rect.right - Rect.left, Rect.bottom - Rect.top,
				nullptr, nullptr, GetModuleHandleW(nullptr), this);

			if (!Created)
			{
				LogFailure(DTEXT("CreateWindowExW"));
				return false;
			}
			Handle = Created;
			return true;
		}

		void Show() override
		{
			RequireOwner();
			if (Handle)
				ShowWindow(Handle, SW_SHOW);
		}

		void Hide() override
		{
			RequireOwner();
			if (Handle)
				ShowWindow(Handle, SW_HIDE);
		}

		void* GetOSWindowHandle() const override
		{
			RequireOwner();
			return Handle;
		}

		void Destroy() override
		{
			if (Owner != std::this_thread::get_id())
				std::terminate();

			if (Handle && !DestroyWindow(Handle))
			{
				LogFailure(DTEXT("DestroyWindow"));
				std::terminate();
			}
		}

		static LRESULT CALLBACK Procedure(HWND H, UINT M, WPARAM W, LPARAM L) noexcept
		{
			auto* Self = reinterpret_cast<FWindowsWindow*>(GetWindowLongPtrW(H, GWLP_USERDATA));

			if (M == WM_NCCREATE)
			{
				Self = static_cast<FWindowsWindow*>(reinterpret_cast<CREATESTRUCTW*>(L)->lpCreateParams);
				SetLastError(0);
				if (!SetWindowLongPtrW(H, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(Self)) && GetLastError())
					return FALSE;
				Self->Handle = H;
			}
			if (!Self)
				return DefWindowProcW(H, M, W, L);

			auto& E = *Self->Events;

			switch (M)
			{
			case WM_CLOSE:
				E.Close = true;
				return 0;
			case WM_SIZE:
				E.Width = LOWORD(L);
				E.Height = HIWORD(L);
				E.Minimized = W == SIZE_MINIMIZED;
				E.Resize = true;
				return 0;
			case WM_KEYDOWN:
			case WM_KEYUP:
			case WM_SYSKEYDOWN:
			case WM_SYSKEYUP:
				E.Push({ M,static_cast<int32>(W),0,(M == WM_KEYDOWN || M == WM_SYSKEYDOWN) && (static_cast<ULONG_PTR>(L) & (ULONG_PTR(1) << 30)) != 0 });
				break;
			case WM_LBUTTONDOWN:
			case WM_LBUTTONUP:
			case WM_RBUTTONDOWN:
			case WM_RBUTTONUP:
				E.Push({ M,GET_X_LPARAM(L),GET_Y_LPARAM(L),false });
				break;
			case WM_PAINT:
			{
				PAINTSTRUCT Paint{};
				HDC DC = BeginPaint(H, &Paint);
				if (DC)
					FillRect(DC, &Paint.rcPaint, GetSysColorBrush(COLOR_WINDOW));
				EndPaint(H, &Paint);
				return 0;
			}
			case WM_NCDESTROY:
				Self->Handle = nullptr;
				E.Close = true;
				SetWindowLongPtrW(H, GWLP_USERDATA, 0);
				break;
			}

			return DefWindowProcW(H, M, W, L);
		}

	private:
		void RequireOwner() const
		{
			if (Owner != std::this_thread::get_id())
				throw std::logic_error("Window accessed from wrong thread");
		}

		std::shared_ptr<FWindowEvents> Events;
		const std::thread::id Owner;
		HWND Handle = nullptr;

	};

	class FWindowsApplication final :public FGenericApplication
	{
	public:
		FWindowsApplication()
			:Owner(std::this_thread::get_id()), Events(std::make_shared<FWindowEvents>())
		{
			WNDCLASSW Class{};
			Class.lpfnWndProc = FWindowsWindow::Procedure;
			Class.hInstance = GetModuleHandleW(nullptr);
			Class.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
			Class.lpszClassName = ClassName;
			if (!RegisterClassW(&Class))
			{
				LogFailure(DTEXT("RegisterClassW"));
				throw std::runtime_error("Window class registration failed");
			}
		}

		~FWindowsApplication() override
		{
			if (Owner != std::this_thread::get_id())
				std::terminate();
			if (Window)
				Window->Destroy();

			Window.Reset();

			if (!UnregisterClassW(ClassName, GetModuleHandleW(nullptr)))
			{
				LogFailure(DTEXT("UnregisterClassW"));
				std::terminate();
			}
		}

		TSharedPtr<FGenericWindow> MakeWindow(const FGenericWindowDefinition& Def) override
		{
			RequireOnwer();
			if (Window)
				return{};
			TSharedPtr<FWindowsWindow> NewWindow = MakeShared<FWindowsWindow>(Events);
			if (!NewWindow->Create(Def))
				return{};

			Window = NewWindow;

			return Window;
		}

		void SetMessageHandler(const TSharedPtr<FGenericApplicationMessageHandler>& Handler) override
		{
			RequireOnwer();
			FGenericApplication::SetMessageHandler(Handler);
		}

		bool HasFailed() const noexcept override
		{
			return Events->Failed;
		}

		FApplicationWaitResult WaitForEventsOrSignals(FPlatformEvent* const* Signals, uint32 Count, uint32 TimeoutMs) override
		{
			RequireOnwer();
			HANDLE Handles[MAXIMUM_WAIT_OBJECTS - 1];
			if (!Signals || !Count || Count >= MAXIMUM_WAIT_OBJECTS)
				return{};

			for (uint32 I = 0;I < Count;++I)
			{
				if (!Signals[I])
					return{};
				Handles[I] = FWindowsEventAccess::Get(*Signals[I]);

				if (!Handles[I])
					return{};

				for (uint32 J = 0;J < I;++J)
					if (Handles[J] == Handles[I])
						return{};
			}
			const DWORD Result = MsgWaitForMultipleObjectsEx(Count, Handles, TimeoutMs, QS_ALLINPUT, MWMO_INPUTAVAILABLE);

			if (Result == WAIT_TIMEOUT)
				return { EApplicationWake::Timeout };
			if (Result == WAIT_OBJECT_0 + Count)
				return { EApplicationWake::Message };
			if (Result < WAIT_OBJECT_0 + Count)
				return { EApplicationWake::Signal,static_cast<uint32>(Result - WAIT_OBJECT_0) };

			Events->Failed = true;
			LogFailure(DTEXT("WaitForEventsOrSignals"));
			return {};
		}

		void WaitForEvents(uint32 TimeoutMs) override
		{
			RequireOnwer();
			if (MsgWaitForMultipleObjectsEx(0, nullptr, TimeoutMs, QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_FAILED)
			{
				Events->Failed = true;
				LogFailure(DTEXT("MsgWaitForMultipleObjectsEx"));
			}
		}

		void PumpMessages(float) override
		{
			RequireOnwer();
			MSG Message{};

			for (unsigned I = 0;I < 256 && PeekMessageW(&Message, nullptr, 0, 0, PM_REMOVE);++I)
			{
				if (Message.message == WM_QUIT)
				{
					Events->Close = true;
					continue;
				}

				TranslateMessage(&Message);
				DispatchMessageW(&Message);
			}

			const auto Handler = MessageHandler;
			const auto Batch = *Events;

			Events->Count = 0;
			Events->Close = false;
			Events->Resize = false;
			Events->Overflow = false;

			if (Batch.Overflow)
			{
				const FLogCategoryBase Category(DTEXT("ApplicationCore"));
				DS_LOG(Category, ELogVerbosity::Warning, DTEXT("Input batch overflow; some key/mouse events dropped"));
			}

			if (!Handler)
				return;
			if (Batch.Close)
				Handler->OnWindowClose();
			if (Batch.Resize)
				Handler->OnWindowResized(Batch.Width, Batch.Height, Batch.Minimized);

			for (size_t I = 0;I < Batch.Count;++I)
			{
				const auto& E = Batch.Input[I];
				switch (E.Message)
				{
				case WM_KEYDOWN:
				case WM_SYSKEYDOWN:
					Handler->OnKeyDown(E.A, 0, E.Repeat);
					break;
				case WM_KEYUP:
				case WM_SYSKEYUP:
					Handler->OnKeyUp(E.A, 0, E.Repeat);
					break;
				case WM_LBUTTONDOWN:
				case WM_RBUTTONDOWN:
					Handler->OnMouseDown(E.A, E.B, E.Message == WM_LBUTTONDOWN ? 0 : 1);
					break;
				case WM_LBUTTONUP:
				case WM_RBUTTONUP:
					Handler->OnMouseUp(E.A, E.B, E.Message == WM_LBUTTONUP ? 0 : 1);
					break;
				}
			}
		}
	private:
		void RequireOnwer() const
		{
			if (Owner != std::this_thread::get_id())
				throw std::logic_error("Application accessed from wrong thread");
		}
		const std::thread::id Owner;
		std::shared_ptr<FWindowEvents> Events;
		TSharedPtr<FGenericWindow> Window;
	};
}

TSharedPtr<FGenericApplication> CreatePlatformApplication()
{
	return MakeShared<FWindowsApplication>();
}