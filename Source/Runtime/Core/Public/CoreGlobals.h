#pragma once
#include "CoreAPI.h"

CORE_API void RequestEngineExit() noexcept;
CORE_API bool IsEngineExitRequested() noexcept;
CORE_API void ResetEngineExitRequest() noexcept;