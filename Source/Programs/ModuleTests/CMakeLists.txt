if(NOT WIN32)
	return()
endif()

set(ModuleFixtures M5GoodA M5GoodB M5Missing M5Null M5Startup M5Version M5Create)
set(ModuleModes 0 0 1 2 3 4 5)
foreach(Index RANGE 0 6)
	list(GET ModuleFixtures ${Index} Fixture)
	list(GET ModuleModes ${Index} Mode)
	add_library(${Fixture} MODULE TestModule.cpp)
	target_include_directories(${Fixture} PRIVATE "${PROJECT_SOURCE_DIR}/Source/Runtime/Core/Public")
	target_compile_definitions(${Fixture} PRIVATE TEST_MODULE_ID=${Index} TEST_MODULE_MODE=${Mode})
	set_target_properties(${Fixture} PROPERTIES PREFIX "")
endforeach()

add_executable(ModuleLifecycleTests ModuleTests.cpp)
target_link_libraries(ModuleLifecycleTests PRIVATE Core)
add_dependencies(ModuleLifecycleTests ${ModuleFixtures})

add_test(NAME Module.Lifecycle COMMAND ModuleLifecycleTests)
set_tests_properties(Module.Lifecycle PROPERTIES
	LABELS "ModuleTests" TIMEOUT 30
	WORKING_DIRECTORY "$<TARGET_FILE_DIR:ModuleLifecycleTests>")