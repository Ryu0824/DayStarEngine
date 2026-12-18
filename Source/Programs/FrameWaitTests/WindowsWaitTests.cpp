#include "PlatformApplication.h"
#include "HAL/PlatformProcess.h"
#include "CoreGlobals.h"
#include <thread>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// Exercise the real Win32 owner-thread message queue without a rendering window.
int main()
{
	auto App = CreatePlatformApplication();
	auto Exit = GetEngineExitEvent();
	auto Done = FPlatformProcess::CreateSynchEvent(EEventResetMode::AutoReset);
	if (!App || !Exit || !Done) return 1;
	FPlatformEvent* Signals[] = { Exit.get(), Done.get() };
	App->PumpMessages(0);
	if (!PostThreadMessageW(GetCurrentThreadId(), WM_APP + 7, 0, 0)) return 2;
	if (App->WaitForEventsOrSignals(Signals, 2, 2000).Reason != EApplicationWake::Message) return 3;
	App->PumpMessages(0);
	if (!Done->Trigger()) return 4;
	auto Wake = App->WaitForEventsOrSignals(Signals, 2, 2000);
	if (Wake.Reason != EApplicationWake::Signal || Wake.Index != 1) return 5;
	std::thread Stop([] { RequestEngineExit(); });
	for (int I = 0; I < 8; ++I)
	{
		Wake = App->WaitForEventsOrSignals(Signals, 2, 2000);
		if (Wake.Reason != EApplicationWake::Message) break;
		App->PumpMessages(0);
	}
	Stop.join();
	return Wake.Reason == EApplicationWake::Signal && Wake.Index == 0 ? 0 : 6;
}
