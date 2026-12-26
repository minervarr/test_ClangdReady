# test_ClangdReady: unit tests and command line tests of the C++ clangd-ready.
#
#   cmake -S test_ClangdReady -B build && cmake --build build -j4 && ctest --test-dir build --output-on-failure
cmake_minimum_required(VERSION 3.22)
project(clangdready_tests VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(CR_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../src_ClangdReady" CACHE PATH
    "Path of the essential repository (src_ClangdReady)")
set(CR_DOC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../doc_ClangdReady" CACHE PATH
    "Path of the documentation repository (doc_ClangdReady)")
get_filename_component(CR_SRC_DIR "${CR_SRC_DIR}" ABSOLUTE BASE_DIR "${CMAKE_BINARY_DIR}")
get_filename_component(CR_DOC_DIR "${CR_DOC_DIR}" ABSOLUTE BASE_DIR "${CMAKE_BINARY_DIR}")
if(NOT EXISTS "${CR_SRC_DIR}/CMakeLists.txt")
  message(FATAL_ERROR
    "test_ClangdReady: src_ClangdReady was not found at '${CR_SRC_DIR}'.\n"
    "Place it next to test_ClangdReady, or pass -DCR_SRC_DIR=/path/to/src_ClangdReady.")
endif()

add_subdirectory("${CR_SRC_DIR}" clangd_ready_src)
enable_testing()

set(CR_TMP "${CMAKE_CURRENT_BINARY_DIR}/scratch")
file(MAKE_DIRECTORY "${CR_TMP}")

add_executable(unit_tests tests/unit_tests.cc)
target_link_libraries(unit_tests PRIVATE clangd_ready_core)
target_compile_definitions(unit_tests PRIVATE CR_TEST_TMP="${CR_TMP}")
add_test(NAME unit_tests COMMAND unit_tests)

add_executable(cli_tests tests/cli_tests.cc)
target_link_libraries(cli_tests PRIVATE clangd_ready_core)
target_compile_definitions(cli_tests PRIVATE
  CR_EXE="$<TARGET_FILE:clangd-ready>"
  CR_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
  CR_TEST_TMP="${CR_TMP}")
foreach(name cli_smoke_help_version_empty_workspace cli_behavior_up_check_status_on_a_tiny_project
             cli_conformance_on_fixture_workspace)
  add_test(NAME ${name} COMMAND cli_tests ${name})
  set_tests_properties(${name} PROPERTIES TIMEOUT 600)
endforeach()
set_tests_properties(cli_behavior_up_check_status_on_a_tiny_project cli_conformance_on_fixture_workspace PROPERTIES RUN_SERIAL ON)
