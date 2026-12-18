#include "HAL/PlatformProcess.h"
#include "Logging/LogMacros.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace
{ 
	void ReportEventError(const DCHAR* Operation) noexcept
	{
		const DWORD Code = GetLastError();

		try
		{
			const FLogCategoryBase Log(DTEXT("WindowsEvent"));
			DS_LOG(Log, ELogVerbosity::Error, DTEXT("%s failed : %u"), Operation, unsigned(Code));
		}
		catch(...){}
	}

	class FWindowsEvent final : public FPlatformEvent
	{
		HANDLE Handle;
		void* NativeWaitHandle() const noexcept override
		{
			return Handle;
		}
	public:
		explicit FWindowsEvent(EEventResetMode Mode)
			:Handle(CreateEventW(nullptr, Mode == EEventResetMode::ManualReset, FALSE, nullptr))
		{ }
		~FWindowsEvent() override
		{
			if (Handle)
				CloseHandle(Handle);
		}

		bool Valid()const noexcept
		{
			return Handle != nullptr;
		}

		bool Trigger() noexcept override
		{
			if (SetEvent(Handle))
				return true;
			ReportEventError(DTEXT("SetEvent"));
			return false;
		}

		bool Reset() noexcept override
		{
			if (ResetEvent(Handle))
				return true;
			ReportEventError(DTEXT("ResetEvent"));
			return false;
		}

		EEventWaitResult Wait(uint32 TimeoutMs) noexcept override
		{
			switch (WaitForSingleObject(Handle, TimeoutMs))
			{
			case WAIT_OBJECT_0:
				return EEventWaitResult::Signaled;
			case WAIT_TIMEOUT :
				return EEventWaitResult::Timeout;
			default:
				ReportEventError(DTEXT("WaitForSingleObject"));
				return EEventWaitResult::Failed;
			}
		}
	};
}

std::shared_ptr<FPlatformEvent> FPlatformProcess::CreateSynchEvent(EEventResetMode Mode) noexcept
{
	try
	{
		auto Event = std::make_shared<FWindowsEvent>(Mode);
		if (Event->Valid())
			return Event;

		ReportEventError(DTEXT("CreateEventW"));
	}
	catch(...){}

	return {};
}