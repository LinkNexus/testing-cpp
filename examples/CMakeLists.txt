add_executable(testing_cpp_example basic.cpp)
target_link_libraries(testing_cpp_example PRIVATE testing::testing)
add_test(NAME example COMMAND testing_cpp_example)
