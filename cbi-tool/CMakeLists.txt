cmake_minimum_required(VERSION 3.25)
project(cbi-tool VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(CTest)
include(GNUInstallDirs)

option(CBI_TOOL_WERROR "Treat compiler warnings as errors" ON)

add_library(cbi_warnings INTERFACE)
target_compile_options(cbi_warnings INTERFACE
    -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow
    $<$<BOOL:${CBI_TOOL_WERROR}>:-Werror>)

add_library(cbi_core STATIC
    src/cbi.cpp
    src/cli.cpp
    src/cros_ec_device.cpp
    src/ec_protocol.cpp)
target_include_directories(cbi_core PUBLIC src)
target_link_libraries(cbi_core PRIVATE cbi_warnings)

add_executable(cbi-tool src/main.cpp)
target_link_libraries(cbi-tool PRIVATE cbi_core cbi_warnings)
install(TARGETS cbi-tool RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

if(BUILD_TESTING)
    find_package(GTest REQUIRED)
    include(GoogleTest)

    add_executable(cbi_tests
        tests/cbi_test.cpp
        tests/cli_test.cpp
        tests/ec_protocol_test.cpp
        tests/unique_fd_test.cpp)
    target_link_libraries(cbi_tests PRIVATE cbi_core cbi_warnings GTest::gtest_main)
    gtest_discover_tests(cbi_tests)
endif()
