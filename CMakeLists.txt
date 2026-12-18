cmake_minimum_required(VERSION 4.2.0)
project(DayStarEngine VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/Binaries)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/Binaries)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/Lib)

option(DAYSTAR_ENABLE_STATS "Collect frame counters and CSV" ON)
option(DAYSTAR_ENABLE_PROFILING "Measure detailed CPU scopes" OFF)
if(DAYSTAR_ENABLE_PROFILING AND NOT DAYSTAR_ENABLE_STATS)
	message(FATAL_ERROR "Detailed profiling requires DAYSTAR_ENABLE_STATS")
endif()

add_subdirectory(Source/Runtime/Core)
add_subdirectory(Source/Runtime/CoreUObject)
add_subdirectory(Source/Runtime/RHI)
if(WIN32)
	add_subdirectory(Source/Runtime/D3D11RHI)
endif()
add_subdirectory(Source/Runtime/RenderCore)
add_subdirectory(Source/Runtime/ApplicationCore)
add_subdirectory(Source/Runtime/Launch)
add_subdirectory(Source/Runtime/Engine)
# BUILD_TESTING=OFF also avoids fetching GoogleTest.
include(CTest)
if(BUILD_TESTING)
	add_subdirectory(Source/Programs)
endif()

option(DAYSTAR_BUILD_MEMORY_BENCHMARKS "Build the opt-in memory benchmark" ON)
if(DAYSTAR_BUILD_MEMORY_BENCHMARKS)
	add_subdirectory(Source/Programs/MemoryBenchmarks)
endif()

option(DAYSTAR_BUILD_RENDER_SYNC_BENCHMARKS "Build CPU render synchronization benchmark" OFF)
if(DAYSTAR_BUILD_RENDER_SYNC_BENCHMARKS)
    add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/Source/Programs/RenderSyncBenchmarks"
                     "${CMAKE_BINARY_DIR}/RenderSyncBenchmarks")
endif()