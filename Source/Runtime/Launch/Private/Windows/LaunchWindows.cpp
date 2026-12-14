#include "Launch.h"
#include "EngineLoop.h"
#include "WindowedEngineServices.h"
#include "MISC/OutputDeviceRedirector.h"
#include <cstdio>
#include <cwchar>
#include <mutex>
#include <filesystem>
#include <stdexcept>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace
{
	std::filesystem::path GetTriangleShaderPath()
	{
		wchar_t Path[32768];
		const DWORD Length = GetModuleFileNameW(nullptr, Path, 32768);
		if (!Length || Length >= 32768)
			throw std::runtime_error("Unable to locate executable directory");

		return std::filesystem::path(Path).parent_path()/L"Shaders"/L"SimpleTriangle.hlsl";
	}

	class FWindowsLaunchOutput final : public FOutputDevice
	{
		FILE* File = nullptr;
		std::mutex Mutex;

	public:
		FWindowsLaunchOutput()
		{
			if (_wfopen_s(&File, L"DayStar.log", L"w, ccs=UTF-8") != 0)
				OutputDebugStringW(L"DayStar: unable to open DayStar.log in the working directory.\n");
		}
		~FWindowsLaunchOutput() override
		{
			if (File)
				std::fclose(File);
		}

		void Serialize(const DCHAR* Message, ELogVerbosity::Type, const FLogCategoryBase&) override
		{
			std::lock_guard<std::mutex> Lock(Mutex);
			OutputDebugStringW(Message);
			OutputDebugStringW(L"\n");
			if (File)
			{
				std::fputws(Message, File);
				std::fputws(L"\n", File);
				std::fflush(File);
			}
		}
	};

	struct FLaunchLogScope
	{
		FWindowsLaunchOutput Output;
		FOutputDeviceRedirector Redirector;
		FOutputDeviceRedirector* Previous = GLog;
		FLaunchLogScope()
		{
			Redirector.AddOutputDevice(&Output);
			GLog = &Redirector;
		}
		~FLaunchLogScope()
		{
			GLog = Previous;
		}
	};
}


int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR CmdLine,int)
{
	try
	{
		FLaunchLogScope LogScope;
		const auto ShaderPath = GetTriangleShaderPath();
		FWindowedEngineServices Services({}, 0, nullptr, ShaderPath.c_str());
		return GuardedMainWithServices(CmdLine, Services);
	}
	catch (...)
	{
		return static_cast<int32>(EEngineLoopError::PreparationFailed);
	}
}