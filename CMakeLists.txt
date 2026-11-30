cmake_minimum_required(VERSION 3.20)

project(testing_cpp VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(TESTING_CPP_IS_TOP_LEVEL ON)
else()
  set(TESTING_CPP_IS_TOP_LEVEL OFF)
endif()

option(TESTING_CPP_BUILD_TESTS "Build testing-cpp's own tests" ${TESTING_CPP_IS_TOP_LEVEL})
option(TESTING_CPP_INSTALL "Generate install rules" ${TESTING_CPP_IS_TOP_LEVEL})

# testing::testing - the header-only library.
add_library(testing_cpp INTERFACE)
add_library(testing::testing ALIAS testing_cpp)
target_compile_features(testing_cpp INTERFACE cxx_std_20)
target_include_directories(testing_cpp INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

# testing::main - the header plus a ready-made main(), like gtest_main.
add_library(testing_cpp_main STATIC src/main.cpp)
add_library(testing::main ALIAS testing_cpp_main)
target_link_libraries(testing_cpp_main PUBLIC testing_cpp)
set_target_properties(testing_cpp_main PROPERTIES EXPORT_NAME main)
set_target_properties(testing_cpp PROPERTIES EXPORT_NAME testing)

if(TESTING_CPP_INSTALL)
  include(CMakePackageConfigHelpers)

  install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
  install(TARGETS testing_cpp testing_cpp_main EXPORT testing_cpp_targets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
  install(EXPORT testing_cpp_targets
    FILE testing_cppTargets.cmake
    NAMESPACE testing::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/testing_cpp)
  configure_package_config_file(cmake/testing_cppConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/testing_cppConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/testing_cpp)
  write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/testing_cppConfigVersion.cmake
    COMPATIBILITY SameMajorVersion ARCH_INDEPENDENT)
  install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/testing_cppConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/testing_cppConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/testing_cpp)
endif()

if(TESTING_CPP_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
  add_subdirectory(examples)
endif()
