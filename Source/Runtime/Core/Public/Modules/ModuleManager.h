#pragma once
#include "CoreTypes.h"
#include "CoreAPI.h"
#include "Modules/ModuleInterface.h"

enum class EModuleError : uint8
{
	None,InvalidName,WrongThread,Busy,NotFound,OpenFailed,
	MissingExport,IncompatibleVersion, CreationFailed, StartupFailed,
	OutOfMemory
};

class CORE_API FModuleManager final
{
public:
	static FModuleManager& Get();

	IModuleInterface* LoadModule(const DCHAR* Name, EModuleError* OutError=nullptr);
	IModuleInterface* GetModule(const DCHAR* Name);
	bool UnloadModule(const DCHAR* Name, EModuleError* OutError = nullptr);
	bool UnloadAllModules(EModuleError* OutError = nullptr);
	FModuleManager(const FModuleManager&) = delete;
	FModuleManager& operator=(const FModuleManager&) = delete;

private:
	FModuleManager();
	~FModuleManager();
	struct FImpl;
	FImpl* Impl;
};