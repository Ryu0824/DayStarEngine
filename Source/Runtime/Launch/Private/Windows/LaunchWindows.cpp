#include "Launch.h"
#include "EngineLoop.h"
#include "WindowedEngineServices.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR CmdLine,int)
{
	try
	{
		FWindowedEngineServices Services;
		return GuardedMainWithServices(CmdLine, Services);
	}
	catch (...)
	{
		return static_cast<int32>(EEngineLoopError::PreparationFailed);
	}
}