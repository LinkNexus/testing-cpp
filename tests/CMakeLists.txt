set(TESTING_CPP_WARNINGS
  $<$<CXX_COMPILER_ID:MSVC>:/W4 /WX>
  $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Werror>)

add_executable(testing_cpp_self_test self_test.cpp second_tu.cpp)
target_link_libraries(testing_cpp_self_test PRIVATE testing::main)
target_compile_options(testing_cpp_self_test PRIVATE ${TESTING_CPP_WARNINGS})
add_test(NAME self_test COMMAND testing_cpp_self_test)

# Deliberately failing tests; check_output.cmake asserts on what they print.
add_executable(testing_cpp_failure_output failure_output.cpp)
target_link_libraries(testing_cpp_failure_output PRIVATE testing::main)
target_compile_options(testing_cpp_failure_output PRIVATE ${TESTING_CPP_WARNINGS})
add_test(NAME failure_output
  COMMAND ${CMAKE_COMMAND}
    -DEXE=$<TARGET_FILE:testing_cpp_failure_output>
    -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/failure_output.cpp
    -P ${CMAKE_CURRENT_SOURCE_DIR}/check_output.cmake)
