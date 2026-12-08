#pragma once
#include "CoreTypes.h"

class IEngineLoopServices;
int32 GuardedMain(const DCHAR* CmdLine);
int32 GuardedMainWithServices(const DCHAR* CmdLine, IEngineLoopServices& Services);