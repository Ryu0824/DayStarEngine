add_executable(UniformBufferTests UniformBufferTests.cpp)
target_link_libraries(UniformBufferTests PRIVATE Launch)
add_test(NAME Engine.UniformBuffer COMMAND UniformBufferTests)
set_tests_properties(Engine.UniformBuffer PROPERTIES LABELS "UniformBufferTests" TIMEOUT 30)
