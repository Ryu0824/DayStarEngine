add_executable(RenderSyncTests RenderSyncTests.cpp)
target_link_libraries(RenderSyncTests PRIVATE RenderCore)
add_test(NAME RenderCore.Sync COMMAND RenderSyncTests)
set_tests_properties(RenderCore.Sync PROPERTIES LABELS "RenderSyncTests" TIMEOUT 30)
