#pragma once
#include "CoreAPI.h"
#include <memory>

class FPlatformEvent;
CORE_API std::shared_ptr<FPlatformEvent> GetEngineExitEvent() noexcept;

CORE_API void RequestEngineExit() noexcept;
CORE_API bool IsEngineExitRequested() noexcept;
CORE_API void ResetEngineExitRequest() noexcept;