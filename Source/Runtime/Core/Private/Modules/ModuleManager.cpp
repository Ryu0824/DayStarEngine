#include "Modules/ModuleManager.h"
#include "HAL/PlatformProcess.h"
#include "Logging/LogMacros.h"
#include "MISC/AssertionMacros.h"
#include <list>
#include <mutex>
#include <string>
#include <thread>
#include <new>
#include <exception>

namespace
{
	const FLogCategoryBase ModuleLog(DTEXT("Modules"));

	bool MakeKey(const DCHAR* Name, std::basic_string<DCHAR>& Key)
	{
		if (!Name || !*Name) return false;

		for (SIZE_T I = 0;Name[I];++I)
		{
			if (I >= 128)return false;

			DCHAR C = Name[I];
			if (C >= 'A' && C <= 'Z')
				C += 'a' - 'A';
			if (!((C >= 'a' && C <= 'z') || (C >= '0' && C <= '9') ||
				C == '_' || C == '- ' || C == ','))
				return false;

			Key.push_back(C);
		}

		return Key.size() > 4 && Key.ends_with(DTEXT(".dll")) &&
			Key.find(DTEXT("..")) == Key.npos;
	}

	void SetError(EModuleError* Out, EModuleError Error)
	{
		if (Out)*Out = Error;
		if (Error != EModuleError::None)
			DS_LOG(ModuleLog, ELogVerbosity::Error, DTEXT("Module operation failed: %u"),
				static_cast<unsigned>(Error));
	}

	struct FBusyScope
	{
		bool& Busy;
		explicit FBusyScope(bool& InBusy)
			:Busy(InBusy)
		{
			Busy = true;
		}

		~FBusyScope()
		{
			Busy = false;
		}
	};
}

struct FModuleManager::FImpl
{
	struct FRecord
	{
		std::basic_string<DCHAR> Key;
		void* Handle = nullptr;
		IModuleInterface* Instance = nullptr;
		FDestroyModuleFunctionPtr Destroy = nullptr;
		bool Started = false;

		~FRecord()
		{
			if (Instance)
			{
				Instance->ShutdownModule();
				Destroy(Instance);
			}
			FPlatformProcess::FreeDllHandle(Handle);
		}
	};

	std::recursive_mutex Mutex;
	const std::thread::id Owner = std::this_thread::get_id();
	bool Busy = false;
	std::list<FRecord> Modules;
};

FModuleManager::FModuleManager()
	:Impl(new FImpl())
{

}

FModuleManager::~FModuleManager()
{
	if (!Impl->Modules.empty())
		std::terminate();

	delete Impl;
}

FModuleManager& FModuleManager::Get()
{
	static FModuleManager Instance;
	return Instance;
}

IModuleInterface* FModuleManager::LoadModule(const DCHAR* Name, EModuleError* OutError)
{
	if (Impl->Owner != std::this_thread::get_id())
	{
		if (OutError)
			*OutError = EModuleError::WrongThread;
		return nullptr;
	}

	std::lock_guard<std::recursive_mutex> Lock(Impl->Mutex);

	if (Impl->Busy)
	{
		SetError(OutError, EModuleError::Busy);
		return nullptr;
	}

	FBusyScope Scope(Impl->Busy);
	std::basic_string<DCHAR> Key;

	try
	{
		if (!MakeKey(Name, Key))
		{
			SetError(OutError, EModuleError::InvalidName);
			return nullptr;
		}

		for (auto& Record : Impl->Modules)
		{
			if (Record.Key == Key)
			{
				SetError(OutError, EModuleError::None);
				return Record.Instance;
			}
		}

		Impl->Modules.emplace_back();
		Impl->Modules.back().Key = std::move(Key);
	}
	catch (const std::bad_alloc&)
	{
		SetError(OutError, EModuleError::OutOfMemory);
		return nullptr;
	}

	auto& Record = Impl->Modules.back();
	const auto Fail = [&](EModuleError Error) -> IModuleInterface*
		{
			Impl->Modules.pop_back();
			SetError(OutError, Error);
			return nullptr;
		};

	Record.Handle = FPlatformProcess::GetDllHandle(Name);
	if (!Record.Handle)
		return Fail(EModuleError::OpenFailed);


	const auto Version = reinterpret_cast<FGetModuleApiVersionFunctionPtr>(
		FPlatformProcess::GetDllExport(Record.Handle, "GetModuleApiVersion"));

	const auto Create = reinterpret_cast<FInitializeModuleFunctionPtr>(
		FPlatformProcess::GetDllExport(Record.Handle, "InitializeModule"));

	Record.Destroy = reinterpret_cast<FDestroyModuleFunctionPtr>(
		FPlatformProcess::GetDllExport(Record.Handle, "DestroyModule"));

	if (!Version || !Create || !Record.Destroy)
		return Fail(EModuleError::MissingExport);

	if (Version() != DAYSTAR_MODULE_API_VERSION)
		return Fail(EModuleError::IncompatibleVersion);

	try 
	{
		Record.Instance = Create();
	}
	catch (...)
	{
		return Fail(EModuleError::CreationFailed);
	}

	if (!Record.Instance)
		return Fail(EModuleError::CreationFailed);

	try
	{
		Record.Instance->StartupModule();
	}
	catch (...)
	{
		return Fail(EModuleError::StartupFailed);
	}

	Record.Started = true;
	SetError(OutError, EModuleError::None);
	DS_LOG(ModuleLog, ELogVerbosity::Display, DTEXT("Loaded module : %s"), Name);
	return Record.Instance;
}

IModuleInterface* FModuleManager::GetModule(const DCHAR* Name)
{
	if (Impl->Owner != std::this_thread::get_id())
		return nullptr;

	std::lock_guard<std::recursive_mutex> Lock(Impl->Mutex);

	std::basic_string<DCHAR> Key;

	try
	{
		if (!MakeKey(Name, Key))
			return nullptr;
	}
	catch (const std::bad_alloc&)
	{
		return nullptr;
	}

	for (auto& Record : Impl->Modules)
	{
		if (Record.Started && Record.Key == Key)
			return Record.Instance;
	}

	return nullptr;
}

bool FModuleManager::UnloadModule(const DCHAR* Name, EModuleError* OutError)
{
	if (Impl->Owner != std::this_thread::get_id())
	{
		if (OutError)
		{
			*OutError = EModuleError::WrongThread;
		}
		return false;
	}

	std::lock_guard<std::recursive_mutex> Lock(Impl->Mutex);

	if (Impl->Busy)
	{
		SetError(OutError, EModuleError::Busy);
		return false;
	}
	
	FBusyScope Scope(Impl->Busy);

	std::basic_string<DCHAR> Key;
	try
	{
		if (!MakeKey(Name, Key))
		{
			SetError(OutError, EModuleError::InvalidName);
			return false;
		}
	}
	catch (const std::bad_alloc&)
	{
		SetError(OutError, EModuleError::OutOfMemory);
		return false;
	}

	for (auto It = Impl->Modules.begin();It != Impl->Modules.end();++It)
	{
		if (It->Key != Key)
			continue;
		check(It->Instance && It->Destroy && It->Handle);
		It->Started = false;
		Impl->Modules.erase(It);
		SetError(OutError, EModuleError::None);
		DS_LOG(ModuleLog, ELogVerbosity::Display, DTEXT("Unloaded module: %s"), Name);
		return true;
	}
	SetError(OutError, EModuleError::NotFound);
	return false;
}

bool FModuleManager::UnloadAllModules(EModuleError* OutError)
{
	if (Impl->Owner != std::this_thread::get_id())
	{
		if (OutError)
			*OutError = EModuleError::WrongThread;

		return false;
	}

	std::lock_guard<std::recursive_mutex> Lock(Impl->Mutex);
	if (Impl->Busy)
	{
		SetError(OutError, EModuleError::Busy);
		return false;
	}

	FBusyScope Scopr(Impl->Busy);
	while (!Impl->Modules.empty())
	{
		Impl->Modules.back().Started = false;
		Impl->Modules.pop_back();
	}

	SetError(OutError, EModuleError::None);
	return true;
}