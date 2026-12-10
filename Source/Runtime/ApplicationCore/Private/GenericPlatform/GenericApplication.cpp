#include "GenericPlatform/GenericApplication.h"
#include <chrono>
#include <thread>

void FGenericApplication::WaitForEvents(uint32 TimeoutMs)
{
	std::this_thread::sleep_for(std::chrono::milliseconds(TimeoutMs));
}