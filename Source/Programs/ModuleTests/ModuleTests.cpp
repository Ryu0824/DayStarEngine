#include "Modules/ModuleManager.h"
#include "HAL/PlatformProcess.h"
#include <windows.h>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>
#include <utility>

#define REQUIRE(Expression) do { if (!(Expression)) throw std::runtime_error(#Expression);} while(false)
namespace
{
	std::vector<std::pair<int, int>> Events;
	bool ReentryOK = true;
	const DCHAR* Names[] = { DTEXT("M5GoodA.dll"), DTEXT("M5GoodB.dll"),
		DTEXT("M5Missing.dll"), DTEXT("M5Null.dll"), DTEXT("M5Startup.dll"),
		DTEXT("M5Version.dll"), DTEXT("M5Create.dll") };

	void Observe(int Id, int Event)
	{
		Events.emplace_back(Id, Event);
		if (Event == 2 || Event == 3)
		{
			auto& Manager = FModuleManager::Get();
			EModuleError Error = EModuleError::None;
			ReentryOK &= Manager.GetModule(Names[Id]) == nullptr;
			ReentryOK &= Manager.LoadModule(DTEXT("M5GoodA.dll"), &Error) == nullptr;
			ReentryOK &= Error == EModuleError::Busy;
			ReentryOK &= !Manager.UnloadModule(Names[Id], &Error) && Error == EModuleError::Busy;
			ReentryOK &= !Manager.UnloadAllModules(&Error) & Error == EModuleError::Busy;
		}
	}

	struct FPin
	{
		void* Handle;
		explicit FPin(const DCHAR* Name) : Handle(FPlatformProcess::GetDllHandle(Name))
		{
			REQUIRE(Handle);
			auto Set = reinterpret_cast<void (*)(void(*)(int, int)) noexcept>(
				FPlatformProcess::GetDllExport(Handle, "SetObserver"));
			if (!Set)
			{
				FPlatformProcess::FreeDllHandle(Handle);
				Handle = nullptr;
			}
			REQUIRE(Set);
			Set(Observe);
		}
		~FPin()
		{
			FPlatformProcess::FreeDllHandle(Handle);
		}
	};

	void VerifyEvents(std::initializer_list<std::pair<int, int>> Expected)
	{
		REQUIRE((Events == std::vector<std::pair<int, int>>(Expected)));
	}
}

int main()
{
	auto& Manager = FModuleManager::Get();

	try
	{
		Events.reserve(256);
		EModuleError Error = EModuleError::None;
		REQUIRE(!Manager.LoadModule(nullptr, &Error) && Error == EModuleError::InvalidName);
		REQUIRE(!Manager.LoadModule(DTEXT("../Core.dll"), &Error) && Error == EModuleError::InvalidName);
		REQUIRE(!Manager.LoadModule(DTEXT("M5Absent.dll"), &Error) && Error == EModuleError::OpenFailed);
		REQUIRE(!Manager.UnloadModule(DTEXT("M5Absent.dll"), &Error) && Error == EModuleError::NotFound);

		{
			FPin A(Names[0]), B(Names[1]);
			auto* First = Manager.LoadModule(Names[0], &Error);
			REQUIRE(First && Error == EModuleError::None);
			REQUIRE(Manager.LoadModule(DTEXT("m5gooda.DLL")) == First);
			REQUIRE(!Manager.GetModule(DTEXT("M5Good.dll")));
			auto* Second = Manager.LoadModule(Names[1]);
			REQUIRE(Second && Second != First);
			REQUIRE(Manager.UnloadModule(Names[1]));
			REQUIRE(Manager.GetModule(Names[0]) == First && !Manager.GetModule(Names[1]));
			REQUIRE(!Manager.UnloadModule(Names[1], &Error) && Error == EModuleError::NotFound);
			REQUIRE(Manager.UnloadModule(Names[0]));
			VerifyEvents({ { 0,1 },{ 0,2 },{ 1,1 },{ 1,2 },{ 1,3 },{ 1,4 },{ 0,3 },{ 0,4 } });
			Events.clear();
			REQUIRE(Manager.LoadModule(Names[0]));
			REQUIRE(Manager.LoadModule(Names[1]));
			REQUIRE(Manager.UnloadAllModules());
			VerifyEvents({ { 0,1 },{ 0,2 },{ 1,1 },{ 1,2 },{ 1,3 },{ 1,4 },{ 0,3 },{ 0,4 } });
		}
		REQUIRE(!GetModuleHandleW(Names[0]) && !GetModuleHandleW(Names[1]));

		REQUIRE(Manager.LoadModule(Names[0]));
		REQUIRE(Manager.UnloadModule(Names[0]));
		REQUIRE(!GetModuleHandleW(Names[0]));

		const EModuleError Failures[] = { EModuleError::MissingExport, EModuleError::CreationFailed,
		EModuleError::StartupFailed,EModuleError::IncompatibleVersion,EModuleError::CreationFailed };

		for (int Id = 2;Id < 7;++Id)
		{
			Events.clear();
			{
				FPin Pin(Names[Id]);

				for (int Attempt = 0;Attempt < 2;++Attempt)
				{
					REQUIRE(!Manager.LoadModule(Names[Id], &Error) && Error == Failures[Id - 2]);
					REQUIRE(!Manager.GetModule(Names[Id]));
				}
				if (Id == 4)
					VerifyEvents({ { 4,1 },{ 4,2 },{ 4,3 },{ 4,4 },{ 4,1 },{ 4,2 },{ 4,3 },{ 4,4 } });
				else
					REQUIRE(Events.empty());
			}
			REQUIRE(!GetModuleHandleW(Names[Id]));
		}
		bool ThreadOK = false;
		std::thread worker([&]
			{
				EModuleError ThreadError;
				ThreadOK = !Manager.LoadModule(Names[0], &ThreadError) && ThreadError == EModuleError::WrongThread;
				ThreadOK &= !Manager.UnloadModule(Names[0], &ThreadError) && ThreadError == EModuleError::WrongThread;
				ThreadOK &= !Manager.UnloadAllModules(&ThreadError) && ThreadError == EModuleError::WrongThread;
				ThreadOK &= Manager.GetModule(Names[0]) == nullptr;
			});
		worker.join();
		REQUIRE(ThreadOK && ReentryOK);
		REQUIRE(Manager.UnloadAllModules());
		std::cout << "Module lifecycle checks complete\n";
		return 0;
	}
	catch (const std::exception& Error)
	{
		Manager.UnloadAllModules();
		std::cerr << Error.what() << '\n';
		return 1;
	}
}