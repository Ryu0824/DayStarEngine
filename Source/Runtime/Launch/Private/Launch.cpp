#include "EngineLoop.h"
#include "Modules/ModuleManager.h"
#include <atomic>
#include <exception>

int32 GuardedMain(const DCHAR* CmdLine)
{
	static std::atomic_flag Running = ATOMIC_FLAG_INIT;
	if (Running.test_and_set())
		return static_cast<int32>(EEngineLoopError::AnotherEngineActive);

	struct FEntryScope
	{
		std::atomic_flag& Flag;

		~FEntryScope()
		{
			Flag.clear();
		}
	} Entry{ Running };

	try
	{
		auto& Modules = FModuleManager::Get();
		struct FModuleShutdownScope
		{
			FModuleManager& Modules;
			bool Enabled = false;
			~FModuleShutdownScope()
			{
				if (Enabled && !Modules.UnloadAllModules())
					std::terminate();
			}
		} ModuleScope{ Modules };

		FEngineLoop Loop;

		const int32 Result = RunEngineLoop(Loop, CmdLine);

		ModuleScope.Enabled =
			Result != static_cast<int32>(EEngineLoopError::AnotherEngineActive) &&
			Result != static_cast<int32>(EEngineLoopError::WrongThread) &&
			Result != static_cast<int32>(EEngineLoopError::Busy) &&
			Result != static_cast<int32>(EEngineLoopError::InvalidState);

		return Result;
	}
	catch (...)
	{
		return static_cast<int32>(EEngineLoopError::PreparationFailed);
	}
}