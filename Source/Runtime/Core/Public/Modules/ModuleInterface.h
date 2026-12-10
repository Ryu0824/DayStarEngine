#pragma once
#include "CoreTypes.h"

inline constexpr uint32 DAYSTAR_MODULE_API_VERSION = 1;
#if PLATFORM_WINDOWS
#define DAYSTAR_MODULE_EXPORT __declspec(dllexport)
#else
#define DAYSTAR_MODULE_EXPORT __attribute__((visibility("default")))
#endif

class IModuleInterface
{
public:
	virtual ~IModuleInterface() = default;

	virtual void StartupModule(){}

	virtual void ShutdownModule()noexcept{}
};

using FInitializeModuleFunctionPtr = IModuleInterface * (*)();
using FDestroyModuleFunctionPtr = void(*)(IModuleInterface*) noexcept;
using FGetModuleApiVersionFunctionPtr = uint32(*)() noexcept;

#define IMPLEMENT_MODULE(ModuleClass, ModuleName) \
	extern "C" DAYSTAR_MODULE_EXPORT uint32 GetModuleApiVersion() noexcept \
	{ return DAYSTAR_MODULE_API_VERSION; } \
	extern "C" DAYSTAR_MODULE_EXPORT IModuleInterface* InitializeModule() \
	{ return new ModuleClass(); } \
	extern "C" DAYSTAR_MODULE_EXPORT void DestroyModule(IModuleInterface* Module) noexcept \
	{ delete Module; }