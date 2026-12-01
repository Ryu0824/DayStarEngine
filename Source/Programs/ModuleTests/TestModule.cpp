#include "Modules/ModuleInterface.h"
#include <stdexcept>

using FObserver = void (*)(int, int);
static FObserver Observer = nullptr;
extern "C" DAYSTAR_MODULE_EXPORT void SetObserver(FObserver InObserver) noexcept
{
	Observer = InObserver;
}

class FTestModule final : public IModuleInterface
{
public:
	FTestModule()
	{
		if (Observer)
			Observer(TEST_MODULE_ID, 1);
	}

	void StartupModule() override
	{
		if (Observer)
			Observer(TEST_MODULE_ID, 2);
#if TEST_MODULE_MODE == 3
		throw std::runtime_error("Injected startup failure");
#endif
	}

	void ShutdownModule() noexcept override
	{
		if (Observer)
			Observer(TEST_MODULE_ID, 3);
	}

	~FTestModule() override
	{
		if (Observer)
			Observer(TEST_MODULE_ID, 4);
	}
};

#if TEST_MODULE_MODE == 0
IMPLEMENT_MODULE(FTestModule, TestModule)
#else
extern "C" DAYSTAR_MODULE_EXPORT uint32 GetModuleApiVersion() noexcept
{
#if TEST_MODULE_MODE == 4
	return DAYSTAR_MODULE_API_VERSION + 1;
#else
	return DAYSTAR_MODULE_API_VERSION;
#endif
}
extern "C" DAYSTAR_MODULE_EXPORT IModuleInterface* InitializeModule()
{
#if TEST_MODULE_MODE == 2
	return nullptr;
#elif TEST_MODULE_MODE == 5
	throw std::runtime_error("Injected creation failure");
#else
	return new FTestModule();
#endif
}
#if TEST_MODULE_MODE != 1
extern "C" DAYSTAR_MODULE_EXPORT void DestroyModule(IModuleInterface* Instance) noexcept
{
	delete Instance;
}
#endif

#endif