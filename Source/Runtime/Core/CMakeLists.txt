set(CORE_SOURCES
	Private/Stats/Stats.cpp
	Private/Stats/StatsCsvWriter.cpp
	Private/Memory/FMemory.cpp
	Private/Containers/UnrealString.cpp
	Private/HAL/PlatformMisc.cpp
	Private/Logging/LogMacros.cpp
	Private/MISC/AssertionMacros.cpp
	Private/MISC/OutputDeviceRedirector.cpp
	Private/MISC/OutputDeviceConsole.cpp
	Private/HAL/PlatformProcess.cpp
	Private/Modules/ModuleManager.cpp
	Private/CoreGlobals.cpp
	Private/HAL/PageRegion.cpp
	Private/Memory/FMalloc.cpp
	Private/Memory/MallocSystem.cpp
	Private/Memory/SystemHeap.cpp
	Private/Memory/MallocBinned.cpp
	Private/Memory/FLinearArena.cpp
)

if(WIN32)
	list(APPEND CORE_SOURCES Private/HAL/Windows/WindowsEvent.cpp Private/HAL/Windows/WindowsPlatformMemory.cpp)
else()
	message(FATAL_ERROR "Core Currently requires Windows x64. Other Operating system memory allocation system is not existed")
endif()

add_library(Core SHARED ${CORE_SOURCES})
target_link_libraries(Core PRIVATE kernel32)

target_include_directories(Core
	PUBLIC
		$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Public>
	PRIVATE
		$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Private>
)

if(WIN32)
	target_compile_definitions(Core PUBLIC PLATFORM_WINDOWS=1)
elseif(APPLE)
	target_compile_definitions(Core PUBLIC PLATFORM_MAC=1)
elseif(UNIX)
	target_compile_definitions(Core PUBLIC PLATFORM_LINUX=1)
endif()

target_compile_definitions(Core PRIVATE CORE_EXPORT=1)
target_compile_definitions(Core PRIVATE UNICODE _UNICODE)
target_compile_definitions(Core PUBLIC 
	DAYSTAR_ENABLE_STATS=$<BOOL:${DAYSTAR_ENABLE_STATS}>
	DAYSTAR_ENABLE_PROFILING=$<BOOL:${DAYSTAR_ENABLE_PROFILING}>)