set(LAUNCH_SOURCES
	Private/EngineLoop.cpp
	Private/Launch.cpp
	Private/WindowedEngineServices.cpp
)

add_library(Launch STATIC ${LAUNCH_SOURCES})

target_include_directories(Launch
	PUBLIC
		$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Public>
	PRIVATE
		$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Private>
)

if(WIN32)
	target_compile_definitions(Launch PUBLIC PLATFORM_WINDOWS=1)
elseif(APPLE)
	target_compile_definitions(Launch PUBLIC PLATFORM_MAC=1)
elseif(UNIX)
	target_compile_definitions(Launch PUBLIC PLATFORM_LINUX=1)
endif()

target_link_libraries(Launch PUBLIC Core ApplicationCore RenderCore)

target_compile_definitions(Launch PRIVATE UNICODE _UNICODE)
option(DAYSTAR_BUILD_APP "Build the DayStar desktop application" ON)
if(WIN32 AND DAYSTAR_BUILD_APP)
	add_executable(DayStar WIN32 Private/Windows/LaunchWindows.cpp)
	target_link_libraries(DayStar PRIVATE Launch)

	add_custom_target(DayStarShaderFiles
		COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:DayStar>/Shaders"
		COMMAND ${CMAKE_COMMAND} -E copy_if_different
			"${PROJECT_SOURCE_DIR}/Shaders/SimpleTriangle.hlsl"
			"$<TARGET_FILE_DIR:DayStar>/Shaders/SimpleTriangle.hlsl"
		VERBATIM
	)
	add_dependencies(DayStar D3D11RHI DayStarShaderFiles)
	target_compile_definitions(DayStar PRIVATE UNICODE _UNICODE)
endif()