add_executable(EngineLifecycleTests LifecycleTests.cpp)
target_link_libraries(EngineLifecycleTests PRIVATE Launch)
add_dependencies(EngineLifecycleTests M5GoodA)
add_test(NAME Engine.Lifecycle COMMAND EngineLifecycleTests)
set_tests_properties(Engine.Lifecycle PROPERTIES
	LABELS "LifecycleTests" TIMEOUT 30
	WORKING_DIRECTORY "$<TARGET_FILE_DIR:EngineLifecycleTests>")